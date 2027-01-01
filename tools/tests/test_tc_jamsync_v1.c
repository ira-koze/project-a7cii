/*
 * test_tc_jamsync_v1.c — Comprehensive Host + Ubuntu GCC + WSL2 QEMU AArch64 Unit &
 *                        Live UDP :9042 Loopback Test Suite for `tc_jamsync_c2_v1`
 *                        (Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync)
 *
 * Portable across Windows Zig CC, Linux x86_64 GCC, WSL2 QEMU AArch64, & macOS Mach-O.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define TCJ_HAVE_POSIX_UDP 1
#else
#define TCJ_HAVE_POSIX_UDP 0
#endif

/* Inject a host NATV bus pointer BEFORE including natv_card_bus.h */
struct natv_bus;
extern struct natv_bus g_host_natv_bus;
#define NATV_HOST_BUS_PTR (&g_host_natv_bus)
#include "natv_card_bus.h"
struct natv_bus g_host_natv_bus;

#include "tc_jamsync_block.c"
/* Isolate digital_slate_core.h LP64/LLP64 typedefs while keeping real ABI _Static_assert */
#define u8  _slate_u8
#define u16 _slate_u16
#define u32 _slate_u32
#define i32 _slate_i32
#define u64 _slate_u64
#define i64 _slate_i64
#include "digital_slate_core.h"
#undef u8
#undef u16
#undef u32
#undef i32
#undef u64
#undef i64

/* Compile-time ABI proof for peer digital_slate_c2_v1 card_snap.tc_hh offset */
_Static_assert(0xA0u + __builtin_offsetof(struct slate_snapshot, tc_hh) == TCJ_SLATE_SNAP_TC_OFF,
               "TCJ_SLATE_SNAP_TC_OFF must match digital_slate_c2_v1 card_snap.tc_hh");

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [L%d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* =========================================================================
 * Host Stubs for tc_jamsync_block.c
 * ========================================================================= */
struct tcj_data g_tcj_host_data;

static u64  g_stub_mono_ns = 10000000000ULL;
static u64  g_stub_rt_sec  = 1735215728ULL; /* 2024-12-26 12:22:08 UTC */
static u32  g_stub_rt_nsec = 500000000u;    /* .500 s */
static u32  g_stub_rec_status = 0u;
static u32  g_stub_rec_vmask  = 7u;
static u32  g_stub_sysmode    = TCJ_SYSMODE_MOVIE;
static u32  g_stub_active_sid = 4u; /* LCD shooting LiveView */
static int  g_stub_rec_toggle_calls = 0;
static int  g_stub_rec_toggle_auto_flip = 1;
static u32  g_stub_cam_fps = 24u;
static u32  g_stub_cam_df  = 0u;
static u32  g_stub_cp_peak = 0u;
static int  g_stub_jam_calls = 0;
static struct tcj_timecode g_stub_last_jam_tc;
static u32  g_stub_last_free_run = 0u;
static struct tcj_timecode g_stub_live_cam_tc;
static int  g_stub_beep_calls = 0;
static int  g_stub_slate_calls = 0;
static struct tcj_timecode g_stub_slate_tc;
static int  g_stub_toast_calls = 0;
static char g_stub_last_toast[64];

/* Synthetic audio feed queue (interleaved stereo 48 kHz s16) */
static const i16 *g_stub_aud_buf = NULL;
static u32        g_stub_aud_total_frames = 0u;
static u32        g_stub_aud_pos = 0u;
static u32        g_stub_aud_backend = TCJ_AUD_BTAB_RING;

/* Worker tick stepper for deterministic single-threaded host & QEMU tests */
static int g_stub_auto_stop_after_ticks = 0;
static int g_stub_ticks_seen = 0;

/* Optional real POSIX UDP socket or queued RX/TX packet stubs */
static int  g_stub_use_real_udp = 0;
static u8   g_stub_udp_q[16][64];
static u32  g_stub_udp_q_len[16];
static u32  g_stub_udp_q_ip[16];
static u32  g_stub_udp_q_rd = 0u;
static u32  g_stub_udp_q_wr = 0u;

static u8   g_stub_tx_q[16][64];
static u32  g_stub_tx_q_len[16];
static u32  g_stub_tx_q_ip[16];
static u16  g_stub_tx_q_port[16];
static u32  g_stub_tx_q_cnt = 0u;
static void (*g_stub_on_tick_cb)(int tick) = NULL;

static void host_reset_all(void) {
    memset(&g_tcj_host_data, 0, sizeof(g_tcj_host_data));
    memset(&g_host_natv_bus, 0, sizeof(g_host_natv_bus));
    memset(&g_stub_last_jam_tc, 0, sizeof(g_stub_last_jam_tc));
    memset(&g_stub_live_cam_tc, 0, sizeof(g_stub_live_cam_tc));
    memset(&g_stub_slate_tc, 0, sizeof(g_stub_slate_tc));
    memset(g_stub_last_toast, 0, sizeof(g_stub_last_toast));
    g_stub_mono_ns      = 10000000000ULL;
    g_stub_rec_status   = 0u;
    g_stub_rec_vmask    = 7u;
    g_stub_sysmode      = TCJ_SYSMODE_MOVIE;
    g_stub_active_sid   = 4u;
    g_stub_rec_toggle_calls = 0;
    g_stub_rec_toggle_auto_flip = 1;
    g_stub_cam_fps      = 24u;
    g_stub_cam_df       = 0u;
    g_stub_cp_peak      = 0u;
    g_stub_jam_calls    = 0;
    g_stub_last_free_run = 0u;
    g_stub_beep_calls   = 0;
    g_stub_slate_calls  = 0;
    g_stub_toast_calls  = 0;
    g_stub_aud_buf      = NULL;
    g_stub_aud_total_frames = 0u;
    g_stub_aud_pos      = 0u;
    g_stub_aud_backend  = TCJ_AUD_BTAB_RING;
    g_stub_auto_stop_after_ticks = 0;
    g_stub_ticks_seen   = 0;
    g_stub_use_real_udp = 0;
    g_stub_udp_q_rd     = 0u;
    g_stub_udp_q_wr     = 0u;
    g_stub_tx_q_cnt     = 0u;
    g_stub_on_tick_cb   = NULL;
}

void tcj_host_sleep_ms(u32 ms) {
    g_stub_mono_ns += (u64)ms * 1000000ULL;
    g_stub_ticks_seen++;
    if (g_stub_on_tick_cb) g_stub_on_tick_cb(g_stub_ticks_seen);
    if (g_stub_auto_stop_after_ticks > 0 && g_stub_ticks_seen >= g_stub_auto_stop_after_ticks) {
        g_tcj_host_data.req_mode = TCJ_ROW_OFF;
    }
}
u64  tcj_host_mono_ns(void) { return g_stub_mono_ns; }
int  tcj_host_read_realtime(u64 *out_sec, u32 *out_nsec) {
    *out_sec = g_stub_rt_sec; *out_nsec = g_stub_rt_nsec; return 1;
}
u32  tcj_host_read_rec_status(void) { return g_stub_rec_status; }
u32  tcj_host_read_rec_status_checked(u32 *out_verified_mask) {
    if (out_verified_mask) *out_verified_mask = g_stub_rec_vmask;
    if (g_stub_rec_vmask == 0u) return 1u;
    return g_stub_rec_status;
}
u32  tcj_host_read_sysmode(void) { return g_stub_sysmode; }
u32  tcj_host_read_camera_fps_and_df(u32 *out_is_df) {
    if (out_is_df) *out_is_df = g_stub_cam_df;
    return g_stub_cam_fps;
}
void tcj_host_read_camera_live_tc(u8 fps_code, struct tcj_timecode *out_tc) {
    *out_tc = g_stub_live_cam_tc;
    if (out_tc->valid) {
        out_tc->fps_code   = fps_code;
        out_tc->drop_frame = tcj_fps_is_df(fps_code);
    }
}
u32  tcj_host_read_cp_audio_peak_pct(void) { return g_stub_cp_peak; }
int  tcj_host_hw_jam_tc(const struct tcj_timecode *tc, u32 free_run) {
    if (tcj_is_rec_active(g_stub_rec_status)) return -1;
    g_stub_jam_calls++;
    g_stub_last_jam_tc   = *tc;
    g_stub_last_free_run = free_run;
    g_stub_live_cam_tc   = *tc;
    return 1;
}
int  tcj_host_hw_toggle_movie_rec(volatile struct tcj_data *d) {
    if (!tcj_is_shooting_sid(g_stub_active_sid) || g_stub_sysmode != TCJ_SYSMODE_MOVIE) {
        return 0;
    }
    g_stub_rec_toggle_calls++;
    if (d) d->osal_rec_calls += 2u;
    if (g_stub_rec_toggle_auto_flip) {
        g_stub_rec_status = tcj_is_rec_active(g_stub_rec_status) ? 0u : 2u;
    }
    return 1;
}
int  tcj_host_hw_confirm_beep(void) { g_stub_beep_calls++; return 1; }
int  tcj_host_sync_peer_slate(const struct tcj_timecode *tc) {
    g_stub_slate_calls++; g_stub_slate_tc = *tc; return 1;
}
struct tcj_scratch *tcj_host_alloc_scratch(void) {
    return (struct tcj_scratch *)calloc(1u, sizeof(struct tcj_scratch));
}
void tcj_host_free_scratch(struct tcj_scratch *sc) { free(sc); }
void tcj_host_aud_open_ro(struct tcj_worker_io *io) { io->aud_backend = g_stub_aud_backend; }
u32  tcj_host_aud_read_ro(struct tcj_worker_io *io, i16 *out_lr, u32 max_frames) {
    io->aud_backend = g_stub_aud_backend;
    if (!g_stub_aud_buf || g_stub_aud_pos >= g_stub_aud_total_frames) return 0u;
    u32 rem = g_stub_aud_total_frames - g_stub_aud_pos;
    u32 take = (rem < max_frames) ? rem : max_frames;
    memcpy(out_lr, g_stub_aud_buf + g_stub_aud_pos * 2u, (size_t)take * 2u * sizeof(i16));
    g_stub_aud_pos += take;
    return take;
}
void tcj_host_aud_close_ro(struct tcj_worker_io *io) { io->aud_backend = TCJ_AUD_NONE; }

int  tcj_host_udp_open(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io->udp_fd >= 0) return 1;
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp) {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) { d->err = TCJ_ERR_UDP_SOCK; return 0; }
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        struct sockaddr_in sin;
        memset(&sin, 0, sizeof(sin));
        sin.sin_family      = AF_INET;
        sin.sin_port        = htons(TCJ_UDP_PORT);
        sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(fd, (struct sockaddr *)&sin, sizeof(sin)) < 0) {
            close(fd);
            d->err = TCJ_ERR_UDP_SOCK;
            return 0;
        }
        io->udp_fd     = fd;
        d->udp_fd_open = 1u;
        return 1;
    }
#endif
    io->udp_fd     = 42;
    d->udp_fd_open = 1u;
    return 1;
}

void tcj_host_udp_close(volatile struct tcj_data *d, struct tcj_worker_io *io) {
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp && io && io->udp_fd >= 0) {
        close(io->udp_fd);
    }
#endif
    if (io) io->udp_fd = -1;
    if (d)  d->udp_fd_open = (io && io->udp_tx_fd >= 0) ? 1u : 0u;
}

int  tcj_host_udp_open_tx_bcast(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io->udp_tx_fd >= 0) return 1;
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp) {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) { if (d) d->err = TCJ_ERR_UDP_SOCK; return 0; }
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
        io->udp_tx_fd = fd;
        if (d) d->udp_fd_open = 1u;
        return 1;
    }
#endif
    io->udp_tx_fd = 43;
    if (d) d->udp_fd_open = 1u;
    return 1;
}

void tcj_host_udp_tx_close(volatile struct tcj_data *d, struct tcj_worker_io *io) {
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp && io && io->udp_tx_fd >= 0) {
        close(io->udp_tx_fd);
    }
#endif
    if (io) io->udp_tx_fd = -1;
    if (d)  d->udp_fd_open = (io && io->udp_fd >= 0) ? 1u : 0u;
}

int  tcj_host_udp_sendto(struct tcj_worker_io *io, const u8 *buf, u32 len, u32 dst_ip_be32, u16 port) {
    if (!io || io->udp_tx_fd < 0 || !buf || len == 0u) return 0;
    if (!tcj_is_lan_dest_ipv4_be32(dst_ip_be32)) return 0;
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp) {
        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family      = AF_INET;
        dst.sin_port        = htons(port);
        dst.sin_addr.s_addr = dst_ip_be32;
        ssize_t n = sendto(io->udp_tx_fd, buf, len, 0, (struct sockaddr *)&dst, sizeof(dst));
        return (n == (ssize_t)len) ? 1 : 0;
    }
#endif
    if (g_stub_tx_q_cnt < 16u) {
        u32 c = g_stub_tx_q_cnt++;
        u32 cp = (len < 64u) ? len : 64u;
        memcpy(g_stub_tx_q[c], buf, cp);
        g_stub_tx_q_len[c]  = cp;
        g_stub_tx_q_ip[c]   = dst_ip_be32;
        g_stub_tx_q_port[c] = port;
    }
    return 1;
}

int  tcj_host_udp_recv_nonblock(struct tcj_worker_io *io, u8 *buf, u32 cap, u32 *out_src_ip_be32) {
    if (!io || io->udp_fd < 0) return 0;
#if TCJ_HAVE_POSIX_UDP
    if (g_stub_use_real_udp) {
        struct sockaddr_in src;
        socklen_t slen = (socklen_t)sizeof(src);
        memset(&src, 0, sizeof(src));
        ssize_t n = recvfrom(io->udp_fd, buf, cap, 0, (struct sockaddr *)&src, &slen);
        if (n <= 0) return 0;
        if (out_src_ip_be32) *out_src_ip_be32 = (u32)src.sin_addr.s_addr;
        return (int)n;
    }
#endif
    if (g_stub_udp_q_rd >= g_stub_udp_q_wr) return 0;
    u32 idx = g_stub_udp_q_rd & 15u;
    u32 ln  = g_stub_udp_q_len[idx];
    if (ln > cap) ln = cap;
    memcpy(buf, g_stub_udp_q[idx], ln);
    if (out_src_ip_be32) *out_src_ip_be32 = g_stub_udp_q_ip[idx];
    g_stub_udp_q_rd++;
    return (int)ln;
}

int  tcj_host_spawn_worker(void) { return 1; } /* driven directly by tests */
u32  tcj_host_label_make(void)   { g_tcj_host_data.label_id = 0x01000057u; return 1u; }
void tcj_host_post_toast(const char *msg, u32 prio, u32 accent) {
    (void)prio; (void)accent;
    g_stub_toast_calls++;
    if (msg) {
        strncpy(g_stub_last_toast, msg, sizeof(g_stub_last_toast) - 1u);
        g_stub_last_toast[sizeof(g_stub_last_toast) - 1u] = '\0';
    }
}

/* =========================================================================
 * Standards-Compliant SMPTE 12M Bi-Phase Mark Test Waveform Synthesizer
 * (Supports all 6 FPS rates, polarity inversion, DC offset, noise, jitter)
 * ========================================================================= */
static u32 g_rng = 0x13579BDFu;
static u32 lcg_next(void) {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng;
}

static void synth_pack_ltc80(const struct tcj_timecode *tc, u8 bits80[80], int reverse_sync) {
    memset(bits80, 0, 80u);
    u32 f_u = tc->ff % 10u, f_t = tc->ff / 10u;
    u32 s_u = tc->ss % 10u, s_t = tc->ss / 10u;
    u32 m_u = tc->mm % 10u, m_t = tc->mm / 10u;
    u32 h_u = tc->hh % 10u, h_t = tc->hh / 10u;

    for (u32 k = 0u; k < 4u; k++) bits80[0u  + k] = (u8)((f_u >> k) & 1u);
    for (u32 k = 0u; k < 2u; k++) bits80[8u  + k] = (u8)((f_t >> k) & 1u);
    bits80[10] = tc->drop_frame ? 1u : 0u;
    for (u32 k = 0u; k < 4u; k++) bits80[16u + k] = (u8)((s_u >> k) & 1u);
    for (u32 k = 0u; k < 3u; k++) bits80[24u + k] = (u8)((s_t >> k) & 1u);
    for (u32 k = 0u; k < 4u; k++) bits80[32u + k] = (u8)((m_u >> k) & 1u);
    for (u32 k = 0u; k < 3u; k++) bits80[40u + k] = (u8)((m_t >> k) & 1u);
    for (u32 k = 0u; k < 4u; k++) bits80[48u + k] = (u8)((h_u >> k) & 1u);
    for (u32 k = 0u; k < 2u; k++) bits80[56u + k] = (u8)((h_t >> k) & 1u);

    u16 sw = reverse_sync ? TCJ_LTC_SYNC_REV : TCJ_LTC_SYNC_WORD;
    for (u32 k = 0u; k < 16u; k++) bits80[64u + k] = (u8)((sw >> k) & 1u);

    u32 pbit = (tc->fps_code == TCJ_FPS_25) ? 59u : 27u;
    u32 ones = 0u;
    for (u32 i = 0u; i < 80u; i++) ones += bits80[i];
    if ((ones & 1u) != 0u) bits80[pbit] = 1u;
}

static void synth_halfbit_ratio(u8 fps_code, u32 *num, u32 *den) {
    if (fps_code == TCJ_FPS_23976)      { *num = 1001u; *den = 80u; }  /* 2002.0 / 160 */
    else if (fps_code == TCJ_FPS_24)    { *num = 25u;   *den = 2u;  }  /* 2000.0 / 160 */
    else if (fps_code == TCJ_FPS_25)    { *num = 12u;   *den = 1u;  }  /* 1920.0 / 160 */
    else if (fps_code == TCJ_FPS_30)    { *num = 10u;   *den = 1u;  }  /* 1600.0 / 160 */
    else                                { *num = 1001u; *den = 100u; } /* 1601.6 / 160 */
}

static u32 synth_ltc_stream(const struct tcj_timecode *start_tc, u32 n_frames,
                            i16 *out_mono, u32 out_cap,
                            i16 amp, int invert, i16 dc_off, i16 noise_amp,
                            int jitter_max_samp, int reverse_sync) {
    u32 hb_num = 1001u, hb_den = 80u;
    synth_halfbit_ratio(start_tc->fps_code, &hb_num, &hb_den);
    u32 acc = 0u, pos = 0u;
    i16 pol = invert ? -1 : 1;
    struct tcj_timecode cur = *start_tc;
    u8 bits80[80];

    for (u32 f = 0u; f < n_frames; f++) {
        synth_pack_ltc80(&cur, bits80, reverse_sync);
        for (u32 b = 0u; b < 80u; b++) {
            pol = (i16)(-pol);
            acc += hb_num;
            u32 n0 = acc / hb_den;
            acc %= hb_den;
            if (jitter_max_samp > 0 && n0 > 4u) {
                int j = (int)(lcg_next() % (u32)(2 * jitter_max_samp + 1)) - jitter_max_samp;
                if ((int)n0 + j >= 3) n0 = (u32)((int)n0 + j);
            }
            for (u32 s = 0u; s < n0 && pos < out_cap; s++) {
                i32 v = (s == 0u) ? 0 : ((i32)pol * (i32)amp);
                v += (i32)dc_off;
                if (noise_amp > 0) {
                    i32 rn = (i32)(lcg_next() % (u32)(2 * noise_amp + 1)) - (i32)noise_amp;
                    v += rn;
                }
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                out_mono[pos++] = (i16)v;
            }
            if (bits80[b]) pol = (i16)(-pol);
            acc += hb_num;
            u32 n1 = acc / hb_den;
            acc %= hb_den;
            for (u32 s = 0u; s < n1 && pos < out_cap; s++) {
                i32 v = (bits80[b] && s == 0u) ? 0 : ((i32)pol * (i32)amp);
                v += (i32)dc_off;
                if (noise_amp > 0) {
                    i32 rn = (i32)(lcg_next() % (u32)(2 * noise_amp + 1)) - (i32)noise_amp;
                    v += rn;
                }
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                out_mono[pos++] = (i16)v;
            }
        }
        tcj_tc_increment(&cur);
    }
    /* Emit the closing clock transition of bit 79 of the final frame (bit 0 edge of next frame) */
    pol = (i16)(-pol);
    for (u32 s = 0u; s < 16u && pos < out_cap; s++) {
        i32 v = (s == 0u) ? 0 : ((i32)pol * (i32)amp);
        v += (i32)dc_off;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out_mono[pos++] = (i16)v;
    }
    return pos;
}

/* =========================================================================
 * Test Suite Functions
 * ========================================================================= */

static void test_ltc_all_6_fps(void) {
    static const struct {
        u8 fps_code;
        u8 hh, mm, ss, ff, df;
        const char *name;
    } cases[6] = {
        { TCJ_FPS_23976,    14u, 22u,  8u, 11u, 0u, "23.976 fps" },
        { TCJ_FPS_24,        1u,  0u, 59u, 21u, 0u, "24 fps (min rollover)" },
        { TCJ_FPS_25,       23u, 59u, 59u, 22u, 0u, "25 fps EBU (midnight rollover)" },
        { TCJ_FPS_2997_NDF, 10u, 15u, 30u, 26u, 0u, "29.97 NDF" },
        { TCJ_FPS_2997_DF,   1u,  0u, 59u, 27u, 1u, "29.97 DF (drop 00/01 rollover)" },
        { TCJ_FPS_30,       12u, 34u, 56u, 27u, 0u, "30 fps" },
    };

    i16 *pcm = (i16 *)malloc(32768u * sizeof(i16));
    CHECK(pcm != NULL, "alloc pcm buf");

    for (u32 c = 0u; c < 6u; c++) {
        struct tcj_timecode start = {
            cases[c].hh, cases[c].mm, cases[c].ss, cases[c].ff,
            cases[c].fps_code, cases[c].df, 1u, 0u
        };
        u32 ns = synth_ltc_stream(&start, 8u, pcm, 32768u, 12000, 0, 0, 0, 0, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);

        /* Feed in 512-sample chunks just like live audio capture */
        u32 lock_hits = 0u;
        for (u32 off = 0u; off < ns; off += 512u) {
            u32 take = (ns - off < 512u) ? (ns - off) : 512u;
            lock_hits += tcj_ltc_dec_process_s16(&dec, pcm + off, take, 1u, 0u);
        }

        /* Expected final frame = start + 7 frames */
        struct tcj_timecode exp = start;
        for (u32 k = 0u; k < 7u; k++) tcj_tc_increment(&exp);

        CHECK(dec.locked == 1u, cases[c].name);
        CHECK(lock_hits >= 4u, cases[c].name);
        CHECK(dec.consec_valid >= 6u, cases[c].name);
        CHECK(dec.locked_tc.fps_code == cases[c].fps_code, cases[c].name);
        CHECK(dec.locked_tc.drop_frame == cases[c].df, cases[c].name);
        CHECK(tcj_tc_equal_hmsf(&dec.locked_tc, &exp), cases[c].name);
    }

    /* 29.97 DF 10th-minute NO-drop check: 01:09:59;28 -> 01:09:59;29 -> 01:10:00;00 -> 01:10:00;01 */
    {
        struct tcj_timecode df10 = { 1u, 9u, 59u, 27u, TCJ_FPS_2997_DF, 1u, 1u, 0u };
        u32 ns = synth_ltc_stream(&df10, 6u, pcm, 32768u, 12000, 0, 0, 0, 0, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns, 1u, 0u);
        CHECK(dec.locked == 1u && dec.locked_tc.hh == 1u && dec.locked_tc.mm == 10u &&
              dec.locked_tc.ss == 0u && dec.locked_tc.ff == 2u && dec.locked_tc.drop_frame == 1u,
              "29.97 DF 10th-minute keeps frames 00 and 01");
    }

    free(pcm);
}

static void test_ltc_impairments_and_false_triggers(void) {
    i16 *pcm = (i16 *)malloc(65536u * sizeof(i16));
    CHECK(pcm != NULL, "alloc impair pcm");

    /* 1. Polarity inversion */
    {
        struct tcj_timecode start = { 8u, 30u, 15u, 4u, TCJ_FPS_23976, 0u, 1u, 0u };
        u32 ns = synth_ltc_stream(&start, 6u, pcm, 32768u, 10000, 1 /* invert */, 0, 0, 0, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns, 1u, 0u);
        CHECK(dec.locked == 1u && dec.locked_tc.hh == 8u && dec.locked_tc.mm == 30u &&
              dec.locked_tc.ss == 15u && dec.locked_tc.ff == 9u,
              "LTC polarity inversion invariant");
    }

    /* 2. Quiet -30 dBFS signal (amp=1200) + DC offset (+3500) + white noise (+-180) */
    {
        struct tcj_timecode start = { 16u, 45u, 12u, 0u, TCJ_FPS_25, 0u, 1u, 0u };
        u32 ns = synth_ltc_stream(&start, 8u, pcm, 32768u, 1200, 0, 3500, 180, 0, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns, 1u, 0u);
        CHECK(dec.locked == 1u && dec.locked_tc.fps_code == TCJ_FPS_25 &&
              dec.locked_tc.hh == 16u && dec.locked_tc.mm == 45u && dec.locked_tc.ss == 12u,
              "LTC quiet + DC offset + noise lock");
    }

    /* 3. Edge timing jitter (+/- 1 sample random wobble per half-bit) */
    {
        struct tcj_timecode start = { 3u, 14u, 15u, 9u, TCJ_FPS_2997_NDF, 0u, 1u, 0u };
        u32 ns = synth_ltc_stream(&start, 8u, pcm, 32768u, 12000, 0, 0, 200, 1, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns, 1u, 0u);
        CHECK(dec.locked == 1u && dec.locked_tc.hh == 3u && dec.locked_tc.mm == 14u &&
              dec.locked_tc.ss == 15u && dec.locked_tc.ff == 16u,
              "LTC timing jitter + noise resilience");
    }

    /* 4. Strictly 2 consecutive frames MUST NOT lock (requires 3 consecutive!) */
    {
        struct tcj_timecode start = { 5u, 0u, 0u, 0u, TCJ_FPS_24, 0u, 1u, 0u };
        u32 ns = synth_ltc_stream(&start, 2u, pcm, 32768u, 12000, 0, 0, 0, 0, 0);
        memset(pcm + ns, 0, 2048u * sizeof(i16));
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns + 2048u, 1u, 0u);
        CHECK(dec.locked == 0u, "2 LTC frames must NOT lock (requires 3)");
    }

    /* 5. Non-monotonic frame jump (f0 -> f1 -> f5) MUST NOT lock! */
    {
        struct tcj_timecode t0 = { 2u, 0u, 0u, 0u, TCJ_FPS_24, 0u, 1u, 0u };
        struct tcj_timecode t5 = { 2u, 0u, 0u, 5u, TCJ_FPS_24, 0u, 1u, 0u };
        u32 n1 = synth_ltc_stream(&t0, 2u, pcm, 16384u, 12000, 0, 0, 0, 0, 0);
        u32 n2 = synth_ltc_stream(&t5, 1u, pcm + n1, 16384u, 12000, 0, 0, 0, 0, 0);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, n1 + n2, 1u, 0u);
        CHECK(dec.locked == 0u, "Non-monotonic TC jump must NOT lock");
    }

    /* 6. Reverse sync word 0x3FFD MUST NOT lock! */
    {
        struct tcj_timecode start = { 4u, 10u, 0u, 0u, TCJ_FPS_25, 0u, 1u, 0u };
        u32 ns = synth_ltc_stream(&start, 6u, pcm, 32768u, 12000, 0, 0, 0, 0, 1 /* reverse */);
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, ns, 1u, 0u);
        CHECK(dec.locked == 0u && dec.frames_decoded == 0u, "Reverse sync 0x3FFD rejected");
    }

    /* 7. Silence, white noise, and 2 kHz square wave MUST NOT false-trigger! */
    {
        struct tcj_ltc_dec dec;
        tcj_ltc_dec_init(&dec);
        memset(pcm, 0, 48000u * sizeof(i16));
        (void)tcj_ltc_dec_process_s16(&dec, pcm, 48000u, 1u, 0u);
        CHECK(dec.locked == 0u && dec.frames_decoded == 0u, "1s silence zero false triggers");

        for (u32 i = 0u; i < 48000u; i++) pcm[i] = (i16)((i32)(lcg_next() & 0xFFFFu) - 32768);
        (void)tcj_ltc_dec_process_s16(&dec, pcm, 48000u, 1u, 0u);
        CHECK(dec.locked == 0u, "1s full-scale white noise zero false triggers");

        for (u32 i = 0u; i < 48000u; i++) pcm[i] = ((i / 12u) & 1u) ? 14000 : -14000;
        (void)tcj_ltc_dec_process_s16(&dec, pcm, 48000u, 1u, 0u);
        CHECK(dec.locked == 0u && dec.frames_decoded == 0u, "1s 2kHz square wave zero false triggers");
    }

    free(pcm);
}

static void test_tcj1_udp_codec_and_security(void) {
    struct tcj_beacon_pkt in, out;
    struct tcj_replay_state rp;
    memset(&in, 0, sizeof(in));
    memset(&rp, 0, sizeof(rp));

    in.version         = TCJ_PKT_VERSION;
    in.flags           = TCJ_PKT_F_FREE_RUN | TCJ_PKT_F_FORCE_JAM | TCJ_PKT_F_TONE_BEEP;
    in.seq             = 100u;
    in.tc.hh           = 14u;
    in.tc.mm           = 22u;
    in.tc.ss           = 8u;
    in.tc.ff           = 11u;
    in.tc.fps_code     = TCJ_FPS_23976;
    in.tc.drop_frame   = 0u;
    in.tc.valid        = 1u;
    in.subframe_us     = 20000u;
    in.latency_comp_ms = 65u;
    in.sender_id       = 0x4332u;
    in.tx_epoch_s      = 1735215728u;

    u8 wire[TCJ_PKT_BYTES];
    CHECK(tcj_pkt_encode(wire, &in) == TCJ_PKT_OK, "TCJ1 encode ok");
    CHECK(wire[0] == 'T' && wire[1] == 'C' && wire[2] == 'J' && wire[3] == '1', "TCJ1 magic bytes");
    CHECK(tcj_pkt_decode(wire, TCJ_PKT_BYTES, &out, &rp) == TCJ_PKT_OK, "TCJ1 decode ok");
    CHECK(out.seq == 100u && out.sender_id == 0x4332u &&
          out.tc.hh == 14u && out.tc.mm == 22u && out.tc.ss == 8u && out.tc.ff == 11u,
          "TCJ1 roundtrip fields match");

    /* Replay rejection */
    CHECK(tcj_pkt_decode(wire, TCJ_PKT_BYTES, &out, &rp) == TCJ_PKT_ERR_REPLAY, "TCJ1 duplicate seq rejected");
    in.seq = 99u;
    (void)tcj_pkt_encode(wire, &in);
    CHECK(tcj_pkt_decode(wire, TCJ_PKT_BYTES, &out, &rp) == TCJ_PKT_ERR_REPLAY, "TCJ1 older seq rejected");

    /* 1-bit CRC corruption */
    in.seq = 101u;
    (void)tcj_pkt_encode(wire, &in);
    wire[15] ^= 0x01u;
    CHECK(tcj_pkt_decode(wire, TCJ_PKT_BYTES, &out, &rp) == TCJ_PKT_ERR_CRC, "TCJ1 bad CRC rejected");

    /* Truncated / wrong magic / bad version / illegal DF frame */
    CHECK(tcj_pkt_decode(wire, 31u, &out, NULL) == TCJ_PKT_ERR_LEN, "TCJ1 short packet rejected");
    wire[0] = 'X';
    CHECK(tcj_pkt_decode(wire, TCJ_PKT_BYTES, &out, NULL) == TCJ_PKT_ERR_MAGIC, "TCJ1 bad magic rejected");

    struct tcj_beacon_pkt bad_df = in;
    bad_df.tc.fps_code   = TCJ_FPS_2997_DF;
    bad_df.tc.drop_frame = 1u;
    bad_df.tc.mm         = 1u;
    bad_df.tc.ss         = 0u;
    bad_df.tc.ff         = 0u; /* Illegal DF frame! */
    CHECK(tcj_pkt_encode(wire, &bad_df) == TCJ_PKT_ERR_TC_RANGE, "Illegal 29.97 DF :00 rejected");

    /* Latency compensation: 20 ms subframe + 65 ms LAN = 85 ms @ 23.976 fps -> +2 frames */
    struct tcj_timecode comp = in.tc;
    u32 adv = tcj_pkt_apply_latency_comp(&comp, 20000u, 65u);
    CHECK(adv == 2u && comp.ff == 13u, "TCJ1 latency comp +2 frames @ 23.976");

    /* Strict LAN-only IPv4 filter (network byte order u32) */
    #define MK_IP(a,b,c,d) ((u32)(a) | ((u32)(b) << 8u) | ((u32)(c) << 16u) | ((u32)(d) << 24u))
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(10, 0, 0, 5)) == 1u,      "10/8 allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(172, 16, 1, 2)) == 1u,    "172.16/12 allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(172, 31, 255, 1)) == 1u,  "172.31/12 allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(192, 168, 1, 42)) == 1u,  "192.168/16 allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(169, 254, 10, 20)) == 1u, "169.254/16 link-local allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(127, 0, 0, 1)) == 1u,     "127/8 loopback allowed");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(8, 8, 8, 8)) == 0u,       "8.8.8.8 rejected");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(172, 15, 0, 1)) == 0u,    "172.15 rejected");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(172, 32, 0, 1)) == 0u,    "172.32 rejected");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(192, 169, 0, 1)) == 0u,   "192.169 rejected");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(224, 0, 0, 1)) == 0u,     "multicast rejected");
    CHECK(tcj_is_lan_ipv4_be32(MK_IP(0, 0, 0, 0)) == 0u,       "0.0.0.0 rejected");
    #undef MK_IP
}

static void test_tod_and_drift_math(void) {
    /* Exact 29.97 DF total-frame roundtrip across tricky boundaries */
    static const struct { u8 hh, mm, ss, ff; } df_pts[] = {
        { 0u,  0u,  0u,  0u },
        { 0u,  0u, 59u, 29u },
        { 0u,  1u,  0u,  2u },
        { 0u,  9u, 59u, 29u },
        { 0u, 10u,  0u,  0u },
        { 0u, 10u,  0u,  1u },
        { 1u,  0u,  0u,  0u },
        { 23u, 59u, 59u, 29u },
    };
    for (u32 i = 0u; i < (u32)(sizeof(df_pts) / sizeof(df_pts[0])); i++) {
        struct tcj_timecode a = { df_pts[i].hh, df_pts[i].mm, df_pts[i].ss, df_pts[i].ff, TCJ_FPS_2997_DF, 1u, 1u, 0u };
        u32 f = tcj_tc_to_total_frames(&a);
        struct tcj_timecode b;
        tcj_total_frames_to_tc(f, TCJ_FPS_2997_DF, &b);
        CHECK(tcj_tc_equal_hmsf(&a, &b), "29.97 DF total_frames roundtrip");
    }

    /* TOD RTC conversion: 12:22:08.500 UTC @ 24p -> 12:22:08:12 */
    struct tcj_timecode tod;
    tcj_tod_from_utc_ns(12ULL * 3600ULL + 22ULL * 60ULL + 8ULL, 500000000u, 0, TCJ_FPS_24, &tod);
    CHECK(tod.hh == 12u && tod.mm == 22u && tod.ss == 8u && tod.ff == 12u, "TOD RTC -> 12:22:08:12 @ 24p");

    /* Drift monitor: +3 frames over 3600 s @ 24 fps -> +125 ms, +34 ppm */
    struct tcj_drift_ref ref = { 1u, 0u, 1000000000ULL, TCJ_FPS_24, 0u, { 0u, 0u } };
    struct tcj_timecode cam = { 1u, 0u, 0u, 3u, TCJ_FPS_24, 0u, 1u, 0u };
    struct tcj_drift_out dr;
    tcj_drift_calc(&ref, 1000000000ULL + 3600ULL * 1000000000ULL, &cam, &dr);
    CHECK(dr.elapsed_s == 3600u && dr.drift_frames == 3 && dr.drift_ms == 125 && dr.drift_ppm == 34,
          "Crystal drift calc (+3f / 3600s = +125ms, +34ppm)");
}

static void test_block_e2e_ltc_recguard_tod_mon_putback(void) {
    /* 1. Row 1: 3.5mm LTC Jam (Right-channel-only LTC -> auto-selects R, locks in 3 frames!) */
    host_reset_all();
    CHECK(tcj_avail() == 0u && tcj_cond() == 1u && g_tcj_host_data.label == 1u, "avail/cond init labels");
    CHECK(tcj_get() == 0u, "initial get() == Off");

    i16 *mono = (i16 *)malloc(32768u * sizeof(i16));
    i16 *stereo = (i16 *)calloc(32768u * 2u, sizeof(i16));
    struct tcj_timecode start = { 14u, 22u, 8u, 11u, TCJ_FPS_23976, 0u, 1u, 0u };
    u32 ns = synth_ltc_stream(&start, 5u, mono, 32768u, 14000, 0, 0, 0, 0, 0);
    /* Put LTC strictly on Right channel (L = 0) to verify dual-channel auto-lock! */
    for (u32 i = 0u; i < ns; i++) { stereo[i * 2u + 0u] = 0; stereo[i * 2u + 1u] = mono[i]; }

    g_stub_aud_buf          = stereo;
    g_stub_aud_total_frames = ns;
    g_stub_auto_stop_after_ticks = 20;

    CHECK(tcj_set(TCJ_ROW_LTC_JAM) == 1u && tcj_get() == TCJ_ROW_LTC_JAM, "staged row 1");
    CHECK(tcj_commit(TCJ_ALIASES[TCJ_ROW_LTC_JAM]) == 1u, "commit row 1");
    (void)tcj_worker_main(NULL);

    CHECK(g_stub_jam_calls == 1, "Row 1 jammed camera TC exactly once");
    CHECK(g_stub_last_free_run == 1u, "Row 1 enabled Free Run");
    CHECK(g_stub_last_jam_tc.hh == 14u && g_stub_last_jam_tc.mm == 22u && g_stub_last_jam_tc.ss == 8u &&
          g_stub_last_jam_tc.ff == 14u, "Row 1 jammed exact T+1 (14:22:08:14 after 3 frames 11,12,13)");
    CHECK(g_stub_beep_calls == 1, "Row 1 fired confirm beep");
    CHECK(g_stub_slate_calls == 1 && g_stub_slate_tc.ff == 14u, "Row 1 synced peer digital_slate");
    CHECK(g_tcj_host_data.mmap_live == 0u && g_tcj_host_data.worker_state == TCJ_WORKER_STOPPED,
          "Row 1 clean exit mmap_live==0");
    CHECK(g_host_natv_bus.card.seq == 0u && g_host_natv_bus.pills[0].seq == 0u,
          "Off clears NATV card & pill cleanly");

    /* 2. Fail-closed RecStatus != 0 guard: MUST NOT write TC while recording OR unverified! */
    CHECK(tcj_fuse_rec_status3_checked(0u, 0u, 0u, 0u) == 1u &&
          tcj_is_rec_active(tcj_fuse_rec_status3_checked(0u, 0u, 0u, 0u)) == 1u,
          "Fail-closed REC fusion: 0/3 prologues verified => guarded (1u)");
    CHECK(tcj_fuse_rec_status3_checked(1u, 0u, 0u, 0u) == 0u &&
          tcj_fuse_rec_status3_checked(7u, 0u, 0u, 0u) == 0u &&
          tcj_fuse_rec_status3_checked(7u, 4u, 0u, 0u) == 4u &&
          tcj_is_rec_active(tcj_fuse_rec_status3_checked(7u, 4u, 0u, 0u)) == 0u,
          "REC fusion: verified idle/standby allows jam");
    CHECK(tcj_fuse_rec_status3_checked(7u, 0u, 2u, 0u) == 2u &&
          tcj_fuse_rec_status3_checked(7u, 0u, 0u, 3u) == 3u &&
          tcj_is_rec_active(tcj_fuse_rec_status3_checked(7u, 0u, 0u, 3u)) == 1u,
          "REC fusion: active/flush PRMs block jam");

    host_reset_all();
    g_stub_rec_status = tcj_fuse_rec_status3_checked(0u, 0u, 0u, 0u); /* 0/3 prologues -> 1u! */
    {
        struct tcj_timecode blocked_tc = { 14u, 22u, 8u, 11u, TCJ_FPS_23976, 0u, 1u, 0u };
        CHECK(tcj_perform_jam(&g_tcj_host_data, &blocked_tc, TCJ_SRC_TOD, 1u, 1u, TCJ_ROW_TOD_JAM) == 0 &&
              g_stub_jam_calls == 0 && g_tcj_host_data.rec_guard_blocks == 1u,
              "Fail-closed unverified REC prologues blocked TC write IPC");
    }

    host_reset_all();
    g_stub_rec_status = 2u; /* RECORDING ACTIVE! */
    g_stub_aud_buf          = stereo;
    g_stub_aud_total_frames = ns;
    g_stub_auto_stop_after_ticks = 15;
    (void)tcj_commit(TCJ_ALIASES[TCJ_ROW_LTC_JAM]);
    (void)tcj_worker_main(NULL);
    CHECK(g_stub_jam_calls == 0 && g_tcj_host_data.rec_guard_blocks >= 1u,
          "Fail-closed RecStatus != 0 blocked TC write IPC");

    /* 3. Row 4: 1-Tap System Clock TOD Jam */
    host_reset_all();
    g_stub_rt_sec  = 19ULL * 3600ULL + 5ULL * 60ULL + 42ULL;
    g_stub_rt_nsec = 250000000u; /* 0.25 s @ 24p = frame 6 */
    g_stub_cam_fps = 24u;
    g_stub_auto_stop_after_ticks = 3;
    (void)tcj_commit(TCJ_ALIASES[TCJ_ROW_TOD_JAM]);
    (void)tcj_worker_main(NULL);
    CHECK(g_stub_jam_calls == 1 && g_stub_last_jam_tc.hh == 19u && g_stub_last_jam_tc.mm == 5u &&
          g_stub_last_jam_tc.ss == 42u && g_stub_last_jam_tc.ff == 6u && g_stub_beep_calls == 1,
          "Row 4 1-tap TOD RTC jam exact");

    /* 4. Row 5: LTC Signal Monitor (100% RO — ZERO TC writes!) */
    host_reset_all();
    g_stub_aud_buf          = stereo;
    g_stub_aud_total_frames = ns;
    g_stub_auto_stop_after_ticks = 12;
    (void)tcj_commit(TCJ_ALIASES[TCJ_ROW_LTC_MON]);
    /* Stop via shutdown mid-stream so we inspect live NATV monitor reticle BEFORE Off teardown */
    (void)tcj_worker_main(NULL);
    CHECK(g_stub_jam_calls == 0, "Row 5 LTC Monitor performed 0 TC writes");
    CHECK(g_tcj_host_data.ltc_locks >= 1u && g_tcj_host_data.mon_tc.valid == 1u &&
          g_tcj_host_data.mon_tc.hh == 14u && g_tcj_host_data.mon_tc.mm == 22u,
          "Row 5 LTC Monitor decoded live TC read-only");
    CHECK(g_tcj_host_data.mmap_live == 0u, "Row 5 clean teardown mmap_live==0");

    /* 5. Verify NATV card/pill populated while active & cleared by tcj_putback (L38)! */
    host_reset_all();
    struct tcj_timecode sample_tc = { 14u, 22u, 8u, 11u, TCJ_FPS_23976, 0u, 1u, 0u };
    tcj_publish_jammed_card(&g_tcj_host_data, &sample_tc, TCJ_SRC_LTC);
    tcj_publish_pill(&g_tcj_host_data, TCJ_ROW_LTC_JAM, &sample_tc);
    CHECK(g_host_natv_bus.card.seq > 0u && g_host_natv_bus.card.kind == NATV_KIND_CARD_CENTER &&
          strcmp(g_host_natv_bus.card.title, "TC JAMMED") == 0 &&
          strstr(g_host_natv_bus.card.line2, "UNPLUG") != NULL,
          "NATV TC JAMMED card + UNPLUG prompt verified");
    CHECK(g_host_natv_bus.pills[0].seq > 0u && g_host_natv_bus.pills[0].src_id == NATV_SRC_TC_JAM &&
          (g_host_natv_bus.pills[0].flags & NATV_PF_SHOW_REC) != 0u,
          "NATV passive corner pill active with NATV_PF_SHOW_REC");

    tcj_putback();
    CHECK(g_tcj_host_data.shutdown == 1u && g_tcj_host_data.req_mode == TCJ_ROW_OFF &&
          g_host_natv_bus.card.seq == 0u && g_host_natv_bus.pills[0].seq == 0u,
          "L38 tcj_putback cleanly shuts down & clears NATV card + pill");

    free(mono);
    free(stereo);
}

static void test_live_udp_9042_loopback(void) {
    host_reset_all();

    struct tcj_beacon_pkt pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.version         = TCJ_PKT_VERSION;
    pkt.flags           = TCJ_PKT_F_FREE_RUN | TCJ_PKT_F_FORCE_JAM | TCJ_PKT_F_TONE_BEEP;
    pkt.seq             = 77u;
    pkt.tc.hh           = 18u;
    pkt.tc.mm           = 45u;
    pkt.tc.ss           = 12u;
    pkt.tc.ff           = 10u;
    pkt.tc.fps_code     = TCJ_FPS_25;
    pkt.tc.drop_frame   = 0u;
    pkt.tc.valid        = 1u;
    pkt.subframe_us     = 0u;
    pkt.latency_comp_ms = 40u; /* +1 frame @ 25 fps -> 18:45:12:11 */
    pkt.sender_id       = 0x7C21u;
    pkt.tx_epoch_s      = 1735215728u;

    u8 good_wire[TCJ_PKT_BYTES];
    u8 bad_wire[TCJ_PKT_BYTES];
    CHECK(tcj_pkt_encode(good_wire, &pkt) == TCJ_PKT_OK, "Encode loopback TCJ1");
    memcpy(bad_wire, good_wire, TCJ_PKT_BYTES);
    bad_wire[29] ^= 0xFFu; /* corrupt CRC */

#if TCJ_HAVE_POSIX_UDP
    /* Real OS UDP :9042 loopback socket test on Linux / QEMU AArch64 / macOS! */
    g_stub_use_real_udp = 1;
    struct tcj_worker_io io_probe;
    memset(&io_probe, 0, sizeof(io_probe));
    io_probe.udp_fd = -1;
    io_probe.udp_tx_fd = -1;
    int bound_ok = tcj_host_udp_open(&g_tcj_host_data, &io_probe);
    CHECK(bound_ok == 1, "Live POSIX UDP :9042 bind succeeded");
    if (bound_ok) {
        int tx = socket(AF_INET, SOCK_DGRAM, 0);
        CHECK(tx >= 0, "Create TX loopback UDP socket");
        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family      = AF_INET;
        dst.sin_port        = htons(TCJ_UDP_PORT);
        dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        /* Send 1 valid packet, 1 duplicate replay, and 1 corrupted CRC over REAL UDP :9042! */
        ssize_t s1 = sendto(tx, good_wire, TCJ_PKT_BYTES, 0, (struct sockaddr *)&dst, sizeof(dst));
        ssize_t s2 = sendto(tx, good_wire, TCJ_PKT_BYTES, 0, (struct sockaddr *)&dst, sizeof(dst));
        ssize_t s3 = sendto(tx, bad_wire,  TCJ_PKT_BYTES, 0, (struct sockaddr *)&dst, sizeof(dst));
        CHECK(s1 == TCJ_PKT_BYTES && s2 == TCJ_PKT_BYTES && s3 == TCJ_PKT_BYTES,
              "Sent 3 live datagrams to 127.0.0.1:9042");

        /* Give kernel loopback 1 ms to deliver, then drain with worker codec & security gates */
        usleep(1000);
        struct tcj_replay_state rp;
        memset(&rp, 0, sizeof(rp));
        u32 ok_cnt = 0u, rej_cnt = 0u;
        for (u32 i = 0u; i < 4u; i++) {
            u8 rx[64];
            u32 src_ip = 0u;
            int n = tcj_host_udp_recv_nonblock(&io_probe, rx, sizeof(rx), &src_ip);
            if (n <= 0) break;
            CHECK(tcj_is_lan_ipv4_be32(src_ip) == 1u, "Loopback src_ip accepted as LAN");
            struct tcj_beacon_pkt dec_p;
            u32 perr = tcj_pkt_decode(rx, (u32)n, &dec_p, &rp);
            if (perr == TCJ_PKT_OK) {
                ok_cnt++;
                struct tcj_timecode tgt = dec_p.tc;
                (void)tcj_pkt_apply_latency_comp(&tgt, dec_p.subframe_us, dec_p.latency_comp_ms);
                CHECK(tcj_perform_jam(&g_tcj_host_data, &tgt, TCJ_SRC_UDP, 1u, 1u, TCJ_ROW_UDP_SYNC) == 1,
                      "Live UDP :9042 packet jammed camera TC");
            } else {
                rej_cnt++;
            }
        }
        close(tx);
        tcj_host_udp_close(&g_tcj_host_data, &io_probe);

        CHECK(ok_cnt == 1u && rej_cnt == 2u, "Live UDP :9042: 1 valid accepted, 1 replay + 1 bad-CRC rejected");
        CHECK(g_stub_last_jam_tc.hh == 18u && g_stub_last_jam_tc.mm == 45u &&
              g_stub_last_jam_tc.ss == 12u && g_stub_last_jam_tc.ff == 11u,
              "Live UDP :9042 latency-compensated jam == 18:45:12:11");
        CHECK(strstr(g_host_natv_bus.pills[0].text, "TC UDP * SYNCED") != NULL,
              "Live UDP :9042 published NATV pill 'TC UDP * SYNCED'");
        CHECK(g_tcj_host_data.udp_fd_open == 0u, "Live UDP :9042 closed cleanly");
    }
#else
    /* Windows host: drive Row 2 worker queue end-to-end (incl. public IP reject + good packet + replay) */
    g_stub_udp_q_wr = 3u;
    memcpy(g_stub_udp_q[0], good_wire, TCJ_PKT_BYTES);
    g_stub_udp_q_len[0] = TCJ_PKT_BYTES;
    g_stub_udp_q_ip[0]  = 0x08080808u; /* 8.8.8.8 public -> MUST BE REJECTED! */
    memcpy(g_stub_udp_q[1], good_wire, TCJ_PKT_BYTES);
    g_stub_udp_q_len[1] = TCJ_PKT_BYTES;
    g_stub_udp_q_ip[1]  = 0x0100007Fu; /* 127.0.0.1 loopback -> ACCEPTED! */
    memcpy(g_stub_udp_q[2], good_wire, TCJ_PKT_BYTES);
    g_stub_udp_q_len[2] = TCJ_PKT_BYTES;
    g_stub_udp_q_ip[2]  = 0x0100007Fu; /* Replay -> REJECTED! */

    g_stub_auto_stop_after_ticks = 4;
    (void)tcj_commit(TCJ_ALIASES[TCJ_ROW_UDP_SYNC]);
    (void)tcj_worker_main(NULL);

    CHECK(g_tcj_host_data.udp_rx_ok == 1u && g_tcj_host_data.udp_rx_rej == 2u,
          "Row 2 UDP: 1 LAN ok, 1 public IP + 1 replay rejected");
    CHECK(g_stub_last_jam_tc.hh == 18u && g_stub_last_jam_tc.mm == 45u &&
          g_stub_last_jam_tc.ss == 12u && g_stub_last_jam_tc.ff == 11u,
          "Row 2 UDP latency-compensated jam == 18:45:12:11");
    CHECK(g_tcj_host_data.udp_fd_open == 0u && g_tcj_host_data.mmap_live == 0u,
          "Row 2 UDP teardown closed socket & freed scratch");
#endif
}

static u32  g_mock_osal_buf[8];
static int  g_mock_osal_snd_fail = 0;
static int  g_mock_osal_alloc_cnt = 0;
static int  g_mock_osal_snd_cnt = 0;
static int  g_mock_osal_free_cnt = 0;
static u32  g_mock_osal_last_qid = 0u;
static u32  g_mock_osal_last_sz = 0u;
static u32  g_mock_osal_last_wait = 0u;

static int mock_osal_valloc(u32 qid, void **out_msg, u32 size, u32 wait) {
    g_mock_osal_alloc_cnt++;
    g_mock_osal_last_qid  = qid;
    g_mock_osal_last_sz   = size;
    g_mock_osal_last_wait = wait;
    *out_msg = (void *)g_mock_osal_buf;
    return 0;
}
static int mock_osal_snd(u32 qid, void *msg) {
    (void)qid; (void)msg;
    g_mock_osal_snd_cnt++;
    return g_mock_osal_snd_fail ? -1 : 0;
}
static int mock_osal_free(u32 qid, void *msg) {
    (void)qid; (void)msg;
    g_mock_osal_free_cnt++;
    return 0;
}

static void leader_edge_tick_cb(int tick) {
    if (tick == 2) g_stub_rec_status = 2u; /* Standby -> REC edge */
    if (tick == 6) g_stub_rec_status = 0u; /* REC -> Standby edge */
}

static void follower_q_push(const u8 *pkt, u32 len, u32 src_ip_be32) {
    u32 idx = g_stub_udp_q_wr & 15u;
    memcpy(g_stub_udp_q[idx], pkt, len);
    g_stub_udp_q_len[idx] = len;
    g_stub_udp_q_ip[idx]  = src_ip_be32;
    g_stub_udp_q_wr++;
}

static void test_wave54_multicam_sync_rec(void) {
    /* 1. Exact cross-language C <-> Python (tc_beacon_sender.py) wire & PIN tag vector! */
    struct tcj_beacon_pkt in, out;
    memset(&in, 0, sizeof(in));
    in.version         = TCJ_PKT_VERSION;
    in.flags           = TCJ_PKT_F_FREE_RUN | TCJ_PKT_F_FORCE_JAM | TCJ_PKT_F_TONE_BEEP;
    in.cmd             = TCJ_CMD_SYNC_REC_START;
    in.reserved        = TCJ_CMD_SYNC_REC_START;
    in.seq             = 100u;
    in.tc.hh           = 14u;
    in.tc.mm           = 22u;
    in.tc.ss           = 8u;
    in.tc.ff           = 11u;
    in.tc.fps_code     = TCJ_FPS_23976;
    in.tc.drop_frame   = 0u;
    in.tc.valid        = 1u;
    in.subframe_us     = 20000u;
    in.latency_comp_ms = 65u;
    in.sender_id       = 0x5443u;
    in.tx_epoch_s      = 1735215728u;

    u8 wire[TCJ_SYNC_PKT_BYTES];
    CHECK(tcj_sync_pkt_encode(wire, &in, 7201u) == TCJ_PKT_OK, "Wave54 sync REC encode ok");
    CHECK(tcj_rd_be32(wire + 28u) == 0xb1b2f5ddu, "Wave54 C pin_tag == Python 0xb1b2f5dd");
    CHECK(tcj_rd_be32(wire + 32u) == 0x05c475e4u, "Wave54 C CRC32 == Python 0x05c475e4");

    /* 2. Auth-before-replay anti-poisoning + tamper + seq==0 + wrong PIN + replay rejection */
    struct tcj_replay_state srp;
    memset(&srp, 0, sizeof(srp));

    /* Wrong PIN with huge seq=999999 MUST be rejected AND MUST NOT poison anti-replay! */
    struct tcj_beacon_pkt spoof = in;
    spoof.seq = 999999u;
    u8 spoof_wire[TCJ_SYNC_PKT_BYTES];
    CHECK(tcj_sync_pkt_encode(spoof_wire, &spoof, 9999u) == TCJ_PKT_OK, "Encode spoof PIN=9999");
    CHECK(tcj_pkt_decode_ex(spoof_wire, TCJ_SYNC_PKT_BYTES, &out, &srp, 7201u) == TCJ_PKT_ERR_AUTH,
          "Wrong PIN rejected with TCJ_PKT_ERR_AUTH");
    CHECK(srp.has_last == 0u, "Wrong PIN did NOT poison replay state");

    /* Tampered cmd with recomputed CRC MUST fail PIN auth */
    u8 tamper[TCJ_SYNC_PKT_BYTES];
    memcpy(tamper, wire, TCJ_SYNC_PKT_BYTES);
    tamper[7] = TCJ_CMD_SYNC_REC_STOP;
    tcj_wr_be32(tamper + 32u, tcj_crc32(tamper, 32u));
    CHECK(tcj_pkt_decode_ex(tamper, TCJ_SYNC_PKT_BYTES, &out, &srp, 7201u) == TCJ_PKT_ERR_AUTH,
          "Tampered cmd with valid CRC fails PIN tag");

    /* seq==0 rejected on encode */
    struct tcj_beacon_pkt zero_seq = in;
    zero_seq.seq = 0u;
    CHECK(tcj_sync_pkt_encode(tamper, &zero_seq, 7201u) == TCJ_PKT_ERR_REPLAY, "Sync REC seq==0 rejected");

    /* Valid packet passes after spoof rejection, then replay / older seq rejected */
    CHECK(tcj_pkt_decode_ex(wire, TCJ_SYNC_PKT_BYTES, &out, &srp, 7201u) == TCJ_PKT_OK,
          "Valid Sync REC accepted after spoof");
    CHECK(out.cmd == TCJ_CMD_SYNC_REC_START && out.pin_tag == 0xb1b2f5ddu && out.seq == 100u,
          "Decoded Sync REC fields match");
    CHECK(tcj_pkt_decode_ex(wire, TCJ_SYNC_PKT_BYTES, &out, &srp, 7201u) == TCJ_PKT_ERR_REPLAY,
          "Duplicate Sync REC seq rejected");

    /* Legacy 32-byte decoder rejects 36-byte Sync REC cleanly */
    CHECK(tcj_pkt_decode(wire, TCJ_SYNC_PKT_BYTES, &out, NULL) == TCJ_PKT_ERR_LEN,
          "Legacy 32 B decode rejects 36 B packet cleanly");

    /* 3. Row 6 Follower E2E: non-LAN rejected, bad PIN rejected, START jams+starts REC,
     *    duplicate START while REC is idempotent, STOP stops REC, extra STOP while Standby is idempotent! */
    host_reset_all();
    u8 p_start1[TCJ_SYNC_PKT_BYTES], p_start2[TCJ_SYNC_PKT_BYTES];
    u8 p_stop1[TCJ_SYNC_PKT_BYTES],  p_stop2[TCJ_SYNC_PKT_BYTES];
    in.cmd = TCJ_CMD_SYNC_REC_START; in.seq = 10u;
    CHECK(tcj_sync_pkt_encode(p_start1, &in, 7201u) == TCJ_PKT_OK, "Encode START seq=10");
    in.cmd = TCJ_CMD_SYNC_REC_START; in.seq = 11u;
    CHECK(tcj_sync_pkt_encode(p_start2, &in, 7201u) == TCJ_PKT_OK, "Encode START seq=11");
    in.cmd = TCJ_CMD_SYNC_REC_STOP;  in.seq = 12u;
    CHECK(tcj_sync_pkt_encode(p_stop1,  &in, 7201u) == TCJ_PKT_OK, "Encode STOP seq=12");
    in.cmd = TCJ_CMD_SYNC_REC_STOP;  in.seq = 13u;
    CHECK(tcj_sync_pkt_encode(p_stop2,  &in, 7201u) == TCJ_PKT_OK, "Encode STOP seq=13");

    /* Push 7 packets: public IP -> wrong PIN -> START(10) -> dup START(10) -> START(11 while REC) -> STOP(12) -> STOP(13 while Standby) */
    follower_q_push(p_start1,   TCJ_SYNC_PKT_BYTES, 0x08080808u); /* 8.8.8.8 -> REJECT */
    follower_q_push(spoof_wire, TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* 192.168.1.5 wrong PIN -> REJECT */
    follower_q_push(p_start1,   TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* 192.168.1.5 START -> JAM + REC ON */
    follower_q_push(p_start1,   TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* Replay seq=10 -> REJECT */
    follower_q_push(p_start2,   TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* Already REC -> IDEMPOTENT NO-OP */
    follower_q_push(p_stop1,    TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* Recording -> REC OFF */
    follower_q_push(p_stop2,    TCJ_SYNC_PKT_BYTES, 0x0501A8C0u); /* Already Standby -> IDEMPOTENT NO-OP */

    g_stub_auto_stop_after_ticks = 4;
    CHECK(tcj_set(TCJ_ROW_SYNC_FOLLOWER) == 1u && tcj_get() == TCJ_ROW_SYNC_FOLLOWER, "Stage Row 6 Follower");
    CHECK(tcj_commit(TCJ_ALIASES[TCJ_ROW_SYNC_FOLLOWER]) == 1u, "Commit Row 6 Follower");
    (void)tcj_worker_main(NULL);

    CHECK(g_stub_jam_calls == 1, "Follower jammed SMPTE TC exactly once on START");
    CHECK(g_stub_last_jam_tc.hh == 14u && g_stub_last_jam_tc.mm == 22u &&
          g_stub_last_jam_tc.ss == 8u && g_stub_last_jam_tc.ff == 13u,
          "Follower applied +2f latency comp (14:22:08:13)");
    CHECK(g_stub_rec_toggle_calls == 2, "Follower triggered exactly 1 START + 1 STOP (idempotent!)");
    CHECK(g_tcj_host_data.sync_rx_starts == 1u && g_tcj_host_data.sync_rx_stops == 1u,
          "Follower counters: 1 start, 1 stop");
    CHECK(g_tcj_host_data.sync_auth_rej == 3u && g_tcj_host_data.udp_rx_rej == 3u,
          "Follower rejected 1 non-LAN + 1 wrong PIN + 1 replay");
    CHECK(g_stub_rec_status == 0u && g_tcj_host_data.udp_fd_open == 0u && g_tcj_host_data.mmap_live == 0u,
          "Follower clean teardown");

    /* 4. Row 6 Follower refuses Movie REC toggle when camera is in Stills mode (menu/mode safety!) */
    host_reset_all();
    g_stub_sysmode = TCJ_SYSMODE_STILLS;
    follower_q_push(p_start1, TCJ_SYNC_PKT_BYTES, 0x0100007Fu);
    g_stub_auto_stop_after_ticks = 3;
    (void)tcj_commit(TCJ_ALIASES[TCJ_ROW_SYNC_FOLLOWER]);
    (void)tcj_worker_main(NULL);
    CHECK(g_stub_rec_toggle_calls == 0 && g_tcj_host_data.sync_rx_starts == 0u,
          "Follower refuses Movie REC trigger when not in Movie mode");

    /* 5. Row 7 Leader E2E: Standby -> REC broadcasts 3x authenticated START, REC -> Standby broadcasts 3x STOP! */
    host_reset_all();
    g_stub_live_cam_tc.hh = 11u; g_stub_live_cam_tc.mm = 22u; g_stub_live_cam_tc.ss = 33u; g_stub_live_cam_tc.ff = 4u;
    g_stub_live_cam_tc.fps_code = TCJ_FPS_23976; g_stub_live_cam_tc.valid = 1u;
    g_stub_on_tick_cb = leader_edge_tick_cb;
    g_stub_auto_stop_after_ticks = 12;
    CHECK(tcj_set(TCJ_ROW_SYNC_LEADER) == 1u && tcj_get() == TCJ_ROW_SYNC_LEADER, "Stage Row 7 Leader");
    CHECK(tcj_commit(TCJ_ALIASES[TCJ_ROW_SYNC_LEADER]) == 1u, "Commit Row 7 Leader");
    (void)tcj_worker_main(NULL);

    CHECK(g_tcj_host_data.sync_tx_starts == 1u && g_tcj_host_data.sync_tx_stops == 1u,
          "Leader broadcast 1 START burst + 1 STOP burst");
    CHECK(g_tcj_host_data.leader_seq == 2u && g_stub_tx_q_cnt == 6u,
          "Leader emitted 6 packets (3x START seq=1 + 3x STOP seq=2)");
    CHECK(g_stub_tx_q_ip[0] == 0xFFFFFFFFu && g_stub_tx_q_port[0] == TCJ_UDP_PORT,
          "Leader broadcast target 255.255.255.255:9042");

    /* Decode Leader's actual emitted TX packets with Follower's strict authenticated decoder! */
    struct tcj_replay_state l2f_rp;
    memset(&l2f_rp, 0, sizeof(l2f_rp));
    CHECK(tcj_pkt_decode_ex(g_stub_tx_q[0], g_stub_tx_q_len[0], &out, &l2f_rp, 7201u) == TCJ_PKT_OK &&
          out.cmd == TCJ_CMD_SYNC_REC_START && out.seq == 1u &&
          out.tc.hh == 11u && out.tc.mm == 22u && out.tc.ss == 33u && out.tc.ff == 4u,
          "Leader START pkt decodes & authenticates cleanly on Follower");
    CHECK(tcj_pkt_decode_ex(g_stub_tx_q[1], g_stub_tx_q_len[1], &out, &l2f_rp, 7201u) == TCJ_PKT_ERR_REPLAY,
          "Leader 2nd redundant burst packet de-duplicated by Follower replay gate");
    CHECK(tcj_pkt_decode_ex(g_stub_tx_q[3], g_stub_tx_q_len[3], &out, &l2f_rp, 7201u) == TCJ_PKT_OK &&
          out.cmd == TCJ_CMD_SYNC_REC_STOP && out.seq == 2u,
          "Leader STOP pkt decodes & authenticates cleanly on Follower");
    CHECK(g_tcj_host_data.udp_fd_open == 0u && g_tcj_host_data.mmap_live == 0u,
          "Leader clean teardown");

    /* 6. Real OSAL key pulse helper (4-arg ABI + free-on-send-error), ScreenManager SID & NATV PIN cycle */
    g_mock_osal_alloc_cnt = 0; g_mock_osal_snd_cnt = 0; g_mock_osal_free_cnt = 0;
    g_mock_osal_snd_fail  = 0;
    CHECK(tcj_osal_send_key_pulse(mock_osal_valloc, mock_osal_snd, mock_osal_free,
                                  TCJ_KEY_TACT_STARTSTOP, 1u) == 1 &&
          g_mock_osal_last_qid == TCJ_OSAL_KEY_MBX &&
          g_mock_osal_last_sz == TCJ_OSAL_KEY_MSG_SIZE &&
          g_mock_osal_last_wait == TCJ_OSAL_KEY_WAIT &&
          g_mock_osal_buf[0] == TCJ_KEY_TACT_STARTSTOP && g_mock_osal_buf[2] == 1u &&
          g_mock_osal_free_cnt == 0,
          "OSAL key pulse 4-arg ABI press verified");
    g_mock_osal_snd_fail = 1;
    CHECK(tcj_osal_send_key_pulse(mock_osal_valloc, mock_osal_snd, mock_osal_free,
                                  TCJ_KEY_TACT_STARTSTOP, 0u) == 0 &&
          g_mock_osal_free_cnt == 1,
          "OSAL key pulse frees msg cleanly on send failure");
    {
        u64 view9[9] = { 1ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL };
        u64 ctrl3[3] = { 1ULL, 0ULL, 0ULL };
        u32 sid3[3]  = { 4u, 0u, 0u };
        CHECK(tcj_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 4u &&
              tcj_is_shooting_sid(4u) == 1 && tcj_is_shooting_sid(0x4B7u) == 0,
              "ScreenManager top SID shooting guard verified");
    }
    host_reset_all();
    g_tcj_host_data.active_mode = TCJ_ROW_SYNC_FOLLOWER;
    g_tcj_host_data.sync_pin = 7201u;
    g_tcj_host_data.sync_pin_idx = 0u;
    g_host_natv_bus.magic = NATV_MAGIC;
    g_host_natv_bus.card.src_id = NATV_SRC_TC_JAM;
    g_host_natv_bus.card.seq = 1u;
    g_host_natv_bus.action_src = NATV_SRC_TC_JAM;
    g_host_natv_bus.action_key = NATV_KEY_RIGHT;
    g_host_natv_bus.action_seq = 1u;
    tcj_poll_natv_keys(&g_tcj_host_data);
    CHECK(g_tcj_host_data.sync_pin == 7202u && g_tcj_host_data.sync_pin_idx == 1u,
          "NATV [RIGHT] cycles Sync REC studio PIN 7201 -> 7202");

#if TCJ_HAVE_POSIX_UDP
    /* 7. Real POSIX UDP :9042 loopback test for 36-byte authenticated Leader -> Follower! */
    host_reset_all();
    g_stub_use_real_udp = 1;
    struct tcj_worker_io rx_io, tx_io;
    memset(&rx_io, 0, sizeof(rx_io)); rx_io.udp_fd = -1; rx_io.udp_tx_fd = -1;
    memset(&tx_io, 0, sizeof(tx_io)); tx_io.udp_fd = -1; tx_io.udp_tx_fd = -1;
    CHECK(tcj_host_udp_open(&g_tcj_host_data, &rx_io) == 1, "Live POSIX Sync REC RX bind :9042");
    CHECK(tcj_host_udp_open_tx_bcast(&g_tcj_host_data, &tx_io) == 1, "Live POSIX Sync REC TX open");
    CHECK(tcj_host_udp_sendto(&tx_io, p_start1, TCJ_SYNC_PKT_BYTES, htonl(INADDR_LOOPBACK), TCJ_UDP_PORT) == 1,
          "Live POSIX sendto 36 B SYNC_REC_START to 127.0.0.1:9042");
    usleep(1000);
    u8 rxbuf[64];
    u32 sip = 0u;
    int rn = tcj_host_udp_recv_nonblock(&rx_io, rxbuf, sizeof(rxbuf), &sip);
    struct tcj_replay_state live_rp;
    memset(&live_rp, 0, sizeof(live_rp));
    CHECK(rn == TCJ_SYNC_PKT_BYTES && tcj_is_lan_ipv4_be32(sip) == 1u &&
          tcj_pkt_decode_ex(rxbuf, (u32)rn, &out, &live_rp, 7201u) == TCJ_PKT_OK &&
          out.cmd == TCJ_CMD_SYNC_REC_START && out.seq == 10u,
          "Live POSIX UDP :9042 36 B SYNC_REC_START loopback verified");
    tcj_host_udp_tx_close(&g_tcj_host_data, &tx_io);
    tcj_host_udp_close(&g_tcj_host_data, &rx_io);
    CHECK(g_tcj_host_data.udp_fd_open == 0u, "Live POSIX Sync REC RX/TX closed cleanly");
#endif
}

int main(void) {
    test_ltc_all_6_fps();
    test_ltc_impairments_and_false_triggers();
    test_tcj1_udp_codec_and_security();
    test_tod_and_drift_math();
    test_block_e2e_ltc_recguard_tod_mon_putback();
    test_live_udp_9042_loopback();
    test_wave54_multicam_sync_rec();

#if defined(__aarch64__)
    printf("TARGET=AArch64 tc_jamsync_v1 tests: %d passed, %d failed\n", g_pass, g_fail);
#else
    printf("TARGET=HOST tc_jamsync_v1 tests: %d passed, %d failed\n", g_pass, g_fail);
#endif
    return (g_fail == 0) ? 0 : 1;
}
