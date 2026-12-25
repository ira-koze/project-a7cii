/*
 * bt_earbud_mic_msbc.c — Wave 36 Pure-Integer Bluetooth HFP 1.6 Wideband mSBC (16 kHz)
 *                        + Narrowband CVSD (8 kHz) Codec + 3x/6x Polyphase 48 kHz Upsampler
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly Freestanding Pure Integer:
 *   - 0 floating-point / NEON instructions (-mgeneral-regs-only safe)
 *   - 0 ARMv8.1 LSE atomics, 0 ADRP, 0 R_AARCH64_ABS64 / .data.rel.ro*
 *   - 0 libc dependencies, 0 heap allocation, 0 mutable static globals
 */
#include "bt_earbud_mic_core.h"

/* Official HFP 1.6 H2 synchronization header byte[1] table for SN = 0, 1, 2, 3 */
static const be_u8 BTEMIC_H2_SEQ_BYTE[4] = { 0x08u, 0x38u, 0xC8u, 0xF8u };

/* Official Bluetooth SIG HFP 1.6 bit-exact silent 57-byte mSBC frame (CRC-8 = 0xC5) */
static const be_u8 BTEMIC_SILENT_MSBC_57[57] = {
    0xADu, 0x00u, 0x00u, 0xC5u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x77u, 0x6Du, 0xB6u, 0xDDu, 0xDBu, 0x6Du, 0xB7u, 0x76u,
    0xDBu, 0x6Du, 0xDDu, 0xB6u, 0xDBu, 0x77u, 0x6Du, 0xB6u,
    0xDDu, 0xDBu, 0x6Du, 0xB7u, 0x76u, 0xDBu, 0x6Du, 0xDDu,
    0xB6u, 0xDBu, 0x77u, 0x6Du, 0xB6u, 0xDDu, 0xDBu, 0x6Du,
    0xB7u, 0x76u, 0xDBu, 0x6Du, 0xDDu, 0xB6u, 0xDBu, 0x77u,
    0x6Du, 0xB6u, 0xDDu, 0xDBu, 0x6Du, 0xB7u, 0x76u, 0xDBu,
    0x6Cu
};

/* A2DP Spec Table 12.18 loudness offset8[0] for 16 kHz, 8 subbands */
static const int8_t BTEMIC_OFFSET8_16K[8] = { -2, 0, 0, 0, 0, 0, 0, 1 };

/* Exact A2DP Spec v1.3.2 Table 12.23 8-subband prototype window C[0..79] in Q15 */
static const be_i16 BTEMIC_PROTO8_Q15[80] = {
        0,     5,    11,    18,    27,    37,    48,    58,
       66,    69,    65,    53,    30,    -6,   -54,  -115,
      185,   263,   343,   418,   480,   521,   532,   502,
      424,   290,    96,  -161,  -480,  -856, -1280, -1743,
     2228,  2719,  3197,  3644,  4039,  4367,  4612,  4764,
     4815,  4764,  4612,  4367,  4039,  3644,  3197,  2719,
    -2228, -1743, -1280,  -856,  -480,  -161,    96,   290,
      424,   502,   532,   521,   480,   418,   343,   263,
     -185,  -115,   -54,    -6,    30,    53,    65,    69,
       66,    58,    48,    37,    27,    18,    11,     5
};

/* Exact Q15 cosine table cos(m * pi / 16) for m = 0..31 */
static const be_i16 BTEMIC_COS16_Q15[32] = {
     32767,  32138,  30274,  27246,  23170,  18205,  12540,   6393,
         0,  -6393, -12540, -18205, -23170, -27246, -30274, -32138,
    -32767, -32138, -30274, -27246, -23170, -18205, -12540,  -6393,
         0,   6393,  12540,  18205,  23170,  27246,  30274,  32138
};

/* Unified Exact Integer-Grid Polyphase FIR Upsampler (Q15, sum == 32768/phase):
 *   - 6x (8 -> 48 kHz): phases 0,1,2,3,4,5 (step=1, 48-tap Blackman-sinc)
 *   - 3x (16 -> 48 kHz): phases 0,2,4     (step=2, 24-tap Blackman-sinc)
 *   - Phase 0 is exact pass-through hist[4] (zero fractional phase shift). */
static const be_i16 BTEMIC_POLY6_Q15[6][8] = {
    {   0,     0,      0,      0,  32767,      0,     0,    0 }, /* ph 0: fast-path hist[4] */
    {  -4,   345,  -2068,   7411,  28211,   -984,  -209,   66 }, /* ph 1: +1/6 */
    { -15,   484,  -3004,  13286,  24607,  -2896,   306,    0 }, /* ph 2: +2/6 (3x ph 1) */
    { -20,   508,  -3436,  19332,  19332,  -3436,   508,  -20 }, /* ph 3: +3/6 */
    {   0,   306,  -2896,  24607,  13286,  -3004,   484,  -15 }, /* ph 4: +4/6 (3x ph 2) */
    {  66,  -209,   -984,  28211,   7411,  -2068,   345,   -4 }  /* ph 5: +5/6 */
};

static inline be_i16 btemic_clamp_s16(be_i32 v) {
    if (v >  32767) return  32767;
    if (v < -32768) return -32768;
    return (be_i16)v;
}

static inline be_i16 btemic_cos_q15(be_i32 m) {
    return BTEMIC_COS16_Q15[(be_u32)m & 31u];
}

be_u8 btemic_msbc_crc8(const be_u8 frame57[57]) {
    be_u32 crc = 0x0Fu;
    static const be_u8 IDX[6] = { 1u, 2u, 4u, 5u, 6u, 7u };
    for (be_u32 i = 0u; i < 6u; ++i) {
        crc ^= (be_u32)frame57[IDX[i]];
        for (be_u32 b = 0u; b < 8u; ++b) {
            if ((crc & 0x80u) != 0u) {
                crc = ((crc << 1) ^ 0x1Du) & 0xFFu;
            } else {
                crc = (crc << 1) & 0xFFu;
            }
        }
    }
    return (be_u8)crc;
}

void btemic_msbc_calc_bits(const be_u8 sf[8], be_u8 bits_out[8]) {
    be_i32 bitneed[8];
    be_i32 max_bn = -5;
    for (be_u32 sb = 0u; sb < 8u; ++sb) {
        be_i32 bn;
        if (sf[sb] == 0u) {
            bn = -5;
        } else {
            be_i32 loud = (be_i32)sf[sb] - (be_i32)BTEMIC_OFFSET8_16K[sb];
            bn = (loud > 0) ? (loud >> 1) : loud;
        }
        bitneed[sb] = bn;
        if (bn > max_bn) max_bn = bn;
    }

    be_i32 bitcount = 0;
    be_i32 slicecount = 0;
    be_i32 bitslice = max_bn + 1;
    do {
        bitslice--;
        bitcount += slicecount;
        slicecount = 0;
        for (be_u32 sb = 0u; sb < 8u; ++sb) {
            if (bitneed[sb] > bitslice + 1 && bitneed[sb] < bitslice + 16) {
                slicecount++;
            } else if (bitneed[sb] == bitslice + 1) {
                slicecount += 2;
            }
        }
    } while (bitcount + slicecount < 26);

    if (bitcount + slicecount == 26) {
        bitcount += slicecount;
        bitslice--;
    }

    for (be_u32 sb = 0u; sb < 8u; ++sb) {
        if (bitneed[sb] < bitslice + 2) {
            bits_out[sb] = 0u;
        } else {
            be_i32 v = bitneed[sb] - bitslice;
            bits_out[sb] = (be_u8)((v > 16) ? 16 : v);
        }
    }

    for (be_u32 sb = 0u; bitcount < 26 && sb < 8u; ++sb) {
        if (bits_out[sb] >= 2u && bits_out[sb] < 16u) {
            bits_out[sb]++;
            bitcount++;
        } else if (bitneed[sb] == bitslice + 1 && 26 > bitcount + 1) {
            bits_out[sb] = 2u;
            bitcount += 2;
        }
    }
    for (be_u32 sb = 0u; bitcount < 26 && sb < 8u; ++sb) {
        if (bits_out[sb] < 16u) {
            bits_out[sb]++;
            bitcount++;
        }
    }
}

void btemic_msbc_fill_silence_60(be_u8 pkt60[60], be_u8 h2_seq_0_3) {
    pkt60[0] = 0x01u;
    pkt60[1] = BTEMIC_H2_SEQ_BYTE[h2_seq_0_3 & 3u];
    for (be_u32 i = 0u; i < 57u; ++i) pkt60[2u + i] = BTEMIC_SILENT_MSBC_57[i];
    pkt60[59] = 0x00u;
}

void btemic_msbc_dec_init(struct btemic_msbc_dec *dec) {
    if (!dec) return;
    be_u8 *p = (be_u8 *)dec;
    for (be_u32 i = 0u; i < (be_u32)sizeof(*dec); ++i) p[i] = 0u;
}

void btemic_msbc_enc_init(struct btemic_msbc_enc *enc) {
    if (!enc) return;
    be_u8 *p = (be_u8 *)enc;
    for (be_u32 i = 0u; i < (be_u32)sizeof(*enc); ++i) p[i] = 0u;
}

static void btemic_msbc_plc_120(struct btemic_msbc_dec *dec, be_i16 out120[120]) {
    be_i32 s = (be_i32)dec->last_sample;
    for (be_u32 i = 0u; i < 120u; ++i) {
        s = (s * 251) >> 8;
        out120[i] = (be_i16)s;
    }
    dec->last_sample = (be_i16)s;
    dec->frames_plc++;
}

int btemic_msbc_decode_frame(struct btemic_msbc_dec *dec, const be_u8 frame57[57], be_i16 out120[120]) {
    if (!dec || !frame57 || !out120) return 0;
    if (frame57[0] != 0xADu || frame57[1] != 0x00u || frame57[2] != 0x00u ||
        btemic_msbc_crc8(frame57) != frame57[3]) {
        dec->frames_bad_crc++;
        btemic_msbc_plc_120(dec, out120);
        return 0;
    }

    be_u8 sf[8];
    for (be_u32 sb = 0u; sb < 4u; ++sb) {
        sf[2u * sb + 0u] = (be_u8)((frame57[4u + sb] >> 4) & 0x0Fu);
        sf[2u * sb + 1u] = (be_u8)(frame57[4u + sb] & 0x0Fu);
    }

    be_u8 bits[8];
    btemic_msbc_calc_bits(sf, bits);

    be_u32 bitpos = 0u;
    const be_u8 *aud = frame57 + 8;

    for (be_u32 blk = 0u; blk < 15u; ++blk) {
        be_i32 sb_s[8];
        for (be_u32 sb = 0u; sb < 8u; ++sb) {
            be_u32 nb = (be_u32)bits[sb];
            if (nb == 0u) {
                sb_s[sb] = 0;
                continue;
            }
            be_u32 raw = 0u;
            for (be_u32 b = 0u; b < nb; ++b) {
                be_u32 bi = bitpos >> 3;
                be_u32 sh = 7u - (bitpos & 7u);
                raw = (raw << 1) | ((aud[bi] >> sh) & 1u);
                bitpos++;
            }
            be_u32 levels = (1u << nb) - 1u;
            int64_t num = ((int64_t)(2u * raw + 1u) << (sf[sb] + 16u));
            int64_t q   = (num + (int64_t)(levels >> 1)) / (int64_t)levels;
            int64_t val = q - ((int64_t)1 << (sf[sb] + 16u));
            sb_s[sb] = (be_i32)val;
        }

        for (be_i32 i = 159; i >= 16; --i) {
            dec->synth_v[i] = dec->synth_v[i - 16];
        }
        for (be_u32 k = 0u; k < 16u; ++k) {
            int64_t acc = 0;
            be_i32 km4 = (be_i32)k - 4;
            for (be_u32 i = 0u; i < 8u; ++i) {
                be_i32 c = (be_i32)btemic_cos_q15((be_i32)(2u * i + 1u) * km4);
                acc += (int64_t)c * (int64_t)sb_s[i];
            }
            dec->synth_v[k] = (be_i32)(acc >> 15);
        }

        be_i32 out_blk[8];
        for (be_u32 j = 0u; j < 8u; ++j) out_blk[j] = 0;

        for (be_u32 i = 0u; i < 5u; ++i) {
            for (be_u32 j = 0u; j < 8u; ++j) {
                be_u32 idx0 = i * 16u + j;
                be_u32 idx1 = i * 16u + 8u + j;
                be_i32 u0 = dec->synth_v[i * 32u + j];
                be_i32 u1 = dec->synth_v[i * 32u + 24u + j];
                int64_t w0 = -(int64_t)u0 * (int64_t)BTEMIC_PROTO8_Q15[idx0];
                int64_t w1 = -(int64_t)u1 * (int64_t)BTEMIC_PROTO8_Q15[idx1];
                out_blk[j] += (be_i32)((w0 + w1) >> 12);
            }
        }
        for (be_u32 j = 0u; j < 8u; ++j) {
            out120[blk * 8u + j] = btemic_clamp_s16((out_blk[j] + (1 << 14)) >> 15);
        }
    }

    dec->last_sample = out120[119];
    dec->frames_ok++;
    return 1;
}

void btemic_msbc_encode_frame(struct btemic_msbc_enc *enc, const be_i16 in120[120], be_u8 out57[57]) {
    if (!enc || !in120 || !out57) return;
    be_i32 sb_s[15][8];
    be_u32 sb_max[8];
    for (be_u32 sb = 0u; sb < 8u; ++sb) sb_max[sb] = 0u;

    for (be_u32 blk = 0u; blk < 15u; ++blk) {
        for (be_i32 i = 79; i >= 8; --i) enc->anal_x[i] = enc->anal_x[i - 8];
        for (be_u32 i = 0u; i < 8u; ++i) enc->anal_x[7u - i] = (be_i32)in120[blk * 8u + i];

        be_i32 y[16];
        for (be_u32 k = 0u; k < 16u; ++k) {
            int64_t acc = 0;
            for (be_u32 j = 0u; j < 5u; ++j) {
                be_u32 idx = k + j * 16u;
                acc += (int64_t)BTEMIC_PROTO8_Q15[idx] * (int64_t)enc->anal_x[idx];
            }
            y[k] = (be_i32)acc;
        }
        for (be_u32 sb = 0u; sb < 8u; ++sb) {
            int64_t acc = 0;
            be_i32 s2 = (be_i32)(2u * sb + 1u);
            for (be_u32 k = 0u; k < 16u; ++k) {
                be_i32 c = (be_i32)btemic_cos_q15(s2 * (be_i32)(k + 4u));
                acc += (int64_t)c * (int64_t)y[k];
            }
            be_i32 val = (be_i32)(acc >> 15);
            sb_s[blk][sb] = val;
            be_u32 av = (val < 0) ? (be_u32)(-val) : (be_u32)val;
            if (av > sb_max[sb]) sb_max[sb] = av;
        }
    }

    be_u8 sf[8];
    for (be_u32 sb = 0u; sb < 8u; ++sb) {
        be_u32 mag = (sb_max[sb] >> 15);
        be_u8 s = 0u;
        while (s < 15u && ((1u << (s + 1u)) <= mag)) s++;
        sf[sb] = s;
    }

    for (be_u32 i = 0u; i < 57u; ++i) out57[i] = 0u;
    out57[0] = 0xADu;
    out57[1] = 0x00u;
    out57[2] = 0x00u;
    for (be_u32 i = 0u; i < 4u; ++i) {
        out57[4u + i] = (be_u8)(((sf[2u * i] & 0x0Fu) << 4) | (sf[2u * i + 1u] & 0x0Fu));
    }
    out57[3] = btemic_msbc_crc8(out57);

    be_u8 bits[8];
    btemic_msbc_calc_bits(sf, bits);

    be_u32 bitpos = 0u;
    be_u8 *aud = out57 + 8;
    for (be_u32 blk = 0u; blk < 15u; ++blk) {
        for (be_u32 sb = 0u; sb < 8u; ++sb) {
            be_u32 nb = (be_u32)bits[sb];
            if (nb == 0u) continue;
            be_u32 levels = (1u << nb) - 1u;
            int64_t scale_q15 = (int64_t)1 << (sf[sb] + 16u);
            int64_t shifted = (int64_t)sb_s[blk][sb] + scale_q15;
            if (shifted < 0) shifted = 0;
            int64_t raw = (shifted * (int64_t)levels) >> (sf[sb] + 17u);
            if (raw < 0) raw = 0;
            if (raw >= (int64_t)levels) raw = (int64_t)levels - 1;
            for (be_i32 b = (be_i32)nb - 1; b >= 0; --b) {
                if (((be_u32)raw >> (be_u32)b) & 1u) {
                    aud[bitpos >> 3] |= (be_u8)(1u << (7u - (bitpos & 7u)));
                }
                bitpos++;
            }
        }
    }
}

static int btemic_h2_seq_from_byte(be_u8 b1) {
    for (be_u32 i = 0u; i < 4u; ++i) {
        if (b1 == BTEMIC_H2_SEQ_BYTE[i]) return (int)i;
    }
    return -1;
}

int btemic_msbc_decode_esco_pkt(struct btemic_msbc_dec *dec, const be_u8 *pkt, be_u32 len,
                                be_u32 pkt_status_flag, be_i16 out120[120]) {
    if (!dec || !out120) return 0;
    if (pkt_status_flag != 0u || !pkt || len == 0u) {
        btemic_msbc_plc_120(dec, out120);
        return 0;
    }

    if (len == 60u && pkt[0] == 0x01u && pkt[2] == 0xADu) {
        int sq = btemic_h2_seq_from_byte(pkt[1]);
        if (sq >= 0) {
            dec->expect_h2_seq = (be_u8)((sq + 1) & 3);
            dec->h2_synced = 1u;
            return btemic_msbc_decode_frame(dec, pkt + 2, out120);
        }
    }

    if (dec->reasm_len + len > sizeof(dec->reasm)) {
        dec->reasm_len = 0u;
    }
    be_u32 to_copy = (len <= sizeof(dec->reasm) - dec->reasm_len) ? len : (be_u32)(sizeof(dec->reasm) - dec->reasm_len);
    for (be_u32 i = 0u; i < to_copy; ++i) dec->reasm[dec->reasm_len + i] = pkt[i];
    dec->reasm_len += to_copy;

    for (be_u32 i = 0u; i + 59u <= dec->reasm_len; ++i) {
        if (dec->reasm[i] == 0x01u && dec->reasm[i + 2u] == 0xADu &&
            btemic_h2_seq_from_byte(dec->reasm[i + 1u]) >= 0) {
            be_u8 frame[57];
            for (be_u32 k = 0u; k < 57u; ++k) frame[k] = dec->reasm[i + 2u + k];
            be_u32 consume = (i + 60u <= dec->reasm_len) ? (i + 60u) : (i + 59u);
            be_u32 rem = dec->reasm_len - consume;
            for (be_u32 k = 0u; k < rem; ++k) dec->reasm[k] = dec->reasm[consume + k];
            dec->reasm_len = rem;
            return btemic_msbc_decode_frame(dec, frame, out120);
        }
    }
    return 0;
}

/* =========================================================================
 * 3. Pure-Integer 8 kHz Narrowband CVSD Codec (BT Core Vol 2 Part B Sec 9)
 * ========================================================================= */
#define BTEMIC_CVSD_DELTA_MIN   (10 << 10)
#define BTEMIC_CVSD_DELTA_MAX   (1280 << 10)
#define BTEMIC_CVSD_ACC_MIN     (-(32768 << 10))
#define BTEMIC_CVSD_ACC_MAX     (32767 << 10)

void btemic_cvsd_init(struct btemic_cvsd_state *st) {
    if (!st) return;
    be_u8 *p = (be_u8 *)st;
    for (be_u32 i = 0u; i < (be_u32)sizeof(*st); ++i) p[i] = 0u;
    st->delta = BTEMIC_CVSD_DELTA_MIN;
}

static inline void btemic_cvsd_step(struct btemic_cvsd_state *st, be_u32 bit) {
    st->run_reg = ((st->run_reg << 1) | (bit & 1u)) & 0x07u;
    if (st->run_reg == 0x00u || st->run_reg == 0x07u) {
        st->delta += BTEMIC_CVSD_DELTA_MIN;
        if (st->delta > BTEMIC_CVSD_DELTA_MAX) st->delta = BTEMIC_CVSD_DELTA_MAX;
    } else {
        st->delta -= (st->delta >> 10);
        if (st->delta < BTEMIC_CVSD_DELTA_MIN) st->delta = BTEMIC_CVSD_DELTA_MIN;
    }

    be_i32 acc = st->accum;
    acc += (bit != 0u) ? st->delta : -st->delta;
    if (acc > BTEMIC_CVSD_ACC_MAX) acc = BTEMIC_CVSD_ACC_MAX;
    if (acc < BTEMIC_CVSD_ACC_MIN) acc = BTEMIC_CVSD_ACC_MIN;
    acc -= (acc >> 5);
    st->accum = acc;
}

void btemic_cvsd_encode_60(struct btemic_cvsd_state *st, const be_i16 in60[60], be_u8 out60[60]) {
    if (!st || !in60 || !out60) return;
    be_i32 prev = (be_i32)st->last_sample;
    for (be_u32 i = 0u; i < 60u; ++i) {
        be_i32 cur = (be_i32)in60[i];
        be_u8 byte = 0u;
        for (be_u32 sub = 0u; sub < 8u; ++sub) {
            be_i32 x_q10 = ((prev * (be_i32)(7u - sub) + cur * (be_i32)(sub + 1u)) >> 3) << 10;
            be_u32 bit = (x_q10 >= st->accum) ? 1u : 0u;
            if (bit) byte |= (be_u8)(1u << sub);
            btemic_cvsd_step(st, bit);
        }
        out60[i] = byte;
        prev = cur;
    }
    st->last_sample = in60[59];
}

void btemic_cvsd_decode_60(struct btemic_cvsd_state *st, const be_u8 in60[60],
                           be_u32 pkt_status_flag, be_i16 out60[60]) {
    if (!st || !out60) return;
    if (pkt_status_flag != 0u || !in60) {
        be_i32 s = (be_i32)st->last_sample;
        for (be_u32 i = 0u; i < 60u; ++i) {
            s = (s * 245) >> 8;
            out60[i] = (be_i16)s;
        }
        st->last_sample = (be_i16)s;
        st->pkts_plc++;
        return;
    }
    for (be_u32 i = 0u; i < 60u; ++i) {
        be_u8 byte = in60[i];
        be_i32 lo4 = 0, hi4 = 0;
        for (be_u32 sub = 0u; sub < 8u; ++sub) {
            be_u32 bit = (be_u32)((byte >> sub) & 1u);
            btemic_cvsd_step(st, bit);
            be_i32 v = st->accum >> 10;
            if (sub < 4u) lo4 += v;
            else          hi4 += v;
        }
        /* Centered 8-tap 64 kHz -> 8 kHz boxcar (prev_hi4 + cur_lo4) eliminates 0.5-sample phase lag */
        be_i32 s8 = (st->dec_hist[0] + lo4 + 4) >> 3;
        st->dec_hist[0] = hi4;
        out60[i] = btemic_clamp_s16(s8);
    }
    st->last_sample = out60[59];
    st->pkts_ok++;
}

void btemic_upsampler_init(struct btemic_upsampler *up, be_u32 factor_3_or_6) {
    if (!up) return;
    for (be_u32 i = 0u; i < 8u; ++i) up->hist[i] = 0;
    up->mode = (factor_3_or_6 == 6u) ? 6u : 3u;
}

be_u32 btemic_upsample_to_48k_stereo(struct btemic_upsampler *up, const be_i16 *in_mono,
                                     be_u32 n_in, be_i16 *out_lr) {
    if (!up || !in_mono || !out_lr || n_in == 0u) return 0u;
    be_u32 out_frames = 0u;

    be_u32 step = (up->mode == 6u) ? 1u : 2u;
    for (be_u32 n = 0u; n < n_in; ++n) {
        for (be_i32 k = 7; k > 0; --k) up->hist[k] = up->hist[k - 1];
        up->hist[0] = in_mono[n];
        for (be_u32 ph = 0u; ph < 6u; ph += step) {
            be_i16 s;
            if (ph == 0u) {
                s = up->hist[4];
            } else {
                be_i32 acc = 16384;
                for (be_u32 t = 0u; t < 8u; ++t) {
                    acc += (be_i32)up->hist[t] * (be_i32)BTEMIC_POLY6_Q15[ph][t];
                }
                s = btemic_clamp_s16(acc >> 15);
            }
            out_lr[2u * out_frames + 0u] = s;
            out_lr[2u * out_frames + 1u] = s;
            out_frames++;
        }
    }
    return out_frames;
}

be_u32 btemic_pcm_peak_dbfs_abs(const be_i16 *lr, be_u32 nframes) {
    if (!lr || nframes == 0u) return 96u;
    be_u32 pk = 0u;
    be_u32 nsamp = nframes * 2u;
    for (be_u32 i = 0u; i < nsamp; ++i) {
        be_i32 v = (be_i32)lr[i];
        be_u32 a = (v < 0) ? (be_u32)(-v) : (be_u32)v;
        if (a > pk) pk = a;
    }
    if (pk == 0u) return 96u;
    if (pk >= 32767u) return 0u;
    be_u32 db = 0u;
    while (pk < 16384u && db < 90u) {
        pk <<= 1;
        db += 6u;
    }
    static const be_u16 SUB[6] = { 30934u, 27571u, 24573u, 21901u, 19519u, 17396u };
    for (be_u32 j = 0u; j < 6u; ++j) {
        if (pk < (be_u32)SUB[j]) db++;
    }
    return (db > 96u) ? 96u : db;
}
