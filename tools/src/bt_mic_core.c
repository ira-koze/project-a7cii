/*
 * bt_mic_core.c — Freestanding Pure-Integer Bluetooth Classic Wireless Mic Core
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly freestanding:
 *   - 0 floating-point, 0 libm, 0 libc heap, 0 libc symbol calls, 0 mutable globals
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM writes, 0 paid license touches
 */
#include "bt_mic_core.h"

/* ---- Freestanding internal helpers (no libc memcpy/memset dependencies) ---- */
static void btm_memzero(void *dst, btm_u32 n) {
    btm_u8 *p = (btm_u8 *)dst;
    btm_u32 i;
    for (i = 0u; i < n; i++) {
        p[i] = 0u;
    }
}

static void btm_memcpy(void *dst, const void *src, btm_u32 n) {
    btm_u8 *d = (btm_u8 *)dst;
    const btm_u8 *s = (const btm_u8 *)src;
    btm_u32 i;
    for (i = 0u; i < n; i++) {
        d[i] = s[i];
    }
}

static void btm_memmove_left(btm_u8 *buf, btm_u32 dst_off, btm_u32 src_off, btm_u32 n) {
    btm_u32 i;
    for (i = 0u; i < n; i++) {
        buf[dst_off + i] = buf[src_off + i];
    }
}

static btm_u16 btm_rd_u16_le(const btm_u8 *p) {
    return (btm_u16)((btm_u16)p[0] | ((btm_u16)p[1] << 8));
}

static btm_i16 btm_rd_i16_le(const btm_u8 *p) {
    return (btm_i16)btm_rd_u16_le(p);
}

static void btm_wr_u16_le(btm_u8 *p, btm_u16 v) {
    p[0] = (btm_u8)(v & 0xFFu);
    p[1] = (btm_u8)((v >> 8) & 0xFFu);
}

static btm_u32 btm_abs_i32(btm_i32 v) {
    return (v < 0) ? (btm_u32)(-v) : (btm_u32)v;
}

static btm_i32 btm_clamp_i32(btm_i32 v, btm_i32 lo, btm_i32 hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ---- Standard IMA-ADPCM tables (DVI/IMA 4-bit ADPCM, .rodata only) ---- */
static const btm_i32 BTM_IMA_INDEX_TABLE[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const btm_u16 BTM_IMA_STEP_TABLE[89] = {
        7u,     8u,     9u,    10u,    11u,    12u,    13u,    14u,
       16u,    17u,    19u,    21u,    23u,    25u,    28u,    31u,
       34u,    37u,    41u,    45u,    50u,    55u,    60u,    66u,
       73u,    80u,    88u,    97u,   107u,   118u,   130u,   143u,
      157u,   173u,   190u,   209u,   230u,   253u,   279u,   307u,
      337u,   371u,   408u,   449u,   494u,   544u,   598u,   658u,
      724u,   796u,   876u,   963u,  1060u,  1166u,  1282u,  1411u,
     1552u,  1707u,  1878u,  2066u,  2272u,  2499u,  2749u,  3024u,
     3327u,  3660u,  4026u,  4428u,  4871u,  5358u,  5894u,  6484u,
     7132u,  7845u,  8630u,  9493u, 10442u, 11487u, 12635u, 13899u,
    15289u, 16818u, 18500u, 20350u, 22385u, 24623u, 27086u, 29794u,
    32767u
};

/*
 * 17-entry log2(1 + k/16) in Q12 (0..4096) for pure-integer dBFS meter.
 * Error vs IEEE-754 float across full 16-bit range [1..32767] is < 0.03 dB.
 */
static const btm_u16 BTM_LOG2_Q12_LUT[17] = {
       0u,  358u,  696u, 1016u, 1319u, 1608u, 1884u, 2147u,
    2396u, 2635u, 2864u, 3083u, 3294u, 3496u, 3692u, 3880u,
    4096u
};

/* 16-entry CRC-16/CCITT-FALSE nibble LUT (poly 0x1021, 32 B in .rodata) */
static const btm_u16 BTM_CRC16_NIBBLE_LUT[16] = {
    0x0000u, 0x1021u, 0x2042u, 0x3063u,
    0x4084u, 0x50A5u, 0x60C6u, 0x70E7u,
    0x8108u, 0x9129u, 0xA14Au, 0xB16Bu,
    0xC18Cu, 0xD1ADu, 0xE1CEu, 0xF1EFu
};

/* ---- CRC-16/CCITT-FALSE ---- */
btm_u16 btm_crc16_update(btm_u16 crc, const btm_u8 *data, btm_u32 len) {
    btm_u32 i;
    if (!data && len > 0u) return crc;
    for (i = 0u; i < len; i++) {
        btm_u8 b = data[i];
        btm_u32 hi = (btm_u32)(((crc >> 12) ^ ((btm_u16)b >> 4)) & 0x0Fu);
        crc = (btm_u16)((crc << 4) ^ BTM_CRC16_NIBBLE_LUT[hi]);
        btm_u32 lo = (btm_u32)(((crc >> 12) ^ ((btm_u16)b & 0x0Fu)) & 0x0Fu);
        crc = (btm_u16)((crc << 4) ^ BTM_CRC16_NIBBLE_LUT[lo]);
    }
    return crc;
}

btm_u16 btm_crc16_ccitt(const btm_u8 *data, btm_u32 len) {
    return btm_crc16_update(0xFFFFu, data, len);
}

/* ---- Pure-integer peak Q15 -> dBFS Q8.8 ---- */
btm_i16 btm_peak_q15_to_dbfs_q8(btm_u16 peak_q15) {
    btm_u32 v;
    btm_u32 exp_bit;
    btm_u32 norm;
    btm_u32 idx;
    btm_u32 rem;
    btm_u32 frac_q12;
    btm_i32 log2_ratio_q12;
    btm_i32 dbfs_q8;

    if (peak_q15 == 0u) {
        return (btm_i16)(-96 * 256);
    }
    if (peak_q15 >= 32767u) {
        return 0;
    }

    v = (btm_u32)peak_q15;
    exp_bit = 0u;
    {
        btm_u32 t = v;
        while (t > 1u) {
            t >>= 1;
            exp_bit++;
        }
    }
    /* Normalize into [32768, 65535] so bit 15 is 1 and bits 14..0 are fractional */
    norm = v << (15u - exp_bit);
    idx  = (norm >> 11) & 0x0Fu; /* 0..15 */
    rem  = norm & 0x7FFu;        /* 0..2047 */
    frac_q12 = (btm_u32)BTM_LOG2_Q12_LUT[idx] +
               (((btm_u32)(BTM_LOG2_Q12_LUT[idx + 1u] - BTM_LOG2_Q12_LUT[idx]) * rem) >> 11);

    /* log2(peak / 32768) in Q12 (<= 0); 20*log10(2) * 256 = 1541.27 ~= 1541 */
    log2_ratio_q12 = ((btm_i32)exp_bit * 4096 + (btm_i32)frac_q12) - (15 * 4096);
    dbfs_q8 = (log2_ratio_q12 * 1541) / 4096;
    if (dbfs_q8 < (-96 * 256)) {
        dbfs_q8 = -96 * 256;
    }
    if (dbfs_q8 > 0) {
        dbfs_q8 = 0;
    }
    return (btm_i16)dbfs_q8;
}

btm_u8 btm_dbfs_q8_to_abs_u8(btm_i16 dbfs_q8) {
    btm_i32 neg;
    if (dbfs_q8 >= 0) return 0u;
    neg = (-(btm_i32)dbfs_q8 + 128) >> 8;
    if (neg > 96) neg = 96;
    if (neg < 0) neg = 0;
    return (btm_u8)neg;
}

/* ---- IMA-ADPCM 4:1 pure-integer codec ---- */
void btm_ima_init(btm_ima_state_t *st, btm_i16 predictor, btm_u8 step_index) {
    if (!st) return;
    st->predictor  = (btm_i32)predictor;
    st->step_index = btm_clamp_i32((btm_i32)step_index, 0, 88);
}

btm_u8 btm_ima_encode_sample(btm_ima_state_t *st, btm_i16 sample) {
    btm_i32 step   = (btm_i32)BTM_IMA_STEP_TABLE[st->step_index];
    btm_i32 diff   = (btm_i32)sample - st->predictor;
    btm_u8  code   = 0u;
    btm_i32 vpdiff = step >> 3;

    if (diff < 0) {
        code = 8u;
        diff = -diff;
    }
    if (diff >= step) {
        code |= 4u;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        code |= 2u;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        code |= 1u;
        vpdiff += step;
    }

    if ((code & 8u) != 0u) {
        st->predictor -= vpdiff;
    } else {
        st->predictor += vpdiff;
    }
    st->predictor  = btm_clamp_i32(st->predictor, -32768, 32767);
    st->step_index = btm_clamp_i32(st->step_index + BTM_IMA_INDEX_TABLE[code & 0x0Fu], 0, 88);
    return (btm_u8)(code & 0x0Fu);
}

btm_i16 btm_ima_decode_nibble(btm_ima_state_t *st, btm_u8 nibble) {
    btm_u8  code   = (btm_u8)(nibble & 0x0Fu);
    btm_i32 step   = (btm_i32)BTM_IMA_STEP_TABLE[st->step_index];
    btm_i32 vpdiff = step >> 3;

    if ((code & 4u) != 0u) vpdiff += step;
    if ((code & 2u) != 0u) vpdiff += (step >> 1);
    if ((code & 1u) != 0u) vpdiff += (step >> 2);

    if ((code & 8u) != 0u) {
        st->predictor -= vpdiff;
    } else {
        st->predictor += vpdiff;
    }
    st->predictor  = btm_clamp_i32(st->predictor, -32768, 32767);
    st->step_index = btm_clamp_i32(st->step_index + BTM_IMA_INDEX_TABLE[code], 0, 88);
    return (btm_i16)st->predictor;
}

btm_i32 btm_ima_encode_mono_block(
    btm_ima_state_t *st,
    const btm_i16 *in_mono,
    btm_u32 num_samples,
    btm_u8 *out_payload,
    btm_u32 out_cap
) {
    btm_u32 out_bytes;
    btm_u32 i;

    if (!st || !in_mono || !out_payload) return BTM_ERR_INVALID_ARG;
    if (num_samples == 0u || (num_samples & 1u) != 0u || num_samples > BTM_MAX_FRAME_SAMPLES) {
        return BTM_ERR_BAD_FORMAT;
    }
    out_bytes = 4u + (num_samples >> 1);
    if (out_bytes > out_cap || out_bytes > BTM_MAX_PAYLOAD_BYTES) {
        return BTM_ERR_BUFFER_TOO_SMALL;
    }

    st->predictor  = btm_clamp_i32(st->predictor, -32768, 32767);
    st->step_index = btm_clamp_i32(st->step_index, 0, 88);

    /* 4-byte self-sync header holds state immediately prior to nibble 0 */
    btm_wr_u16_le(&out_payload[0], (btm_u16)(btm_i16)st->predictor);
    out_payload[2] = (btm_u8)st->step_index;
    out_payload[3] = 0u;

    for (i = 0u; i < (num_samples >> 1); i++) {
        btm_u8 lo = btm_ima_encode_sample(st, in_mono[2u * i]);
        btm_u8 hi = btm_ima_encode_sample(st, in_mono[2u * i + 1u]);
        out_payload[4u + i] = (btm_u8)(lo | (hi << 4));
    }
    return (btm_i32)out_bytes;
}

btm_i32 btm_ima_decode_mono_block_to_stereo(
    const btm_u8 *payload,
    btm_u32 payload_bytes,
    btm_i16 *out_stereo,
    btm_u32 max_frames
) {
    btm_ima_state_t st;
    btm_u32 data_bytes;
    btm_u32 out_frames;
    btm_u32 i;

    if (!payload || !out_stereo) return BTM_ERR_INVALID_ARG;
    if (payload_bytes < 4u) return BTM_ERR_BAD_FORMAT;
    if (payload[2] > 88u) return BTM_ERR_BAD_FORMAT;

    data_bytes = payload_bytes - 4u;
    out_frames = data_bytes << 1;
    if (out_frames > max_frames || out_frames > BTM_MAX_FRAME_SAMPLES) {
        return BTM_ERR_BUFFER_TOO_SMALL;
    }

    btm_ima_init(&st, btm_rd_i16_le(&payload[0]), payload[2]);
    for (i = 0u; i < data_bytes; i++) {
        btm_u8 packed = payload[4u + i];
        btm_i16 s0 = btm_ima_decode_nibble(&st, (btm_u8)(packed & 0x0Fu));
        btm_i16 s1 = btm_ima_decode_nibble(&st, (btm_u8)((packed >> 4) & 0x0Fu));
        btm_u32 f0 = i << 1;
        out_stereo[f0 * 2u]      = s0;
        out_stereo[f0 * 2u + 1u] = s0;
        out_stereo[(f0 + 1u) * 2u]      = s1;
        out_stereo[(f0 + 1u) * 2u + 1u] = s1;
    }
    return (btm_i32)out_frames;
}

btm_i32 btm_ima_encode_stereo_block(
    btm_ima_state_t *st_l,
    btm_ima_state_t *st_r,
    const btm_i16 *in_stereo,
    btm_u32 num_frames,
    btm_u8 *out_payload,
    btm_u32 out_cap
) {
    btm_u32 out_bytes;
    btm_u32 i;

    if (!st_l || !st_r || !in_stereo || !out_payload) return BTM_ERR_INVALID_ARG;
    if (num_frames == 0u || num_frames > BTM_MAX_FRAME_SAMPLES) return BTM_ERR_BAD_FORMAT;

    out_bytes = 8u + num_frames;
    if (out_bytes > out_cap || out_bytes > BTM_MAX_PAYLOAD_BYTES) {
        return BTM_ERR_BUFFER_TOO_SMALL;
    }

    st_l->predictor  = btm_clamp_i32(st_l->predictor, -32768, 32767);
    st_l->step_index = btm_clamp_i32(st_l->step_index, 0, 88);
    st_r->predictor  = btm_clamp_i32(st_r->predictor, -32768, 32767);
    st_r->step_index = btm_clamp_i32(st_r->step_index, 0, 88);

    btm_wr_u16_le(&out_payload[0], (btm_u16)(btm_i16)st_l->predictor);
    out_payload[2] = (btm_u8)st_l->step_index;
    out_payload[3] = 0u;
    btm_wr_u16_le(&out_payload[4], (btm_u16)(btm_i16)st_r->predictor);
    out_payload[6] = (btm_u8)st_r->step_index;
    out_payload[7] = 0u;

    for (i = 0u; i < num_frames; i++) {
        btm_u8 nl = btm_ima_encode_sample(st_l, in_stereo[2u * i]);
        btm_u8 nr = btm_ima_encode_sample(st_r, in_stereo[2u * i + 1u]);
        out_payload[8u + i] = (btm_u8)(nl | (nr << 4));
    }
    return (btm_i32)out_bytes;
}

btm_i32 btm_ima_decode_stereo_block(
    const btm_u8 *payload,
    btm_u32 payload_bytes,
    btm_i16 *out_stereo,
    btm_u32 max_frames
) {
    btm_ima_state_t st_l;
    btm_ima_state_t st_r;
    btm_u32 num_frames;
    btm_u32 i;

    if (!payload || !out_stereo) return BTM_ERR_INVALID_ARG;
    if (payload_bytes < 8u) return BTM_ERR_BAD_FORMAT;
    if (payload[2] > 88u || payload[6] > 88u) return BTM_ERR_BAD_FORMAT;

    num_frames = payload_bytes - 8u;
    if (num_frames > max_frames || num_frames > BTM_MAX_FRAME_SAMPLES) {
        return BTM_ERR_BUFFER_TOO_SMALL;
    }

    btm_ima_init(&st_l, btm_rd_i16_le(&payload[0]), payload[2]);
    btm_ima_init(&st_r, btm_rd_i16_le(&payload[4]), payload[6]);

    for (i = 0u; i < num_frames; i++) {
        btm_u8 packed = payload[8u + i];
        out_stereo[2u * i]      = btm_ima_decode_nibble(&st_l, (btm_u8)(packed & 0x0Fu));
        out_stereo[2u * i + 1u] = btm_ima_decode_nibble(&st_r, (btm_u8)((packed >> 4) & 0x0Fu));
    }
    return (btm_i32)num_frames;
}

/* ---- BTM1 frame validation helper ---- */
static btm_u32 btm_header_valid(const btm_frame_hdr_t *h) {
    btm_u16 flags = h->flags;
    btm_u16 plen  = h->payload_bytes;

    if (h->sample_rate_div100 != BTM_SAMPLE_RATE_DIV100) return 0u;
    if (plen > BTM_MAX_PAYLOAD_BYTES) return 0u;

    if ((flags & BTM_FLAG_KEEPALIVE) != 0u) {
        return (plen == 0u) ? 1u : 0u;
    }
    if ((flags & BTM_FLAG_MUTED) != 0u && plen == 0u) {
        return 1u;
    }
    if ((flags & BTM_FLAG_IMA_ADPCM) != 0u) {
        if ((flags & BTM_FLAG_STEREO) != 0u) {
            return (plen >= 8u && (btm_u32)(plen - 8u) <= BTM_MAX_FRAME_SAMPLES) ? 1u : 0u;
        }
        return (plen >= 4u && ((btm_u32)(plen - 4u) << 1) <= BTM_MAX_FRAME_SAMPLES) ? 1u : 0u;
    }
    /* Raw PCM16 LE */
    if ((flags & BTM_FLAG_STEREO) != 0u) {
        return ((plen & 3u) == 0u && ((btm_u32)plen >> 2) <= BTM_MAX_FRAME_SAMPLES) ? 1u : 0u;
    }
    return ((plen & 1u) == 0u && ((btm_u32)plen >> 1) <= BTM_MAX_FRAME_SAMPLES) ? 1u : 0u;
}

/* ---- BTM1 / BTA1 encoding ---- */
btm_i32 btm_encode_frame(
    btm_u16 seq,
    btm_u16 flags,
    btm_u16 sample_rate_div100,
    btm_u16 peak_q15,
    const btm_u8 *payload,
    btm_u16 payload_bytes,
    btm_u8 *out_frame,
    btm_u32 out_cap
) {
    btm_frame_hdr_t hdr;
    btm_u32 total;
    btm_u16 crc;

    if (!out_frame) return BTM_ERR_INVALID_ARG;
    if (payload_bytes > 0u && !payload) return BTM_ERR_INVALID_ARG;

    hdr.seq                = seq;
    hdr.flags              = flags;
    hdr.sample_rate_div100 = sample_rate_div100;
    hdr.payload_bytes      = payload_bytes;
    hdr.peak_q15           = peak_q15;
    hdr.crc16              = 0u;

    if (!btm_header_valid(&hdr)) return BTM_ERR_BAD_FORMAT;

    total = BTM_HEADER_BYTES + (btm_u32)payload_bytes;
    if (total > out_cap) return BTM_ERR_BUFFER_TOO_SMALL;

    out_frame[0] = BTM_MAGIC_0;
    out_frame[1] = BTM_MAGIC_1;
    out_frame[2] = BTM_MAGIC_2;
    out_frame[3] = BTM_MAGIC_3;
    btm_wr_u16_le(&out_frame[4],  seq);
    btm_wr_u16_le(&out_frame[6],  flags);
    btm_wr_u16_le(&out_frame[8],  sample_rate_div100);
    btm_wr_u16_le(&out_frame[10], payload_bytes);
    btm_wr_u16_le(&out_frame[12], peak_q15);

    if (payload_bytes > 0u) {
        btm_memcpy(&out_frame[BTM_HEADER_BYTES], payload, payload_bytes);
    }

    crc = btm_crc16_update(0xFFFFu, &out_frame[0], 14u);
    if (payload_bytes > 0u) {
        crc = btm_crc16_update(crc, &out_frame[BTM_HEADER_BYTES], payload_bytes);
    }
    btm_wr_u16_le(&out_frame[14], crc);
    return (btm_i32)total;
}

btm_i32 btm_encode_ack(const btm_ack_t *ack, btm_u8 out_ack[BTA_ACK_BYTES]) {
    btm_u16 crc;
    if (!ack || !out_ack) return BTM_ERR_INVALID_ARG;

    out_ack[0] = BTA_MAGIC_0;
    out_ack[1] = BTA_MAGIC_1;
    out_ack[2] = BTA_MAGIC_2;
    out_ack[3] = BTA_MAGIC_3;
    btm_wr_u16_le(&out_ack[4], ack->status_flags);
    btm_wr_u16_le(&out_ack[6], ack->underrun_count);
    out_ack[8] = ack->buffer_fill_ms;
    out_ack[9] = ack->peak_dbfs_abs;
    crc = btm_crc16_ccitt(out_ack, 10u);
    btm_wr_u16_le(&out_ack[10], crc);
    return (btm_i32)BTA_ACK_BYTES;
}

btm_i32 btm_decode_ack(const btm_u8 in_ack[BTA_ACK_BYTES], btm_ack_t *out_ack) {
    btm_u16 rx_crc;
    btm_u16 calc_crc;
    if (!in_ack || !out_ack) return BTM_ERR_INVALID_ARG;
    if (in_ack[0] != BTA_MAGIC_0 || in_ack[1] != BTA_MAGIC_1 ||
        in_ack[2] != BTA_MAGIC_2 || in_ack[3] != BTA_MAGIC_3) {
        return BTM_ERR_BAD_FORMAT;
    }
    rx_crc   = btm_rd_u16_le(&in_ack[10]);
    calc_crc = btm_crc16_ccitt(in_ack, 10u);
    if (rx_crc != calc_crc) return BTM_ERR_BAD_CRC;

    out_ack->status_flags   = btm_rd_u16_le(&in_ack[4]);
    out_ack->underrun_count = btm_rd_u16_le(&in_ack[6]);
    out_ack->buffer_fill_ms = in_ack[8];
    out_ack->peak_dbfs_abs  = in_ack[9];
    return BTM_OK;
}

/* ---- Streaming resynchronizing BTM1 parser ---- */
void btm_parser_init(btm_parser_t *p) {
    if (!p) return;
    btm_memzero(p, (btm_u32)sizeof(*p));
}

/* Slide parser buffer left by `drop` bytes and reset expected_total */
static void btm_parser_drop(btm_parser_t *p, btm_u32 drop) {
    if (drop >= p->fill) {
        p->fill = 0u;
    } else if (drop > 0u) {
        btm_memmove_left(p->buf, 0u, drop, p->fill - drop);
        p->fill -= drop;
    }
    p->expected_total = 0u;
}

/* Scan p->buf for "BTM1" magic prefix, discarding leading garbage bytes */
static void btm_parser_resync(btm_parser_t *p) {
    btm_u32 i;
    for (i = 0u; i < p->fill; i++) {
        if (p->buf[i] != BTM_MAGIC_0) continue;
        if (i + 1u < p->fill && p->buf[i + 1u] != BTM_MAGIC_1) continue;
        if (i + 2u < p->fill && p->buf[i + 2u] != BTM_MAGIC_2) continue;
        if (i + 3u < p->fill && p->buf[i + 3u] != BTM_MAGIC_3) continue;
        if (i > 0u) {
            p->resync_bytes += i;
            btm_parser_drop(p, i);
        }
        return;
    }
    if (p->fill > 0u) {
        p->resync_bytes += p->fill;
        p->fill = 0u;
        p->expected_total = 0u;
    }
}

btm_u32 btm_parser_feed(
    btm_parser_t *p,
    const btm_u8 *data,
    btm_u32 len,
    btm_frame_cb_t cb,
    void *ctx
) {
    btm_u32 pos = 0u;
    btm_u32 emitted = 0u;

    if (!p || (!data && len > 0u)) return 0u;

    while (pos < len || p->fill >= BTM_HEADER_BYTES) {
        /* Top up internal staging buffer */
        if (pos < len && p->fill < BTM_MAX_FRAME_BYTES) {
            btm_u32 space = BTM_MAX_FRAME_BYTES - p->fill;
            btm_u32 take  = len - pos;
            if (take > space) take = space;
            btm_memcpy(&p->buf[p->fill], &data[pos], take);
            p->fill += take;
            pos += take;
        }

        /* Drain as many complete/resyncable frames from p->buf as possible */
        for (;;) {
            btm_frame_hdr_t hdr;
            btm_u16 calc_crc;

            btm_parser_resync(p);
            if (p->fill < BTM_HEADER_BYTES) break;

            hdr.seq                = btm_rd_u16_le(&p->buf[4]);
            hdr.flags              = btm_rd_u16_le(&p->buf[6]);
            hdr.sample_rate_div100 = btm_rd_u16_le(&p->buf[8]);
            hdr.payload_bytes      = btm_rd_u16_le(&p->buf[10]);
            hdr.peak_q15           = btm_rd_u16_le(&p->buf[12]);
            hdr.crc16              = btm_rd_u16_le(&p->buf[14]);

            if (!btm_header_valid(&hdr)) {
                /* False magic match in garbage: advance by 1 byte and keep scanning */
                p->header_errors++;
                p->resync_bytes += 1u;
                btm_parser_drop(p, 1u);
                continue;
            }

            p->expected_total = BTM_HEADER_BYTES + (btm_u32)hdr.payload_bytes;
            if (p->fill < p->expected_total) {
                /* Wait for more bytes */
                break;
            }

            calc_crc = btm_crc16_update(0xFFFFu, &p->buf[0], 14u);
            if (hdr.payload_bytes > 0u) {
                calc_crc = btm_crc16_update(calc_crc, &p->buf[BTM_HEADER_BYTES], hdr.payload_bytes);
            }

            if (calc_crc != hdr.crc16) {
                /* Bad CRC (corrupted payload or false magic): drop 1 byte to never miss overlapping valid frame */
                p->crc_errors++;
                p->resync_bytes += 1u;
                btm_parser_drop(p, 1u);
                continue;
            }

            /* Valid frame! Update sequence gap tracker */
            if (p->has_seq) {
                btm_u16 expected_seq = (btm_u16)(p->last_seq + 1u);
                if (hdr.seq != expected_seq) {
                    btm_u16 delta = (btm_u16)(hdr.seq - expected_seq);
                    p->seq_gaps += (btm_u32)delta;
                }
            }
            p->last_seq = hdr.seq;
            p->has_seq  = 1u;
            p->frames_ok++;
            emitted++;

            if (cb) {
                cb(&hdr, &p->buf[BTM_HEADER_BYTES], ctx);
            }
            btm_parser_drop(p, p->expected_total);
        }

        if (pos >= len) break;
    }

    return emitted;
}

/* ---- SPSC 48 kHz jitter ring buffer (ARMv8.0 acquire/release, 0 LSE) ---- */
static btm_u32 btm_load_acq(const btm_u32 *ptr) {
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

static void btm_store_rel(btm_u32 *ptr, btm_u32 val) {
    __atomic_store_n(ptr, val, __ATOMIC_RELEASE);
}

static btm_u32 btm_ring_idx(btm_u32 total_frames) {
    /*
     * BTM_RING_FRAMES = 12288 = 3 * 4096.
     * Avoid 64-bit div helper calls in freestanding code; integer modulo by constant
     * 12288 compiles to multiply-high on AArch64 (zero libc __udivsi3).
     */
    return total_frames % BTM_RING_FRAMES;
}

void btm_ring_init(btm_ring_t *r, btm_u32 target_delay_frames) {
    if (!r) return;
    btm_memzero(r, (btm_u32)sizeof(*r));
    if (target_delay_frames < 480u) {
        target_delay_frames = 480u;
    }
    if (target_delay_frames > (BTM_RING_FRAMES - BTM_LPCM_SLOT_FRAMES)) {
        target_delay_frames = BTM_RING_FRAMES - BTM_LPCM_SLOT_FRAMES;
    }
    r->target_delay_frames   = target_delay_frames;
    r->low_watermark_frames  = BTM_DRIFT_LOW_FRAMES;
    r->high_watermark_frames = BTM_DRIFT_HIGH_FRAMES;
    if (r->low_watermark_frames > target_delay_frames) {
        r->low_watermark_frames = target_delay_frames;
    }
    if (r->high_watermark_frames < target_delay_frames + 1536u) {
        r->high_watermark_frames = target_delay_frames + 1536u;
        if (r->high_watermark_frames > BTM_RING_FRAMES - 1536u) {
            r->high_watermark_frames = BTM_RING_FRAMES - 1536u;
        }
    }
}

void btm_ring_reset(btm_ring_t *r) {
    btm_u32 target;
    if (!r) return;
    target = r->target_delay_frames ? r->target_delay_frames : BTM_DEFAULT_TARGET_FRAMES;
    btm_ring_init(r, target);
}

btm_u32 btm_ring_avail_frames(const btm_ring_t *r) {
    btm_u32 wr;
    btm_u32 rd;
    if (!r) return 0u;
    wr = btm_load_acq(&r->wr_total);
    rd = btm_load_acq(&r->rd_total);
    return (btm_u32)(wr - rd);
}

btm_u32 btm_ring_free_frames(const btm_ring_t *r) {
    btm_u32 avail = btm_ring_avail_frames(r);
    if (avail >= BTM_RING_FRAMES) return 0u;
    return BTM_RING_FRAMES - avail;
}

btm_u8 btm_ring_fill_ms(const btm_ring_t *r) {
    btm_u32 avail = btm_ring_avail_frames(r);
    btm_u32 ms = avail / 48u; /* 48 frames = 1 ms @ 48 kHz */
    if (ms > 255u) ms = 255u;
    return (btm_u8)ms;
}

btm_u32 btm_ring_push_stereo(btm_ring_t *r, const btm_i16 *in_stereo, btm_u32 num_frames) {
    btm_u32 wr;
    btm_u32 rd;
    btm_u32 avail;
    btm_u32 free_f;
    btm_u32 write_n;
    btm_u32 idx;
    btm_u32 i;

    if (!r || !in_stereo || num_frames == 0u) return 0u;

    wr = r->wr_total;
    rd = btm_load_acq(&r->rd_total);
    avail = (btm_u32)(wr - rd);
    free_f = (avail >= BTM_RING_FRAMES) ? 0u : (BTM_RING_FRAMES - avail);

    write_n = num_frames;
    if (write_n > free_f) {
        r->overrun_frames += (write_n - free_f);
        write_n = free_f;
    }

    idx = btm_ring_idx(wr);
    for (i = 0u; i < write_n; i++) {
        r->pcm[idx * 2u]      = in_stereo[i * 2u];
        r->pcm[idx * 2u + 1u] = in_stereo[i * 2u + 1u];
        idx++;
        if (idx >= BTM_RING_FRAMES) idx = 0u;
    }

    btm_store_rel(&r->wr_total, wr + write_n);
    return write_n;
}

btm_u32 btm_ring_push_mono_as_stereo(btm_ring_t *r, const btm_i16 *in_mono, btm_u32 num_samples) {
    btm_u32 wr;
    btm_u32 rd;
    btm_u32 avail;
    btm_u32 free_f;
    btm_u32 write_n;
    btm_u32 idx;
    btm_u32 i;

    if (!r || !in_mono || num_samples == 0u) return 0u;

    wr = r->wr_total;
    rd = btm_load_acq(&r->rd_total);
    avail = (btm_u32)(wr - rd);
    free_f = (avail >= BTM_RING_FRAMES) ? 0u : (BTM_RING_FRAMES - avail);

    write_n = num_samples;
    if (write_n > free_f) {
        r->overrun_frames += (write_n - free_f);
        write_n = free_f;
    }

    idx = btm_ring_idx(wr);
    for (i = 0u; i < write_n; i++) {
        btm_i16 s = in_mono[i];
        r->pcm[idx * 2u]      = s;
        r->pcm[idx * 2u + 1u] = s;
        idx++;
        if (idx >= BTM_RING_FRAMES) idx = 0u;
    }

    btm_store_rel(&r->wr_total, wr + write_n);
    return write_n;
}

btm_u32 btm_ring_push_silence(btm_ring_t *r, btm_u32 num_frames) {
    btm_u32 wr;
    btm_u32 rd;
    btm_u32 avail;
    btm_u32 free_f;
    btm_u32 write_n;
    btm_u32 idx;
    btm_u32 i;

    if (!r || num_frames == 0u) return 0u;

    wr = r->wr_total;
    rd = btm_load_acq(&r->rd_total);
    avail = (btm_u32)(wr - rd);
    free_f = (avail >= BTM_RING_FRAMES) ? 0u : (BTM_RING_FRAMES - avail);

    write_n = num_frames;
    if (write_n > free_f) {
        r->overrun_frames += (write_n - free_f);
        write_n = free_f;
    }

    idx = btm_ring_idx(wr);
    for (i = 0u; i < write_n; i++) {
        r->pcm[idx * 2u]      = 0;
        r->pcm[idx * 2u + 1u] = 0;
        idx++;
        if (idx >= BTM_RING_FRAMES) idx = 0u;
    }

    btm_store_rel(&r->wr_total, wr + write_n);
    return write_n;
}

/* Smooth symmetric integer decay toward zero (factor 251/256 ~= -0.17 dB/sample, reaches exact 0) */
static btm_i16 btm_decay_sample(btm_i16 s) {
    if (s > 0) {
        return (btm_i16)(((btm_i32)s * 251) >> 8);
    }
    if (s < 0) {
        return (btm_i16)(-((((btm_i32)(-s)) * 251) >> 8));
    }
    return 0;
}

/* Find best zero-crossing index inside a ring window for click-free +-1 sample drift compensation */
static btm_u32 btm_find_zero_crossing(const btm_ring_t *r, btm_u32 start_rd, btm_u32 count) {
    btm_u32 best_pos = 0u;
    btm_u32 best_score = 0xFFFFFFFFu;
    btm_u32 idx = btm_ring_idx(start_rd);
    btm_i16 prev_l = r->pcm[idx * 2u];
    btm_i16 prev_r = r->pcm[idx * 2u + 1u];
    btm_u32 i;

    for (i = 0u; i < count; i++) {
        btm_i16 cur_l = r->pcm[idx * 2u];
        btm_i16 cur_r = r->pcm[idx * 2u + 1u];
        btm_u32 mag   = btm_abs_i32((btm_i32)cur_l) + btm_abs_i32((btm_i32)cur_r);
        btm_u32 score = mag;

        /* Prefer exact sign crossings with tiny amplitude */
        if (i > 0u) {
            btm_u32 crossed = ((prev_l <= 0 && cur_l >= 0) || (prev_l >= 0 && cur_l <= 0)) ? 1u : 0u;
            if (!crossed) {
                score += 65536u;
            }
            /* Also reward small inter-sample slope */
            score += btm_abs_i32((btm_i32)cur_l - (btm_i32)prev_l);
            score += btm_abs_i32((btm_i32)cur_r - (btm_i32)prev_r);
        } else {
            score += 65536u;
        }

        if (score < best_score) {
            best_score = score;
            best_pos   = i;
        }
        prev_l = cur_l;
        prev_r = cur_r;
        idx++;
        if (idx >= BTM_RING_FRAMES) idx = 0u;
    }
    return best_pos;
}

btm_u32 btm_fill_lpcm_slot(
    btm_ring_t *r,
    btm_i16 *out_s16_stereo,
    btm_u32 frames,
    btm_slot_telemetry_t *telem_out
) {
    btm_u32 wr;
    btm_u32 rd;
    btm_u32 avail;
    btm_u32 consumed = 0u;
    btm_u32 out_i = 0u;
    btm_u8  plc_used = 0u;
    btm_i32 drift_adj = 0;
    btm_u32 peak_abs = 0u;

    if (!r || !out_s16_stereo || frames == 0u) {
        if (telem_out) btm_memzero(telem_out, (btm_u32)sizeof(*telem_out));
        return 0u;
    }

    wr    = btm_load_acq(&r->wr_total);
    rd    = r->rd_total;
    avail = (btm_u32)(wr - rd);

    /* Wait until ring holds one full output slot + target playout cushion before unmuting */
    if (!r->primed) {
        btm_u32 prime_need = frames + r->target_delay_frames;
        if (prime_need > BTM_RING_FRAMES) {
            prime_need = BTM_RING_FRAMES;
        }
        if (avail >= prime_need) {
            r->primed = 1u;
        } else {
            btm_u32 i;
            for (i = 0u; i < frames; i++) {
                r->last_l = btm_decay_sample(r->last_l);
                r->last_r = btm_decay_sample(r->last_r);
                out_s16_stereo[i * 2u]      = r->last_l;
                out_s16_stereo[i * 2u + 1u] = r->last_r;
                {
                    btm_u32 al = btm_abs_i32((btm_i32)r->last_l);
                    btm_u32 ar = btm_abs_i32((btm_i32)r->last_r);
                    if (al > peak_abs) peak_abs = al;
                    if (ar > peak_abs) peak_abs = ar;
                }
            }
            if (telem_out) {
                btm_u16 pk = (peak_abs > 32767u) ? 32767u : (btm_u16)peak_abs;
                telem_out->peak_q15       = pk;
                telem_out->peak_dbfs_q8   = btm_peak_q15_to_dbfs_q8(pk);
                telem_out->peak_dbfs_abs  = btm_dbfs_q8_to_abs_u8(telem_out->peak_dbfs_q8);
                telem_out->clipping       = (pk >= BTM_CLIP_PEAK_Q15) ? 1u : 0u;
                telem_out->buffer_fill_ms = btm_ring_fill_ms(r);
                telem_out->plc_applied    = 0u;
                telem_out->drift_adj      = 0;
            }
            return 0u;
        }
    }

    /*
     * Decide gentle zero-crossing +-1 sample drift adjustment based on post-read cushion:
     *   post_fill = avail - frames
     *   Keep post_fill inside [low_watermark_frames (24 ms) .. high_watermark_frames (80 ms)].
     */
    if (avail > (frames + r->high_watermark_frames) && avail >= (frames + 1u)) {
        /* Phone clock slightly fast -> drop 1 zero-crossing sample from input */
        btm_u32 drop_at = btm_find_zero_crossing(r, rd, frames + 1u);
        btm_u32 idx     = btm_ring_idx(rd);
        btm_u32 in_i;
        for (in_i = 0u; in_i < frames + 1u; in_i++) {
            btm_i16 sl = r->pcm[idx * 2u];
            btm_i16 sr = r->pcm[idx * 2u + 1u];
            idx++;
            if (idx >= BTM_RING_FRAMES) idx = 0u;
            if (in_i == drop_at) continue;
            out_s16_stereo[out_i * 2u]      = sl;
            out_s16_stereo[out_i * 2u + 1u] = sr;
            out_i++;
        }
        consumed = frames + 1u;
        r->drift_dropped++;
        drift_adj = -1;
    } else if (avail < (frames + r->low_watermark_frames) && avail >= (frames - 1u) && frames >= 2u) {
        /* Phone clock slightly slow -> duplicate 1 zero-crossing sample */
        btm_u32 need_in = frames - 1u;
        btm_u32 dup_at  = btm_find_zero_crossing(r, rd, need_in);
        btm_u32 idx     = btm_ring_idx(rd);
        btm_u32 in_i;
        for (in_i = 0u; in_i < need_in; in_i++) {
            btm_i16 sl = r->pcm[idx * 2u];
            btm_i16 sr = r->pcm[idx * 2u + 1u];
            idx++;
            if (idx >= BTM_RING_FRAMES) idx = 0u;
            out_s16_stereo[out_i * 2u]      = sl;
            out_s16_stereo[out_i * 2u + 1u] = sr;
            out_i++;
            if (in_i == dup_at) {
                out_s16_stereo[out_i * 2u]      = sl;
                out_s16_stereo[out_i * 2u + 1u] = sr;
                out_i++;
            }
        }
        consumed = need_in;
        r->drift_duped++;
        drift_adj = 1;
    } else {
        /* Normal 1:1 read, plus smooth micro-PLC fade-to-silence if underrunning */
        btm_u32 take = (avail < frames) ? avail : frames;
        btm_u32 idx  = btm_ring_idx(rd);
        btm_u32 i;
        for (i = 0u; i < take; i++) {
            out_s16_stereo[i * 2u]      = r->pcm[idx * 2u];
            out_s16_stereo[i * 2u + 1u] = r->pcm[idx * 2u + 1u];
            idx++;
            if (idx >= BTM_RING_FRAMES) idx = 0u;
        }
        consumed = take;
        out_i    = take;

        if (take > 0u) {
            r->last_l = out_s16_stereo[(take - 1u) * 2u];
            r->last_r = out_s16_stereo[(take - 1u) * 2u + 1u];
        }

        if (take < frames) {
            plc_used = 1u;
            if (r->underrun_count < 0xFFFFu) {
                r->underrun_count++;
            }
            for (i = take; i < frames; i++) {
                r->last_l = btm_decay_sample(r->last_l);
                r->last_r = btm_decay_sample(r->last_r);
                out_s16_stereo[i * 2u]      = r->last_l;
                out_s16_stereo[i * 2u + 1u] = r->last_r;
                r->plc_frames++;
            }
            out_i = frames;
            /* If completely emptied, require re-priming to prevent stutter oscillation */
            if (take == 0u) {
                r->primed = 0u;
            }
        }
    }

    if (consumed > 0u) {
        r->last_l = out_s16_stereo[(out_i - 1u) * 2u];
        r->last_r = out_s16_stereo[(out_i - 1u) * 2u + 1u];
        btm_store_rel(&r->rd_total, rd + consumed);
    }

    /* Compute output slot peak meter for HUD & BTA1 telemetry */
    {
        btm_u32 i;
        for (i = 0u; i < frames; i++) {
            btm_u32 al = btm_abs_i32((btm_i32)out_s16_stereo[i * 2u]);
            btm_u32 ar = btm_abs_i32((btm_i32)out_s16_stereo[i * 2u + 1u]);
            if (al > peak_abs) peak_abs = al;
            if (ar > peak_abs) peak_abs = ar;
        }
    }

    if (telem_out) {
        btm_u16 pk = (peak_abs > 32767u) ? 32767u : (btm_u16)peak_abs;
        telem_out->peak_q15       = pk;
        telem_out->peak_dbfs_q8   = btm_peak_q15_to_dbfs_q8(pk);
        telem_out->peak_dbfs_abs  = btm_dbfs_q8_to_abs_u8(telem_out->peak_dbfs_q8);
        telem_out->clipping       = (pk >= BTM_CLIP_PEAK_Q15) ? 1u : 0u;
        telem_out->buffer_fill_ms = btm_ring_fill_ms(r);
        telem_out->plc_applied    = plc_used;
        telem_out->drift_adj      = drift_adj;
    }

    return consumed;
}

/* ---- Broadcom BSA stale-pairing self-heal FSM ---- */
static btm_u32 btm_time_reached(btm_u32 now_ms, btm_u32 deadline_ms) {
    /* Wrap-safe signed delta check */
    return ((btm_i32)(now_ms - deadline_ms) >= 0) ? 1u : 0u;
}

static void btm_fsm_record_peer(btm_bt_fsm_t *fsm, const btm_u8 *peer_bd_addr) {
    if (peer_bd_addr) {
        btm_memcpy(fsm->peer_bd_addr, peer_bd_addr, 6u);
        fsm->has_peer_addr = 1u;
    }
}

static void btm_fsm_schedule_relisten(btm_bt_fsm_t *fsm, btm_u32 now_ms) {
    btm_u32 delay = fsm->backoff_ms;
    if (delay < BTM_BACKOFF_INITIAL_MS) {
        delay = BTM_BACKOFF_INITIAL_MS;
    }
    fsm->state = BTM_FSM_RE_LISTEN;
    fsm->retry_deadline_ms = now_ms + delay;
    /* Exponential backoff capped at BTM_BACKOFF_MAX_MS */
    if (delay >= (BTM_BACKOFF_MAX_MS >> 1)) {
        fsm->backoff_ms = BTM_BACKOFF_MAX_MS;
    } else {
        fsm->backoff_ms = delay << 1;
    }
}

void btm_fsm_init(btm_bt_fsm_t *fsm) {
    if (!fsm) return;
    btm_memzero(fsm, (btm_u32)sizeof(*fsm));
    fsm->state      = BTM_FSM_IDLE;
    fsm->backoff_ms = BTM_BACKOFF_INITIAL_MS;
}

btm_u32 btm_fsm_step(
    btm_bt_fsm_t *fsm,
    btm_u32 event,
    btm_u32 now_ms,
    const btm_u8 *peer_bd_addr
) {
    if (!fsm) return BTM_ACT_NONE;
    btm_fsm_record_peer(fsm, peer_bd_addr);

    if (event == BTM_EV_STOP) {
        fsm->state             = BTM_FSM_IDLE;
        fsm->backoff_ms        = BTM_BACKOFF_INITIAL_MS;
        fsm->consecutive_heals = 0u;
        return BTM_ACT_DG_CLOSE_DISABLE;
    }

    if (event == BTM_EV_START) {
        if (fsm->state == BTM_FSM_IDLE) {
            fsm->state             = BTM_FSM_LISTENING;
            fsm->backoff_ms        = BTM_BACKOFF_INITIAL_MS;
            fsm->consecutive_heals = 0u;
            return BTM_ACT_DG_ENABLE_LISTEN;
        }
        return BTM_ACT_NONE;
    }

    if (fsm->state == BTM_FSM_IDLE) {
        return BTM_ACT_NONE;
    }

    /* Bond / link authentication errors trigger automatic stale-bond self-heal */
    if (event == BTM_EV_AUTH_FAIL || event == BTM_EV_KEY_MISSING ||
        event == BTM_EV_LMP_TIMEOUT || event == BTM_EV_REBIND_REQ) {
        btm_u32 cooldown_elapsed = (fsm->stale_bonds_healed_total == 0u) ||
                                   btm_time_reached(now_ms, fsm->last_heal_ms + BTM_HEAL_COOLDOWN_MS);
        fsm->last_error_event = (btm_u8)event;
        fsm->state = BTM_FSM_STALE_PAIR_DETECTED;

        if (cooldown_elapsed) {
            fsm->consecutive_heals = 0u;
        }

        if (fsm->has_peer_addr && fsm->consecutive_heals < BTM_MAX_CONSECUTIVE_HEALS) {
            fsm->state = BTM_FSM_BSA_SEC_REMOVE_DEV;
            fsm->consecutive_heals++;
            fsm->last_heal_ms = now_ms;
            return BTM_ACT_SEC_REMOVE_DEVICE;
        }

        /* No BD_ADDR known yet or heal budget exhausted: back off and re-listen safely */
        btm_fsm_schedule_relisten(fsm, now_ms);
        return BTM_ACT_NONE;
    }

    switch (fsm->state) {
        case BTM_FSM_LISTENING:
            if (event == BTM_EV_SPP_OPEN) {
                fsm->state             = BTM_FSM_STREAMING;
                fsm->backoff_ms        = BTM_BACKOFF_INITIAL_MS;
                fsm->consecutive_heals = 0u;
                fsm->last_rx_ms        = now_ms;
                return BTM_ACT_NONE;
            }
            break;

        case BTM_FSM_STREAMING:
            if (event == BTM_EV_RX_ACTIVITY) {
                fsm->last_rx_ms = now_ms;
                return BTM_ACT_NONE;
            }
            if (event == BTM_EV_SPP_CLOSE) {
                btm_fsm_schedule_relisten(fsm, now_ms);
                return BTM_ACT_NONE;
            }
            if (event == BTM_EV_TICK) {
                if (btm_time_reached(now_ms, fsm->last_rx_ms + BTM_STREAM_TIMEOUT_MS)) {
                    btm_fsm_schedule_relisten(fsm, now_ms);
                    return BTM_ACT_DG_REOPEN_LISTEN;
                }
            }
            break;

        case BTM_FSM_BSA_SEC_REMOVE_DEV:
            if (event == BTM_EV_SEC_REMOVE_DONE) {
                fsm->stale_bonds_healed_total++;
                fsm->stale_bond_healed_flag = 1u;
                fsm->backoff_ms = BTM_BACKOFF_INITIAL_MS;
                btm_fsm_schedule_relisten(fsm, now_ms);
                return BTM_ACT_NONE;
            }
            if (event == BTM_EV_SEC_REMOVE_FAIL) {
                btm_fsm_schedule_relisten(fsm, now_ms);
                return BTM_ACT_NONE;
            }
            break;

        case BTM_FSM_RE_LISTEN:
            if (event == BTM_EV_SPP_OPEN) {
                fsm->state             = BTM_FSM_STREAMING;
                fsm->backoff_ms        = BTM_BACKOFF_INITIAL_MS;
                fsm->consecutive_heals = 0u;
                fsm->last_rx_ms        = now_ms;
                return BTM_ACT_NONE;
            }
            if (event == BTM_EV_TICK && btm_time_reached(now_ms, fsm->retry_deadline_ms)) {
                fsm->state = BTM_FSM_LISTENING;
                fsm->listen_reopens_total++;
                return BTM_ACT_DG_REOPEN_LISTEN;
            }
            break;

        default:
            btm_fsm_schedule_relisten(fsm, now_ms);
            break;
    }

    return BTM_ACT_NONE;
}

/* ---- Integrated camera receiver pipeline ---- */
typedef struct btm_ingest_ctx {
    btm_receiver_t *rx;
    btm_u32         now_ms;
    btm_u32         fsm_action;
} btm_ingest_ctx_t;

static void btm_on_valid_frame(const btm_frame_hdr_t *hdr, const btm_u8 *payload, void *vctx) {
    btm_ingest_ctx_t *ic = (btm_ingest_ctx_t *)vctx;
    btm_receiver_t *rx   = ic->rx;
    btm_u16 flags        = hdr->flags;

    rx->last_rx_flags    = flags;
    rx->last_rx_peak_q15 = hdr->peak_q15;

    if (rx->fsm.state == BTM_FSM_STREAMING) {
        (void)btm_fsm_step(&rx->fsm, BTM_EV_RX_ACTIVITY, ic->now_ms, (const btm_u8 *)0);
    }

    if ((flags & BTM_FLAG_REBIND_REQ) != 0u) {
        rx->rx_rebind_reqs++;
        ic->fsm_action = btm_fsm_step(&rx->fsm, BTM_EV_REBIND_REQ, ic->now_ms, (const btm_u8 *)0);
    }

    if ((flags & BTM_FLAG_KEEPALIVE) != 0u) {
        rx->rx_keepalives++;
        return;
    }

    if ((flags & BTM_FLAG_MUTED) != 0u) {
        btm_u32 silence_frames = BTM_NOMINAL_PKT_SAMPLES;
        if (hdr->payload_bytes > 0u) {
            if ((flags & BTM_FLAG_IMA_ADPCM) != 0u) {
                if ((flags & BTM_FLAG_STEREO) != 0u && hdr->payload_bytes >= 8u) {
                    silence_frames = (btm_u32)(hdr->payload_bytes - 8u);
                } else if (hdr->payload_bytes >= 4u) {
                    silence_frames = (btm_u32)(hdr->payload_bytes - 4u) << 1;
                }
            } else {
                silence_frames = ((flags & BTM_FLAG_STEREO) != 0u)
                               ? ((btm_u32)hdr->payload_bytes >> 2)
                               : ((btm_u32)hdr->payload_bytes >> 1);
            }
        }
        if (silence_frames > BTM_MAX_FRAME_SAMPLES) {
            silence_frames = BTM_MAX_FRAME_SAMPLES;
        }
        (void)btm_ring_push_silence(&rx->ring, silence_frames);
        rx->rx_muted_frames++;
        rx->rx_frames_decoded++;
        return;
    }

    if ((flags & BTM_FLAG_IMA_ADPCM) != 0u) {
        btm_i32 n;
        if ((flags & BTM_FLAG_STEREO) != 0u) {
            n = btm_ima_decode_stereo_block(payload, hdr->payload_bytes,
                                            rx->decode_scratch, BTM_MAX_FRAME_SAMPLES);
        } else {
            n = btm_ima_decode_mono_block_to_stereo(payload, hdr->payload_bytes,
                                                    rx->decode_scratch, BTM_MAX_FRAME_SAMPLES);
        }
        if (n > 0) {
            (void)btm_ring_push_stereo(&rx->ring, rx->decode_scratch, (btm_u32)n);
            rx->rx_frames_decoded++;
        }
        return;
    }

    /* Raw 16-bit LE PCM */
    if ((flags & BTM_FLAG_STEREO) != 0u) {
        btm_u32 frames = (btm_u32)hdr->payload_bytes >> 2;
        btm_u32 i;
        for (i = 0u; i < frames; i++) {
            rx->decode_scratch[i * 2u]      = btm_rd_i16_le(&payload[i * 4u]);
            rx->decode_scratch[i * 2u + 1u] = btm_rd_i16_le(&payload[i * 4u + 2u]);
        }
        (void)btm_ring_push_stereo(&rx->ring, rx->decode_scratch, frames);
        rx->rx_frames_decoded++;
    } else {
        btm_u32 samples = (btm_u32)hdr->payload_bytes >> 1;
        btm_u32 i;
        for (i = 0u; i < samples; i++) {
            btm_i16 s = btm_rd_i16_le(&payload[i * 2u]);
            rx->decode_scratch[i * 2u]      = s;
            rx->decode_scratch[i * 2u + 1u] = s;
        }
        (void)btm_ring_push_stereo(&rx->ring, rx->decode_scratch, samples);
        rx->rx_frames_decoded++;
    }
}

void btm_receiver_init(btm_receiver_t *rx, btm_u32 target_delay_frames) {
    if (!rx) return;
    btm_memzero(rx, (btm_u32)sizeof(*rx));
    btm_parser_init(&rx->parser);
    btm_ring_init(&rx->ring, target_delay_frames);
    btm_fsm_init(&rx->fsm);
}

btm_u32 btm_receiver_ingest(
    btm_receiver_t *rx,
    const btm_u8 *bytes,
    btm_u32 len,
    btm_u32 now_ms,
    btm_u32 *fsm_action_out
) {
    btm_ingest_ctx_t ic;
    btm_u32 frames;
    if (!rx) return 0u;

    ic.rx         = rx;
    ic.now_ms     = now_ms;
    ic.fsm_action = BTM_ACT_NONE;

    frames = btm_parser_feed(&rx->parser, bytes, len, btm_on_valid_frame, &ic);
    if (fsm_action_out) {
        *fsm_action_out = ic.fsm_action;
    }
    return frames;
}

btm_u32 btm_receiver_pull_lpcm_slot(
    btm_receiver_t *rx,
    btm_i16 *out_s16_stereo,
    btm_u32 frames,
    btm_slot_telemetry_t *telem_out
) {
    btm_slot_telemetry_t t;
    btm_u32 consumed;
    if (!rx) return 0u;

    consumed = btm_fill_lpcm_slot(&rx->ring, out_s16_stereo, frames, &t);
    rx->last_slot = t;
    if (telem_out) {
        *telem_out = t;
    }
    return consumed;
}

void btm_receiver_build_ack(const btm_receiver_t *rx, btm_ack_t *out_ack) {
    btm_u16 status = 0u;
    if (!rx || !out_ack) return;

    if (rx->fsm.state == BTM_FSM_STREAMING)         status |= BTA_STAT_CONNECTED;
    if (rx->recording != 0u)                        status |= BTA_STAT_RECORDING;
    if (rx->last_slot.clipping != 0u)               status |= BTA_STAT_CLIPPING;
    if (rx->fsm.stale_bond_healed_flag != 0u)       status |= BTA_STAT_STALE_BOND_HEALED;
    if ((rx->last_rx_flags & BTM_FLAG_MUTED) != 0u) status |= BTA_STAT_MUTED;
    if ((rx->last_rx_flags & BTM_FLAG_IMA_ADPCM) != 0u) status |= BTA_STAT_ADPCM_ACTIVE;

    out_ack->status_flags   = status;
    out_ack->underrun_count = rx->ring.underrun_count;
    out_ack->buffer_fill_ms = btm_ring_fill_ms(&rx->ring);
    out_ack->peak_dbfs_abs  = rx->last_slot.peak_dbfs_abs;
}
