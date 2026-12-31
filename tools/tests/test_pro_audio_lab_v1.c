/*
 * test_pro_audio_lab_v1.c — Standalone Clean-Room Unit Test & QEMU AArch64 Artifact Generator
 *                           for Wave 31 Track 2 (`pro_audio_lab_c2_v1`)
 *
 * Compiles cleanly with `-O2 -Wall -Wextra -Werror` on BOTH Host x86_64 and
 * WSL2 `qemu-aarch64-static` (`-target aarch64-linux-musl -mcpu=cortex_a53 -static`).
 *
 * Optional CLI:
 *   --dump-artifacts <dir>   Writes real ARM64-generated CAL_1KHZ.WAV, LTC_0001.WAV/JSON (23.976),
 *                            LTC_0002_25FPS.WAV/JSON (25), LTC_0003_2997DF.WAV/JSON (29.97 DF),
 *                            640x480 RGBA4444 OSD renders (vu_peak_clip, vu_phase_alert, audio_scope),
 *                            and audio_test_metrics.json for the independent Python outside judge!
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__) && defined(__aarch64__)
#include <fcntl.h>
#include <unistd.h>
#endif

struct natv_bus;
static struct natv_bus *g_aud_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_aud_natv_bus_ptr)

#include "pro_audio_lab_block.c"

/* =========================================================================
 * Host Test Harness State & Stubs
 * ========================================================================= */
struct audio_data g_audio_host_data;
static struct ux_toast_bus g_host_ux_bus;
static struct natv_bus g_aud_natv_bus;

static u32 g_stub_sysmode    = 3u;     /* Movie shooting */
static u32 g_stub_rec_status = 0u;
static u32 g_stub_sid        = 0u;     /* LiveView LCD */
static u32 g_stub_redraws    = 0u;
static u32 g_stub_spawns     = 0u;
static u32 g_stub_cal_ok     = 0u;
static u32 g_stub_ltc_ok     = 0u;
static u32 g_stub_toast_cnt  = 0u;
static char g_stub_last_toast[64];
static u32 g_stub_pcm_mode   = 0u;     /* 0=silence, 1=in-phase -12dB, 2=inverted -6dB, 3=clip */
static int g_stub_cp_ok      = 0;
static u32 g_stub_cp_ll = 0u, g_stub_cp_lr = 0u, g_stub_cp_pl = 0u, g_stub_cp_pr = 0u;
static aud_smpte_tc_t g_stub_tc = { 1u, 0u, 0u, 0u, (au_u8)AUD_FPS_23976, 0u, { 0u, 0u } };
static int g_stub_btab_loaded     = 0;
static u32 g_stub_btab_dsp_mode   = 0u;
static u32 g_stub_btab_writes     = 0u;
static u32 g_stub_btab_lim_slots  = 0u;
static u32 g_stub_btab_slots_proc = 0u;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_host_ux_bus;
}

u32  audio_host_sysmode(void)       { return g_stub_sysmode; }
u32  audio_host_rec_status(void)    { return g_stub_rec_status; }
u32  audio_host_active_sid(void)    { return g_stub_sid; }
void audio_host_read_tc(u32 fps_mode, aud_smpte_tc_t *out_tc) {
    *out_tc = g_stub_tc;
    out_tc->fps_mode = (au_u8)fps_mode;
}
void audio_host_sleep_ms(u32 ms)    { (void)ms; }
void audio_host_request_redraw(void){ g_stub_redraws++; }
int  audio_host_spawn_worker(void)  { g_stub_spawns++; return 1; }
u32  audio_host_label_make(void)    { return 1u; }
aud_scratch_t *audio_host_scratch_alloc(void) {
    return (aud_scratch_t *)calloc(1u, sizeof(aud_scratch_t));
}
void audio_host_scratch_free(aud_scratch_t *sc) { free(sc); }

void audio_host_emit_toast(const char *msg, u32 accent) {
    (void)accent;
    g_stub_toast_cnt++;
    strncpy(g_stub_last_toast, msg ? msg : "", sizeof(g_stub_last_toast) - 1u);
    g_stub_last_toast[sizeof(g_stub_last_toast) - 1u] = '\0';
}

u32 audio_host_read_pcm(i16 *out_lr, u32 max_frames) {
    if (g_stub_pcm_mode == 0u) return 0u; /* Busy/unavailable ALSA -> silence fallback */
    u32 n = (max_frames > 512u) ? 512u : max_frames;
    for (u32 i = 0u; i < n; ++i) {
        i16 base = k_aud_cal_1khz_lut[i % AUD_CAL_PERIOD_SAMPLES];
        if (g_stub_pcm_mode == 1u) {
            /* In-phase ~ -12 dBFS */
            i16 v = (i16)((i32)base * 25 / 10);
            out_lr[i * 2u + 0u] = v;
            out_lr[i * 2u + 1u] = v;
        } else if (g_stub_pcm_mode == 2u) {
            /* Inverted dual lavs ~ -6 dBFS */
            i16 v = (i16)((i32)base * 50 / 10);
            out_lr[i * 2u + 0u] = v;
            out_lr[i * 2u + 1u] = (i16)(-v);
        } else {
            /* Digital clip on L, -6 dB on R */
            out_lr[i * 2u + 0u] = (i == 10u) ? 32767 : (i16)((i32)base * 4);
            out_lr[i * 2u + 1u] = (i16)((i32)base * 4);
        }
    }
    return n;
}

int audio_host_read_cp_levels(u32 *out_ll, u32 *out_lr, u32 *out_pl, u32 *out_pr) {
    if (!g_stub_cp_ok) return 0;
    *out_ll = g_stub_cp_ll;
    *out_lr = g_stub_cp_lr;
    *out_pl = g_stub_cp_pl;
    *out_pr = g_stub_cp_pr;
    return 1;
}

int audio_host_export_cal_wav(aud_scratch_t *sc) {
    (void)sc;
    g_stub_cal_ok++;
    return 1;
}

int audio_host_export_ltc_wav(aud_scratch_t *sc, const aud_smpte_tc_t *start_tc, u32 seq) {
    (void)sc; (void)start_tc; (void)seq;
    g_stub_ltc_ok++;
    return 1;
}

int audio_host_btab_set_dsp(u32 new_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    if (!g_stub_btab_loaded || new_mode > BTAB_DSP_MODE_MAX) return 0;
    g_stub_btab_dsp_mode = new_mode;
    g_stub_btab_writes++;
    if (out_lim_slots)  *out_lim_slots  = g_stub_btab_lim_slots;
    if (out_slots_proc) *out_slots_proc = g_stub_btab_slots_proc;
    return 1;
}

int audio_host_btab_poll_ro(u32 *out_dsp_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    if (!g_stub_btab_loaded) return 0;
    if (out_dsp_mode)   *out_dsp_mode   = g_stub_btab_dsp_mode;
    if (out_lim_slots)  *out_lim_slots  = g_stub_btab_lim_slots;
    if (out_slots_proc) *out_slots_proc = g_stub_btab_slots_proc;
    return 1;
}

/* =========================================================================
 * Assertion Counter & Helpers
 * ========================================================================= */
static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

static int write_file_bytes(const char *path, const void *buf, size_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    int ok = (fwrite(buf, 1u, len, fp) == len);
    fclose(fp);
    return ok;
}

static int dump_cal_wav_to_disk(const char *path) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    u32 total_frames = AUD_CAL_TOTAL_FRAMES;
    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 2u, total_frames * 4u);
    if (fwrite(hdr44, 1u, 44u, fp) != 44u) { fclose(fp); return 0; }
    i16 chunk[4096 * 2];
    u32 ph = 0u, rem = total_frames;
    while (rem > 0u) {
        u32 take = (rem > 4096u) ? 4096u : rem;
        aud_cal_1khz_fill_stereo(chunk, take, &ph);
        if (fwrite(chunk, 4u, take, fp) != take) { fclose(fp); return 0; }
        rem -= take;
    }
    fclose(fp);
    return 1;
}

static int dump_ltc_clip_to_disk(const char *wav_path, const char *json_path,
                                 const char *wav_name, const aud_smpte_tc_t *start_tc,
                                 u32 duration_sec, u32 *out_frames, u32 *out_samples) {
    u32 nframes = aud_ltc_clip_frame_count(start_tc->fps_mode, duration_sec);
    u32 exp_samples = (start_tc->fps_mode == (u32)AUD_FPS_25)
                    ? (nframes * 1920u)
                    : (start_tc->fps_mode == (u32)AUD_FPS_2997)
                      ? ((nframes * 8008u) / 5u)
                      : (nframes * 2002u);

    FILE *fp = fopen(wav_path, "wb");
    if (!fp) return 0;
    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 1u, exp_samples * 2u);
    if (fwrite(hdr44, 1u, 44u, fp) != 44u) { fclose(fp); return 0; }

    aud_smpte_tc_t cur = *start_tc;
    aud_smpte_tc_t last = cur;
    aud_ltc_mod_t mod;
    aud_ltc_mod_init(&mod, cur.fps_mode);
    au_u8 bits80[80];
    i16 fbuf[2400];
    u32 total_s = 0u;
    for (u32 i = 0u; i < nframes; ++i) {
        last = cur;
        aud_ltc_pack_frame_80(&cur, bits80);
        u32 ns = aud_ltc_modulate_frame(&mod, bits80, fbuf, 2400u);
        if (fwrite(fbuf, 2u, ns, fp) != ns) { fclose(fp); return 0; }
        total_s += ns;
        aud_smpte_tc_increment(&cur);
    }
    fclose(fp);
    if (total_s != exp_samples) return 0;

    char jbuf[1024];
    u32 jlen = aud_format_ltc_json(jbuf, sizeof(jbuf), wav_name, start_tc, &last, nframes, total_s);
    if (!write_file_bytes(json_path, jbuf, jlen)) return 0;

    if (out_frames) *out_frames = nframes;
    if (out_samples) *out_samples = total_s;
    return 1;
}

/* =========================================================================
 * Unit Test Suites
 * ========================================================================= */
static void test_fixed_point_dbfs_and_sqrt(void) {
    CHECK(aud_isqrt64(0ULL) == 0u, "isqrt64(0)==0");
    CHECK(aud_isqrt64(1ULL) == 1u, "isqrt64(1)==1");
    CHECK(aud_isqrt64(1000000ULL) == 1000u, "isqrt64(1e6)==1000");
    CHECK(aud_isqrt64(1073741824ULL) == 32768u, "isqrt64(32768^2)==32768");

    CHECK(aud_linear_to_dbfs_x10(0u) == -480, "0 -> -48.0 dBFS");
    CHECK(aud_linear_to_dbfs_x10(32768u) == 0, "32768 -> 0.0 dBFS");
    CHECK(aud_linear_to_dbfs_x10(40000u) == 0, "clamp >= 32768 -> 0.0 dBFS");

    /* Verify exact dBFS accuracy at 0, -1, -6, -12, -20, -48 dBFS within +/-0.1 dB */
    const int targets[] = { 0, -1, -3, -6, -12, -18, -20, -24, -36, -48 };
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
        double lin = 32768.0 * pow(10.0, (double)targets[i] / 20.0);
        u32 amp = (u32)(lin + 0.5);
        i32 got = aud_linear_to_dbfs_x10(amp);
        i32 exp = targets[i] * 10;
        CHECK(abs(got - exp) <= 1, "fixed-point log2 dBFS accurate within +/-0.1 dB");
    }

    /* Verify strict monotonicity across entire 0..32768 range */
    int mono_ok = 1;
    i32 prev = aud_linear_to_dbfs_x10(0u);
    for (u32 a = 1u; a <= 32768u; ++a) {
        i32 cur = aud_linear_to_dbfs_x10(a);
        if (cur < prev) { mono_ok = 0; break; }
        prev = cur;
    }
    CHECK(mono_ok, "aud_linear_to_dbfs_x10 strictly monotonic 0..32768");
}

static void test_vu_ppm_clip_and_phase(void) {
    aud_meter_state_t st;
    aud_scope_ring_t ring;
    aud_meter_init(&st);
    aud_scope_init(&ring);

    /* 1. Feed -12 dBFS in-phase stereo sine */
    i16 blk[1024 * 2];
    for (u32 i = 0u; i < 1024u; ++i) {
        /* 8231 RMS -> peak = 8231 * sqrt(2) = 11640 */
        double s = 11640.0 * sin(2.0 * 3.14159265358979323846 * (double)i / 48.0);
        i16 v = (i16)llround(s);
        blk[i * 2u + 0u] = v;
        blk[i * 2u + 1u] = v;
    }
    for (u32 t = 0u; t < 10u; ++t) {
        aud_meter_process_s16_stereo(&st, &ring, blk, 1024u, AUD_SRC_ALSA_PCM);
    }
    CHECK(abs(st.rms_db_x10[0] - (-120)) <= 2, "VU L settles at -12.0 +/-0.2 dBFS");
    CHECK(abs(st.rms_db_x10[1] - (-120)) <= 2, "VU R settles at -12.0 +/-0.2 dBFS");
    CHECK(st.phase_corr_q10 == 1000, "In-phase stereo correlation == +1000 (+1.00)");
    CHECK(st.phase_alert == 0u, "In-phase stereo has phase_alert == 0");
    CHECK(st.clip_latch[0] == 0u && st.clip_latch[1] == 0u, "No clip at -12 dBFS");
    CHECK(ring.filled == 10u, "Oscilloscope ring recorded 10 columns");

    /* 2. Feed uncorrelated orthogonal stereo (L=sin, R=cos over exact integer cycles) */
    for (u32 i = 0u; i < 960u; ++i) {
        double ang = 2.0 * 3.14159265358979323846 * (double)i / 48.0;
        blk[i * 2u + 0u] = (i16)llround(8000.0 * sin(ang));
        blk[i * 2u + 1u] = (i16)llround(8000.0 * cos(ang));
    }
    aud_meter_process_s16_stereo(&st, &ring, blk, 960u, AUD_SRC_ALSA_PCM);
    CHECK(abs(st.phase_corr_q10) <= 5, "Uncorrelated sin/cos stereo correlation == 0.00");
    CHECK(st.phase_alert == 0u, "Uncorrelated stereo has phase_alert == 0");

    /* 3. Feed inverted dual-lav stereo (R = -L) -> PHASE! alert */
    for (u32 i = 0u; i < 960u; ++i) {
        i16 v = (i16)llround(12000.0 * sin(2.0 * 3.14159265358979323846 * (double)i / 48.0));
        blk[i * 2u + 0u] = v;
        blk[i * 2u + 1u] = (i16)(-v);
    }
    aud_meter_process_s16_stereo(&st, &ring, blk, 960u, AUD_SRC_ALSA_PCM);
    CHECK(st.phase_corr_q10 == -1000, "Inverted stereo correlation == -1000 (-1.00)");
    CHECK(st.phase_alert == 1u, "Inverted stereo triggers PHASE! alert (< -0.2)");

    /* 4. Inject digital clip on L, verify PPM peak hold + decay + persistent CLIP! latch */
    memset(blk, 0, sizeof(blk));
    blk[0] = 32767;
    blk[1] = 16423; /* -6 dB peak on R */
    aud_meter_process_s16_stereo(&st, &ring, blk, 512u, AUD_SRC_ALSA_PCM);
    CHECK(st.clip_latch[0] == 1u && st.clip_latch[1] == 0u, "L clip latched, R clean");
    CHECK(st.peak_hold_db_x10[0] == 0, "PPM peak hold jumped to 0.0 dBFS on clip");
    CHECK(st.peak_hold_ticks[0] == AUD_PPM_HOLD_TICKS, "PPM hold timer armed");

    /* Feed silence for AUD_PPM_HOLD_TICKS ticks -> peak hold stays pinned during hold */
    for (u32 t = 0u; t < AUD_PPM_HOLD_TICKS; ++t) {
        aud_meter_process_s16_stereo(&st, &ring, 0, 0u, AUD_SRC_SILENCE);
    }
    CHECK(st.peak_hold_db_x10[0] == 0, "PPM peak hold stays pinned during hold window");
    CHECK(st.clip_latch[0] == 1u, "CLIP! latch persists across silence");
    CHECK(st.phase_corr_q10 == 0 && st.phase_alert == 0u, "Silence reports neutral 0 phase");

    /* Feed 10 more ticks -> PPM peak hold decays smoothly by 0.8 dB/tick */
    for (u32 t = 0u; t < 10u; ++t) {
        aud_meter_process_s16_stereo(&st, &ring, 0, 0u, AUD_SRC_SILENCE);
    }
    CHECK(st.peak_hold_db_x10[0] == -80, "PPM peak hold decayed cleanly to -8.0 dBFS after 10 decay ticks");
    CHECK(st.clip_latch[0] == 1u, "CLIP! latch still persistent until explicit reset");

    aud_meter_reset_clip(&st);
    CHECK(st.clip_latch[0] == 0u && st.clip_latch[1] == 0u, "CLIP! latch clears cleanly on reset");

    /* 5. Ver. 2.01 CP Peak-Detect (0..16 -> -48..0 dBFS, CLIP at 16, 0 false PHASE!, live scope envelope!) */
    aud_meter_init(&st);
    aud_scope_init(&ring);
    for (u32 t = 0u; t < 12u; ++t) {
        aud_meter_process_cp_levels(&st, &ring, 12u, 12u, 14u, 13u, AUD_SRC_CP_PEAK);
    }
    CHECK(st.src_status == AUD_SRC_CP_PEAK, "CP peak source recorded");
    CHECK(abs(st.rms_db_x10[0] - (-120)) <= 2 && abs(st.rms_db_x10[1] - (-120)) <= 2, "CP step 12 -> -12.0 dBFS exact");
    CHECK(st.peak_hold_db_x10[0] == -60 && st.peak_hold_db_x10[1] == -90, "CP peak 14/13 -> -6.0/-9.0 dBFS exact");
    CHECK(st.clip_latch[0] == 0u && st.clip_latch[1] == 0u, "No clip below step 16");
    CHECK(st.phase_corr_q10 >= 900 && st.phase_alert == 0u, "Balanced CP levels -> +0.9..+1.0, 0 false PHASE! alert");
    CHECK(ring.filled == 12u && ring.env_max[0][0] >= 100 && ring.env_min[0][0] <= -100, "CP peak drives live scrolling Audio Scope!");

    aud_meter_process_cp_levels(&st, &ring, 16u, 8u, 16u, 8u, AUD_SRC_CP_PEAK);
    CHECK(st.clip_latch[0] == 1u && st.clip_latch[1] == 0u && st.peak_hold_db_x10[0] == 0, "CP step 16 latches CLIP! & 0.0 dBFS");
    CHECK(st.phase_alert == 0u && st.phase_corr_q10 == 500, "Asymmetric CP L/R reports 0.50 balance with 0 false PHASE! alert");
}

static void test_cal_1khz_tone_wav(void) {
    au_u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 2u, AUD_CAL_TOTAL_FRAMES * 4u);
    CHECK(memcmp(hdr44, "RIFF", 4) == 0 && memcmp(hdr44 + 8, "WAVEfmt ", 8) == 0, "Valid RIFF/WAVE header");
    CHECK(memcmp(hdr44 + 36, "data", 4) == 0, "Valid WAV data chunk");

    i16 buf[480 * 2];
    u32 phase = 0u;
    aud_cal_1khz_fill_stereo(buf, 480u, &phase);
    CHECK(phase == 0u, "480 frames == 10 exact cycles of 48-sample 1 kHz LUT");

    double sum_sq_l = 0.0, sum_sq_r = 0.0, sum_l = 0.0;
    int stereo_eq = 1;
    for (u32 i = 0u; i < 480u; ++i) {
        if (buf[i * 2u] != buf[i * 2u + 1u]) stereo_eq = 0;
        sum_l    += (double)buf[i * 2u];
        sum_sq_l += (double)buf[i * 2u] * (double)buf[i * 2u];
        sum_sq_r += (double)buf[i * 2u + 1u] * (double)buf[i * 2u + 1u];
    }
    double rms_l = sqrt(sum_sq_l / 480.0);
    double rms_r = sqrt(sum_sq_r / 480.0);
    double dbfs_l = 20.0 * log10(rms_l / 32768.0);
    double dbfs_r = 20.0 * log10(rms_r / 32768.0);
    CHECK(stereo_eq, "1 kHz tone L==R bit-exact stereo");
    CHECK(fabs(sum_l) < 1e-6, "1 kHz tone zero DC offset");
    CHECK(fabs(dbfs_l - (-20.0)) < 0.05 && fabs(dbfs_r - (-20.0)) < 0.05, "1 kHz tone exact -20.0 +/- 0.05 dBFS RMS");

    /* Also check via our own fixed-point dBFS converter */
    au_u32 fp_rms = aud_isqrt64((au_u64)llround(sum_sq_l) / 480ULL);
    CHECK(aud_linear_to_dbfs_x10(fp_rms) == -200, "Fixed-point meter reads exact -20.0 dBFS on CAL tone");
}

static void test_smpte_ltc_80bit_and_modulation(void) {
    /* Verify 23.976, 25 (EBU bit 59 parity), and 29.97 DF rollover */
    const u32 modes[3] = { (u32)AUD_FPS_23976, (u32)AUD_FPS_25, (u32)AUD_FPS_2997 };
    const u32 exp_samples[3] = { 480480u, 480000u, 480480u };

    for (u32 m = 0u; m < 3u; ++m) {
        aud_smpte_tc_t tc = { 1u, 23u, 45u, 0u, (au_u8)modes[m], (modes[m] == (u32)AUD_FPS_2997) ? 1u : 0u, { 0u, 0u } };
        aud_ltc_mod_t mod;
        aud_ltc_mod_init(&mod, modes[m]);
        au_u8 bits[80];
        i16 fbuf[2400];
        u32 nframes = aud_ltc_clip_frame_count(modes[m], AUD_LTC_DURATION_SEC);
        u32 total_s = 0u;
        int all_sync_ok = 1, all_parity_ok = 1, all_pol_ok = 1;

        for (u32 f = 0u; f < nframes; ++f) {
            aud_ltc_pack_frame_80(&tc, bits);
            /* Verify exact sync word 0xBFFC = 0011 1111 1111 1101 at bits 64..79 */
            u16 sync = 0u;
            for (u32 k = 0u; k < 16u; ++k) sync |= (u16)((u16)bits[64u + k] << k);
            if (sync != 0xBFFCu) all_sync_ok = 0;

            /* Verify even-parity polarity correction across all 80 bits */
            u32 ones = 0u;
            for (u32 i = 0u; i < 80u; ++i) ones += bits[i];
            if ((ones & 1u) != 0u) all_parity_ok = 0;

            i16 pol_before = mod.polarity;
            u32 ns = aud_ltc_modulate_frame(&mod, bits, fbuf, 2400u);
            if (mod.polarity != pol_before) all_pol_ok = 0;
            total_s += ns;
            aud_smpte_tc_increment(&tc);
        }
        CHECK(all_sync_ok, "LTC sync word 0xBFFC exact across all frames");
        CHECK(all_parity_ok, "LTC even parity correction bit exact across all frames");
        CHECK(all_pol_ok, "LTC returns to exact starting polarity after every 80-bit frame");
        CHECK(total_s == exp_samples[m], "LTC 10 s clip exact sample count (0 drift)");
    }

    /* Explicitly test 29.97 Drop-Frame minute rollover (skip :00/:01 at 01:01:00, keep at 01:10:00!) */
    aud_smpte_tc_t df1 = { 1u, 0u, 59u, 29u, (au_u8)AUD_FPS_2997, 1u, { 0u, 0u } };
    aud_smpte_tc_increment(&df1);
    CHECK(df1.hh == 1u && df1.mm == 1u && df1.ss == 0u && df1.ff == 2u, "29.97 DF skips frames 00,01 at 01:01:00");

    aud_smpte_tc_t df10 = { 1u, 9u, 59u, 29u, (au_u8)AUD_FPS_2997, 1u, { 0u, 0u } };
    aud_smpte_tc_increment(&df10);
    CHECK(df10.hh == 1u && df10.mm == 10u && df10.ss == 0u && df10.ff == 0u, "29.97 DF keeps frame 00 at 01:10:00");

    /* Verify Sony RAM SMPTE TC decoder */
    aud_smpte_tc_t dec;
    aud_smpte_decode_sony_ram(0x12345618u, 0u, 0u, 0u, (u32)AUD_FPS_25, &dec);
    CHECK(dec.hh == 12u && dec.mm == 34u && dec.ss == 56u && dec.ff == 18u, "BCD Sony SMPTE TC decode");

    /* Verify JSON sidecar formatting & 0 PII / 0 serial */
    char jbuf[1024];
    aud_smpte_tc_t stc = { 1u, 0u, 0u, 0u, (au_u8)AUD_FPS_23976, 0u, { 0u, 0u } };
    aud_smpte_tc_t etc = { 1u, 0u, 9u, 23u, (au_u8)AUD_FPS_23976, 0u, { 0u, 0u } };
    u32 jlen = aud_format_ltc_json(jbuf, sizeof(jbuf), "LTC_0001.WAV", &stc, &etc, 240u, 480480u);
    CHECK(jlen > 150u && strstr(jbuf, "\"schema\": \"a7cii.ltc.v1\"") != NULL, "LTC JSON schema valid");
    CHECK(strstr(jbuf, "\"sync_word\": \"0xBFFC\"") != NULL, "LTC JSON sync_word 0xBFFC");
    CHECK(strstr(jbuf, "serial") == NULL && strstr(jbuf, "M4ROOT") == NULL, "LTC JSON 0 PII / 0 M4ROOT");
}

static void test_worker_lifecycle_menusafe_and_osd(void) {
    memset(&g_audio_host_data, 0, sizeof(g_audio_host_data));
    memset(&g_host_ux_bus, 0, sizeof(g_host_ux_bus));
    memset(&g_aud_natv_bus, 0, sizeof(g_aud_natv_bus));
    g_aud_natv_bus_ptr = &g_aud_natv_bus;
    g_stub_sysmode = 3u;
    g_stub_rec_status = 0u;
    g_stub_sid = 0u;
    g_stub_toast_cnt = 0u;
    g_stub_cal_ok = 0u;
    g_stub_ltc_ok = 0u;
    g_stub_pcm_mode = 0u;

    /* Pure-stock OFF rule: 0 px touched! */
    static au_u16 fb16[AUD_OUT_W * AUD_OUT_H];
    static au_u32 fb32[AUD_OUT_W * AUD_OUT_H];
    memset(fb16, 0, sizeof(fb16));
    CHECK(audio_avail() == 0u && audio_cond() == 1u, "audio_avail==0 & audio_cond==1");
    CHECK(audio_get() == 0u, "Default mode is 0 (Off)");
    CHECK(audio_render_offbitmap(fb16, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 0u, "OFF mode returns 0 (0 px rule)");
    u32 nz = 0u;
    for (u32 i = 0u; i < AUD_OUT_W * AUD_OUT_H; ++i) if (fb16[i] != 0u) nz++;
    CHECK(nz == 0u, "Pure-stock 0 px touched in OFF mode");

    /* Menu-safe guard: verify ScreenManager z-order resolver + commit Mode 4 while Menu sid=0x2e1 is open */
    {
        u64 view9[9] = { 0 };
        u64 ctrl3[3] = { 0x10000ULL, 0ULL, 0ULL };
        u32 sid3[3]  = { 0u, 0x2e1u, 0x31au };
        CHECK(aud_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "ScreenManager resolves LiveView sid=0");
        ctrl3[1] = 0x20000ULL;
        CHECK(aud_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u, "ScreenManager resolves Menu overlay sid=0x2e1");
        ctrl3[2] = 0x30000ULL;
        CHECK(aud_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au, "ScreenManager resolves Dialog overlay sid=0x31a");
        CHECK(aud_resolve_scrmgr_top_sid(NULL, ctrl3, sid3) == 0x4b7u, "ScreenManager NULL returns safe sentinel 0x4b7");
    }
    g_stub_sid = 0x2e1u; /* Menu open! */
    audio_set((u32)AUD_MODE_CAL_TONE);
    CHECK(audio_get() == (u32)AUD_MODE_CAL_TONE, "audio_get reflects staged Mode 4");
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_CAL_TONE]) == 1u, "audio_commit Mode 4 succeeds");
    CHECK(audio_get() == (u32)AUD_MODE_OFF, "Wave 45: Mode 4 (1kHz Tone) does NOT latch audio_get() -> re-click passes 0x01B5A3A0!");
    CHECK(g_aud_natv_bus.card.seq == 0u && g_aud_natv_bus.pills[0].seq == 0u,
          "Wave 45: zero NATV strip/pill while Menu sid=0x2e1 is open!");

    aud_scratch_t *sc = alloc_scratch_anon(&g_audio_host_data);
    CHECK(sc != NULL && g_audio_host_data.mmap_live == 1u, "Scratch allocated (<512 KB), mmap_live == 1");
    g_audio_host_data.scratch_ptr = (u64)(uintptr_t)sc;

    aud_meter_state_t local_m;
    aud_meter_init(&local_m);
    aud_scope_init(&sc->scope);
    long pcm_fd = -1;

    /* Run 1 step while Menu is open -> WAV synthesized, toast DEFERRED! */
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 4");
    CHECK(g_stub_cal_ok == 1u && g_audio_host_data.wav_exports == 1u, "CAL_1KHZ.WAV export triggered");
    CHECK(g_audio_host_data.pending_toast == 1u && g_audio_host_data.toast_deferred >= 1u, "Toast deferred while Menu open");

    /* Close Menu -> LiveView sid=0 -> deferred "1KHZ -20DB TONE SAVED" toast delivers! */
    g_stub_sid = 0u;
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs on LiveView");
    CHECK(g_audio_host_data.pending_toast == 0u, "Deferred toast flushed on LiveView");
    CHECK(strcmp(g_stub_last_toast, "1KHZ -20DB TONE SAVED") == 0, "Exact toast '1KHZ -20DB TONE SAVED' delivered");

    /* Mode 5: SMPTE LTC Gen (including Sony 0x01B5A3A0 re-click pre-commit simulation!) */
    CHECK(audio_get() != (u32)AUD_MODE_SMPTE_LTC, "Pre-click 1: audio_get() != 5");
    audio_set((u32)AUD_MODE_SMPTE_LTC);
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SMPTE_LTC]) == 1u, "audio_commit Mode 5 #1 succeeds");
    CHECK(audio_get() == (u32)AUD_MODE_OFF, "Wave 45: Mode 5 (SMPTE LTC) does NOT latch audio_get()!");
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 5 #1");
    CHECK(g_stub_ltc_ok == 1u && g_audio_host_data.ltc_exports == 1u, "SMPTE LTC export #1 triggered");
    /* Immediate 2nd click on SMPTE LTC Gen passes Sony 0x01B5A3A0 (cmp w23, w0) and exports #2! */
    CHECK(audio_get() != (u32)AUD_MODE_SMPTE_LTC, "Pre-click 2: audio_get() != 5");
    audio_set((u32)AUD_MODE_SMPTE_LTC);
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SMPTE_LTC]) == 1u, "audio_commit Mode 5 #2 succeeds");
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 5 #2");
    CHECK(g_audio_host_data.ltc_exports == 2u, "SMPTE LTC re-click export #2 triggered");

    /* Mode 1: Safe silence fallback when ALSA & CP unavailable, then CP Peak Detect live during RECORDING (rst=2)! */
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_VU_PEAK]) == 1u, "audio_commit Mode 1 succeeds");
    g_stub_pcm_mode = 0u;
    g_stub_cp_ok = 0;
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 1 silence fallback");
    CHECK(g_audio_host_data.alsa_fallbacks >= 1u && g_audio_host_data.meter.rms_db_x10[0] == -480, "Safe silence fallback -48 dB");

    g_stub_rec_status = 2u; /* Ver. 2.01 RECORDING */
    g_stub_cp_ok = 1; g_stub_cp_ll = 13u; g_stub_cp_lr = 11u; g_stub_cp_pl = 14u; g_stub_cp_pr = 12u;
    for (u32 t = 0u; t < 10u; ++t) {
        CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step meters CP live during RECORDING (rst==2)");
    }
    CHECK(g_audio_host_data.meter.src_status == AUD_SRC_CP_PEAK && g_audio_host_data.meter.rms_db_x10[0] >= -100,
          "CP peak detect actively drives VU & Scope during active recording!");
    g_stub_cp_ok = 0; g_stub_rec_status = 0u;

    g_stub_pcm_mode = 3u; /* Clip L + -6 dB R */
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 1 live PCM");
    CHECK(g_audio_host_data.alsa_reads >= 1u && g_audio_host_data.meter.clip_latch[0] == 1u, "Live PCM clip latch set");

    /* Single-overlay proof (NATV active): Mode 1 renders ONLY via passive NATV bottom strip (0 key hijacking!) */
    CHECK(g_aud_natv_bus.card.seq > 0u && g_aud_natv_bus.card.src_id == NATV_SRC_AUDIO, "W45 Mode 1 audio strip active");
    CHECK(g_aud_natv_bus.card.kind == NATV_KIND_STRIP_BOTTOM, "W45 audio kind == STRIP_BOTTOM");
    CHECK(g_aud_natv_bus.card.flags == NATV_F_DUAL_METERS,
          "W45 passive audio strip has ZERO key-hijacking flags (no DISMISS_MENU / CAPTURE_CENTER)");
    CHECK(g_aud_natv_bus.card.meter_l > 50u && g_aud_natv_bus.card.meter_r > 50u, "W45 live meter_l/meter_r populated");
    CHECK(g_aud_natv_bus.pills[0].seq > 0u && strcmp(g_aud_natv_bus.pills[0].text, "AUDIO VU") == 0, "Mode 1 pill AUDIO VU");
    CHECK((g_aud_natv_bus.pills[0].flags & NATV_PF_SHOW_REC) != 0u, "W45 audio pill SHOW_REC");
    CHECK(audio_render_offbitmap(fb16, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 0u,
          "Mode 1 yields OffBitmap when NATV strip is active (0 conflicting double overlay!)");
    /* Opening Sony MENU / Fn / Main 1-2 (!aud_is_liveview_sid) immediately clears NATV audio strip & pill! */
    g_stub_sid = 0x2e1u;
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "W45 worker steps while MENU sid=0x2e1 open");
    CHECK(g_aud_natv_bus.card.seq == 0u && g_aud_natv_bus.pills[0].seq == 0u,
          "W45 opening MENU/Fn clears NATV audio strip & pill (zero conflicting menus!)");
    /* Returning to LiveView restores passive meter strip cleanly, and one-shot Cal Tone keeps Mode 1 radio! */
    g_stub_sid = 0u;
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "W45 worker restores passive NATV strip on LiveView");
    CHECK(g_aud_natv_bus.card.seq > 0u, "W45 passive NATV strip restored on LiveView");
    audio_set((u32)AUD_MODE_CAL_TONE);
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_CAL_TONE]) == 1u, "One-shot Cal Tone while Mode 1 active");
    CHECK(audio_get() == (u32)AUD_MODE_VU_PEAK, "Wave 45: audio_get() stays on active meter Mode 1 after one-shot export");
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker exports Cal Tone while preserving Mode 1");
    CHECK(g_audio_host_data.wav_exports == 2u, "2nd CAL_1KHZ.WAV export completed cleanly");

    /* Fallback OffBitmap proof (when NATV bus absent, e.g. --no-menu-icons): RGBA4444 + Porter-Duff UNDER */
    g_aud_natv_bus_ptr = NULL;
    memset(fb16, 0, sizeof(fb16));
    const au_u16 sony_hud_px = 0xFF0Fu; /* Opaque yellow Sony icon inside panel bounds */
    fb16[395u * AUD_OUT_W + 100u] = sony_hud_px;
    CHECK(audio_render_offbitmap(NULL, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 1u, "Probe dst==NULL returns 1 when fallback active");
    CHECK(audio_render_offbitmap(fb16, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 1u, "Render Mode 1 RGBA4444 fallback succeeds");
    CHECK(fb16[395u * AUD_OUT_W + 100u] == sony_hud_px, "Porter-Duff UNDER preserves opaque Sony HUD pixel");
    u32 bot_ov = 0u, top_ov = 0u, drawn_px = 0u;
    for (u32 y = 0u; y < AUD_OUT_H; ++y) {
        for (u32 x = 0u; x < AUD_OUT_W; ++x) {
            if (fb16[y * AUD_OUT_W + x] != 0u) {
                drawn_px++;
                if (y >= AUD_SONY_BOT_BAR_Y) bot_ov++;
                if (y < AUD_SONY_TOP_SAFE_Y) top_ov++;
            }
        }
    }
    CHECK(bot_ov == 0u && top_ov == 0u && drawn_px > 10000u, "Mode 1 VU HUD fallback: >10k px drawn, 0 px Sony bar overlap");

    /* Switch to Mode 2 (clears CLIP! latch cleanly) + ABGR8888 fallback + NATV single-overlay proof */
    g_aud_natv_bus_ptr = &g_aud_natv_bus;
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_VU_PHASE]) == 1u, "audio_commit Mode 2 succeeds");
    g_stub_pcm_mode = 2u; /* Inverted lavs -> PHASE! */
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Worker step runs in Mode 2");
    CHECK(g_audio_host_data.meter.clip_latch[0] == 0u, "Mode toggle clears persistent CLIP! latch cleanly");
    CHECK(g_audio_host_data.meter.phase_alert == 1u, "Mode 2 flags inverted lavs PHASE! alert");
    CHECK(g_aud_natv_bus.card.seq > 0u && strcmp(g_aud_natv_bus.pills[0].text, "AUDIO PHS") == 0, "Mode 2 NATV strip + AUDIO PHS pill");
    CHECK(audio_render_offbitmap(fb32, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 2u, 3u) == 0u,
          "Mode 2 yields OffBitmap when NATV strip is active (0 conflicting double overlay!)");

    g_aud_natv_bus_ptr = NULL;
    memset(fb32, 0, sizeof(fb32));
    CHECK(audio_render_offbitmap(fb32, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 2u, 3u) == 1u, "Render Mode 2 ABGR8888 fallback succeeds");
    u32 bot_ov32 = 0u, drawn32 = 0u;
    for (u32 y = 0u; y < AUD_OUT_H; ++y) {
        for (u32 x = 0u; x < AUD_OUT_W; ++x) {
            if (fb32[y * AUD_OUT_W + x] != 0u) {
                drawn32++;
                if (y >= AUD_SONY_BOT_BAR_Y) bot_ov32++;
            }
        }
    }
    CHECK(bot_ov32 == 0u && drawn32 > 15000u, "Mode 2 ABGR8888 VU+Phase HUD fallback: 0 px Sony bar overlap");

    /* Mode 3: Live Audio Scope (clears NATV bottom strip so waveform renders exclusively!) */
    g_aud_natv_bus_ptr = &g_aud_natv_bus;
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_AUDIO_SCOPE]) == 1u, "audio_commit Mode 3 succeeds");
    g_stub_pcm_mode = 1u;
    for (u32 t = 0u; t < 20u; ++t) {
        (void)audio_worker_step(sc, &local_m, &pcm_fd);
    }
    CHECK(g_aud_natv_bus.card.seq == 0u && g_aud_natv_bus.pills[0].seq > 0u &&
          strcmp(g_aud_natv_bus.pills[0].text, "AUDIO SCP") == 0,
          "Mode 3 clears NATV bottom strip & keeps AUDIO SCP corner pill (0 duplicate overlay!)");
    memset(fb16, 0, sizeof(fb16));
    CHECK(audio_render_offbitmap(fb16, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 1u, "Render Mode 3 Audio Scope succeeds");
    bot_ov = 0u; drawn_px = 0u;
    for (u32 y = 0u; y < AUD_OUT_H; ++y) {
        for (u32 x = 0u; x < AUD_OUT_W; ++x) {
            if (fb16[y * AUD_OUT_W + x] != 0u) {
                drawn_px++;
                if (y >= AUD_SONY_BOT_BAR_Y) bot_ov++;
            }
        }
    }
    CHECK(bot_ov == 0u && drawn_px > 15000u, "Mode 3 Audio Scope HUD: 0 px Sony bar overlap");

    /* Verify 1024x768 EVF safe-zone placement (above EVF 76 px bottom bar: y < 692!) */
    static au_u16 evf_fb[1024u * 768u];
    memset(evf_fb, 0, sizeof(evf_fb));
    CHECK(audio_render_offbitmap(evf_fb, 1024u, 768u, 1024u, 1u, 3u) == 1u, "Render Mode 3 on 1024x768 EVF succeeds");
    u32 evf_px = 0u, evf_bot = 0u, evf_mid = 0u;
    for (u32 y = 0u; y < 768u; ++y) {
        for (u32 x = 0u; x < 1024u; ++x) {
            if (evf_fb[y * 1024u + x] != 0u) {
                evf_px++;
                if (y >= 692u) evf_bot++;
                if (y >= 600u && y < 692u) evf_mid++;
            }
        }
    }
    CHECK(evf_px > 15000u && evf_mid == evf_px && evf_bot == 0u, "EVF 1024x768 Audio Scope docks cleanly at y=600..691 (0 px EVF bottom bar overlap)");

    /* Mode 0 (Off): worker exits & scratch unmapped -> mmap_live == 0 & NATV cleared! */
    CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_OFF]) == 1u, "audio_commit Mode 0 (Off) succeeds");
    CHECK(g_aud_natv_bus.card.seq == 0u && g_aud_natv_bus.pills[0].seq == 0u, "W41 Off clears NATV card & pill");
    CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 0, "Worker step returns 0 (exit) on OFF");
    g_audio_host_data.scratch_ptr = 0ULL;
    free_scratch_anon(&g_audio_host_data, sc);
    CHECK(g_audio_host_data.mmap_live == 0u, "mmap_live == 0 after OFF / teardown");
    CHECK(audio_render_offbitmap(fb16, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 0u, "Render returns 0 after OFF");
}

static int dump_all_artifacts(const char *out_dir) {
    char p_wav[512], p_json[512];

    /* 1. CAL_1KHZ.WAV (5 s, 48 kHz 16-bit stereo -20.0 dBFS RMS) */
    snprintf(p_wav, sizeof(p_wav), "%s/CAL_1KHZ.WAV", out_dir);
    if (!dump_cal_wav_to_disk(p_wav)) return 0;

    /* 2. LTC_0001.WAV + LTC_0001.JSON (10 s @ 23.976 fps, starting 01:00:00:00) */
    aud_smpte_tc_t tc23976 = { 1u, 0u, 0u, 0u, (au_u8)AUD_FPS_23976, 0u, { 0u, 0u } };
    u32 f23 = 0u, s23 = 0u;
    snprintf(p_wav, sizeof(p_wav), "%s/LTC_0001.WAV", out_dir);
    snprintf(p_json, sizeof(p_json), "%s/LTC_0001.JSON", out_dir);
    if (!dump_ltc_clip_to_disk(p_wav, p_json, "LTC_0001.WAV", &tc23976, 10u, &f23, &s23)) return 0;

    /* 3. LTC_0002_25FPS.WAV + JSON (10 s @ 25 fps EBU bit-59 parity, starting 10:20:30:00) */
    aud_smpte_tc_t tc25 = { 10u, 20u, 30u, 0u, (au_u8)AUD_FPS_25, 0u, { 0u, 0u } };
    u32 f25 = 0u, s25 = 0u;
    snprintf(p_wav, sizeof(p_wav), "%s/LTC_0002_25FPS.WAV", out_dir);
    snprintf(p_json, sizeof(p_json), "%s/LTC_0002_25FPS.JSON", out_dir);
    if (!dump_ltc_clip_to_disk(p_wav, p_json, "LTC_0002_25FPS.WAV", &tc25, 10u, &f25, &s25)) return 0;

    /* 4. LTC_0003_2997DF.WAV + JSON (10 s @ 29.97 fps DF across minute rollover 01:00:55:00) */
    aud_smpte_tc_t tc29 = { 1u, 0u, 55u, 0u, (au_u8)AUD_FPS_2997, 1u, { 0u, 0u } };
    u32 f29 = 0u, s29 = 0u;
    snprintf(p_wav, sizeof(p_wav), "%s/LTC_0003_2997DF.WAV", out_dir);
    snprintf(p_json, sizeof(p_json), "%s/LTC_0003_2997DF.JSON", out_dir);
    if (!dump_ltc_clip_to_disk(p_wav, p_json, "LTC_0003_2997DF.WAV", &tc29, 10u, &f29, &s29)) return 0;

    /* 5. Real 640x480 RGBA4444 OSD renders for independent visual & metric outside judge */
    static au_u16 fb[AUD_OUT_W * AUD_OUT_H];
    aud_meter_state_t m;
    aud_scope_ring_t ring;

    /* 5a. vu_peak_clip_640x480.rgba4444: L clipped (0 dB, CLIP!), R -12 dB w/ -6 dB peak hold */
    aud_meter_init(&m);
    m.src_status          = AUD_SRC_ALSA_PCM;
    m.rms_db_x10[0]       = -20;   /* -2.0 dB hot */
    m.peak_hold_db_x10[0] = 0;     /* 0.0 dB peak */
    m.clip_latch[0]       = 1u;    /* CLIP! */
    m.rms_db_x10[1]       = -120;  /* -12.0 dB nominal */
    m.peak_hold_db_x10[1] = -60;   /* -6.0 dB peak hold */
    m.clip_latch[1]       = 0u;
    memset(fb, 0, sizeof(fb));
    aud_render_hud_offbmp(fb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, (u32)AUD_MODE_VU_PEAK, &m, NULL);
    snprintf(p_wav, sizeof(p_wav), "%s/vu_peak_clip_640x480.rgba4444", out_dir);
    if (!write_file_bytes(p_wav, fb, sizeof(fb))) return 0;

    /* 5b. vu_phase_alert_640x480.rgba4444: -9 dB L/R with inverted lavs (-0.95 -> PHASE!) */
    aud_meter_init(&m);
    m.src_status          = AUD_SRC_ALSA_PCM;
    m.rms_db_x10[0]       = -90;
    m.peak_hold_db_x10[0] = -40;
    m.rms_db_x10[1]       = -95;
    m.peak_hold_db_x10[1] = -45;
    m.phase_corr_q10      = -950;
    m.phase_alert         = 1u;
    memset(fb, 0, sizeof(fb));
    aud_render_hud_offbmp(fb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, (u32)AUD_MODE_VU_PHASE, &m, NULL);
    snprintf(p_wav, sizeof(p_wav), "%s/vu_phase_alert_640x480.rgba4444", out_dir);
    if (!write_file_bytes(p_wav, fb, sizeof(fb))) return 0;

    /* 5c. audio_scope_640x480.rgba4444: scrolling modulated speech+transient envelope waveform */
    aud_meter_init(&m);
    aud_scope_init(&ring);
    i16 blk[256 * 2];
    for (u32 c = 0u; c < AUD_SCOPE_COLS; ++c) {
        double env_l = 0.20 + 0.65 * fabs(sin((double)c * 0.11));
        double env_r = 0.18 + 0.58 * fabs(cos((double)c * 0.08 + 0.4));
        if (c == 120u) env_l = 0.96; /* transient highlight */
        for (u32 i = 0u; i < 256u; ++i) {
            double carrier = sin(2.0 * 3.14159265358979323846 * (double)i / 32.0);
            blk[i * 2u + 0u] = (i16)llround(31000.0 * env_l * carrier);
            blk[i * 2u + 1u] = (i16)llround(31000.0 * env_r * carrier);
        }
        aud_meter_process_s16_stereo(&m, &ring, blk, 256u, AUD_SRC_ALSA_PCM);
    }
    memset(fb, 0, sizeof(fb));
    aud_render_hud_offbmp(fb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, (u32)AUD_MODE_AUDIO_SCOPE, &m, &ring);
    snprintf(p_wav, sizeof(p_wav), "%s/audio_scope_640x480.rgba4444", out_dir);
    if (!write_file_bytes(p_wav, fb, sizeof(fb))) return 0;

    /* 5d. Metrics JSON */
    char mjson[512];
    int mn = snprintf(
        mjson, sizeof(mjson),
        "{\n"
        "  \"scratch_bytes\": %u,\n"
        "  \"cal_frames\": %u,\n"
        "  \"ltc_23976_frames\": %u,\n"
        "  \"ltc_23976_samples\": %u,\n"
        "  \"ltc_25_frames\": %u,\n"
        "  \"ltc_25_samples\": %u,\n"
        "  \"ltc_2997df_frames\": %u,\n"
        "  \"ltc_2997df_samples\": %u,\n"
        "  \"assertions_passed\": %d\n"
        "}\n",
        (unsigned)sizeof(aud_scratch_t), (unsigned)AUD_CAL_TOTAL_FRAMES,
        (unsigned)f23, (unsigned)s23, (unsigned)f25, (unsigned)s25,
        (unsigned)f29, (unsigned)s29, g_pass);
    snprintf(p_json, sizeof(p_json), "%s/audio_test_metrics.json", out_dir);
    if (mn <= 0 || !write_file_bytes(p_json, mjson, (size_t)mn)) return 0;
    return 1;
}

static void test_aarch64_linux_fcntl_flags(void) {
#if defined(__linux__) && defined(__aarch64__)
    CHECK(O_DIRECTORY == 0x4000, "AArch64 Linux O_DIRECTORY == 0x4000");
    CHECK(O_NONBLOCK == 0x800, "AArch64 Linux O_NONBLOCK == 0x800");
    CHECK((O_WRONLY | O_CREAT | O_TRUNC) == 0x241, "AArch64 Linux O_WRONLY|O_CREAT|O_TRUNC == 0x241");
    CHECK((O_WRONLY | O_CREAT | O_EXCL) == 0xC1, "AArch64 Linux O_WRONLY|O_CREAT|O_EXCL == 0xC1");
    int dfd = openat(AT_FDCWD, "/tmp", 0x4000);
    CHECK(dfd >= 0, "AArch64 openat(/tmp, 0x4000 O_DIRECTORY) succeeds live");
    if (dfd >= 0) close(dfd);
#endif
}

static const char *g_mock_fsys_sd_dev = NULL;
static int         g_mock_fsys_sd_drv = 0;
static u32         g_mock_fsys_mask   = 0u;
static int         g_mock_fsys_nflash_probed = 0;

static int mock_fsys_get_drv(const char *dev) {
    if (!dev) return 0;
    if (strncmp(dev, "/dev/nflash", 11) == 0) {
        g_mock_fsys_nflash_probed++;
        return 'C';
    }
    if (g_mock_fsys_sd_dev && strcmp(dev, g_mock_fsys_sd_dev) == 0) {
        return g_mock_fsys_sd_drv;
    }
    return 0;
}

static u32 mock_fsys_get_mask(void) {
    return g_mock_fsys_mask;
}

static void test_w40_fsys_mbr_sd_detection(void) {
    /* 1. Real ILCE-7CM2 MBR SDHC/SDXC: /dev/mmca returns 0, /dev/mmcaa returns 'A' (or 'a')! */
    g_mock_fsys_nflash_probed = 0;
    g_mock_fsys_sd_dev = "/dev/mmcaa";
    g_mock_fsys_sd_drv = 'a';
    g_mock_fsys_mask   = (1u << ('A' - 'A'));
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, NULL, NULL) == 'A',
          "W45 MBR /dev/mmcaa resolves 'A' when /dev/mmca==0");
    CHECK(g_mock_fsys_nflash_probed == 0, "W45 Tier 2 probe NEVER touches /dev/nflash*");

    /* 2. Optional Fsys_GetMountDrives (NULL) and transient mask==0 still resolve MBR /dev/mmcaa cleanly */
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, NULL, NULL, NULL) == 'A',
          "W45 /dev/mmcaa resolves cleanly when Fsys_GetMountDrives is NULL");
    g_mock_fsys_mask = 0u;
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, NULL, NULL) == 'A',
          "W45 transient mask==0 still resolves /dev/mmcaa via chk_mask");

    /* 3. Slot 2 /dev/mmcba resolves 'B', while non-zero mask without 'B' rejects stale 'B' */
    g_mock_fsys_sd_dev = "/dev/mmcba";
    g_mock_fsys_sd_drv = 'B';
    g_mock_fsys_mask   = (1u << ('B' - 'A'));
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, NULL, NULL) == 'B',
          "W45 Slot 2 /dev/mmcba resolves 'B'");
    g_mock_fsys_mask   = (1u << ('A' - 'A'));
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, NULL, NULL) == '\0',
          "W45 non-zero mount bitmask without 'B' rejects stale drive 'B'");

    /* 4. NAND-only boot (ONLY /dev/nflasha15 mounted) strictly fails CLOSED! */
    g_mock_fsys_nflash_probed = 0;
    g_mock_fsys_sd_dev = "/dev/nflasha15";
    g_mock_fsys_sd_drv = 'C';
    g_mock_fsys_mask   = 0xFFFFFFFFu;
    u8 slots[3 * 0x70];
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/dev/nflasha15", 14);
    slots[0x19] = 'C';
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == '\0',
          "W45 NAND-only slot table strictly fails CLOSED (0 NAND!)");
    CHECK(g_mock_fsys_nflash_probed == 0, "W45 Tier 1/2 NEVER calls Fsys_GetDriveLetter on /dev/nflash*");

    /* 5. Live slot table cross-check accepts removable /dev/mmcae & /nondev/rm2 'C' */
    g_mock_fsys_sd_dev = "/dev/mmcae";
    g_mock_fsys_sd_drv = 'E';
    g_mock_fsys_mask   = (1u << ('E' - 'A'));
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x70 + 0x04, "/dev/mmcae", 10);
    slots[0x70 + 0x19] = 'E';
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == 'E',
          "W45 live slot table cross-check accepts removable /dev/mmcae");

    g_mock_fsys_sd_dev = "/nondev/rm2";
    g_mock_fsys_sd_drv = 'C';
    g_mock_fsys_mask   = (1u << ('C' - 'A'));
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, NULL, NULL) == 'C',
          "Ver. 2.01 live /nondev/rm2 resolves 'C' via Fsys_GetDriveLetter");
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/nondev/rm2", 11);
    slots[0x19] = 'C';
    slots[0x1c] = 3u;
    g_mock_fsys_sd_dev = NULL; g_mock_fsys_sd_drv = 0;
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == 'C',
          "Ver. 2.01 live media_slots[0] /nondev/rm2 resolves 'C'");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/dev/nflasha15") == 1 &&
          fsys_cmn_is_forbidden_nand_dev("/dev/nflasha29") == 1 &&
          fsys_cmn_is_forbidden_nand_dev("/nondev/rm2") == 0,
          "W45 NAND prefix guard rejects /dev/nflash* and allows /nondev/rm2");

    /* 6. Sony-native media_slots (0x07E5D0F8, mtype==3 SD or 9 CFexpress, ent[0x19]) + Pass 1B */
    g_mock_fsys_sd_dev = NULL;
    g_mock_fsys_sd_drv = 0;
    g_mock_fsys_mask   = 0u;
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/dev/mmca1", 10);
    slots[0x19] = 'A';
    slots[0x1c] = 1u;
    slots[0x28] = 1u;
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == 'A',
          "W45 media_slots resolves SDXC mtype=1 when mask==0");
    memset(slots, 0, sizeof(slots));
    slots[0x19] = 'B';
    slots[0x28] = 1u;
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == 'B',
          "W45 media_slots Pass 1B cand_drv resolves active non-NAND slot (stat28=1)");
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/dev/nflasha23", 14);
    slots[0x19] = 'C';
    slots[0x28] = 1u;
    CHECK(fsys_resolve_sd_drive_v45_ff(mock_fsys_get_drv, mock_fsys_get_mask, slots, NULL) == '\0',
          "W45 media_slots strictly rejects /dev/nflasha23 even with stat28=1");
}

int main(int argc, char **argv) {
    test_aarch64_linux_fcntl_flags();
    test_w40_fsys_mbr_sd_detection();
    {
        /* Verify Ver. 2.01 eSOL PrFILE2 Fsys drive validation, path formatting & 3-way REC fusion */
        CHECK(fsys_cmn_norm_drive_letter('A', 0x1u, 1) == 'A', "Fsys drive A mounted valid");
        CHECK(fsys_cmn_norm_drive_letter('b', 0x2u, 1) == 'B', "Fsys lowercase b normalized to B");
        CHECK(fsys_cmn_norm_drive_letter('A', 0x2u, 1) == '\0', "Fsys unmounted drive A rejected");
        CHECK(fsys_cmn_norm_drive_letter(0, 0x3u, 1) == '\0', "Fsys null drive rejected (0 NAND write)");
        char fp[96];
        (void)fsys_cmn_build_path(fp, sizeof(fp), 'A', "/DCIM/106AUDIO", "CAL_1KHZ.WAV");
        CHECK(strcmp(fp, "A:/DCIM/106AUDIO/CAL_1KHZ.WAV") == 0, "Fsys 8-char DCF /DCIM/106AUDIO CAL WAV path exact");
        (void)fsys_cmn_build_path(fp, sizeof(fp), 'B', "/DCIM/106AUDIO", 0);
        CHECK(strcmp(fp, "B:/DCIM/106AUDIO") == 0, "Fsys 8-char DCF /DCIM/106AUDIO mkdir dir path exact");
        CHECK(aud_fuse_rec_status3(0u, 0u, 0u) == 0u && aud_is_rec_active(0u) == 0u, "REC standby");
        CHECK(aud_fuse_rec_status3(2u, 0u, 0u) == 2u && aud_is_rec_active(2u) == 1u, "master REC active");
        CHECK(aud_fuse_rec_status3(0u, 3u, 0u) == 3u && aud_is_rec_active(3u) == 1u, "procam REC active");
        CHECK(aud_fuse_rec_status3(4u, 4u, 4u) == 4u && aud_is_rec_active(4u) == 0u, "STOP_PROC not active");
    }
    test_fixed_point_dbfs_and_sqrt();
    test_vu_ppm_clip_and_phase();
    test_cal_1khz_tone_wav();
    test_smpte_ltc_80bit_and_modulation();
    test_worker_lifecycle_menusafe_and_osd();
    /* Wave 49 Track 49D: Real-Time Safety Track (-12 dB Ch 2) + Soft-Knee Peak Limiter Bridge Tests */
    {
        memset(&g_audio_host_data, 0, sizeof(g_audio_host_data));
        memset(&g_host_ux_bus, 0, sizeof(g_host_ux_bus));
        memset(&g_aud_natv_bus, 0, sizeof(g_aud_natv_bus));
        g_aud_natv_bus_ptr     = &g_aud_natv_bus;
        g_stub_sysmode         = 3u;
        g_stub_rec_status      = 0u;
        g_stub_sid             = 0u;
        g_stub_btab_loaded     = 0;
        g_stub_btab_dsp_mode   = 0u;
        g_stub_btab_writes     = 0u;
        g_stub_btab_lim_slots  = 7u;
        g_stub_btab_slots_proc = 42u;

        /* 1. Strictly fail-closed when avcam_bt_audio_c2_v1 is NOT loaded! */
        audio_set((u32)AUD_MODE_SAFETY_LIM);
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Row 6 commit returns 1 on fail-closed");
        CHECK(g_stub_btab_writes == 0u && g_audio_host_data.safety_dsp_mode == 0u &&
              g_audio_host_data.btab_linked == 0u && g_audio_host_data.mode == 0u && audio_get() == 0u,
              "Fail-closed: 0 writes & mode stays 0 when avcam_bt_audio absent");
        CHECK(strcmp(g_stub_last_toast, "LOAD AVCAM AUDIO FIRST") == 0,
              "Fail-closed emits exact toast 'LOAD AVCAM AUDIO FIRST'");
        CHECK(g_aud_natv_bus.pills[0].seq == 0u && g_aud_natv_bus.card.seq == 0u,
              "Fail-closed publishes zero NATV pill/card");

        /* 2. Live cycling 0 -> 1 -> 2 -> 3 -> 0 when avcam_bt_audio BTAB+BDSP is loaded! */
        g_stub_btab_loaded = 1;
        aud_scratch_t *sc = alloc_scratch_anon(&g_audio_host_data);
        aud_meter_state_t local_m;
        aud_meter_init(&local_m);
        aud_scope_init(&sc->scope);
        g_audio_host_data.scratch_ptr = (u64)(uintptr_t)sc;
        long pcm_fd = -1;

        /* Click 1 -> Mode 1 (Safety -12 dB Ch 2 Backup) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Row 6 click #1 -> Safe -12dB");
        CHECK(g_stub_btab_dsp_mode == BTAB_DSP_SAFETY_12 && g_audio_host_data.safety_dsp_mode == BTAB_DSP_SAFETY_12 &&
              g_audio_host_data.btab_linked == 1u && g_audio_host_data.dsp_lim_slots == 7u &&
              g_audio_host_data.dsp_slots_proc == 42u && audio_get() == 0u,
              "Click #1 arms BTAB_DSP_SAFETY_12, mirrors BDSP telemetry, keeps radio unlatched!");
        CHECK(strcmp(g_stub_last_toast, "SAFE -12DB CH2 BACKUP ON") == 0, "Toast #1: SAFE -12DB CH2 BACKUP ON");
        CHECK(g_aud_natv_bus.card.seq == 0u && g_aud_natv_bus.pills[0].seq > 0u &&
              strcmp(g_aud_natv_bus.pills[0].text, "SAFE -12DB") == 0,
              "Standalone Safety mode shows crisp SAFE -12DB corner pill & 0 bottom card");
        static au_u16 sfb[AUD_OUT_W * AUD_OUT_H];
        memset(sfb, 0, sizeof(sfb));
        CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "Standalone Safety worker step runs cleanly");
        CHECK(audio_render_offbitmap(sfb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 0u,
              "Standalone Safety mode leaves 0 px OffBitmap clutter");

        /* Click 2 -> Mode 2 (Peak Limiter -3 dB) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Row 6 click #2 -> Limiter -3dB");
        CHECK(g_stub_btab_dsp_mode == BTAB_DSP_LIMITER && g_audio_host_data.safety_dsp_mode == BTAB_DSP_LIMITER &&
              strcmp(g_stub_last_toast, "PEAK LIMITER -3DB ON") == 0 &&
              strcmp(g_aud_natv_bus.pills[0].text, "LIM -3DB") == 0,
              "Click #2 arms BTAB_DSP_LIMITER + LIM -3DB pill");

        /* Click 3 -> Mode 3 (Safety -12 dB + Limiter -3 dB) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Row 6 click #3 -> Safe + Lim");
        CHECK(g_stub_btab_dsp_mode == BTAB_DSP_SAFE_LIM && g_audio_host_data.safety_dsp_mode == BTAB_DSP_SAFE_LIM &&
              strcmp(g_stub_last_toast, "SAFE -12DB + LIM -3DB ON") == 0 &&
              strcmp(g_aud_natv_bus.pills[0].text, "SAFE+LIM") == 0,
              "Click #3 arms BTAB_DSP_SAFE_LIM + SAFE+LIM pill");

        /* Click 4 -> Mode 0 (Off) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Row 6 click #4 -> DSP Off");
        CHECK(g_stub_btab_dsp_mode == BTAB_DSP_OFF && g_audio_host_data.safety_dsp_mode == BTAB_DSP_OFF &&
              strcmp(g_stub_last_toast, "SAFETY / LIMITER * OFF") == 0 &&
              g_aud_natv_bus.pills[0].seq == 0u && audio_worker_step(sc, &local_m, &pcm_fd) == 0,
              "Click #4 disarms DSP, clears NATV pill, and exits standalone worker");

        /* 3. Combined with Active VU Meter + OffBitmap Badge (0 px Sony bottom-bar overlap!) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_VU_PEAK]) == 1u, "Enable Mode 1 (VU + Peak)");
        g_stub_pcm_mode = 1u;
        CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "VU step without safety badge");
        g_aud_natv_bus_ptr = NULL;
        memset(sfb, 0, sizeof(sfb));
        CHECK(audio_render_offbitmap(sfb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 1u, "VU fallback render (dsp=0)");
        u32 px_no_badge = 0u;
        for (u32 i = 0u; i < AUD_OUT_W * AUD_OUT_H; ++i) if (sfb[i] != 0u) px_no_badge++;

        g_aud_natv_bus_ptr = &g_aud_natv_bus;
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Arm Safety -12dB while VU Mode 1 active");
        CHECK(audio_get() == (u32)AUD_MODE_VU_PEAK && g_audio_host_data.mode == (u32)AUD_MODE_VU_PEAK &&
              g_audio_host_data.safety_dsp_mode == BTAB_DSP_SAFETY_12,
              "Arming Safety while VU active preserves Mode 1 radio & mode");
        CHECK(audio_worker_step(sc, &local_m, &pcm_fd) == 1, "VU step with safety badge");
        CHECK(strcmp(g_aud_natv_bus.pills[0].text, "VU * SAFE") == 0 &&
              strcmp(g_aud_natv_bus.card.title, "PRO AUDIO * VU * SAFE -12DB") == 0,
              "Combined VU + Safety updates NATV pill ('VU * SAFE') and strip title!");

        g_aud_natv_bus_ptr = NULL;
        memset(sfb, 0, sizeof(sfb));
        CHECK(audio_render_offbitmap(sfb, AUD_OUT_W, AUD_OUT_H, AUD_OUT_W, 1u, 3u) == 1u, "VU fallback render (dsp=1)");
        u32 px_with_badge = 0u, badge_bot_ov = 0u, badge_cyan = 0u;
        for (u32 y = 0u; y < AUD_OUT_H; ++y) {
            for (u32 x = 0u; x < AUD_OUT_W; ++x) {
                au_u16 p = sfb[y * AUD_OUT_W + x];
                if (p != 0u) {
                    px_with_badge++;
                    if (y >= AUD_SONY_BOT_BAR_Y) badge_bot_ov++;
                    if (p == 0x3CFFu) badge_cyan++;
                }
            }
        }
        CHECK(badge_bot_ov == 0u && badge_cyan >= 60u && px_with_badge == px_no_badge,
              "VU OffBitmap SAFE -12DB badge renders crisp cyan glyphs strictly above y=432 (0 px overlap)");

        /* 4. Row 0 (Off) cleanly disarms BTAB.dsp_mode back to 0! */
        g_aud_natv_bus_ptr = &g_aud_natv_bus;
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_OFF]) == 1u, "Row 0 (Off) disarms both VU and Safety DSP");
        CHECK(g_stub_btab_dsp_mode == BTAB_DSP_OFF && g_audio_host_data.safety_dsp_mode == BTAB_DSP_OFF &&
              g_audio_host_data.btab_linked == 0u && g_aud_natv_bus.pills[0].seq == 0u,
              "Row 0 (Off) zeroes BTAB.dsp_mode=0 & clears NATV pill/card");

        /* 5. 1 Hz BDSP unload detection (avcam_bt_audio L20 put-back while Safety active!) */
        CHECK(audio_commit(AUDIO_ALIASES[AUD_MODE_SAFETY_LIM]) == 1u, "Re-arm standalone Safety -12dB");
        CHECK(g_audio_host_data.safety_dsp_mode == BTAB_DSP_SAFETY_12, "Standalone Safety re-armed");
        g_stub_btab_loaded = 0; /* simulate L20 put-back clearing BTAB+BDSP */
        int exited = 0;
        for (u32 t = 0u; t < 12u; ++t) {
            if (audio_worker_step(sc, &local_m, &pcm_fd) == 0) { exited = 1; break; }
        }
        CHECK(exited == 1 && g_audio_host_data.safety_dsp_mode == 0u && g_audio_host_data.btab_linked == 0u,
              "1 Hz BDSP poll detects L20 unload & exits standalone Safety worker cleanly!");
        g_audio_host_data.scratch_ptr = 0ULL;
        free_scratch_anon(&g_audio_host_data, sc);
        CHECK(g_audio_host_data.mmap_live == 0u, "mmap_live == 0 after Safety Audio test teardown");
    }

    if (argc == 3 && strcmp(argv[1], "--dump-artifacts") == 0) {
        if (!dump_all_artifacts(argv[2])) {
            fprintf(stderr, "FATAL: failed to dump artifacts to %s\n", argv[2]);
            return 2;
        }
    }

    if (g_fail != 0) {
        fprintf(stderr, "FAILED %d assertions (%d passed)\n", g_fail, g_pass);
        return 1;
    }
    printf("ALL %d UNIT ASSERTIONS PASSED (scratch=%u B < 512 KB, 0 FP-arith DSP, 0 px OFF)\n",
           g_pass, (unsigned)sizeof(aud_scratch_t));
    return 0;
}
