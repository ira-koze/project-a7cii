/*
 * stills_fx_core.h — Wave 19 High-Speed Freestanding Baseline JPEG MCU-Strip Codec &
 *                    33 MP Stills Film FX Engine for Sony ILCE-7CM2 (Ver. 2.01).
 *
 * Wave 19 Optimizations & Fixes (F-12, F-15, F-16):
 *   - Unified single-path ring pipeline (0 duplicate ST fallback -> ~5 KB code saved!)
 *   - Split hot TU (`stills_fx_hot.c`) compiled at -O2 -fno-unroll-loops while cold
 *     control/parser code compiles at -Oz -> >= 3 KB headroom below 65,520 B!
 *   - 16-bit int16x8_t ARM64 NEON Loeffler IDCT & FDCT (all constants < 1 via SQRDMULH,
 *     IEEE-1180 +-1 LSB, ~0 stack spills vs 58/62!)
 *   - Store-to-load-stall-free NEON vld1q_lane_u16 Double Exposure chroma blend
 *   - Capped organic Grain AC active bins (24 Fine / 20 Classic+800T) + input DHT reuse
 *   - Exact streaming box-filter 64x48 Y8 Ghost downsample + seqlock (0 torn reads)
 *   - fast_room=512 & overflow-proof bounds check in JPEG encoder
 */
#ifndef STILLS_FX_CORE_H
#define STILLS_FX_CORE_H

typedef unsigned char      sfx_u8;
typedef signed char        sfx_s8;
typedef unsigned short     sfx_u16;
typedef signed short       sfx_s16;
typedef unsigned int       sfx_u32;
typedef signed int         sfx_s32;
typedef unsigned long long sfx_u64;
typedef signed long long   sfx_s64;

/* 9 In-Camera Menu Modes (MENU > Shooting > Shutter/Silent > Stills Film FX) */
typedef enum {
    SFX_MODE_OFF           = 0, /* 100% zero-overhead pass-through               */
    SFX_MODE_GRAIN_FINE    = 1, /* 35mm Fine (ISO 100/200 halide + midtone curve)*/
    SFX_MODE_GRAIN_CLASSIC = 2, /* 35mm Classic (ISO 400 multi-scale Tri-X/Portra)*/
    SFX_MODE_GRAIN_800T    = 3, /* 35mm 800T + Warm Red Highlight Halation       */
    SFX_MODE_DOUBLE_EXP    = 4, /* 33 MP 2-Frame Photographic Double Exposure    */
    SFX_MODE_ANAMORPH_133  = 5, /* Anamorphic 1.33x De-Squeeze Cinema Matte      */
    SFX_MODE_ANAMORPH_160  = 6, /* Anamorphic 1.6x (2.40:1) De-Squeeze Matte     */
    SFX_MODE_LIVE_COMP     = 7, /* Unlimited 33 MP MAX-LUMA Live Composite       */
    SFX_MODE_GALLERY_FRAME = 8, /* Museum / Leica Archival Warm-Paper Border     */
    SFX_MODE_COUNT         = 9
} sfx_mode_t;

/* Wave 33.2 Optical Diffusion Mist / Ricoh GR-Style HDF Modes */
typedef enum {
    SFX_MIST_OFF       = 0, /* Untouched highlights                          */
    SFX_MIST_BLACK_1_8 = 1, /* Optical Black Mist 1/8 (subtle neutral bloom) */
    SFX_MIST_BLACK_1_4 = 2, /* Optical Black Mist 1/4 (cinematic diffusion)  */
    SFX_MIST_WHITE_HDF = 3, /* White Mist HDF (Ricoh GR dreamy halation)     */
    SFX_MIST_COUNT     = 4
} sfx_mist_t;

/* Wave 33.2 Fuji-Style Color Chrome (deep-saturation luminance rolloff) */
typedef enum {
    SFX_CHROME_OFF    = 0, /* Standard luminance                             */
    SFX_CHROME_WEAK   = 1, /* Subtle deep-color richness                     */
    SFX_CHROME_STRONG = 2, /* Deep rich tonal separation                     */
    SFX_CHROME_COUNT  = 3
} sfx_chrome_t;

/* Result / Error Telemetry Codes (recorded in Level 36 sfx_data.last_err) */
typedef enum {
    SFX_OK                 = 0,
    SFX_ERR_BAD_ARG        = 1,
    SFX_ERR_NO_SOI         = 2,
    SFX_ERR_UNSUP_SOF      = 3, /* Non-baseline / >3 comp / unsupported sampling */
    SFX_ERR_BAD_DQT        = 4,
    SFX_ERR_BAD_DHT        = 5,
    SFX_ERR_TRUNCATED      = 6,
    SFX_ERR_DECODE_SCAN    = 7,
    SFX_ERR_OUT_OVERFLOW   = 8,
    SFX_ERR_DIM_TOO_LARGE  = 9,
    SFX_ERR_DEXP_MISMATCH  = 10,
    SFX_ERR_DMM_MAP        = 11,
    SFX_ERR_MMAP_WS        = 12
} sfx_err_t;

/* Limits: Sony a7C II 33 MP Stills = 7008 x 4672 (padded to 16 = 7008 x 4672). */
#define SFX_MAX_WIDTH      7040u
#define SFX_MAX_HEIGHT     8192u
#define SFX_STRIP_H        16u
#define SFX_STRIDE         SFX_MAX_WIDTH                   /* 7040 B/row */
#define SFX_MAX_STRIP_BLKS 5280u                           /* Max 8x8 blocks/strip (7040/8 * 2 * 3) */
#define SFX_GRAIN_YZZ      24u                             /* Wave 19: capped 24 Fine / 20 Classic+800T (mult of 8) */
#define SFX_GRAIN_CZZ      16u                             /* Padded mult-of-8 Cb/Cr DCT dye-cloud bins (800T) */
#define SFX_GRAIN_P1       13u                             /* Coprime seamless tile period 1 (13x8 = 104 px) */
#define SFX_GRAIN_P2       17u                             /* Coprime seamless tile period 2 (17x8 = 136 px, lcm=1768 px) */
#define SFX_SCN_PREFIX_LEN 0xA4u                           /* Sony 164 B screenNail header */
#define SFX_MAX_META_SEGS  32u                             /* Preserved APPn / COM slices */
#define SFX_ST_POOL_BYTES  (3584u * 1024u)                 /* 3.5 MB unified inline ST ring pool (0 extra mmap!) */

/* Fast 10-bit lookahead Huffman decode table + combined AC LUT + canonical fallback */
struct sfx_huff_dec {
    sfx_u8  present;
    sfx_u8  bits[17];
    sfx_u8  huffval[256];
    sfx_s32 maxcode[18];
    sfx_s32 valoffset[18];
    sfx_u16 look_sym[1024]; /* low 8: symbol, high 8: code bit length (0 if >10) */
    sfx_s32 look_ac[1024];  /* combined 10-bit AC fast LUT: (val<<16)|(run<<4)|tot_bits, or (l<<8) EOB */
};

/* Canonical Huffman encode table (256 symbol codes + bit lengths) */
struct sfx_huff_enc {
    sfx_u16 code[256];
    sfx_u8  size[256];
};

struct sfx_comp_info {
    sfx_u8 id;
    sfx_u8 h_samp;
    sfx_u8 v_samp;
    sfx_u8 qt_id;
    sfx_u8 dc_tbl;
    sfx_u8 ac_tbl;
};

/* Parsed Baseline JPEG stream state */
struct sfx_jpeg_dec {
    const sfx_u8        *data;
    sfx_u32              len;
    sfx_u32              soi_off;     /* Prefix bytes before JPEG start (e.g. 0xa4 on screenNail) */
    sfx_u32              scan_off;    /* Entropy bitstream start right after SOS header */
    sfx_u8               had_soi;     /* 1 if input began with FFD8 SOI; 0 if BIONZ XR headerless FFDB */
    sfx_u16              width;
    sfx_u16              height;
    sfx_u8               ncomp;       /* 1 or 3 */
    sfx_u8               h_max;       /* 1 or 2 */
    sfx_u8               v_max;       /* 1 or 2 */
    sfx_u16              mcu_w;       /* h_max * 8 (8 or 16) */
    sfx_u16              mcu_h;       /* v_max * 8 (8 or 16) */
    sfx_u32              mcus_x;
    sfx_u32              mcus_y;
    sfx_u16              restart_interval;
    struct sfx_comp_info comp[3];
    sfx_u8               qt_valid[4];
    sfx_u16              qt[4][64];   /* Natural row-major 8x8 order */
    struct sfx_huff_dec  dc_huff[4];
    struct sfx_huff_dec  ac_huff[4];

    /* Preserved APPn / COM segments slice list (up to SFX_MAX_META_SEGS before SOS) */
    sfx_u32              n_meta;
    sfx_u32              meta_off[SFX_MAX_META_SEGS];
    sfx_u32              meta_len[SFX_MAX_META_SEGS];

    /* Streaming entropy bitreader state */
    sfx_u32              byte_pos;
    sfx_u64              bit_buf;
    sfx_u32              bit_cnt;
    sfx_s32              dc_pred[3];
    sfx_u32              mcu_since_rst;
    sfx_u8               next_rst_idx;
    sfx_u8               hit_marker;  /* Non-zero if FFD0..FFD9 encountered during fill */
};

/* Streaming JPEG output bitwriter state */
struct sfx_jpeg_enc {
    sfx_u8              *out;
    sfx_u32              cap;
    sfx_u32              pos;
    sfx_u64              bit_buf;
    sfx_u32              bit_cnt;
    sfx_s32              dc_pred[3];
    sfx_u32              mcu_since_rst;
    sfx_u8               next_rst_idx;
    sfx_u8               overflow;
    sfx_u16              qt_enc[2][64];     /* [0]=Luma, [1]=Chroma (natural 8x8 order) */
    sfx_u32              qt_recip[2][64];   /* Fixed-point reciprocal (1<<20)/qt for fast div-free quant */
    struct sfx_huff_enc  dc_enc[2];         /* [0]=Luma, [1]=Chroma */
    struct sfx_huff_enc  ac_enc[2];
};

/*
 * Optional Multi-Core Threading Callbacks (3-Core Cortex-A53 Parallelism).
 * Sony appFw runs with Cpus_allowed=7 (CPUs 0,1,2 -> 3 cores), so default is
 * max_workers=2 (2 workers + main thread = 3 cores, zero lock convoys!).
 */
typedef int   (*sfx_mt_spawn_t)(sfx_u64 *out_tid, void *arg, void *ctx);
typedef void  (*sfx_mt_join_t)(sfx_u64 tid, void *ctx);
typedef void *(*sfx_mt_alloc_t)(sfx_u64 bytes, sfx_u64 *out_cap, void *ctx);
typedef void  (*sfx_mt_free_t)(void *ptr, sfx_u64 cap, void *ctx);
typedef void  (*sfx_mt_wait_t)(volatile sfx_u32 *addr, sfx_u32 expected, void *ctx);
typedef void  (*sfx_mt_wake_t)(volatile sfx_u32 *addr, void *ctx);

struct sfx_mt_ops {
    sfx_mt_spawn_t spawn;
    sfx_mt_join_t  join;
    sfx_mt_alloc_t alloc;
    sfx_mt_free_t  free_fn;
    sfx_mt_wait_t  wait_u32; /* Optional futex/cond wait (NULL = spin-yield) */
    sfx_mt_wake_t  wake_u32; /* Optional futex/cond wake */
    void          *ctx;
    sfx_u32        max_workers; /* 0 = default (2 workers -> 3 cores matching Cpus_allowed=7) */
};

/* Precomputed coprime seamless 2D band-limited 35mm DCT film-grain basis (~32 KB, L2-hot!) */
struct sfx_grain_sheet {
    sfx_u32 y_zz_cnt;                                       /* 24 (mult of 8; 24 Fine / 20 Classic+800T active) */
    sfx_u32 c_zz_cnt;                                       /* 16 (800T) or 0 */
    sfx_s16 y13[SFX_GRAIN_P1 * SFX_GRAIN_P1][SFX_GRAIN_YZZ];
    sfx_s16 y17[SFX_GRAIN_P2 * SFX_GRAIN_P2][SFX_GRAIN_YZZ];
    sfx_s16 c13[SFX_GRAIN_P1 * SFX_GRAIN_P1][SFX_GRAIN_CZZ];
    sfx_s16 c17[SFX_GRAIN_P2 * SFX_GRAIN_P2][SFX_GRAIN_CZZ];
    sfx_u32 inv_qy[SFX_GRAIN_YZZ];                          /* (65536 + q/2) / qt_out_y_zz[z] */
    sfx_u32 inv_qc[SFX_GRAIN_CZZ];                          /* (65536 + q/2) / qt_out_c_zz[z] */
    sfx_s16 dc_min_y, dc_max_y;
    sfx_s16 dc_min_c, dc_max_c;
};

/*
 * Transient per-shot workspace (~3.65 MB), allocated ONCE per shot via mmap()
 * and reused across mainJpg/screenNail/thumJpg, then munmap()'d on shot exit.
 */
struct sfx_workspace {
    struct sfx_mt_ops      mt;
    struct sfx_jpeg_dec    dec1;
    struct sfx_jpeg_dec    dec2;
    struct sfx_jpeg_enc    enc;
    struct sfx_grain_sheet grain;

    /* Wave 24/33.2 Composable Per-Stock Grain + Optical Mist HDF + Color Chrome overrides */
    sfx_u8                 grain_level;    /* 0=Off/legacy, 1..3=Fine, 4..6=Classic, 7..9=Pushed */
    sfx_u8                 grain_halation; /* 0=Off, 1=800T warm-red highlight halation/chroma */
    sfx_u8                 mist_mode;      /* 0=Off, 1=Black 1/8, 2=Black 1/4, 3=White HDF */
    sfx_u8                 color_chrome;   /* 0=Off, 1=Weak, 2=Strong */
    sfx_u8                 dsq_state;      /* Wave 46: 0=Off, 1=1.33x, 2=1.5x, 3=1.6x, 4=1.8x, 5=2.0x H */
    sfx_u8                 grain_pad[3];

    /* Unified 64-byte aligned scratch pool for grain synthesis & zero-alloc ST ring fallback */
    sfx_u8 st_pool[SFX_ST_POOL_BYTES] __attribute__((aligned(64)));
};

/* Thread entrypoint invoked by `mt.spawn` for each parallel worker pthread */
void *sfx_worker_trampoline(void *arg);

/* Probe JPEG header only (validates Baseline SOF0 and returns width/height/soi_off) */
sfx_err_t sfx_jpeg_probe(const sfx_u8 *src, sfx_u32 src_len,
                         sfx_u16 *out_w, sfx_u16 *out_h, sfx_u32 *out_soi_off);

/* Wave 18/19: Ultra-fast DC-only exact box-filter 64x48 Y8 Onion-Skin Ghost extractor */
#define SFX_GHOST_MAGIC 0x54534847u /* 'GHST' */
#define SFX_GHOST_W     64u
#define SFX_GHOST_H     48u
sfx_err_t sfx_extract_ghost_64x48(struct sfx_jpeg_dec *dec,
                                  const sfx_u8 *src, sfx_u32 src_len,
                                  sfx_u8 out_y[SFX_GHOST_W * SFX_GHOST_H]);

sfx_u16 sfx_anam_desq_height(sfx_u16 src_h, sfx_u8 dsq_state);
void    sfx_patch_exif_height(sfx_u8 *buf, sfx_u32 len, sfx_u16 old_h, sfx_u16 new_h);

sfx_err_t sfx_process_jpeg(struct sfx_workspace *ws,
                           const sfx_u8 *src, sfx_u32 src_len,
                           const sfx_u8 *frame1_jpg, sfx_u32 frame1_len,
                           sfx_u8 *dst, sfx_u32 dst_cap, sfx_u32 *out_len,
                           sfx_mode_t mode, sfx_u32 shot_seed,
                           sfx_u16 *out_w, sfx_u16 *out_h);

/* =========================================================================
 * Internal Cross-TU Hot Loops (`stills_fx_hot.c`, compiled at -O2!)
 * ========================================================================= */
void    sfx_idct_8x8(const sfx_s16 coef[64], const sfx_u16 qt[64],
                     sfx_u8 *dst, sfx_u32 dst_stride);
sfx_u64 sfx_fdct_quant_8x8_zz(const sfx_u8 *src, sfx_u32 src_stride,
                              const sfx_u16 qt[64], const sfx_u32 qt_recip[64],
                              sfx_s16 out_zz[64]);
int     sfx_decode_block_impl(struct sfx_jpeg_dec *d, sfx_u32 comp_idx,
                              sfx_s16 coef[64], sfx_u64 *out_nz);
void    sfx_encode_block_zz(struct sfx_jpeg_enc *e, sfx_u32 comp_idx,
                            const sfx_s16 zz[64], sfx_u64 nz_mask,
                            sfx_u32 huff_slot);
void    sfx_dct_grain_strip(const struct sfx_jpeg_dec *d, const struct sfx_jpeg_enc *e,
                            sfx_u32 strip_idx, const struct sfx_grain_sheet *gs,
                            sfx_u32 q_scale_pct, int already_requant,
                            const sfx_u8 luma_lut[256], const sfx_u8 chrm_lut[256],
                            int do_chroma, sfx_s16 (*blks)[64], sfx_u64 *nzs);
void    sfx_dexp_blend_mcu(const struct sfx_jpeg_dec *d2, const struct sfx_jpeg_dec *d1,
                           const struct sfx_jpeg_enc *e, const sfx_u16 inv_wsum[560],
                           int is_max_luma, sfx_s16 (*b1)[64], const sfx_s16 (*b2)[64],
                           sfx_u64 *nzs);
void    sfx_blend_y_row8(const sfx_u8 *y1p, const sfx_u8 *y2p, sfx_u8 *dst);
void    sfx_blend_c_row8(const sfx_u8 *y1p, const sfx_u8 *y2p,
                         const sfx_u8 *cb1p, const sfx_u8 *cb2p,
                         const sfx_u8 *cr1p, const sfx_u8 *cr2p,
                         sfx_u8 *cb_out, sfx_u8 *cr_out,
                         const sfx_u16 inv_wsum[560]);
void    sfx_max_y_row8(const sfx_u8 *y1p, const sfx_u8 *y2p, sfx_u8 *dst);
void    sfx_max_c_row8(const sfx_u8 *y1p, const sfx_u8 *y2p,
                       const sfx_u8 *cb1p, const sfx_u8 *cb2p,
                       const sfx_u8 *cr1p, const sfx_u8 *cr2p,
                       sfx_u8 *cb_out, sfx_u8 *cr_out);

/* Cold slow-path helpers in stills_fx_core.c (compiled at -Oz) */
void sfx_dec_refill_slow(sfx_u64 *p_bbuf, sfx_u32 *p_bcnt, sfx_u32 *p_bpos, sfx_u8 *p_hit,
                         const sfx_u8 *data, sfx_u32 dlen);
int  sfx_huff_decode_slow(sfx_u64 *p_bbuf, sfx_u32 *p_bcnt, sfx_u32 *p_bpos, sfx_u8 *p_hit,
                          const sfx_u8 *data, sfx_u32 dlen, const struct sfx_huff_dec *hd);
void sfx_enc_flush32_slow(struct sfx_jpeg_enc *e, sfx_u32 *p_pos, sfx_u32 w);

#endif /* STILLS_FX_CORE_H */
