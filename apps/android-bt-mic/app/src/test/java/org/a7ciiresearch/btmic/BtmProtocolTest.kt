package org.a7ciiresearch.btmic

import org.a7ciiresearch.btmic.protocol.BtmAck
import org.a7ciiresearch.btmic.protocol.BtmProtocol
import org.a7ciiresearch.btmic.protocol.ImaAdpcmState
import org.a7ciiresearch.btmic.protocol.SoftKneeGainLimiter
import org.a7ciiresearch.btmic.protocol.StaleBondReconnectPolicy
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.log10
import kotlin.math.roundToInt
import kotlin.math.sin

class BtmProtocolTest {

    private fun ByteArray.toHex(): String = joinToString("") { "%02x".format(it) }

    @Test
    fun crc16CcittStandardVectorsMatchC() {
        val vec = "123456789".toByteArray(Charsets.US_ASCII)
        assertEquals(0x29B1, BtmProtocol.crc16Ccitt(vec))
        assertEquals(0xFFFF, BtmProtocol.crc16Ccitt(ByteArray(0)))

        val inc = BtmProtocol.crc16Update(
            BtmProtocol.crc16Update(0xFFFF, vec, 0, 4),
            vec,
            4,
            5,
        )
        assertEquals(0x29B1, inc)

        val flipped = vec.copyOf()
        flipped[4] = (flipped[4].toInt() xor 1).toByte()
        assertTrue(BtmProtocol.crc16Ccitt(flipped) != 0x29B1)
    }

    @Test
    fun bitExactParityWithCameraCGoldenVectors() {
        // Exact same 16-sample vector verified by tools/tests/test_bt_mic_v1.c on x86_64 & QEMU AArch64!
        val samples = shortArrayOf(
            0, 1200, 3400, 7800, 14500, 22000, 29000, 32000,
            24000, 11000, -4000, -16000, -28000, -32768, -12000, 2500,
        )
        val enc = ImaAdpcmState(0, 0)
        val payload = enc.encodeMonoBlock(samples)
        assertEquals("000000007077777767cf9b26", payload.toHex())

        val decoded = ImaAdpcmState.decodeMonoBlock(payload)
        val expectedDec = shortArrayOf(
            0, 11, 41, 104, 240, 533, 1164, 2521,
            5431, 10836, -214, -14428, -27805, -32768, -12237, 1753,
        )
        assertArrayEquals(expectedDec, decoded)

        val frame = BtmProtocol.encodeFrame(
            seq = 42,
            flags = BtmProtocol.FLAG_IMA_ADPCM,
            peakQ15 = 32000,
            payload = payload,
        )
        assertEquals(
            "42544d312a001000e0010c00007dbe7e000000007077777767cf9b26",
            frame.toHex(),
        )

        val ackWire = BtmProtocol.encodeAck(
            BtmAck(
                statusFlags = BtmProtocol.STAT_CONNECTED or
                    BtmProtocol.STAT_RECORDING or
                    BtmProtocol.STAT_STALE_BOND_HEALED,
                underrunCount = 3,
                bufferFillMs = 32,
                peakDbfsAbs = 6,
            )
        )
        assertEquals("425441310b0003002006d0b3", ackWire.toHex())
        val parsedAck = BtmProtocol.decodeAck(ackWire)
        assertNotNull(parsedAck)
        assertTrue(parsedAck!!.isConnected)
        assertTrue(parsedAck.isRecording)
        assertTrue(parsedAck.staleBondHealed)
        assertEquals(3, parsedAck.underrunCount)
        assertEquals(32, parsedAck.bufferFillMs)
        assertEquals(6, parsedAck.peakDbfsAbs)
    }

    @Test
    fun btm1RoundTripBothImaAdpcmAndRawPcm16() {
        val pcm = ShortArray(480) { i ->
            (20_000.0 * sin(2.0 * PI * 1000.0 * i / 48_000.0)).roundToInt().toShort()
        }

        // IMA-ADPCM 10ms mono = 244 B payload, 260 B wire frame
        val enc = ImaAdpcmState(pcm[0].toInt(), 48)
        val imaPay = enc.encodeMonoBlock(pcm)
        assertEquals(244, imaPay.size)
        val imaFrame = BtmProtocol.encodeFrame(100, BtmProtocol.FLAG_IMA_ADPCM, 20_000, imaPay)
        assertEquals(260, imaFrame.size)
        val parsedIma = BtmProtocol.decodeFrame(imaFrame)
        assertNotNull(parsedIma)
        assertEquals(100, parsedIma!!.seq)
        val decIma = ImaAdpcmState.decodeMonoBlock(parsedIma.payload)
        var sigPow = 0.0
        var errPow = 0.0
        for (i in pcm.indices) {
            val s = pcm[i].toDouble()
            val e = decIma[i].toDouble() - s
            sigPow += s * s
            errPow += e * e
        }
        val snrDb = 10.0 * log10(sigPow / (errPow + 1.0))
        assertTrue("Expected SNR > 35 dB, got $snrDb", snrDb > 35.0)

        // Raw PCM16 10ms mono = 960 B payload, 976 B wire frame
        val rawPay = BtmProtocol.encodePcm16MonoPayload(pcm)
        assertEquals(960, rawPay.size)
        val rawFrame = BtmProtocol.encodeFrame(101, 0, 20_000, rawPay)
        assertEquals(976, rawFrame.size)
        val parsedRaw = BtmProtocol.decodeFrame(rawFrame)
        assertNotNull(parsedRaw)
        assertArrayEquals(rawPay, parsedRaw!!.payload)

        // Single-bit tamper must fail CRC verification
        val tampered = rawFrame.copyOf()
        tampered[200] = (tampered[200].toInt() xor 0x40).toByte()
        assertNull(BtmProtocol.decodeFrame(tampered))
    }

    @Test
    fun softKneeLimiterEnforcesCeilingAndPreservesQuietLinearity() {
        val limiter = SoftKneeGainLimiter()

        // Quiet signal (-18 dBFS) at 0 dB gain passes through 100% transparently
        val quiet = shortArrayOf(0, 1000, -1000, 4000, -4000)
        val origQuiet = quiet.copyOf()
        val resQuiet = limiter.processInPlace(quiet, quiet.size, 0.0f)
        assertFalse(resQuiet.limiterEngaged)
        assertFalse(resQuiet.clipping)
        for (i in quiet.indices) {
            assertTrue(abs(quiet[i] - origQuiet[i]) <= 1)
        }

        // Hot signal with +18 dB boost must NEVER clip past -0.5 dBFS ceiling (30,935)
        val hot = shortArrayOf(28_000, -28_000, 32_767, -32_768)
        val resHot = limiter.processInPlace(hot, hot.size, 18.0f)
        assertTrue(resHot.limiterEngaged)
        assertTrue("Peak ${resHot.peakQ15} exceeded soft-knee ceiling", resHot.peakQ15 <= 30_950)
        assertTrue(hot[0] > 0 && hot[1] < 0 && hot[2] > 0 && hot[3] < 0)
    }

    @Test
    fun staleBondReconnectPolicyEscalatesAndRecoversCleanly() {
        val policy = StaleBondReconnectPolicy()

        // Failure #1: auth error -> switches SECURE -> INSECURE, queues rebind flag, 500 ms backoff
        val d1 = policy.onConnectOrIoFailure("read failed, socket might closed or timeout")
        assertEquals(StaleBondReconnectPolicy.SocketSecurity.INSECURE_RFCOMM, d1.nextSecurity)
        assertEquals(500L, d1.delayMs)
        assertTrue(d1.sendRebindFlagOnConnect)
        assertFalse(d1.showStaleBondHint)

        // Failure #2: auth error -> switches INSECURE -> SECURE, 1000 ms backoff, surfaces stale-bond hint
        val d2 = policy.onConnectOrIoFailure("Authentication failed / key missing")
        assertEquals(StaleBondReconnectPolicy.SocketSecurity.SECURE_RFCOMM, d2.nextSecurity)
        assertEquals(1000L, d2.delayMs)
        assertTrue(d2.showStaleBondHint)

        // Exponential backoff caps at 8000 ms
        var lastDelay = d2.delayMs
        repeat(6) {
            lastDelay = policy.onConnectOrIoFailure("Service discovery failed").delayMs
        }
        assertEquals(8000L, lastDelay)

        // Successful connect resets streak & backoff while preserving pending rebind flag until consumed
        policy.onConnected()
        assertEquals(0, policy.consecutiveFailures)
        assertEquals(500L, policy.currentBackoffMs)
        assertTrue(policy.consumeRebindFlag())
        assertFalse(policy.consumeRebindFlag())
    }
}
