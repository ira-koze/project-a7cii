/*
 * pro_audio_lab_core.h — Wave 31 Track 2: Pro Audio Lab & SMPTE ST 12-1 LTC Timecode Generator
 *                        (`pro_audio_lab_c2_v1`, Cinema Lab Tab 0 G02 #16 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding fixed-point C11:
 *   - 0 floating-point arithmetic, 0 libm, 0 libc heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks, 0 NVRAM, 0 NAND
 *   - Porter-Duff UNDER compositing (`dst_hud OVER src_audio`) with 0 px overlap on Sony bottom bar (y >= 432)
 *   - Bounded < 512 KB lazy anonymous SYS_mmap scratch (mmap_live == 0 on Off / Level 38 Put-Back)
 */
#ifndef WAVE31_PRO_AUDIO_LAB_CORE_H
#define WAVE31_PRO_AUDIO_LAB_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  au_u8;
typedef int8_t   au_i8;
typedef uint16_t au_u16;
typedef int16_t  au_i16;
typedef uint32_t au_u32;
typedef int32_t  au_i32;
#ifndef HOST_TEST
typedef unsigned long      au_u64;
typedef long               au_i64;
#else
typedef unsigned long long au_u64;
typedef long long          au_i64;
#endif

/* UXMB v1 toast bus source ID for pro_audio_lab_c2_v1 */
#ifndef UX_SRC_AUDIO
#define UX_SRC_AUDIO            27u
#endif

/* Peer ABI magic & header constants (0-cave OffBitmap peer hook at hdr.e_hook @ +0x34) */
#define AUDL_MAGIC              0x4C445541u /* 'AUDL' */
#define AUDL_VERSION            1u
#define AUDL_NROWS              7u

/* Audio format & synthesis constants */
#define AUD_SAMPLE_RATE         48000u
#define AUD_CAL_PERIOD_SAMPLES  48u         /* 48000 Hz / 1000 Hz = 48 exact samples/cycle */
#define AUD_CAL_DURATION_SEC    5u          /* 5.0 s calibration tone (240,000 stereo frames) */
#define AUD_CAL_TOTAL_FRAMES    (AUD_SAMPLE_RATE * AUD_CAL_DURATION_SEC)
#define AUD_LTC_DURATION_SEC    10u         /* 10 s continuous incrementing SMPTE LTC clip */
#define AUD_LTC_AMPLITUDE       12000       /* ~ -8.7 dBFS clean broadcast LTC amplitude */
#define AUD_LTC_SYNC_WORD       0xBFFCu     /* SMPTE ST 12-1 bits 64..79: 0011 1111 1111 1101 */

/* Ballistic VU / PPM / Phase constants (tenths of dB & Q10 phase) */
#define AUD_DB_MIN_X10          (-480)      /* -48.0 dBFS floor */
#define AUD_DB_MAX_X10          0           /*   0.0 dBFS ceiling */
#define AUD_CLIP_THRESH_AMP     32760u      /* Digital full-scale clip latch threshold */
#define AUD_PPM_HOLD_TICKS      24u         /* ~0.5 s hold before decay */
#define AUD_PPM_DECAY_X10       8           /* 0.8 dB per tick smooth PPM decay */
#define AUD_PHASE_GREEN_MIN     500         /* +0.50 .. +1.00 crisp emerald in-phase */
#define AUD_PHASE_ALERT_MAX     (-200)      /* < -0.20 bright red PHASE! alert */
#define AUD_PHASE_SILENCE_RMS   16u         /* Below -66 dBFS: report neutral 0 phase */

/* Scrolling audio oscilloscope constants */
#define AUD_SCOPE_COLS          160u        /* 160 columns x 2 px = 320 px crisp trace */
#define AUD_PCM_BLOCK_FRAMES    1024u       /* 21.3 ms stereo block @ 48 kHz */
#define AUD_WAV_CHUNK_SAMPLES   32768u      /* 64 KB streaming write buffer */

/* OSD hard safe-zone bounds (0 px overlap with Sony bottom bar y >= 432!) */
#define AUD_OUT_W               640u
#define AUD_OUT_H               480u
#define AUD_SONY_TOP_SAFE_Y     42u
#define AUD_SONY_BOT_BAR_Y      432u

/* 7 Instant Cinema Audio Modes (matches all 7 native dead iconless menu rows 0..6) */
typedef enum {
    AUD_MODE_OFF            = 0,
    AUD_MODE_VU_PEAK        = 1,
    AUD_MODE_VU_PHASE       = 2,
    AUD_MODE_AUDIO_SCOPE    = 3,
    AUD_MODE_CAL_TONE       = 4,
    AUD_MODE_SMPTE_LTC      = 5,
    AUD_MODE_SAFETY_LIM     = 6,
    AUD_MODE_COUNT          = 7
} aud_mode_t;

/* Supported SMPTE ST 12-1 LTC frame rates (pure integer rational timing, 0 FP-arith!) */
typedef enum {
    AUD_FPS_23976           = 0, /* 24000/1001 fps (2002 samples/frame exact, 240 frames = 10.01 s) */
    AUD_FPS_25              = 1, /* 25/1 fps EBU   (1920 samples/frame exact, 250 frames = 10.00 s, polarity bit 59) */
    AUD_FPS_2997            = 2  /* 30000/1001 fps (1601.6 samples/frame exact, 300 frames = 10.01 s) */
} aud_fps_t;

/* Audio input source status */
#define AUD_SRC_SILENCE         0u
#define AUD_SRC_ALSA_PCM        1u
#define AUD_SRC_CP_PEAK         2u

typedef struct {
    au_u8 hh;
    au_u8 mm;
    au_u8 ss;
    au_u8 ff;
    au_u8 fps_mode;    /* aud_fps_t */
    au_u8 drop_frame;  /* 1 for 29.97 DF, 0 for NDF */
    au_u8 pad[2];
} aud_smpte_tc_t;

typedef struct {
    au_i16 polarity;   /* +1 or -1 */
    au_u16 pad0;
    au_u32 acc_num;    /* Rational half-bit sample accumulator remainder */
    au_u32 fps_mode;   /* aud_fps_t */
    au_u32 frames_gen; /* Total LTC frames modulated */
} aud_ltc_mod_t;

typedef struct {
    au_u32 valid;
    au_u32 src_status;           /* AUD_SRC_SILENCE or AUD_SRC_ALSA_PCM */
    au_i32 rms_db_x10[2];        /* Ballistic VU level L/R (-480..0) */
    au_i32 inst_peak_db_x10[2];  /* Current block peak L/R (-480..0) */
    au_i32 peak_hold_db_x10[2];  /* PPM peak-hold tick L/R (-480..0) */
    au_u32 peak_hold_ticks[2];   /* Remaining hold ticks before decay */
    au_u32 clip_latch[2];        /* Persistent CLIP! latch per channel */
    au_i32 phase_corr_q10;       /* -1000..+1000 stereo phase correlation */
    au_u32 phase_alert;          /* 1 if phase_corr_q10 < -200 (inverted lavs!) */
    au_u32 seq;                  /* Monotonic update counter */
    au_u32 safety_dsp_mode;      /* 0=Off, 1=Safe -12dB, 2=Lim -3dB, 3=Safe+Lim */
} aud_meter_state_t;

typedef struct {
    au_i8  env_min[2][AUD_SCOPE_COLS]; /* Signed min envelope [-127..+127] */
    au_i8  env_max[2][AUD_SCOPE_COLS]; /* Signed max envelope [-127..+127] */
    au_u32 head;                       /* Next write index 0..AUD_SCOPE_COLS-1 */
    au_u32 filled;                     /* Number of valid columns 0..AUD_SCOPE_COLS */
} aud_scope_ring_t;

/* Bounded < 512 KB lazy anonymous SYS_mmap scratch (~72 KB actual!).
 * Mapped ONLY when mode != 0 and unmapped (mmap_live == 0) on Off / Level 38 Put-Back! */
typedef struct {
    au_i16           pcm_in[AUD_PCM_BLOCK_FRAMES * 2u];  /*  4,096 B */
    au_i16           wav_out[AUD_WAV_CHUNK_SAMPLES];     /* 65,536 B */
    aud_scope_ring_t scope;                              /*    648 B */
    char             json_buf[1024];                     /*  1,024 B */
} aud_scratch_t;

_Static_assert(sizeof(aud_scratch_t) < 512u * 1024u, "aud_scratch_t must stay strictly under 512 KB");

static inline au_u16 aud_pack_rgba4444(au_u32 r4, au_u32 g4, au_u32 b4, au_u32 a4) {
    return (au_u16)(((r4 & 0xFu) << 12u) | ((g4 & 0xFu) << 8u) | ((b4 & 0xFu) << 4u) | (a4 & 0xFu));
}

/* Pure integer floor square root of 64-bit unsigned integer (0 FP-arith!) */
au_u32 aud_isqrt64(au_u64 x);

/* Pure fixed-point log2 amplitude (0..32768) -> dBFS x 10 (-480..0, max error < 0.04 dB!) */
au_i32 aud_linear_to_dbfs_x10(au_u32 amp);

/* Initialize / clear VU + PPM + Phase meter state and scope ring */
void aud_meter_init(aud_meter_state_t *st);
void aud_meter_reset_clip(aud_meter_state_t *st);
void aud_scope_init(aud_scope_ring_t *ring);

/* Process interleaved 16-bit signed stereo PCM block (L0, R0, L1, R1, ...):
 * updates ballistic VU, PPM peak-hold decay, CLIP! latch, stereo phase correlation,
 * and optional scrolling audio oscilloscope ring. */
void aud_meter_process_s16_stereo(
    aud_meter_state_t *st,
    aud_scope_ring_t *ring,
    const au_i16 *pcm_lr,
    au_u32 n_frames,
    au_u32 src_status);

/* Process live Ver. 2.01 CP Peak-Detect stereo steps (0..16 -> -48..0 dBFS, 3 dB/step):
 * updates ballistic VU, PPM peak-hold decay, CLIP! latch at step 16, stereo balance indicator
 * (0 false PHASE! alerts on scalar peak data), and perceptual scrolling oscilloscope envelope. */
void aud_meter_process_cp_levels(
    aud_meter_state_t *st,
    aud_scope_ring_t *ring,
    au_u32 lvl_l,
    au_u32 lvl_r,
    au_u32 pk_l,
    au_u32 pk_r,
    au_u32 src_status);

/* Format exact 44-byte RIFF/WAVE PCM header (48 kHz, 16-bit, channels = 1 or 2). */
void aud_write_wav_header(au_u8 hdr44[44], au_u32 sample_rate, au_u16 channels, au_u32 data_bytes);

/* Fill stereo 16-bit PCM chunk with bit-exact 1000 Hz -20.0 dBFS RMS calibration tone.
 * Advances *phase_idx modulo 48 for seamless multi-chunk streaming. */
void aud_cal_1khz_fill_stereo(au_i16 *out_lr, au_u32 n_frames, au_u32 *phase_idx);

/* SMPTE ST 12-1 timecode utilities & 80-bit frame packer */
au_u32 aud_fps_nominal(au_u32 fps_mode);
au_u32 aud_ltc_clip_frame_count(au_u32 fps_mode, au_u32 duration_sec);
void aud_smpte_tc_increment(aud_smpte_tc_t *tc);
void aud_smpte_decode_sony_ram(au_u32 w0, au_u32 w1, au_u32 w2, au_u32 w3,
                               au_u32 fps_mode, aud_smpte_tc_t *out_tc);

/* Pack exact 80-bit SMPTE ST 12-1 LTC frame into bits[80] (0 or 1 each):
 *   - BCD frames/secs/mins/hours, drop-frame flag bit 10
 *   - Sync word 0xBFFC (0011 1111 1111 1101) in bits 64..79
 *   - Bi-Phase Mark polarity correction bit 27 (23.976/29.97 fps) or bit 59 (25 fps) */
void aud_ltc_pack_frame_80(const aud_smpte_tc_t *tc, au_u8 bits80[80]);

/* Initialize Manchester Bi-Phase Mark modulator & modulate one 80-bit LTC frame into
 * 48 kHz 16-bit mono PCM samples (returns exact sample count written, <= 2048). */
void aud_ltc_mod_init(aud_ltc_mod_t *mod, au_u32 fps_mode);
au_u32 aud_ltc_modulate_frame(aud_ltc_mod_t *mod, const au_u8 bits80[80], au_i16 *out_mono, au_u32 out_cap);

/* Format detached privacy-redacted LTC_NNNN.JSON sync sidecar (0 PII, 0 serials!). */
au_u32 aud_format_ltc_json(
    char *out_buf, au_u32 out_cap,
    const char *wav_name,
    const aud_smpte_tc_t *start_tc,
    const aud_smpte_tc_t *end_tc,
    au_u32 frame_count,
    au_u32 total_samples);

/* Straight-alpha Porter-Duff UNDER compositing (`dst_hud OVER src_audio`) */
au_u16 aud_composite_under_hud_rgba4444(au_u16 dst_hud, au_u16 src_px);
au_u32 aud_composite_under_hud_abgr8888_from_rgba4444(au_u32 dst_hud, au_u16 src_px);

/* Render crisp non-overlapping Pro Audio Lab OSD (`y < 432`, 0 px overlap with Sony bottom bar!):
 *   mode == 1: Dual-channel Pro VU + PPM Peak-Hold + numeric dB + CLIP! latch
 *   mode == 2: Pro VU + L/R Stereo Phase Correlation Meter (-1..+1) + PHASE! alert
 *   mode == 3: Live Dual-Channel Scrolling Audio Envelope Oscilloscope + readouts */
void aud_render_hud_offbmp(
    void *dst_virt, au_u32 bmp_w, au_u32 bmp_h, au_u32 rowpx, au_u32 fmt,
    au_u32 mode, const aud_meter_state_t *meter, const aud_scope_ring_t *scope);

#ifdef __cplusplus
}
#endif

#endif /* WAVE31_PRO_AUDIO_LAB_CORE_H */
