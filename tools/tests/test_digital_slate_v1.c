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
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir((p), 0755)
#endif

static unsigned int g_checks = 0u;
#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#include "digital_slate_block.c"

struct slate_data g_slate_host_data;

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
static int  g_mock_beep_ok = 1;
static u32  g_beep_calls = 0u;
static u32  g_toast_calls = 0u;
static char g_last_toast[64];
static char g_out_dir[256] = ".";
static u32  g_worker_runs = 0u;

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
    sl_decode_smpte_tc(g_mock_tc[0], g_mock_tc[1], g_mock_tc[2], g_mock_tc[3], g_mock_rec_time_s,
                       &out->tc_hh, &out->tc_mm, &out->tc_ss, &out->tc_ff, &out->tc_drop);
    sl_sanitize_clip_stem(g_mock_clip, sizeof(g_mock_clip), roll, scene, take, out->clip_stem);
}

int slate_host_fire_beep(void) {
    g_beep_calls++;
    return g_mock_beep_ok;
}

void slate_host_emit_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)accent; (void)dur_ms;
    g_toast_calls++;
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
    g_mock_rec_status = 0u;
    g_mock_tc[0] = 1u; g_mock_tc[1] = 12u; g_mock_tc[2] = 34u; g_mock_tc[3] = 8u;
    g_mock_rec_time_s = 0u;
    strcpy(g_mock_clip, "C0042.MP4");
    g_mock_focal = 35u; g_mock_aper_x10 = 28u; g_mock_snum = 1u; g_mock_sden = 48u;
    g_mock_iso = 800u; g_mock_wb = 5600u; g_mock_pp = 8u; g_mock_log = 1u;
    g_mock_apsc = 0u; g_mock_temp = 38;
    g_mock_beep_ok = 1;
    g_beep_calls = 0u;
    g_toast_calls = 0u;
    g_last_toast[0] = '\0';
    g_worker_runs = 0u;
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
}

static void test_menu_clap_beep_json_and_card(void) {
    reset_env();
    CHECK(slate_avail() == 0u); /* 0 = ENABLED in Sony inhibit ABI! */
    CHECK(slate_cond() == 1u);
    CHECK(g_slate_host_data.label == 1u);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);
    CHECK(g_slate_host_data.auto_log == 1u);

    /* Select Row 0 (Clap + Beep) via raw=0, commit via alias 603! */
    slate_set(SLATE_ROW_CLAP_BEEP);
    CHECK(slate_get() == SLATE_ROW_CLAP_BEEP);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_CLAP_BEEP]) == 1u);
    CHECK(slate_get() == SLATE_ROW_CLAP_BEEP);

    CHECK(g_beep_calls == 1u);
    CHECK(g_slate_host_data.beep_ok == 1u);
    CHECK(g_slate_host_data.json_ok == 1u && g_slate_host_data.json_fail == 0u);
    CHECK(g_slate_host_data.take == 2u); /* Auto-bumped after clap! */
    CHECK(g_slate_host_data.card_frames == 2u);
    CHECK(strstr(g_last_toast, "R01 S01 T01") != NULL);
    CHECK(strstr(g_last_toast, "BEEP+JSON") != NULL);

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
    CHECK(strstr(disk_json, "\"clip\": \"C0042\"") != NULL);
    CHECK(strstr(disk_json, "\"tc\": \"01:12:34:08\"") != NULL);
    CHECK(strstr(disk_json, "\"shutter\": \"1/48\"") != NULL);
    CHECK(strstr(disk_json, "\"focal_mm\": 35") != NULL);
    CHECK(strstr(disk_json, "\"aperture_x10\": 28") != NULL);
    CHECK(strstr(disk_json, "\"iso\": 800") != NULL);
    CHECK(strstr(disk_json, "\"wb_k\": 5600") != NULL);
    CHECK(strstr(disk_json, "\"beep_sync\": true") != NULL);
    CHECK(strstr(disk_json, "\"crop\": \"FF\"") != NULL);

    /* Verify OffBitmap optical clapboard card render:
     * Frame 1 = flash_inv==1 (inverted clapper bar), Frame 2 = normal, Frame 3 = idle (0) */
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 1u);
    u16 *fb4444_a = (u16 *)calloc(640u * 480u, sizeof(u16));
    u16 *fb4444_b = (u16 *)calloc(640u * 480u, sizeof(u16));
    CHECK(fb4444_a && fb4444_b);
    CHECK(slate_render_offbitmap(fb4444_a, 640u, 480u, 640u, 1u, 3u) == 1u);
    CHECK(slate_render_offbitmap(fb4444_b, 640u, 480u, 640u, 1u, 3u) == 1u);
    CHECK(slate_render_offbitmap(fb4444_b, 640u, 480u, 640u, 1u, 3u) == 0u);
    CHECK(g_slate_host_data.card_renders == 2u);

    /* Top clapper bar pixel must invert between Frame 1 (flash) and Frame 2 (normal)! */
    u32 bar_x = 640u / 14u + 5u;
    u32 bar_y = 480u / 12u + 5u;
    CHECK(fb4444_a[bar_y * 640u + bar_x] != fb4444_b[bar_y * 640u + bar_x]);
    /* Border outside card remains untouched (0) */
    CHECK(fb4444_a[0] == 0u && fb4444_a[479u * 640u + 639u] == 0u);
    free(fb4444_a);
    free(fb4444_b);

    /* Test Preview row + ABGR8888 (fmt == 0) 960x540 rendering */
    slate_set(SLATE_ROW_PREVIEW);
    CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_PREVIEW]) == 1u);
    CHECK(slate_get() == SLATE_ROW_PREVIEW);
    CHECK(g_slate_host_data.card_frames == 12u);
    u32 *fb8888 = (u32 *)calloc(960u * 540u, sizeof(u32));
    CHECK(fb8888 != NULL);
    CHECK(slate_render_offbitmap(fb8888, 960u, 540u, 960u, 0u, 3u) == 1u);
    CHECK(g_slate_host_data.card_frames == 11u);
    u32 nz = 0u;
    for (u32 i = 0u; i < 960u * 540u; i++) if (fb8888[i] != 0u) nz++;
    CHECK(nz > 100000u);
    free(fb8888);
}

static void test_roll_scene_take_and_rec_autolog(void) {
    reset_env();
    slate_avail();

    /* Next Take -> T02 */
    slate_set(SLATE_ROW_NEXT_TAKE); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_TAKE]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_TAKE);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 2u);

    /* Next Scene -> S02 T01 */
    slate_set(SLATE_ROW_NEXT_SCENE); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_SCENE]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_SCENE);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 2u && g_slate_host_data.take == 1u);

    /* Next Roll -> R02 S01 T01 */
    slate_set(SLATE_ROW_NEXT_ROLL); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_NEXT_ROLL]) == 1u);
    CHECK(slate_get() == SLATE_ROW_NEXT_ROLL);
    CHECK(g_slate_host_data.roll == 2u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);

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

    /* Toggle Auto-Log OFF -> REC cycle produces NO extra dump */
    slate_set(SLATE_ROW_AUTOLOG); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_AUTOLOG]) == 1u);
    CHECK(g_slate_host_data.auto_log == 0u);
    g_mock_rec_status = 2u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    g_mock_rec_status = 0u; slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u);
    CHECK(g_slate_host_data.json_ok == 1u);

    /* Manual Dump JSON Now + Reset R01 S01 */
    slate_set(SLATE_ROW_DUMP_JSON); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_DUMP_JSON]) == 1u);
    CHECK(g_slate_host_data.json_ok == 2u);
    slate_set(SLATE_ROW_RESET); CHECK(slate_commit(SLATE_ALIASES[SLATE_ROW_RESET]) == 1u);
    CHECK(slate_get() == SLATE_ROW_RESET);
    CHECK(g_slate_host_data.roll == 1u && g_slate_host_data.scene == 1u && g_slate_host_data.take == 1u);

    /* L38 shutdown gate: suppresses card renders & queues cleanly */
    g_slate_host_data.card_frames = 5u;
    g_slate_host_data.shutdown = 1u;
    CHECK(slate_render_offbitmap(NULL, 640u, 480u, 640u, 1u, 3u) == 0u);
}

int main(int argc, char **argv) {
    if (argc >= 2 && argv[1][0] != '\0') {
        snprintf(g_out_dir, sizeof(g_out_dir), "%s", argv[1]);
        (void)MKDIR(g_out_dir);
    }
    test_tc_and_sanitization();
    test_menu_clap_beep_json_and_card();
    test_roll_scene_take_and_rec_autolog();
    printf("ALL %u HOST ASSERTIONS PASSED (test_digital_slate_v1)\n", g_checks);
    return 0;
}
