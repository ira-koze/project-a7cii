package org.a7ciiresearch.btmic.audio

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import org.a7ciiresearch.btmic.protocol.AudioCodecMode
import org.a7ciiresearch.btmic.protocol.BtmProtocol
import org.a7ciiresearch.btmic.protocol.ImaAdpcmState
import org.a7ciiresearch.btmic.protocol.SoftKneeGainLimiter
import org.a7ciiresearch.btmic.protocol.StaleBondReconnectPolicy
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference

enum class ConnectionState {
    IDLE,
    CONNECTING,
    STREAMING,
    RECONNECTING,
    STALE_BOND_HINT,
    ERROR,
}

data class StreamTelemetry(
    val connectionState: ConnectionState = ConnectionState.IDLE,
    val targetDeviceName: String = "",
    val targetDeviceAddress: String = "",
    val codecMode: AudioCodecMode = AudioCodecMode.IMA_ADPCM,
    val gainDb: Float = 0.0f,
    val muted: Boolean = false,
    val audioSourceLabel: String = "UNPROCESSED",
    val phonePeakDbfs: Float = -96.0f,
    val limiterEngaged: Boolean = false,
    val clipping: Boolean = false,
    val cameraConnectedAck: Boolean = false,
    val cameraRecording: Boolean = false,
    val cameraClipping: Boolean = false,
    val cameraBufferFillMs: Int = 0,
    val cameraUnderruns: Int = 0,
    val cameraPeakDbfs: Float = -96.0f,
    val staleBondHealed: Boolean = false,
    val staleBondHintVisible: Boolean = false,
    val statusMessage: String = "Select paired ILCE-7CM2 and start wireless mic.",
    val txKbps: Int = 0,
    val framesSent: Long = 0L,
    val reconnectAttempts: Int = 0,
)

/**
 * Low-latency 48 kHz Android AudioRecord -> Bluetooth Classic RFCOMM SPP (`BTM1`) streamer.
 *
 * - Captures 48,000 Hz 16-bit mono PCM in 10 ms (480-sample) frames using
 *   `UNPROCESSED` with automatic fallback to `VOICE_COMMUNICATION` and `MIC`.
 * - Encodes either 4:1 IMA-ADPCM (244 B payload = 195 kbps long-range) or
 *   raw PCM16 (960 B payload = 768 kbps) bit-exact with `tools/src/bt_mic_core.c`.
 * - Reads 12-byte `BTA1` camera telemetry acks concurrently.
 * - Uses reflection-free secure/insecure RFCOMM retry & stale-bond recovery policy.
 */
class BtMicStreamer(
    private val adapterProvider: () -> BluetoothAdapter?,
) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val running = AtomicBoolean(false)
    private val mutedFlag = AtomicBoolean(false)
    private val gainRef = AtomicReference(0.0f)
    private val codecRef = AtomicReference(AudioCodecMode.IMA_ADPCM)

    private val policy = StaleBondReconnectPolicy()
    private val limiter = SoftKneeGainLimiter()

    private val _telemetry = MutableStateFlow(StreamTelemetry())
    val telemetry: StateFlow<StreamTelemetry> = _telemetry.asStateFlow()

    @Volatile
    private var activeSocket: BluetoothSocket? = null

    @Volatile
    private var streamJob: Job? = null

    fun setGainDb(gainDb: Float) {
        val clamped = gainDb.coerceIn(SoftKneeGainLimiter.MIN_GAIN_DB, SoftKneeGainLimiter.MAX_GAIN_DB)
        gainRef.set(clamped)
        _telemetry.update { it.copy(gainDb = clamped) }
    }

    fun setMuted(muted: Boolean) {
        mutedFlag.set(muted)
        _telemetry.update { it.copy(muted = muted) }
    }

    fun setCodecMode(mode: AudioCodecMode) {
        codecRef.set(mode)
        _telemetry.update { it.copy(codecMode = mode) }
    }

    fun requestCameraRebind() {
        policy.requestManualRebind()
        _telemetry.update {
            it.copy(statusMessage = "Queued BTM_FLAG_REBIND_REQ for camera BSA self-heal.")
        }
    }

    @SuppressLint("MissingPermission")
    fun start(deviceAddress: String, deviceName: String) {
        stop()
        running.set(true)
        policy.reset()
        _telemetry.update {
            it.copy(
                connectionState = ConnectionState.CONNECTING,
                targetDeviceAddress = deviceAddress,
                targetDeviceName = deviceName,
                staleBondHintVisible = false,
                reconnectAttempts = 0,
                statusMessage = "Connecting Bluetooth Classic SPP to $deviceName...",
            )
        }

        streamJob = scope.launch {
            runReconnectLoop(deviceAddress, deviceName)
        }
    }

    fun stop() {
        running.set(false)
        closeSocketQuietly(activeSocket)
        activeSocket = null
        streamJob?.cancel()
        streamJob = null
        _telemetry.update {
            it.copy(
                connectionState = ConnectionState.IDLE,
                phonePeakDbfs = -96.0f,
                limiterEngaged = false,
                clipping = false,
                txKbps = 0,
                statusMessage = "Stopped.",
            )
        }
    }

    fun shutdown() {
        stop()
        scope.cancel()
    }

    @SuppressLint("MissingPermission")
    private suspend fun runReconnectLoop(deviceAddress: String, deviceName: String) {
        while (running.get() && scope.isActive) {
            val adapter = adapterProvider()
            if (adapter == null || !adapter.isEnabled) {
                _telemetry.update {
                    it.copy(
                        connectionState = ConnectionState.ERROR,
                        statusMessage = "Bluetooth adapter is disabled.",
                    )
                }
                delay(1500L)
                continue
            }

            val device: BluetoothDevice = try {
                adapter.getRemoteDevice(deviceAddress)
            } catch (e: IllegalArgumentException) {
                _telemetry.update {
                    it.copy(
                        connectionState = ConnectionState.ERROR,
                        statusMessage = "Invalid Bluetooth address: $deviceAddress",
                    )
                }
                return
            }

            var socket: BluetoothSocket? = null
            try {
                if (adapter.isDiscovering) {
                    runCatching { adapter.cancelDiscovery() }
                }

                val sec = policy.currentSecurity
                _telemetry.update {
                    it.copy(
                        connectionState = if (policy.consecutiveFailures == 0) {
                            ConnectionState.CONNECTING
                        } else {
                            ConnectionState.RECONNECTING
                        },
                        statusMessage = "Opening ${sec.name.lowercase()} SPP to $deviceName...",
                    )
                }

                socket = when (sec) {
                    StaleBondReconnectPolicy.SocketSecurity.SECURE_RFCOMM ->
                        device.createRfcommSocketToServiceRecord(BtmProtocol.SPP_UUID)
                    StaleBondReconnectPolicy.SocketSecurity.INSECURE_RFCOMM ->
                        device.createInsecureRfcommSocketToServiceRecord(BtmProtocol.SPP_UUID)
                }
                activeSocket = socket
                socket.connect()

                policy.onConnected()
                _telemetry.update {
                    it.copy(
                        connectionState = ConnectionState.STREAMING,
                        staleBondHintVisible = false,
                        reconnectAttempts = 0,
                        statusMessage = "Streaming 48 kHz over SPP ($deviceName)",
                    )
                }

                streamAudioOverSocket(socket)
            } catch (e: IOException) {
                if (!running.get()) break
                val decision = policy.onConnectOrIoFailure(e.message)
                _telemetry.update {
                    it.copy(
                        connectionState = if (decision.showStaleBondHint) {
                            ConnectionState.STALE_BOND_HINT
                        } else {
                            ConnectionState.RECONNECTING
                        },
                        staleBondHintVisible = decision.showStaleBondHint,
                        reconnectAttempts = policy.consecutiveFailures,
                        txKbps = 0,
                        statusMessage = decision.statusSummary,
                    )
                }
                delay(decision.delayMs)
            } catch (se: SecurityException) {
                _telemetry.update {
                    it.copy(
                        connectionState = ConnectionState.ERROR,
                        statusMessage = "Missing Bluetooth/Microphone permission: ${se.message}",
                    )
                }
                return
            } finally {
                closeSocketQuietly(socket)
                if (activeSocket === socket) activeSocket = null
            }
        }
    }

    @SuppressLint("MissingPermission")
    private suspend fun streamAudioOverSocket(socket: BluetoothSocket) {
        val (audioRecord, sourceLabel) = openBestAudioRecord()
            ?: throw IOException("Unable to open 48 kHz AudioRecord on this device.")

        _telemetry.update { it.copy(audioSourceLabel = sourceLabel) }

        val outStream: OutputStream = socket.outputStream
        val inStream: InputStream = socket.inputStream

        // Launch concurrent BTA1 camera telemetry ack reader
        val ackJob = scope.launch {
            readCameraAcksLoop(inStream)
        }

        val pcmChunk = ShortArray(BtmProtocol.NOMINAL_FRAME_SAMPLES) // 480 samples = 10 ms @ 48 kHz
        val imaState = ImaAdpcmState(0, 32)
        var seq = 0
        var framesSent = 0L
        var lastCodec = codecRef.get()

        try {
            // Immediate keepalive handshake on SPP connect so camera replies with BTA1 telemetry right away
            val initFlags = BtmProtocol.FLAG_KEEPALIVE or
                if (policy.consumeRebindFlag()) BtmProtocol.FLAG_REBIND_REQ else 0
            val helloFrame = BtmProtocol.encodeFrame(seq = seq, flags = initFlags, peakQ15 = 0)
            outStream.write(helloFrame)
            outStream.flush()
            seq = (seq + 1) and 0xFFFF

            audioRecord.startRecording()
            while (running.get() && socket.isConnected) {
                val readCount = readFullShortChunk(audioRecord, pcmChunk)
                if (!running.get()) break
                if (readCount <= 0) {
                    throw IOException("AudioRecord read error ($readCount)")
                }
                if (readCount != pcmChunk.size) break

                val isMuted = mutedFlag.get()
                val mode = codecRef.get()
                if (mode != lastCodec) {
                    imaState.reset(pcmChunk[0].toInt(), 32)
                    lastCodec = mode
                }

                val proc = if (isMuted) {
                    SoftKneeGainLimiter.ProcessResult(0, -96.0f, false, false)
                } else {
                    limiter.processInPlace(pcmChunk, readCount, gainRef.get())
                }

                var flags = 0
                if (mode == AudioCodecMode.IMA_ADPCM) flags = flags or BtmProtocol.FLAG_IMA_ADPCM
                if (isMuted) flags = flags or BtmProtocol.FLAG_MUTED
                if (policy.consumeRebindFlag()) flags = flags or BtmProtocol.FLAG_REBIND_REQ

                val payload: ByteArray = when {
                    isMuted -> ByteArray(0)
                    mode == AudioCodecMode.IMA_ADPCM -> imaState.encodeMonoBlock(pcmChunk, readCount)
                    else -> BtmProtocol.encodePcm16MonoPayload(pcmChunk, readCount)
                }

                val wireFrame = BtmProtocol.encodeFrame(
                    seq = seq,
                    flags = flags,
                    peakQ15 = proc.peakQ15,
                    payload = payload,
                )
                outStream.write(wireFrame)
                // Flush every 10 ms frame for deterministic low jitter
                outStream.flush()

                seq = (seq + 1) and 0xFFFF
                framesSent++

                // Update UI telemetry ~25 Hz (every 4th 10 ms packet) to keep Compose light
                if ((framesSent and 3L) == 0L) {
                    val kbps = ((wireFrame.size * 8L * 100L) / 1000L).toInt()
                    _telemetry.update {
                        it.copy(
                            phonePeakDbfs = proc.peakDbfs,
                            limiterEngaged = proc.limiterEngaged,
                            clipping = proc.clipping,
                            txKbps = kbps,
                            framesSent = framesSent,
                        )
                    }
                }
            }
        } finally {
            ackJob.cancel()
            runCatching { audioRecord.stop() }
            runCatching { audioRecord.release() }
        }
    }

    private fun readCameraAcksLoop(inStream: InputStream) {
        val ring = ByteArray(64)
        var fill = 0
        val tmp = ByteArray(32)
        while (running.get()) {
            val n = try {
                inStream.read(tmp)
            } catch (_: IOException) {
                break
            }
            if (n <= 0) break

            for (i in 0 until n) {
                if (fill >= ring.size) {
                    System.arraycopy(ring, 1, ring, 0, ring.size - 1)
                    fill = ring.size - 1
                }
                ring[fill++] = tmp[i]

                // Resync to "BTA1" magic
                while (fill >= 4 && !(ring[0] == 'B'.code.toByte() && ring[1] == 'T'.code.toByte() &&
                        ring[2] == 'A'.code.toByte() && ring[3] == '1'.code.toByte())
                ) {
                    System.arraycopy(ring, 1, ring, 0, fill - 1)
                    fill--
                }

                if (fill >= BtmProtocol.ACK_BYTES) {
                    val ack = BtmProtocol.decodeAck(ring, 0)
                    if (ack != null) {
                        _telemetry.update {
                            it.copy(
                                cameraConnectedAck = ack.isConnected,
                                cameraRecording = ack.isRecording,
                                cameraClipping = ack.isClipping,
                                cameraBufferFillMs = ack.bufferFillMs,
                                cameraUnderruns = ack.underrunCount,
                                cameraPeakDbfs = ack.peakDbfs,
                                staleBondHealed = it.staleBondHealed || ack.staleBondHealed,
                            )
                        }
                        System.arraycopy(ring, BtmProtocol.ACK_BYTES, ring, 0, fill - BtmProtocol.ACK_BYTES)
                        fill -= BtmProtocol.ACK_BYTES
                    } else {
                        System.arraycopy(ring, 1, ring, 0, fill - 1)
                        fill--
                    }
                }
            }
        }
    }

    @SuppressLint("MissingPermission")
    private fun openBestAudioRecord(): Pair<AudioRecord, String>? {
        val minBuf = AudioRecord.getMinBufferSize(
            BtmProtocol.SAMPLE_RATE_HZ,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        if (minBuf <= 0) return null
        val bufBytes = maxOf(minBuf * 2, BtmProtocol.NOMINAL_FRAME_SAMPLES * 2 * 4)

        val candidates = listOf(
            MediaRecorder.AudioSource.UNPROCESSED to "UNPROCESSED",
            MediaRecorder.AudioSource.VOICE_COMMUNICATION to "VOICE_COMM",
            MediaRecorder.AudioSource.MIC to "MIC",
        )
        for ((src, label) in candidates) {
            val rec = try {
                AudioRecord(
                    src,
                    BtmProtocol.SAMPLE_RATE_HZ,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT,
                    bufBytes,
                )
            } catch (_: IllegalArgumentException) {
                null
            }
            if (rec != null && rec.state == AudioRecord.STATE_INITIALIZED) {
                return rec to label
            }
            rec?.release()
        }
        return null
    }

    private fun readFullShortChunk(record: AudioRecord, dst: ShortArray): Int {
        var filled = 0
        while (filled < dst.size && running.get()) {
            val got = record.read(dst, filled, dst.size - filled, AudioRecord.READ_BLOCKING)
            if (got < 0) return got
            filled += got
        }
        return filled
    }

    private fun closeSocketQuietly(sock: BluetoothSocket?) {
        runCatching { sock?.close() }
    }
}
