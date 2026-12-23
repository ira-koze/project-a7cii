/*
 * test_bt_mic_v1.c — Comprehensive Host x86_64 & QEMU AArch64 Cortex-A53 Unit Test Suite
 *                    for Wave 26 Bluetooth Wireless Mic Core (`bt_mic_core.{h,c}`).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 */
#define HOST_TEST 1
#include "bt_mic_core.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

/* Deterministic 1 kHz / 440 Hz tone generator (host test harness only) */
static void gen_sine_i16(btm_i16 *out, btm_u32 n, double freq_hz, double amp, double phase0) {
    btm_u32 i;
    const double two_pi = 6.2831853071795864769;
    for (i = 0u; i < n; i++) {
        double v = amp * sin(phase0 + two_pi * freq_hz * (double)i / 48000.0);
        if (v > 32767.0) v = 32767.0;
        if (v < -32768.0) v = -32768.0;
        out[i] = (btm_i16)llround(v);
    }
}

/* 1. CRC-16/CCITT-FALSE vectors & incremental equivalence */
static void test_crc16(void) {
    static const btm_u8 vec[] = "123456789";
    btm_u16 crc_full = btm_crc16_ccitt(vec, 9u);
    btm_u16 crc_inc  = btm_crc16_update(0xFFFFu, vec, 4u);
    crc_inc = btm_crc16_update(crc_inc, vec + 4, 5u);

    CHECK(crc_full == 0x29B1u, "CRC-16/CCITT-FALSE('123456789') == 0x29B1");
    CHECK(crc_inc == 0x29B1u, "Incremental CRC-16 update matches single-shot");
    CHECK(btm_crc16_ccitt(vec, 0u) == 0xFFFFu, "CRC-16 empty input == 0xFFFF");

    /* Single-bit flip must change CRC */
    {
        btm_u8 flipped[9];
        memcpy(flipped, vec, 9u);
        flipped[4] ^= 0x01u;
        CHECK(btm_crc16_ccitt(flipped, 9u) != crc_full, "CRC-16 detects single-bit flip");
    }
}

/* 2. Pure-integer Q8.8 dBFS meter accuracy vs IEEE-754 float reference */
static void test_dbfs_meter(void) {
    static const btm_u16 pts[] = { 1u, 16u, 100u, 1024u, 3277u, 8192u, 16384u, 23170u, 32440u, 32767u };
    size_t i;

    CHECK(btm_peak_q15_to_dbfs_q8(0u) == (btm_i16)(-96 * 256), "dBFS(0) == -96.00 dBFS");
    CHECK(btm_dbfs_q8_to_abs_u8(btm_peak_q15_to_dbfs_q8(0u)) == 96u, "abs_u8(-96 dBFS) == 96");
    CHECK(btm_peak_q15_to_dbfs_q8(32767u) == 0, "dBFS(32767) == 0.00 dBFS");
    CHECK(btm_dbfs_q8_to_abs_u8(0) == 0u, "abs_u8(0 dBFS) == 0");

    for (i = 0; i < sizeof(pts) / sizeof(pts[0]); i++) {
        btm_i16 q8 = btm_peak_q15_to_dbfs_q8(pts[i]);
        double got = (double)q8 / 256.0;
        double ref = 20.0 * log10((double)pts[i] / 32768.0);
        if (pts[i] == 32767u) ref = 0.0;
        CHECK(fabs(got - ref) < 0.15, "Pure-integer dBFS Q8.8 within 0.15 dB of float ref");
    }
}

/* 3. IMA-ADPCM 4:1 codec (Mono 480->244 B + Stereo 480->488 B + SNR + Self-Sync + Bounds) */
static void test_ima_adpcm(void) {
    btm_i16 mono_in[480];
    btm_i16 stereo_out[480 * 2];
    btm_u8  payload[512];
    btm_ima_state_t enc;
    btm_i32 enc_bytes;
    btm_i32 dec_frames;
    double sig_pow = 0.0, err_pow = 0.0;
    btm_u32 i;

    /* Known deterministic 16-sample cross-language golden vector */
    {
        static const btm_i16 golden_in[16] = {
            0, 1200, 3400, 7800, 14500, 22000, 29000, 32000,
            24000, 11000, -4000, -16000, -28000, -32768, -12000, 2500
        };
        btm_u8 gpay[16];
        btm_i16 gdec[32];
        btm_ima_state_t gs;
        btm_ima_init(&gs, 0, 0u);
        CHECK(btm_ima_encode_mono_block(&gs, golden_in, 16u, gpay, sizeof(gpay)) == 12,
              "Golden 16-sample mono IMA block == 12 bytes (4 hdr + 8 nibbles)");
        CHECK(btm_ima_decode_mono_block_to_stereo(gpay, 12u, gdec, 16u) == 16,
              "Golden 16-sample mono IMA decode == 16 stereo frames");
        /* Dual-mono check */
        for (i = 0u; i < 16u; i++) {
            CHECK(gdec[i * 2u] == gdec[i * 2u + 1u], "Mono IMA decode expands to exact dual-mono L==R");
        }
        /* Encoder's final predictor must match decoder's final sample bit-for-bit */
        CHECK(gs.predictor == (btm_i32)gdec[15 * 2u],
              "IMA encoder final predictor matches decoder final sample bit-for-bit");
    }

    /* 480-sample (10 ms @ 48 kHz) mono block = exact 244 bytes (195.2 kbps) */
    gen_sine_i16(mono_in, 480u, 1000.0, 22000.0, 0.0);
    btm_ima_init(&enc, mono_in[0], 32u);
    enc_bytes = btm_ima_encode_mono_block(&enc, mono_in, 480u, payload, sizeof(payload));
    CHECK(enc_bytes == 244, "480-sample 10ms mono IMA-ADPCM payload == 244 B");

    dec_frames = btm_ima_decode_mono_block_to_stereo(payload, (btm_u32)enc_bytes, stereo_out, 480u);
    CHECK(dec_frames == 480, "Decoded mono IMA block produces exact 480 stereo frames");
    for (i = 0u; i < 480u; i++) {
        double s = (double)mono_in[i];
        double e = (double)stereo_out[i * 2u] - s;
        sig_pow += s * s;
        err_pow += e * e;
        if (stereo_out[i * 2u] != stereo_out[i * 2u + 1u]) {
            CHECK(0, "Dual-mono L != R");
            break;
        }
    }
    {
        double snr_db = 10.0 * log10(sig_pow / (err_pow + 1.0));
        CHECK(snr_db > 29.0, "Mono IMA-ADPCM 1 kHz cold-start block SNR > 29 dB");
    }
    /* Steady-state block 2 (continuous IMA state): verify > 37 dB SNR */
    {
        btm_i16 mono_b2[480];
        double sp2 = 0.0, ep2 = 0.0;
        gen_sine_i16(mono_b2, 480u, 1000.0, 22000.0, 480.0 * 6.2831853071795864769 * 1000.0 / 48000.0);
        enc_bytes = btm_ima_encode_mono_block(&enc, mono_b2, 480u, payload, sizeof(payload));
        CHECK(enc_bytes == 244, "Steady-state block 2 IMA payload == 244 B");
        dec_frames = btm_ima_decode_mono_block_to_stereo(payload, 244u, stereo_out, 480u);
        CHECK(dec_frames == 480, "Steady-state block 2 decode == 480 frames");
        for (i = 0u; i < 480u; i++) {
            double s = (double)mono_b2[i];
            double e = (double)stereo_out[i * 2u] - s;
            sp2 += s * s;
            ep2 += e * e;
        }
        CHECK(10.0 * log10(sp2 / (ep2 + 1.0)) > 37.0, "Mono IMA-ADPCM 1 kHz steady-state SNR > 37 dB");
    }

    /* Packet-loss self-sync: encode 3 consecutive blocks, drop block #2, verify block #3 decodes cleanly */
    {
        btm_i16 b1[480], b2[480], b3[480];
        btm_u8 p1[244], p2[244], p3[244];
        btm_i16 d3[480 * 2];
        double sp3 = 0.0, ep3 = 0.0;
        const double w = 6.2831853071795864769 * 1000.0 / 48000.0;
        gen_sine_i16(b1, 480u, 1000.0, 20000.0, 0.0);
        gen_sine_i16(b2, 480u, 1000.0, 20000.0, w * 480.0);
        gen_sine_i16(b3, 480u, 1000.0, 20000.0, w * 960.0);
        btm_ima_init(&enc, 0, 0u);
        CHECK(btm_ima_encode_mono_block(&enc, b1, 480u, p1, sizeof(p1)) == 244, "Self-sync block 1");
        CHECK(btm_ima_encode_mono_block(&enc, b2, 480u, p2, sizeof(p2)) == 244, "Self-sync block 2");
        CHECK(btm_ima_encode_mono_block(&enc, b3, 480u, p3, sizeof(p3)) == 244, "Self-sync block 3");
        /* Decode block 3 directly without ever seeing block 1 or block 2 */
        CHECK(btm_ima_decode_mono_block_to_stereo(p3, 244u, d3, 480u) == 480, "Decode block 3 standalone");
        for (i = 0u; i < 480u; i++) {
            double s = (double)b3[i];
            double e = (double)d3[i * 2u] - s;
            sp3 += s * s;
            ep3 += e * e;
        }
        CHECK(10.0 * log10(sp3 / (ep3 + 1.0)) > 35.0, "Dropped packet #2 has zero drift impact on block #3 (SNR > 35 dB)");
    }

    /* Stereo IMA-ADPCM 480 frames = exact 488 B with independent L (440 Hz) and R (1 kHz) */
    {
        btm_i16 st_in[480 * 2], st_dec[480 * 2], ch_l[480], ch_r[480];
        btm_ima_state_t el, er;
        double sl = 0.0, elp = 0.0, sr = 0.0, erp = 0.0;
        gen_sine_i16(ch_l, 480u, 440.0, 18000.0, 0.0);
        gen_sine_i16(ch_r, 480u, 1000.0, 18000.0, 1.0);
        for (i = 0u; i < 480u; i++) {
            st_in[2u * i]      = ch_l[i];
            st_in[2u * i + 1u] = ch_r[i];
        }
        btm_ima_init(&el, ch_l[0], 32u);
        btm_ima_init(&er, ch_r[0], 32u);
        enc_bytes = btm_ima_encode_stereo_block(&el, &er, st_in, 480u, payload, sizeof(payload));
        CHECK(enc_bytes == 488, "480-frame stereo IMA-ADPCM payload == 488 B");
        dec_frames = btm_ima_decode_stereo_block(payload, (btm_u32)enc_bytes, st_dec, 480u);
        CHECK(dec_frames == 480, "Stereo IMA decode == 480 frames");
        for (i = 0u; i < 480u; i++) {
            double dl = (double)st_dec[2u * i] - (double)ch_l[i];
            double dr = (double)st_dec[2u * i + 1u] - (double)ch_r[i];
            sl += (double)ch_l[i] * (double)ch_l[i];
            sr += (double)ch_r[i] * (double)ch_r[i];
            elp += dl * dl;
            erp += dr * dr;
        }
        CHECK(10.0 * log10(sl / (elp + 1.0)) > 34.0, "Stereo IMA L channel SNR > 34 dB");
        CHECK(10.0 * log10(sr / (erp + 1.0)) > 34.0, "Stereo IMA R channel SNR > 34 dB");
    }

    /* Invalid step_index > 88 rejected */
    payload[2] = 89u;
    CHECK(btm_ima_decode_mono_block_to_stereo(payload, 244u, stereo_out, 480u) == BTM_ERR_BAD_FORMAT,
          "Mono IMA rejects step_index > 88");
}

/* 4. Streaming resynchronizing BTM1 parser + BTA1 ack */
typedef struct parser_capture {
    btm_u32 count;
    btm_u16 seqs[16];
    btm_u16 flags[16];
    btm_u16 lens[16];
} parser_capture_t;

static void on_cap_frame(const btm_frame_hdr_t *hdr, const btm_u8 *payload, void *ctx) {
    parser_capture_t *c = (parser_capture_t *)ctx;
    (void)payload;
    if (c->count < 16u) {
        c->seqs[c->count]  = hdr->seq;
        c->flags[c->count] = hdr->flags;
        c->lens[c->count]  = hdr->payload_bytes;
    }
    c->count++;
}

static void test_parser_and_ack(void) {
    btm_parser_t p;
    parser_capture_t cap;
    btm_u8 f1[BTM_MAX_FRAME_BYTES];
    btm_u8 f2[BTM_MAX_FRAME_BYTES];
    btm_u8 f3[BTM_MAX_FRAME_BYTES];
    btm_u8 stream[4096];
    btm_u8 pay1[244];
    btm_i16 pcm_in[480];
    btm_ima_state_t ima;
    btm_i32 n1, n2, n3;
    btm_u32 off = 0u;
    btm_u32 pos;

    gen_sine_i16(pcm_in, 480u, 800.0, 15000.0, 0.0);
    btm_ima_init(&ima, 0, 0u);
    CHECK(btm_ima_encode_mono_block(&ima, pcm_in, 480u, pay1, sizeof(pay1)) == 244, "Build IMA payload");

    n1 = btm_encode_frame(65535u, BTM_FLAG_IMA_ADPCM, 480u, 15000u, pay1, 244u, f1, sizeof(f1));
    n2 = btm_encode_frame(0u,     BTM_FLAG_KEEPALIVE, 480u, 0u,     NULL, 0u,   f2, sizeof(f2));
    n3 = btm_encode_frame(3u,     BTM_FLAG_MUTED | BTM_FLAG_REBIND_REQ, 480u, 0u, NULL, 0u, f3, sizeof(f3));
    CHECK(n1 == 260 && n2 == 16 && n3 == 16, "Encoded frame lengths exact (260, 16, 16)");

    /* Construct hostile byte stream:
     *   - 7 bytes garbage
     *   - false "BTM1" with bogus sample rate (999) + 12 bytes
     *   - valid f1 (seq=65535)
     *   - corrupted copy of f2 (1-bit CRC error) immediately followed by valid f2 (seq=0)
     *   - false "BTM1" whose bogus payload overlaps valid f3 (seq=3)!
     */
    memset(stream, 0xAA, sizeof(stream));
    off = 7u;
    memcpy(stream + off, "BTM1\x01\x00\x00\x00\xe7\x03\x10\x00\x00\x00\x00\x00", 16u);
    off += 16u;
    memcpy(stream + off, f1, (size_t)n1);
    off += (btm_u32)n1;
    memcpy(stream + off, f2, (size_t)n2);
    stream[off + 5] ^= 0x80u; /* break CRC */
    off += (btm_u32)n2;
    memcpy(stream + off, f2, (size_t)n2);
    off += (btm_u32)n2;
    /* False "BTM1" header claiming valid 480 rate + 64-byte raw PCM16 payload, with valid f3 embedded INSIDE its fake payload! */
    stream[off + 0] = 'B'; stream[off + 1] = 'T'; stream[off + 2] = 'M'; stream[off + 3] = '1';
    stream[off + 4] = 99;  stream[off + 5] = 0;
    stream[off + 6] = 0;   stream[off + 7] = 0;
    stream[off + 8] = 0xE0; stream[off + 9] = 0x01; /* 480 */
    stream[off + 10] = 64; stream[off + 11] = 0;
    stream[off + 12] = 0;  stream[off + 13] = 0;
    stream[off + 14] = 0xDE; stream[off + 15] = 0xAD;
    off += 16u; /* Valid f3 sits inside the 64-byte fake payload window! */
    memcpy(stream + off, f3, (size_t)n3);
    off += (btm_u32)n3;
    /* Trailing padding so false frame's 80-byte wait completes and fails CRC, then parser rescans byte+1 and finds f3 */
    off += 96u;

    /* Feed 1 byte at a time! */
    btm_parser_init(&p);
    memset(&cap, 0, sizeof(cap));
    for (pos = 0u; pos < off; pos++) {
        (void)btm_parser_feed(&p, &stream[pos], 1u, on_cap_frame, &cap);
    }

    CHECK(cap.count == 3u, "Byte-by-byte hostile stream recovers all 3 valid frames");
    CHECK(cap.seqs[0] == 65535u && cap.seqs[1] == 0u && cap.seqs[2] == 3u,
          "Recovered frame sequence numbers exact (65535 -> 0 -> 3)");
    CHECK(p.frames_ok == 3u, "Parser frames_ok == 3");
    CHECK(p.crc_errors >= 2u, "Parser detected both corrupted f2 and false overlapping BTM1 CRC");
    CHECK(p.header_errors >= 1u, "Parser rejected bogus sample_rate header");
    CHECK(p.seq_gaps == 2u, "Wrap-around 65535->0 has 0 gap; 0->3 has exact gap == 2");

    /* BTA1 12-byte downlink ack round-trip & tamper detection */
    {
        btm_ack_t in_ack, out_ack;
        btm_u8 wire[BTA_ACK_BYTES];
        in_ack.status_flags   = BTA_STAT_CONNECTED | BTA_STAT_RECORDING | BTA_STAT_STALE_BOND_HEALED | BTA_STAT_ADPCM_ACTIVE;
        in_ack.underrun_count = 7u;
        in_ack.buffer_fill_ms = 34u;
        in_ack.peak_dbfs_abs  = 12u;

        CHECK(btm_encode_ack(&in_ack, wire) == 12, "BTA1 encode returns 12 bytes");
        CHECK(memcmp(wire, "BTA1", 4u) == 0, "BTA1 magic exact");
        CHECK(btm_decode_ack(wire, &out_ack) == BTM_OK, "BTA1 decode succeeds");
        CHECK(out_ack.status_flags == in_ack.status_flags &&
              out_ack.underrun_count == 7u &&
              out_ack.buffer_fill_ms == 34u &&
              out_ack.peak_dbfs_abs == 12u, "BTA1 round-trip fields bit-exact");

        wire[8] ^= 0x01u;
        CHECK(btm_decode_ack(wire, &out_ack) == BTM_ERR_BAD_CRC, "BTA1 detects CRC corruption");
        wire[0] = 'X';
        CHECK(btm_decode_ack(wire, &out_ack) == BTM_ERR_BAD_FORMAT, "BTA1 detects bad magic");
    }
}

/* 5. SPSC 48 kHz Jitter Ring Buffer + CdLpcmPinSender 0x1800-Byte Slot + Micro-PLC + Drift Comp */
static void test_ring_plc_and_drift(void) {
    btm_ring_t r;
    btm_i16 slot_buf[BTM_LPCM_SLOT_FRAMES * 2u];
    btm_slot_telemetry_t telem;
    btm_i16 in_mono[480];
    btm_u32 slot, i;

    CHECK(sizeof(slot_buf) == BTM_LPCM_SLOT_BYTES, "Slot buffer == exact 0x1800 B (6,144 B)");

    btm_ring_init(&r, BTM_DEFAULT_TARGET_FRAMES); /* 32 ms = 1536 frames target cushion */

    /* Before primed (only 1440 frames = 30 ms < 1536+1536=3072): outputs clean silence, 0 underrun */
    gen_sine_i16(in_mono, 480u, 1000.0, 20000.0, 0.0);
    for (i = 0u; i < 3u; i++) {
        CHECK(btm_ring_push_mono_as_stereo(&r, in_mono, 480u) == 480u, "Pre-prime push 480");
    }
    CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 0u,
          "Pre-primed slot pull returns 0 real frames (silent wait)");
    CHECK(telem.peak_q15 == 0u && telem.plc_applied == 0u && r.underrun_count == 0u,
          "Pre-primed silence does not false-trigger underrun");

    /* Push enough to reach prime threshold (3072 frames = 64 ms = 32 ms slot + 32 ms cushion) */
    btm_ring_reset(&r);
    {
        btm_i32 seq_val = 1;
        /* Prime with 3072 ramping frames */
        for (i = 0u; i < 3072u; i++) {
            btm_i16 s = (btm_i16)((seq_val++ * 7) & 0x3FFF);
            (void)btm_ring_push_mono_as_stereo(&r, &s, 1u);
        }

        /* Stream 24 full 32 ms slots (36,864 frames > 3x ring wrap-around!) bit-exact */
        btm_i32 expect_val = 1;
        for (slot = 0u; slot < 24u; slot++) {
            btm_u32 got = btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem);
            CHECK(got == BTM_LPCM_SLOT_FRAMES, "Steady-state slot pulls exact 1536 frames");
            CHECK(telem.drift_adj == 0 && telem.plc_applied == 0u,
                  "Steady-state 32ms cushion has 0 drift adj and 0 PLC");
            for (i = 0u; i < BTM_LPCM_SLOT_FRAMES; i++) {
                btm_i16 exp_s = (btm_i16)((expect_val++ * 7) & 0x3FFF);
                if (slot_buf[i * 2u] != exp_s || slot_buf[i * 2u + 1u] != exp_s) {
                    CHECK(0, "Ring wrap-around sample mismatch");
                    break;
                }
            }
            /* Feed next 1536 frames to hold 32 ms cushion steady */
            for (i = 0u; i < BTM_LPCM_SLOT_FRAMES; i++) {
                btm_i16 s = (btm_i16)((seq_val++ * 7) & 0x3FFF);
                (void)btm_ring_push_mono_as_stereo(&r, &s, 1u);
            }
        }
        CHECK(r.underrun_count == 0u && r.overrun_frames == 0u, "24-slot wrap-around: 0 underrun, 0 overrun");
    }

    /* Micro-PLC smooth fade-to-silence on abrupt packet loss (NO hard click/step to zero!) */
    btm_ring_reset(&r);
    {
        btm_i16 dc_hot[3400]; /* 3400 frames (> 3072 prime), then drain down to partial slot */
        btm_i16 prev_s;
        btm_u32 max_step = 0u;
        for (i = 0u; i < 3400u; i++) dc_hot[i] = 24000;
        CHECK(btm_ring_push_mono_as_stereo(&r, dc_hot, 3400u) == 3400u, "Push 3400 hot frames");
        /* Pull slot 1 (1536) -> leaves 1864; pull slot 2 sees post_fill=328 < 1152 -> low-drift dup consumes 1535 -> leaves 329! */
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 1536u, "PLC setup slot 1");
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 1535u && telem.drift_adj == 1,
              "PLC setup slot 2 engages gentle +1 drift dup as buffer approaches underrun");
        /* Slot 3 only has 329 real frames -> remaining 1207 frames MUST smoothly decay from 24000 to 0! */
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 329u,
              "PLC slot consumes 329 real frames and fades remaining 1207");
        CHECK(telem.plc_applied == 1u && r.underrun_count == 1u && r.plc_frames == 1207u,
              "PLC telemetry and underrun_count exact");
        prev_s = slot_buf[328u * 2u];
        for (i = 329u; i < BTM_LPCM_SLOT_FRAMES; i++) {
            btm_i16 cur = slot_buf[i * 2u];
            btm_u32 step = (btm_u32)((prev_s >= cur) ? (prev_s - cur) : (cur - prev_s));
            if (step > max_step) max_step = step;
            if (cur < 0 || cur > prev_s) {
                CHECK(0, "PLC fade must be strictly non-increasing toward 0");
                break;
            }
            prev_s = cur;
        }
        CHECK(max_step < 600u, "Micro-PLC max inter-sample delta < 600 (zero click/pop from 24000)");
        CHECK(slot_buf[(BTM_LPCM_SLOT_FRAMES - 1u) * 2u] == 0, "Micro-PLC reaches exact 0 cleanly");
    }

    /* Gentle zero-crossing drift compensation: High (> 80 ms) drops 1; Low (< 24 ms) dups 1 */
    btm_ring_reset(&r);
    {
        btm_i16 sine_big[6000];
        gen_sine_i16(sine_big, 6000u, 1000.0, 20000.0, 0.0);
        CHECK(btm_ring_push_mono_as_stereo(&r, sine_big, 6000u) == 6000u, "Push 6000 frames (125 ms)");
        /* Post-fill = 6000 - 1536 = 4464 > 3840 (80 ms high watermark) -> drop 1 sample (consume 1537) */
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 1537u,
              "High-watermark drift compensation drops 1 sample (consumes 1537)");
        CHECK(telem.drift_adj == -1 && r.drift_dropped == 1u, "drift_adj == -1 recorded");

        /* Now drain until post-fill < 24 ms (1152 frames): pull 2 more slots to get avail ~ 1391? Let's set exact */
        btm_ring_reset(&r);
        CHECK(btm_ring_push_mono_as_stereo(&r, sine_big, 3100u) == 3100u, "Prime for low-drift test");
        /* First pull consumes 1536 -> avail = 1564; push 600 -> avail = 2164 (post-fill = 628 < 1152 = 24 ms!) */
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 1536u, "Prime pull");
        CHECK(btm_ring_push_mono_as_stereo(&r, sine_big, 600u) == 600u, "Push 600 frames");
        CHECK(btm_fill_lpcm_slot(&r, slot_buf, BTM_LPCM_SLOT_FRAMES, &telem) == 1535u,
              "Low-watermark drift compensation duplicates 1 zero-crossing sample (consumes 1535)");
        CHECK(telem.drift_adj == 1 && r.drift_duped == 1u, "drift_adj == +1 recorded");
    }

    /* Overrun protection when pushing > 12,288 frames */
    btm_ring_reset(&r);
    {
        btm_i16 zeros[1024];
        btm_u32 pushed = 0u;
        memset(zeros, 0, sizeof(zeros));
        for (i = 0u; i < 14u; i++) {
            pushed += btm_ring_push_mono_as_stereo(&r, zeros, 1024u);
        }
        CHECK(pushed == BTM_RING_FRAMES, "Ring caps at exact 12,288 frames (256 ms)");
        CHECK(r.overrun_frames == (14u * 1024u - BTM_RING_FRAMES), "Overrun frames counted accurately");
    }
}

/* 6. Broadcom BSA Stale-Pairing Self-Heal FSM */
static void test_bsa_stale_bond_fsm(void) {
    btm_bt_fsm_t fsm;
    static const btm_u8 peer[6] = { 0xA4, 0x50, 0x46, 0x11, 0x22, 0x33 };
    btm_u32 act;

    btm_fsm_init(&fsm);
    CHECK(fsm.state == BTM_FSM_IDLE, "FSM starts IDLE");

    act = btm_fsm_step(&fsm, BTM_EV_START, 100u, NULL);
    CHECK(act == BTM_ACT_DG_ENABLE_LISTEN && fsm.state == BTM_FSM_LISTENING,
          "START -> LISTENING with BTM_ACT_DG_ENABLE_LISTEN");

    /* Stale bond AUTH_FAIL on peer triggers BSA_SecRemoveDevice once! */
    act = btm_fsm_step(&fsm, BTM_EV_AUTH_FAIL, 500u, peer);
    CHECK(act == BTM_ACT_SEC_REMOVE_DEVICE && fsm.state == BTM_FSM_BSA_SEC_REMOVE_DEV,
          "AUTH_FAIL -> BSA_SEC_REMOVE_DEV emitting BTM_ACT_SEC_REMOVE_DEVICE");
    CHECK(memcmp(fsm.peer_bd_addr, peer, 6u) == 0, "Peer BD_ADDR captured for BSA_SecRemoveDevice");

    /* Removal completes -> RE_LISTEN with 500 ms backoff */
    act = btm_fsm_step(&fsm, BTM_EV_SEC_REMOVE_DONE, 600u, NULL);
    CHECK(act == BTM_ACT_NONE && fsm.state == BTM_FSM_RE_LISTEN, "SEC_REMOVE_DONE -> RE_LISTEN");
    CHECK(fsm.stale_bonds_healed_total == 1u && fsm.stale_bond_healed_flag == 1u,
          "Stale bond healed counter & telemetry flag set");

    /* Tick before deadline does nothing */
    act = btm_fsm_step(&fsm, BTM_EV_TICK, 1099u, NULL);
    CHECK(act == BTM_ACT_NONE && fsm.state == BTM_FSM_RE_LISTEN, "Tick before backoff stays RE_LISTEN");

    /* Tick at deadline re-opens SPP listen cleanly */
    act = btm_fsm_step(&fsm, BTM_EV_TICK, 1100u, NULL);
    CHECK(act == BTM_ACT_DG_REOPEN_LISTEN && fsm.state == BTM_FSM_LISTENING,
          "Tick at deadline emits BTM_ACT_DG_REOPEN_LISTEN -> LISTENING");

    /* Peer reconnects cleanly -> STREAMING */
    act = btm_fsm_step(&fsm, BTM_EV_SPP_OPEN, 1250u, peer);
    CHECK(act == BTM_ACT_NONE && fsm.state == BTM_FSM_STREAMING, "SPP_OPEN -> STREAMING");

    /* Stream timeout after 3000 ms of silence -> RE_LISTEN + reopen */
    act = btm_fsm_step(&fsm, BTM_EV_TICK, 4249u, NULL);
    CHECK(fsm.state == BTM_FSM_STREAMING, "No timeout at 2999 ms");
    act = btm_fsm_step(&fsm, BTM_EV_TICK, 4250u, NULL);
    CHECK(act == BTM_ACT_DG_REOPEN_LISTEN && fsm.state == BTM_FSM_RE_LISTEN,
          "3000 ms silence triggers clean RE_LISTEN");

    /* Exponential backoff caps at 8000 ms across repeated failures without runaway heal loop */
    act = btm_fsm_step(&fsm, BTM_EV_KEY_MISSING, 5000u, peer);
    CHECK(act == BTM_ACT_SEC_REMOVE_DEVICE, "KEY_MISSING within budget triggers heal #1");
    (void)btm_fsm_step(&fsm, BTM_EV_SEC_REMOVE_FAIL, 5100u, NULL);
    act = btm_fsm_step(&fsm, BTM_EV_LMP_TIMEOUT, 5200u, peer);
    CHECK(act == BTM_ACT_SEC_REMOVE_DEVICE, "LMP_TIMEOUT triggers heal #2 (budget max=2)");
    (void)btm_fsm_step(&fsm, BTM_EV_SEC_REMOVE_FAIL, 5300u, NULL);
    act = btm_fsm_step(&fsm, BTM_EV_AUTH_FAIL, 5400u, peer);
    CHECK(act == BTM_ACT_NONE && fsm.state == BTM_FSM_RE_LISTEN,
          "3rd rapid error inside cooldown backs off cleanly instead of infinite remove loop");

    /* Stop cleans up cleanly */
    act = btm_fsm_step(&fsm, BTM_EV_STOP, 6000u, NULL);
    CHECK(act == BTM_ACT_DG_CLOSE_DISABLE && fsm.state == BTM_FSM_IDLE, "STOP -> IDLE");
}

/* 7. End-to-end Integrated Receiver Pipeline (PCM16 + IMA-ADPCM + Mute + Rebind + Ack) */
static void test_integrated_receiver(void) {
    btm_receiver_t rx;
    btm_ima_state_t ima;
    btm_i16 pcm_mono[480];
    btm_u8  pay[960];
    btm_u8  frame[BTM_MAX_FRAME_BYTES];
    btm_i16 lpcm_slot[BTM_LPCM_SLOT_FRAMES * 2u];
    btm_slot_telemetry_t telem;
    btm_ack_t ack;
    btm_u32 act = 0u;
    static const btm_u8 peer[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 };
    btm_u32 k;

    btm_receiver_init(&rx, BTM_DEFAULT_TARGET_FRAMES);
    rx.recording = 1u;
    (void)btm_fsm_step(&rx.fsm, BTM_EV_START, 0u, NULL);
    (void)btm_fsm_step(&rx.fsm, BTM_EV_SPP_OPEN, 50u, peer);

    /* Feed 8 x 10ms IMA-ADPCM mono frames (= 3840 frames = 80 ms) in odd 19-byte chunks */
    btm_ima_init(&ima, 0, 0u);
    for (k = 0u; k < 8u; k++) {
        btm_i32 plen, flen;
        btm_u32 off = 0u;
        gen_sine_i16(pcm_mono, 480u, 1000.0, 25000.0, (double)(k * 480u) * 6.2831853071795864769 * 1000.0 / 48000.0);
        plen = btm_ima_encode_mono_block(&ima, pcm_mono, 480u, pay, sizeof(pay));
        flen = btm_encode_frame((btm_u16)k, BTM_FLAG_IMA_ADPCM, 480u, 25000u, pay, (btm_u16)plen, frame, sizeof(frame));
        CHECK(plen == 244 && flen == 260, "End-to-end IMA frame size 260 B");
        while (off < (btm_u32)flen) {
            btm_u32 chunk = ((btm_u32)flen - off > 19u) ? 19u : ((btm_u32)flen - off);
            (void)btm_receiver_ingest(&rx, frame + off, chunk, 100u + k * 10u, &act);
            off += chunk;
        }
    }
    CHECK(rx.rx_frames_decoded == 8u, "Receiver decoded all 8 IMA frames");
    CHECK(btm_ring_avail_frames(&rx.ring) == 3840u, "Ring holds exact 3840 frames (80 ms)");

    /* Pull one 0x1800-byte CdLpcmPinSender slot (1536 frames = 32 ms) */
    CHECK(btm_receiver_pull_lpcm_slot(&rx, lpcm_slot, BTM_LPCM_SLOT_FRAMES, &telem) == 1536u,
          "Integrated slot pull returns exact 1536 stereo frames");
    CHECK(telem.peak_q15 > 22000u && telem.peak_q15 < 27000u, "Decoded 1 kHz sine peak accurately tracked");
    CHECK(telem.clipping == 0u && telem.plc_applied == 0u, "No false clip or PLC");

    /* Feed raw PCM16 mono frame with near-clipping peak */
    {
        btm_u32 i;
        btm_i32 flen;
        for (i = 0u; i < 480u; i++) {
            btm_i16 s = (i == 100u) ? 32700 : 1000;
            pay[i * 2u]      = (btm_u8)(s & 0xFF);
            pay[i * 2u + 1u] = (btm_u8)((s >> 8) & 0xFF);
        }
        flen = btm_encode_frame(8u, 0u, 480u, 32700u, pay, 960u, frame, sizeof(frame));
        CHECK(flen == 976, "Raw PCM16 10ms mono frame == 976 B");
        CHECK(btm_receiver_ingest(&rx, frame, (btm_u32)flen, 200u, &act) == 1u, "Raw PCM16 ingested");
    }

    /* Feed muted frame -> pushes silence cleanly */
    {
        btm_i32 flen = btm_encode_frame(9u, BTM_FLAG_MUTED, 480u, 0u, NULL, 0u, frame, sizeof(frame));
        CHECK(btm_receiver_ingest(&rx, frame, (btm_u32)flen, 210u, &act) == 1u, "Muted frame ingested");
        CHECK(rx.rx_muted_frames == 1u, "Muted counter == 1");
    }

    /* Build BTA1 ack and verify status bits */
    btm_receiver_build_ack(&rx, &ack);
    CHECK((ack.status_flags & BTA_STAT_CONNECTED) != 0u, "Ack CONNECTED bit set");
    CHECK((ack.status_flags & BTA_STAT_RECORDING) != 0u, "Ack RECORDING bit set");
    CHECK((ack.status_flags & BTA_STAT_MUTED) != 0u, "Ack MUTED bit set");

    /* Phone sends REBIND_REQ -> triggers BSA_SecRemoveDevice cleanly! */
    {
        btm_i32 flen = btm_encode_frame(10u, BTM_FLAG_KEEPALIVE | BTM_FLAG_REBIND_REQ, 480u, 0u, NULL, 0u, frame, sizeof(frame));
        CHECK(btm_receiver_ingest(&rx, frame, (btm_u32)flen, 250u, &act) == 1u, "Rebind frame ingested");
        CHECK(act == BTM_ACT_SEC_REMOVE_DEVICE && rx.fsm.state == BTM_FSM_BSA_SEC_REMOVE_DEV,
              "Phone REBIND_REQ triggers camera BSA_SecRemoveDevice self-heal");
    }
}

/* Optional parity vector dump mode (--dump-vectors) for cross-checking Kotlin BtmProtocol.kt */
static void dump_parity_vectors(void) {
    static const btm_i16 samples[16] = {
        0, 1200, 3400, 7800, 14500, 22000, 29000, 32000,
        24000, 11000, -4000, -16000, -28000, -32768, -12000, 2500
    };
    btm_ima_state_t st;
    btm_u8 pay[12];
    btm_u8 frame[64];
    btm_i16 dec[32];
    btm_ack_t ack;
    btm_u8 ack_wire[12];
    btm_i32 flen;
    int i;

    btm_ima_init(&st, 0, 0u);
    (void)btm_ima_encode_mono_block(&st, samples, 16u, pay, sizeof(pay));
    (void)btm_ima_decode_mono_block_to_stereo(pay, 12u, dec, 16u);
    flen = btm_encode_frame(42u, BTM_FLAG_IMA_ADPCM, 480u, 32000u, pay, 12u, frame, sizeof(frame));

    ack.status_flags = BTA_STAT_CONNECTED | BTA_STAT_RECORDING | BTA_STAT_STALE_BOND_HEALED;
    ack.underrun_count = 3u;
    ack.buffer_fill_ms = 32u;
    ack.peak_dbfs_abs  = 6u;
    (void)btm_encode_ack(&ack, ack_wire);

    printf("CRC_123456789=%04x\n", btm_crc16_ccitt((const btm_u8 *)"123456789", 9u));
    printf("IMA_MONO_PAY=");
    for (i = 0; i < 12; i++) printf("%02x", pay[i]);
    printf("\nIMA_MONO_DEC=");
    for (i = 0; i < 16; i++) printf("%s%d", i ? "," : "", (int)dec[i * 2]);
    printf("\nBTM1_FRAME=");
    for (i = 0; i < flen; i++) printf("%02x", frame[i]);
    printf("\nBTA1_ACK=");
    for (i = 0; i < 12; i++) printf("%02x", ack_wire[i]);
    printf("\n");
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--dump-vectors") == 0) {
        dump_parity_vectors();
        return 0;
    }

    test_crc16();
    test_dbfs_meter();
    test_ima_adpcm();
    test_parser_and_ack();
    test_ring_plc_and_drift();
    test_bsa_stale_bond_fsm();
    test_integrated_receiver();

    if (g_fail != 0) {
        fprintf(stderr, "FAILED: %d passed, %d failed\n", g_pass, g_fail);
        return 1;
    }
    printf("ALL %d UNIT ASSERTIONS PASSED (test_bt_mic_v1)\n", g_pass);
    return 0;
}
