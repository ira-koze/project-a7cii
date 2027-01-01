/*
 * test_digital_slate_v1.c — Comprehensive Host + QEMU AArch64 Unit Test Suite
 *                           for Wave 24 `digital_slate_c2_v1`
 */
#define HOST_TEST 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MKDIR(p) _mkdir(p)
static unsigned long long host_monotonic_ns(void) {
    LARGE_INTEGER freq, cnt;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&cnt);
    return (unsigned long long)(((double)cnt.QuadPart * 1000000000.0) / (double)freq.QuadPart);
}
#else
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#define MKDIR(p) mkdir((p), 0755)
static unsigned long long host_monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL + (unsigned long long)ts.tv_nsec;
}
#endif

static unsigned int g_checks = 0u;
#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

struct natv_bus;
static struct natv_bus *g_slate_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_slate_natv_bus_ptr)

#include "digital_slate_block.c"

struct slate_data g_slate_host_data;
static struct natv_bus g_slate_natv_bus;

static u32  g_mock_menu_open = 0u;
static u32  g_mock_rec_status = 0u;
static u32  g_mock_tc[4] = { 1u, 12u, 34u, 8u };
static u32  g_mock_rec_time_s = 0u;
static char g_mock_clip[64] = "C0042.MP4";
static u32  g_mock_focal = 35u;
static u32  g_mock_aper_x10 = 28u;
static u32  g_mock_snum = 1u, g_mock_sden = 48u;
static u32  g_mock_iso = 800u;
static u32  g_mock_wb = 5600u;
static u32  g_mock_pp = 8u;
static u32  g_mock_log = 1u;
static u32  g_mock_apsc = 0u;
static i32  g_mock_temp = 38;
static i32  g_mock_board_temp = 41;
static u32  g_mock_hours_m = 127u;
static i32  g_mock_pitch_x10 = -25;
static i32  g_mock_roll_x10 = 12;
static int  g_mock_beep_ok = 1;
static u32  g_beep_calls = 0u;
static u32  g_cp_hidden_state = 0u;
static u32  g_cp_hide_calls = 0u;
static u32  g_cp_show_calls = 0u;
static u32  g_toast_calls = 0u;
static u32  g_last_toast_prio = 0u;
static u32  g_last_toast_acc = 0u;
static char g_last_toast[64];
static char g_out_dir[256] = ".";
static char g_render_dir[256] = "";
static u32  g_worker_runs = 0u;
static u64  g_mock_utc_epoch = 1798765432ULL;
static u32  g_mock_sysmode = 3u;
static char g_mock_sd_clip_override[SLATE_CLIP_NAME_MAX] = "";
static u32  g_bench_total_bytes = 1024u * 1024u; /* 1 MiB in host/QEMU test (4 x 256 KiB sequential chunks) */

u32 slate_host_is_menu_open(void)    { return g_mock_menu_open; }
u32 slate_host_read_rec_status(void) { return g_mock_rec_status; }

void slate_host_capture_telemetry(struct slate_snapshot *out, u32 roll, u32 scene, u32 take,
                                  u32 seq, u32 beep_sync, u32 auto_log) {
    memset(out, 0, sizeof(*out));
    out->roll = roll; out->scene = scene; out->take = take;
    out->slate_seq = seq; out->beep_sync = beep_sync; out->auto_log = auto_log;
    out->rec_time_s = g_mock_rec_time_s;
    out->focal_mm = g_mock_focal;
    out->aperture_x10 = g_mock_aper_x10;
    out->shutter_num = g_mock_snum;
    out->shutter_den = g_mock_sden;
    out->iso = g_mock_iso;
    out->wb_k = g_mock_wb;
    out->pp = g_mock_pp;
    out->log_shoot = g_mock_log;
    out->apsc = g_mock_apsc;
    out->temp_c = g_mock_temp;
    out->board_c = g_mock_board_temp;
    out->hours_m = g_mock_hours_m;
    out->pitch_x10 = g_mock_pitch_x10;
    out->roll_x10 = g_mock_roll_x10;
    sl_decode_smpte_tc(g_mock_tc[0], g_mock_tc[1], g_mock_tc[2], g_mock_tc[3], g_mock_rec_time_s,
                       &out->tc_hh, &out->tc_mm, &out->tc_ss, &out->tc_ff, &out->tc_drop);
    sl_sanitize_clip_stem(g_mock_clip, sizeof(g_mock_clip), roll, scene, take, out->clip_stem);
}

int slate_host_fire_beep(void) {
    g_beep_calls++;
    return g_mock_beep_ok;
}
void slate_host_set_cp_hidden(u32 hide) {
    g_cp_hidden_state = hide ? 1u : 0u;
    if (hide) g_cp_hide_calls++; else g_cp_show_calls++;
}

void slate_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    g_toast_calls++;
    g_last_toast_prio = prio;
    g_last_toast_acc  = accent;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
}

int slate_host_write_sidecar(volatile struct slate_data *d, const struct slate_snapshot *snap) {
    char path[SLATE_PATH_MAX];
    char jbuf[SLATE_JSON_MAX];
    (void)sl_format_sidecar_path(path, g_out_dir, snap);
    u32 jlen = sl_format_json(jbuf, snap);
    if (jlen == 0u) return 0;

    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    size_t nw = fwrite(jbuf, 1, jlen, fp);
    fclose(fp);
    if (nw != jlen) return 0;

    for (u32 i = 0u; i < SLATE_PATH_MAX; i++) d->last_path[i] = path[i];
    for (u32 i = 0u; i <= jlen && i < SLATE_JSON_MAX; i++) d->json_buf[i] = jbuf[i];
    d->last_json_bytes = jlen;
    d->last_io_errno = 0u;
    return 1;
}

int slate_host_run_sd_bench(volatile struct slate_data *d) {
    char path[SLATE_PATH_MAX];
    (void)sl_format_bench_path(path, g_out_dir);
    u8 *chunk = (u8 *)malloc(SLATE_BENCH_CHUNK_BYTES);
    if (!chunk) return 0;
    for (u32 i = 0u; i < SLATE_BENCH_CHUNK_BYTES; i++) {
        chunk[i] = (u8)(((i * 131u) ^ (i >> 8u) ^ 0xA5u) & 0xFFu);
    }

    u64 t0 = host_monotonic_ns();
    u64 written = 0ULL;
    int ok = 1;
#ifdef _WIN32
    FILE *fp = fopen(path, "wb");
    if (!fp) { free(chunk); return 0; }
    while (written < (u64)g_bench_total_bytes) {
        size_t nw = fwrite(chunk, 1, SLATE_BENCH_CHUNK_BYTES, fp);
        if (nw != SLATE_BENCH_CHUNK_BYTES) { ok = 0; break; }
        written += (u64)nw;
    }
    if (ok) fflush(fp);
    fclose(fp);
    (void)remove(path);
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { free(chunk); return 0; }
    while (written < (u64)g_bench_total_bytes) {
        u32 off = 0u;
        while (off < SLATE_BENCH_CHUNK_BYTES) {
            ssize_t nw = write(fd, chunk + off, SLATE_BENCH_CHUNK_BYTES - off);
            if (nw <= 0) { ok = 0; break; }
            off += (u32)nw;
            written += (u64)nw;
        }
        if (!ok) break;
    }
    if (ok) (void)fsync(fd);
    (void)close(fd);
    (void)unlink(path);
#endif
    u64 t1 = host_monotonic_ns();
    free(chunk);
    if (!ok || written == 0ULL) return 0;

    u64 dt_ns = (t1 > t0) ? (t1 - t0) : 1000000ULL;
    u32 mb_s = 0u, mbps = 0u, accent = UX_ACCENT_TEAL;
    sl_calc_bench_rates(written, dt_ns, &mb_s, &mbps);
    d->bench_mb_s = mb_s;
    d->bench_mbps = mbps;
    char tbuf[48];
    (void)sl_format_bench_toast(tbuf, mb_s, mbps, &accent);
    slate_emit_toast(tbuf, accent, 3200u);
    return 1;
}

int slate_host_write_clip_flag(volatile struct slate_data *d, u32 rating, const struct slate_snapshot *snap) {
    char csv_path[SLATE_PATH_MAX];
    char tmp_path[SLATE_PATH_MAX];
    char row_buf[SLATE_CSV_ROW_MAX];
    char clip_name[SLATE_CLIP_NAME_MAX];
    (void)sl_format_flag_csv_path(csv_path, g_out_dir);
    (void)sl_format_flag_tmp_path(tmp_path, g_out_dir);

    u32 fseq = d->flag_seq + 1u;
    d->flag_seq = fseq;
    u32 fb_num = (snap && snap->take >= 1u) ? snap->take : fseq;
    if (g_mock_sd_clip_override[0] != '\0') {
        sl_sanitize_clip_filename(g_mock_sd_clip_override, fb_num, clip_name);
    } else if (g_mock_clip[0] != '\0') {
        sl_sanitize_clip_filename(g_mock_clip, fb_num, clip_name);
    } else {
        sl_sanitize_clip_filename(NULL, fb_num, clip_name);
    }

    char existing[16384];
    char out_csv[16384];
    u32 ex_len = 0u;
    FILE *rfp = fopen(csv_path, "rb");
    if (rfp) {
        ex_len = (u32)fread(existing, 1, sizeof(existing) - 1u, rfp);
        fclose(rfp);
    }
    existing[ex_len] = '\0';

    u32 row_len = sl_format_flag_csv_row(row_buf, clip_name, rating, snap, g_mock_utc_epoch);
    u32 out_len = sl_build_updated_flag_csv(out_csv, (u32)sizeof(out_csv), existing, ex_len, row_buf, row_len);
    if (out_len == 0u) return 0;

    FILE *wfp = fopen(tmp_path, "wb");
    if (!wfp) return 0;
    size_t nw = fwrite(out_csv, 1, out_len, wfp);
    fflush(wfp);
    fclose(wfp);
    if (nw != out_len) {
        (void)remove(tmp_path);
        return 0;
    }
    (void)remove(csv_path);
    if (rename(tmp_path, csv_path) != 0) {
        (void)remove(tmp_path);
        return 0;
    }

    for (u32 i = 0u; i < SLATE_CLIP_NAME_MAX; i++) d->flag_last_clip[i] = clip_name[i];
    for (u32 i = 0u; i < SLATE_PATH_MAX; i++) d->flag_csv_path[i] = csv_path[i];
    for (u32 i = 0u; i < SLATE_CSV_ROW_MAX; i++) d->flag_last_row[i] = row_buf[i];
    d->flag_last_rating = rating;
    d->last_io_errno = 0u;

    char tbuf[48];
    u32 accent = UX_ACCENT_TEAL;
    (void)sl_format_flag_toast(tbuf, clip_name, rating, &accent);
    slate_emit_toast(tbuf, accent, SLATE_TOAST_STD_MS);
    return 1;
}

int slate_host_spawn_worker(void) {
    g_worker_runs++;
    slate_io_worker_main(NULL);
    return 1;
}

u32 slate_host_label_make(void) {
    g_slate_host_data.label_id = 0x01000501u;
    return 1u;
}

static void reset_env(void) {
    memset(&g_slate_host_data, 0, sizeof(g_slate_host_data));
    memset(&g_slate_natv_bus, 0, sizeof(g_slate_natv_bus));
    g_slate_natv_bus_ptr = &g_slate_natv_bus;
    g_mock_menu_open = 0u;
    g_mock_rec_status = 0u;
    g_mock_tc[0] = 1u; g_mock_tc[1] = 12u; g_mock_tc[2] = 34u; g_mock_tc[3] = 8u;
    g_mock_rec_time_s = 0u;
    strcpy(g_mock_clip, "C0042.MP4");
    g_mock_focal = 35u; g_mock_aper_x10 = 28u; g_mock_snum = 1u; g_mock_sden = 48u;
    g_mock_iso = 800u; g_mock_wb = 5600u; g_mock_pp = 8u; g_mock_log = 1u;
    g_mock_apsc = 0u; g_mock_temp = 38;
    g_mock_board_temp = 41; g_mock_hours_m = 127u;
    g_mock_pitch_x10 = -25; g_mock_roll_x10 = 12;
    g_mock_beep_ok = 1;
    g_beep_calls = 0u;
    g_cp_hidden_state = 0u;
    g_cp_hide_calls = 0u;
    g_cp_show_calls = 0u;
    g_toast_calls = 0u;
    g_last_toast_prio = 0u;
    g_last_toast_acc = 0u;
    g_last_toast[0] = '\0';
    g_worker_runs = 0u;
    g_mock_utc_epoch = 1798765432ULL;
    g_mock_sysmode = 3u;
    g_mock_sd_clip_override[0] = '\0';
}

static void test_tc_and_sanitization(void) {
    u8 hh, mm, ss, ff, dr;
    /* 1. 4-u32 binary fields */
    sl_decode_smpte_tc(1u, 23u, 45u, 19u, 0u, &hh, &mm, &ss, &ff, &dr);
    CHECK(hh == 1u && mm == 23u && ss == 45u && ff == 19u && dr == 0u);

    /* 2. Packed BCD 0x14593024 -> 14:59:30;24 (drop-frame bit) */
    sl_decode_smpte_tc(0x14593024u, 1u, 0u, 0u, 0u, &hh, &mm, &ss, &ff, &dr);
    CHECK(hh == 14u && mm == 59u && ss == 30u && ff == 24u && dr == 1u);

    /* 3. Zero/invalid TC falls back cleanly to rec_time_s = 3725s -> 01:02:05:00 */
    sl_decode_smpte_tc(0u, 0u, 0u, 0u, 3725u, &hh, &mm, &ss, &ff, &dr);
    CHECK(hh == 1u && mm == 2u && ss == 5u && ff == 0u && dr == 0u);

    /* 4. Clip stem sanitizer blocks traversal & strips paths/extensions */
    char stem[SLATE_STEM_MAX];
    sl_sanitize_clip_stem("C0042.MP4", 16u, 1u, 1u, 1u, stem);
    CHECK(strcmp(stem, "C0042") == 0);
    sl_sanitize_clip_stem("/mnt/sd/PRIVATE/M4ROOT/CLIP/A003C017.MP4", 64u, 1u, 1u, 1u, stem);
    CHECK(strcmp(stem, "A003C017") == 0);
    sl_sanitize_clip_stem("../../../etc/passwd", 32u, 2u, 5u, 9u, stem);
    CHECK(strcmp(stem, "passwd") == 0);
    CHECK(strstr(stem, "..") == NULL && strchr(stem, '/') == NULL);
    sl_sanitize_clip_stem("///...!!!", 16u, 2u, 5u, 9u, stem);
    CHECK(strcmp(stem, "R02_S05_T09") == 0);
    sl_sanitize_clip_stem("", 0u, 1u, 1u, 1u, stem);
    CHECK(strcmp(stem, "R01_S01_T01") == 0);

    /* 5. Path isolation: strictly PRIVATE/CINEMALAB, NEVER M4ROOT or DATABASE.BIN */
    struct slate_snapshot s;
    memset(&s, 0, sizeof(s));
    strcpy(s.clip_stem, "C0042");
    char path[SLATE_PATH_MAX];
    sl_format_sidecar_path(path, "/mnt/sd/PRIVATE/CINEMALAB", &s);
    CHECK(strcmp(path, "/mnt/sd/PRIVATE/CINEMALAB/C0042_SLATE.JSON") == 0);
    CHECK(strstr(path, "M4ROOT") == NULL && strstr(path, "DATABASE") == NULL);

    /* 6. Wave 31 LiveView SID classifier & ScreenManager z-order resolver */
    CHECK(sl_is_liveview_sid(0u) == 1u && sl_is_liveview_sid(3u) == 1u && sl_is_liveview_sid(1u) == 1u);
    CHECK(sl_is_liveview_sid(0x2e1u) == 0u && sl_is_liveview_sid(0x4b7u) == 0u && sl_is_liveview_sid(0xc4u) == 0u);
    u64 view9[9] = { 0 };
    u64 ctrl3[3] = { 0x123456ULL, 0ULL, 0ULL };
    u32 sid3[3]  = { 0u, 0u, 0u };
    CHECK(sl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u); /* Pure LiveView */
    view9[1] = 0x999999ULL; /* Main Menu overlay on Group 0 f18=1 while LiveView sits underneath! */
    CHECK(sl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u);
    CHECK(sl_is_liveview_sid(sl_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0u);

    /* 7. Cinema Roll letter/number formatter */
    char lbl[48];
    lbl[0] = '\0';
    sl_format_rst_label(lbl, 0u, sizeof(lbl), 1u, 1u, 2u);
    CHECK(strcmp(lbl, "ROLL A SC01 TK02") == 0);
    lbl[0] = '\0';
    sl_format_rst_label(lbl, 0u, sizeof(lbl), 26u, 12u, 9u);
    CHECK(strcmp(lbl, "ROLL Z SC12 TK09") == 0);
    lbl[0] = '\0';
    sl_format_rst_label(lbl, 0u, sizeof(lbl), 27u, 3u, 4u);
    CHECK(strcmp(lbl, "ROLL 27 SC03 TK04") == 0);
}

static void dump_raw_rgba4444(const char *fname, const u16 *fb, u32 w, u32 h) {
    if (g_render_dir[0] == '\0') return;
    char p[320];
    snprintf(p, sizeof(p), "%s/%s", g_render_dir, fname);
    FILE *fp = fopen(p, "wb");
    if (fp) {
        (void)fwrite(fb, sizeof(u16), (size_t)w * (size_t)h, fp);
        fclose(fp);
    }
}

static void test_menu_exit_deferral_and_2s_optical_clapboard(void) {
    reset_env();
    CHECK(slate_avail() == 0u); /* 0 = ENABLED in Sony inhibit ABI! */
    CHECK(slate_cond() == 1u);
    CHECK(g_slate_host_data.label == 1u);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);
    /* Wave 32.3 Fix A: Starts cleanly Off (Row 0 = "Off", auto_log == 0)! */
    CHECK(g_slate_host_data.auto_log == 0u);
    CHECK(slate_get() == SLATE_ROW_OFF);
    CHECK(strcmp(SLATE_LABELS[1].text, "Off") == 0);
    CHECK(strcmp(SLATE_LABELS[2].text, "Show Slate Card") == 0);

    /* PART A: Trigger Row 1 (Show Slate Card) INSIDE Sony's opaque Menu (menu_open == 1)!
     * MUST defer optical clapboard + sync beep + 120-frame countdown until Menu exit (!menu_open)! */
    g_mock_menu_open = 1u;
    slate_set(SLATE_ROW_CLAP_BEEP);
    CHECK(slate_get() == SLATE_ROW_CLAP_BEEP);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_CLAP_BEEP]) == 1u);
    CHECK(slate_get() == SLATE_ROW_CLAP_BEEP);

    CHECK(g_slate_host_data.card_armed == 1u && g_slate_host_data.card_armed_cnt == 1u);
    CHECK(g_slate_host_data.card_frames == 0u); /* Not prematurely ticking! */
    CHECK(g_beep_calls == 0u && g_slate_host_data.json_ok == 0u && g_slate_host_data.take == 1u);
    CHECK(strcmp(g_last_toast, "SLATE ARMED \xE2\x80\x94 EXIT MENU TO CLAP") == 0);
    CHECK(g_last_toast_acc == UX_ACCENT_GOLD);

    /* Polling slate_render_offbitmap while Menu is STILL open MUST NOT render or consume card! */
    u16 *fb_flash = (u16 *)calloc(640u * 480u, sizeof(u16));
    u16 *fb_hold  = (u16 *)calloc(640u * 480u, sizeof(u16));
    u16 *fb_tmp   = (u16 *)calloc(640u * 480u, sizeof(u16));
    CHECK(fb_flash && fb_hold && fb_tmp);
    for (u32 k = 0u; k < 20u; k++) {
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
        CHECK(slate_render_offbitmap(fb_tmp, 640u, 480u, 640u, 1u, 3u) == 0u);
    }
    CHECK(g_slate_host_data.card_armed == 1u && g_slate_host_data.card_renders == 0u);
    for (u32 i = 0u; i < 640u * 480u; i++) CHECK(fb_tmp[i] == 0u);

    /* PART B: User exits Sony's Menu -> LiveView (!menu_open)!
     * Probe returns 1u; first draw fires sync beep + live TC + JSON sidecar + 6-frame flash + 120-frame (2.0s) hold! */
    g_mock_menu_open = 0u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 1u);
    CHECK(g_slate_host_data.card_armed == 1u); /* Probe is side-effect-free */

    /* Frame 1 (of 120): bright white optical sync clap flash! */
    CHECK(slate_render_offbitmap(fb_flash, 640u, 480u, 640u, 1u, 3u) == 1u);
    CHECK(g_slate_host_data.card_armed == 0u);
    CHECK(g_beep_calls == 1u && g_slate_host_data.beep_ok == 1u);
    CHECK(g_cp_hidden_state == 1u && g_cp_hide_calls == 1u && g_cp_show_calls == 0u); /* CP Shutter/F-stop/ISO hidden! */
    CHECK(g_slate_host_data.json_ok == 1u && g_slate_host_data.json_fail == 0u);
    CHECK(g_slate_host_data.take == 2u); /* Auto-bumped after clap! */
    CHECK(g_slate_host_data.card_flash_frames == SLATE_CARD_FLASH_FRAMES - 1u); /* 5 left */
    CHECK(g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES - 1u);        /* 119 left */
    CHECK(strstr(g_last_toast, "ROLL A SC01 TK01") != NULL && strstr(g_last_toast, "CLAP 2.0S") != NULL);
    dump_raw_rgba4444("slate_flash_640x480.rgba4444", fb_flash, 640u, 480u);

    /* Frames 2..6 (5 more flash frames -> total 6 frames / ~100 ms white sync clap flash) */
    for (u32 f = 2u; f <= SLATE_CARD_FLASH_FRAMES; f++) {
        memset(fb_tmp, 0, 640u * 480u * sizeof(u16));
        CHECK(slate_render_offbitmap(fb_tmp, 640u, 480u, 640u, 1u, 3u) == 1u);
        CHECK(g_slate_host_data.card_flash_frames == SLATE_CARD_FLASH_FRAMES - f);
        CHECK(g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES - f);
    }
    CHECK(g_slate_host_data.card_flash_frames == 0u && g_slate_host_data.card_frames == 114u);

    /* Frames 7..120 (114 readable hold frames -> total 120 frames = 2.0 s @ 60 fps!) */
    for (u32 f = SLATE_CARD_FLASH_FRAMES + 1u; f <= SLATE_CARD_HOLD_FRAMES; f++) {
        u16 *target = (f == 30u) ? fb_hold : fb_tmp;
        memset(target, 0, 640u * 480u * sizeof(u16));
        CHECK(slate_render_offbitmap(target, 640u, 480u, 640u, 1u, 3u) == 1u);
        CHECK(g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES - f);
    }
    dump_raw_rgba4444("slate_hold_640x480.rgba4444", fb_hold, 640u, 480u);

    /* Frame 121: strictly idle (0u), total renders == 120u (exact 2.0 s @ 60 fps), menu returns to Off! */
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(slate_render_offbitmap(fb_tmp, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.card_renders == SLATE_CARD_HOLD_FRAMES);
    CHECK(g_cp_hidden_state == 0u && g_cp_show_calls == 1u); /* CP Shutter/F-stop/ISO restored on frame 120! */
    CHECK(slate_get() == SLATE_ROW_OFF);

    /* Verify 100% FULL-SCREEN FLUSH (x=0..639 AND y=0..479 — zero top/bottom letterbox bars!) */
    u32 flash_top_bar_white = 0u, hold_top_bar_black = 0u, hold_top_bar_white = 0u;
    for (u32 y = 0u; y < 480u; y++) {
        CHECK(fb_flash[y * 640u + 0u]   != 0u);
        CHECK(fb_flash[y * 640u + 639u] != 0u);
        CHECK(fb_hold[y * 640u + 0u]    != 0u);
        CHECK(fb_hold[y * 640u + 639u]  != 0u);
        for (u32 x = 0u; x < 640u; x++) {
            CHECK(fb_flash[y * 640u + x] != 0u);
            CHECK(fb_hold[y * 640u + x] != 0u);
            if (y >= 8u && y < 68u) {
                if (fb_flash[y * 640u + x] == 0xFFFFu) flash_top_bar_white++;
                if (fb_hold[y * 640u + x] == 0xFFFFu)  hold_top_bar_white++;
                if (fb_hold[y * 640u + x] == 0x000Fu)  hold_top_bar_black++;
            }
        }
    }
    /* Flash frame top band is predominantly solid white (>80%), hold frame has 50/50 B&W symmetric chevrons! */
    CHECK(flash_top_bar_white > hold_top_bar_white + 10000u);
    CHECK(hold_top_bar_white > 15000u && hold_top_bar_black > 15000u);
    /* Wave 39: Verify flush bottom-edge countdown bar & corner alignment ticks (ZERO wasted bottom letterbox!) */
    CHECK(fb_hold[473u * 640u + 100u] == 0xFA2Fu); /* Gold countdown bar sits flush at bottom y=471..476! */
    CHECK(fb_hold[7u   * 640u + 7u]   == 0xFA2Fu && fb_hold[7u * 640u + 632u] == 0xFA2Fu); /* Top corner ticks! */
    CHECK(fb_hold[472u * 640u + 7u]   == 0xFA2Fu && fb_hold[472u * 640u + 632u] == 0xFA2Fu); /* Bottom corner ticks! */
    /* Wave 39: Color profile resolver verifies S-LOG3, S-CINE (PP11), HLG3 (PP10), REC709 */
    {
        char ct[16];
        struct slate_snapshot cs;
        memset(&cs, 0, sizeof(cs));
        cs.log_shoot = 1u; slate_resolve_color_tag(&cs, ct); CHECK(strcmp(ct, "S-LOG3") == 0);
        cs.log_shoot = 0u; cs.pp = 11u; slate_resolve_color_tag(&cs, ct); CHECK(strcmp(ct, "S-CINE") == 0);
        cs.pp = 10u; slate_resolve_color_tag(&cs, ct); CHECK(strcmp(ct, "HLG3") == 0);
        cs.pp = 0u;  slate_resolve_color_tag(&cs, ct); CHECK(strcmp(ct, "REC709") == 0);
    }

    /* Read back written JSON file from disk and verify structure + fields */
    FILE *fp = fopen(g_slate_host_data.last_path, "rb");
    CHECK(fp != NULL);
    char disk_json[SLATE_JSON_MAX];
    size_t nr = fread(disk_json, 1, sizeof(disk_json) - 1u, fp);
    fclose(fp);
    disk_json[nr] = '\0';
    CHECK(nr == g_slate_host_data.last_json_bytes);
    CHECK(disk_json[0] == '{' && disk_json[nr - 2] == '}');
    CHECK(strstr(disk_json, "\"schema\": \"a7cii.slate.v1\"") != NULL);
    {
        const char bad_l[5] = { 0x68, 0x72, 0x6e, 0x74, 0 };
        const char bad_u[5] = { 0x48, 0x52, 0x4e, 0x54, 0 };
        CHECK(strstr(disk_json, bad_l) == NULL && strstr(disk_json, bad_u) == NULL);
    }
    CHECK(strstr(disk_json, "\"clip\": \"C0042\"") != NULL);
    CHECK(strstr(disk_json, "\"tc\": \"01:12:34:08\"") != NULL);
    CHECK(strstr(disk_json, "\"shutter\": \"1/48\"") != NULL);
    CHECK(strstr(disk_json, "\"focal_mm\": 35") != NULL);
    CHECK(strstr(disk_json, "\"aperture_x10\": 28") != NULL);
    CHECK(strstr(disk_json, "\"iso\": 800") != NULL);
    CHECK(strstr(disk_json, "\"wb_k\": 5600") != NULL);
    CHECK(strstr(disk_json, "\"cmos_c\": 38") != NULL);
    CHECK(strstr(disk_json, "\"board_c\": 41") != NULL);
    CHECK(strstr(disk_json, "\"hours_m\": 127") != NULL);
    CHECK(strstr(disk_json, "\"pitch_x10\": -25") != NULL);
    CHECK(strstr(disk_json, "\"roll_x10\": 12") != NULL);
    CHECK(strstr(disk_json, "\"beep_sync\": true") != NULL);
    CHECK(strstr(disk_json, "\"crop\": \"FF\"") != NULL);

    /* PART C: Direct LiveView Custom-Key trigger (!menu_open) fires immediately without waiting! */
    g_mock_menu_open = 0u;
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_CLAP_BEEP]) == 1u);
    CHECK(g_slate_host_data.card_armed == 0u);
    CHECK(g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES);
    CHECK(g_slate_host_data.card_flash_frames == SLATE_CARD_FLASH_FRAMES);
    CHECK(g_beep_calls == 2u && g_slate_host_data.take == 3u);
    CHECK(slate_get() == SLATE_ROW_CLAP_BEEP);

    /* Test ABGR8888 (fmt == 2, real Sony OffBitmap 32-bit format) 960x540 100% full-screen flush rendering */
    g_slate_host_data.card_frames = 1u;
    g_slate_host_data.card_flash_frames = 0u;
    u32 *fb8888 = (u32 *)calloc(960u * 540u, sizeof(u32));
    CHECK(fb8888 != NULL);
    CHECK(slate_render_offbitmap(fb8888, 960u, 540u, 960u, 2u, 3u) == 1u);
    CHECK(g_slate_host_data.card_frames == 0u);
    u32 nz = 0u;
    for (u32 i = 0u; i < 960u * 540u; i++) if (fb8888[i] != 0u) nz++;
    CHECK(nz == 960u * 540u);
    CHECK(fb8888[0] != 0u && fb8888[539u * 960u + 959u] != 0u);
    free(fb8888);

    /* Test 1024x768 EVF RGBA4444 (fmt == 1) 100% full-screen flush rendering (x=0..1023, y=0..767!) */
    g_slate_host_data.card_frames = 1u;
    g_slate_host_data.card_flash_frames = 0u;
    u16 *fb_evf = (u16 *)calloc(1024u * 768u, sizeof(u16));
    CHECK(fb_evf != NULL);
    CHECK(slate_render_offbitmap(fb_evf, 1024u, 768u, 1024u, 1u, 3u) == 1u);
    u32 evf_nz = 0u;
    for (u32 i = 0u; i < 1024u * 768u; i++) if (fb_evf[i] != 0u) evf_nz++;
    CHECK(evf_nz == 1024u * 768u);
    CHECK(fb_evf[0] != 0u && fb_evf[767u * 1024u + 1023u] != 0u);
    free(fb_evf);
    free(fb_flash);
    free(fb_hold);
    free(fb_tmp);
}

static void test_off_toggle_and_cancel(void) {
    reset_env();
    slate_avail();
    CHECK(slate_get() == SLATE_ROW_OFF && g_slate_host_data.auto_log == 0u);

    /* 1. Off cancels an ARMED Menu-deferred card before exiting Menu */
    g_mock_menu_open = 1u;
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_CLAP_BEEP]) == 1u);
    CHECK(g_slate_host_data.card_armed == 1u && slate_get() == SLATE_ROW_CLAP_BEEP);
    slate_set(SLATE_ROW_OFF);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_OFF]) == 1u);
    CHECK(g_slate_host_data.card_armed == 0u && g_slate_host_data.card_frames == 0u);
    CHECK(g_slate_host_data.auto_log == 0u && slate_get() == SLATE_ROW_OFF);
    CHECK(strcmp(g_last_toast, "SLATE \xC2\xB7 OFF") == 0 && g_last_toast_acc == UX_ACCENT_SLATE);
    /* Exiting Menu after Off MUST NOT fire clap/beep/JSON! */
    g_mock_menu_open = 0u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_beep_calls == 0u && g_slate_host_data.json_ok == 0u);

    /* 2. Off cancels an ACTIVE mid-countdown card + disables Auto-Log simultaneously */
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
    CHECK(g_slate_host_data.auto_log == 1u && slate_get() == SLATE_ROW_AUTOLOG);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_CLAP_BEEP]) == 1u);
    CHECK(g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES);
    CHECK(g_cp_hidden_state == 1u);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_OFF]) == 1u);
    CHECK(g_cp_hidden_state == 0u); /* SLATE_ROW_OFF restores CP exposure widgets immediately! */
    CHECK(g_slate_host_data.card_frames == 0u && g_slate_host_data.card_flash_frames == 0u);
    CHECK(g_slate_host_data.card_armed == 0u && g_slate_host_data.auto_log == 0u);
    CHECK(slate_get() == SLATE_ROW_OFF);
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(strcmp(g_last_toast, "SLATE \xC2\xB7 OFF") == 0);
}

static void test_roll_scene_take_and_rec_autolog(void) {
    reset_env();
    slate_avail();

    /* Next Take -> ROLL A SC01 TK02 */
    slate_set(SLATE_ROW_NEXT_TAKE); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_TAKE]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_TAKE);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 2u);
    CHECK(strcmp(g_last_toast, "ROLL A SC01 TK02") == 0);

    /* Next Scene -> ROLL A SC02 TK01 */
    slate_set(SLATE_ROW_NEXT_SCENE); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_SCENE]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_SCENE);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 2u && g_slate_host_data.take == 1u);
    CHECK(strcmp(g_last_toast, "ROLL A SC02 TK01") == 0);

    /* Next Roll -> ROLL B SC01 TK01 */
    slate_set(SLATE_ROW_NEXT_ROLL); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_ROLL]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_ROLL);
    CHECK(g_slate_host_data.roll == 2u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);
    CHECK(strcmp(g_last_toast, "ROLL B SC01 TK01") == 0);

    /* Starts cleanly Off (auto_log == 0): REC cycle produces ZERO auto-log dumps until user enables Auto-Log! */
    g_mock_rec_status = 2u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    g_mock_rec_status = 0u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    CHECK(g_slate_host_data.json_ok == 0u);

    /* Enable Auto-Log ON -> highlights Row 2 (SLATE_ROW_AUTOLOG) */
    slate_set(SLATE_ROW_AUTOLOG); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
    CHECK(g_slate_host_data.auto_log == 1u && slate_get() == SLATE_ROW_AUTOLOG);
    CHECK(strcmp(g_last_toast, "SLATE AUTO-LOG: ON") == 0);

    /* REC-edge Auto-Log: 0 -> 2 (captures TC-in 01:12:34:08) -> 2 -> 0 (writes JSON, bumps T01->T02!) */
    strcpy(g_mock_clip, "C0099.MP4");
    g_mock_rec_status = 0u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    g_mock_rec_status = 2u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.rec_edge_in == 1u);

    /* Simulate TC clearing to 0 on REC stop -> must preserve TC-in! */
    g_mock_tc[0] = g_mock_tc[1] = g_mock_tc[2] = g_mock_tc[3] = 0u;
    g_mock_rec_time_s = 0u;
    g_mock_rec_status = 0u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.rec_edge_out == 1u);
    CHECK(g_slate_host_data.json_ok == 1u);
    CHECK(g_slate_host_data.take == 2u);
    CHECK(strstr(g_slate_host_data.json_buf, "\"clip\": \"C0099\"") != NULL);
    CHECK(strstr(g_slate_host_data.json_buf, "\"tc\": \"01:12:34:08\"") != NULL);
    CHECK(strstr(g_slate_host_data.json_buf, "\"auto_log\": true") != NULL);

    /* Toggle Auto-Log OFF -> clear UXMB toast, menu highlight returns to Row 0 ("Off"), REC cycle produces NO extra dump */
    slate_set(SLATE_ROW_AUTOLOG); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
    CHECK(g_slate_host_data.auto_log == 0u && slate_get() == SLATE_ROW_OFF);
    CHECK(strcmp(g_last_toast, "SLATE AUTO-LOG: OFF") == 0);
    g_mock_rec_status = 2u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    g_mock_rec_status = 0u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    CHECK(g_slate_host_data.json_ok == 1u);
    /* Toggle Auto-Log back ON -> clear UXMB toast */
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
    CHECK(g_slate_host_data.auto_log == 1u && slate_get() == SLATE_ROW_AUTOLOG && strcmp(g_last_toast, "SLATE AUTO-LOG: ON") == 0);

    /* Manual Dump JSON Now */
    slate_set(SLATE_ROW_DUMP_JSON); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_DUMP_JSON]) == 1u);
    CHECK(slate_get() == SLATE_ROW_DUMP_JSON);
    CHECK(g_slate_host_data.json_ok == 2u);

    /* Next Roll wraps 99 -> 1 cleanly */
    g_slate_host_data.roll = SLATE_MAX_ROLL;
    slate_set(SLATE_ROW_NEXT_ROLL); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_ROLL]) == 1u);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);

    /* L38 shutdown gate: suppresses card renders & restores CP widgets cleanly */
    g_slate_host_data.card_frames = 5u;
    g_slate_host_data.cp_widget_hidden = 1u; g_cp_hidden_state = 1u;
    g_slate_host_data.shutdown = 1u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_cp_hidden_state == 0u && g_slate_host_data.cp_widget_hidden == 0u);
}

static void test_wave25_sd_bench(void) {
    reset_env();
    slate_avail();

    /* 1. Pure integer bitrate calculator & tier classification */
    {
        u32 mb_s = 0u, mbps = 0u, acc = 99u;
        char tb[48];
        /* 8 MiB in 59,074,704 ns -> 142 MB/s, 1136 Mbps -> 5.7K 300M OK */
        sl_calc_bench_rates(8388608ULL, 59074704ULL, &mb_s, &mbps);
        CHECK(mb_s == 142u && mbps == 1136u);
        sl_format_bench_toast(tb, mb_s, mbps, &acc);
        CHECK(strcmp(tb, "SD 142MB/S (1136M) * 5.7K 300M OK") == 0 && acc == UX_ACCENT_TEAL);

        /* 28 MB/s = 224 Mbps -> 4K PRO OK */
        sl_format_bench_toast(tb, 28u, 224u, &acc);
        CHECK(strcmp(tb, "SD 28MB/S (224M) * 4K PRO OK") == 0 && acc == UX_ACCENT_CYAN);

        /* 18 MB/s = 144 Mbps -> 4K STD OK */
        sl_format_bench_toast(tb, 18u, 144u, &acc);
        CHECK(strcmp(tb, "SD 18MB/S (144M) * 4K STD OK") == 0 && acc == UX_ACCENT_GOLD);

        /* 9 MB/s = 72 Mbps -> SLOW CARD */
        sl_format_bench_toast(tb, 9u, 72u, &acc);
        CHECK(strcmp(tb, "SD 9MB/S (72M) * SLOW CARD") == 0 && acc == UX_ACCENT_WARN);
    }

    /* 2. Row 7 (610: SD Speed Bench): real POSIX write + fsync + CLOCK_MONOTONIC + immediate unlink! */
    slate_set(SLATE_ROW_SD_BENCH);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_SD_BENCH]) == 1u);
    CHECK(slate_get() == SLATE_ROW_SD_BENCH);
    CHECK(g_slate_host_data.bench_ok == 1u && g_slate_host_data.bench_fail == 0u);
    CHECK(g_slate_host_data.bench_mb_s > 0u && g_slate_host_data.bench_mbps >= g_slate_host_data.bench_mb_s * 7u);
    CHECK(strstr(g_last_toast, "SD ") != NULL && strstr(g_last_toast, "MB/S (") != NULL);

    /* Confirm BENCH.TMP was IMMEDIATELY unlinked (0 bytes left on SD!) */
    char bpath[SLATE_PATH_MAX];
    sl_format_bench_path(bpath, g_out_dir);
    FILE *chk = fopen(bpath, "rb");
    CHECK(chk == NULL);
}

static int g_w40_fsys_scenario = 0;
static u32 g_w40_fsys_probes = 0u;
static u32 g_w40_fsys_nand_probes = 0u;
static u32 g_w40_fsys_mount_mask = 0u;

static int w40_mock_gdl(const char *dev) {
    g_w40_fsys_probes++;
    if (dev && strstr(dev, "nflash") != NULL) g_w40_fsys_nand_probes++;
    if (g_w40_fsys_scenario == 1) {
        if (dev && strcmp(dev, "/dev/mmca") == 0)  return 0;
        if (dev && strcmp(dev, "/dev/mmcaa") == 0) return 'A';
        return 0;
    }
    if (g_w40_fsys_scenario == 2) {
        if (dev && strcmp(dev, "/dev/mmcba") == 0) return 'b';
        return 0;
    }
    if (g_w40_fsys_scenario == 3) {
        if (dev && strcmp(dev, "/dev/nflasha15") == 0) return 'Z';
        return 0;
    }
    return 0;
}

static u32 w40_mock_gmd(void) { return g_w40_fsys_mount_mask; }

static void test_wave40_fsys_mmcaa_and_zero_nand(void) {
    g_w40_fsys_scenario = 1; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = (1u << ('A' - 'A'));
    CHECK(slate_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'A');
    CHECK(g_w40_fsys_probes == 4u && g_w40_fsys_nand_probes == 0u);
    CHECK(slate_probe_sd_drive(w40_mock_gdl, NULL) == 'A');

    g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
    CHECK(slate_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0);

    g_w40_fsys_scenario = 2; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
    CHECK(slate_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'B' && g_w40_fsys_nand_probes == 0u);

    g_w40_fsys_scenario = 3; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = 0xFFFFFFFFu;
    CHECK(slate_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0);
    CHECK(g_w40_fsys_probes == 31u && g_w40_fsys_nand_probes == 0u);

    u8 slots[3 * 0x70];
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/nondev/rm2", 11);
    slots[0x19] = 'C';
    slots[0x1c] = 3u;
    g_w40_fsys_mount_mask = (1u << ('C' - 'A'));
    CHECK(slate_probe_sd_drive_slots(NULL, w40_mock_gmd, slots) == 'C');
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/dev/nflasha15", 14);
    slots[0x19] = 'C';
    slots[0x1c] = 3u;
    g_w40_fsys_mount_mask = 0xFFFFFFFFu;
    CHECK(slate_probe_sd_drive_slots(NULL, w40_mock_gmd, slots) == 0);
}


/* Mock Ver. 2.01 Fsys_FindFirst / Fsys_FindNext harness for Wave 54 Clip Resolver */
struct mock_fsys_ent { const char *name; u8 is_dir; };
static const struct mock_fsys_ent *g_mock_ff_list = NULL;
static u32 g_mock_ff_cnt = 0u;
static u32 g_mock_ff_idx = 0u;
static int g_mock_ff_scenario = 0;

static const struct mock_fsys_ent k_mock_clip_mp4s[] = {
    { "C0040.MP4", 0u },
    { "C0040M01.XML", 0u },
    { "C0042.MP4", 0u },
    { "C0041.MP4", 0u },
    { ".hidden.MP4", 0u },
};
static const struct mock_fsys_ent k_mock_dcim_dirs[] = {
    { "100MSDCF", 1u },
    { "101MSDCF", 1u },
    { "..", 1u },
};
static const struct mock_fsys_ent k_mock_dcim_jpgs[] = {
    { "DSC00110.JPG", 0u },
    { "DSC00125.JPG", 0u },
    { "DSC00125.ARW", 0u },
    { "DSC00119.JPEG", 0u },
};

static int mock_fsys_findfirst(const char *pat, fsys_u8 attr, void *fctx) {
    (void)attr;
    memset(fctx, 0, 0xC28u);
    g_mock_ff_list = NULL;
    g_mock_ff_cnt = 0u;
    g_mock_ff_idx = 0u;
    if (g_mock_ff_scenario == 1) {
        if (strstr(pat, "M4ROOT/CLIP") != NULL) {
            g_mock_ff_list = k_mock_clip_mp4s;
            g_mock_ff_cnt = (u32)(sizeof(k_mock_clip_mp4s) / sizeof(k_mock_clip_mp4s[0]));
        } else if (strcmp(pat, "C:/DCIM/*") == 0) {
            g_mock_ff_list = k_mock_dcim_dirs;
            g_mock_ff_cnt = (u32)(sizeof(k_mock_dcim_dirs) / sizeof(k_mock_dcim_dirs[0]));
        } else if (strcmp(pat, "C:/DCIM/101MSDCF/*") == 0) {
            g_mock_ff_list = k_mock_dcim_jpgs;
            g_mock_ff_cnt = (u32)(sizeof(k_mock_dcim_jpgs) / sizeof(k_mock_dcim_jpgs[0]));
        }
    } else if (g_mock_ff_scenario == 2) {
        if (strcmp(pat, "C:/DCIM/*") == 0) {
            g_mock_ff_list = k_mock_dcim_dirs;
            g_mock_ff_cnt = (u32)(sizeof(k_mock_dcim_dirs) / sizeof(k_mock_dcim_dirs[0]));
        } else if (strcmp(pat, "C:/DCIM/101MSDCF/*") == 0) {
            g_mock_ff_list = k_mock_dcim_jpgs;
            g_mock_ff_cnt = (u32)(sizeof(k_mock_dcim_jpgs) / sizeof(k_mock_dcim_jpgs[0]));
        }
    }
    if (!g_mock_ff_list || g_mock_ff_cnt == 0u) return -1;
    u8 *p = (u8 *)fctx;
    *(const char **)(void *)(p + 0x00u) = g_mock_ff_list[0].name;
    p[0x26u] = g_mock_ff_list[0].is_dir ? 0x10u : 0x20u;
    g_mock_ff_idx = 1u;
    return 0;
}

static int mock_fsys_findnext(void *fctx) {
    if (!g_mock_ff_list || g_mock_ff_idx >= g_mock_ff_cnt) return -1;
    u8 *p = (u8 *)fctx;
    *(const char **)(void *)(p + 0x00u) = g_mock_ff_list[g_mock_ff_idx].name;
    p[0x26u] = g_mock_ff_list[g_mock_ff_idx].is_dir ? 0x10u : 0x20u;
    g_mock_ff_idx++;
    return 0;
}

static void test_wave54_clip_flagging(void) {
    /* 1. Pure integer helpers: cycle, rating strings, accents, media classifier, sanitizer, CSV format */
    CHECK(sl_flag_next_cycle(SLATE_FLAG_NONE) == SLATE_FLAG_KEEP);
    CHECK(sl_flag_next_cycle(SLATE_FLAG_KEEP) == SLATE_FLAG_OK);
    CHECK(sl_flag_next_cycle(SLATE_FLAG_OK)   == SLATE_FLAG_NG);
    CHECK(sl_flag_next_cycle(SLATE_FLAG_NG)   == SLATE_FLAG_KEEP);
    CHECK(strcmp(sl_flag_rating_str(SLATE_FLAG_KEEP), "KEEP") == 0);
    CHECK(strcmp(sl_flag_rating_str(SLATE_FLAG_OK),   "OK")   == 0);
    CHECK(strcmp(sl_flag_rating_str(SLATE_FLAG_NG),   "NG")   == 0);
    CHECK(sl_flag_toast_accent(SLATE_FLAG_KEEP) == UX_ACCENT_TEAL);
    CHECK(sl_flag_toast_accent(SLATE_FLAG_OK)   == UX_ACCENT_CYAN);
    CHECK(sl_flag_toast_accent(SLATE_FLAG_NG)   == UX_ACCENT_WARN);

    CHECK(sl_classify_media_ext("C0042.MP4") == 2u);
    CHECK(sl_classify_media_ext("c0042.mp4") == 2u);
    CHECK(sl_classify_media_ext("DSC00125.JPG") == 1u);
    CHECK(sl_classify_media_ext("DSC00125.jpeg") == 1u);
    CHECK(sl_classify_media_ext("C0042M01.XML") == 0u);
    CHECK(sl_classify_media_ext("DATABASE.BIN") == 0u);
    CHECK(sl_classify_media_ext("../C0042.MP4") == 0u);
    CHECK(sl_classify_media_ext(".hidden.MP4") == 0u);

    char fn[SLATE_CLIP_NAME_MAX];
    sl_sanitize_clip_filename("/mnt/sd/PRIVATE/M4ROOT/CLIP/C0042.MP4", 7u, fn);
    CHECK(strcmp(fn, "C0042.MP4") == 0);
    sl_sanitize_clip_filename("..//", 7u, fn);
    CHECK(strcmp(fn, "TAKE_0007") == 0);
    sl_sanitize_clip_filename(NULL, 42u, fn);
    CHECK(strcmp(fn, "TAKE_0042") == 0);

    char scode[16];
    scode[0] = '\0';
    sl_format_scene_code(scode, 0u, sizeof(scode), 1u, 1u);
    CHECK(strcmp(scode, "1A") == 0);
    scode[0] = '\0';
    sl_format_scene_code(scode, 0u, sizeof(scode), 2u, 12u);
    CHECK(strcmp(scode, "12B") == 0);

    /* CSV row format matches exact Wave 54 contract: clip_name,rating,smpte_tc,scene,take,utc_epoch */
    struct slate_snapshot s;
    memset(&s, 0, sizeof(s));
    s.roll = 1u; s.scene = 1u; s.take = 3u;
    s.tc_hh = 1u; s.tc_mm = 4u; s.tc_ss = 12u; s.tc_ff = 8u;
    char row[SLATE_CSV_ROW_MAX];
    u32 rlen = sl_format_flag_csv_row(row, "C0042.MP4", SLATE_FLAG_KEEP, &s, 1798765432ULL);
    CHECK(rlen > 0u && strcmp(row, "C0042.MP4,KEEP,01:04:12:08,1A,3,1798765432\n") == 0);

    /* Toast formatting preserves exact suffix even on long filenames */
    char tbuf[48];
    u32 acc = 99u;
    sl_format_flag_toast(tbuf, "C0042.MP4", SLATE_FLAG_KEEP, &acc);
    CHECK(strcmp(tbuf, "CLIP FLAG \xC2\xB7 C0042.MP4 -> KEEP") == 0 && acc == UX_ACCENT_TEAL);
    sl_format_flag_toast(tbuf, "C0042.MP4", SLATE_FLAG_OK, &acc);
    CHECK(strcmp(tbuf, "CLIP FLAG \xC2\xB7 C0042.MP4 -> OK") == 0 && acc == UX_ACCENT_CYAN);
    sl_format_flag_toast(tbuf, "C0042.MP4", SLATE_FLAG_NG, &acc);
    CHECK(strcmp(tbuf, "CLIP FLAG \xC2\xB7 C0042.MP4 -> NG") == 0 && acc == UX_ACCENT_WARN);
    sl_format_flag_toast(tbuf, "VERY_LONG_PRODUCTION_CLIP_NAME_000123.MP4", SLATE_FLAG_KEEP, &acc);
    CHECK(strlen(tbuf) <= 47u && strstr(tbuf, " -> KEEP") != NULL);

    /* Bounded CSV ring-trimming keeps header intact when buffer is small */
    char small_csv[140];
    u32 clen = sl_build_updated_flag_csv(small_csv, sizeof(small_csv), "", 0u, row, rlen);
    CHECK(clen == SLATE_CSV_HEADER_LEN + rlen);
    CHECK(strncmp(small_csv, SLATE_CSV_HEADER, SLATE_CSV_HEADER_LEN) == 0);
    char row2[SLATE_CSV_ROW_MAX];
    u32 r2len = sl_format_flag_csv_row(row2, "C0043.MP4", SLATE_FLAG_NG, &s, 1798765440ULL);
    char small_csv2[140];
    u32 c2len = sl_build_updated_flag_csv(small_csv2, sizeof(small_csv2), small_csv, clen, row2, r2len);
    CHECK(c2len > SLATE_CSV_HEADER_LEN && strncmp(small_csv2, SLATE_CSV_HEADER, SLATE_CSV_HEADER_LEN) == 0);
    CHECK(strstr(small_csv2, "C0043.MP4,NG,") != NULL);

    /* 2. Mock libInfraFsys.so Fsys_FindFirst/FindNext latest clip resolution (MP4, JPG, empty -> TAKE_####) */
    struct slate_flag_scratch *sc = (struct slate_flag_scratch *)calloc(1u, sizeof(struct slate_flag_scratch));
    CHECK(sc != NULL);
    g_mock_ff_scenario = 1;
    CHECK(slate_scan_latest_clip_fsys('C', mock_fsys_findfirst, mock_fsys_findnext, sc, 3u, 0u, NULL, 1u, fn) == 1);
    CHECK(strcmp(fn, "C0042.MP4") == 0);
    CHECK(slate_scan_latest_clip_fsys('C', mock_fsys_findfirst, mock_fsys_findnext, sc, 2u, 0u, NULL, 1u, fn) == 1);
    CHECK(strcmp(fn, "DSC00125.JPG") == 0);
    g_mock_ff_scenario = 2;
    CHECK(slate_scan_latest_clip_fsys('C', mock_fsys_findfirst, mock_fsys_findnext, sc, 3u, 0u, NULL, 1u, fn) == 1);
    CHECK(strcmp(fn, "DSC00125.JPG") == 0);
    g_mock_ff_scenario = 0;
    CHECK(slate_scan_latest_clip_fsys('C', mock_fsys_findfirst, mock_fsys_findnext, sc, 3u, 0u, NULL, 9u, fn) == 0);
    CHECK(strcmp(fn, "TAKE_0009") == 0);
    free(sc);

    /* 3. End-to-End Menu Row 6 (Standby/Playback) + NATV [UP]/[DN]/[TRASH] writing real CLIP_FLAGS.CSV */
    reset_env();
    char clean_csv_path[SLATE_PATH_MAX];
    sl_format_flag_csv_path(clean_csv_path, g_out_dir);
    (void)remove(clean_csv_path);
    slate_avail();
    g_mock_tc[0] = 1u; g_mock_tc[1] = 4u; g_mock_tc[2] = 12u; g_mock_tc[3] = 8u;
    g_slate_host_data.roll = 1u; g_slate_host_data.scene = 1u; g_slate_host_data.take = 3u;
    strcpy(g_mock_clip, "C0042.MP4");

    /* Tap 1 (Row 6 in Playback/Menu): flags KEEP (Emerald) */
    g_mock_sysmode = 4u;
    slate_set(SLATE_ROW_FLAG_CLIP);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_FLAG_CLIP]) == 1u);
    CHECK(g_slate_host_data.flag_ok == 1u && g_slate_host_data.flag_last_rating == SLATE_FLAG_KEEP);
    CHECK(strcmp(g_last_toast, "CLIP FLAG \xC2\xB7 C0042.MP4 -> KEEP") == 0 && g_last_toast_acc == UX_ACCENT_TEAL);
    CHECK(strcmp(g_slate_host_data.flag_last_row, "C0042.MP4,KEEP,01:04:12:08,1A,3,1798765432\n") == 0);

    /* Tap 2 (same clip): cycles KEEP -> OK (Cyan) */
    g_mock_utc_epoch = 1798765435ULL;
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_FLAG_CLIP]) == 1u);
    CHECK(g_slate_host_data.flag_ok == 2u && g_slate_host_data.flag_last_rating == SLATE_FLAG_OK);
    CHECK(strcmp(g_last_toast, "CLIP FLAG \xC2\xB7 C0042.MP4 -> OK") == 0 && g_last_toast_acc == UX_ACCENT_CYAN);

    /* Tap 3 (same clip): cycles OK -> NG (Warn) */
    g_mock_utc_epoch = 1798765439ULL;
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_FLAG_CLIP]) == 1u);
    CHECK(g_slate_host_data.flag_ok == 3u && g_slate_host_data.flag_last_rating == SLATE_FLAG_NG);
    CHECK(strcmp(g_last_toast, "CLIP FLAG \xC2\xB7 C0042.MP4 -> NG") == 0 && g_last_toast_acc == UX_ACCENT_WARN);

    /* New clip C0043.MP4 via NATV [UP]: resets cleanly to KEEP (Emerald)! */
    strcpy(g_mock_clip, "C0043.MP4");
    g_slate_host_data.take = 4u;
    g_mock_utc_epoch = 1798765500ULL;
    CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_UP) > 0u);
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.flag_ok == 4u && g_slate_host_data.flag_last_rating == SLATE_FLAG_KEEP);
    CHECK(strcmp(g_last_toast, "CLIP FLAG \xC2\xB7 C0043.MP4 -> KEEP") == 0 && g_last_toast_acc == UX_ACCENT_TEAL);

    /* Direct NG via NATV [TRASH] on C0043.MP4 -> appends NG (Warn) */
    g_mock_utc_epoch = 1798765510ULL;
    CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_TRASH) > 0u);
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.flag_ok == 5u && g_slate_host_data.flag_last_rating == SLATE_FLAG_NG);
    CHECK(strcmp(g_last_toast, "CLIP FLAG \xC2\xB7 C0043.MP4 -> NG") == 0 && g_last_toast_acc == UX_ACCENT_WARN);

    /* Verify CLIP_FLAGS.CSV on disk has exact header + all 5 rows and 0 leftover .TMP */
    FILE *cfp = fopen(clean_csv_path, "rb");
    CHECK(cfp != NULL);
    char csv_disk[4096];
    size_t cnr = fread(csv_disk, 1, sizeof(csv_disk) - 1u, cfp);
    fclose(cfp);
    csv_disk[cnr] = '\0';
    CHECK(strncmp(csv_disk, SLATE_CSV_HEADER, SLATE_CSV_HEADER_LEN) == 0);
    CHECK(strstr(csv_disk, "C0042.MP4,KEEP,01:04:12:08,1A,3,1798765432\n") != NULL);
    CHECK(strstr(csv_disk, "C0042.MP4,OK,01:04:12:08,1A,3,1798765435\n") != NULL);
    CHECK(strstr(csv_disk, "C0042.MP4,NG,01:04:12:08,1A,3,1798765439\n") != NULL);
    CHECK(strstr(csv_disk, "C0043.MP4,KEEP,01:04:12:08,1A,4,1798765500\n") != NULL);
    CHECK(strstr(csv_disk, "C0043.MP4,NG,01:04:12:08,1A,4,1798765510\n") != NULL);
    char tmp_chk[SLATE_PATH_MAX];
    sl_format_flag_tmp_path(tmp_chk, g_out_dir);
    CHECK(fopen(tmp_chk, "rb") == NULL);
}

int main(int argc, char **argv) {
    if (argc >= 2 && argv[1][0] != '\0') {
        snprintf(g_out_dir, sizeof(g_out_dir), "%s", argv[1]);
        (void)MKDIR(g_out_dir);
    }
    if (argc >= 4 && strcmp(argv[2], "--dump-renders") == 0 && argv[3][0] != '\0') {
        snprintf(g_render_dir, sizeof(g_render_dir), "%s", argv[3]);
        (void)MKDIR(g_render_dir);
    }
    test_tc_and_sanitization();
    test_menu_exit_deferral_and_2s_optical_clapboard();
    test_off_toggle_and_cancel();
    test_roll_scene_take_and_rec_autolog();
    test_wave25_sd_bench();
    test_wave40_fsys_mmcaa_and_zero_nand();
    test_wave54_clip_flagging();
    /* Wave 41: Native Interactive Clapper Card + Key Routing + Pill + Off/L38 Cleanup */
    {
        reset_env();
        slate_avail();
        /* Enable Auto-Log -> publishes NATV_KIND_CARD_CENTER + corner pill SLATE R01 S01 T01 */
        CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
        CHECK(g_slate_natv_bus.card.seq > 0u && g_slate_natv_bus.card.src_id == NATV_SRC_SLATE);
        CHECK(g_slate_natv_bus.card.kind == NATV_KIND_CARD_CENTER && g_slate_natv_bus.card.accent == NATV_ACCENT_GOLD);
        CHECK(g_slate_natv_bus.card.flags == (NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_CAPTURE_UD | NATV_F_CAPTURE_TRASH | NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN));
        CHECK(strcmp(g_slate_natv_bus.card.line1, "ROLL R01 * SC 01 * TK 01") == 0);
        CHECK(strstr(g_slate_natv_bus.card.line2, "TC 01:12:34:08") != NULL && strstr(g_slate_natv_bus.card.line2, "AUTO-LOG ON") != NULL);
        CHECK(strcmp(g_slate_natv_bus.card.hints, "[CTR]CLAP [U]FLAG [D]NG [R]TK+ [L]SC+") == 0);
        CHECK(g_slate_natv_bus.pills[0].seq > 0u && g_slate_natv_bus.pills[0].src_id == NATV_SRC_SLATE);
        CHECK((g_slate_natv_bus.pills[0].flags & NATV_PF_SHOW_REC) != 0u);
        CHECK(strcmp(g_slate_natv_bus.pills[0].text, "SLATE R01 S01 T01") == 0);

        /* [RIGHT] -> increments Take (+1) & updates card + pill live! */
        CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_RIGHT) > 0u);
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
        CHECK(g_slate_host_data.take == 2u);
        CHECK(strcmp(g_slate_natv_bus.card.line1, "ROLL R01 * SC 01 * TK 02") == 0);
        CHECK(strcmp(g_slate_natv_bus.pills[0].text, "SLATE R01 S01 T02") == 0);

        /* [LEFT] -> increments Scene (+1, resets Take=1) & updates card + pill live! */
        CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_LEFT) > 0u);
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
        CHECK(g_slate_host_data.scene == 2u && g_slate_host_data.take == 1u);
        CHECK(strcmp(g_slate_natv_bus.card.line1, "ROLL R01 * SC 02 * TK 01") == 0);
        CHECK(strcmp(g_slate_natv_bus.pills[0].text, "SLATE R01 S02 T01") == 0);

        /* [CENTER] -> immediately triggers full-screen 2.0s optical clapboard + speaker beep! */
        CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_CENTER) > 0u);
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 1u);
        CHECK(g_beep_calls == 1u && g_slate_host_data.card_frames == SLATE_CARD_HOLD_FRAMES);
        CHECK(g_slate_host_data.take == 2u && g_slate_natv_bus.card.seq == 0u);
        /* Complete clap -> re-publishes live interactive card with TK 02! */
        g_slate_host_data.card_frames = 1u;
        u16 *fb_one = (u16 *)calloc(320u * 240u, sizeof(u16));
        CHECK(fb_one != NULL);
        CHECK(slate_render_offbitmap(fb_one, 320u, 240u, 320u, 1u, 3u) == 1u);
        free(fb_one);
        CHECK(g_slate_natv_bus.card.seq > 0u && strcmp(g_slate_natv_bus.card.line1, "ROLL R01 * SC 02 * TK 02") == 0);

        /* [MENU] -> hides interactive card while RETAINING Auto-Log corner pill! */
        CHECK(natv_push_action(&g_slate_natv_bus, NATV_SRC_SLATE, NATV_KEY_MENU) > 0u);
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
        CHECK(g_slate_natv_bus.card.seq == 0u && g_slate_host_data.natv_card_open == 0u);
        CHECK(g_slate_natv_bus.pills[0].seq > 0u && strcmp(g_slate_natv_bus.pills[0].text, "SLATE R01 S02 T02") == 0);

        /* Row 0 Off -> clears BOTH card and pill cleanly! */
        CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_OFF]) == 1u);
        CHECK(g_slate_natv_bus.card.seq == 0u && g_slate_natv_bus.pills[0].seq == 0u);

        /* L38 shutdown -> clears BOTH card and pill cleanly! */
        CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
        CHECK(g_slate_natv_bus.card.seq > 0u && g_slate_natv_bus.pills[0].seq > 0u);
        g_slate_host_data.shutdown = 1u;
        CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
        CHECK(g_slate_natv_bus.card.seq == 0u && g_slate_natv_bus.pills[0].seq == 0u);
    }
    printf("ALL %u HOST ASSERTIONS PASSED (test_digital_slate_v1)\n", g_checks);
    return 0;
}
