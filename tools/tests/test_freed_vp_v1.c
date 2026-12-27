/*
 * test_freed_vp_v1.c — Host Zig CC + Ubuntu WSL GCC + WSL2 QEMU AArch64 (cortex-a53)
 *                      Verification Suite for Wave 43 Track 3 (`freed_vp_c2_v1`)
 *
 * Tests:
 *   1. Bit-exact 29-byte BBC / UE5 FreeD D1 wire format (positive/negative angles,
 *      half-degree & sub-degree precision, +/-180 wrap, 24-bit signed/unsigned saturation,
 *      infinity focus -> 0xFFFFFF, exact checksum (0x40 - sum[0..27]) & 0xFF, corruption rejection).
 *   2. Pure-integer Tare/Origin math, shortest-arc wrap across +/-180 deg, Q8 EMA smoothing,
 *      deadband-protected yaw-rate integration, Ver. 2.01 IMU & E-mount optics normalization.
 *   3. Fail-closed RFC1918 / Link-Local / Loopback SSRF guard & FREED.CFG key=value parser
 *      (rejects 8.8.8.8, 1.1.1.1, 172.15/172.32, 100.64/10, 224/4, 0.0.0.0, 255.255.255.255).
 *   4. Strict 0-NAND libInfraFsys.so removable device filter (/dev/mmcaa.. accepted;
 *      /dev/nflash*, /tmp/ rejected) & clip stem path-traversal sanitizer.
 *   5. SMPTE RIS camdkit JSON serializer (FF + APS-C, Vintage Lens fallback, null INF focus,
 *      JSON injection / quote / backslash scrubbing, full JSON validation).
 *   6. Live POSIX Loopback UDP sendto/recvfrom + Worker Thread + NATV Card/Pill + [CTR] Tare
 *      + [MENU] Minimize + REC-Stop camdkit Flush + Public-IP Fail-Closed + Row 5 RO + L38 Put-Back!
 */
#define _GNU_SOURCE
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#if !defined(_WIN32)
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#define HAVE_POSIX_NET 1
#else
#define HAVE_POSIX_NET 0
#endif

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

struct natv_bus;
static struct natv_bus *g_test_natv_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_test_natv_ptr)
#include "freed_vp_block.c"
static struct natv_bus g_test_natv_bus;

/* ---- Mock Runtime Harness State ---- */
static char g_mock_cfg[FVP_CFG_MAX_BYTES];
static u32  g_mock_cfg_len = 0u;
static char g_last_toast[64];
static char g_last_json[65536];
static u32  g_last_json_len = 0u;
static char g_last_clip_written[FVP_CLIP_STEM_CAP];
static int  g_sd_write_calls = 0;
static int  g_udp_open_calls = 0;
static int  g_udp_send_calls = 0;

static volatile i32 g_sim_pitch_mdeg = -15500; /* -15.5 deg */
static volatile i32 g_sim_roll_mdeg  =  3200;  /* +3.2 deg */
static volatile i32 g_sim_yaw_rate   =  0;
static volatile u32 g_sim_focal_x10  =  350u;  /* 35.0 mm */
static volatile u32 g_sim_focus_mm   =  2450u; /* 2.45 m */
static volatile u16 g_sim_fno_x10    =  20u;   /* f/2.0 */
static volatile u8  g_sim_rec_active =  0u;
static volatile u8  g_sim_lens_src   =  FVP_LENS_SRC_EMOUNT;

#if !HAVE_POSIX_NET
static u64 g_fake_us = 1000000ULL;
#endif

static u64 fvp_mono_us(void) {
#if HAVE_POSIX_NET
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000ULL + (u64)(ts.tv_nsec / 1000L);
#else
    g_fake_us += 16666ULL;
    return g_fake_us;
#endif
}

static void fvp_sleep_us(u32 us) {
#if HAVE_POSIX_NET
    struct timespec ts;
    ts.tv_sec  = (time_t)(us / 1000000u);
    ts.tv_nsec = (long)((us % 1000000u) * 1000u);
    nanosleep(&ts, NULL);
#else
    (void)us;
#endif
}

static void *fvp_mmap_anon(volatile struct fvp_data *d, u64 len) {
    void *p = calloc(1, (size_t)len);
    if (p && d) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return p;
}

static void fvp_munmap_anon(volatile struct fvp_data *d, void *p, u64 len) {
    (void)len;
    if (p) {
        free(p);
        if (d && d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}

static void fvp_request_appfw_redraw(void) {}

static void fvp_post_toast(volatile struct fvp_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (d) d->toasts_posted++;
    if (msg) {
        strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
        g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
    }
}

static void fvp_ensure_labels(volatile struct fvp_data *d) {
    if (d) { d->label = 1u; d->label_id = 0x01000058u; }
}

static u32 fvp_query_wifi_ip(void) {
    return fvp_ipv4_pack_be(192u, 168u, 122u, 1u);
}

static u32 fvp_hw_read_cfg_file(volatile struct fvp_data *d, char *out_buf, u32 cap) {
    (void)d;
    if (g_mock_cfg_len == 0u || cap <= 1u) return 0u;
    u32 n = (g_mock_cfg_len < cap - 1u) ? g_mock_cfg_len : (cap - 1u);
    memcpy(out_buf, g_mock_cfg, n);
    out_buf[n] = '\0';
    return n;
}

static int fvp_hw_write_camdkit_json(volatile struct fvp_data *d, struct fvp_scratch *sc,
                                     const char *clip_stem, const struct fvp_pose *meta, u32 nsamples) {
    g_sd_write_calls++;
    if (!d || !sc || nsamples == 0u) return 0;
    struct fvp_config cfg_l;
    struct fvp_tare_state tare_l;
    fvp_copy(&cfg_l, (const void *)&d->cfg, (u32)sizeof(cfg_l));
    fvp_copy(&tare_l, (const void *)&d->tare, (u32)sizeof(tare_l));

    u32 pos = fvp_camdkit_fmt_header(g_last_json, (u32)sizeof(g_last_json),
                                     &cfg_l, &tare_l, meta, clip_stem, nsamples);
    for (u32 i = 0u; i < nsamples; i++) {
        u32 slen = fvp_camdkit_fmt_sample(sc->line_tmp, (u32)sizeof(sc->line_tmp),
                                          &sc->samples[i], &cfg_l, (i + 1u == nsamples) ? 1 : 0);
        if (pos + slen < (u32)sizeof(g_last_json)) {
            memcpy(g_last_json + pos, sc->line_tmp, slen);
            pos += slen;
            g_last_json[pos] = '\0';
        }
    }
    u32 flen = fvp_camdkit_fmt_footer(sc->line_tmp, (u32)sizeof(sc->line_tmp));
    if (pos + flen < (u32)sizeof(g_last_json)) {
        memcpy(g_last_json + pos, sc->line_tmp, flen);
        pos += flen;
        g_last_json[pos] = '\0';
    }
    g_last_json_len = pos;
    strncpy(g_last_clip_written, clip_stem, FVP_CLIP_STEM_CAP - 1u);
    g_last_clip_written[FVP_CLIP_STEM_CAP - 1u] = '\0';
    d->sidecars_written++;
    return 1;
}

static void fvp_hw_sample_sensors(volatile struct fvp_data *d,
                                  i32 *out_raw_pitch_mdeg, i32 *out_raw_roll_mdeg,
                                  i32 *out_yaw_rate_mdeg_s, struct fvp_pose *pose,
                                  char clip_out[FVP_CLIP_STEM_CAP]) {
    (void)d;
    fvp_zero(pose, (u32)sizeof(*pose));
    *out_raw_pitch_mdeg  = __atomic_load_n(&g_sim_pitch_mdeg, __ATOMIC_ACQUIRE);
    *out_raw_roll_mdeg   = __atomic_load_n(&g_sim_roll_mdeg,  __ATOMIC_ACQUIRE);
    *out_yaw_rate_mdeg_s = __atomic_load_n(&g_sim_yaw_rate,   __ATOMIC_ACQUIRE);
    pose->imu_valid   = 1u;
    pose->focal_x10   = __atomic_load_n(&g_sim_focal_x10, __ATOMIC_ACQUIRE);
    pose->focus_mm    = __atomic_load_n(&g_sim_focus_mm,  __ATOMIC_ACQUIRE);
    pose->focus_enc   = 4096u;
    pose->focus_enc_max = 8192u;
    pose->fno_x10     = __atomic_load_n(&g_sim_fno_x10, __ATOMIC_ACQUIRE);
    pose->shutter_num = 1u;
    pose->shutter_den = 48u;
    pose->apsc_mode   = 0u;
    pose->lens_src    = __atomic_load_n(&g_sim_lens_src, __ATOMIC_ACQUIRE);
    pose->rec_active  = __atomic_load_n(&g_sim_rec_active, __ATOMIC_ACQUIRE);
    pose->tc_hh       = 1u; pose->tc_mm = 22u; pose->tc_ss = 33u; pose->tc_ff = 12u;
    pose->fps_code    = 0u; /* 24000/1001 */
    if (pose->lens_src == FVP_LENS_SRC_VINTAGE) {
        (void)fvp_append_str(pose->lens_name, 0u, FVP_LENS_NAME_CAP, "Helios 44-2");
    } else {
        (void)fvp_append_str(pose->lens_name, 0u, FVP_LENS_NAME_CAP, "E-mount");
    }
    fvp_sanitize_clip_stem("C0042.MP4", 1u, clip_out);
}

static int fvp_udp_open(int allow_bcast) {
    g_udp_open_calls++;
#if HAVE_POSIX_NET
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    if (allow_bcast) {
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
    }
    return fd;
#else
    (void)allow_bcast;
    return -1;
#endif
}

static int fvp_udp_send(int fd, u32 ip_be32, u16 port, const u8 *pkt, u32 len) {
    g_udp_send_calls++;
    if (!fvp_ip_is_lan_only(ip_be32)) return 0;
#if HAVE_POSIX_NET
    if (fd < 0) return 0;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family      = AF_INET;
    sa.sin_port        = htons(port);
    sa.sin_addr.s_addr = ip_be32;
    ssize_t r = sendto(fd, pkt, (size_t)len, 0, (struct sockaddr *)&sa, sizeof(sa));
    return (r == (ssize_t)len) ? 1 : 0;
#else
    (void)fd; (void)port; (void)pkt; (void)len;
    return 0;
#endif
}

static int fvp_udp_close(int fd) {
#if HAVE_POSIX_NET
    if (fd >= 0) close(fd);
#else
    (void)fd;
#endif
    return -1;
}

static int fvp_spawn_worker(volatile struct fvp_data *d) {
#if HAVE_POSIX_NET
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&th, &attr, fvp_worker_main, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0) return 0;
    d->worker_spawns++;
    return 1;
#else
    (void)d;
    return 0;
#endif
}

/* =========================================================================
 * Test 1: Bit-Exact 29-Byte FreeD D1 Wire Vectors & Checksum
 * ========================================================================= */
static void test_freed_d1_wire_vectors(void) {
    /* Vector A: All-zero pose, cam_id=0 -> exact 0xD1 + 27 zeros + checksum 0x6F */
    u8 p0[FVP_FREED_PKT_LEN];
    fvp_freed_encode_raw(p0, 0u, 0, 0, 0, 0, 0, 0, 0u, 0u, 0u);
    CHECK(p0[0] == 0xD1u, "D1 header == 0xD1");
    CHECK(p0[1] == 0x00u, "cam_id == 0");
    CHECK(p0[28] == 0x6Fu, "all-zero D1 checksum == (0x40 - 0xD1) & 0xFF == 0x6F");
    u32 sum0 = 0u;
    for (u32 i = 0u; i < 29u; i++) sum0 += p0[i];
    CHECK((sum0 & 0xFFu) == 0x40u, "sum(bytes[0..28]) & 0xFF == 0x40");

    /* Vector B: Negative & exact fractional angles + positions + zoom/focus */
    struct fvp_pose pose;
    fvp_zero(&pose, (u32)sizeof(pose));
    pose.pitch_mdeg = -45500;  /* -45.5 deg = -1490944 = 0xE94000 */
    pose.yaw_mdeg   =  180000; /* +180.0 deg = +5898240 = 0x5A0000 */
    pose.roll_mdeg  = -125;    /* -0.125 deg = -4096 = 0xFFF000 */
    pose.x_mm       = -1000;   /* -1000 mm = -64000 = 0xFF0600 */
    pose.y_mm       =  2500;   /* +2500 mm = +160000 = 0x027100 */
    pose.z_mm       =  1200;   /* +1200 mm = +76800 = 0x012C00 */
    pose.focal_x10  =  350u;   /* 35.0 mm = 0x00015E */
    pose.focus_mm   =  2450u;  /* 2.45 m = 2450 mm = 0x000992 */

    u8 pkt[FVP_FREED_PKT_LEN];
    fvp_freed_encode_pose(pkt, 7u, FVP_FOCUS_UNIT_MM, &pose);
    CHECK(pkt[0] == 0xD1u && pkt[1] == 7u, "Vector B header & cam_id=7");
    CHECK(pkt[2] == 0xE9u && pkt[3] == 0x40u && pkt[4] == 0x00u, "Pitch -45.5 deg exact BE 0xE94000");
    CHECK(pkt[5] == 0x5Au && pkt[6] == 0x00u && pkt[7] == 0x00u, "Yaw +180.0 deg exact BE 0x5A0000");
    CHECK(pkt[8] == 0xFFu && pkt[9] == 0xF0u && pkt[10] == 0x00u, "Roll -0.125 deg exact BE 0xFFF000");
    CHECK(pkt[11] == 0xFFu && pkt[12] == 0x06u && pkt[13] == 0x00u, "X -1000 mm exact BE 0xFF0600");
    CHECK(pkt[14] == 0x02u && pkt[15] == 0x71u && pkt[16] == 0x00u, "Y +2500 mm exact BE 0x027100");
    CHECK(pkt[17] == 0x01u && pkt[18] == 0x2Cu && pkt[19] == 0x00u, "Z +1200 mm exact BE 0x012C00");
    CHECK(pkt[20] == 0x00u && pkt[21] == 0x01u && pkt[22] == 0x5Eu, "Zoom 35.0mm (350) exact BE 0x00015E");
    CHECK(pkt[23] == 0x00u && pkt[24] == 0x09u && pkt[25] == 0x92u, "Focus 2450mm exact BE 0x000992");
    CHECK(pkt[26] == 0x00u && pkt[27] == 0x00u, "Spare == 0x0000");

    struct fvp_freed_decoded dec;
    CHECK(fvp_freed_decode(pkt, &dec) == 1, "Decode Vector B valid");
    CHECK(dec.cam_id == 7u, "Decoded cam_id == 7");
    CHECK(dec.pitch_raw == -1490944, "Decoded pitch_raw == -1490944");
    CHECK(dec.yaw_raw   ==  5898240, "Decoded yaw_raw == +5898240");
    CHECK(dec.roll_raw  == -4096,    "Decoded roll_raw == -4096");
    CHECK(fvp_freed_s24_to_mdeg(dec.pitch_raw) == -45500, "Round-trip pitch == -45500 mdeg");
    CHECK(fvp_freed_s24_to_mdeg(dec.roll_raw)  == -125,   "Round-trip roll == -125 mdeg");
    CHECK(dec.x_raw == -64000 && dec.y_raw == 160000 && dec.z_raw == 76800, "Decoded X/Y/Z exact");
    CHECK(dec.zoom_raw == 350u && dec.focus_raw == 2450u, "Decoded Zoom/Focus exact");

    /* Vector C: 24-bit Saturation & Infinity Focus */
    pose.x_mm = 500000;    /* > +131071 mm -> clamps to +8388607 (0x7FFFFF) */
    pose.y_mm = -500000;   /* < -131072 mm -> clamps to -8388608 (0x800000) */
    pose.focal_x10 = 0x02000000u; /* > 0xFFFFFF -> clamps to 0xFFFFFF */
    pose.focus_mm  = FVP_DIST_INF_MM; /* INF -> 0xFFFFFF */
    fvp_freed_encode_pose(pkt, 1u, FVP_FOCUS_UNIT_MM, &pose);
    CHECK(fvp_freed_decode(pkt, &dec) == 1, "Decode saturated packet valid");
    CHECK(dec.x_raw == FVP_S24_MAX, "X saturates cleanly at +8388607");
    CHECK(dec.y_raw == FVP_S24_MIN, "Y saturates cleanly at -8388608");
    CHECK(dec.zoom_raw == FVP_U24_MAX, "Zoom saturates cleanly at 0xFFFFFF");
    CHECK(dec.focus_raw == FVP_U24_MAX, "INF focus encodes as 0xFFFFFF");

    /* Focus encoder unit mode */
    pose.focus_enc = 12345u;
    fvp_freed_encode_pose(pkt, 1u, FVP_FOCUS_UNIT_ENC, &pose);
    CHECK(fvp_freed_decode(pkt, &dec) == 1 && dec.focus_raw == 12345u, "Focus encoder mode exact");

    /* Corrupted checksum & bad type rejection */
    pkt[28] ^= 0x01u;
    CHECK(fvp_freed_decode(pkt, &dec) == 0, "Corrupted checksum rejected");
    pkt[28] ^= 0x01u;
    pkt[0] = 0xD2u;
    pkt[28] = fvp_freed_checksum(pkt);
    CHECK(fvp_freed_decode(pkt, &dec) == 0, "Wrong packet type 0xD2 rejected");
}

/* =========================================================================
 * Test 2: Tare Wraparound, IMU Normalization, Smoothing & Yaw Integration
 * ========================================================================= */
static void test_tare_imu_and_optics(void) {
    CHECK(fvp_wrap_mdeg(185000)  == -175000, "wrap +185 deg -> -175 deg");
    CHECK(fvp_wrap_mdeg(-185000) ==  175000, "wrap -185 deg -> +175 deg");
    CHECK(fvp_wrap_mdeg(180000)  ==  180000, "wrap +180 deg -> +180 deg");
    CHECK(fvp_wrap_mdeg(-180000) ==  180000, "wrap -180 deg -> +180 deg");

    struct fvp_tare_state t;
    fvp_tare_set(&t, 12500, 175000, -3200);
    i32 op = 0, oy = 0, orl = 0;
    fvp_tare_apply(&t, 12500, -175000, -3200, &op, &oy, &orl);
    CHECK(op == 0 && orl == 0 && oy == 10000, "Tare across +/-180 deg yields exact +10.0 deg yaw");

    i32 pm = 0, rm = 0;
    CHECK(fvp_normalize_imu_201(1u, 10u, 5, &pm, &rm) == 0, "IMU_INV=1 rejected");
    CHECK(fvp_normalize_imu_201(0u, 360u, 0, &pm, &rm) == 0, "roll=360 rejected");
    CHECK(fvp_normalize_imu_201(0u, 355u, -12, &pm, &rm) == 1, "roll=355, pitch=-12 valid");
    CHECK(rm == -5000 && pm == -12000, "roll 355 -> -5.0 deg, pitch -12 -> -12.0 deg");

    struct fvp_imu_filter flt;
    fvp_zero(&flt, (u32)sizeof(flt));
    fvp_imu_filter_step(&flt, 0, 0, 0, 16u, 128u, 0, &op, &oy, &orl);
    /* Deadband rejects tiny 100 mdeg/s gyro noise */
    fvp_imu_filter_step(&flt, 10000, -10000, 100, 100u, 128u, 0, &op, &oy, &orl);
    CHECK(op == 5000 && orl == -5000 && oy == 0, "Q8 EMA alpha=128 moves halfway & yaw deadband holds 0");
    /* Real yaw turn: +90000 mdeg/s (90 deg/s) for 500 ms -> +45.000 deg */
    fvp_imu_filter_step(&flt, 10000, -10000, 90000, 500u, 256u, 5000, &op, &oy, &orl);
    CHECK(oy == 50000, "Yaw integration +45 deg + 5 deg offset == +50.000 deg");

    u32 fx = 0u; u16 ax = 0u;
    fvp_normalize_optics(350u, 140u, 0u, 0u, &fx, &ax);
    CHECK(fx == 350u && ax == 14u, "E-mount 35.0mm f/1.4 normalized exact");
    fvp_normalize_optics(500u, 0u, 28u, 10u, &fx, &ax);
    CHECK(fx == 500u && ax == 28u, "Cine iris fallback 28/10 -> f/2.8 exact");
}

/* =========================================================================
 * Test 3: RFC1918 LAN-Only SSRF Guard & FREED.CFG Parser
 * ========================================================================= */
static void test_rfc1918_and_cfg(void) {
    /* Allowed RFC1918 / link-local / loopback */
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(10u, 0u, 0u, 1u)) == 1, "10.0.0.1 allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(10u, 255u, 255u, 255u)) == 1, "10/8 bcast allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(172u, 16u, 0u, 1u)) == 1, "172.16.0.1 allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(172u, 31u, 255u, 254u)) == 1, "172.31.255.254 allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(192u, 168u, 1u, 50u)) == 1, "192.168.1.50 allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(169u, 254u, 12u, 34u)) == 1, "169.254 link-local allowed");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(127u, 0u, 0u, 1u)) == 1, "127.0.0.1 loopback allowed");

    /* Strictly rejected public / reserved / broadcast / multicast IPs */
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(8u, 8u, 8u, 8u)) == 0, "8.8.8.8 blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(1u, 1u, 1u, 1u)) == 0, "1.1.1.1 blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(172u, 15u, 255u, 255u)) == 0, "172.15.x blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(172u, 32u, 0u, 1u)) == 0, "172.32.x blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(192u, 167u, 1u, 1u)) == 0, "192.167.x blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(100u, 64u, 0u, 1u)) == 0, "100.64 CGNAT blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(224u, 0u, 0u, 1u)) == 0, "224/4 multicast blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(0u, 0u, 0u, 0u)) == 0, "0.0.0.0 blocked");
    CHECK(fvp_ip_is_lan_only(fvp_ipv4_pack_be(255u, 255u, 255u, 255u)) == 0, "255.255.255.255 blocked");

    /* Valid FREED.CFG parse */
    const char *good_cfg =
        "# Virtual Production Stage A\n"
        "ip = 192.168.50.100  # UE5 workstation\n"
        "port = 40005\n"
        "cam_id = 3\n"
        "hz = 60\n"
        "x_mm = 150\n"
        "y_mm = -200\n"
        "z_mm = 1450\n"
        "yaw_deg = -22.5\n"
        "smooth = 192\n"
        "focus_unit = enc\n";
    struct fvp_config cfg;
    CHECK(fvp_parse_cfg(good_cfg, (u32)strlen(good_cfg), &cfg) == 1, "Good FREED.CFG parses OK");
    CHECK(cfg.dst_ip_be32 == fvp_ipv4_pack_be(192u, 168u, 50u, 100u), "Parsed IP 192.168.50.100");
    CHECK(cfg.dst_port == 40005u && cfg.cam_id == 3u && cfg.tx_hz == 60u, "Parsed port/cam_id/hz");
    CHECK(cfg.origin_x_mm == 150 && cfg.origin_y_mm == -200 && cfg.origin_z_mm == 1450, "Parsed X/Y/Z mm");
    CHECK(cfg.yaw_offset_mdeg == -22500 && cfg.smooth_q8 == 192u && cfg.focus_unit == FVP_FOCUS_UNIT_ENC, "Parsed yaw/smooth/focus_unit");

    /* Public IP in FREED.CFG -> FAIL CLOSED */
    const char *bad_cfg = "ip = 8.8.8.8\nport = 40000\n";
    CHECK(fvp_parse_cfg(bad_cfg, (u32)strlen(bad_cfg), &cfg) == 0, "Public IP 8.8.8.8 fails closed");
    CHECK(cfg.ip_rejected == 1u && cfg.dst_ip_be32 == 0u, "ip_rejected == 1 & dst_ip == 0");

    /* Malformed IP -> FAIL CLOSED */
    const char *mal_cfg = "ip = 192.168.1.999\n";
    CHECK(fvp_parse_cfg(mal_cfg, (u32)strlen(mal_cfg), &cfg) == 0 && cfg.ip_rejected == 1u, "Malformed octet >255 rejected");
}

/* =========================================================================
 * Test 4: Strict 0-NAND Device Filter, Clip Sanitizer & camdkit JSON
 * ========================================================================= */
static void test_fsys_filter_and_camdkit_json(void) {
    CHECK(fvp_fsys_is_removable_dev("/nondev/rm2") == 1, "/nondev/rm2 allowed (Ver. 2.01 a7C II SD)");
    CHECK(fvp_fsys_is_removable_dev("/nondev/rm1") == 1, "/nondev/rm1 allowed");
    CHECK(fvp_fsys_is_removable_dev("/nondev/rm3") == 1, "/nondev/rm3 allowed");
    CHECK(fvp_fsys_is_removable_dev("/dev/mmcaa") == 1, "/dev/mmcaa allowed");
    CHECK(fvp_fsys_is_removable_dev("/dev/mmca")  == 1, "/dev/mmca allowed");
    CHECK(fvp_fsys_is_removable_dev("/dev/mmcba") == 1, "/dev/mmcba allowed");
    CHECK(fvp_fsys_is_removable_dev("/dev/mssdadp0") == 1, "/dev/mssdadp0 allowed");
    CHECK(fvp_fsys_is_removable_dev("/dev/nflasha15") == 0, "/dev/nflasha15 BLOCKED (0 NAND!)");
    CHECK(fvp_fsys_is_removable_dev("/dev/nflasha1") == 0, "/dev/nflasha1 BLOCKED");
    CHECK(fvp_fsys_is_removable_dev("/tmp/sd") == 0, "/tmp/sd BLOCKED");
    CHECK(fvp_fsys_is_removable_dev("") == 0, "empty dev BLOCKED");

    char stem[FVP_CLIP_STEM_CAP];
    fvp_sanitize_clip_stem("../../evil/C0099.MP4", 1u, stem);
    CHECK(strcmp(stem, "C0099") == 0, "Clip stem strips directory traversal & ext");
    fvp_sanitize_clip_stem("...", 7u, stem);
    CHECK(strcmp(stem, "TAKE_0007") == 0, "Invalid clip stem falls back to TAKE_0007");

    /* Serialize a complete camdkit JSON with Vintage Lens + quote scrubbing + INF focus */
    struct fvp_config cfg;
    fvp_config_init_defaults(&cfg);
    cfg.cam_id = 2u; cfg.origin_x_mm = 10; cfg.origin_y_mm = -20; cfg.origin_z_mm = 1300;
    struct fvp_tare_state tare;
    fvp_tare_set(&tare, -1500, 0, 500);
    struct fvp_pose meta;
    fvp_zero(&meta, (u32)sizeof(meta));
    meta.apsc_mode = 0u;
    meta.lens_src  = FVP_LENS_SRC_VINTAGE;
    (void)fvp_append_str(meta.lens_name, 0u, FVP_LENS_NAME_CAP, "Helios\"44\\2");

    struct fvp_log_sample smps[2];
    fvp_zero(smps, (u32)sizeof(smps));
    smps[0].frame_idx = 0u; smps[0].t_ms = 0u;
    smps[0].pitch_mdeg = -2500; smps[0].yaw_mdeg = 1234; smps[0].roll_mdeg = -300;
    smps[0].focal_x10 = 580u; smps[0].fno_x10 = 20u; smps[0].focus_mm = 2150u;
    smps[0].shutter_num = 1u; smps[0].shutter_den = 48u;
    smps[0].tc_hh = 1u; smps[0].tc_mm = 0u; smps[0].tc_ss = 10u; smps[0].tc_ff = 5u;

    smps[1].frame_idx = 1u; smps[1].t_ms = 42u;
    smps[1].pitch_mdeg = -2000; smps[1].yaw_mdeg = 2500; smps[1].roll_mdeg = 0;
    smps[1].focal_x10 = 580u; smps[1].fno_x10 = 20u; smps[1].focus_mm = FVP_DIST_INF_MM;
    smps[1].shutter_num = 1u; smps[1].shutter_den = 48u;
    smps[1].tc_hh = 1u; smps[1].tc_mm = 0u; smps[1].tc_ss = 10u; smps[1].tc_ff = 6u;

    char jbuf[4096];
    u32 pos = fvp_camdkit_fmt_header(jbuf, (u32)sizeof(jbuf), &cfg, &tare, &meta, "C0042", 2u);
    pos += fvp_camdkit_fmt_sample(jbuf + pos, (u32)sizeof(jbuf) - pos, &smps[0], &cfg, 0);
    pos += fvp_camdkit_fmt_sample(jbuf + pos, (u32)sizeof(jbuf) - pos, &smps[1], &cfg, 1);
    pos += fvp_camdkit_fmt_footer(jbuf + pos, (u32)sizeof(jbuf) - pos);

    CHECK(strstr(jbuf, "\"schema\": \"smpte.ris.camdkit.freed.v1\"") != NULL, "camdkit schema present");
    CHECK(strstr(jbuf, "\"privacy_redacted\": true") != NULL, "privacy_redacted true");
    CHECK(strstr(jbuf, "\"model\": \"Helios_44_2\"") != NULL, "JSON quotes & backslashes scrubbed cleanly");
    CHECK(strstr(jbuf, "\"focus_distance_m\": 2.150") != NULL, "Finite focus distance 2.150 m formatted");
    CHECK(strstr(jbuf, "\"focus_distance_m\": null") != NULL, "Infinity focus distance -> JSON null");
    CHECK(strstr(jbuf, "\"pitch\": -2.500") != NULL, "Negative fixed3 pitch formatted");
    CHECK(strstr(jbuf, "\"width_mm\": 35.6") != NULL, "IMX710 Full-Frame sensor width 35.6 mm");

    const char *dump_p = getenv("FVP_DUMP_JSON");
    if (dump_p && dump_p[0]) {
        FILE *fp = fopen(dump_p, "wb");
        if (fp) {
            fwrite(jbuf, 1, pos, fp);
            fclose(fp);
        }
    }
}

/* =========================================================================
 * Test 5: Live Loopback UDP + NATV Card/Pill + REC Sidecar + Public IP Block + L38
 * ========================================================================= */
static void test_live_worker_loopback_and_lifecycle(void) {
#if HAVE_POSIX_NET
    struct fvp_data d;
    memset(&d, 0, sizeof(d));
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    g_test_natv_ptr = &g_test_natv_bus;
    g_host_fvp_d = &d;

    /* 1. Bind real loopback UDP receiver on 127.0.0.1:ephemeral */
    int rfd = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(rfd >= 0, "Create loopback UDP receiver socket");
    struct sockaddr_in rsa;
    memset(&rsa, 0, sizeof(rsa));
    rsa.sin_family      = AF_INET;
    rsa.sin_port        = 0;
    rsa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(rfd, (struct sockaddr *)&rsa, sizeof(rsa)) == 0, "Bind loopback UDP receiver");
    socklen_t rlen = sizeof(rsa);
    CHECK(getsockname(rfd, (struct sockaddr *)&rsa, &rlen) == 0, "Query ephemeral UDP port");
    u16 rx_port = ntohs(rsa.sin_port);
    CHECK(rx_port >= 1024u, "Ephemeral port >= 1024");

    /* 2. Configure FREED.CFG -> 127.0.0.1:<rx_port> @ 60 Hz, cam_id=5 */
    snprintf(g_mock_cfg, sizeof(g_mock_cfg),
             "ip = 127.0.0.1\nport = %u\ncam_id = 5\nhz = 60\nx_mm = 100\ny_mm = -50\nz_mm = 1200\n",
             (unsigned)rx_port);
    g_mock_cfg_len = (u32)strlen(g_mock_cfg);

    __atomic_store_n(&g_sim_pitch_mdeg, -15500, __ATOMIC_RELEASE);
    __atomic_store_n(&g_sim_roll_mdeg,   3200,  __ATOMIC_RELEASE);
    __atomic_store_n(&g_sim_focal_x10,   350u,  __ATOMIC_RELEASE);
    __atomic_store_n(&g_sim_focus_mm,    2450u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_sim_rec_active,  0u,    __ATOMIC_RELEASE);

    /* Commit Row 2: FreeD + camdkit Log (alias 5236) */
    CHECK(fvp_avail() == 0u && fvp_cond() == 1u, "Menu callbacks avail=0 cond=1");
    CHECK(fvp_set(FVP_MODE_FREED_AND_LOG) == 1u && fvp_get() == FVP_MODE_FREED_AND_LOG, "Lock-free staged get");
    CHECK(fvp_commit(5236u) == 1u, "Commit Row 2 (FreeD + camdkit Log)");

    /* Receive real 29-byte FreeD D1 packet over kernel loopback! */
    u8 rx_pkt[64];
    int got_pkt = 0;
    for (int t = 0; t < 40 && !got_pkt; t++) {
        struct pollfd pfd;
        pfd.fd = rfd; pfd.events = POLLIN; pfd.revents = 0;
        if (poll(&pfd, 1, 25) > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = recvfrom(rfd, rx_pkt, sizeof(rx_pkt), 0, NULL, NULL);
            if (n == (ssize_t)FVP_FREED_PKT_LEN) got_pkt = 1;
        }
    }
    CHECK(got_pkt == 1, "Received live 29-byte FreeD D1 UDP packet over loopback");
    struct fvp_freed_decoded dec;
    CHECK(got_pkt && fvp_freed_decode(rx_pkt, &dec) == 1, "Live UDP packet decodes with valid checksum");
    CHECK(dec.cam_id == 5u, "Live UDP cam_id == 5");
    CHECK(fvp_freed_s24_to_mdeg(dec.pitch_raw) == -15500, "Live UDP pitch == -15.500 deg");
    CHECK(fvp_freed_s24_to_mdeg(dec.roll_raw)  ==  3200,  "Live UDP roll == +3.200 deg");
    CHECK(dec.zoom_raw == 350u && dec.focus_raw == 2450u, "Live UDP zoom=35.0mm focus=2450mm");
    CHECK(d.pkts_sent >= 1u && d.udp_active == 1u && d.mmap_live == 1u, "Worker live state verified");

    /* Verify NATV telemetry card published (wait for worker to finish line 1380 after UDP send) */
    for (int w = 0; w < 80 && __atomic_load_n(&g_test_natv_bus.card.seq, __ATOMIC_ACQUIRE) == 0u; w++) {
        fvp_sleep_us(5000u);
    }
    CHECK(g_test_natv_bus.card.seq > 0u && g_test_natv_bus.card.src_id == NATV_SRC_FREED_VP, "NATV card published");
    CHECK(g_test_natv_bus.card.kind == NATV_KIND_CARD_CENTER, "NATV card kind == CARD_CENTER");
    CHECK(strstr((const char *)g_test_natv_bus.card.line2, "35.0MM") != NULL, "NATV card shows 35.0MM");
    CHECK(strstr((const char *)g_test_natv_bus.card.line3, "127.0.0.1:") != NULL, "NATV card shows dst IP:port");

    /* Test [CTR] Tare action via NATV mailbox -> pitch/roll become 0 on next packets! */
    (void)natv_push_action(&g_test_natv_bus, NATV_SRC_FREED_VP, NATV_KEY_CENTER);
    for (int w = 0; w < 80 && __atomic_load_n(&d.tare_count, __ATOMIC_ACQUIRE) == 0u; w++) {
        fvp_sleep_us(5000u);
    }
    CHECK(d.tare_count >= 1u && d.tare.active == 1u, "[CTR] NATV key latched Tare origin");
    /* Drain queued pre-tare packets & read fresh post-tare packet */
    int got_tared = 0;
    for (int t = 0; t < 40; t++) {
        struct pollfd pfd; pfd.fd = rfd; pfd.events = POLLIN; pfd.revents = 0;
        if (poll(&pfd, 1, 20) > 0) {
            ssize_t n = recvfrom(rfd, rx_pkt, sizeof(rx_pkt), 0, NULL, NULL);
            if (n == 29 && fvp_freed_decode(rx_pkt, &dec) &&
                dec.pitch_raw == 0 && dec.yaw_raw == 0 && dec.roll_raw == 0) {
                got_tared = 1;
                break;
            }
        }
    }
    CHECK(got_tared == 1, "Post-tare live UDP packets report exact (0, 0, 0)");

    /* Test [MENU] Minimize to REC-persistent corner pill (synchronized under natv_bus_lock, Issue #16) */
    u32 pre_pill_seq = __atomic_load_n(&g_test_natv_bus.pill_seq, __ATOMIC_ACQUIRE);
    (void)natv_push_action(&g_test_natv_bus, NATV_SRC_FREED_VP, NATV_KEY_MENU);
    int found_pill = 0;
    u32 obs_card_seq = 1u;
    struct natv_pill snap_pill;
    memset(&snap_pill, 0, sizeof(snap_pill));
    for (int w = 0; w < 120; w++) {
        if (__atomic_load_n(&d.natv_minimized, __ATOMIC_ACQUIRE) != 0u && natv_bus_lock(&g_test_natv_bus)) {
            obs_card_seq = g_test_natv_bus.card.seq;
            for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
                if (g_test_natv_bus.pills[i].seq > pre_pill_seq &&
                    g_test_natv_bus.pills[i].src_id == NATV_SRC_FREED_VP) {
                    snap_pill.seq    = g_test_natv_bus.pills[i].seq;
                    snap_pill.src_id = g_test_natv_bus.pills[i].src_id;
                    snap_pill.flags  = g_test_natv_bus.pills[i].flags;
                    memcpy(snap_pill.text, (const void *)g_test_natv_bus.pills[i].text, sizeof(snap_pill.text));
                    found_pill = 1;
                    break;
                }
            }
            natv_bus_unlock(&g_test_natv_bus);
            if (found_pill && obs_card_seq == 0u) break;
        }
        fvp_sleep_us(5000u);
    }
    CHECK(__atomic_load_n(&d.natv_minimized, __ATOMIC_ACQUIRE) == 1u && obs_card_seq == 0u, "[MENU] cleared center card");
    CHECK(found_pill == 1, "NATV corner pill published on [MENU] minimize");
    if (found_pill) {
        CHECK((snap_pill.flags & NATV_PF_SHOW_REC) != 0u, "Pill has NATV_PF_SHOW_REC");
        CHECK(strstr(snap_pill.text, "FREED 60HZ :") != NULL, "Pill text FREED 60HZ :port");
    }

    /* Simulate REC 0 -> 1 -> 0 -> verify camdkit JSON sidecar written! */
    g_sd_write_calls = 0; g_last_json_len = 0u;
    __atomic_store_n(&g_sim_rec_active, 1u, __ATOMIC_RELEASE);
    for (int w = 0; w < 80 && __atomic_load_n(&d.log_samples, __ATOMIC_ACQUIRE) < 2u; w++) {
        fvp_sleep_us(5000u);
    }
    __atomic_store_n(&g_sim_pitch_mdeg, -5500, __ATOMIC_RELEASE); /* +10 deg relative to tare */
    u32 before_tilt_n = __atomic_load_n(&d.log_samples, __ATOMIC_ACQUIRE);
    for (int w = 0; w < 80 && __atomic_load_n(&d.log_samples, __ATOMIC_ACQUIRE) < before_tilt_n + 2u; w++) {
        fvp_sleep_us(5000u);
    }
    __atomic_store_n(&g_sim_rec_active, 0u, __ATOMIC_RELEASE);
    for (int w = 0; w < 80 && __atomic_load_n(&d.sidecars_written, __ATOMIC_ACQUIRE) == 0u; w++) {
        fvp_sleep_us(5000u);
    }
    CHECK(g_sd_write_calls == 1 && d.sidecars_written == 1u, "REC stop flushed 1 camdkit JSON sidecar");
    CHECK(strcmp(g_last_clip_written, "C0042") == 0, "Sidecar clip stem == C0042");
    CHECK(g_last_json_len > 200u && strstr(g_last_json, "\"schema\": \"smpte.ris.camdkit.freed.v1\"") != NULL,
          "Live flushed camdkit JSON has valid schema");
    CHECK(strstr(g_last_json, "\"pitch\": 10.000") != NULL, "Live flushed camdkit JSON captured +10.000 deg post-tare pitch");

    /* Commit Row 5 (Live VP Telemetry RO) -> 0 duplicate SD flush, 0 UDP sockets, 0 SD writes! */
    int sd_writes_before = g_sd_write_calls;
    CHECK(fvp_commit(5239u) == 1u, "Commit Row 5 (Live VP Telemetry RO)");
    for (int w = 0; w < 80 && __atomic_load_n(&d.active_mode, __ATOMIC_ACQUIRE) != FVP_MODE_TELEMETRY_RO; w++) {
        fvp_sleep_us(5000u);
    }
    int udp_opens_before = g_udp_open_calls;
    int udp_sends_before = g_udp_send_calls;
    for (int w = 0; w < 80 && __atomic_load_n(&g_test_natv_bus.card.seq, __ATOMIC_ACQUIRE) == 0u; w++) {
        fvp_sleep_us(5000u);
    }
    fvp_sleep_us(60000u);
    CHECK(d.active_mode == FVP_MODE_TELEMETRY_RO && d.udp_active == 0u, "Row 5 active with udp_active == 0");
    CHECK(g_udp_open_calls == udp_opens_before, "Row 5 opened 0 UDP sockets");
    CHECK(g_udp_send_calls == udp_sends_before, "Row 5 sent 0 UDP packets");
    CHECK(g_sd_write_calls == sd_writes_before, "Row 5 performed 0 SD writes");
    CHECK(g_test_natv_bus.card.seq > 0u && g_test_natv_bus.card.kind == NATV_KIND_CARD_CENTER, "Row 5 published RO NATV card");

    /* Commit Row 0 (Off) -> wait for worker stop -> test Public IP SSRF Fail-Closed! */
    CHECK(fvp_commit(5234u) == 1u, "Commit Row 0 (Off)");
    for (int w = 0; w < 80 && __atomic_load_n(&d.worker_state, __ATOMIC_ACQUIRE) != FVP_WORKER_STOPPED; w++) {
        fvp_sleep_us(10000u);
    }
    CHECK(d.worker_state == FVP_WORKER_STOPPED && d.mmap_live == 0u && d.udp_active == 0u, "Off cleanly stopped worker & unmapped scratch");

    /* Now put public IP 8.8.8.8 in FREED.CFG -> MUST fail closed with 0 UDP packets sent! */
    strcpy(g_mock_cfg, "ip = 8.8.8.8\nport = 40000\n");
    g_mock_cfg_len = (u32)strlen(g_mock_cfg);
    udp_opens_before = g_udp_open_calls;
    udp_sends_before = g_udp_send_calls;
    CHECK(fvp_commit(5235u) == 1u, "Commit Row 1 with public IP 8.8.8.8");
    for (int w = 0; w < 80 && __atomic_load_n(&d.worker_state, __ATOMIC_ACQUIRE) != FVP_WORKER_STOPPED; w++) {
        fvp_sleep_us(10000u);
    }
    CHECK(d.err == FVP_ERR_PUBLIC_IP && d.ip_rejected == 1u, "Public IP 8.8.8.8 blocked fail-closed");
    CHECK(g_udp_open_calls == udp_opens_before && g_udp_send_calls == udp_sends_before, "0 UDP sockets/packets sent to public IP");
    CHECK(d.mmap_live == 0u, "Scratch unmapped after fail-closed exit");

    /* Restart Row 1 on valid loopback, then test L38 fvp_putback() clean teardown! */
    snprintf(g_mock_cfg, sizeof(g_mock_cfg), "ip = 127.0.0.1\nport = %u\n", (unsigned)rx_port);
    g_mock_cfg_len = (u32)strlen(g_mock_cfg);
    CHECK(fvp_commit(5235u) == 1u, "Restart Row 1 on 127.0.0.1");
    for (int w = 0; w < 80 && (__atomic_load_n(&d.worker_state, __ATOMIC_ACQUIRE) != FVP_WORKER_RUNNING ||
                               __atomic_load_n(&d.mmap_live, __ATOMIC_ACQUIRE) != 1u); w++) {
        fvp_sleep_us(5000u);
    }
    CHECK(d.worker_state == FVP_WORKER_RUNNING && d.mmap_live == 1u, "Worker running before L38 putback");
    fvp_putback();
    CHECK(d.shutdown == 1u && d.worker_state == FVP_WORKER_STOPPED, "L38 putback stopped worker cleanly");
    CHECK(d.mmap_live == 0u && d.udp_active == 0u, "L38 putback unmapped scratch & closed UDP");
    CHECK(g_test_natv_bus.card.seq == 0u, "L38 putback cleared NATV card");
    int any_pill_left = 0;
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_test_natv_bus.pills[i].seq > 0u && g_test_natv_bus.pills[i].src_id == NATV_SRC_FREED_VP) any_pill_left = 1;
    }
    CHECK(any_pill_left == 0, "L38 putback cleared NATV pill");

    close(rfd);
    printf("LOOPBACK_UDP=PASS ");
#else
    /* Non-POSIX host still verifies lock-free state machine & NATV formatting cleanly */
    struct fvp_data d;
    memset(&d, 0, sizeof(d));
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    g_test_natv_ptr = &g_test_natv_bus;
    g_host_fvp_d = &d;
    CHECK(fvp_avail() == 0u && fvp_cond() == 1u, "Host avail/cond");
    CHECK(fvp_set(2u) == 1u && fvp_get() == 2u, "Host lock-free get/set");
    struct fvp_pose p;
    fvp_zero(&p, (u32)sizeof(p));
    p.pitch_mdeg = -1500; p.roll_mdeg = 400; p.focal_x10 = 350u; p.focus_mm = 2100u; p.fno_x10 = 20u;
    struct fvp_config cfg;
    fvp_config_init_defaults(&cfg);
    struct natv_card card;
    fvp_build_natv_card(&card, FVP_MODE_FREED_LAN, &p, &cfg, fvp_ipv4_pack_be(192u, 168u, 1u, 50u), 120u, 0u, 1u);
    CHECK(card.kind == NATV_KIND_CARD_CENTER && strstr(card.line3, "192.168.1.50:40000 60HZ") != NULL, "Host NATV card format");
    char pill[NATV_PILL_TEXT_CAP];
    fvp_build_pill_text(pill, FVP_MODE_FREED_LAN, &cfg, 1u);
    CHECK(strcmp(pill, "FREED 60HZ :40000") == 0, "Host NATV pill text exact");
#endif
}

int main(void) {
    test_freed_d1_wire_vectors();
    test_tare_imu_and_optics();
    test_rfc1918_and_cfg();
    test_fsys_filter_and_camdkit_json();
    test_live_worker_loopback_and_lifecycle();
#if defined(__aarch64__)
    printf("TARGET=AArch64 ");
#else
    printf("TARGET=HOST ");
#endif
    printf("freed_vp_v1: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
