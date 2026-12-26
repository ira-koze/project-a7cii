/*
 * shutter_sound_core.h — Clean-Room Integer DSP Shutter Sound Synthesizer,
 *                        Strict RIFF/WAVE PCM16 Parser & Resampler, and
 *                        Audio Mute-Gate / State Machine for `shutter_sound_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * 100% Clean-Room, 100% Pure Integer Fixed-Point Math (ZERO FP/SIMD!),
 * 100% Volatile RAM-Only (0 NAND, 0 NVRAM, 0 copyrighted audio assets).
 *
 * Target Hardware Format (CP ADF_SYS `AdfSystemSoundTable` format = 1 LPCM):
 *   - 24,000 Hz, Mono (1 channel), Signed 16-bit Little-Endian (`int16_t`)
 *   - Byte length aligned to 64 B (32 samples), followed by 64 B (32 samples)
 *     of zero ring-buffer tail (`ring_buff_size = size + 0x40`).
 */
#ifndef SHUTTER_SOUND_CORE_H
#define SHUTTER_SOUND_CORE_H

typedef __UINT8_TYPE__   sh_u8;
typedef __INT16_TYPE__   sh_i16;
typedef __UINT16_TYPE__  sh_u16;
typedef __INT32_TYPE__   sh_i32;
typedef __UINT32_TYPE__  sh_u32;
typedef __INT64_TYPE__   sh_i64;
typedef __UINT64_TYPE__  sh_u64;

#define SHUTTER_MAGIC              0x4E534853u /* 'SHSN' */
#define SHUTTER_VERSION            1u
#define SHUTTER_NROWS              8u

/* Menu row indices (0..7, all 8 native dead-owner rows 1249..1256, 0 new leaves/rows!) */
#define SHUTTER_ROW_OFF            0u /* "Off" (restores stock shutter sound & disables Dial Switch SFX) */
#define SHUTTER_ROW_LEICA          1u /* "Leica M Click" */
#define SHUTTER_ROW_SLR            2u /* "Film SLR Mech" */
#define SHUTTER_ROW_HASSELBLAD     3u /* "Hasselblad Leaf" */
#define SHUTTER_ROW_CONTAX         4u /* "Contax G2 Snick" */
#define SHUTTER_ROW_SD_WAV         5u /* "SD Custom WAV" */
#define SHUTTER_ROW_DIAL_SFX       6u /* "Dial Switch SFX" (independent Movie <-> Stills mode-dial chime toggle!) */
#define SHUTTER_ROW_PREVIEW        7u /* "Preview Sound" */

/* Internal synth ID for standalone Dial Switch Chime (when shutter mode == Off & Dial Switch SFX == On) */
#define SHUTTER_SYNTH_DIAL_CHIME   6u
#define SHUTTER_MODE_COUNT         7u /* 0=Off, 1..4=Shutter Synth, 5=SD WAV, 6=Dial Chime Synth */

/* Ver. 2.01 CP ADF_SYS LPCM format & DMM pool 0x00070817 (768,000 B) bounds */
#define SHUTTER_SAMPLE_RATE        24000u
#define SHUTTER_ALIGN_SAMPLES      32u      /* 64 bytes */
#define SHUTTER_TAIL_SAMPLES       32u      /* +0x40 B CP DMA ring tail */
#define SHUTTER_MAX_PCM_SAMPLES    36000u   /* 1.50 s = 72,000 B << 768,000 B pool */
#define SHUTTER_BUF_CAP_SAMPLES    (SHUTTER_MAX_PCM_SAMPLES + SHUTTER_ALIGN_SAMPLES + SHUTTER_TAIL_SAMPLES)
#define SHUTTER_WAV_MAX_FILE_BYTES 262144u  /* 256 KiB read cap for SD WAV */
#define SHUTTER_MIN_WAV_FRAMES     16u
#define SHUTTER_DMM_POOL_BEEP      0x00070817u
#define SHUTTER_DMM_POOL_BYTES     0x000BB800u /* 768,000 B */

/* Verified Ver. 2.01 CP ADF_SYS format codes */
#define SHUTTER_ADF_FMT_ADPCM      0u
#define SHUTTER_ADF_FMT_LPCM       1u

/* Verified Ver. 2.01 Audio Signals & Silent Mode RAM enums
 * Proven via sequence_set_audio_signals @ 0x03439758..0x03439a08 & leaf didx=0x438:
 *   - 0 = AUDIO_SIGNALS_ON          ("On": AF + UI + shutter audible)
 *   - 1 = AUDIO_SIGNALS_SHUTTER     ("On: shutter": unregisters AF/UI 0..7, KEEPS shutter slot 8!)
 *   - 2 = AUDIO_SIGNALS_SHUTTER_OFF ("On: other than shutter": unregisters shutter slot 8!)
 *   - 3 = AUDIO_SIGNALS_OFF         ("Off": all muted)
 *   - Audio signals volume feature 0x42e (leaf 0x05A53430, en9 == 0) is DISABLED on ILCE-7CM2;
 *     0x03439768 checks is_feature_enabled(0x42e) BEFORE reading audio_vol == 5 (MUTE). */
#define SHUTTER_SILENT_ON          0u /* Silent Mode = ON  (muted) */
#define SHUTTER_SILENT_OFF         1u /* Silent Mode = OFF (audible) */
#define SHUTTER_ASIG_ON            0u /* Audio Signals = On */
#define SHUTTER_ASIG_SHUTTER_ONLY  1u /* Audio Signals = On: Shutter Only (audible!) */
#define SHUTTER_ASIG_OTHER_ONLY    2u /* Audio Signals = On: Other Than Shutter (shutter muted natively) */
#define SHUTTER_ASIG_OFF           3u /* Audio Signals = Off */
#define SHUTTER_VOL_MUTE           5u /* Volume = Mute (only active when feature 0x42e en9 != 0) */

/* 9 active audible Electronic Shutter slots in ds_beep_sound_table_t[25]
 * (beep_idx=0 / kind_id=1 BEEP_ID_KA stays stock 128 B silence!) */
#define SHUTTER_SLOT_COUNT         9u
#define SHUTTER_PREVIEW_KIND_ID    2u /* BEEP_ID_SHA (primary e-Shutter sound) */

typedef struct {
    sh_u8 beep_idx;
    sh_u8 kind_id;
} shutter_slot_t;

static const shutter_slot_t SHUTTER_SLOTS[SHUTTER_SLOT_COUNT] = {
    {  1u,  2u }, /* BEEP_ID_SHA */
    {  2u,  3u }, /* BEEP_ID_KASHA */
    {  3u,  8u }, /* BEEP_ID_SPOT_KASHA */
    { 19u, 10u }, /* BEEP_ID_SHA_12_APSC */
    { 20u, 11u }, /* BEEP_ID_SHA_14_FF */
    { 21u, 12u }, /* BEEP_ID_SHA_14_APSC */
    { 22u, 13u }, /* BEEP_ID_KASHA_12_APSC */
    { 23u, 14u }, /* BEEP_ID_KASHA_14_FF */
    { 24u, 15u }, /* BEEP_ID_KASHA_14_APSC */
};

/* WAV parser status codes */
enum {
    SHUTTER_WAV_OK             = 0,
    SHUTTER_WAV_ERR_NULL       = 1,
    SHUTTER_WAV_ERR_TOO_SMALL  = 2,
    SHUTTER_WAV_ERR_TOO_LARGE  = 3,
    SHUTTER_WAV_ERR_BAD_MAGIC  = 4,
    SHUTTER_WAV_ERR_TRUNCATED  = 5,
    SHUTTER_WAV_ERR_BAD_FMT    = 6,
    SHUTTER_WAV_ERR_BAD_RATE   = 7,
    SHUTTER_WAV_ERR_NO_DATA    = 8,
    SHUTTER_WAV_ERR_OUT_CAP    = 9,
    SHUTTER_WAV_ERR_NOT_FOUND  = 10,
};

static inline void shutter_zero_bytes(void *dst, sh_u32 n) {
    volatile sh_u8 *p = (volatile sh_u8 *)dst;
    for (sh_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline sh_i16 shutter_clamp_i16(sh_i32 v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (sh_i16)v;
}

static inline sh_u32 shutter_align_samples(sh_u32 n) {
    sh_u32 rem = n & (SHUTTER_ALIGN_SAMPLES - 1u);
    return rem ? (n + (SHUTTER_ALIGN_SAMPLES - rem)) : n;
}

static inline sh_u16 shutter_rd_u16_le(const sh_u8 *p) {
    return (sh_u16)((sh_u16)p[0] | ((sh_u16)p[1] << 8u));
}

static inline sh_u32 shutter_rd_u32_le(const sh_u8 *p) {
    return (sh_u32)p[0]
         | ((sh_u32)p[1] << 8u)
         | ((sh_u32)p[2] << 16u)
         | ((sh_u32)p[3] << 24u);
}

static inline sh_i16 shutter_rd_i16_le(const sh_u8 *p) {
    return (sh_i16)shutter_rd_u16_le(p);
}

/* Exact Ver. 2.01 camera shutter audio permission gate (proven via 0x03439758..0x03439a08).
 * Only checks audio_vol == SHUTTER_VOL_MUTE (5) when feature 0x42e is actually enabled
 * (disabled on ILCE-7CM2, where leaf 0x05A53430 +0x3E == 0!). */
static inline sh_u32 shutter_audio_allowed_ex(sh_u32 silent_mode, sh_u32 audio_sig,
                                              sh_u32 audio_vol, sh_u32 vol_feat_enabled) {
    if (silent_mode != SHUTTER_SILENT_OFF) return 0u;
    if (vol_feat_enabled != 0u && audio_vol == SHUTTER_VOL_MUTE) return 0u;
    if (audio_sig != SHUTTER_ASIG_ON && audio_sig != SHUTTER_ASIG_SHUTTER_ONLY) return 0u;
    return 1u;
}

static inline sh_u32 shutter_audio_allowed(sh_u32 silent_mode, sh_u32 audio_sig, sh_u32 audio_vol) {
    return shutter_audio_allowed_ex(silent_mode, audio_sig, audio_vol, 0u);
}

/* True when Silent Mode is genuinely OFF and Sony's Audio Signals is set to Off or Other-Only,
 * allowing a volatile CP-only shutter-channel enable via 0x034C73D8 (0 NVRAM, keeps AF silent!). */
static inline sh_u32 shutter_can_cp_override_asig(sh_u32 silent_mode, sh_u32 audio_sig,
                                                  sh_u32 audio_vol, sh_u32 vol_feat_enabled) {
    if (silent_mode != SHUTTER_SILENT_OFF) return 0u;
    if (vol_feat_enabled != 0u && audio_vol == SHUTTER_VOL_MUTE) return 0u;
    return (audio_sig == SHUTTER_ASIG_OTHER_ONLY || audio_sig == SHUTTER_ASIG_OFF) ? 1u : 0u;
}

/* Verified Ver. 2.01 SID 0x5e7 (0x07E6F200) Shutter Type enum */
#define SHUTTER_TYPE_MECH          0u /* Mechanical Shutter (physical curtain clack - do not double-sound!) */
#define SHUTTER_TYPE_ELEC          1u /* Electronic Shutter (silent sensor readout -> fire custom shutter SFX!) */
#define SHUTTER_TYPE_AUTO          2u /* '-' / Auto */

/* Wave 40 Real Ver. 2.01 Electronic Shutter Capture Trigger Decision (Target + Host/QEMU identical!):
 * Fires on REAL still capture start: SID 0x10c (0x07E5BB38 u32) / SID 0x344 (0x07E67ED8 u8)
 * rising edge (0 -> !0) inside sequence_still_record::capture_start_proc (0x034a799c/0x034a7a04),
 * OR per-frame burst decrement on SID 0xf27 (0x07E81890 u32, 0x034a2b64) while capturing!
 * Strictly muted in Movie (sysmode!=2), Video REC, Timelapse (0x07E5C280!=0), Silent Mode ON,
 * and Mechanical Shutter (shutter_type == 0)! */
static inline sh_u32 shutter_capture_should_play(sh_u32 mode,
                                                 sh_u32 audio_ok,
                                                 sh_u32 cp_registered,
                                                 sh_u32 sysmode,
                                                 sh_u32 rec_active,
                                                 sh_u32 interval_rec,
                                                 sh_u32 shutter_type,
                                                 sh_u32 prev_cap_active,
                                                 sh_u32 cur_cap_active,
                                                 sh_u32 prev_burst_rem,
                                                 sh_u32 cur_burst_rem,
                                                 sh_u32 burst_cooldown) {
    if (mode < SHUTTER_ROW_LEICA || mode > SHUTTER_ROW_SD_WAV) return 0u;
    if (audio_ok == 0u || cp_registered == 0u) return 0u;
    if (sysmode != 2u) return 0u;
    if (rec_active != 0u) return 0u;
    if (interval_rec != 0u) return 0u;
    if (shutter_type == SHUTTER_TYPE_MECH) return 0u;
    /* Single shot / Burst Frame 1: real capture start 0 -> 1 rising edge */
    if (prev_cap_active == 0u && cur_cap_active != 0u) return 1u;
    /* Continuous Burst Frame 2+: SID 0xf27 remaining count decrements once per frame */
    if (prev_cap_active != 0u && cur_cap_active != 0u && burst_cooldown == 0u &&
        prev_burst_rem > 0u && cur_burst_rem < prev_burst_rem &&
        (prev_burst_rem - cur_burst_rem) <= 8u) {
        return 1u;
    }
    return 0u;
}

/* Wave 40 Dedicated Mode-Dial Switch SFX Decision (Movie <-> Stills physical dial switch):
 * Plays crisp tactile chime when user flips between Stills (sysmode==2) and Movie/S&Q (sysmode==3)
 * or toggles PRM 0x0180 (0x07E5D5F0) across shooting modes (with debounce; muted during REC/Silent/Playback)! */
static inline sh_u32 shutter_dial_should_play(sh_u32 dial_sfx_en,
                                              sh_u32 audio_ok,
                                              sh_u32 cp_registered,
                                              sh_u32 rec_active,
                                              sh_u32 interval_rec,
                                              sh_u32 dial_inited,
                                              sh_u32 dial_debounce,
                                              sh_u32 prev_sysmode,
                                              sh_u32 cur_sysmode,
                                              sh_u32 prev_dial_stat,
                                              sh_u32 cur_dial_stat) {
    if (dial_sfx_en == 0u || audio_ok == 0u || cp_registered == 0u) return 0u;
    if (rec_active != 0u || interval_rec != 0u) return 0u;
    if (dial_inited == 0u || dial_debounce > 0u) return 0u;
    if (cur_sysmode != 2u && cur_sysmode != 3u) return 0u;
    if ((prev_sysmode == 2u && cur_sysmode == 3u) ||
        (prev_sysmode == 3u && cur_sysmode == 2u)) {
        return 1u;
    }
    if ((prev_sysmode == 2u || prev_sysmode == 3u) && (prev_dial_stat != cur_dial_stat)) {
        return 1u;
    }
    return 0u;
}

/* =========================================================================
 * Clean-Room Fixed-Point Integer Modal Synthesizer (24 kHz Mono, Q14)
 * ========================================================================= */

typedef struct {
    sh_u16 start;      /* onset sample index @ 24 kHz */
    sh_i16 a1;         /* Q14: 2 * r * cos(2*pi*f/24000) */
    sh_i16 a2;         /* Q14: r^2 */
    sh_i16 imp_amp;    /* initial impulse excitation amplitude */
    sh_u16 noise_len;  /* short broadband friction burst length (samples) */
    sh_i16 noise_amp;  /* broadband burst amplitude (0 = pure resonant mode) */
} shutter_mode_spec_t;

typedef struct {
    sh_u16 duration_samples; /* pre-alignment active duration (multiple of 32) */
    sh_u16 target_peak;      /* normalized peak int16 amplitude */
    sh_u16 fade_out_samples; /* smooth anti-click tail taper */
    sh_u16 n_modes;          /* number of modes (<= 8) */
    sh_u32 prng_seed;        /* deterministic xorshift32 seed */
    shutter_mode_spec_t modes[8];
} shutter_preset_desc_t;

/* Exact Q14 damped 2-pole resonator coefficients computed for Fs = 24,000 Hz */
static inline void shutter_get_preset_desc(sh_u32 preset, shutter_preset_desc_t *out) {
    shutter_zero_bytes(out, (sh_u32)sizeof(*out));
    switch (preset) {
        case SHUTTER_ROW_LEICA:
            /* Leica M Click (56 ms = 1344 samples):
             * Whisper-crisp brass latch + rubberized cloth curtain whisper + soft brake stop */
            out->duration_samples = 1344u;
            out->target_peak      = 16500u;
            out->fade_out_samples = 120u;
            out->n_modes          = 5u;
            out->prng_seed        = 0x4C454943u;
            out->modes[0] = (shutter_mode_spec_t){   0u,  23468, 15585, 11000,  28u,  2400 };
            out->modes[1] = (shutter_mode_spec_t){   0u,   7381, 15255,  7200,  18u,  1800 };
            out->modes[2] = (shutter_mode_spec_t){  36u,  30548, 15880,  1800, 220u,  1350 };
            out->modes[3] = (shutter_mode_spec_t){ 360u,  32372, 16158,  1400,   0u,     0 };
            out->modes[4] = (shutter_mode_spec_t){ 360u,  26995, 15809,  5400,  24u,  1100 };
            break;

        case SHUTTER_ROW_SLR:
            /* Film SLR Mech (96 ms = 2304 samples):
             * Classic twin-transient 35mm SLR: mirror-up slap + steel curtain + mirror return */
            out->duration_samples = 2304u;
            out->target_peak      = 25500u;
            out->fade_out_samples = 160u;
            out->n_modes          = 7u;
            out->prng_seed        = 0x534C5237u;
            out->modes[0] = (shutter_mode_spec_t){    0u, 32558, 16238,  2800,  40u,  3200 };
            out->modes[1] = (shutter_mode_spec_t){    0u, 28774, 16130, 12500,  36u,  4200 };
            out->modes[2] = (shutter_mode_spec_t){    0u, 13888, 15880, 13500,  32u,  4600 };
            out->modes[3] = (shutter_mode_spec_t){  240u, 20337, 15935,  9600,  48u,  2800 };
            out->modes[4] = (shutter_mode_spec_t){ 1200u, 32450, 16180,  2100,  24u,  1900 };
            out->modes[5] = (shutter_mode_spec_t){ 1200u, 24880, 15979,  9800,  28u,  2600 };
            out->modes[6] = (shutter_mode_spec_t){ 1200u,  5020, 15715,  7200,  20u,  1800 };
            break;

        case SHUTTER_ROW_HASSELBLAD:
            /* Hasselblad Leaf (80 ms = 1920 samples):
             * Deep resonant medium-format 6x6 chassis thump + crisp 5-blade Compur snap */
            out->duration_samples = 1920u;
            out->target_peak      = 24500u;
            out->fade_out_samples = 160u;
            out->n_modes          = 6u;
            out->prng_seed        = 0x48415353u;
            out->modes[0] = (shutter_mode_spec_t){   0u,  21849, 15809,  9500,  24u,  2600 };
            out->modes[1] = (shutter_mode_spec_t){   0u,   1668, 15499,  6200,  16u,  1800 };
            out->modes[2] = (shutter_mode_spec_t){  60u,  32631, 16282,  2600,  36u,  1200 };
            out->modes[3] = (shutter_mode_spec_t){  60u,  32385, 16248,  4600,  24u,  1400 };
            out->modes[4] = (shutter_mode_spec_t){ 528u,  32470, 16180,  1650,   0u,     0 };
            out->modes[5] = (shutter_mode_spec_t){ 528u,  29450, 16046,  4800,  20u,  1100 };
            break;

        case SHUTTER_ROW_CONTAX:
            /* Contax G2 Snick (52 ms = 1248 samples):
             * Taut, bright high-precision titanium rangefinder mechanical click */
            out->duration_samples = 1248u;
            out->target_peak      = 20000u;
            out->fade_out_samples = 112u;
            out->n_modes          = 5u;
            out->prng_seed        = 0x43545847u;
            out->modes[0] = (shutter_mode_spec_t){   0u,  17883, 15809, 13000,  22u,  3400 };
            out->modes[1] = (shutter_mode_spec_t){   0u,  -4160, 15499,  9800,  16u,  2400 };
            out->modes[2] = (shutter_mode_spec_t){ 180u,  31802, 16094,  3800,  18u,  1500 };
            out->modes[3] = (shutter_mode_spec_t){ 180u,   9917, 15715,  9400,  18u,  2200 };
            out->modes[4] = (shutter_mode_spec_t){ 432u,  22892, 15585,  4800,  12u,   900 };
            break;

        case SHUTTER_SYNTH_DIAL_CHIME:
        default:
            /* Tactile Mode-Dial Switch Detent Chime (40 ms = 960 samples):
             * Crisp machined-brass mode-dial click + subtle harmonic confirmation chime */
            out->duration_samples = 960u;
            out->target_peak      = 12800u;
            out->fade_out_samples = 144u;
            out->n_modes          = 3u;
            out->prng_seed        = 0x4449414Cu;
            out->modes[0] = (shutter_mode_spec_t){   0u,  28100, 15980, 10500,  16u,  1400 };
            out->modes[1] = (shutter_mode_spec_t){   0u,  17883, 15720,  5200,   0u,     0 };
            out->modes[2] = (shutter_mode_spec_t){ 144u,  30240, 16120,  4600,   0u,     0 };
            break;
    }
}

static inline sh_u32 shutter_xorshift32(sh_u32 *state) {
    sh_u32 x = *state;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *state = x;
    return x;
}

/*
 * Synthesize built-in clean-room shutter preset (1..5) into `out_pcm` at 24 kHz mono.
 * `out_cap` must be >= preset duration + SHUTTER_ALIGN_SAMPLES + SHUTTER_TAIL_SAMPLES.
 * Writes `aligned_samples` of audio + `SHUTTER_TAIL_SAMPLES` (32) trailing zero samples.
 * Returns `aligned_samples` (>0 and multiple of 32) on success, or 0 on invalid args.
 */
static inline sh_u32 shutter_synth_preset(sh_u32 preset, sh_i16 *out_pcm, sh_u32 out_cap) {
    if (!out_pcm) return 0u;
    if (!((preset >= SHUTTER_ROW_LEICA && preset <= SHUTTER_ROW_CONTAX) || preset == SHUTTER_SYNTH_DIAL_CHIME)) {
        return 0u;
    }

    shutter_preset_desc_t desc;
    shutter_get_preset_desc(preset, &desc);
    sh_u32 n_aligned = shutter_align_samples(desc.duration_samples);
    if (n_aligned == 0u || n_aligned > SHUTTER_MAX_PCM_SAMPLES) return 0u;
    if (out_cap < n_aligned + SHUTTER_TAIL_SAMPLES) return 0u;

    sh_i32 y1[8], y2[8];
    for (sh_u32 m = 0u; m < 8u; m++) { y1[m] = 0; y2[m] = 0; }

    sh_u32 prng = desc.prng_seed ? desc.prng_seed : 0x13579BDFu;
    sh_i32 hp_prev_x = 0;
    sh_i32 hp_prev_y = 0;
    sh_i64 sum_dc = 0;

    for (sh_u32 i = 0u; i < n_aligned; i++) {
        sh_i64 acc = 0;
        for (sh_u32 m = 0u; m < desc.n_modes; m++) {
            const shutter_mode_spec_t *ms = &desc.modes[m];
            if (i < (sh_u32)ms->start) continue;
            sh_u32 rel = i - (sh_u32)ms->start;
            sh_i32 exc = 0;
            if (rel == 0u) {
                exc += (sh_i32)ms->imp_amp;
            } else if (rel == 1u) {
                exc -= ((sh_i32)ms->imp_amp >> 1);
            }
            if (ms->noise_len > 0u && rel < (sh_u32)ms->noise_len) {
                sh_i32 rnd = (sh_i32)((sh_i16)(shutter_xorshift32(&prng) >> 16u));
                sh_i32 env = (sh_i32)(ms->noise_len - rel);
                sh_i32 nval = (sh_i32)(((sh_i64)rnd * (sh_i64)ms->noise_amp * (sh_i64)env)
                                       / ((sh_i64)32768 * (sh_i64)ms->noise_len));
                exc += nval;
            }
            sh_i64 yn = (((sh_i64)ms->a1 * (sh_i64)y1[m]) - ((sh_i64)ms->a2 * (sh_i64)y2[m])) / 16384LL;
            yn += (sh_i64)exc;
            if (yn > 2000000) yn = 2000000;
            else if (yn < -2000000) yn = -2000000;
            y2[m] = y1[m];
            y1[m] = (sh_i32)yn;
            acc += yn;
        }

        /* 1st-order high-pass DC blocker (R = 16256 / 16384 = 0.9922, trunc-toward-zero!) */
        sh_i32 x_in = (sh_i32)(acc / 8LL);
        sh_i32 y_hp = (x_in - hp_prev_x) + (sh_i32)(((sh_i64)16256 * (sh_i64)hp_prev_y) / 16384LL);
        hp_prev_x = x_in;
        hp_prev_y = y_hp;

        sh_i32 tmp = y_hp / 2;
        if (tmp > 32767) tmp = 32767;
        else if (tmp < -32767) tmp = -32767;
        out_pcm[i] = (sh_i16)tmp;
        sum_dc += (sh_i64)tmp;
    }

    /* Pass 2: Subtract residual DC mean, apply smooth anti-click end taper, find exact peak */
    sh_i32 mean_dc = (sh_i32)(sum_dc / (sh_i64)n_aligned);
    sh_i32 peak = 0;
    for (sh_u32 i = 0u; i < n_aligned; i++) {
        sh_i32 v = (sh_i32)out_pcm[i] - mean_dc;
        if (desc.fade_out_samples > 0u && i + desc.fade_out_samples >= n_aligned) {
            sh_u32 rem = n_aligned - 1u - i;
            v = (sh_i32)(((sh_i64)v * (sh_i64)rem) / (sh_i64)desc.fade_out_samples);
        }
        sh_i16 s = shutter_clamp_i16(v);
        out_pcm[i] = s;
        sh_i32 av = (s < 0) ? -(sh_i32)s : (sh_i32)s;
        if (av > peak) peak = av;
    }

    /* Pass 3: Peak-normalize cleanly to exact preset target_peak */
    if (peak > 0) {
        sh_i32 tgt = (sh_i32)desc.target_peak;
        for (sh_u32 i = 0u; i < n_aligned; i++) {
            sh_i32 v = (sh_i32)(((sh_i64)out_pcm[i] * (sh_i64)tgt) / (sh_i64)peak);
            out_pcm[i] = shutter_clamp_i16(v);
        }
    }

    for (sh_u32 i = 0u; i < SHUTTER_TAIL_SAMPLES; i++) {
        out_pcm[n_aligned + i] = 0;
    }
    return n_aligned;
}

/* =========================================================================
 * Strict Clean-Room RIFF/WAVE PCM16 Mono/Stereo Parser & 24 kHz Resampler
 * ========================================================================= */

typedef struct {
    sh_u32 orig_sample_rate;
    sh_u16 orig_channels;
    sh_u16 orig_bits;
    sh_u32 orig_frames;
    sh_u32 out_samples;     /* aligned 24 kHz mono sample count (multiple of 32) */
    sh_u32 truncated_1500ms;/* 1 if input exceeded 1.50 s and was cleanly faded/capped */
} shutter_wav_info_t;

static inline int shutter_is_pcm_ext_guid(const sh_u8 *g) {
    static const sh_u8 PCM_GUID[16] = {
        0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u,
        0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u
    };
    for (sh_u32 i = 0u; i < 16u; i++) {
        if (g[i] != PCM_GUID[i]) return 0;
    }
    return 1;
}

static inline sh_u32 shutter_parse_wav_to_24k_mono(const sh_u8 *buf, sh_u32 len,
                                                 sh_i16 *out_pcm, sh_u32 out_cap,
                                                 shutter_wav_info_t *info_out) {
    if (info_out) shutter_zero_bytes(info_out, (sh_u32)sizeof(*info_out));
    if (!buf || !out_pcm) return SHUTTER_WAV_ERR_NULL;
    if (len < 44u) return SHUTTER_WAV_ERR_TOO_SMALL;
    if (len > SHUTTER_WAV_MAX_FILE_BYTES) return SHUTTER_WAV_ERR_TOO_LARGE;

    if (buf[0] != 'R' || buf[1] != 'I' || buf[2] != 'F' || buf[3] != 'F' ||
        buf[8] != 'W' || buf[9] != 'A' || buf[10] != 'V' || buf[11] != 'E') {
        return SHUTTER_WAV_ERR_BAD_MAGIC;
    }

    sh_u32 has_fmt = 0u, has_data = 0u;
    sh_u16 channels = 0u, bits = 0u, block_align = 0u;
    sh_u32 sample_rate = 0u;
    sh_u32 data_off = 0u, data_sz = 0u;

    sh_u32 pos = 12u;
    sh_u32 chunks_seen = 0u;
    while (pos <= len && (len - pos) >= 8u && chunks_seen < 64u) {
        chunks_seen++;
        sh_u32 cid = shutter_rd_u32_le(buf + pos);
        sh_u32 csz = shutter_rd_u32_le(buf + pos + 4u);
        pos += 8u;

        if (csz > (len - pos)) {
            return SHUTTER_WAV_ERR_TRUNCATED;
        }

        if (cid == 0x20746D66u) { /* "fmt " */
            if (csz < 16u || csz > 128u) return SHUTTER_WAV_ERR_BAD_FMT;
            sh_u16 fmt_tag = shutter_rd_u16_le(buf + pos + 0u);
            if (fmt_tag == 0xFFFEu) {
                if (csz < 40u || !shutter_is_pcm_ext_guid(buf + pos + 24u)) {
                    return SHUTTER_WAV_ERR_BAD_FMT;
                }
            } else if (fmt_tag != 1u) {
                return SHUTTER_WAV_ERR_BAD_FMT;
            }
            channels    = shutter_rd_u16_le(buf + pos + 2u);
            sample_rate = shutter_rd_u32_le(buf + pos + 4u);
            block_align = shutter_rd_u16_le(buf + pos + 12u);
            bits        = shutter_rd_u16_le(buf + pos + 14u);
            if ((channels != 1u && channels != 2u) || bits != 16u || block_align != (sh_u16)(channels * 2u)) {
                return SHUTTER_WAV_ERR_BAD_FMT;
            }
            if (sample_rate < 8000u || sample_rate > 96000u) {
                return SHUTTER_WAV_ERR_BAD_RATE;
            }
            has_fmt = 1u;
        } else if (cid == 0x61746164u) { /* "data" */
            if (!has_data) {
                data_off = pos;
                data_sz  = csz;
                has_data = 1u;
            }
        }

        pos += csz;
        if ((csz & 1u) != 0u && pos < len) {
            pos += 1u;
        }
        if (has_fmt && has_data) break;
    }

    if (!has_fmt) return SHUTTER_WAV_ERR_BAD_FMT;
    if (!has_data) return SHUTTER_WAV_ERR_NO_DATA;

    sh_u32 frame_bytes = (sh_u32)channels * 2u;
    sh_u32 in_frames = data_sz / frame_bytes;
    if (in_frames < SHUTTER_MIN_WAV_FRAMES) return SHUTTER_WAV_ERR_NO_DATA;

    sh_u64 out_frames_64 = ((sh_u64)in_frames * (sh_u64)SHUTTER_SAMPLE_RATE) / (sh_u64)sample_rate;
    if (out_frames_64 < 16ULL) return SHUTTER_WAV_ERR_NO_DATA;

    sh_u32 truncated = 0u;
    sh_u32 out_frames = 0u;
    if (out_frames_64 > (sh_u64)SHUTTER_MAX_PCM_SAMPLES) {
        out_frames = SHUTTER_MAX_PCM_SAMPLES;
        truncated = 1u;
    } else {
        out_frames = (sh_u32)out_frames_64;
    }

    sh_u32 n_aligned = shutter_align_samples(out_frames);
    if (n_aligned > SHUTTER_MAX_PCM_SAMPLES) n_aligned = SHUTTER_MAX_PCM_SAMPLES;
    if (out_cap < n_aligned + SHUTTER_TAIL_SAMPLES) return SHUTTER_WAV_ERR_OUT_CAP;

    const sh_u8 *pcm = buf + data_off;
    if (sample_rate == SHUTTER_SAMPLE_RATE) {
        for (sh_u32 i = 0u; i < out_frames; i++) {
            sh_u32 off = i * frame_bytes;
            sh_i32 s = (sh_i32)shutter_rd_i16_le(pcm + off);
            if (channels == 2u) {
                sh_i32 r = (sh_i32)shutter_rd_i16_le(pcm + off + 2u);
                s = (s + r) >> 1;
            }
            out_pcm[i] = shutter_clamp_i16(s);
        }
    } else {
        sh_u64 step_q16 = (((sh_u64)sample_rate << 16u) + (SHUTTER_SAMPLE_RATE / 2u)) / (sh_u64)SHUTTER_SAMPLE_RATE;
        for (sh_u32 i = 0u; i < out_frames; i++) {
            sh_u64 pos_q16 = (sh_u64)i * step_q16;
            sh_u32 idx = (sh_u32)(pos_q16 >> 16u);
            sh_u32 frac = (sh_u32)(pos_q16 & 0xFFFFu);
            if (idx >= in_frames) idx = in_frames - 1u;
            sh_u32 idx2 = (idx + 1u < in_frames) ? (idx + 1u) : (in_frames - 1u);

            sh_u32 o0 = idx * frame_bytes;
            sh_i32 s0 = (sh_i32)shutter_rd_i16_le(pcm + o0);
            if (channels == 2u) s0 = (s0 + (sh_i32)shutter_rd_i16_le(pcm + o0 + 2u)) >> 1;

            sh_u32 o1 = idx2 * frame_bytes;
            sh_i32 s1 = (sh_i32)shutter_rd_i16_le(pcm + o1);
            if (channels == 2u) s1 = (s1 + (sh_i32)shutter_rd_i16_le(pcm + o1 + 2u)) >> 1;

            sh_i32 s = s0 + (sh_i32)(((sh_i64)(s1 - s0) * (sh_i64)frac) >> 16);
            out_pcm[i] = shutter_clamp_i16(s);
        }
    }

    sh_u32 fi = (out_frames >= 32u) ? 16u : (out_frames / 2u);
    for (sh_u32 i = 0u; i < fi; i++) {
        out_pcm[i] = (sh_i16)(((sh_i32)out_pcm[i] * (sh_i32)i) / (sh_i32)fi);
    }
    sh_u32 fo = truncated ? 120u : 48u;
    if (fo > out_frames / 2u) fo = out_frames / 2u;
    for (sh_u32 i = 0u; i < fo; i++) {
        sh_u32 idx = out_frames - 1u - i;
        out_pcm[idx] = (sh_i16)(((sh_i32)out_pcm[idx] * (sh_i32)i) / (sh_i32)fo);
    }

    for (sh_u32 i = out_frames; i < n_aligned + SHUTTER_TAIL_SAMPLES; i++) {
        out_pcm[i] = 0;
    }

    if (info_out) {
        info_out->orig_sample_rate = sample_rate;
        info_out->orig_channels    = channels;
        info_out->orig_bits        = bits;
        info_out->orig_frames      = in_frames;
        info_out->out_samples      = n_aligned;
        info_out->truncated_1500ms = truncated;
    }
    return SHUTTER_WAV_OK;
}

/* =========================================================================
 * Pure Shutter Sound Control State Machine (Target + Host Test Identical!)
 * ========================================================================= */

typedef struct {
    sh_u32 active_mode;        /* 0=Off, 1..5=Built-in, 6=SD Custom WAV */
    sh_u32 uploaded_mode;      /* 0=none, 1..6=PCM currently in CP DMM buffer */
    sh_u32 uploaded_gen;       /* matches reload_gen when uploaded PCM is fresh */
    sh_u32 cp_registered;      /* 1=all 9 e-Shutter KindIDs point to our LPCM buffer */
    sh_u32 unmute_settle;      /* ticks to wait after camera unmute before re-registering */
    sh_u32 last_audio_ok;      /* previous audio_allowed state */
} shutter_fsm_t;

typedef struct {
    sh_u32 do_restore_stock;   /* restore all 9 shutter KindIDs from stock table + free DMM */
    sh_u32 do_unregister_only; /* camera muted: clear custom registration without playing */
    sh_u32 do_upload_pcm;      /* synthesize preset or parse SD WAV & DMA to CP DMM */
    sh_u32 do_register_lpcm;   /* register all 9 shutter KindIDs as LPCM (format=1) */
    sh_u32 do_preview_play;    /* invoke adf_sys_request(kind_id=2) */
    sh_u32 preview_muted;      /* 1 = preview requested while camera muted -> warn toast */
    sh_u32 target_mode;        /* 1..6 when do_upload_pcm is set */
} shutter_actions_t;

static inline void shutter_fsm_step(shutter_fsm_t *fsm,
                                    sh_u32 want_mode,
                                    sh_u32 reload_gen,
                                    sh_u32 preview_req,
                                    sh_u32 audio_ok,
                                    sh_u32 shutdown,
                                    shutter_actions_t *act) {
    shutter_zero_bytes(act, (sh_u32)sizeof(*act));

    if (shutdown != 0u || want_mode == SHUTTER_ROW_OFF || want_mode >= SHUTTER_MODE_COUNT) {
        if (fsm->cp_registered || fsm->uploaded_mode != 0u) {
            act->do_restore_stock = 1u;
        }
        fsm->active_mode   = SHUTTER_ROW_OFF;
        fsm->uploaded_mode = 0u;
        fsm->cp_registered = 0u;
        fsm->unmute_settle = 0u;
        fsm->last_audio_ok = audio_ok;

        if (!shutdown && preview_req) {
            if (audio_ok) act->do_preview_play = 1u;
            else          act->preview_muted   = 1u;
        }
        return;
    }

    fsm->active_mode = want_mode;

    if (!audio_ok) {
        if (fsm->cp_registered) {
            act->do_unregister_only = 1u;
            fsm->cp_registered = 0u;
        }
        fsm->unmute_settle = 0u;
        fsm->last_audio_ok = 0u;
        if (preview_req) {
            act->preview_muted = 1u;
        }
        return;
    }

    /* Camera unmuted (0 -> 1): wait 2 ticks (~200 ms) for Sony's audio signals handler to finish */
    if (fsm->last_audio_ok == 0u && fsm->uploaded_mode != 0u && !fsm->cp_registered && !preview_req) {
        fsm->last_audio_ok = 1u;
        fsm->unmute_settle = 2u;
        return;
    }
    fsm->last_audio_ok = 1u;

    if (fsm->unmute_settle > 0u && !preview_req) {
        fsm->unmute_settle--;
        if (fsm->unmute_settle > 0u) return;
    } else {
        fsm->unmute_settle = 0u;
    }

    if (fsm->uploaded_mode != want_mode || fsm->uploaded_gen != reload_gen) {
        act->do_upload_pcm    = 1u;
        act->target_mode      = want_mode;
        act->do_register_lpcm = 1u;
    } else if (!fsm->cp_registered) {
        act->do_register_lpcm = 1u;
    }

    if (preview_req) {
        act->do_preview_play = 1u;
    }
}

#endif /* SHUTTER_SOUND_CORE_H */
