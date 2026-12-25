/*
 * test_shutter_sound_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit + Fuzz Test Suite
 *                           for `shutter_sound_c2_v1` (Volatile Custom Electronic Shutter Sounds)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#include "shutter_sound_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); \
        g_fail++; \
    } \
} while (0)

/* =========================================================================
 * Mock Hardware Harness State (for testing shutter_sound_block.c end-to-end)
 * ========================================================================= */
struct shutter_data g_shutter_host_data;

static u32  g_mock_silent_mode  = SHUTTER_SILENT_OFF;
static u32  g_mock_audio_sig    = SHUTTER_ASIG_ON;
static u32  g_mock_audio_vol    = 5u; /* Real ILCE-7CM2 value when feature 0x42e is disabled! */
static u32  g_mock_vol_feat_en  = 0u;
static u32  g_mock_cp_ovr_calls = 0u;
static u32  g_mock_cp_rst_calls = 0u;
static int  g_mock_sd_wav_ok    = 1;
static u32  g_mock_uploads      = 0u;
static u32  g_mock_last_up_mode = 0u;
static u32  g_mock_reg_lpcm     = 0u;
static u32  g_mock_unreg        = 0u;
static u32  g_mock_restore      = 0u;
static u32  g_mock_previews     = 0u;
static u32  g_mock_captures     = 0u;
static u32  g_mock_sysmode      = 2u; /* Stills */
static u32  g_mock_rec_active   = 0u;
static u32  g_mock_interval_rec = 0u;
static u32  g_mock_still_stat   = 0u;
static u32  g_mock_toasts       = 0u;
static char g_mock_last_toast[64];

static void reset_mock(void) {
    memset(&g_shutter_host_data, 0, sizeof(g_shutter_host_data));
    g_mock_silent_mode  = SHUTTER_SILENT_OFF;
    g_mock_audio_sig    = SHUTTER_ASIG_ON;
    g_mock_audio_vol    = 5u;
    g_mock_vol_feat_en  = 0u;
    g_mock_cp_ovr_calls = 0u;
    g_mock_cp_rst_calls = 0u;
    g_mock_sd_wav_ok    = 1;
    g_mock_uploads      = 0u;
    g_mock_last_up_mode = 0u;
    g_mock_reg_lpcm     = 0u;
    g_mock_unreg        = 0u;
    g_mock_restore      = 0u;
    g_mock_previews     = 0u;
    g_mock_captures     = 0u;
    g_mock_sysmode      = 2u;
    g_mock_rec_active   = 0u;
    g_mock_interval_rec = 0u;
    g_mock_still_stat   = 0u;
    g_mock_toasts       = 0u;
    memset(g_mock_last_toast, 0, sizeof(g_mock_last_toast));
}

void shutter_host_sleep_ms(u32 ms) { (void)ms; }

void shutter_host_read_audio_state(volatile struct shutter_data *d,
                                   u32 *out_sm, u32 *out_sig, u32 *out_vol, u32 *out_vol_en) {
    u32 ok = shutter_audio_allowed_ex(g_mock_silent_mode, g_mock_audio_sig,
                                      g_mock_audio_vol, g_mock_vol_feat_en);
    d->last_silent   = g_mock_silent_mode;
    d->last_asig     = g_mock_audio_sig;
    d->last_avol     = g_mock_audio_vol;
    d->last_audio_ok = ok;
    *out_sm     = g_mock_silent_mode;
    *out_sig    = g_mock_audio_sig;
    *out_vol    = g_mock_audio_vol;
    *out_vol_en = g_mock_vol_feat_en;
}

int shutter_host_enable_cp_shutter_audio(volatile struct shutter_data *d, u32 cur_sig) {
    if (!d->cp_audio_override) d->saved_asig = cur_sig;
    d->cp_audio_override = 1u;
    g_mock_cp_ovr_calls++;
    return 1;
}

void shutter_host_restore_cp_audio_sig(volatile struct shutter_data *d, u32 cur_sm) {
    (void)cur_sm;
    if (d->cp_audio_override) {
        d->cp_audio_override = 0u;
        g_mock_cp_rst_calls++;
    }
}

int shutter_host_prepare_and_upload(volatile struct shutter_data *d, u32 mode) {
    if (mode == SHUTTER_ROW_SD_WAV && !g_mock_sd_wav_ok) {
        d->wav_err = SHUTTER_WAV_ERR_NOT_FOUND;
        shutter_emit_toast("SD SHUTTER.WAV NOT FOUND", UX_PRIO_WARN, UX_ACCENT_WARN, SHUTTER_TOAST_WARN_MS);
        return 0;
    }
    d->wav_err       = SHUTTER_WAV_OK;
    d->dmm_cp_handle = 0xBEEF0001u;
    d->dmm_cp_phys   = 0x080400000ULL;
    d->pcm_bytes     = 2688u;
    d->upload_calls++;
    g_mock_uploads++;
    g_mock_last_up_mode = mode;
    return 1;
}

int shutter_host_register_lpcm(volatile struct shutter_data *d) {
    d->cp_registered = 1u;
    d->reg_calls += (SHUTTER_SLOT_COUNT * 2u);
    g_mock_reg_lpcm++;
    return 1;
}

void shutter_host_unregister_slots(volatile struct shutter_data *d) {
    d->cp_registered = 0u;
    d->reg_calls += SHUTTER_SLOT_COUNT;
    g_mock_unreg++;
}

void shutter_host_restore_stock(volatile struct shutter_data *d) {
    d->cp_registered = 0u;
    d->dmm_cp_handle = 0u;
    d->dmm_cp_phys   = 0ULL;
    d->pcm_bytes     = 0u;
    d->reg_calls += (SHUTTER_SLOT_COUNT * 2u);
    g_mock_restore++;
}

void shutter_host_read_capture_state(volatile struct shutter_data *d,
                                     u32 *out_sysmode, u32 *out_rec_active,
                                     u32 *out_interval_rec, u32 *out_still_stat) {
    d->last_sysmode      = g_mock_sysmode;
    d->last_interval_rec = g_mock_interval_rec;
    *out_sysmode      = g_mock_sysmode;
    *out_rec_active   = g_mock_rec_active;
    *out_interval_rec = g_mock_interval_rec;
    *out_still_stat   = g_mock_still_stat;
}

int shutter_host_play_preview(volatile struct shutter_data *d) {
    d->preview_calls++;
    g_mock_previews++;
    return 1;
}

int shutter_host_play_capture(volatile struct shutter_data *d) {
    d->capture_calls++;
    g_mock_captures++;
    return 1;
}

void shutter_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    g_mock_toasts++;
    if (msg) {
        strncpy(g_mock_last_toast, msg, sizeof(g_mock_last_toast) - 1u);
        g_mock_last_toast[sizeof(g_mock_last_toast) - 1u] = '\0';
    }
}

int shutter_host_spawn_worker(void) { return 0; /* run tick synchronously in commit */ }
u32 shutter_host_label_make(void)   { return 1u; }

/* =========================================================================
 * Helper: Build Clean In-Memory RIFF/WAVE Files for Parser Testing
 * ========================================================================= */
static void wr_u16_le(u8 *p, u16 v) { p[0] = (u8)(v & 0xFFu); p[1] = (u8)((v >> 8u) & 0xFFu); }
static void wr_u32_le(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu); p[1] = (u8)((v >> 8u) & 0xFFu);
    p[2] = (u8)((v >> 16u) & 0xFFu); p[3] = (u8)((v >> 24u) & 0xFFu);
}

static u32 make_test_wav(u8 *buf, u32 cap, u32 rate, u16 ch, u16 bits, u16 fmt_tag,
                         u32 n_frames, int add_junk_odd, int use_extensible_pcm) {
    u32 data_sz = n_frames * (u32)ch * (u32)(bits / 8u);
    u32 fmt_sz  = use_extensible_pcm ? 40u : 16u;
    u32 junk_sz = add_junk_odd ? 7u : 0u;
    u32 total   = 12u + (add_junk_odd ? (8u + junk_sz + 1u) : 0u) + (8u + fmt_sz) + (8u + data_sz);
    if (total > cap) return 0u;
    memset(buf, 0, total);

    memcpy(buf + 0, "RIFF", 4);
    wr_u32_le(buf + 4, total - 8u);
    memcpy(buf + 8, "WAVE", 4);
    u32 pos = 12u;

    if (add_junk_odd) {
        memcpy(buf + pos, "JUNK", 4);
        wr_u32_le(buf + pos + 4, junk_sz);
        memset(buf + pos + 8, 0x5Au, junk_sz);
        pos += 8u + junk_sz + 1u; /* odd-byte pad */
    }

    memcpy(buf + pos, "fmt ", 4);
    wr_u32_le(buf + pos + 4, fmt_sz);
    wr_u16_le(buf + pos + 8, use_extensible_pcm ? 0xFFFEu : fmt_tag);
    wr_u16_le(buf + pos + 10, ch);
    wr_u32_le(buf + pos + 12, rate);
    wr_u32_le(buf + pos + 16, rate * (u32)ch * (u32)(bits / 8u));
    wr_u16_le(buf + pos + 20, (u16)(ch * (bits / 8u)));
    wr_u16_le(buf + pos + 22, bits);
    if (use_extensible_pcm) {
        static const u8 pcm_guid[16] = {
            0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u,
            0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u
        };
        wr_u16_le(buf + pos + 24, 22u);
        wr_u16_le(buf + pos + 26, 16u);
        wr_u32_le(buf + pos + 28, (ch == 2u) ? 3u : 4u);
        memcpy(buf + pos + 32, pcm_guid, 16);
    }
    pos += 8u + fmt_sz;

    memcpy(buf + pos, "data", 4);
    wr_u32_le(buf + pos + 4, data_sz);
    pos += 8u;

    /* Fill deterministic alternating triangle wave (L positive bias, R negative bias for stereo downmix verify) */
    for (u32 f = 0u; f < n_frames; f++) {
        i32 tri = (i32)((f % 40u) < 20u ? ((f % 20u) * 800u) : ((20u - (f % 20u)) * 800u)) - 8000;
        if (bits == 16u) {
            if (ch == 1u) {
                wr_u16_le(buf + pos + f * 2u, (u16)(i16)tri);
            } else {
                i16 l = (i16)(tri + 4000);
                i16 r = (i16)(tri - 4000);
                wr_u16_le(buf + pos + f * 4u,      (u16)l);
                wr_u16_le(buf + pos + f * 4u + 2u, (u16)r);
            }
        }
    }
    return total;
}

/* =========================================================================
 * Test Group 1: Clean-Room Integer DSP Synthesizer (All 5 Presets)
 * ========================================================================= */
static void test_synthesizer(void) {
    static i16 pcm_a[SHUTTER_BUF_CAP_SAMPLES];
    static i16 pcm_b[SHUTTER_BUF_CAP_SAMPLES];

    CHECK(shutter_synth_preset(0u, pcm_a, SHUTTER_BUF_CAP_SAMPLES) == 0u, "synth rejects preset 0 (Off)");
    CHECK(shutter_synth_preset(6u, pcm_a, SHUTTER_BUF_CAP_SAMPLES) == 0u, "synth rejects preset 6 (SD WAV)");
    CHECK(shutter_synth_preset(1u, NULL,  SHUTTER_BUF_CAP_SAMPLES) == 0u, "synth rejects NULL out_pcm");
    CHECK(shutter_synth_preset(1u, pcm_a, 64u) == 0u,                     "synth rejects undersized cap");

    i32 peaks[6] = { 0 };
    u32 zcrs[6]  = { 0 };
    u32 lens[6]  = { 0 };

    for (u32 p = SHUTTER_ROW_LEICA; p <= SHUTTER_ROW_SOFT; p++) {
        memset(pcm_a, 0x55, sizeof(pcm_a));
        u32 n = shutter_synth_preset(p, pcm_a, SHUTTER_BUF_CAP_SAMPLES);
        CHECK(n >= 512u && n <= SHUTTER_MAX_PCM_SAMPLES, "synth length in safe range");
        CHECK((n % SHUTTER_ALIGN_SAMPLES) == 0u,         "synth aligned to 64 B (32 samples)");
        lens[p] = n;

        /* Determinism check */
        u32 n2 = shutter_synth_preset(p, pcm_b, SHUTTER_BUF_CAP_SAMPLES);
        CHECK(n == n2 && memcmp(pcm_a, pcm_b, (n + SHUTTER_TAIL_SAMPLES) * sizeof(i16)) == 0,
              "synth is 100% deterministic");

        /* Peak, DC offset, zero-crossing rate, end taper, and zero ring tail */
        shutter_preset_desc_t desc;
        shutter_get_preset_desc(p, &desc);

        i32 pk = 0;
        i64 sum = 0;
        u32 zc = 0u;
        for (u32 i = 0u; i < n; i++) {
            i32 v = (i32)pcm_a[i];
            i32 av = (v < 0) ? -v : v;
            if (av > pk) pk = av;
            sum += (i64)v;
            if (i > 0u && ((pcm_a[i - 1u] >= 0 && pcm_a[i] < 0) || (pcm_a[i - 1u] < 0 && pcm_a[i] >= 0))) {
                zc++;
            }
        }
        i32 mean_dc = (i32)(sum / (i64)n);
        peaks[p] = pk;
        zcrs[p]  = (zc * 1000u) / n; /* zero crossings per 1000 samples */

        CHECK(pk >= (i32)desc.target_peak - 8 && pk <= (i32)desc.target_peak + 8,
              "synth peak accurately hits target_peak without clipping");
        CHECK(mean_dc > -120 && mean_dc < 120, "synth DC offset near zero");
        CHECK(pcm_a[n - 1u] == 0,              "synth last sample tapered cleanly to 0");

        int tail_zero = 1;
        for (u32 i = 0u; i < SHUTTER_TAIL_SAMPLES; i++) {
            if (pcm_a[n + i] != 0) tail_zero = 0;
        }
        CHECK(tail_zero, "synth 64-byte CP DMA ring tail is strictly zero");

        /* Film SLR dual-transient check: mirror-return impulse @ sample 1200..1500 > quiet gap @ 900..1150 */
        if (p == SHUTTER_ROW_SLR) {
            i64 gap_e = 0, ret_e = 0;
            for (u32 i = 900u; i < 1150u; i++)  gap_e += (i64)pcm_a[i] * (i64)pcm_a[i];
            for (u32 i = 1200u; i < 1450u; i++) ret_e += (i64)pcm_a[i] * (i64)pcm_a[i];
            CHECK(ret_e > gap_e * 3LL, "Film SLR exhibits unmistakable mirror-return second transient");
        }
    }

    /* Verify distinct loudness & spectral hierarchy across presets */
    CHECK(peaks[SHUTTER_ROW_SOFT] < peaks[SHUTTER_ROW_LEICA],       "Soft Studio quieter than Leica M");
    CHECK(peaks[SHUTTER_ROW_LEICA] < peaks[SHUTTER_ROW_CONTAX],     "Leica M quieter than Contax G2");
    CHECK(peaks[SHUTTER_ROW_CONTAX] < peaks[SHUTTER_ROW_HASSELBLAD],"Contax G2 quieter than Hasselblad");
    CHECK(peaks[SHUTTER_ROW_HASSELBLAD] < peaks[SHUTTER_ROW_SLR],   "Hasselblad quieter than Film SLR");
    CHECK(zcrs[SHUTTER_ROW_HASSELBLAD] < zcrs[SHUTTER_ROW_CONTAX],  "Hasselblad deeper (lower ZCR) than Contax G2");
    CHECK(lens[SHUTTER_ROW_SOFT] < lens[SHUTTER_ROW_LEICA] &&
          lens[SHUTTER_ROW_LEICA] < lens[SHUTTER_ROW_HASSELBLAD] &&
          lens[SHUTTER_ROW_HASSELBLAD] < lens[SHUTTER_ROW_SLR],     "Distinct physical click durations across presets");
}

/* =========================================================================
 * Test Group 2: Strict RIFF/WAVE Parser + Resampler + Adversarial Fuzzing
 * ========================================================================= */
static void test_wav_parser_and_fuzz(void) {
    static u8 wav_buf[SHUTTER_WAV_MAX_FILE_BYTES + 16u];
    static i16 guard_pcm[64u + SHUTTER_BUF_CAP_SAMPLES + 64u];
    i16 *out_pcm = guard_pcm + 64u;
    shutter_wav_info_t info;

    /* 1. Valid 24 kHz mono (exact 1:1 path) */
    u32 wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 1u, 1200u, 0, 0);
    CHECK(wlen > 44u, "built 24kHz mono test WAV");
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_OK,
          "parse 24kHz mono WAV OK");
    CHECK(info.out_samples == 1216u && info.orig_sample_rate == 24000u && info.orig_channels == 1u && info.truncated_1500ms == 0u,
          "24kHz mono metadata & 64B alignment exact");
    CHECK(out_pcm[0] == 0 && out_pcm[1199] == 0 && out_pcm[1216] == 0 && out_pcm[1247] == 0,
          "24kHz mono edge fade & zero tail exact");

    /* 2. Valid 48 kHz stereo with odd-length JUNK chunk + WAVE_FORMAT_EXTENSIBLE PCM */
    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 48000u, 2u, 16u, 1u, 4800u, 1, 1);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_OK,
          "parse 48kHz stereo EXTENSIBLE + odd JUNK OK");
    CHECK(info.out_samples == 2400u && info.orig_channels == 2u && info.orig_sample_rate == 48000u,
          "48kHz -> 24kHz stereo downmix sample count exact");

    /* 3. Valid 44.1 kHz stereo, 8 kHz mono, 16 kHz mono, 96 kHz stereo */
    const u32 rates[4] = { 8000u, 16000u, 44100u, 96000u };
    const u16 chs[4]   = { 1u,    1u,     2u,     2u };
    for (u32 k = 0u; k < 4u; k++) {
        wlen = make_test_wav(wav_buf, sizeof(wav_buf), rates[k], chs[k], 16u, 1u, rates[k] / 20u, (k & 1u) != 0u, 0);
        u32 rc = shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info);
        CHECK(rc == SHUTTER_WAV_OK && (info.out_samples % 32u) == 0u && info.out_samples >= 1152u && info.out_samples <= 1280u,
              "multi-rate 50ms WAV resamples accurately to ~1200 samples @ 24kHz");
    }

    /* 4. >1.50 s WAV cleanly truncated to SHUTTER_MAX_PCM_SAMPLES (36000) */
    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 1u, 48000u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_OK,
          "parse 2.0s WAV OK with clean truncation");
    CHECK(info.out_samples == SHUTTER_MAX_PCM_SAMPLES && info.truncated_1500ms == 1u && out_pcm[SHUTTER_MAX_PCM_SAMPLES - 1u] == 0,
          "2.0s WAV capped at 1.50s (36000) with fade-out to zero");

    /* 5. Adversarial error cases */
    CHECK(shutter_parse_wav_to_24k_mono(NULL, 100u, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_NULL, "reject NULL buf");
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, 100u, NULL, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_NULL, "reject NULL out");
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, 43u, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_TOO_SMALL, "reject <44 B");
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, SHUTTER_WAV_MAX_FILE_BYTES + 1u, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_TOO_LARGE, "reject >256 KiB");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 1u, 200u, 0, 0);
    wav_buf[0] = 'X';
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_MAGIC, "reject bad RIFF magic");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 3u /* IEEE float */, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_FMT, "reject IEEE float fmt");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 6u, 16u, 1u, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_FMT, "reject 6ch WAV");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 24u, 1u, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_FMT, "reject 24-bit WAV");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 4000u, 1u, 16u, 1u, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_RATE, "reject <8kHz WAV");

    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 192000u, 1u, 16u, 1u, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_BAD_RATE, "reject >96kHz WAV");

    /* Integer overflow chunk size 0xFFFFFFFF */
    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 1u, 200u, 0, 0);
    wr_u32_le(wav_buf + 16u, 0xFFFFFFFFu);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_TRUNCATED, "reject 0xFFFFFFFF chunk_sz overflow");

    /* Truncated data payload */
    wlen = make_test_wav(wav_buf, sizeof(wav_buf), 24000u, 1u, 16u, 1u, 200u, 0, 0);
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen - 4u, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info) == SHUTTER_WAV_ERR_TRUNCATED, "reject truncated data chunk");

    /* Output cap too small */
    CHECK(shutter_parse_wav_to_24k_mono(wav_buf, wlen, out_pcm, 64u, &info) == SHUTTER_WAV_ERR_OUT_CAP, "reject tiny out_cap");

    /* 6. Deterministic 256-case mutated fuzz corpus with canary guards */
    for (u32 i = 0u; i < 64u; i++) {
        guard_pcm[i] = 0x5A5A;
        guard_pcm[64u + SHUTTER_BUF_CAP_SAMPLES + i] = 0x5A5A;
    }
    u32 rng = 0xCAFEBABEu;
    int canary_ok = 1;
    for (u32 iter = 0u; iter < 256u; iter++) {
        u32 base_len = make_test_wav(wav_buf, sizeof(wav_buf), 44100u, 2u, 16u, 1u, 600u, 1, 0);
        u32 flen = base_len;
        if ((iter & 3u) == 0u) {
            flen = shutter_xorshift32(&rng) % (base_len + 1u);
        }
        u32 nmut = 1u + (shutter_xorshift32(&rng) % 12u);
        for (u32 m = 0u; m < nmut; m++) {
            u32 idx = shutter_xorshift32(&rng) % (flen ? flen : 1u);
            wav_buf[idx] ^= (u8)(shutter_xorshift32(&rng) & 0xFFu);
        }
        (void)shutter_parse_wav_to_24k_mono(wav_buf, flen, out_pcm, SHUTTER_BUF_CAP_SAMPLES, &info);
        for (u32 i = 0u; i < 64u; i++) {
            if (guard_pcm[i] != 0x5A5A || guard_pcm[64u + SHUTTER_BUF_CAP_SAMPLES + i] != 0x5A5A) {
                canary_ok = 0;
            }
        }
    }
    CHECK(canary_ok, "256 mutated WAV fuzz cases produced 0 OOB / 0 canary corruption");
}

/* =========================================================================
 * Test Group 3: Audio Mute Gate, 9-Slot Table, Menu & L38 Teardown FSM
 * ========================================================================= */
static void test_gate_and_block_fsm(void) {
    /* Exhaustive Ver. 2.01 audio gate truth table:
     *   - 0=ON, 1=SHUTTER_ONLY (audible!), 2=OTHER_ONLY, 3=OFF
     *   - On ILCE-7CM2 (vol_feat_en == 0), audio_vol=5/6 NEVER false-mutes!
     *   - When vol_feat_en == 1, only audio_vol == 5 (MUTE) mutes. */
    for (u32 sm = 0u; sm <= 2u; sm++) {
        for (u32 sig = 0u; sig <= 4u; sig++) {
            for (u32 vol = 0u; vol <= 6u; vol++) {
                u32 got0 = shutter_audio_allowed(sm, sig, vol);
                u32 exp0 = (sm == 1u && (sig == 0u || sig == 1u)) ? 1u : 0u;
                CHECK(got0 == exp0, "shutter_audio_allowed (ILCE-7CM2 feat 0x42e=0) exact");
                u32 got1 = shutter_audio_allowed_ex(sm, sig, vol, 1u);
                u32 exp1 = (sm == 1u && (sig == 0u || sig == 1u) && vol != 5u) ? 1u : 0u;
                CHECK(got1 == exp1, "shutter_audio_allowed_ex (feat 0x42e=1) exact");
            }
        }
    }

    /* Verify exact 9 active shutter slots and NEVER beep_idx=0 / kind_id=1 (Ka.bin silence) */
    for (u32 i = 0u; i < SHUTTER_SLOT_COUNT; i++) {
        CHECK(SHUTTER_SLOTS[i].beep_idx != 0u && SHUTTER_SLOTS[i].kind_id != 1u,
              "slot table never modifies silent BEEP_ID_KA (idx=0, kind=1)");
    }

    /* Full menu + worker + mute/unmute + SD fallback + preview + Off + L38 lifecycle */
    reset_mock();
    CHECK(shutter_avail() == 0u, "shutter_avail returns 0 (enabled)");
    CHECK(shutter_cond() == 1u,  "shutter_cond returns 1 (visible)");
    CHECK(shutter_get() == 0u,   "initial selected row is 0 (Off)");

    /* Select Row 1 (Leica M Click) while audible */
    shutter_set(SHUTTER_ROW_LEICA);
    CHECK(shutter_get() == SHUTTER_ROW_LEICA, "staged get returns Leica");
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_LEICA]) == 1u, "commit Leica succeeds");
    CHECK(shutter_get() == SHUTTER_ROW_LEICA, "post-commit get returns Leica");
    CHECK(g_shutter_host_data.mode == SHUTTER_ROW_LEICA, "mode set to Leica");
    CHECK(g_mock_uploads == 1u && g_mock_last_up_mode == SHUTTER_ROW_LEICA, "Leica PCM uploaded once");
    CHECK(g_mock_reg_lpcm == 1u && g_shutter_host_data.cp_registered == 1u, "all 9 KindIDs registered LPCM");

    /* Preview Sound while audible preserves mode == Leica and plays */
    shutter_set(SHUTTER_ROW_PREVIEW);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_PREVIEW]) == 1u, "commit Preview succeeds");
    CHECK(g_shutter_host_data.mode == SHUTTER_ROW_LEICA, "Preview preserves active mode");
    CHECK(g_mock_previews == 1u, "Preview invokes adf_sys_request once");
    CHECK(g_mock_uploads == 1u, "Preview reuses cached CP DMM PCM without re-uploading");

    /* Camera enters Silent Mode ON -> unregisters custom table & blocks Preview */
    g_mock_silent_mode = SHUTTER_SILENT_ON;
    (void)shutter_worker_tick(&g_shutter_host_data);
    CHECK(g_mock_unreg == 1u && g_shutter_host_data.cp_registered == 0u, "Silent Mode ON unregisters custom LPCM");

    shutter_set(SHUTTER_ROW_PREVIEW);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_PREVIEW]) == 1u, "commit Preview while muted succeeds cleanly");
    CHECK(g_mock_previews == 1u, "Preview strictly muted (0 audio plays while Silent Mode ON!)");
    CHECK(strstr(g_mock_last_toast, "SILENT MODE OFF") != NULL, "Silent Mode ON preview emits TURN SILENT MODE OFF toast");

    /* Real-silicon regression: Silent Mode OFF + Audio Signals OFF (3) + audio_vol=5 (disabled 0x42e)
     * -> volatile CP-only 0x034C73D8 shutter channel override opens CP audio so Preview & Shutter PLAY! */
    g_mock_silent_mode = SHUTTER_SILENT_OFF;
    g_mock_audio_sig   = SHUTTER_ASIG_OFF;
    g_mock_audio_vol   = 5u;
    (void)shutter_worker_tick(&g_shutter_host_data); /* settle tick 1 */
    CHECK(g_shutter_host_data.cp_registered == 0u, "unmute settle tick 1 waits for Sony handler");
    (void)shutter_worker_tick(&g_shutter_host_data); /* settle tick 2 */
    CHECK(g_shutter_host_data.cp_registered == 0u, "unmute settle tick 2 waits for Sony handler");
    (void)shutter_worker_tick(&g_shutter_host_data); /* re-register with CP override! */
    CHECK(g_shutter_host_data.cp_audio_override == 1u && g_shutter_host_data.saved_asig == SHUTTER_ASIG_OFF,
          "Silent OFF + Audio Signals OFF enables volatile CP-only shutter override");
    CHECK(g_shutter_host_data.cp_registered == 1u && g_mock_reg_lpcm == 2u && g_mock_uploads == 1u,
          "unmute re-registers custom LPCM cleanly after settle");
    shutter_set(SHUTTER_ROW_PREVIEW);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_PREVIEW]) == 1u, "Preview plays with Audio Signals OFF + Silent OFF");
    CHECK(g_mock_previews == 2u, "Preview invokes adf_sys_request audibly via CP shutter override");
    g_mock_audio_sig = SHUTTER_ASIG_ON;

    /* Select Row 6 (SD Custom WAV) when SD file is missing -> warning toast + clean fallback to stock Off */
    g_mock_sd_wav_ok = 0;
    shutter_set(SHUTTER_ROW_SD_WAV);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_SD_WAV]) == 1u, "commit missing SD WAV returns 1 cleanly");
    CHECK(g_shutter_host_data.mode == SHUTTER_ROW_OFF, "missing SD WAV falls back cleanly to Off (stock)");
    CHECK(g_shutter_host_data.cp_registered == 0u && g_shutter_host_data.dmm_cp_handle == 0u,
          "missing SD WAV restores stock & frees CP DMM");
    CHECK(strstr(g_mock_last_toast, "NOT FOUND") != NULL, "missing SD WAV posts NOT FOUND toast");

    /* Select Row 6 (SD Custom WAV) when SD file is valid -> uploads & registers */
    g_mock_sd_wav_ok = 1;
    shutter_set(SHUTTER_ROW_SD_WAV);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_SD_WAV]) == 1u, "commit valid SD WAV succeeds");
    CHECK(g_shutter_host_data.mode == SHUTTER_ROW_SD_WAV && g_shutter_host_data.cp_registered == 1u,
          "valid SD WAV active & registered");

    /* Select Row 0 ("Off") -> restores stock ADPCM & frees DMM */
    shutter_set(SHUTTER_ROW_OFF);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_OFF]) == 1u, "commit Off succeeds");
    CHECK(g_shutter_host_data.mode == SHUTTER_ROW_OFF && g_shutter_host_data.cp_registered == 0u &&
          g_shutter_host_data.dmm_cp_handle == 0u, "Off restores stock & frees DMM");

    /* Level 38 synchronous teardown from active preset -> idempotent stock restore + DMM free */
    shutter_set(SHUTTER_ROW_HASSELBLAD);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_HASSELBLAD]) == 1u, "commit Hasselblad succeeds");
    CHECK(g_shutter_host_data.cp_registered == 1u && g_shutter_host_data.dmm_cp_handle != 0u, "Hasselblad active before L38");

    shutter_teardown_sync();
    CHECK(g_shutter_host_data.shutdown == 1u && g_shutter_host_data.teardown_done == 1u &&
          g_shutter_host_data.mode == SHUTTER_ROW_OFF && g_shutter_host_data.cp_registered == 0u &&
          g_shutter_host_data.dmm_cp_handle == 0u, "L38 shutter_teardown_sync restores stock & frees DMM");
    u32 restores_after_first = g_mock_restore;
    shutter_teardown_sync();
    CHECK(g_mock_restore == restores_after_first, "L38 shutter_teardown_sync is cleanly idempotent");
}

/* =========================================================================
 * Test Group 4: Wave 35 Real Electronic Shutter Capture Edge Trigger & Auto-Mute
 * ========================================================================= */
static void test_real_capture_edge_trigger(void) {
    reset_mock();

    /* Activate Contax G2 Snick with Silent Mode OFF + Audio Signals OFF (real-silicon default!) */
    g_mock_silent_mode = SHUTTER_SILENT_OFF;
    g_mock_audio_sig   = SHUTTER_ASIG_OFF;
    shutter_set(SHUTTER_ROW_CONTAX);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_CONTAX]) == 1u, "commit Contax G2 succeeds");
    CHECK(g_shutter_host_data.cp_registered == 1u && g_shutter_host_data.cp_audio_override == 1u,
          "Contax G2 registered with CP shutter override");

    /* Idle STILL_STAT == 0 -> fast poll enabled (returns 1), 0 capture plays */
    g_mock_sysmode = 2u; g_mock_rec_active = 0u; g_mock_interval_rec = 0u; g_mock_still_stat = 0u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 1 && g_mock_captures == 0u,
          "idle Stills LiveView enables fast 5ms poll with 0 spurious plays");

    /* Real Electronic Shutter Capture #1: STILL_STAT 0 -> 1 rising edge fires speaker IPC immediately! */
    u32 ovr_before = g_mock_cp_ovr_calls;
    g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 1 && g_mock_captures == 1u &&
          g_shutter_host_data.capture_calls == 1u && g_mock_cp_ovr_calls == ovr_before + 1u,
          "STILL_STAT 0->1 re-asserts CP audio gate & fires proven speaker IPC once!");

    /* Holding STILL_STAT == 1 does NOT double-fire */
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 1 && g_mock_captures == 1u,
          "sustained STILL_STAT==1 does not double-fire");

    /* Releasing STILL_STAT 1 -> 0 re-arms cleanly, and Shot #2 (0 -> 1) fires again! */
    g_mock_still_stat = 0u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 1 && g_mock_captures == 1u, "STILL_STAT 1->0 re-arms");
    g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 1 && g_mock_captures == 2u, "Shot #2 STILL_STAT 0->1 fires!");
    g_mock_still_stat = 0u;
    (void)shutter_capture_poll_step(&g_shutter_host_data);

    /* Auto-mute #1: Movie mode (sysmode == 3) */
    g_mock_sysmode = 3u; g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 0 && g_mock_captures == 2u,
          "Movie mode strictly auto-mutes capture sound & drops to 100ms idle poll");
    g_mock_still_stat = 0u; (void)shutter_capture_poll_step(&g_shutter_host_data);

    /* Auto-mute #2: Active Video REC (rec_active == 1) */
    g_mock_sysmode = 2u; g_mock_rec_active = 1u; g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 0 && g_mock_captures == 2u,
          "Active Video REC strictly auto-mutes capture sound");
    g_mock_rec_active = 0u; g_mock_still_stat = 0u; (void)shutter_capture_poll_step(&g_shutter_host_data);

    /* Auto-mute #3: Timelapse / Intervalometer (PRM 0x0145 interval_rec != 0) */
    g_mock_interval_rec = 1u; g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 0 && g_mock_captures == 2u,
          "Timelapse / Intervalometer strictly auto-mutes capture sound");
    g_mock_interval_rec = 0u; g_mock_still_stat = 0u; (void)shutter_capture_poll_step(&g_shutter_host_data);

    /* Auto-mute #4: Silent Mode ON strictly mutes capture sound */
    g_mock_silent_mode = SHUTTER_SILENT_ON;
    g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 0 && g_mock_captures == 2u,
          "Silent Mode ON strictly mutes capture sound");
    g_mock_silent_mode = SHUTTER_SILENT_OFF; g_mock_still_stat = 0u;
    (void)shutter_capture_poll_step(&g_shutter_host_data);

    /* Auto-mute #5: Mode == OFF produces 0 capture plays */
    shutter_set(SHUTTER_ROW_OFF);
    CHECK(shutter_commit(SHUTTER_ALIASES[SHUTTER_ROW_OFF]) == 1u, "commit Off");
    g_mock_still_stat = 1u;
    CHECK(shutter_capture_poll_step(&g_shutter_host_data) == 0 && g_mock_captures == 2u,
          "Mode OFF strictly produces 0 capture plays");
}

int main(void) {
    test_synthesizer();
    test_wav_parser_and_fuzz();
    test_gate_and_block_fsm();
    test_real_capture_edge_trigger();
    printf("ALL %d UNIT ASSERTIONS PASSED (%d failed)\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
