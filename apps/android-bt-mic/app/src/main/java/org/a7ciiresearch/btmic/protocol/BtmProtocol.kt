package org.a7ciiresearch.btmic.protocol

import java.util.UUID
import kotlin.math.abs
import kotlin.math.log10
import kotlin.math.pow
import kotlin.math.roundToInt

/**
 * Shared bit-exact wire protocol (`BTM1` uplink / `BTA1` downlink), CRC-16/CCITT-FALSE,
 * 4:1 IMA-ADPCM codec, soft-knee peak limiter, and reflection-free stale-bond reconnect policy.
 *
 * Wire layout and IMA-ADPCM arithmetic match `tools/src/bt_mic_core.{h,c}` bit-for-bit.
 */
object BtmProtocol {

    /** Standard Bluetooth Classic RFCOMM Serial Port Profile (SPP) UUID. */
    val SPP_UUID: UUID = UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")

    const val HEADER_BYTES = 16
    const val ACK_BYTES = 12
    const val MAX_PAYLOAD_BYTES = 2048
    const val MAX_FRAME_SAMPLES = 1024

    const val SAMPLE_RATE_HZ = 48_000
    const val SAMPLE_RATE_DIV100 = 480
    const val NOMINAL_FRAME_SAMPLES = 480 // 10 ms @ 48 kHz

    // BTM1 header flags (u16 LE at offset 6)
    const val FLAG_STEREO = 1 shl 0
    const val FLAG_MUTED = 1 shl 1
    const val FLAG_KEEPALIVE = 1 shl 2
    const val FLAG_REBIND_REQ = 1 shl 3
    const val FLAG_IMA_ADPCM = 1 shl 4

    // BTA1 ack status flags (u16 LE at offset 4)
    const val STAT_CONNECTED = 1 shl 0
    const val STAT_RECORDING = 1 shl 1
    const val STAT_CLIPPING = 1 shl 2
    const val STAT_STALE_BOND_HEALED = 1 shl 3
    const val STAT_MUTED = 1 shl 4
    const val STAT_ADPCM_ACTIVE = 1 shl 5

    const val CLIP_PEAK_Q15 = 32_440 // ~= -0.09 dBFS

    private val CRC16_NIBBLE_LUT = intArrayOf(
        0x0000, 0x1021, 0x2042, 0x3063,
        0x4084, 0x50A5, 0x60C6, 0x70E7,
        0x8108, 0x9129, 0xA14A, 0xB16B,
        0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
    )

    fun crc16Update(initialCrc: Int, data: ByteArray, offset: Int = 0, length: Int = data.size - offset): Int {
        var crc = initialCrc and 0xFFFF
        for (i in offset until (offset + length)) {
            val b = data[i].toInt() and 0xFF
            val hi = ((crc ushr 12) xor (b ushr 4)) and 0x0F
            crc = ((crc shl 4) xor CRC16_NIBBLE_LUT[hi]) and 0xFFFF
            val lo = ((crc ushr 12) xor (b and 0x0F)) and 0x0F
            crc = ((crc shl 4) xor CRC16_NIBBLE_LUT[lo]) and 0xFFFF
        }
        return crc
    }

    fun crc16Ccitt(data: ByteArray, offset: Int = 0, length: Int = data.size - offset): Int =
        crc16Update(0xFFFF, data, offset, length)

    fun peakQ15ToDbfs(peakQ15: Int): Float {
        if (peakQ15 <= 0) return -96.0f
        if (peakQ15 >= 32_767) return 0.0f
        val db = (20.0 * log10(peakQ15.toDouble() / 32_767.0)).toFloat()
        return db.coerceIn(-96.0f, 0.0f)
    }

    /** Encodes a 16-byte LE BTM1 header + payload into a single wire packet. */
    fun encodeFrame(
        seq: Int,
        flags: Int,
        peakQ15: Int,
        payload: ByteArray = ByteArray(0),
        payloadLength: Int = payload.size,
        sampleRateDiv100: Int = SAMPLE_RATE_DIV100,
    ): ByteArray {
        require(payloadLength in 0..MAX_PAYLOAD_BYTES) { "Invalid payload length: $payloadLength" }
        require(payloadLength <= payload.size) { "payloadLength exceeds payload buffer" }

        val out = ByteArray(HEADER_BYTES + payloadLength)
        out[0] = 'B'.code.toByte()
        out[1] = 'T'.code.toByte()
        out[2] = 'M'.code.toByte()
        out[3] = '1'.code.toByte()
        writeU16Le(out, 4, seq and 0xFFFF)
        writeU16Le(out, 6, flags and 0xFFFF)
        writeU16Le(out, 8, sampleRateDiv100 and 0xFFFF)
        writeU16Le(out, 10, payloadLength and 0xFFFF)
        writeU16Le(out, 12, peakQ15.coerceIn(0, 32_767))

        if (payloadLength > 0) {
            System.arraycopy(payload, 0, out, HEADER_BYTES, payloadLength)
        }

        var crc = crc16Update(0xFFFF, out, 0, 14)
        if (payloadLength > 0) {
            crc = crc16Update(crc, out, HEADER_BYTES, payloadLength)
        }
        writeU16Le(out, 14, crc)
        return out
    }

    /** Encodes mono 16-bit PCM samples as raw little-endian PCM16 payload bytes. */
    fun encodePcm16MonoPayload(samples: ShortArray, count: Int = samples.size): ByteArray {
        val out = ByteArray(count * 2)
        for (i in 0 until count) {
            val s = samples[i].toInt()
            out[i * 2] = (s and 0xFF).toByte()
            out[i * 2 + 1] = ((s ushr 8) and 0xFF).toByte()
        }
        return out
    }

    /** Decodes and validates a BTM1 frame (for unit tests & loopback verification). */
    fun decodeFrame(frame: ByteArray): DecodedBtmFrame? {
        if (frame.size < HEADER_BYTES) return null
        if (frame[0] != 'B'.code.toByte() || frame[1] != 'T'.code.toByte() ||
            frame[2] != 'M'.code.toByte() || frame[3] != '1'.code.toByte()
        ) {
            return null
        }
        val seq = readU16Le(frame, 4)
        val flags = readU16Le(frame, 6)
        val rateDiv100 = readU16Le(frame, 8)
        val payloadBytes = readU16Le(frame, 10)
        val peakQ15 = readU16Le(frame, 12)
        val rxCrc = readU16Le(frame, 14)
        if (payloadBytes > MAX_PAYLOAD_BYTES || frame.size != HEADER_BYTES + payloadBytes) {
            return null
        }
        var calcCrc = crc16Update(0xFFFF, frame, 0, 14)
        if (payloadBytes > 0) {
            calcCrc = crc16Update(calcCrc, frame, HEADER_BYTES, payloadBytes)
        }
        if (rxCrc != calcCrc) return null
        val payload = frame.copyOfRange(HEADER_BYTES, HEADER_BYTES + payloadBytes)
        return DecodedBtmFrame(seq, flags, rateDiv100, peakQ15, payload)
    }

    /** Encodes a 12-byte BTA1 downlink camera ack (also used by unit tests). */
    fun encodeAck(ack: BtmAck): ByteArray {
        val out = ByteArray(ACK_BYTES)
        out[0] = 'B'.code.toByte()
        out[1] = 'T'.code.toByte()
        out[2] = 'A'.code.toByte()
        out[3] = '1'.code.toByte()
        writeU16Le(out, 4, ack.statusFlags and 0xFFFF)
        writeU16Le(out, 6, ack.underrunCount and 0xFFFF)
        out[8] = (ack.bufferFillMs and 0xFF).toByte()
        out[9] = (ack.peakDbfsAbs and 0xFF).toByte()
        val crc = crc16Ccitt(out, 0, 10)
        writeU16Le(out, 10, crc)
        return out
    }

    /** Decodes and CRC-verifies a 12-byte BTA1 camera ack. Returns null on bad magic or CRC. */
    fun decodeAck(data: ByteArray, offset: Int = 0): BtmAck? {
        if (data.size - offset < ACK_BYTES) return null
        if (data[offset] != 'B'.code.toByte() || data[offset + 1] != 'T'.code.toByte() ||
            data[offset + 2] != 'A'.code.toByte() || data[offset + 3] != '1'.code.toByte()
        ) {
            return null
        }
        val rxCrc = readU16Le(data, offset + 10)
        val calcCrc = crc16Ccitt(data, offset, 10)
        if (rxCrc != calcCrc) return null
        return BtmAck(
            statusFlags = readU16Le(data, offset + 4),
            underrunCount = readU16Le(data, offset + 6),
            bufferFillMs = data[offset + 8].toInt() and 0xFF,
            peakDbfsAbs = data[offset + 9].toInt() and 0xFF,
        )
    }

    internal fun writeU16Le(buf: ByteArray, offset: Int, value: Int) {
        buf[offset] = (value and 0xFF).toByte()
        buf[offset + 1] = ((value ushr 8) and 0xFF).toByte()
    }

    internal fun readU16Le(buf: ByteArray, offset: Int): Int =
        (buf[offset].toInt() and 0xFF) or ((buf[offset + 1].toInt() and 0xFF) shl 8)

    internal fun readI16Le(buf: ByteArray, offset: Int): Short =
        readU16Le(buf, offset).toShort()
}

data class DecodedBtmFrame(
    val seq: Int,
    val flags: Int,
    val sampleRateDiv100: Int,
    val peakQ15: Int,
    val payload: ByteArray,
)

data class BtmAck(
    val statusFlags: Int,
    val underrunCount: Int,
    val bufferFillMs: Int,
    val peakDbfsAbs: Int,
) {
    val isConnected: Boolean get() = (statusFlags and BtmProtocol.STAT_CONNECTED) != 0
    val isRecording: Boolean get() = (statusFlags and BtmProtocol.STAT_RECORDING) != 0
    val isClipping: Boolean get() = (statusFlags and BtmProtocol.STAT_CLIPPING) != 0
    val staleBondHealed: Boolean get() = (statusFlags and BtmProtocol.STAT_STALE_BOND_HEALED) != 0
    val isMuted: Boolean get() = (statusFlags and BtmProtocol.STAT_MUTED) != 0
    val isAdpcmActive: Boolean get() = (statusFlags and BtmProtocol.STAT_ADPCM_ACTIVE) != 0
    val peakDbfs: Float get() = -peakDbfsAbs.coerceIn(0, 96).toFloat()
}

enum class AudioCodecMode(val label: String, val shortLabel: String, val targetKbps: Int) {
    IMA_ADPCM(
        label = "IMA-ADPCM 195 kbps (Long Range)",
        shortLabel = "IMA-ADPCM 195k",
        targetKbps = 195,
    ),
    PCM16(
        label = "Uncompressed 48 kHz PCM16",
        shortLabel = "PCM16 768k",
        targetKbps = 768,
    ),
}

/**
 * Pure-Kotlin 4:1 IMA-ADPCM encoder/decoder bit-exact with `tools/src/bt_mic_core.c`.
 *
 * Mono block layout (for even N samples, e.g. 480 samples = 10 ms @ 48 kHz -> 244 bytes):
 *   Bytes 0..1 : s16 LE initial predictor (immediately prior to nibble 0)
 *   Byte  2    : u8 initial step index (0..88)
 *   Byte  3    : u8 reserved (0)
 *   Bytes 4..  : packed nibbles (low nibble = even sample, high nibble = odd sample)
 */
class ImaAdpcmState(
    var predictor: Int = 0,
    var stepIndex: Int = 0,
) {
    fun reset(initialPredictor: Int = 0, initialStepIndex: Int = 0) {
        predictor = initialPredictor.coerceIn(-32_768, 32_767)
        stepIndex = initialStepIndex.coerceIn(0, 88)
    }

    fun encodeSample(sample: Short): Int {
        var step = IMA_STEP_TABLE[stepIndex]
        var diff = sample.toInt() - predictor
        var code = 0
        var vpdiff = step shr 3

        if (diff < 0) {
            code = 8
            diff = -diff
        }
        if (diff >= step) {
            code = code or 4
            diff -= step
            vpdiff += step
        }
        step = step shr 1
        if (diff >= step) {
            code = code or 2
            diff -= step
            vpdiff += step
        }
        step = step shr 1
        if (diff >= step) {
            code = code or 1
            vpdiff += step
        }

        predictor = if ((code and 8) != 0) predictor - vpdiff else predictor + vpdiff
        predictor = predictor.coerceIn(-32_768, 32_767)
        stepIndex = (stepIndex + IMA_INDEX_TABLE[code and 0x0F]).coerceIn(0, 88)
        return code and 0x0F
    }

    fun decodeNibble(nibble: Int): Short {
        val code = nibble and 0x0F
        val step = IMA_STEP_TABLE[stepIndex]
        var vpdiff = step shr 3

        if ((code and 4) != 0) vpdiff += step
        if ((code and 2) != 0) vpdiff += (step shr 1)
        if ((code and 1) != 0) vpdiff += (step shr 2)

        predictor = if ((code and 8) != 0) predictor - vpdiff else predictor + vpdiff
        predictor = predictor.coerceIn(-32_768, 32_767)
        stepIndex = (stepIndex + IMA_INDEX_TABLE[code]).coerceIn(0, 88)
        return predictor.toShort()
    }

    fun encodeMonoBlock(samples: ShortArray, count: Int = samples.size): ByteArray {
        require(count > 0 && (count and 1) == 0 && count <= BtmProtocol.MAX_FRAME_SAMPLES) {
            "Mono IMA-ADPCM requires even sample count in 2..${BtmProtocol.MAX_FRAME_SAMPLES}"
        }
        predictor = predictor.coerceIn(-32_768, 32_767)
        stepIndex = stepIndex.coerceIn(0, 88)

        val out = ByteArray(4 + (count ushr 1))
        BtmProtocol.writeU16Le(out, 0, predictor and 0xFFFF)
        out[2] = stepIndex.toByte()
        out[3] = 0

        for (i in 0 until (count ushr 1)) {
            val lo = encodeSample(samples[2 * i])
            val hi = encodeSample(samples[2 * i + 1])
            out[4 + i] = (lo or (hi shl 4)).toByte()
        }
        return out
    }

    companion object {
        private val IMA_INDEX_TABLE = intArrayOf(
            -1, -1, -1, -1, 2, 4, 6, 8,
            -1, -1, -1, -1, 2, 4, 6, 8,
        )

        private val IMA_STEP_TABLE = intArrayOf(
            7, 8, 9, 10, 11, 12, 13, 14,
            16, 17, 19, 21, 23, 25, 28, 31,
            34, 37, 41, 45, 50, 55, 60, 66,
            73, 80, 88, 97, 107, 118, 130, 143,
            157, 173, 190, 209, 230, 253, 279, 307,
            337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411,
            1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
            3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
            7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
            15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
            32767,
        )

        fun decodeMonoBlock(payload: ByteArray): ShortArray {
            require(payload.size >= 4) { "IMA-ADPCM mono payload too short" }
            val stepIdx = payload[2].toInt() and 0xFF
            require(stepIdx <= 88) { "Invalid IMA-ADPCM step index: $stepIdx" }

            val st = ImaAdpcmState(
                predictor = BtmProtocol.readI16Le(payload, 0).toInt(),
                stepIndex = stepIdx,
            )
            val dataBytes = payload.size - 4
            val out = ShortArray(dataBytes * 2)
            for (i in 0 until dataBytes) {
                val packed = payload[4 + i].toInt() and 0xFF
                out[2 * i] = st.decodeNibble(packed and 0x0F)
                out[2 * i + 1] = st.decodeNibble((packed ushr 4) and 0x0F)
            }
            return out
        }
    }
}

/**
 * Clean gain stage (-12 dB .. +18 dB) with transparent soft-knee peak limiter.
 *
 * Below -3.0 dBFS: 100% linear passthrough.
 * Above -3.0 dBFS: smooth C1-continuous asymptotic curve converging strictly below -0.5 dBFS
 * (`0.94406`, `~30,934 / 32,767`) so vocal transients never hard-clip digitally.
 */
class SoftKneeGainLimiter(
    private val kneeLinear: Float = 0.7079458f,    // -3.0 dBFS
    private val ceilingLinear: Float = 0.9440609f, // -0.5 dBFS
) {
    data class ProcessResult(
        val peakQ15: Int,
        val peakDbfs: Float,
        val limiterEngaged: Boolean,
        val clipping: Boolean,
    )

    private val headroom: Float = (ceilingLinear - kneeLinear).coerceAtLeast(0.01f)

    fun processInPlace(samples: ShortArray, count: Int, gainDb: Float): ProcessResult {
        val clampedGainDb = gainDb.coerceIn(MIN_GAIN_DB, MAX_GAIN_DB)
        val gain = 10.0.pow(clampedGainDb / 20.0).toFloat()

        var peakAbs = 0
        var engaged = false

        for (i in 0 until count) {
            val norm = (samples[i].toFloat() / 32_768.0f) * gain
            val mag = abs(norm)
            val limited = if (mag <= kneeLinear) {
                norm
            } else {
                engaged = true
                val excess = mag - kneeLinear
                val shaped = kneeLinear + headroom * (excess / (excess + headroom))
                if (norm < 0f) -shaped else shaped
            }
            val scaled = (limited * 32_767.0f).roundToInt().coerceIn(-32_768, 32_767)
            samples[i] = scaled.toShort()
            val sampleAbs = abs(scaled).coerceAtMost(32_767)
            if (sampleAbs > peakAbs) peakAbs = sampleAbs
        }

        val dbfs = BtmProtocol.peakQ15ToDbfs(peakAbs)
        return ProcessResult(
            peakQ15 = peakAbs,
            peakDbfs = dbfs,
            limiterEngaged = engaged,
            clipping = peakAbs >= (ceilingLinear * 32_767f * 0.99f).roundToInt(),
        )
    }

    companion object {
        const val MIN_GAIN_DB = -12.0f
        const val MAX_GAIN_DB = 18.0f
    }
}

/**
 * Pure-Kotlin, reflection-free Bluetooth RFCOMM reconnect & stale-pairing recovery state machine.
 *
 * Never calls hidden Android reflection APIs (`removeBond()`). Instead:
 * 1. Alternates Secure RFCOMM -> Insecure RFCOMM SPP sockets automatically.
 * 2. Flags `BTM_FLAG_REBIND_REQ` on recovery so camera-side `bt_mic_core` can invoke
 *    Broadcom `BSA_SecRemoveDevice` cleanly.
 * 3. Applies exponential backoff (500 ms .. 8,000 ms) and surfaces a calm, actionable
 *    Bluetooth Settings unpair/re-pair hint when persistent auth/key errors occur.
 */
class StaleBondReconnectPolicy(
    private val initialBackoffMs: Long = 500L,
    private val maxBackoffMs: Long = 8_000L,
    private val staleHintThreshold: Int = 2,
) {
    enum class SocketSecurity { SECURE_RFCOMM, INSECURE_RFCOMM }

    data class Decision(
        val nextSecurity: SocketSecurity,
        val delayMs: Long,
        val sendRebindFlagOnConnect: Boolean,
        val showStaleBondHint: Boolean,
        val statusSummary: String,
    )

    var consecutiveFailures: Int = 0
        private set
    var authFailureStreak: Int = 0
        private set
    var currentBackoffMs: Long = initialBackoffMs
        private set
    var currentSecurity: SocketSecurity = SocketSecurity.SECURE_RFCOMM
        private set
    var pendingRebindFlag: Boolean = false
        private set

    fun onConnected() {
        consecutiveFailures = 0
        authFailureStreak = 0
        currentBackoffMs = initialBackoffMs
    }

    fun consumeRebindFlag(): Boolean {
        val was = pendingRebindFlag
        pendingRebindFlag = false
        return was
    }

    fun requestManualRebind() {
        pendingRebindFlag = true
    }

    fun onConnectOrIoFailure(errorMessage: String?): Decision {
        consecutiveFailures++
        val isAuthOrStale = looksLikeStaleBondError(errorMessage)
        if (isAuthOrStale) {
            authFailureStreak++
            pendingRebindFlag = true
        }

        // Alternate secure <-> insecure RFCOMM on every retry
        currentSecurity = if (currentSecurity == SocketSecurity.SECURE_RFCOMM) {
            SocketSecurity.INSECURE_RFCOMM
        } else {
            SocketSecurity.SECURE_RFCOMM
        }

        val waitMs = currentBackoffMs
        currentBackoffMs = (currentBackoffMs * 2L).coerceAtMost(maxBackoffMs)

        val hint = authFailureStreak >= staleHintThreshold
        val summary = when {
            hint -> "Stale Bluetooth bond detected — retrying insecure SPP; if it persists, forget & re-pair ILCE-7CM2 in Android Bluetooth settings."
            isAuthOrStale -> "Pairing/auth error — switching to ${currentSecurity.name.lowercase()} & requesting camera BSA self-heal (${waitMs} ms)."
            else -> "SPP link dropped — retrying ${currentSecurity.name.lowercase()} in ${waitMs} ms."
        }
        return Decision(
            nextSecurity = currentSecurity,
            delayMs = waitMs,
            sendRebindFlagOnConnect = pendingRebindFlag,
            showStaleBondHint = hint,
            statusSummary = summary,
        )
    }

    fun reset() {
        consecutiveFailures = 0
        authFailureStreak = 0
        currentBackoffMs = initialBackoffMs
        currentSecurity = SocketSecurity.SECURE_RFCOMM
        pendingRebindFlag = false
    }

    companion object {
        private val STALE_TOKENS = listOf(
            "auth", "key", "bond", "pair", "lmp",
            "service discovery failed", "sdp",
            "socket might closed", "connection refused",
        )

        fun looksLikeStaleBondError(message: String?): Boolean {
            if (message.isNullOrBlank()) return false
            val low = message.lowercase()
            return STALE_TOKENS.any { low.contains(it) }
        }
    }
}
