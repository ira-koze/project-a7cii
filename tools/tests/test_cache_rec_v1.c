/*
 * test_cache_rec_v1.c — Exhaustive Host C, WSL2 GCC Clean-Room & WSL2 QEMU AArch64 NEON Parity
 *                       Unit Test Suite for Wave 50 Track 50A (`cache_rec_c2_v1`)
 *
 * Verifies:
 *   1. 0-LSB bit-exact ARM64 NEON vs Scalar parity for UYVY->4:2:0, Loeffler 8x8 FDCT, and MJPEG
 *   2. ISO/IEC 10918-1 Baseline MJPEG marker & byte-stuffing validity across all 4 geometries
 *   3. Circular 240-slot Video + 48 kHz Stereo PCM ring wraparound (3s/5s/10s) & dim-change isolation
 *   4. Full binary QuickTime `.MOV` atom parser: `ftyp qt  `, `mdat`, `moov` -> `mvhd`,
 *      Track 1 `jpeg` + `tref->tmcd`, Track 2 `sowt` 48 kHz stereo PCM (exact A/V sync @ 24/1 & 24000/1001),
 *      Track 3 `tmcd` SMPTE timecode (including midnight 24h wraparound rewind)
 *   5. Ver. 2.01 REC fusion, PRC L0/L1 bank validation, ScreenManager top-SID guard, Fsys atomic naming,
 *      menu callbacks (avail/cond/get/set/commit/putback), NATV_SRC=62 pill, UXMB toasts, mmap_live==0
 *   6. Optional `--dump-mov <out.mov>` to emit a real 3.0s 640x360 SMPTE+1kHz+TC QuickTime clip
 *      for external `ffprobe` / `ffmpeg` decoding verification!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef HOST_TEST
#define HOST_TEST 1
#endif

struct natv_bus;
struct ux_toast_bus;
static struct natv_bus *g_crec_natv_ptr_hook(void);
#define NATV_HOST_BUS_PTR (g_crec_natv_ptr_hook())
#define UXMB_HOST_HOOK 1

#include "cache_rec_core.h"
#include "ux_toast_bus.h"

static struct natv_bus     g_crec_host_natv_bus;
static struct ux_toast_bus g_crec_host_ux_bus;

static struct natv_bus *g_crec_natv_ptr_hook(void) {
    return &g_crec_host_natv_bus;
}

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_crec_host_ux_bus;
}

/* Pull in cache_rec_block.c under HOST_TEST to exercise real menu callbacks & putback lifecycle */
#include "cache_rec_block.c"
struct crec_data g_crec_host_data;

/* Reference scalar symbols compiled from cache_rec_neon.c with -DCREC_FORCE_SCALAR */
extern void ref_crec_uyvy_row_to_420(const crec_u8 *uyvy_row, crec_u32 src_w, crec_u32 dst_w,
                                     crec_u8 *dst_y, crec_u8 *dst_cb, crec_u8 *dst_cr,
                                     crec_u32 emit_chroma);
extern void ref_crec_fdct_8x8_loeffler(crec_i32 data[64]);
extern crec_u32 ref_crec_encode_mjpeg_frame(const crec_u8 *y_plane,
                                            const crec_u8 *cb_plane,
                                            const crec_u8 *cr_plane,
                                            crec_u32 w, crec_u32 h,
                                            crec_u32 quality,
                                            crec_u8 *out_buf, crec_u32 out_cap);

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

static crec_u32 g_prng = 0x50A7C201u;
static crec_u32 next_rand(void) {
    g_prng ^= g_prng << 13u;
    g_prng ^= g_prng >> 17u;
    g_prng ^= g_prng << 5u;
    return g_prng;
}

/* =========================================================================
 * Helper: Strict Baseline JPEG Marker & Scan Validator
 * ========================================================================= */
static int validate_baseline_jpeg(const crec_u8 *buf, crec_u32 len, crec_u32 exp_w, crec_u32 exp_h) {
    if (!buf || len < 64u) return 0;
    if (buf[0] != 0xFFu || buf[1] != 0xD8u) return 0;
    if (buf[len - 2u] != 0xFFu || buf[len - 1u] != 0xD9u) return 0;
    crec_u32 pos = 2u;
    int saw_app0 = 0, saw_dqt = 0, saw_sof0 = 0, saw_dht = 0, saw_sos = 0;
    while (pos + 2u < len) {
        if (buf[pos] != 0xFFu) return 0;
        crec_u8 mk = buf[pos + 1u];
        pos += 2u;
        if (mk == 0xD9u) return 0;
        if (pos + 2u > len) return 0;
        crec_u16 seglen = crec_get_be16(buf + pos);
        if (seglen < 2u || pos + seglen > len) return 0;
        if (mk == 0xE0u) {
            if (seglen >= 7u && memcmp(buf + pos + 2u, "JFIF\0", 5u) == 0) saw_app0++;
        } else if (mk == 0xDBu) {
            saw_dqt++;
        } else if (mk == 0xC0u) {
            if (seglen != 17u) return 0;
            crec_u16 h = crec_get_be16(buf + pos + 3u);
            crec_u16 w = crec_get_be16(buf + pos + 5u);
            if (buf[pos + 2u] != 8u || w != exp_w || h != exp_h || buf[pos + 7u] != 3u) return 0;
            if (buf[pos + 9u] != 0x22u || buf[pos + 12u] != 0x11u || buf[pos + 15u] != 0x11u) return 0;
            saw_sof0++;
        } else if (mk == 0xC4u) {
            saw_dht++;
        } else if (mk == 0xDAu) {
            saw_sos++;
            pos += seglen;
            /* Verify byte stuffing in entropy-coded data up to trailing EOI */
            while (pos < len - 2u) {
                if (buf[pos] == 0xFFu) {
                    if (pos + 1u >= len - 2u || buf[pos + 1u] != 0x00u) return 0;
                    pos += 2u;
                } else {
                    pos++;
                }
            }
            if (pos != len - 2u) return 0;
            break;
        }
        pos += seglen;
    }
    return (saw_app0 == 1 && saw_dqt == 2 && saw_sof0 == 1 && saw_dht == 4 && saw_sos == 1) ? 1 : 0;
}

/* =========================================================================
 * Helper: Full Binary QuickTime `.MOV` Atom Parser & A/V Sync Verifier
 * ========================================================================= */
static crec_u32 find_child_box(const crec_u8 *buf, crec_u32 start, crec_u32 end,
                               const char fourcc[4], crec_u32 *out_size) {
    crec_u32 p = start;
    while (p + 8u <= end) {
        crec_u32 sz = crec_get_be32(buf + p);
        if (sz < 8u || p + sz > end) return 0u;
        if (memcmp(buf + p + 4u, fourcc, 4u) == 0) {
            if (out_size) *out_size = sz;
            return p;
        }
        p += sz;
    }
    return 0u;
}

static crec_u8 *assemble_mov_from_snapshot(crec_scratch_t *sc, crec_u32 *out_total_len) {
    crec_u32 n = sc->snap_count;
    crec_u32 audio_bytes = sc->snap_audio_spf * CREC_AUDIO_FRAME_BYTES;
    crec_u32 cur_off = CREC_MOV_FTYP_SIZE + CREC_MOV_MDAT_HDR_SIZE;
    for (crec_u32 i = 0u; i < n; i++) {
        crec_u32 si = sc->snap_order[i];
        sc->mov_v_offs[i]  = cur_off;
        sc->mov_v_sizes[i] = sc->meta[si].jpeg_len;
        cur_off += sc->meta[si].jpeg_len;
        sc->mov_a_offs[i]  = cur_off;
        cur_off += audio_bytes;
    }
    crec_u32 tmcd_off = cur_off;
    crec_u32 mdat_pay = (cur_off - (CREC_MOV_FTYP_SIZE + CREC_MOV_MDAT_HDR_SIZE)) + CREC_MOV_TMCD_SAMPLE_LEN;
    crec_u32 moov_len = crec_mov_build_moov(sc->moov_buf, CREC_MOOV_BUF_CAP,
                                            sc->mov_v_sizes, sc->mov_v_offs, sc->mov_a_offs,
                                            n, sc->snap_width, sc->snap_height,
                                            sc->snap_ntsc_23976, tmcd_off);
    if (moov_len == 0u) return NULL;
    crec_u32 total = CREC_MOV_FTYP_SIZE + CREC_MOV_MDAT_HDR_SIZE + mdat_pay + moov_len;
    crec_u8 *buf = (crec_u8 *)malloc(total);
    if (!buf) return NULL;

    crec_mov_write_ftyp_and_mdat_hdr(buf, mdat_pay);
    crec_u32 wp = 28u;
    for (crec_u32 i = 0u; i < n; i++) {
        crec_u32 si = sc->snap_order[i];
        memcpy(buf + wp, sc->video_ring[si], sc->meta[si].jpeg_len);
        wp += sc->meta[si].jpeg_len;
        memcpy(buf + wp, sc->audio_ring[si], audio_bytes);
        wp += audio_bytes;
    }
    crec_put_be32(buf + wp, sc->snap_start_tc_frame);
    wp += 4u;
    memcpy(buf + wp, sc->moov_buf, moov_len);
    wp += moov_len;
    if (wp != total) { free(buf); return NULL; }
    *out_total_len = total;
    return buf;
}

static void verify_mov_binary(const crec_u8 *mov, crec_u32 len,
                              crec_u32 exp_frames, crec_u32 exp_w, crec_u32 exp_h,
                              crec_u32 ntsc_23976, crec_u32 exp_tc_frame) {
    crec_u32 exp_delta = ntsc_23976 ? CREC_DELTA_23976 : CREC_DELTA_24P;
    crec_u32 exp_spf   = ntsc_23976 ? CREC_AUDIO_SPF_23976 : CREC_AUDIO_SPF_24P;
    crec_u32 exp_mdur  = exp_frames * exp_delta;
    crec_u32 exp_atot  = exp_frames * exp_spf;

    crec_u32 ftyp_sz = 0u, mdat_sz = 0u, moov_sz = 0u;
    crec_u32 p_ftyp = find_child_box(mov, 0u, len, "ftyp", &ftyp_sz);
    crec_u32 p_mdat = find_child_box(mov, 0u, len, "mdat", &mdat_sz);
    crec_u32 p_moov = find_child_box(mov, 0u, len, "moov", &moov_sz);
    CHK(p_ftyp == 0u && ftyp_sz == 20u && memcmp(mov + 8u, "qt  ", 4u) == 0, "MOV ftyp qt");
    CHK(p_mdat == 20u && mdat_sz > 28u, "MOV mdat right after ftyp");
    CHK(p_moov == p_mdat + mdat_sz && p_moov + moov_sz == len, "MOV moov closes file exactly");

    /* mvhd */
    crec_u32 mvhd_sz = 0u;
    crec_u32 p_mvhd = find_child_box(mov, p_moov + 8u, p_moov + moov_sz, "mvhd", &mvhd_sz);
    CHK(p_mvhd != 0u && mvhd_sz == 108u, "MOV mvhd 108 B");
    CHK(crec_get_be32(mov + p_mvhd + 20u) == CREC_TIMESCALE, "mvhd timescale 24000");
    CHK(crec_get_be32(mov + p_mvhd + 24u) == exp_mdur, "mvhd exact duration");
    CHK(crec_get_be32(mov + p_mvhd + 104u) == 4u, "mvhd next_track_id == 4");

    /* Walk all 3 tracks inside moov */
    int saw_vide = 0, saw_soun = 0, saw_tmcd = 0;
    crec_u32 tp = p_moov + 8u;
    while (tp + 8u <= p_moov + moov_sz) {
        crec_u32 bsz = crec_get_be32(mov + tp);
        CHK(bsz >= 8u && tp + bsz <= p_moov + moov_sz, "moov child box bounds");
        if (memcmp(mov + tp + 4u, "trak", 4u) == 0) {
            crec_u32 tkhd_sz = 0u, mdia_sz = 0u;
            crec_u32 p_tkhd = find_child_box(mov, tp + 8u, tp + bsz, "tkhd", &tkhd_sz);
            crec_u32 p_mdia = find_child_box(mov, tp + 8u, tp + bsz, "mdia", &mdia_sz);
            CHK(p_tkhd != 0u && tkhd_sz == 92u && p_mdia != 0u, "trak has tkhd(92) + mdia");
            crec_u32 tid = crec_get_be32(mov + p_tkhd + 20u);

            crec_u32 mdhd_sz = 0u, hdlr_sz = 0u, minf_sz = 0u;
            crec_u32 p_mdhd = find_child_box(mov, p_mdia + 8u, p_mdia + mdia_sz, "mdhd", &mdhd_sz);
            crec_u32 p_hdlr = find_child_box(mov, p_mdia + 8u, p_mdia + mdia_sz, "hdlr", &hdlr_sz);
            crec_u32 p_minf = find_child_box(mov, p_mdia + 8u, p_mdia + mdia_sz, "minf", &minf_sz);
            CHK(p_mdhd != 0u && mdhd_sz == 32u && p_hdlr != 0u && p_minf != 0u, "mdia subboxes");

            crec_u32 stbl_sz = 0u;
            crec_u32 p_stbl = find_child_box(mov, p_minf + 8u, p_minf + minf_sz, "stbl", &stbl_sz);
            CHK(p_stbl != 0u, "minf has stbl");
            crec_u32 stsd_sz = 0u, stts_sz = 0u, stsc_sz = 0u, stsz_sz = 0u, stco_sz = 0u;
            crec_u32 p_stsd = find_child_box(mov, p_stbl + 8u, p_stbl + stbl_sz, "stsd", &stsd_sz);
            crec_u32 p_stts = find_child_box(mov, p_stbl + 8u, p_stbl + stbl_sz, "stts", &stts_sz);
            crec_u32 p_stsc = find_child_box(mov, p_stbl + 8u, p_stbl + stbl_sz, "stsc", &stsc_sz);
            crec_u32 p_stsz = find_child_box(mov, p_stbl + 8u, p_stbl + stbl_sz, "stsz", &stsz_sz);
            crec_u32 p_stco = find_child_box(mov, p_stbl + 8u, p_stbl + stbl_sz, "stco", &stco_sz);
            CHK(p_stsd && p_stts && p_stsc && p_stsz && p_stco, "stbl complete tables");

            if (memcmp(mov + p_hdlr + 16u, "vide", 4u) == 0) {
                saw_vide++;
                CHK(tid == 1u, "video track id 1");
                CHK((crec_get_be32(mov + p_tkhd + 84u) >> 16u) == exp_w, "video tkhd width");
                CHK((crec_get_be32(mov + p_tkhd + 88u) >> 16u) == exp_h, "video tkhd height");
                crec_u32 tref_sz = 0u;
                crec_u32 p_tref = find_child_box(mov, tp + 8u, tp + bsz, "tref", &tref_sz);
                CHK(p_tref != 0u && memcmp(mov + p_tref + 12u, "tmcd", 4u) == 0 &&
                    crec_get_be32(mov + p_tref + 16u) == 3u, "video tref->tmcd links Track 3");
                CHK(memcmp(mov + p_stsd + 20u, "jpeg", 4u) == 0, "video stsd 4CC == jpeg");
                CHK(crec_get_be16(mov + p_stsd + 48u) == exp_w, "jpeg stsd width");
                CHK(crec_get_be16(mov + p_stsd + 50u) == exp_h, "jpeg stsd height");
                CHK(crec_get_be32(mov + p_stts + 16u) == exp_frames &&
                    crec_get_be32(mov + p_stts + 20u) == exp_delta, "video stts exact count/delta");
                CHK(crec_get_be32(mov + p_stsz + 16u) == exp_frames, "video stsz sample count");
                CHK(crec_get_be32(mov + p_stco + 12u) == exp_frames, "video stco chunk count");
                int all_jpegs_ok = 1;
                for (crec_u32 i = 0u; i < exp_frames; i++) {
                    crec_u32 vsz = crec_get_be32(mov + p_stsz + 20u + i * 4u);
                    crec_u32 vof = crec_get_be32(mov + p_stco + 16u + i * 4u);
                    if (vof < p_mdat + 8u || vof + vsz > p_mdat + mdat_sz ||
                        !validate_baseline_jpeg(mov + vof, vsz, exp_w, exp_h)) {
                        all_jpegs_ok = 0;
                        break;
                    }
                }
                CHK(all_jpegs_ok, "all mdat video frames are valid Baseline JPEGs at stco/stsz");
            } else if (memcmp(mov + p_hdlr + 16u, "soun", 4u) == 0) {
                saw_soun++;
                CHK(tid == 2u, "audio track id 2");
                CHK(crec_get_be32(mov + p_mdhd + 20u) == CREC_AUDIO_RATE, "audio mdhd 48000 Hz");
                CHK(crec_get_be32(mov + p_mdhd + 24u) == exp_atot, "audio mdhd exact sample count");
                /* Exact zero-drift A/V sync proof: video_dur / 24000 == audio_dur / 48000 */
                CHK((crec_u64)exp_mdur * (crec_u64)CREC_AUDIO_RATE ==
                    (crec_u64)exp_atot * (crec_u64)CREC_TIMESCALE, "exact zero-drift A/V duration parity");
                CHK(memcmp(mov + p_stsd + 20u, "sowt", 4u) == 0, "audio stsd 4CC == sowt");
                CHK(crec_get_be16(mov + p_stsd + 40u) == 2u, "sowt 2 channels");
                CHK(crec_get_be16(mov + p_stsd + 42u) == 16u, "sowt 16-bit");
                CHK(crec_get_be32(mov + p_stsd + 48u) == (CREC_AUDIO_RATE << 16u), "sowt 48000.0 fixed rate");
                CHK(crec_get_be32(mov + p_stsc + 20u) == exp_spf, "audio stsc samples_per_chunk");
                CHK(crec_get_be32(mov + p_stsz + 12u) == 4u, "audio stsz constant sample_size == 4 B");
                CHK(crec_get_be32(mov + p_stsz + 16u) == exp_atot, "audio stsz total samples");
                CHK(crec_get_be32(mov + p_stco + 12u) == exp_frames, "audio stco chunk count");
                int all_aud_bounds = 1;
                for (crec_u32 i = 0u; i < exp_frames; i++) {
                    crec_u32 aof = crec_get_be32(mov + p_stco + 16u + i * 4u);
                    if (aof < p_mdat + 8u || aof + exp_spf * 4u > p_mdat + mdat_sz) {
                        all_aud_bounds = 0;
                        break;
                    }
                }
                CHK(all_aud_bounds, "all mdat audio chunks within mdat bounds");
            } else if (memcmp(mov + p_hdlr + 16u, "tmcd", 4u) == 0) {
                saw_tmcd++;
                CHK(tid == 3u, "tmcd track id 3");
                crec_u32 gmhd_sz = 0u;
                crec_u32 p_gmhd = find_child_box(mov, p_minf + 8u, p_minf + minf_sz, "gmhd", &gmhd_sz);
                CHK(p_gmhd != 0u, "tmcd has gmhd");
                CHK(crec_get_be32(mov + p_stsd + 16u) == 36u &&
                    memcmp(mov + p_stsd + 20u, "tmcd", 4u) == 0, "tmcd stsd 36 B");
                CHK(crec_get_be32(mov + p_stsd + 40u) == CREC_TIMESCALE, "tmcd timescale 24000");
                CHK(crec_get_be32(mov + p_stsd + 44u) == exp_delta, "tmcd frame_dur exact");
                CHK(mov[p_stsd + 48u] == 24u, "tmcd 24 fps");
                crec_u32 tof = crec_get_be32(mov + p_stco + 16u);
                CHK(tof >= p_mdat + 8u && tof + 4u == p_mdat + mdat_sz, "tmcd sample at end of mdat");
                CHK(crec_get_be32(mov + tof) == exp_tc_frame, "tmcd BE start frame number exact");
            }
        }
        tp += bsz;
    }
    CHK(saw_vide == 1 && saw_soun == 1 && saw_tmcd == 1, "MOV contains exact vide + soun + tmcd tracks");
}

/* =========================================================================
 * Test 1: 0-LSB NEON vs Scalar Parity (UYVY->4:2:0, Loeffler FDCT, MJPEG)
 * ========================================================================= */
static void test_neon_vs_scalar_parity(void) {
    /* 1A. UYVY -> 4:2:0 parity across 640, 480, 320 and aspect scaling */
    crec_u8 uyvy[640u * 2u];
    for (crec_u32 i = 0u; i < sizeof(uyvy); i++) uyvy[i] = (crec_u8)((next_rand() >> 16u) & 0xFFu);

    const crec_u32 ws[4][2] = { {640u, 640u}, {480u, 480u}, {320u, 320u}, {640u, 480u} };
    for (crec_u32 k = 0u; k < 4u; k++) {
        crec_u32 sw = ws[k][0], dw = ws[k][1];
        for (crec_u32 ec = 0u; ec <= 1u; ec++) {
            crec_u8 y1[640], cb1[320], cr1[320], y2[640], cb2[320], cr2[320];
            memset(y1, 0xAA, sizeof(y1)); memset(cb1, 0x55, sizeof(cb1)); memset(cr1, 0x55, sizeof(cr1));
            memset(y2, 0xAA, sizeof(y2)); memset(cb2, 0x55, sizeof(cb2)); memset(cr2, 0x55, sizeof(cr2));
            crec_uyvy_row_to_420(uyvy, sw, dw, y1, cb1, cr1, ec);
            ref_crec_uyvy_row_to_420(uyvy, sw, dw, y2, cb2, cr2, ec);
            CHK(memcmp(y1, y2, sizeof(y1)) == 0 &&
                memcmp(cb1, cb2, sizeof(cb1)) == 0 &&
                memcmp(cr1, cr2, sizeof(cr1)) == 0, "UYVY->4:2:0 0-LSB NEON==Scalar");
        }
    }

    /* 1B. Loeffler 8x8 FDCT edge cases + 128 random blocks -> 0-LSB parity! */
    crec_i32 b_ne[64], b_sc[64];
    /* Constant +127 & -128 DC exactness */
    for (int v = -128; v <= 127; v += 255) {
        for (int i = 0; i < 64; i++) b_ne[i] = b_sc[i] = v;
        crec_fdct_8x8_loeffler(b_ne);
        ref_crec_fdct_8x8_loeffler(b_sc);
        CHK(memcmp(b_ne, b_sc, sizeof(b_ne)) == 0, "FDCT const block NEON==Scalar");
        CHK(b_ne[0] == v * 64, "FDCT const block exact 8x-scaled DC");
        int ac_zero = 1;
        for (int i = 1; i < 64; i++) if (b_ne[i] != 0) ac_zero = 0;
        CHK(ac_zero, "FDCT const block all 63 AC == 0");
    }
    /* Checkerboard max contrast */
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            b_ne[r * 8 + c] = b_sc[r * 8 + c] = ((r + c) & 1) ? 127 : -128;
    crec_fdct_8x8_loeffler(b_ne);
    ref_crec_fdct_8x8_loeffler(b_sc);
    CHK(memcmp(b_ne, b_sc, sizeof(b_ne)) == 0, "FDCT checkerboard 0-LSB NEON==Scalar");

    /* 128 pseudo-random 8x8 blocks across full [-128..+127] */
    int all_fdct_exact = 1;
    for (int t = 0; t < 128; t++) {
        for (int i = 0; i < 64; i++) {
            crec_i32 v = (crec_i32)(next_rand() & 0xFFu) - 128;
            b_ne[i] = b_sc[i] = v;
        }
        crec_fdct_8x8_loeffler(b_ne);
        ref_crec_fdct_8x8_loeffler(b_sc);
        if (memcmp(b_ne, b_sc, sizeof(b_ne)) != 0) { all_fdct_exact = 0; break; }
    }
    CHK(all_fdct_exact, "FDCT 128 random 8x8 blocks 0-LSB NEON==Scalar (8,192 coeffs)");

    /* 1C. Full MJPEG bitstream bit-exactness across all 4 geometries */
    static crec_u8 py[CREC_LV_Y_CAP], pcb[CREC_LV_C_CAP], pcr[CREC_LV_C_CAP];
    static crec_u8 j1[CREC_FRAME_MAX_BYTES], j2[CREC_FRAME_MAX_BYTES];
    const crec_u32 dims[4][2] = { {640u, 360u}, {480u, 320u}, {320u, 184u}, {320u, 216u} };
    for (crec_u32 d = 0u; d < 4u; d++) {
        crec_u32 w = dims[d][0], h = dims[d][1];
        crec_synth_smpte_bars_420(py, pcb, pcr, w, h, d * 7u);
        crec_u32 l1 = crec_encode_mjpeg_frame(py, pcb, pcr, w, h, CREC_JPEG_QUALITY_STD, j1, sizeof(j1));
        crec_u32 l2 = ref_crec_encode_mjpeg_frame(py, pcb, pcr, w, h, CREC_JPEG_QUALITY_STD, j2, sizeof(j2));
        CHK(l1 > 1000u && l1 == l2 && memcmp(j1, j2, l1) == 0, "MJPEG full-frame 0-LSB NEON==Scalar");
        CHK(validate_baseline_jpeg(j1, l1, w, h), "MJPEG valid Baseline ISO 10918-1 bitstream");
    }
    /* Overflow protection */
    CHK(crec_encode_mjpeg_frame(py, pcb, pcr, 320u, 184u, 78u, j1, 256u) == 0u, "MJPEG rejects undersized buffer");
}

/* =========================================================================
 * Test 2: Ring Wraparound (3s/5s/10s), Audio Sync, MOV Binary Verification
 * ========================================================================= */
static void test_ring_audio_and_mov(const char *dump_mov_path) {
    CHK(sizeof(crec_scratch_t) <= 24u * 1024u * 1024u, "crec_scratch_t <= 24 MiB");
    crec_scratch_t *sc = (crec_scratch_t *)calloc(1u, sizeof(crec_scratch_t));
    CHK(sc != NULL, "allocate crec_scratch_t");
    if (!sc) return;

    crec_ring_reset(sc);

    /* Audio FIFO overflow + silence fallback + 1 kHz -20 dBFS tone calibration */
    crec_i16 tone[CREC_AUDIO_SPF_24P * 2u];
    crec_u32 ph = 0u;
    crec_synth_1khz_stereo(tone, CREC_AUDIO_SPF_24P, &ph);
    crec_i32 peak = 0;
    for (crec_u32 i = 0u; i < CREC_AUDIO_SPF_24P * 2u; i++) {
        crec_i32 a = tone[i] < 0 ? -tone[i] : tone[i];
        if (a > peak) peak = a;
    }
    CHK(peak == 4634, "1 kHz -20 dBFS exact peak == 4634");
    CHK(tone[0] == tone[96] && tone[2] == tone[98] && tone[24] == 4634 && tone[72] == -4634,
        "1 kHz exact 48-sample period @ 48 kHz");

    /* Push 10,000 stereo frames (> 8,192 FIFO) -> verify clean wrap & pull */
    for (int k = 0; k < 5; k++) crec_aud_fifo_push(sc, tone, CREC_AUDIO_SPF_24P);
    CHK((crec_u32)(sc->aud_fifo_wp - sc->aud_fifo_rp) == CREC_AUDIO_FIFO_FRAMES, "audio FIFO caps cleanly at 8192");
    crec_i16 pulled[CREC_AUDIO_SPF_24P * 2u];
    crec_u32 got_live = crec_aud_fifo_pull_exact(sc, pulled, CREC_AUDIO_SPF_24P);
    CHK(got_live == 1u, "audio FIFO pull returns live=1");
    /* Drain completely and verify silence fallback */
    crec_ring_reset(sc);
    memset(pulled, 0x7F, sizeof(pulled));
    CHK(crec_aud_fifo_pull_exact(sc, pulled, CREC_AUDIO_SPF_24P) == 0u, "empty audio FIFO returns live=0");
    int all_silent = 1;
    for (crec_u32 i = 0u; i < CREC_AUDIO_SPF_24P * 2u; i++) if (pulled[i] != 0) all_silent = 0;
    CHK(all_silent, "empty audio FIFO pads exact silence");

    /* Push 300 frames of 320x184 (> 240 ring slots) to test circular wraparound! */
    ph = 0u;
    for (crec_u32 fi = 0u; fi < 300u; fi++) {
        crec_synth_smpte_bars_420(sc->lv_y, sc->lv_cb, sc->lv_cr, 320u, 184u, fi);
        crec_synth_1khz_stereo(tone, CREC_AUDIO_SPF_24P, &ph);
        crec_u32 jl = crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                           320u, 184u, CREC_JPEG_QUALITY_STD,
                                           tone, CREC_AUDIO_SPF_24P, 1u, (crec_u64)fi * 42ULL);
        if (jl == 0u) { CHK(0, "ring push failed"); break; }
    }
    CHK(sc->ring_count == CREC_RING_SLOTS && sc->ring_head == 60u && sc->frame_seq == 300u,
        "circular ring wraparound after 300 pushes");

    /* Snapshot 3s (72f), 5s (120f), 10s (240f) -> verify exact newest seq order & binary MOV! */
    const crec_u32 wants[3] = { CREC_FRAMES_3S, CREC_FRAMES_5S, CREC_FRAMES_10S };
    for (int m = 0; m < 3; m++) {
        crec_smpte_tc_t end_tc = { 1u, 0u, (crec_u8)(wants[m] / 24u), 0u };
        crec_u32 sn = crec_ring_snapshot(sc, wants[m], &end_tc, 0u);
        CHK(sn == wants[m], "snapshot exact frame count (3s/5s/10s)");
        CHK(sc->meta[sc->snap_order[0]].seq == 300u - wants[m] + 1u &&
            sc->meta[sc->snap_order[sn - 1u]].seq == 300u, "snapshot takes exact newest frames");
        int mono = 1;
        for (crec_u32 i = 1u; i < sn; i++) {
            if (sc->meta[sc->snap_order[i]].seq != sc->meta[sc->snap_order[i - 1u]].seq + 1u) mono = 0;
        }
        CHK(mono, "snapshot frame seq strictly monotonic");

        crec_u32 mov_len = 0u;
        crec_u8 *mov = assemble_mov_from_snapshot(sc, &mov_len);
        CHK(mov != NULL && mov_len > 10000u, "assemble MOV from snapshot");
        if (mov) {
            verify_mov_binary(mov, mov_len, sn, 320u, 184u, 0u, 24u * 3600u /* 01:00:00:00 */);
            free(mov);
        }
    }

    /* Test 23.976p (24000/1001, 2002 spf) + 480x320 + midnight TC wraparound (00:00:02:00 - 120f -> 23:59:57:00) */
    crec_ring_reset(sc);
    crec_i16 tone_ntsc[CREC_AUDIO_SPF_23976 * 2u];
    ph = 0u;
    for (crec_u32 fi = 0u; fi < CREC_FRAMES_5S; fi++) {
        crec_synth_smpte_bars_420(sc->lv_y, sc->lv_cb, sc->lv_cr, 480u, 320u, fi);
        crec_synth_1khz_stereo(tone_ntsc, CREC_AUDIO_SPF_23976, &ph);
        (void)crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                   480u, 320u, CREC_JPEG_QUALITY_STD,
                                   tone_ntsc, CREC_AUDIO_SPF_23976, 1u, (crec_u64)fi * 42ULL);
    }
    crec_smpte_tc_t mid_tc = { 0u, 0u, 2u, 0u };
    crec_u32 sn_ntsc = crec_ring_snapshot(sc, CREC_FRAMES_5S, &mid_tc, 1u);
    CHK(sn_ntsc == CREC_FRAMES_5S, "NTSC 5s snapshot count");
    crec_u32 exp_wrap_tc = (23u * 3600u + 59u * 60u + 57u) * 24u;
    CHK(sc->snap_start_tc_frame == exp_wrap_tc, "midnight 24h TC rewind exact (23:59:57:00)");
    crec_u32 mlen2 = 0u;
    crec_u8 *mov2 = assemble_mov_from_snapshot(sc, &mlen2);
    CHK(mov2 != NULL, "assemble 23.976p 480x320 MOV");
    if (mov2) {
        verify_mov_binary(mov2, mlen2, sn_ntsc, 480u, 320u, 1u, exp_wrap_tc);
        free(mov2);
    }

    /* Test resolution-change boundary isolation: 5x 640x360 appended after 480x320 -> only 5x 640x360 snapshotted! */
    for (crec_u32 fi = 0u; fi < 5u; fi++) {
        crec_synth_smpte_bars_420(sc->lv_y, sc->lv_cb, sc->lv_cr, 640u, 360u, fi);
        (void)crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                   640u, 360u, CREC_JPEG_QUALITY_STD,
                                   tone, CREC_AUDIO_SPF_24P, 1u, (crec_u64)fi * 42ULL);
    }
    crec_smpte_tc_t t1 = { 1u, 0u, 0u, 5u };
    CHK(crec_ring_snapshot(sc, 120u, &t1, 0u) == 5u && sc->snap_width == 640u && sc->snap_height == 360u,
        "resolution-change boundary truncates cleanly to uniform 640x360");

    /* Generate full 3.0s (72f) 640x360 Self-Test Clip and optionally dump for real FFmpeg/FFprobe! */
    crec_ring_reset(sc);
    ph = 0u;
    for (crec_u32 fi = 0u; fi < CREC_FRAMES_3S; fi++) {
        crec_synth_smpte_bars_420(sc->lv_y, sc->lv_cb, sc->lv_cr, 640u, 360u, fi);
        crec_synth_1khz_stereo(tone, CREC_AUDIO_SPF_24P, &ph);
        (void)crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                   640u, 360u, CREC_JPEG_QUALITY_STD,
                                   tone, CREC_AUDIO_SPF_24P, 1u, (crec_u64)fi * 42ULL);
    }
    crec_smpte_tc_t st_tc = { 1u, 0u, 3u, 0u };
    CHK(crec_ring_snapshot(sc, CREC_FRAMES_3S, &st_tc, 0u) == CREC_FRAMES_3S, "Self-Test 72f 640x360 snapshot");
    crec_u32 st_len = 0u;
    crec_u8 *st_mov = assemble_mov_from_snapshot(sc, &st_len);
    CHK(st_mov != NULL, "Self-Test 640x360 MOV assembly");
    if (st_mov) {
        verify_mov_binary(st_mov, st_len, CREC_FRAMES_3S, 640u, 360u, 0u, 24u * 3600u);
        /* Wave 52E: Verify in-camera MOV moov index parser + Baseline MJPEG->RGBA4444 review decoder & HUD! */
        crec_u32 mdat_sz = crec_get_be32(st_mov + 20u);
        crec_u32 moov_off = 20u + mdat_sz;
        crec_u32 rv_offs[CREC_RING_SLOTS], rv_szs[CREC_RING_SLOTS], mw = 0u, mh = 0u;
        crec_u32 rnf = crec_mov_parse_video_index(st_mov + moov_off, st_len - moov_off,
                                                  rv_offs, rv_szs, CREC_RING_SLOTS, &mw, &mh);
        CHK(rnf == CREC_FRAMES_3S && mw == 640u && mh == 360u, "MOV review moov parser extracts 72f 640x360");
        crec_u32 dw = 0u, dh = 0u;
        CHK(crec_decode_mjpeg_to_rgba4444(st_mov + rv_offs[0], rv_szs[0], sc->rev_fb[0], CREC_REV_FB_PX, &dw, &dh) == 1u,
            "MJPEG review decoder decodes frame 0");
        CHK(dw == 320u && dh == 180u, "640x360 decodes 2:1 to 320x180 8-bit ABGR8888");
        /* Bar 0 (x=20) = White (high RGB), Bar 5 (x=220) = Red (high R, low G/B), Bar 7 (x=300) = Black */
        crec_u32 p_wht = sc->rev_fb[0][40u * 320u + 20u];
        crec_u32 p_red = sc->rev_fb[0][40u * 320u + 220u];
        crec_u32 p_blk = sc->rev_fb[0][40u * 320u + 300u];
        CHK((p_wht & 0xFFu) >= 210u && ((p_wht >> 8u) & 0xFFu) >= 210u && ((p_wht >> 16u) & 0xFFu) >= 210u, "Decoded White bar 8-bit");
        CHK((p_red & 0xFFu) >= 200u && ((p_red >> 8u) & 0xFFu) <= 40u, "Decoded Red bar 8-bit");
        CHK((p_blk & 0xFFu) <= 32u && ((p_blk >> 8u) & 0xFFu) <= 32u, "Decoded Black bar 8-bit");
        static crec_u16 rev_lcd[640u * 480u];
        CHK(crec_draw_review_overlay_offbitmap(rev_lcd, 640u, 480u, 640u, 1u,
                                               sc->rev_fb[0], dw, dh, 7u, 1u, 12u, rnf, 0u) == 1u,
            "Review player overlay renders with 4x4 Bayer dithering on 640x480 LCD");

        /* Wave 53 VFR real-time 1.00x MOV timing regression (8 fps -> 125 ms/frame exact stts + stsc A/V sync!) */
        crec_ring_reset(sc);
        for (crec_u32 fi = 0u; fi < 10u; fi++) {
            crec_synth_smpte_bars_420(sc->lv_y, sc->lv_cb, sc->lv_cr, 320u, 184u, fi);
            (void)crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                       320u, 184u, CREC_JPEG_QUALITY_STD,
                                       tone, CREC_AUDIO_SPF_24P, 1u, 1000ULL + (crec_u64)fi * 125ULL);
        }
        crec_smpte_tc_t vtc = { 1u, 0u, 5u, 0u };
        CHK(crec_ring_snapshot(sc, CREC_FRAMES_3S, &vtc, 0u) == 10u, "VFR 10f snapshot");
        crec_u32 v_tot_ms = 0u;
        crec_u32 vfr_flag = crec_compute_frame_durs_ms(sc, sc->mov_v_durs_ms, &v_tot_ms);
        CHK(vfr_flag == 1u && v_tot_ms == 1250u && sc->mov_v_durs_ms[0] == 125u, "VFR 8 fps -> exact 1250 ms");
        crec_u32 voff = 28u;
        for (crec_u32 i = 0u; i < 10u; i++) {
            sc->mov_v_offs[i]  = voff;
            sc->mov_v_sizes[i] = sc->meta[sc->snap_order[i]].jpeg_len;
            voff += sc->mov_v_sizes[i];
            sc->mov_a_offs[i]  = voff;
            voff += sc->mov_v_durs_ms[i] * 48u * 4u;
        }
        crec_u32 vml = crec_mov_build_moov_ex(sc->moov_buf, CREC_MOOV_BUF_CAP,
                                              sc->mov_v_sizes, sc->mov_v_offs, sc->mov_a_offs,
                                              sc->mov_v_durs_ms, 10u, 320u, 184u, 0u, voff);
        CHK(vml > 500u, "VFR moov builds cleanly");
        crec_u32 po[CREC_RING_SLOTS], ps[CREC_RING_SLOTS], pd[CREC_RING_SLOTS], pw = 0u, ph2 = 0u;
        crec_u32 pnf = crec_mov_parse_video_index_ex(sc->moov_buf, vml, po, ps, pd, CREC_RING_SLOTS, &pw, &ph2);
        CHK(pnf == 10u && pw == 320u && ph2 == 184u && pd[0] == 125u && pd[9] == 125u,
            "VFR moov stts round-trips exact 125 ms frame duration for 1.00x Review Player");
        if (dump_mov_path) {
            FILE *fp = fopen(dump_mov_path, "wb");
            CHK(fp != NULL, "open --dump-mov output path");
            if (fp) {
                CHK(fwrite(st_mov, 1u, st_len, fp) == st_len, "write --dump-mov complete");
                fclose(fp);
            }
        }
        free(st_mov);
    }

    free(sc);
}

/* =========================================================================
 * Test 3: REC Fusion, TC Decode, PRC L0/L1, ScreenMgr, Fsys & Callbacks
 * ========================================================================= */
static void test_platform_and_callbacks(void) {
    /* Ver. 2.01 REC fusion (procam 3/4 & master 4 are Movie STANDBY, NOT REC!) */
    CHK(crec_fuse_rec_status3(0u, 0u, 0u) == 0u && !crec_is_rec_active(0u) && !crec_is_rec_busy(0u), "REC idle");
    CHK(crec_fuse_rec_status3(0u, 3u, 0u) == 0u && crec_fuse_rec_status3(4u, 4u, 3u) == 0u, "Movie Standby procam 3/4 & master 4 == 0");
    CHK(crec_fuse_rec_status3(0u, 1u, 0u) == 1u && crec_is_rec_active(1u) && crec_is_rec_busy(1u), "REC starting");
    CHK(crec_fuse_rec_status3(0u, 2u, 0u) == 2u && crec_is_rec_active(2u) && crec_is_rec_busy(2u), "REC active");
    CHK(crec_fuse_rec_status3(3u, 3u, 0u) == 3u && !crec_is_rec_active(3u) && crec_is_rec_busy(3u), "master==3 closing busy");

    /* Sony TC decode (direct, BCD, raw bytes, zero fallback) */
    crec_smpte_tc_t tc;
    crec_decode_sony_tc(12u, 34u, 56u, 18u, &tc);
    CHK(tc.hh == 12u && tc.mm == 34u && tc.ss == 56u && tc.ff == 18u, "TC decode direct u32");
    crec_decode_sony_tc(0x14253612u, 0u, 0u, 0u, &tc);
    CHK(tc.hh == 14u && tc.mm == 25u && tc.ss == 36u && tc.ff == 12u, "TC decode packed BCD");
    crec_decode_sony_tc(0u, 0u, 0u, 0u, &tc);
    CHK(tc.hh == 1u && tc.mm == 0u && tc.ss == 0u && tc.ff == 0u, "TC decode zero -> 01:00:00:00");

    /* PRC L0/L1 parser across all 3 Ver. 2.01 DRAM banks */
    crec_u8 slot[0x68];
    memset(slot, 0, sizeof(slot));
    /* L0: 640x360 in 8G CP DRAM */
    crec_u64 pa0 = 0x802000000ULL;
    memcpy(slot + 0x00u, &pa0, 8u);
    slot[0x08u] = 0x80u; slot[0x09u] = 0x02u; /* canvas_w = 640 */
    slot[0x0Au] = 0x68u; slot[0x0Bu] = 0x01u; /* height   = 360 */
    slot[0x0Cu] = 0x80u; slot[0x0Du] = 0x02u; /* valid_w  = 640 */
    slot[0x0Eu] = 0x68u; slot[0x0Fu] = 0x01u; /* valid_h  = 360 */
    /* L1: 320x216 in 5G CP DRAM */
    crec_u64 pa1 = 0x501000000ULL;
    memcpy(slot + 0x10u, &pa1, 8u);
    slot[0x18u] = 0x40u; slot[0x19u] = 0x01u; /* canvas_w = 320 */
    slot[0x1Au] = 0xD8u; slot[0x1Bu] = 0x00u; /* height   = 216 */
    slot[0x1Cu] = 0x40u; slot[0x1Du] = 0x01u; /* valid_w  = 320 */
    slot[0x1Eu] = 0xD8u; slot[0x1Fu] = 0x00u; /* valid_h  = 216 */

    crec_prc_desc_t pd;
    crec_u32 ow = 0u, oh = 0u;
    CHK(crec_parse_prc_slot_l0_first(slot, 32768u, &pd) == 1 && pd.level == 0u && pd.bank == CREC_BANK_CP_DRAM_8G,
        "PRC L0 preferred @ 32 KiB DMM (8G bank)");
    crec_choose_output_dims(&pd, &ow, &oh);
    CHK(ow == 640u && oh == 360u, "PRC L0 16:9 -> 640x360");

    CHK(crec_parse_prc_slot_l0_first(slot, 4096u, &pd) == 1 && pd.level == 1u && pd.bank == CREC_BANK_CP_DRAM_5G,
        "PRC L1 fallback @ 4 KiB DMM (5G bank)");
    crec_choose_output_dims(&pd, &ow, &oh);
    CHK(ow == 320u && oh == 216u, "PRC L1 3:2 -> 320x216");

    /* ScreenManager & LiveView guard */
    crec_u64 view9[9] = { 0 }, ctrl3[3] = { 1ULL, 0ULL, 0ULL };
    crec_u32 sid3[3]  = { 0u, 0u, 0u };
    CHK(crec_should_buffer_live(3u, crec_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 1, "Movie LiveView buffers");
    CHK(crec_should_buffer_live(2u, crec_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 1, "Stills LiveView buffers");
    CHK(crec_should_buffer_live(4u, crec_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0, "Playback pauses buffer");
    ctrl3[2] = 1ULL; sid3[2] = 0x2E1u;
    CHK(crec_should_buffer_live(3u, crec_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0, "Menu pauses buffer");

    /* Atomic Fsys path & basename + formatting */
    const char *bn = crec_fsys_basename_only("C:/DCIM/103PREC/PREC_0042.MOV");
    CHK(bn != NULL && strcmp(bn, "PREC_0042.MOV") == 0, "Fsys basename-only extraction");
    char fn[16];
    crec_format_prec_name(fn, 42u, "MOV");
    CHK(strcmp(fn, "PREC_0042.MOV") == 0 && crec_parse_prec_seq(fn) == 42u, "PREC_0042.MOV roundtrip");
    char toast[48], pill[NATV_PILL_TEXT_CAP];
    crec_format_saved_toast(toast, 1u, CREC_FRAMES_5S);
    CHK(strcmp(toast, "PRE-REC SAVED * PREC_0001.MOV (5.0S)") == 0 && strlen(toast) <= 47u, "saved toast format");
    crec_format_natv_pill(pill, CREC_ROW_10S, CREC_PHASE_ROLLING, CREC_FRAMES_10S);
    CHK(strcmp(pill, "PRE-REC 10.0S") == 0 && strlen(pill) <= 19u, "NATV pill 10.0S format");

    /* Cinema Line Minimal Top-Bar `PRE` Indicator (safe zone y=42..431, Porter-Duff UNDER, flashing amber save dot!) */
    {
        char badge[8];
        CHK(crec_format_pre_badge(badge, CREC_ROW_3S,  CREC_PHASE_ROLLING)   == 6u && strcmp(badge, "PRE 3S")  == 0, "PRE 3S badge");
        CHK(crec_format_pre_badge(badge, CREC_ROW_5S,  CREC_PHASE_ROLLING)   == 6u && strcmp(badge, "PRE 5S")  == 0, "PRE 5S badge");
        CHK(crec_format_pre_badge(badge, CREC_ROW_10S, CREC_PHASE_ROLLING)   == 7u && strcmp(badge, "PRE 10S") == 0, "PRE 10S badge");
        CHK(crec_format_pre_badge(badge, CREC_ROW_5S,  CREC_PHASE_FLUSHING)  == 3u && strcmp(badge, "PRE")     == 0, "PRE flushing badge");
        CHK(crec_format_pre_badge(badge, CREC_ROW_5S,  CREC_PHASE_REC_YIELD) == 3u && strcmp(badge, "PRE")     == 0, "PRE rec-yield badge");
        CHK(crec_format_pre_badge(badge, CREC_ROW_OFF, CREC_PHASE_IDLE)      == 0u, "PRE off badge empty");

        static crec_u16 fb16[640u * 480u];
        static crec_u32 fb32[1024u * 768u];
        memset(fb16, 0, sizeof(fb16));
        /* Opaque Sony HUD sentinel inside indicator area & bottom-bar sentinels */
        fb16[47u * 640u + 20u]  = 0xF00Fu;
        fb16[432u * 640u + 50u] = 0x123Fu;
        fb16[470u * 640u + 50u] = 0x456Fu;
        CHK(crec_draw_pre_indicator_offbitmap(fb16, 640u, 480u, 640u, 1u,
                                              CREC_ROW_5S, CREC_PHASE_ROLLING,
                                              CREC_FRAMES_5S, CREC_FRAMES_5S, 1u) == 1u, "draw PRE 5S RGBA4444");
        /* 0 px touched outside safe zone y=[42..431]! */
        crec_u32 bad_out = 0u;
        for (crec_u32 y = 0u; y < 42u; y++)
            for (crec_u32 x = 0u; x < 640u; x++) if (fb16[y * 640u + x] != 0u) bad_out++;
        for (crec_u32 y = 432u; y < 480u; y++)
            for (crec_u32 x = 0u; x < 640u; x++) {
                crec_u16 exp = (y == 432u && x == 50u) ? 0x123Fu : ((y == 470u && x == 50u) ? 0x456Fu : 0u);
                if (fb16[y * 640u + x] != exp) bad_out++;
            }
        CHK(bad_out == 0u, "PRE indicator 0 px overlap on top bar y<42 & bottom bar y>=432");
        CHK(fb16[47u * 640u + 20u] == 0xF00Fu, "PRE indicator Porter-Duff UNDER preserves opaque Sony HUD");
        CHK(fb16[48u * 640u + 14u] == 0x3EDFu, "PRE 5S ready dot is Cinema teal");

        /* Verify flashing amber dot while saving (CREC_PHASE_FLUSHING flash_on=1 vs flash_on=0) */
        memset(fb16, 0, sizeof(fb16));
        CHK(crec_draw_pre_indicator_offbitmap(fb16, 640u, 480u, 640u, 1u,
                                              CREC_ROW_5S, CREC_PHASE_FLUSHING, 120u, 120u, 1u) == 1u, "draw PRE saving flash=1");
        crec_u16 dot_on = fb16[48u * 640u + 14u];
        memset(fb16, 0, sizeof(fb16));
        CHK(crec_draw_pre_indicator_offbitmap(fb16, 640u, 480u, 640u, 1u,
                                              CREC_ROW_5S, CREC_PHASE_FLUSHING, 120u, 120u, 0u) == 1u, "draw PRE saving flash=0");
        crec_u16 dot_off = fb16[48u * 640u + 14u];
        CHK(dot_on == 0xFA2Fu && dot_off == 0x420Fu && dot_on != dot_off, "PRE saving flashing amber dot toggles cleanly");

        /* Verify EVF 1024x768 ABGR8888 (fmt == 2) stays strictly inside scaled safe zone [68..689] */
        memset(fb32, 0, sizeof(fb32));
        CHK(crec_draw_pre_indicator_offbitmap(fb32, 1024u, 768u, 1024u, 2u,
                                              CREC_ROW_10S, CREC_PHASE_ROLLING, 240u, 240u, 1u) == 1u, "draw PRE 10S EVF ABGR8888");
        crec_u32 evf_bad = 0u;
        for (crec_u32 y = 0u; y < 68u; y++)
            for (crec_u32 x = 0u; x < 1024u; x++) if (fb32[y * 1024u + x] != 0u) evf_bad++;
        for (crec_u32 y = 690u; y < 768u; y++)
            for (crec_u32 x = 0u; x < 1024u; x++) if (fb32[y * 1024u + x] != 0u) evf_bad++;
        CHK(evf_bad == 0u, "PRE EVF indicator 0 px outside safe zone");
    }

    /* Menu Callbacks + Zero Bulky NATV Pill + 2.8s UXMB Toast + Dynamic Ops + L38 Put-Back (mmap_live == 0!) */
    memset(&g_crec_host_data, 0, sizeof(g_crec_host_data));
    memset(&g_crec_host_natv_bus, 0, sizeof(g_crec_host_natv_bus));
    memset(&g_crec_host_ux_bus, 0, sizeof(g_crec_host_ux_bus));

    CHK(crec_avail() == 0u, "crec_avail() == 0 (ENABLED)");
    CHK(crec_cond()  == 1u, "crec_cond()  == 1 (VISIBLE)");
    CHK(crec_get()   == 0u, "crec_get() initial == Off");
    CHK(crec_set(CREC_ROW_5S) == 1u && crec_get() == CREC_ROW_5S, "crec_set() stages row 2");
    CHK(crec_commit(CREC_ALIASES[CREC_ROW_5S]) == 1u, "crec_commit(5s) succeeds");
    CHK(g_crec_host_data.mode == CREC_ROW_5S && g_crec_host_data.peer.ring_target == CREC_FRAMES_5S, "5s armed");
    CHK(g_crec_host_data.ops_hooked == 1u, "dynamic libObj ops hooked for native PRE indicator");
    CHK(g_crec_host_natv_bus.pills[0].seq == 0u, "NO bulky floating NATV corner pill published!");
    CHK(g_crec_host_ux_bus.write_seq > 0u &&
        g_crec_host_ux_bus.slots[0].dur_ms == CREC_TOAST_MS &&
        strcmp(g_crec_host_ux_bus.slots[0].text, "PRE-REC ARMED * 5S ROLLING") == 0, "UXMB 2.8s 5s armed toast");

    /* Row 4 Save Now & Row 5 Self-Test flags stay 100% intact! */
    CHK(crec_commit(CREC_ALIASES[CREC_ROW_SAVE_NOW]) == 1u && g_crec_host_data.save_now_req == 1u, "Row 4 Save Now");
    CHK(crec_commit(CREC_ALIASES[CREC_ROW_REVIEW]) == 1u && g_crec_host_data.review_req == 1u, "Row 5 Review Last Pre-Rec");
    CHK(g_crec_host_natv_bus.pills[0].seq == 0u, "Row 5 Self-Test publishes NO bulky NATV corner pill");

    /* Simulate live scratch then invoke L38 crec_putback() -> verify mmap_live == 0 & ops detached! */
    g_crec_host_data.mmap_live = 1u;
    g_crec_host_data.peer.mmap_live = 1u;
    g_crec_host_data.worker_state = CREC_WORKER_STOPPED;
    CHK(crec_putback() == 0u, "crec_putback() returns 0");
    CHK(g_crec_host_data.mode == CREC_ROW_OFF && g_crec_host_data.shutdown == 1u &&
        g_crec_host_data.mmap_live == 0u && g_crec_host_data.peer.mmap_live == 0u &&
        g_crec_host_data.ops_hooked == 0u,
        "crec_putback() drains, detaches ops & clears mmap_live == 0");
    CHK(g_crec_host_natv_bus.pills[0].seq == 0u, "crec_putback() keeps NATV cleared");
}

int main(int argc, char **argv) {
    const char *dump_mov = NULL;
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--dump-mov") == 0) dump_mov = argv[i + 1];
    }

    test_neon_vs_scalar_parity();
    test_ring_audio_and_mov(dump_mov);
    test_platform_and_callbacks();

#if defined(__ARM_NEON)
    const char *tgt = "AArch64-NEON-SIMD";
#else
    const char *tgt = "Scalar-Host";
#endif
    if (g_fail != 0) {
        fprintf(stderr, "FAILED %d / %d CACHE_REC UNIT ASSERTIONS (TARGET=%s)\n", g_fail, g_pass + g_fail, tgt);
        return 1;
    }
    printf("ALL %d CACHE_REC UNIT ASSERTIONS PASSED (TARGET=%s)\n", g_pass, tgt);
    return 0;
}
