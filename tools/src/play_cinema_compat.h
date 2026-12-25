/*
 * play_cinema_compat.h — Wave 19 Cinema Playback Compatibility Fix (`play_cinema_compat_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — libmpr.so + av-cam.bin (100% RAM-only, 0 NVRAM)
 *
 * Solves all 4 remaining 5.7K / 6.9K / 2.40:1 / Pro-Bitrate in-camera playback gaps
 * with ZERO write-write and ZERO guard collisions against play2560_c2_v2, og_multi_file_w15_c2_v1,
 * play57proxy_c2_v2, avdec_og_c2_v2, hevc25_c2_v1, and bitrate_4k_pro_c2_v1:
 *
 *   1. libmpr.so read-side PROF wrapper @ 0x225574 (IntegPlayGetRecordInfoFromMp4) &
 *      0x22584c (GetRecordInfoFromMp4 / XavcsMovieReader::ExecOpen):
 *      - Passes stock 0x221df0 success through untouched (except fixing silent 8-bit downgrade
 *        on Pro-Bitrate 4:2:2 10-bit AVC!).
 *      - Synthesizes valid Sony CodecSpecificInfo for 5.7K/6.9K 2.40:1 & 3:2, 24.000p HEVC,
 *        1280x720 HEVC proxy, 1080p 4:2:2 HEVC, and non-stock AVC/All-Intra bitrates.
 *   2. libmpr.so sidb::ConvVideoParamToQualityLevel fallback @ 0x288568:
 *      - Maps non-stock bitrates cleanly to valid QualityLevels (0x3d/0x3c/0x33/0x32/0x29/0x28)
 *        instead of 0xff (QUALITY_INVALID), preserving vpc==0xe -> 0xff.
 *   3. libmpr.so Box-Aware MP4 Prober + Case-Insensitive /CLIP/ + S03/S01/S02/S04 Proxy Resolver
 *      @ 0x0ff2f4 / 0x0ff38c (GetPbStartParam) & 0x1001f4 / 0x100268 (ChangeContents):
 *      - Hierarchically walks moov->trak->mdia->minf->stbl->stsd via O(1) lseek (handles 64-bit
 *        largesize mdat & arbitrarily large >256 KB moov atoms on long 5.7K/6.9K 2.40:1 clips!).
 *      - Preserves true 2.40:1 (0x5042050c) / 3:2 (0x50420203) aspect across play57proxy_c2_v2 & evf_dsq_block.c.
 *   4. av-cam.bin imola_dec_state::get_aspect_ratio inline fix @ 0x23c688 (0 cave bytes):
 *      - Returns valid aspect 2 for 3840x2560, 3840x1600, 1920x1280, 5760x2400, 6912x2880,
 *        5760x3840, 6912x4608 instead of logging unsupported width/height & returning 6 (UNKNOWN).
 */
#ifndef PLAY_CINEMA_COMPAT_H
#define PLAY_CINEMA_COMPAT_H

typedef unsigned char      pcc_u8;
typedef unsigned short     pcc_u16;
typedef unsigned int       pcc_u32;
typedef signed int         pcc_s32;
typedef unsigned long long pcc_u64;
typedef signed long long   pcc_s64;

/* Codec FourCCs */
#define PCC_FOURCC_AVC1   0x61766331u /* 'avc1' */
#define PCC_FOURCC_HVC1   0x68766331u /* 'hvc1' */

/* Sony Playback Aspect Bridge words (shared with play57proxy_c2_v2 @ libmpr + 0x459f10) */
#define PCC_ASPECT_16_9   0x50420000u
#define PCC_ASPECT_3_2    0x50420203u
#define PCC_ASPECT_240_1  0x5042050cu

/* Exact libmpr.so 0x221df0 input struct layout (verified from Ver. 2.01 0x225520 & 0x221df0) */
struct pcc_prof_in {
    pcc_u32 unk00[3];      /* +0x00..+0x0b */
    pcc_u32 fourcc;        /* +0x0c: 'avc1' (0x61766331) or 'hvc1' (0x68766331) */
    pcc_u32 unk10;         /* +0x10 */
    pcc_u32 bitrate_kbps;  /* +0x14 */
    pcc_u32 chroma;        /* +0x18: 1 = 4:2:0, 2 = 4:2:2 */
    pcc_u32 bit_depth;     /* +0x1c: 8 or 10 */
    pcc_u32 unk20;         /* +0x20 */
    pcc_u32 fps_q16;       /* +0x24: Q16.16 fps (e.g. 0x180000 = 24.000, 0x3bf0a6 = 59.94) */
    pcc_u16 height;        /* +0x28 */
    pcc_u16 width;         /* +0x2a */
    pcc_u32 unk2c[2];      /* +0x2c..+0x33 */
    pcc_u32 all_intra;     /* +0x34: 0 = LongGOP, 1 = All-Intra */
};

_Static_assert(__builtin_offsetof(struct pcc_prof_in, fourcc)       == 0x0cu, "fourcc off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, bitrate_kbps) == 0x14u, "bitrate off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, chroma)       == 0x18u, "chroma off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, bit_depth)    == 0x1cu, "bit_depth off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, fps_q16)      == 0x24u, "fps_q16 off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, height)       == 0x28u, "height off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, width)        == 0x2au, "width off");
_Static_assert(__builtin_offsetof(struct pcc_prof_in, all_intra)    == 0x34u, "all_intra off");

/* Packed result of box-aware MP4 probe (matches play57proxy_v2 bit layout):
 *   bits [13:0]  = width  (0..16383)
 *   bits [27:14] = height (0..16383)
 *   bits [31:28] = codec  (1 = H.264/avc1, 2 = HEVC/hvc1, 0 = fail/not found) */
#define PCC_PROBE_PACK(w, h, c) (((pcc_u32)(w) & 0x3fffu) | (((pcc_u32)(h) & 0x3fffu) << 14) | (((pcc_u32)(c) & 0xfu) << 28))
#define PCC_PROBE_W(p)          ((p) & 0x3fffu)
#define PCC_PROBE_H(p)          (((p) >> 14) & 0x3fffu)
#define PCC_PROBE_CODEC(p)      (((p) >> 28) & 0xfu)

/* Abstract read-only random-access reader for portable host/QEMU/camera testing */
struct pcc_reader {
    pcc_s64 (*read_at)(void *ctx, pcc_u64 off, void *dst, pcc_u32 len);
    void   *ctx;
    pcc_u64 file_size;
};

/* Core API */
pcc_u32 pcc_prof_synthesize(const struct pcc_prof_in *in, pcc_u32 *prof_out);
pcc_u32 pcc_prof_read_compat(pcc_u32 stock_rc, const struct pcc_prof_in *in, pcc_u32 *prof_out);
pcc_u32 pcc_quality_level_fallback(pcc_u32 vpc, pcc_u32 bitrate_mbps, pcc_u32 fps_enum);
pcc_u32 pcc_mp4_probe_boxaware(const struct pcc_reader *rd);
pcc_u32 pcc_classify_aspect(pcc_u32 width, pcc_u32 height);
int     pcc_derive_proxy_path(const char *main_path, pcc_u32 suffix_idx, char *out, pcc_u32 out_cap);
pcc_u32 pcc_avcam_get_aspect_ratio_compat(pcc_u32 width, pcc_u32 height);

#endif /* PLAY_CINEMA_COMPAT_H */
