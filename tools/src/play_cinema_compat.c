/*
 * play_cinema_compat.c — Freestanding C11 Reference Implementation of Wave 19
 *                        Cinema Playback Compatibility Fix (`play_cinema_compat_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01). Zero libc, zero float, zero mutable globals.
 */
#include "play_cinema_compat.h"

static pcc_u32 rd_be32(const pcc_u8 *p) {
    return ((pcc_u32)p[0] << 24) | ((pcc_u32)p[1] << 16) | ((pcc_u32)p[2] << 8) | (pcc_u32)p[3];
}

static pcc_u16 rd_be16(const pcc_u8 *p) {
    return (pcc_u16)(((pcc_u16)p[0] << 8) | (pcc_u16)p[1]);
}

static pcc_u64 rd_be64(const pcc_u8 *p) {
    return ((pcc_u64)rd_be32(p) << 32) | (pcc_u64)rd_be32(p + 4);
}

static char to_upper_ascii(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

/* =========================================================================
 * 1. libXavcMp4::PROF Read-Side Compatibility Synthesizer (Hooks 0x225574 & 0x22584c)
 * ========================================================================= */
pcc_u32 pcc_prof_synthesize(const struct pcc_prof_in *in, pcc_u32 *prof_out) {
    if (!in || !prof_out) return 3u;

    pcc_u32 fourcc = in->fourcc;
    pcc_u32 w      = in->width;
    pcc_u32 fps    = in->fps_q16;
    pcc_u32 chroma = in->chroma;
    pcc_u32 depth  = in->bit_depth;
    pcc_u32 intra  = in->all_intra;

    if (w < 320u || w > 8192u) return 3u;

    if (fourcc == PCC_FOURCC_AVC1) {
        /* Exact Sony Ver. 2.01 CodecSpecificInfo encoding verified at libmpr 0x221e60..0x222234:
         *   4:2:2 10-bit All-Intra : 0x007a10xx (L4.1=0x29, L4.2=0x2a, L5.0=0x32, L5.1=0x33, L5.2=0x34)
         *   4:2:2 10-bit LongGOP   : 0x017a00xx (L4.1=0x29, L4.2=0x2a, L5.1=0x33, L5.2=0x34, L6.0=0x3c)
         *   4:2:0 8-bit LongGOP    : 0x016400xx (L3.1=0x1f, L4.1=0x29, L4.2=0x2a, L5.1=0x33, L5.2=0x34, L6.0=0x3c)
         */
        pcc_u32 lvl;
        if (w <= 1280u) {
            lvl = (fps >= 0x310000u) ? 0x20u : 0x1fu; /* L3.2 / L3.1 */
        } else if (w <= 2048u) {
            lvl = (fps >= 0x310000u) ? 0x2au : 0x29u; /* L4.2 / L4.1 */
        } else {
            /* 4K / 5.7K / 6.9K / 8K */
            if (fps >= 0x600000u)      lvl = 0x3cu;   /* L6.0 (100/120p) */
            else if (fps >= 0x310000u) lvl = 0x34u;   /* L5.2 (50/59.94/60p) */
            else                       lvl = 0x33u;   /* L5.1 (23.976/24/25/29.97/30p) */
        }

        if (intra != 0u) {
            /* All-Intra (XAVC S-I): high half 0x007a, low half 0x1000 | lvl */
            *prof_out = 0x007a1000u | lvl;
        } else if (chroma == 2u && depth == 10u) {
            *prof_out = 0x017a0000u | lvl;
        } else {
            *prof_out = 0x01640000u | lvl;
        }
        return 0u;
    }

    if (fourcc == PCC_FOURCC_HVC1) {
        /* Exact Sony Ver. 2.01 HEVC CodecSpecificInfo encoding verified at libmpr 0x222294..0x222420:
         *   HD  (<= 2048) 4:2:0 : 0x0278 (<=30p L4.0), 0x027b (>30p L4.1)
         *   HD  (<= 2048) 4:2:2 : 0x0478 (<=30p L4.0), 0x047b (>30p L4.1)
         *   4K  (<= 4096) 4:2:0 : 0x2296 (<=30p L5.0), 0x2299 (<=60p L5.1), 0x229c (>60p L5.2)
         *   4K  (<= 4096) 4:2:2 : 0x2496 (<=30p L5.0), 0x2499 (<=60p L5.1), 0x249c (>60p L5.2)
         *   >4K (5.7K/6.9K/8K)  : 0x22b4/0x22b7 (4:2:0 L6.0/L6.1), 0x24b4/0x24b7 (4:2:2 L6.0/L6.1)
         */
        pcc_u32 is422 = (chroma == 2u) ? 1u : 0u;
        if (w <= 2048u) {
            pcc_u32 base = is422 ? 0x0400u : 0x0200u;
            *prof_out = base | ((fps >= 0x310000u) ? 0x7bu : 0x78u);
        } else if (w <= 4096u) {
            pcc_u32 base = is422 ? 0x2400u : 0x2200u;
            pcc_u32 lvl  = (fps >= 0x600000u) ? 0x9cu : ((fps >= 0x310000u) ? 0x99u : 0x96u);
            *prof_out = base | lvl;
        } else {
            pcc_u32 base = is422 ? 0x2400u : 0x2200u;
            pcc_u32 lvl  = (fps >= 0x310000u) ? 0xb7u : 0xb4u; /* L6.1 / L6.0 */
            *prof_out = base | lvl;
        }
        return 0u;
    }

    return 3u;
}

pcc_u32 pcc_prof_read_compat(pcc_u32 stock_rc, const struct pcc_prof_in *in, pcc_u32 *prof_out) {
    if (!in || !prof_out) return stock_rc;

    /* Fix silent 8-bit 4:2:0 downgrade bug in stock 0x2220dc/0x222154 when AVC 4:2:2 10-bit
     * LongGOP uses Pro Bitrate (e.g. 200M@24p or 280M@60p) and stock returned 0 with 0x016400xx! */
    if (stock_rc == 0u) {
        if (in->fourcc == PCC_FOURCC_AVC1 && in->all_intra == 0u &&
            in->chroma == 2u && in->bit_depth == 10u &&
            ((*prof_out & 0xffff0000u) == 0x01640000u)) {
            *prof_out = (*prof_out & 0x0000ffffu) | 0x017a0000u;
        }
        return 0u;
    }

    return pcc_prof_synthesize(in, prof_out);
}

/* =========================================================================
 * 2. sidb::ConvVideoParamToQualityLevel Fallback (Hook 0x288568)
 * ========================================================================= */
pcc_u32 pcc_quality_level_fallback(pcc_u32 vpc, pcc_u32 bitrate_mbps, pcc_u32 fps_enum) {
    (void)fps_enum;
    if (vpc >= 0x0eu || bitrate_mbps == 0u || bitrate_mbps >= 0x0fffu) {
        return 0xffu; /* Preserve stock invalid-format behavior */
    }
    /* Map Sony Ver. 2.01 vpc (VideoParamClass 0..0xd) + custom Pro Bitrate to valid QualityLevel:
     *   0x28 = HD Std, 0x29 = HD High, 0x32 = 4K 8-bit, 0x33 = 4K 10-bit, 0x3c = Intra, 0x3d = Intra High */
    if (bitrate_mbps >= 300u) return 0x3du;
    if (bitrate_mbps >= 200u) return (vpc == 0x0bu || vpc == 0x0du) ? 0x3cu : 0x33u;
    if (bitrate_mbps >= 100u) return 0x33u;
    if (bitrate_mbps >= 60u)  return 0x32u;
    if (bitrate_mbps >= 20u)  return 0x29u;
    return 0x28u;
}

/* =========================================================================
 * 3. Box-Aware Hierarchical MP4 Video Prober (Zero 256 KB moov Cap!)
 *    Walks: top-level (skipping 32-bit & 64-bit largesize mdat in O(1)) ->
 *           moov -> trak -> mdia -> minf -> stbl -> stsd -> avc1 / hvc1
 * ========================================================================= */
static int read_box_hdr(const struct pcc_reader *rd, pcc_u64 pos, pcc_u64 end,
                        pcc_u32 *out_type, pcc_u64 *out_body, pcc_u64 *out_next) {
    pcc_u8 hdr[16];
    if (pos + 8ULL > end) return 0;
    if (rd->read_at(rd->ctx, pos, hdr, 8u) != 8) return 0;

    pcc_u64 sz = (pcc_u64)rd_be32(hdr);
    pcc_u32 ty = rd_be32(hdr + 4);
    pcc_u64 body = pos + 8ULL;

    if (sz == 1ULL) {
        /* ISO BMFF 64-bit largesize box (essential for >4 GB 5.7K/6.9K mdat!) */
        if (pos + 16ULL > end) return 0;
        if (rd->read_at(rd->ctx, pos + 8ULL, hdr + 8, 8u) != 8) return 0;
        sz = rd_be64(hdr + 8);
        if (sz < 16ULL) return 0;
        body = pos + 16ULL;
    } else if (sz == 0ULL) {
        sz = end - pos;
    } else if (sz < 8ULL) {
        return 0;
    }

    if (pos + sz > end) return 0;
    *out_type = ty;
    *out_body = body;
    *out_next = pos + sz;
    return 1;
}

static pcc_u32 probe_stsd(const struct pcc_reader *rd, pcc_u64 body, pcc_u64 end) {
    /* stsd FullBox: version/flags (4) + entry_count (4) + VisualSampleEntry (>= 36 B) */
    if (body + 44ULL > end) return 0u;
    pcc_u8 buf[64];
    pcc_u32 to_read = (end - body < 64ULL) ? (pcc_u32)(end - body) : 64u;
    if (rd->read_at(rd->ctx, body, buf, to_read) != (pcc_s64)to_read) return 0u;

    pcc_u32 count = rd_be32(buf + 4);
    if (count == 0u) return 0u;

    /* First sample entry starts at body + 8: [size:4][fourcc:4][...24B...][width:2][height:2] */
    pcc_u32 entry_sz = rd_be32(buf + 8);
    pcc_u32 fourcc   = rd_be32(buf + 12);
    if (entry_sz < 36u || body + 8ULL + (pcc_u64)entry_sz > end) return 0u;

    pcc_u32 codec = 0u;
    if (fourcc == PCC_FOURCC_AVC1)      codec = 1u;
    else if (fourcc == PCC_FOURCC_HVC1) codec = 2u;
    else return 0u;

    pcc_u32 w = rd_be16(buf + 8 + 32);
    pcc_u32 h = rd_be16(buf + 8 + 34);
    if (w < 64u || w > 16383u || h < 64u || h > 16383u) return 0u;
    return PCC_PROBE_PACK(w, h, codec);
}

static int find_child_box(const struct pcc_reader *rd, pcc_u64 start, pcc_u64 end,
                          pcc_u32 want_type, pcc_u64 *out_body, pcc_u64 *out_next) {
    pcc_u64 pos = start;
    for (pcc_u32 iter = 0u; iter < 64u && pos + 8ULL <= end; iter++) {
        pcc_u32 ty = 0u;
        pcc_u64 b = 0ULL, nx = 0ULL;
        if (!read_box_hdr(rd, pos, end, &ty, &b, &nx)) return 0;
        if (ty == want_type) {
            *out_body = b;
            *out_next = nx;
            return 1;
        }
        pos = nx;
    }
    return 0;
}

pcc_u32 pcc_mp4_probe_boxaware(const struct pcc_reader *rd) {
    if (!rd || !rd->read_at || rd->file_size < 16ULL) return 0u;

    /* 1. Top-level scan for 'moov' (O(1) skip over ftyp / wide / mdat including >4 GB 64-bit mdat!) */
    pcc_u64 moov_b = 0ULL, moov_e = 0ULL;
    if (!find_child_box(rd, 0ULL, rd->file_size, 0x6d6f6f76u /* 'moov' */, &moov_b, &moov_e)) {
        return 0u;
    }

    /* 2. Iterate every 'trak' inside 'moov' (handles audio/metadata/udta before video track!) */
    pcc_u64 pos = moov_b;
    for (pcc_u32 iter = 0u; iter < 64u && pos + 8ULL <= moov_e; iter++) {
        pcc_u32 ty = 0u;
        pcc_u64 tb = 0ULL, te = 0ULL;
        if (!read_box_hdr(rd, pos, moov_e, &ty, &tb, &te)) break;
        pos = te;
        if (ty != 0x7472616bu /* 'trak' */) continue;

        pcc_u64 mb = 0ULL, me = 0ULL;
        if (!find_child_box(rd, tb, te, 0x6d646961u /* 'mdia' */, &mb, &me)) continue;

        pcc_u64 nb = 0ULL, ne = 0ULL;
        if (!find_child_box(rd, mb, me, 0x6d696e66u /* 'minf' */, &nb, &ne)) continue;

        pcc_u64 sb = 0ULL, se = 0ULL;
        if (!find_child_box(rd, nb, ne, 0x7374626cu /* 'stbl' */, &sb, &se)) continue;

        pcc_u64 db = 0ULL, de = 0ULL;
        if (!find_child_box(rd, sb, se, 0x73747364u /* 'stsd' */, &db, &de)) continue;

        pcc_u32 res = probe_stsd(rd, db, de);
        if (res != 0u) return res;
    }

    return 0u;
}

/* Classify Open Gate / CinemaScope playback aspect for PB_ASPECT bridge:
 *   2.40:1 (aspect > 2.0, e.g. 5760x2400, 6912x2880, 3840x1600): PCC_ASPECT_240_1 (0x50420002)
 *   3:2    (aspect < 1.65, e.g. 5760x3840, 6912x4608, 3840x2560, 1920x1280): PCC_ASPECT_3_2 (0x50420001)
 *   16:9   (otherwise): PCC_ASPECT_16_9 (0x50420000) */
pcc_u32 pcc_classify_aspect(pcc_u32 width, pcc_u32 height) {
    if (width == 0u || height == 0u) return PCC_ASPECT_16_9;
    if (width > height * 2u) return PCC_ASPECT_240_1;
    if (width * 20u < height * 33u) return PCC_ASPECT_3_2; /* w/h < 1.65 -> 3:2 / 4:3 */
    return PCC_ASPECT_16_9;
}

/* Case-insensitive /CLIP/ -> /SUB/ proxy path deriver supporting S03, S01, S02, S04 (.MP4/.mp4):
 *   suffix_idx: 0="S03.MP4", 1="S01.MP4", 2="S02.MP4", 3="S04.MP4", 4="s03.mp4", 5="s01.mp4" */
int pcc_derive_proxy_path(const char *main_path, pcc_u32 suffix_idx, char *out, pcc_u32 out_cap) {
    if (!main_path || !out || out_cap < 20u || suffix_idx >= 6u) return 0;

    pcc_u32 len = 0u;
    while (main_path[len] != '\0') {
        len++;
        if (len >= 256u) return 0;
    }
    if (len < 12u || main_path[len - 4u] != '.') return 0;

    pcc_u32 stem_end = len - 4u;
    /* Find last case-insensitive "/CLIP/" before stem_end */
    pcc_s32 clip_pos = -1;
    for (pcc_s32 i = (pcc_s32)stem_end - 7; i >= 0; i--) {
        if (main_path[i] == '/' &&
            to_upper_ascii(main_path[i + 1]) == 'C' &&
            to_upper_ascii(main_path[i + 2]) == 'L' &&
            to_upper_ascii(main_path[i + 3]) == 'I' &&
            to_upper_ascii(main_path[i + 4]) == 'P' &&
            main_path[i + 5] == '/') {
            clip_pos = i;
            break;
        }
    }
    if (clip_pos < 0) return 0;

    pcc_u32 stem_start = (pcc_u32)clip_pos + 6u;
    pcc_u32 stem_len   = stem_end - stem_start;
    if (stem_len == 0u) return 0;

    /* Output length = clip_pos + 5 ("/SUB/") + stem_len + 7 ("S0x.MP4") + 1 NUL */
    pcc_u32 need = (pcc_u32)clip_pos + 5u + stem_len + 8u;
    if (need > out_cap) return 0;

    pcc_u32 k = 0u;
    for (pcc_u32 i = 0u; i < (pcc_u32)clip_pos; i++) out[k++] = main_path[i];
    if (suffix_idx < 4u) {
        out[k++] = '/'; out[k++] = 'S'; out[k++] = 'U'; out[k++] = 'B'; out[k++] = '/';
    } else {
        out[k++] = '/'; out[k++] = 's'; out[k++] = 'u'; out[k++] = 'b'; out[k++] = '/';
    }
    for (pcc_u32 i = 0u; i < stem_len; i++) out[k++] = main_path[stem_start + i];

    static const char SUF_DIG[6] = { '3', '1', '2', '4', '3', '1' };
    if (suffix_idx < 4u) {
        out[k++] = 'S'; out[k++] = '0'; out[k++] = SUF_DIG[suffix_idx];
        out[k++] = '.'; out[k++] = 'M'; out[k++] = 'P'; out[k++] = '4';
    } else {
        out[k++] = 's'; out[k++] = '0'; out[k++] = SUF_DIG[suffix_idx];
        out[k++] = '.'; out[k++] = 'm'; out[k++] = 'p'; out[k++] = '4';
    }
    out[k] = '\0';
    return 1;
}

/* =========================================================================
 * 4. av-cam.bin imola_dec_state::get_aspect_ratio (0x23c590) Compatibility Model
 * ========================================================================= */
pcc_u32 pcc_avcam_get_aspect_ratio_compat(pcc_u32 width, pcc_u32 height) {
    width  &= 0xffffu;
    height &= 0xffffu;

    /* Stock Ver. 2.01 paths (0x23c5a8..0x23c684) */
    if (height == 480u) {
        if (width == 640u) return 0u;
        if (width == 800u) return 4u;
    } else if (height == 720u) {
        if (width == 1280u) return 2u;
    } else if (height == 1080u) {
        if (width == 1440u || width == 1920u) return 2u;
        if (width == 2048u) return 5u;
    } else if (height == 2160u) {
        if (width == 3840u) return 2u;
        if (width == 4096u) return 5u;
    } else if (height == 4320u) {
        if (width == 7680u) return 2u;
        if (width == 8192u) return 5u;
    }

    /* Wave 19 inline fix at 0x23c688..0x23c6cf: Open Gate & 2.40:1 CinemaScope heights! */
    if ((height == 2560u || height == 1600u) && (width == 3840u || width == 4096u)) return 2u;
    if (height == 1280u && width == 1920u) return 2u;
    if ((height == 2400u || height == 3840u || height == 4224u) && width == 5760u) return 2u;
    if ((height == 2880u || height == 4608u) && width == 6912u) return 2u;

    return 6u; /* UNKNOWN */
}
