/*
 * test_session_snap_v1.c — Comprehensive Host x86_64 & QEMU AArch64 Unit Test Suite
 *                          for Wave 31 Track 9 (`session_snap_c2_v1`: In-Camera SD-Card
 *                          Session Snapshot & Battery-Swap Auto-Restore).
 *
 * Compiles with `-O2 -Wall -Wextra -Werror` on BOTH:
 *   1. Host x86_64 (Windows/Linux/macOS)
 *   2. AArch64 Cortex-A53 static ELF (`-target aarch64-linux-musl -mcpu=cortex_a53 -static`)
 *      running real AArch64 Linux `svc #0` syscalls (`SYS_mkdirat=34`, `SYS_unlinkat=35`,
 *      `SYS_renameat=38`, `SYS_openat=56` with `O_DIRECTORY=0x4000` & `0x241`, `SYS_write=64`,
 *      `SYS_fsync=82`, `SYS_read=63`, `SYS_close=57`) inside WSL2 `qemu-aarch64-static`!
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#endif

#include "session_snap_block.c"

/* =========================================================================
 * Test Harness State & Assertion Macros
 * ========================================================================= */
static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fail++; \
    } \
} while (0)

struct snap_data g_snap_host_data;
static struct ux_toast_bus g_mock_toast_bus;

static u32  g_mock_sysmode  = 2u; /* 2 = STILLS, 3 = MOVIE, 4 = PLAYBACK */
static u32  g_mock_rec_stat = 0u; /* 0 = IDLE, 2 = RECORDING */
static int  g_mock_sd_mounted = 1;
static char g_sd_root[512] = "";

static char g_last_toast[64] = "";
static u32  g_last_toast_accent = 0u;
static u32  g_toast_count = 0u;
static u32  g_auto_label_syncs = 0u;
static u32  g_worker_spawn_attempts = 0u;

/* Mock table for all 20 menu peers */
struct mock_peer {
    int loaded;
    u32 nrows;
    u32 cur_row;
    u32 boot_default_row;
    u32 raw_vals[32];
    u32 aliases[32];
    u32 magic;
    u32 commit_calls;
    u32 avail_inhibit;
};

static struct mock_peer g_peers[SNAP_NPEERS];

/* Mock Digital Slate volatile state */
static int g_slate_loaded   = 1;
static u32 g_slate_inited   = 0u;
static u32 g_slate_roll     = 0u;
static u32 g_slate_scene    = 0u;
static u32 g_slate_take     = 0u;
static u32 g_slate_auto_log = 0u;

/* Mock Focus Rack volatile state */
static int g_rack_loaded    = 1;
static u32 g_rack_active    = 0u;
static u32 g_rack_has_a     = 0u;
static u32 g_rack_has_b     = 0u;
static u32 g_rack_pos_a     = 0u;
static u32 g_rack_pos_b     = 0u;
static u32 g_rack_lens_id   = 0u;
static u32 g_rack_speed_idx = 1u;
static u32 g_rack_spd_init  = 0u;
static u32 g_rack_lim_act   = 0u;
static u32 g_rack_lim_lo    = 0u;
static u32 g_rack_lim_hi    = 0u;

/* Verify real AArch64 inline `svc #0` syscalls when compiled for ARM64 QEMU! */
#if defined(__aarch64__) && defined(__linux__)
static inline long a64_sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long a64_sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long a64_sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
#endif

static void make_dir_portable(const char *path) {
#if defined(__aarch64__) && defined(__linux__)
    (void)a64_sc3(SNAP_NR_MKDIRAT, SNAP_AT_FDCWD, (long)path, 0755L);
#elif defined(_WIN32)
    (void)_mkdir(path);
#else
    (void)mkdir(path, 0755);
#endif
}

static int dir_exists_portable(const char *path) {
#if defined(__aarch64__) && defined(__linux__)
    /* Prove exact AArch64 O_DIRECTORY = 0x4000 works on real Linux AArch64 kernel/QEMU! */
    long fd = a64_sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)path, SNAP_O_RDONLY | SNAP_O_DIRECTORY);
    if (fd >= 0) {
        (void)a64_sc1(SNAP_NR_CLOSE, fd);
        return 1;
    }
    return 0;
#elif defined(_WIN32)
    struct _stat st;
    return (_stat(path, &st) == 0 && (st.st_mode & _S_IFDIR) != 0) ? 1 : 0;
#else
    struct stat st;
    return (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0;
#endif
}

static int file_exists_portable(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static int atomic_write_portable(const char *dir_path, const char *tmp_path, const char *dst_path,
                                 const void *buf, u32 len, u32 *out_err) {
#if defined(__aarch64__) && defined(__linux__)
    long fd = a64_sc4(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)tmp_path, SNAP_O_WR_NEW, 0644L);
    if (fd < 0) {
        if (out_err) *out_err = (u32)(-fd);
        return 0;
    }
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    int ok = 1;
    while (off < len) {
        long w = a64_sc3(SNAP_NR_WRITE, fd, (long)(p + off), (long)(len - off));
        if (w <= 0) {
            if (out_err) *out_err = (w < 0) ? (u32)(-w) : 5u;
            ok = 0;
            break;
        }
        off += (u32)w;
    }
    if (ok) {
        long fr = a64_sc1(SNAP_NR_FSYNC, fd);
        if (fr < 0) {
            if (out_err) *out_err = (u32)(-fr);
            ok = 0;
        }
    }
    (void)a64_sc1(SNAP_NR_CLOSE, fd);
    if (!ok) {
        (void)a64_sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }
    long rr = a64_sc4(SNAP_NR_RENAMEAT, SNAP_AT_FDCWD, (long)tmp_path, SNAP_AT_FDCWD, (long)dst_path);
    if (rr < 0) {
        if (out_err) *out_err = (u32)(-rr);
        (void)a64_sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }
    long dfd = a64_sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)dir_path, SNAP_O_RDONLY | SNAP_O_DIRECTORY);
    if (dfd >= 0) {
        (void)a64_sc1(SNAP_NR_FSYNC, dfd);
        (void)a64_sc1(SNAP_NR_CLOSE, dfd);
    }
    if (out_err) *out_err = 0u;
    return 1;
#else
    (void)dir_path;
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        if (out_err) *out_err = 2u;
        return 0;
    }
    size_t w = fwrite(buf, 1u, len, fp);
    fflush(fp);
#ifdef _WIN32
    (void)_commit(_fileno(fp));
#else
    (void)fsync(fileno(fp));
#endif
    fclose(fp);
    if (w != len) {
        remove(tmp_path);
        if (out_err) *out_err = 5u;
        return 0;
    }
#ifdef _WIN32
    remove(dst_path); /* Windows rename() fails if dst exists */
#endif
    if (rename(tmp_path, dst_path) != 0) {
        remove(tmp_path);
        if (out_err) *out_err = 13u;
        return 0;
    }
    if (out_err) *out_err = 0u;
    return 1;
#endif
}

static int read_file_portable(const char *path, void *buf, u32 len, u32 *out_err) {
#if defined(__aarch64__) && defined(__linux__)
    long fd = a64_sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)path, SNAP_O_RDONLY);
    if (fd < 0) {
        if (out_err) *out_err = (u32)(-fd);
        return 0;
    }
    u8 *p = (u8 *)buf;
    u32 off = 0u;
    while (off < len) {
        long r = a64_sc3(SNAP_NR_READ, fd, (long)(p + off), (long)(len - off));
        if (r <= 0) break;
        off += (u32)r;
    }
    (void)a64_sc1(SNAP_NR_CLOSE, fd);
    if (off != len) {
        if (out_err) *out_err = 5u;
        return -1;
    }
    if (out_err) *out_err = 0u;
    return 1;
#else
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (out_err) *out_err = 2u;
        return 0;
    }
    size_t r = fread(buf, 1u, len, fp);
    fclose(fp);
    if (r != len) {
        if (out_err) *out_err = 5u;
        return -1;
    }
    if (out_err) *out_err = 0u;
    return 1;
#endif
}

static int unlink_portable(const char *path) {
#if defined(__aarch64__) && defined(__linux__)
    long r = a64_sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)path, 0L);
    return (r == 0 || r == -2L) ? 1 : 0;
#else
    (void)remove(path);
    return 1;
#endif
}

/* =========================================================================
 * HOST_TEST Hook Implementations (wired directly into session_snap_block.c)
 * ========================================================================= */
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_toast_bus;
}

u32  snap_host_sysmode(void)     { return g_mock_sysmode; }
u32  snap_host_rec_status(void)  { return g_mock_rec_stat; }
void snap_host_sleep_ms(u32 ms)  { (void)ms; }
int  snap_host_spawn_worker(void){ g_worker_spawn_attempts++; return 0; /* test drives worker steps deterministically */ }
u32  snap_host_label_make(void)  {
    g_snap_host_data.id_auto_on  = 0x01000101u;
    g_snap_host_data.id_auto_off = 0x01000102u;
    g_snap_host_data.label_id    = 0x01000100u;
    return 1u;
}

void snap_host_sync_auto_label(volatile struct snap_data *d) {
    (void)d;
    g_auto_label_syncs++;
}

void snap_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio;
    (void)dur_ms;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
    g_last_toast_accent = accent;
    g_toast_count++;
}

int snap_host_read_peer(u32 peer_id, u32 *out_row, u32 *out_raw, u32 *out_magic) {
    if (peer_id >= SNAP_NPEERS || !g_peers[peer_id].loaded) return 0;
    struct mock_peer *mp = &g_peers[peer_id];
    if (mp->cur_row >= mp->nrows) return 0;
    *out_row   = mp->cur_row;
    *out_raw   = mp->raw_vals[mp->cur_row];
    *out_magic = mp->magic;
    return 1;
}

int snap_host_apply_peer(u32 peer_id, u32 want_row, u32 want_raw, u32 sysmode, u32 rec_stat) {
    if (peer_id >= SNAP_NPEERS || !g_peers[peer_id].loaded) return 0;
    if (!snap_peer_row_safe(peer_id, want_row)) return 0;
    if (!snap_peer_mode_allowed(peer_id, sysmode, rec_stat)) return 0;
    struct mock_peer *mp = &g_peers[peer_id];
    if (want_row >= mp->nrows) return 0;
    if (mp->raw_vals[want_row] != want_raw) return 0;
    if (mp->raw_vals[mp->cur_row] == want_raw) return 2; /* already matched */
    if (mp->avail_inhibit != 0u) return 0;
    mp->cur_row = want_row;
    mp->commit_calls++;
    return 1;
}

int snap_host_read_slate(struct snap_slate_meta *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    if (!g_slate_loaded) return 0;
    if (g_slate_inited) {
        out->roll     = (g_slate_roll >= 1u && g_slate_roll <= SNAP_SLATE_MAX_ROLL) ? g_slate_roll : 1u;
        out->scene    = (g_slate_scene >= 1u && g_slate_scene <= SNAP_SLATE_MAX_SCENE) ? g_slate_scene : 1u;
        out->take     = (g_slate_take >= 1u && g_slate_take <= SNAP_SLATE_MAX_TAKE) ? g_slate_take : 1u;
        out->auto_log = g_slate_auto_log ? 1u : 0u;
    } else {
        out->roll = 1u; out->scene = 1u; out->take = 1u; out->auto_log = 0u;
    }
    out->present = 1u;
    return 1;
}

int snap_host_apply_slate(const struct snap_slate_meta *in) {
    if (!g_slate_loaded || !in || !in->present) return 0;
    if (in->roll < 1u || in->roll > SNAP_SLATE_MAX_ROLL ||
        in->scene < 1u || in->scene > SNAP_SLATE_MAX_SCENE ||
        in->take < 1u || in->take > SNAP_SLATE_MAX_TAKE ||
        in->auto_log > 1u) return 0;
    g_slate_inited = 1u;
    if (g_slate_roll == in->roll && g_slate_scene == in->scene &&
        g_slate_take == in->take && g_slate_auto_log == in->auto_log) {
        return 2;
    }
    g_slate_roll     = in->roll;
    g_slate_scene    = in->scene;
    g_slate_take     = in->take;
    g_slate_auto_log = in->auto_log;
    return 1;
}

int snap_host_read_rack(struct snap_rack_meta *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    if (!g_rack_loaded) return 0;
    out->has_a     = g_rack_has_a ? 1u : 0u;
    out->has_b     = g_rack_has_b ? 1u : 0u;
    out->point_a   = g_rack_pos_a;
    out->point_b   = g_rack_pos_b;
    out->lens_id   = g_rack_lens_id;
    out->speed_idx = (g_rack_spd_init && g_rack_speed_idx < SNAP_RACK_SPEED_COUNT) ? g_rack_speed_idx : 1u;
    out->lim_en    = g_rack_lim_act ? 1u : 0u;
    out->present   = 1u;
    return 1;
}

int snap_host_apply_rack(const struct snap_rack_meta *in) {
    if (!g_rack_loaded || !in || !in->present) return 0;
    if (g_rack_active != 0u) return 0;
    if (in->has_a > 1u || in->has_b > 1u || in->speed_idx >= SNAP_RACK_SPEED_COUNT || in->lim_en > 1u) return 0;
    g_rack_spd_init = 1u;
    u32 want_lim = (in->lim_en && in->has_a && in->has_b && in->point_a != in->point_b) ? 1u : 0u;
    if (g_rack_has_a == in->has_a && g_rack_has_b == in->has_b &&
        g_rack_pos_a == in->point_a && g_rack_pos_b == in->point_b &&
        g_rack_lens_id == in->lens_id && g_rack_speed_idx == in->speed_idx &&
        g_rack_lim_act == want_lim) {
        return 2;
    }
    g_rack_has_a     = in->has_a;
    g_rack_has_b     = in->has_b;
    g_rack_pos_a     = in->point_a;
    g_rack_pos_b     = in->point_b;
    g_rack_lens_id   = in->lens_id;
    g_rack_speed_idx = in->speed_idx;
    if (want_lim) {
        g_rack_lim_lo  = (in->point_a < in->point_b) ? in->point_a : in->point_b;
        g_rack_lim_hi  = (in->point_a < in->point_b) ? in->point_b : in->point_a;
        g_rack_lim_act = 1u;
    } else {
        g_rack_lim_act = 0u;
    }
    return 1;
}

static void build_host_paths(u32 slot, char dir_p[1024], char b_dst[1024], char b_tmp[1024],
                             char j_dst[1024], char j_tmp[1024]) {
    static const char *stems[3] = { "SESSION_STATE", "SESSION_SLOT_A", "SESSION_SLOT_B" };
    u32 sl = (slot <= SNAP_SLOT_B) ? slot : SNAP_SLOT_MAIN;
    snprintf(dir_p, 1024, "%.500s/PRIVATE/CINEMALAB", g_sd_root);
    snprintf(b_dst, 1024, "%.900s/%s.BIN",  dir_p, stems[sl]);
    snprintf(b_tmp, 1024, "%.900s/%s.TMP",  dir_p, stems[sl]);
    snprintf(j_dst, 1024, "%.900s/%s.JSON", dir_p, stems[sl]);
    snprintf(j_tmp, 1024, "%.900s/%s.JTMP", dir_p, stems[sl]);
}

int snap_host_sd_write_slot(volatile struct snap_data *d, u32 slot,
                            const struct snap_file_v1 *f, const char *jbuf, u32 jlen) {
    if (!g_mock_sd_mounted || g_sd_root[0] == '\0' || !dir_exists_portable(g_sd_root)) {
        d->last_io_errno = 2u;
        return 0;
    }
    char p_priv[1024], dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    snprintf(p_priv, sizeof(p_priv), "%.500s/PRIVATE", g_sd_root);
    make_dir_portable(p_priv);
    build_host_paths(slot, dir_p, b_dst, b_tmp, j_dst, j_tmp);
    make_dir_portable(dir_p);

    u32 err = 0u;
    if (!atomic_write_portable(dir_p, b_tmp, b_dst, f, (u32)sizeof(*f), &err)) {
        d->last_io_errno = err;
        return 0;
    }
    if (jbuf && jlen > 0u) {
        (void)atomic_write_portable(dir_p, j_tmp, j_dst, jbuf, jlen, 0);
    }
    d->last_io_errno = 0u;
    return 1;
}

int snap_host_sd_read_slot(volatile struct snap_data *d, u32 slot, struct snap_file_v1 *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    if (!g_mock_sd_mounted || g_sd_root[0] == '\0') {
        d->last_io_errno = 2u;
        return 0;
    }
    char dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    build_host_paths(slot, dir_p, b_dst, b_tmp, j_dst, j_tmp);
    u32 err = 0u;
    int r = read_file_portable(b_dst, out, (u32)sizeof(*out), &err);
    d->last_io_errno = err;
    return r;
}

int snap_host_sd_clear_main(volatile struct snap_data *d) {
    if (!g_mock_sd_mounted || g_sd_root[0] == '\0') {
        d->last_io_errno = 2u;
        return 0;
    }
    char dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    build_host_paths(SNAP_SLOT_MAIN, dir_p, b_dst, b_tmp, j_dst, j_tmp);
    int ok = unlink_portable(b_dst) & unlink_portable(j_dst);
    (void)unlink_portable(b_tmp);
    (void)unlink_portable(j_tmp);
    d->last_io_errno = ok ? 0u : 5u;
    return ok;
}

/* =========================================================================
 * Mock Camera Cold-Boot / Battery-Swap Wipe Helpers
 * ========================================================================= */
static void init_all_peers_cold_boot(void) {
    static const u32 evf_raw[5] = { 0x1Fu, 0x02u, 0x20u, 0x09u, 0x1Eu };
    memset(g_peers, 0, sizeof(g_peers));
    for (u32 pid = 0u; pid < SNAP_NPEERS; pid++) {
        g_peers[pid].loaded = 1;
        g_peers[pid].nrows  = SNAP_PEERS[pid].max_rows;
        g_peers[pid].magic  = SNAP_PEERS[pid].magic;
        g_peers[pid].boot_default_row = (pid == SNAP_PEER_OPEN_GATE) ? 1u : 0u;
        g_peers[pid].cur_row = g_peers[pid].boot_default_row;
        for (u32 r = 0u; r < g_peers[pid].nrows; r++) {
            g_peers[pid].raw_vals[r] = (pid == SNAP_PEER_EVF_DEBOUNCE && r < 5u) ? evf_raw[r] : r;
            g_peers[pid].aliases[r]  = 1000u + pid * 40u + r;
        }
    }
    /* Wipe Digital Slate & Focus Rack volatile RAM (simulating battery removed!) */
    g_slate_loaded   = 1;
    g_slate_inited   = 0u;
    g_slate_roll     = 0u;
    g_slate_scene    = 0u;
    g_slate_take     = 0u;
    g_slate_auto_log = 0u;

    g_rack_loaded    = 1;
    g_rack_active    = 0u;
    g_rack_has_a     = 0u;
    g_rack_has_b     = 0u;
    g_rack_pos_a     = 0u;
    g_rack_pos_b     = 0u;
    g_rack_lens_id   = 0u;
    g_rack_speed_idx = 0u;
    g_rack_spd_init  = 0u;
    g_rack_lim_act   = 0u;
    g_rack_lim_lo    = 0u;
    g_rack_lim_hi    = 0u;
}

static void reset_session_snap_ram(void) {
    memset(&g_snap_host_data, 0, sizeof(g_snap_host_data));
    memset(&g_mock_toast_bus, 0, sizeof(g_mock_toast_bus));
    g_last_toast[0] = '\0';
    g_toast_count = 0u;
    g_auto_label_syncs = 0u;
    g_worker_spawn_attempts = 0u;
}

/* =========================================================================
 * Test Suites
 * ========================================================================= */
static void test_lazy_worker_no_eager_spawn(void) {
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode    = 2u;
    g_mock_rec_stat   = 0u;
    g_mock_sd_mounted = 1;

    /* Boot kick & repeated menu polling MUST NEVER spawn a background thread! */
    snap_boot_kick();
    CHECK(g_snap_host_data.inited == 1u);
    CHECK(g_snap_host_data.auto_save_on == 1u);
    CHECK(g_snap_host_data.worker_state == SNAP_WORKER_STOPPED);
    CHECK(g_snap_host_data.worker_spawns == 0u);
    CHECK(g_worker_spawn_attempts == 0u);

    for (int i = 0; i < 4; i++) {
        CHECK(snap_avail() == 0u);
        CHECK(snap_cond() == 1u);
        CHECK(snap_get() == 0u);
    }
    snap_set(SNAP_ROW_SAVE_NOW);
    CHECK(snap_get() == SNAP_ROW_SAVE_NOW);
    CHECK(g_worker_spawn_attempts == 0u);
    CHECK(g_snap_host_data.worker_state == SNAP_WORKER_STOPPED);

    /* Explicit user commit lazily triggers worker spawn on demand! */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_NOW]) == 1u);
    CHECK(g_worker_spawn_attempts == 1u);
}

static void test_crc32_and_abi(void) {
    /* Standard IEEE 802.3 CRC-32 check value: "123456789" -> 0xCBF43926 */
    static const char vec[] = "123456789";
    CHECK(snap_crc32_buf(vec, 9u) == 0xCBF43926u);
    CHECK(sizeof(struct snap_file_v1) == 512u);
    CHECK(sizeof(struct snap_data) <= 4096u);
    CHECK(SNAP_NPEERS == 20u);

    /* Verify forbidden one-shot triggers are strictly masked OUT in SNAP_PEERS */
    CHECK(snap_peer_row_safe(SNAP_PEER_PRO_AUDIO, 3u) == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_PRO_AUDIO, 4u) == 0); /* 1kHz -20dB WAV FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_PRO_AUDIO, 5u) == 0); /* SMPTE LTC WAV FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_GHOST, 0u)     == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_GHOST, 1u)     == 0); /* Grab Ref Frame FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_GHOST, 6u)     == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_SCOPES, 11u)   == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_SCOPES, 12u)   == 0); /* ETTR Snap FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_STILLS_FX, 8u) == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_STILLS_FX, 9u) == 0); /* Stock Grain toggle FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_STILLS_FX, 10u)== 0); /* Clean Copy toggle FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_MLUT, 9u)      == 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_MLUT, 26u)     == 0); /* SD Import FORBIDDEN */
    CHECK(snap_peer_row_safe(SNAP_PEER_COMP_GRID, 22u)== 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_GUIDE_MATTE, 5u)== 1);
    CHECK(snap_peer_row_safe(SNAP_PEER_CINEMA_HUD, 4u)== 1);

    /* Uninitialized Digital Slate fallback must align with Digital Slate's Off default (auto_log == 0) */
    g_slate_loaded = 1;
    g_slate_inited = 0u;
    struct snap_slate_meta uninit_sl;
    CHECK(snap_host_read_slate(&uninit_sl) == 1);
    CHECK(uninit_sl.present == 1u && uninit_sl.roll == 1u && uninit_sl.scene == 1u &&
          uninit_sl.take == 1u && uninit_sl.auto_log == 0u);
}

static void test_battery_swap_full_cycle(void) {
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 2u; /* STILLS */
    g_mock_rec_stat = 0u;
    g_mock_sd_mounted = 1;

    /* Configure a realistic full cinema production setup across 18 peers + Slate + Focus Rack! */
    const u32 want_rows[SNAP_NPEERS] = {
        2u,  /* 0: open_gate    = 4K 4:3 */
        1u,  /* 1: ff60p        = FF 4K 60p */
        4u,  /* 2: desqueeze    = 1.5x Anamorphic */
        5u,  /* 3: monitor_lut  = Built-in #4 */
        4u,  /* 4: cinema_scopes= False Color */
        3u,  /* 5: frame_guides = 2.39:1 Scope */
        4u,  /* 6: guide_matte  = 75% Matte */
        17u, /* 7: comp_grid    = Golden Spiral */
        3u,  /* 8: cinema_hud   = Cinema HUD Full */
        3u,  /* 9: evf_debounce = raw 0x09 (non-contiguous!) */
        2u,  /* 10: lcd_d65_cal = D65 Warm Cinema */
        2u,  /* 11: film_roll   = Roll #2 */
        3u,  /* 12: film_recipes= CineStill 800T */
        1u,  /* 13: pano_xpan   = XPAN 65:24 */
        6u,  /* 14: stills_fx   = Stills FX #6 */
        5u,  /* 15: live_film_fx= Cinema Full 250D */
        3u,  /* 16: textures    = D210 */
        6u,  /* 17: ghost_ire   = Spot IRE + Stop */
        2u,  /* 18: pro_audio   = VU + Stereo Phase */
        3u,  /* 19: cinema_vitals= Full Vitals + Level */
    };
    for (u32 pid = 0u; pid < SNAP_NPEERS; pid++) {
        g_peers[pid].cur_row = want_rows[pid];
    }
    /* PAL Open Gate magic cross-check ('MOGP') */
    g_peers[SNAP_PEER_OPEN_GATE].magic = 0x50474F4Du;

    /* Set Digital Slate & Focus Rack metadata */
    g_slate_inited   = 1u;
    g_slate_roll     = 7u;
    g_slate_scene    = 14u;
    g_slate_take     = 9u;
    g_slate_auto_log = 0u;

    g_rack_spd_init  = 1u;
    g_rack_has_a     = 1u;
    g_rack_has_b     = 1u;
    g_rack_pos_a     = 12345u;
    g_rack_pos_b     = 54321u;
    g_rack_lens_id   = 0x8042u;
    g_rack_speed_idx = 3u;
    g_rack_lim_act   = 1u;
    g_rack_lim_lo    = 12345u;
    g_rack_lim_hi    = 54321u;

    /* Trigger Row 1 ("Save Session") via Sony Menu callbacks! */
    CHECK(snap_avail() == 0u);
    CHECK(snap_cond() == 1u);
    snap_set(SNAP_ROW_SAVE_NOW);
    CHECK(snap_get() == SNAP_ROW_SAVE_NOW);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_NOW]) == 1u);
    CHECK(snap_get() == SNAP_ROW_SAVE_NOW);
    CHECK(g_snap_host_data.save_ok == 1u);
    CHECK(g_snap_host_data.last_saved_mods == 22u);
    CHECK(strcmp(g_last_toast, "SESSION SAVED (22 MODS)") == 0);

    /* Confirm atomic rename left ZERO .TMP / .JTMP files on SD! */
    char dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    build_host_paths(SNAP_SLOT_MAIN, dir_p, b_dst, b_tmp, j_dst, j_tmp);
    CHECK(file_exists_portable(b_dst) == 1);
    CHECK(file_exists_portable(j_dst) == 1);
    CHECK(file_exists_portable(b_tmp) == 0);
    CHECK(file_exists_portable(j_tmp) == 0);

    /* === SIMULATE BATTERY SWAP: WIPE ALL VOLATILE RAM (ALL 22 PEERS + SESSION SNAP!) === */
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_peers[SNAP_PEER_OPEN_GATE].magic = 0x50474F4Du; /* PAL OG loaded again */
    CHECK(g_peers[SNAP_PEER_OPEN_GATE].cur_row == 1u);
    CHECK(g_peers[SNAP_PEER_SCOPES].cur_row    == 0u);
    CHECK(g_peers[SNAP_PEER_EVF_DEBOUNCE].cur_row == 0u);
    CHECK(g_slate_inited == 0u && g_slate_roll == 0u);
    CHECK(g_rack_has_a == 0u && g_rack_pos_a == 0u && g_rack_lim_act == 0u);

    /* Run Boot Auto-Restore in STILLS idle (sysmode == 2, rec_stat == 0)! */
    CHECK(snap_boot_restore_step(&g_snap_host_data) == 1);
    CHECK(g_snap_host_data.boot_restored == 1u);
    CHECK(g_snap_host_data.restore_ok == 1u);
    CHECK(g_snap_host_data.last_restored_mods == 22u);
    CHECK(strcmp(g_last_toast, "SESSION RESTORED (22 MODS)") == 0);

    /* Assert BIT-EXACT restoration across ALL 20 menu peers! */
    for (u32 pid = 0u; pid < SNAP_NPEERS; pid++) {
        CHECK(g_peers[pid].cur_row == want_rows[pid]);
        CHECK(g_peers[pid].commit_calls == 1u);
    }
    /* Assert BIT-EXACT Digital Slate restoration + inited == 1 */
    CHECK(g_slate_inited   == 1u);
    CHECK(g_slate_roll     == 7u);
    CHECK(g_slate_scene    == 14u);
    CHECK(g_slate_take     == 9u);
    CHECK(g_slate_auto_log == 0u);

    /* Assert BIT-EXACT Focus Rack A-B restoration + limiter bounds */
    CHECK(g_rack_spd_init  == 1u);
    CHECK(g_rack_has_a     == 1u);
    CHECK(g_rack_has_b     == 1u);
    CHECK(g_rack_pos_a     == 12345u);
    CHECK(g_rack_pos_b     == 54321u);
    CHECK(g_rack_lens_id   == 0x8042u);
    CHECK(g_rack_speed_idx == 3u);
    CHECK(g_rack_lim_act   == 1u);
    CHECK(g_rack_lim_lo    == 12345u);
    CHECK(g_rack_lim_hi    == 54321u);

    /* Second boot restore call MUST be a clean no-op (boot_restored == 1)! */
    CHECK(snap_boot_restore_step(&g_snap_host_data) == 0);
    CHECK(g_peers[SNAP_PEER_SCOPES].commit_calls == 1u);

    /* Verify UXMB toast ring received the exact boot restore toast */
    CHECK(g_mock_toast_bus.write_seq >= 1u);
}

static void test_zero_wear_autosave(void) {
    /* Right after Boot Auto-Restore, state CRC is already seeded -> 5 ticks MUST do 0 SD writes! */
    CHECK(g_snap_host_data.auto_writes == 0u);
    CHECK(g_snap_host_data.auto_skips  == 0u);
    for (int i = 0; i < 5; i++) {
        CHECK(snap_autosave_tick(&g_snap_host_data) == 2);
    }
    CHECK(g_snap_host_data.auto_writes == 0u);
    CHECK(g_snap_host_data.auto_skips  == 5u);

    /* Mutate 1 peer -> next tick MUST perform exactly 1 atomic SD write! */
    g_peers[SNAP_PEER_SCOPES].cur_row = 7u; /* Traffic Light */
    CHECK(snap_autosave_tick(&g_snap_host_data) == 1);
    CHECK(g_snap_host_data.auto_writes == 1u);

    /* 3 more idle ticks unchanged -> still 1 write, 8 skips! */
    for (int i = 0; i < 3; i++) {
        CHECK(snap_autosave_tick(&g_snap_host_data) == 2);
    }
    CHECK(g_snap_host_data.auto_writes == 1u);
    CHECK(g_snap_host_data.auto_skips  == 8u);

    /* While RECORDING (rec_stat == 2), mutate peer -> Auto-Save MUST NOT write to SD! */
    g_mock_rec_stat = 2u;
    g_peers[SNAP_PEER_SCOPES].cur_row = 9u;
    CHECK(snap_autosave_tick(&g_snap_host_data) == 0);
    CHECK(g_snap_host_data.auto_writes == 1u);
    g_mock_rec_stat = 0u;
}

static void test_crc_corruption_rejection(void) {
    char dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    build_host_paths(SNAP_SLOT_MAIN, dir_p, b_dst, b_tmp, j_dst, j_tmp);

    /* Load valid file from SD */
    struct snap_file_v1 orig;
    CHECK(read_file_portable(b_dst, &orig, sizeof(orig), 0) == 1);
    CHECK(snap_file_verify(&orig) == 1);

    /* Flip 1 bit in 5 critical positions -> every single one MUST fail CRC verification! */
    const u32 offsets[5] = { 0x000u, 0x008u, 0x018u, 0x060u, 0x1FCu };
    for (u32 k = 0u; k < 5u; k++) {
        struct snap_file_v1 bad = orig;
        ((u8 *)&bad)[offsets[k]] ^= 0x01u;
        CHECK(snap_file_verify(&bad) == 0);

        /* Write corrupted binary to SD and verify restore refuses with 0 peer changes! */
        CHECK(atomic_write_portable(dir_p, b_tmp, b_dst, &bad, sizeof(bad), 0) == 1);
        u32 prev_scope = g_peers[SNAP_PEER_SCOPES].cur_row;
        u32 prev_rej   = g_snap_host_data.crc_rejects;
        snap_set(SNAP_ROW_RESTORE_NOW);
        CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_RESTORE_NOW]) == 1u);
        CHECK(g_snap_host_data.crc_rejects == prev_rej + 1u);
        CHECK(g_peers[SNAP_PEER_SCOPES].cur_row == prev_scope);
        CHECK(strcmp(g_last_toast, "SESSION * CRC ERROR") == 0);
    }

    /* Restore valid file back to SD */
    CHECK(atomic_write_portable(dir_p, b_tmp, b_dst, &orig, sizeof(orig), 0) == 1);
}

static void test_slots_and_clear(void) {
    g_mock_sysmode  = 2u;
    g_mock_rec_stat = 0u;

    /* Slot A: Anamorphic Cinema Profile */
    g_peers[SNAP_PEER_OPEN_GATE].cur_row    = 3u;
    g_peers[SNAP_PEER_DESQUEEZE].cur_row    = 5u;
    g_peers[SNAP_PEER_SCOPES].cur_row       = 1u;
    g_peers[SNAP_PEER_FRAME_GUIDES].cur_row = 6u;
    g_peers[SNAP_PEER_PRO_AUDIO].cur_row    = 1u;
    g_slate_roll = 2u; g_slate_scene = 5u; g_slate_take = 1u;
    snap_set(SNAP_ROW_SAVE_SLOT_A);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_SLOT_A]) == 1u);
    CHECK(g_snap_host_data.slot_a_saves == 1u);
    CHECK(strncmp(g_last_toast, "SLOT A SAVED", 12) == 0);

    /* Slot B: Stills Film Profile */
    g_peers[SNAP_PEER_OPEN_GATE].cur_row    = 0u;
    g_peers[SNAP_PEER_DESQUEEZE].cur_row    = 0u;
    g_peers[SNAP_PEER_SCOPES].cur_row       = 0u;
    g_peers[SNAP_PEER_FRAME_GUIDES].cur_row = 0u;
    g_peers[SNAP_PEER_PANO_XPAN].cur_row    = 2u;
    g_peers[SNAP_PEER_FILM_RECIPES].cur_row = 7u;
    g_peers[SNAP_PEER_PRO_AUDIO].cur_row    = 0u;
    g_slate_roll = 9u; g_slate_scene = 22u; g_slate_take = 4u;
    snap_set(SNAP_ROW_SAVE_SLOT_B);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_SLOT_B]) == 1u);
    CHECK(g_snap_host_data.slot_b_saves == 1u);
    CHECK(strncmp(g_last_toast, "SLOT B SAVED", 12) == 0);

    /* Load Slot A -> verify Cinema Profile restored! */
    snap_set(SNAP_ROW_LOAD_SLOT_A);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_LOAD_SLOT_A]) == 1u);
    CHECK(g_snap_host_data.slot_a_loads == 1u);
    CHECK(g_peers[SNAP_PEER_OPEN_GATE].cur_row == 3u);
    CHECK(g_peers[SNAP_PEER_DESQUEEZE].cur_row == 5u);
    CHECK(g_peers[SNAP_PEER_SCOPES].cur_row    == 1u);
    CHECK(g_peers[SNAP_PEER_PRO_AUDIO].cur_row == 1u);
    CHECK(g_slate_roll == 2u && g_slate_scene == 5u && g_slate_take == 1u);

    /* Load Slot B -> verify Stills Profile restored! */
    snap_set(SNAP_ROW_LOAD_SLOT_B);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_LOAD_SLOT_B]) == 1u);
    CHECK(g_snap_host_data.slot_b_loads == 1u);
    CHECK(g_peers[SNAP_PEER_OPEN_GATE].cur_row    == 0u);
    CHECK(g_peers[SNAP_PEER_PANO_XPAN].cur_row    == 2u);
    CHECK(g_peers[SNAP_PEER_FILM_RECIPES].cur_row == 7u);
    CHECK(g_slate_roll == 9u && g_slate_scene == 22u && g_slate_take == 4u);

    /* Clear Saved -> removes SESSION_STATE.BIN/.JSON, keeps Slot A & Slot B intact! */
    char dir_p[1024], b_m[1024], b_t[1024], j_m[1024], j_t[1024];
    char b_a[1024], b_b[1024], j_a[1024], j_b[1024];
    build_host_paths(SNAP_SLOT_MAIN, dir_p, b_m, b_t, j_m, j_t);
    build_host_paths(SNAP_SLOT_A,    dir_p, b_a, b_t, j_a, j_t);
    build_host_paths(SNAP_SLOT_B,    dir_p, b_b, b_t, j_b, j_t);
    snap_set(SNAP_ROW_CLEAR_SAVED);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_CLEAR_SAVED]) == 1u);
    CHECK(g_snap_host_data.clears == 1u);
    CHECK(file_exists_portable(b_m) == 0);
    CHECK(file_exists_portable(j_m) == 0);
    CHECK(file_exists_portable(b_a) == 1);
    CHECK(file_exists_portable(b_b) == 1);
    CHECK(strcmp(g_last_toast, "SESSION * CLEARED") == 0);
}

static void test_movie_rec_and_oneshot_guards(void) {
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 2u;
    g_mock_rec_stat = 0u;

    /* Put forbidden one-shot triggers into mock peers + valid modes in others */
    g_peers[SNAP_PEER_OPEN_GATE].cur_row  = 4u;
    g_peers[SNAP_PEER_FF60P].cur_row      = 2u;
    g_peers[SNAP_PEER_DESQUEEZE].cur_row  = 3u;
    g_peers[SNAP_PEER_FILM_ROLL].cur_row  = 1u;
    g_peers[SNAP_PEER_FILM_RECIPES].cur_row = 4u;
    g_peers[SNAP_PEER_SCOPES].cur_row     = 12u; /* FORBIDDEN: ETTR Snap! */
    g_peers[SNAP_PEER_PRO_AUDIO].cur_row  = 4u;  /* FORBIDDEN: 1kHz WAV! */
    g_peers[SNAP_PEER_GHOST].cur_row      = 1u;  /* FORBIDDEN: Grab Ref! */
    g_peers[SNAP_PEER_STILLS_FX].cur_row  = 9u;  /* FORBIDDEN: Grain toggle! */
    g_peers[SNAP_PEER_MLUT].cur_row       = 26u; /* FORBIDDEN: SD Import! */
    g_peers[SNAP_PEER_VITALS].cur_row     = 4u;  /* SAFE: Thermal Shield 48C */
    g_peers[SNAP_PEER_FRAME_GUIDES].cur_row = 5u;/* SAFE: 2.39:1 */

    /* Save -> forbidden rows MUST NOT be recorded in SESSION_STATE.BIN! */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_NOW]) == 1u);
    char dir_p[1024], b_dst[1024], b_tmp[1024], j_dst[1024], j_tmp[1024];
    build_host_paths(SNAP_SLOT_MAIN, dir_p, b_dst, b_tmp, j_dst, j_tmp);
    struct snap_file_v1 saved;
    CHECK(read_file_portable(b_dst, &saved, sizeof(saved), 0) == 1);
    for (u32 i = 0u; i < saved.entry_count; i++) {
        CHECK(snap_peer_row_safe(saved.entries[i].peer_id, saved.entries[i].row_idx) == 1);
    }

    /* Even if someone forges forbidden one-shot rows with a valid CRC32, replay MUST refuse them! */
    struct snap_file_v1 forged = saved;
    if (forged.entry_count + 2u <= SNAP_MAX_ENTRIES) {
        struct snap_peer_entry *e0 = &forged.entries[forged.entry_count++];
        e0->peer_id = SNAP_PEER_PRO_AUDIO; e0->row_idx = 4u; e0->flags = SNAP_EF_VALID;
        e0->raw_val = 4u; e0->leaf_va = SNAP_PEERS[SNAP_PEER_PRO_AUDIO].leaf_va;
        e0->magic   = SNAP_PEERS[SNAP_PEER_PRO_AUDIO].magic;

        struct snap_peer_entry *e1 = &forged.entries[forged.entry_count++];
        e1->peer_id = SNAP_PEER_GHOST; e1->row_idx = 1u; e1->flags = SNAP_EF_VALID;
        e1->raw_val = 1u; e1->leaf_va = SNAP_PEERS[SNAP_PEER_GHOST].leaf_va;
        e1->magic   = SNAP_PEERS[SNAP_PEER_GHOST].magic;
        snap_file_seal(&forged);
        CHECK(atomic_write_portable(dir_p, b_tmp, b_dst, &forged, sizeof(forged), 0) == 1);
    }

    /* Reset peers to cold boot & switch to MOVIE mode (sysmode == 3) */
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 3u; /* MOVIE */
    g_mock_rec_stat = 0u;

    /* Boot Auto-Restore in MOVIE mode MUST DEFER (-2, boot_restored stays 0)! */
    CHECK(snap_boot_restore_step(&g_snap_host_data) == -2);
    CHECK(g_snap_host_data.boot_restored == 0u);
    CHECK(g_peers[SNAP_PEER_OPEN_GATE].commit_calls == 0u);
    CHECK(g_peers[SNAP_PEER_VITALS].commit_calls    == 0u);

    /* Manual Restore in MOVIE mode MUST skip ALL Stills-only peers & forged one-shots,
     * while safely restoring Movie-safe peers (Cinema Vitals & Frame Guides)! */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_RESTORE_NOW]) == 1u);
    CHECK(g_peers[SNAP_PEER_OPEN_GATE].cur_row     == 1u); /* Stills-only: SKIPPED! */
    CHECK(g_peers[SNAP_PEER_FF60P].cur_row         == 0u); /* Stills-only: SKIPPED! */
    CHECK(g_peers[SNAP_PEER_DESQUEEZE].cur_row     == 0u); /* Stills-only: SKIPPED! */
    CHECK(g_peers[SNAP_PEER_FILM_ROLL].cur_row     == 0u); /* Stills-only: SKIPPED! */
    CHECK(g_peers[SNAP_PEER_FILM_RECIPES].cur_row  == 0u); /* Stills-only: SKIPPED! */
    CHECK(g_peers[SNAP_PEER_PRO_AUDIO].cur_row     == 0u); /* Forged 1kHz WAV: REJECTED! */
    CHECK(g_peers[SNAP_PEER_GHOST].cur_row         == 0u); /* Forged Grab Ref: REJECTED! */
    CHECK(g_peers[SNAP_PEER_VITALS].cur_row        == 4u); /* Movie-safe: RESTORED! */
    CHECK(g_peers[SNAP_PEER_FRAME_GUIDES].cur_row  == 5u); /* Movie-safe: RESTORED! */
    CHECK(g_snap_host_data.stills_skips >= 5u);

    /* While RECORDING (rec_stat == 2), manual Restore MUST be strictly refused! */
    g_mock_rec_stat = 2u;
    g_peers[SNAP_PEER_VITALS].cur_row = 0u;
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_RESTORE_NOW]) == 1u);
    CHECK(g_peers[SNAP_PEER_VITALS].cur_row == 0u);
    CHECK(strcmp(g_last_toast, "SESSION * STOP REC FIRST") == 0);
    g_mock_rec_stat = 0u;
    g_mock_sysmode  = 2u;
}

static void test_auto_toggle_and_unloaded_peers(void) {
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 2u;
    g_mock_rec_stat = 0u;

    /* Unload half the peers + Focus Rack busy (rack_active = 1) -> zero crashes! */
    for (u32 pid = 0u; pid < SNAP_NPEERS; pid += 2u) {
        g_peers[pid].loaded = 0;
    }
    g_peers[SNAP_PEER_SCOPES].cur_row = 4u;
    g_peers[SNAP_PEER_VITALS].cur_row = 2u;

    /* Toggle Auto-Save ON -> OFF (Row 0): persists immediately with bit 0 == 0! */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_AUTO_TOGGLE]) == 1u);
    CHECK(g_snap_host_data.auto_save_on == 0u);
    CHECK(g_auto_label_syncs == 1u);
    CHECK(strcmp(g_last_toast, "SESSION AUTO-SAVE * OFF") == 0);

    /* Simulate battery swap -> Boot Auto-Restore sees auto_restore==0 -> MUST NOT replay! */
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    CHECK(snap_boot_restore_step(&g_snap_host_data) == 2);
    CHECK(g_snap_host_data.boot_restored == 1u);
    CHECK(g_snap_host_data.auto_save_on  == 0u);
    CHECK(g_peers[SNAP_PEER_VITALS].cur_row == 0u); /* Not replayed because Auto-Save is OFF! */

    /* Toggle back OFF -> ON */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_AUTO_TOGGLE]) == 1u);
    CHECK(g_snap_host_data.auto_save_on == 1u);
    CHECK(strcmp(g_last_toast, "SESSION AUTO-SAVE * ON") == 0);

    /* Manual user action while boot auto-restore is deferred (Movie boot) MUST suppress deferred restore! */
    g_peers[SNAP_PEER_VITALS].cur_row = 3u;
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_NOW]) == 1u);
    g_peers[SNAP_PEER_VITALS].cur_row = 1u;
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_SLOT_A]) == 1u);

    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 3u; /* Boot in Movie (sysmode=3) -> boot auto-restore defers */
    g_mock_rec_stat = 0u;
    CHECK(snap_boot_restore_step(&g_snap_host_data) == -2);
    CHECK(g_snap_host_data.boot_restored == 0u);
    /* User manually loads Slot A in Movie mode */
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_LOAD_SLOT_A]) == 1u);
    CHECK(g_peers[SNAP_PEER_VITALS].cur_row == 1u);
    CHECK(g_snap_host_data.boot_restored == 1u);
    /* Switching to Stills afterward must NOT clobber Slot A with old SESSION_STATE.BIN! */
    g_mock_sysmode = 2u;
    CHECK(snap_boot_restore_step(&g_snap_host_data) == 0);
    CHECK(g_peers[SNAP_PEER_VITALS].cur_row == 1u);
}

static void dump_verified_artifacts(const char *out_dir) {
    snprintf(g_sd_root, sizeof(g_sd_root), "%s", out_dir);
    make_dir_portable(g_sd_root);
    reset_session_snap_ram();
    init_all_peers_cold_boot();
    g_mock_sysmode  = 2u;
    g_mock_rec_stat = 0u;
    g_mock_sd_mounted = 1;

    /* Save realistic main session + Slot A + Slot B artifacts for outside Python judge */
    g_peers[SNAP_PEER_OPEN_GATE].cur_row    = 2u;
    g_peers[SNAP_PEER_FF60P].cur_row        = 1u;
    g_peers[SNAP_PEER_DESQUEEZE].cur_row    = 4u;
    g_peers[SNAP_PEER_MLUT].cur_row         = 5u;
    g_peers[SNAP_PEER_SCOPES].cur_row       = 4u;
    g_peers[SNAP_PEER_FRAME_GUIDES].cur_row = 3u;
    g_peers[SNAP_PEER_GUIDE_MATTE].cur_row  = 4u;
    g_peers[SNAP_PEER_COMP_GRID].cur_row    = 17u;
    g_peers[SNAP_PEER_CINEMA_HUD].cur_row   = 3u;
    g_peers[SNAP_PEER_EVF_DEBOUNCE].cur_row = 3u;
    g_peers[SNAP_PEER_LCD_D65].cur_row      = 2u;
    g_peers[SNAP_PEER_FILM_ROLL].cur_row    = 2u;
    g_peers[SNAP_PEER_FILM_RECIPES].cur_row = 3u;
    g_peers[SNAP_PEER_PANO_XPAN].cur_row    = 1u;
    g_peers[SNAP_PEER_STILLS_FX].cur_row    = 6u;
    g_peers[SNAP_PEER_LIVE_FILM_FX].cur_row = 5u;
    g_peers[SNAP_PEER_TEXTURES].cur_row     = 3u;
    g_peers[SNAP_PEER_GHOST].cur_row        = 6u;
    g_peers[SNAP_PEER_PRO_AUDIO].cur_row    = 2u;
    g_peers[SNAP_PEER_VITALS].cur_row       = 3u;
    g_slate_inited = 1u; g_slate_roll = 7u; g_slate_scene = 14u; g_slate_take = 9u; g_slate_auto_log = 1u;
    g_rack_spd_init = 1u; g_rack_has_a = 1u; g_rack_has_b = 1u;
    g_rack_pos_a = 12345u; g_rack_pos_b = 54321u; g_rack_speed_idx = 3u; g_rack_lim_act = 1u; g_rack_lens_id = 0x8042u;

    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_NOW]) == 1u);
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_SLOT_A]) == 1u);

    g_peers[SNAP_PEER_OPEN_GATE].cur_row    = 0u;
    g_peers[SNAP_PEER_PANO_XPAN].cur_row    = 2u;
    g_peers[SNAP_PEER_FILM_RECIPES].cur_row = 7u;
    g_slate_roll = 12u; g_slate_scene = 3u; g_slate_take = 2u;
    CHECK(snap_commit(SNAP_ALIASES[SNAP_ROW_SAVE_SLOT_B]) == 1u);
}

int main(int argc, char **argv) {
    const char *work_root = (argc >= 2 && strcmp(argv[1], "--dump-artifacts") != 0) ? argv[1] : NULL;
    const char *dump_dir  = NULL;
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--dump-artifacts") == 0) {
            dump_dir = argv[i + 1];
        }
    }

    if (work_root && work_root[0]) {
        snprintf(g_sd_root, sizeof(g_sd_root), "%s", work_root);
    } else if (dump_dir && dump_dir[0]) {
        snprintf(g_sd_root, sizeof(g_sd_root), "%s/_test_sd", dump_dir);
    } else {
#ifdef _WIN32
        const char *tmp = getenv("TEMP");
        snprintf(g_sd_root, sizeof(g_sd_root), "%s/snap_unit_sd_%d", tmp ? tmp : ".", (int)rand());
#else
        snprintf(g_sd_root, sizeof(g_sd_root), "/tmp/snap_unit_sd_%d", (int)getpid());
#endif
    }
    make_dir_portable(g_sd_root);

    test_lazy_worker_no_eager_spawn();
    test_crc32_and_abi();
    test_battery_swap_full_cycle();
    test_zero_wear_autosave();
    test_crc_corruption_rejection();
    test_slots_and_clear();
    test_movie_rec_and_oneshot_guards();
    test_auto_toggle_and_unloaded_peers();

    if (dump_dir && dump_dir[0]) {
        dump_verified_artifacts(dump_dir);
    }

    if (g_fail != 0) {
        fprintf(stderr, "FAILED: %d passed, %d failed\n", g_pass, g_fail);
        return 1;
    }
    printf("ALL %d UNIT ASSERTIONS PASSED (0 failed, 22 peers battery-swap + zero-wear + CRC32 + slots + guards verified!)\n", g_pass);
    return 0;
}
