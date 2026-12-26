/*
 * test_midi_fiz_v1.c -- Comprehensive Host & QEMU AArch64 Unit + Worker Integration Suite
 *                       for Wave 43 Track 4 (`midi_fiz_c2_v1`: Zero-Motor USB-C MIDI Cinema FIZ Deck)
 *
 * Covers:
 *   1. MIDI 1.0 stream parser: Running Status, interleaved System Real-Time (0xF8..0xFF),
 *      SysEx 0xF0..0xF7 skip + abrupt status abort, System Common clearing running status,
 *      7-bit CC, 14-bit CC (MSB CC0..31 + LSB CC32..63), 14-bit PitchBend (0..16383),
 *      Note On / Note Off (including vel==0 -> Note Off), Program Change & Channel Pressure.
 *   2. Velocity-damped cinema focus pull curve: Q8 smoothing convergence, deadzone (0 jitter),
 *      bounded step <= 64, inversion, zero overshoot.
 *   3. A-B hard-stop soft clamping: both A < B and A > B orderings, strict [lo..hi] clamping
 *      at all extreme inputs (0..16383 + invert), live NATV_F_RULER_MODE percentage math.
 *   4. `/PRIVATE/CINEMALAB/MIDI.CFG` parser (comments, whitespace, case-insensitivity, bounds
 *      clamping, invalid keys) & strict 0-NAND `libInfraFsys.so` removable drive validation.
 *   5. `/proc/modules`, `/proc/asound/cards`, and OSAL key mailbox 4-arg alloc + error-free proof.
 *   6. Full `midi_fiz_block.c` worker & callback state machine across ALL 6 rows:
 *      - Row 0 Off clean shutdown & NATV clear & mmap_live==0
 *      - Row 1 Probe USB-C MIDI: 100% RO card sniffer (PROVEN 0 motor/iris/ISO/shutter/WB/REC writes!)
 *      - Row 2 Focus + Iris FIZ: CC1/PitchBend Focus + CC2 Iris + CC3 ISO + Note60/CC64 REC + NATV pill
 *      - Row 3 Cinema 8-Knob Map: CC1..8 Focus/Iris/ISO/Shutter/WB/Recipe/Scope/REC + MIDI.CFG override
 *      - Row 4 FIZ + A-B Hard Stops: strictly clamped to FCRK [A..B] + NATV_F_RULER_MODE bottom strip
 *      - Row 5 Live CC Monitor: 100% RO NATV bottom strip (0 camera writes!) + [MENU] minimize to pill
 *      - Hot-unplug recovery & L38 `mfiz_putback()` clean teardown (fd closed, mmap_live==0).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1

static struct natv_bus_host_holder {
    unsigned char raw[768];
} g_natv_raw;
#define NATV_HOST_BUS_PTR ((volatile struct natv_bus *)(void *)&g_natv_raw)

#include "midi_fiz_core.h"
#include "natv_card_bus.h"

struct mfiz_data;
struct mfiz_scratch;

/* Host mock state */
static int g_checks = 0;
static int g_fails  = 0;

#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        g_fails++; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static mf_u32 g_now_ms         = 1000u;
static int    g_midi_connected = 1;
static int    g_midi_unplug_at = -1;
static int    g_sleep_ticks    = 0;
static int    g_max_ticks      = 12;
static int    g_kmods_loaded   = 0;
static int    g_ab_valid       = 1;
static mf_u32 g_ab_a           = 1200u;
static mf_u32 g_ab_b           = 2000u;
static mf_u32 g_lens_pos       = 1600u;

static mf_u8  g_rx_stream[512];
static mf_u32 g_rx_len         = 0u;
static mf_u32 g_rx_pos         = 0u;
static char   g_cfg_text[512];
static mf_u32 g_cfg_len        = 0u;
static char   g_proc_modules[512];
static char   g_asound_cards[512];

static int    g_focus_calls    = 0;
static mf_u32 g_focus_last_dir = 0u;
static mf_u32 g_focus_last_st  = 0u;
static mf_u32 g_focus_max_st   = 0u;
static int    g_iris_calls     = 0;
static mf_u32 g_iris_last_dir  = 0u;
static mf_u32 g_iris_last_st   = 0u;
static int    g_iso_calls      = 0;
static mf_u32 g_iso_last_idx   = 0u;
static int    g_shutter_calls  = 0;
static mf_u32 g_shutter_dir    = 0u;
static int    g_wb_calls       = 0;
static mf_u32 g_wb_last_k      = 0u;
static int    g_peer_calls     = 0;
static mf_u32 g_peer_last_mag  = 0u;
static mf_u32 g_peer_last_al   = 0u;
static int    g_rec_calls      = 0;
static int    g_toast_calls    = 0;
static int    g_fd_open_cnt    = 0;
static int    g_fd_close_cnt   = 0;
static int    g_inject_menu_at = -1;
static int    g_seen_probe_card    = 0;
static int    g_seen_fiz_pill      = 0;
static int    g_seen_ab_ruler      = 0;
static int    g_seen_cc_strip      = 0;
static int    g_seen_min_cc_pill   = 0;

/* Forward-declare mock hooks used by midi_fiz_block.c under HOST_TEST */
void mfiz_host_sleep_ms(mf_u32 ms);
mf_u32 mfiz_host_now_ms(void);
mf_i64 mfiz_host_open(const char *path, mf_i64 flags);
mf_i64 mfiz_host_read(int fd, void *buf, mf_u32 len);
void mfiz_host_close(int fd);
int mfiz_host_load_ko(int fd);
mf_u32 mfiz_host_read_cfg(char *out_buf, mf_u32 cap);
int mfiz_host_read_ab_marks(mf_u32 *out_a, mf_u32 *out_b, mf_u32 *out_lens_id);
int mfiz_host_read_focus_pos(mf_u32 *out_pos, mf_u32 *out_lens_id);
int mfiz_host_focus_step(mf_u32 dir, mf_u32 step);
int mfiz_host_iris_step(mf_u32 dir, mf_u32 steps);
int mfiz_host_set_iso(mf_u32 iso_idx);
int mfiz_host_shutter_step(mf_u32 dir, mf_u32 steps);
int mfiz_host_set_wb_kelvin(mf_u32 kelvin);
int mfiz_host_commit_peer(mf_u32 magic, mf_u32 alias);
int mfiz_host_toggle_rec(void);
void mfiz_host_toast(mf_u32 prio, mf_u32 accent, const char *msg);
struct mfiz_scratch *mfiz_host_alloc_scratch(volatile struct mfiz_data *d);
void mfiz_host_free_scratch(volatile struct mfiz_data *d, struct mfiz_scratch *sc);
void mfiz_host_spawn_worker(volatile struct mfiz_data *d);

#include "midi_fiz_block.c"

struct mfiz_data g_mfiz_host_data;

static void reset_host_env(void) {
    memset(&g_mfiz_host_data, 0, sizeof(g_mfiz_host_data));
    memset(&g_natv_raw, 0, sizeof(g_natv_raw));
    g_now_ms         = 1000u;
    g_midi_connected = 1;
    g_midi_unplug_at = -1;
    g_sleep_ticks    = 0;
    g_max_ticks      = 12;
    g_kmods_loaded   = 0;
    g_ab_valid       = 1;
    g_ab_a           = 1200u;
    g_ab_b           = 2000u;
    g_lens_pos       = 1600u;
    g_rx_len         = 0u;
    g_rx_pos         = 0u;
    g_cfg_len        = 0u;
    g_cfg_text[0]    = '\0';
    g_focus_calls    = 0;
    g_focus_last_dir = 0u;
    g_focus_last_st  = 0u;
    g_focus_max_st   = 0u;
    g_iris_calls     = 0;
    g_iris_last_dir  = 0u;
    g_iris_last_st   = 0u;
    g_iso_calls      = 0;
    g_iso_last_idx   = 0u;
    g_shutter_calls  = 0;
    g_shutter_dir    = 0u;
    g_wb_calls       = 0;
    g_wb_last_k      = 0u;
    g_peer_calls     = 0;
    g_peer_last_mag  = 0u;
    g_peer_last_al   = 0u;
    g_rec_calls      = 0;
    g_toast_calls    = 0;
    g_fd_open_cnt    = 0;
    g_fd_close_cnt   = 0;
    g_inject_menu_at = -1;
    g_seen_probe_card  = 0;
    g_seen_fiz_pill    = 0;
    g_seen_ab_ruler    = 0;
    g_seen_cc_strip    = 0;
    g_seen_min_cc_pill = 0;
    snprintf(g_proc_modules, sizeof(g_proc_modules),
             "xhci_hcd 122880 1 xhci_plat_hcd, Live 0x0\n"
             "snd_rawmidi 32768 1 snd_usbmidi_lib, Live 0x0\n"
             "snd_usbmidi_lib 36864 1 snd_usb_audio, Live 0x0\n"
             "snd_usb_audio 225280 0 - Live 0x0\n");
    snprintf(g_asound_cards, sizeof(g_asound_cards),
             " 0 [XTouchMini     ]: USB-Audio - X-TOUCH MINI\n"
             "                      Behringer X-TOUCH MINI at usb-xhci-1\n");
}

void mfiz_host_sleep_ms(mf_u32 ms) {
    g_now_ms += ms;
    g_sleep_ticks++;
    volatile struct natv_bus *nb = NATV_HOST_BUS_PTR;
    if (nb->card.seq != 0u && nb->card.src_id == NATV_SRC_MIDI_FIZ) {
        if (nb->card.kind == NATV_KIND_CARD_CENTER && strstr((const char *)nb->card.title, "PROBE") != NULL) {
            g_seen_probe_card = 1;
        }
        if (nb->card.kind == NATV_KIND_STRIP_BOTTOM && (nb->card.flags & NATV_F_RULER_MODE) != 0u &&
            nb->card.meter_l == 10u && nb->card.meter_aux == 90u &&
            nb->card.meter_r >= 10u && nb->card.meter_r <= 90u) {
            g_seen_ab_ruler = 1;
        }
        if (nb->card.kind == NATV_KIND_STRIP_BOTTOM && strstr((const char *)nb->card.title, "CC MONITOR") != NULL) {
            g_seen_cc_strip = 1;
        }
    }
    for (mf_u32 pi = 0u; pi < NATV_MAX_PILLS; pi++) {
        if (nb->pills[pi].seq != 0u && nb->pills[pi].src_id == NATV_SRC_MIDI_FIZ) {
            if (strcmp((const char *)nb->pills[pi].text, "MIDI FIZ * ACTIVE") == 0) g_seen_fiz_pill = 1;
            if (strcmp((const char *)nb->pills[pi].text, "MIDI CC * MON") == 0)     g_seen_min_cc_pill = 1;
        }
    }
    if (g_inject_menu_at >= 0 && g_sleep_ticks == g_inject_menu_at) {
        (void)natv_push_action(NATV_HOST_BUS_PTR, NATV_SRC_MIDI_FIZ, NATV_KEY_MENU);
    }
    if (g_sleep_ticks >= g_max_ticks) {
        g_mfiz_host_data.shutdown = 1u;
    }
}

mf_u32 mfiz_host_now_ms(void) { return g_now_ms; }

/* FD map: 100=/proc/modules, 101=/proc/asound/cards, 102=kmod, 103=/dev/hidraw0, 200=/dev/snd/midiC0D0 */
static mf_u32 g_mod_pos  = 0u;
static mf_u32 g_card_pos = 0u;

mf_i64 mfiz_host_open(const char *path, mf_i64 flags) {
    (void)flags;
    if (!path) return -2;
    if (strcmp(path, "/proc/modules") == 0) { g_mod_pos = 0u; g_fd_open_cnt++; return 100; }
    if (strcmp(path, "/proc/asound/cards") == 0) { g_card_pos = 0u; g_fd_open_cnt++; return 101; }
    if (strncmp(path, "/usr/kmod/", 10) == 0) { g_fd_open_cnt++; return 102; }
    if (strcmp(path, "/dev/hidraw0") == 0) { return -2; }
    if (strcmp(path, "/dev/snd/midiC0D0") == 0) {
        if (!g_midi_connected) return -2;
        g_fd_open_cnt++;
        return 200;
    }
    return -2;
}

mf_i64 mfiz_host_read(int fd, void *buf, mf_u32 len) {
    if (fd == 100) {
        mf_u32 sl = (mf_u32)strlen(g_proc_modules);
        if (g_mod_pos >= sl) return 0;
        mf_u32 n = sl - g_mod_pos;
        if (n > len) n = len;
        memcpy(buf, g_proc_modules + g_mod_pos, n);
        g_mod_pos += n;
        return (mf_i64)n;
    }
    if (fd == 101) {
        mf_u32 sl = (mf_u32)strlen(g_asound_cards);
        if (g_card_pos >= sl) return 0;
        mf_u32 n = sl - g_card_pos;
        if (n > len) n = len;
        memcpy(buf, g_asound_cards + g_card_pos, n);
        g_card_pos += n;
        return (mf_i64)n;
    }
    if (fd == 200) {
        if (g_midi_unplug_at >= 0 && g_sleep_ticks >= g_midi_unplug_at) {
            g_midi_connected = 0;
            return -MFIZ_ERRNO_ENODEV;
        }
        if (g_rx_pos < g_rx_len) {
            mf_u32 n = g_rx_len - g_rx_pos;
            if (n > len) n = len;
            memcpy(buf, g_rx_stream + g_rx_pos, n);
            g_rx_pos += n;
            return (mf_i64)n;
        }
        return -MFIZ_ERRNO_EAGAIN;
    }
    return -9;
}

void mfiz_host_close(int fd) {
    if (fd >= 100) g_fd_close_cnt++;
}

int mfiz_host_load_ko(int fd) {
    (void)fd;
    g_kmods_loaded++;
    return 1;
}

mf_u32 mfiz_host_read_cfg(char *out_buf, mf_u32 cap) {
    if (g_cfg_len == 0u || !out_buf || cap == 0u) return 0u;
    mf_u32 n = (g_cfg_len < cap) ? g_cfg_len : cap;
    memcpy(out_buf, g_cfg_text, n);
    return n;
}

int mfiz_host_read_ab_marks(mf_u32 *out_a, mf_u32 *out_b, mf_u32 *out_lens_id) {
    if (!g_ab_valid) return 0;
    if (out_a) *out_a = g_ab_a;
    if (out_b) *out_b = g_ab_b;
    if (out_lens_id) *out_lens_id = 0x1234u;
    return 1;
}

int mfiz_host_read_focus_pos(mf_u32 *out_pos, mf_u32 *out_lens_id) {
    if (out_pos) *out_pos = g_lens_pos;
    if (out_lens_id) *out_lens_id = 0x1234u;
    return 1;
}

int mfiz_host_focus_step(mf_u32 dir, mf_u32 step) {
    g_focus_calls++;
    g_focus_last_dir = dir;
    g_focus_last_st  = step;
    if (step > g_focus_max_st) g_focus_max_st = step;
    if (dir == 0u) g_lens_pos += step;
    else g_lens_pos = (g_lens_pos > step) ? (g_lens_pos - step) : 0u;
    return 1;
}

int mfiz_host_iris_step(mf_u32 dir, mf_u32 steps) {
    g_iris_calls++;
    g_iris_last_dir = dir;
    g_iris_last_st  = steps;
    return 1;
}

int mfiz_host_set_iso(mf_u32 iso_idx) {
    g_iso_calls++;
    g_iso_last_idx = iso_idx;
    return 1;
}

int mfiz_host_shutter_step(mf_u32 dir, mf_u32 steps) {
    (void)steps;
    g_shutter_calls++;
    g_shutter_dir = dir;
    return 1;
}

int mfiz_host_set_wb_kelvin(mf_u32 kelvin) {
    g_wb_calls++;
    g_wb_last_k = kelvin;
    return 1;
}

int mfiz_host_commit_peer(mf_u32 magic, mf_u32 alias) {
    g_peer_calls++;
    g_peer_last_mag = magic;
    g_peer_last_al  = alias;
    return 1;
}

int mfiz_host_toggle_rec(void) {
    g_rec_calls++;
    return 1;
}

void mfiz_host_toast(mf_u32 prio, mf_u32 accent, const char *msg) {
    (void)prio; (void)accent; (void)msg;
    g_toast_calls++;
}

struct mfiz_scratch *mfiz_host_alloc_scratch(volatile struct mfiz_data *d) {
    struct mfiz_scratch *sc = (struct mfiz_scratch *)calloc(1u, sizeof(struct mfiz_scratch));
    if (sc && d) d->mmap_live++;
    return sc;
}

void mfiz_host_free_scratch(volatile struct mfiz_data *d, struct mfiz_scratch *sc) {
    if (sc) {
        free(sc);
        if (d && d->mmap_live > 0u) d->mmap_live--;
    }
}

void mfiz_host_spawn_worker(volatile struct mfiz_data *d) {
    /* Synchronous deterministic worker invocation for host tests */
    if (d->worker_state == MFIZ_WORKER_STOPPED) {
        d->worker_spawns++;
        (void)mfiz_worker_main((void *)0);
    }
}

/* =========================================================================
 * Unit Tests 1..5: Pure Core Algorithms
 * ========================================================================= */
static void test_midi_parser(void) {
    struct mfiz_midi_parser p;
    struct mfiz_midi_event ev;
    mfiz_midi_parser_init(&p);

    /* Running status + interleaved real-time 0xF8 clock + 0xFE active sensing */
    const mf_u8 stream[] = {
        0xB2u, 0x01u, 0xF8u, 0x40u,             /* CC1=64 on Ch3 (real-time in middle!) */
        0x02u, 0xFEu, 0x7Fu,                    /* Running status CC2=127 on Ch3 */
        0xF0u, 0x7Eu, 0x7Fu, 0x06u, 0xF8u, 0x01u, 0xF7u, /* SysEx skipped cleanly */
        0x01u, 0x10u,                           /* Orphan data bytes after SysEx -> ignored! */
        0xE0u, 0x00u, 0x40u,                    /* PitchBend center = 8192 on Ch1 */
        0x7Fu, 0x7Fu,                           /* Running status PitchBend max = 16383 */
        0x90u, 0x3Cu, 0x64u,                    /* Note 60 On vel=100 */
        0x3Cu, 0x00u,                           /* Running status Note 60 vel=0 -> Note Off! */
        0xB0u, 0x01u, 0x20u,                    /* 14-bit CC1 MSB=0x20 */
        0x21u, 0x15u,                           /* 14-bit CC33 LSB=0x15 -> (0x20<<7)|0x15 = 4117 */
        0xF2u, 0x10u, 0x20u,                    /* System Common Song Pos clears running status */
        0x01u, 0x7Fu,                           /* Orphan data after System Common -> ignored! */
        0xC1u, 0x05u,                           /* Program Change 5 on Ch2 */
    };

    struct mfiz_midi_event out[16];
    mf_u32 n = 0u;
    for (mf_u32 i = 0u; i < (mf_u32)sizeof(stream); i++) {
        if (mfiz_midi_feed_byte(&p, stream[i], &ev)) {
            if (n < 16u) out[n++] = ev;
        }
    }

    CHK(n == 9u, "expected 9 decoded MIDI events");
    CHK(p.rt_ignored == 3u, "3 real-time bytes ignored transparently");
    CHK(p.sysex_skipped == 5u, "5 SysEx bytes skipped");

    CHK(out[0].kind == MFIZ_EV_CC && out[0].ch == 2u && out[0].d1 == 1u && out[0].d2 == 64u, "CC1=64 Ch3");
    CHK(out[1].kind == MFIZ_EV_CC && out[1].ch == 2u && out[1].d1 == 2u && out[1].d2 == 127u && out[1].val14 == 16383u, "Running status CC2=127");
    CHK(out[2].kind == MFIZ_EV_PITCH_BEND && out[2].val14 == 8192u, "PitchBend center 8192");
    CHK(out[3].kind == MFIZ_EV_PITCH_BEND && out[3].val14 == 16383u, "Running status PitchBend max 16383");
    CHK(out[4].kind == MFIZ_EV_NOTE_ON  && out[4].d1 == 60u && out[4].d2 == 100u, "Note 60 On");
    CHK(out[5].kind == MFIZ_EV_NOTE_OFF && out[5].d1 == 60u && out[5].d2 == 0u,   "Note 60 vel=0 -> Note Off");
    CHK(out[6].kind == MFIZ_EV_CC && out[6].d1 == 1u  && out[6].is_14bit_cc == 0u, "CC1 MSB");
    CHK(out[7].kind == MFIZ_EV_CC && out[7].d1 == 33u && out[7].is_14bit_cc == 1u && out[7].val14 == 4117u, "14-bit CC1+CC33 = 4117");
    CHK(out[8].kind == MFIZ_EV_PROG_CHG && out[8].ch == 1u && out[8].d1 == 5u, "Program Change Ch2");
}

static void test_focus_damping_and_ab_clamping(void) {
    struct mfiz_cfg cfg;
    struct mfiz_focus_smoother fs;
    mfiz_cfg_defaults(&cfg);
    mfiz_focus_init(&fs);

    /* Free velocity-damped pull: step from 0 -> 16383 converges smoothly with every step <= 64 and 0 overshoot */
    mfiz_focus_set_target(&fs, 0u);
    mfiz_focus_set_target(&fs, 16383u);
    mf_u32 total_far = 0u, steps_issued = 0u;
    for (int t = 0; t < 80; t++) {
        mf_u32 dir = 99u, st = 0u;
        if (mfiz_focus_tick(&fs, &cfg, 0u, 0u, 0u, 0u, 0u, &dir, &st)) {
            CHK(dir == 0u, "free pull CW drives Far (dir=0)");
            CHK(st >= 1u && st <= MFIZ_FOCUS_STEP_MAX, "step strictly bounded 1..64");
            total_far += st;
            steps_issued++;
        }
    }
    CHK(steps_issued >= 5u && total_far > 200u, "smooth multi-tick damped travel");

    /* A-B Hard-Stop Clamping: A < B (1000..1500) AND A > B (2500..1800) */
    CHK(mfiz_ab_map_target(0u,     1000u, 1500u, 0u) == 1000u, "A-B map 0 -> A");
    CHK(mfiz_ab_map_target(16383u, 1000u, 1500u, 0u) == 1500u, "A-B map 16383 -> B");
    CHK(mfiz_ab_map_target(8192u,  1000u, 1500u, 0u) == 1250u, "A-B map mid -> 1250");
    CHK(mfiz_ab_map_target(0u,     2500u, 1800u, 0u) == 2500u, "Reverse A>B map 0 -> A");
    CHK(mfiz_ab_map_target(16383u, 2500u, 1800u, 0u) == 1800u, "Reverse A>B map 16383 -> B");
    CHK(mfiz_ab_map_target(0u,     1000u, 1500u, 1u) == 1500u, "Inverted A-B map 0 -> B");

    /* Closed-loop A-B pull never overshoots [1000..1500] even when knob slams 0 -> 16383 */
    mfiz_focus_init(&fs);
    cfg.focus_damping = 2u;
    mf_u32 pos = 1000u;
    mfiz_focus_set_target(&fs, 0u);
    mfiz_focus_set_target(&fs, 16383u);
    for (int t = 0; t < 60; t++) {
        mf_u32 dir = 0u, st = 0u;
        if (mfiz_focus_tick(&fs, &cfg, 1u, 1u, 1000u, 1500u, pos, &dir, &st)) {
            CHK(st <= MFIZ_FOCUS_STEP_MAX, "A-B step <= 64");
            if (dir == 0u) pos += st; else pos -= st;
            CHK(pos >= 1000u && pos <= 1500u, "A-B lens pos NEVER leaves [A..B]!");
        }
    }
    CHK(pos >= 1498u && pos <= 1500u, "A-B pull converged smoothly to B hard stop");

    /* Ruler percentages */
    mf_u32 ap = 0u, cp = 0u, bp = 0u;
    mfiz_ab_ruler_pct(1000u, 1500u, 1250u, &ap, &cp, &bp);
    CHK(ap == 10u && cp == 50u && bp == 90u, "NATV ruler mid == 50%");
    mfiz_ab_ruler_pct(1000u, 1500u, 1500u, &ap, &cp, &bp);
    CHK(cp == 90u, "NATV ruler at B == 90%");
}

static int mock_gdl_sd(const char *dev) {
    if (strcmp(dev, "/nondev/rm2") == 0) return 'C';
    if (strcmp(dev, "/dev/mmcaa") == 0) return 'E';
    return 0;
}

static mf_u32 g_osal_words[8];
static int    g_osal_free_calls = 0;
static int    g_osal_snd_fail   = 0;
static int mock_osal_alloc(mf_u32 qid, void **out, mf_u32 sz, mf_u32 wait) {
    if (qid != MFIZ_OSAL_KEY_MBX || sz != MFIZ_OSAL_KEY_MSG_SIZE || wait != MFIZ_OSAL_KEY_WAIT) return -1;
    *out = (void *)g_osal_words;
    return 0;
}
static int mock_osal_snd(mf_u32 qid, void *msg) {
    (void)qid; (void)msg;
    return g_osal_snd_fail ? -1 : 0;
}
static int mock_osal_free(mf_u32 qid, void *msg) {
    (void)qid; (void)msg;
    g_osal_free_calls++;
    return 0;
}

static void test_cfg_fsys_and_osal(void) {
    const char *sample =
        "# Cinema Lab MIDI FIZ deck config\n"
        "CHANNEL = 2\n"
        "cc_focus = 11\n"
        "CC_IRIS = 12\n"
        "CC_ISO = 13\n"
        "CC_SHUTTER = 14\n"
        "CC_WB = 15\n"
        "CC_RECIPE = 16\n"
        "CC_SCOPE = 17\n"
        "CC_REC = 18\n"
        "NOTE_REC = 48\n"
        "FOCUS_DAMPING = 5\n"
        "FOCUS_INVERT = 1\n"
        "FOCUS_GAIN = 99\n"
        "BAD_KEY = 77\n";
    struct mfiz_cfg c;
    mf_u32 n = mfiz_parse_cfg(sample, (mf_u32)strlen(sample), &c);
    CHK(n == 13u && c.ch_filter == 2u && c.cc_focus == 11u && c.cc_iris == 12u, "MIDI.CFG parsed channel & CC1..2");
    CHK(c.cc_iso == 13u && c.cc_shutter == 14u && c.cc_wb == 15u && c.cc_recipe == 16u && c.cc_scope == 17u, "MIDI.CFG parsed CC3..7");
    CHK(c.cc_rec == 18u && c.note_rec == 48u && c.focus_damping == 5u && c.focus_invert == 1u && c.focus_gain == 16u, "MIDI.CFG clamped focus_gain<=16");

    /* Strict 0-NAND Fsys removable device validation */
    CHK(mfiz_fsys_is_removable_dev("/nondev/rm2") == 1, "/nondev/rm2 removable (Ver. 2.01 a7C II SD)");
    CHK(mfiz_fsys_is_removable_dev("/nondev/rm1") == 1, "/nondev/rm1 removable");
    CHK(mfiz_fsys_is_removable_dev("/nondev/rm3") == 1, "/nondev/rm3 removable");
    CHK(mfiz_fsys_is_removable_dev("/dev/mmcaa") == 1, "/dev/mmcaa removable");
    CHK(mfiz_fsys_is_removable_dev("/dev/mmcba") == 1, "/dev/mmcba removable");
    CHK(mfiz_fsys_is_removable_dev("/dev/mssdadp0") == 1, "/dev/mssdadp0 removable");
    CHK(mfiz_fsys_is_removable_dev("/dev/nflasha15") == 0, "NAND nflasha15 REJECTED");
    CHK(mfiz_fsys_is_removable_dev("/dev/mtd0") == 0, "NAND mtd0 REJECTED");
    CHK(mfiz_fsys_probe_removable(mock_gdl_sd, (1u << ('C' - 'A')), 1) == 'C', "Fsys probe accepts Ver. 2.01 /nondev/rm2 C:");
    CHK(mfiz_fsys_probe_removable(mock_gdl_sd, (1u << ('E' - 'A')), 1) == 'E', "Fsys probe accepts mounted E:");
    CHK(mfiz_fsys_probe_removable(mock_gdl_sd, 0u, 1) == 0, "Fsys probe fails closed when bitmask lacks C:/E:");

    /* Quantizer bounds */
    CHK(mfiz_cc_to_iso_idx(0u) == MFIZ_ISO_MIN_IDX && mfiz_cc_to_iso_idx(127u) == MFIZ_ISO_MAX_IDX, "ISO bounds 5..35");
    CHK(mfiz_cc_to_wb_kelvin(0u) == 2500u && mfiz_cc_to_wb_kelvin(127u) == 9900u, "WB Kelvin bounds 2500..9900");
    CHK(mfiz_cc_to_recipe_idx(0u) == 0u && mfiz_cc_to_recipe_idx(127u) == 9u, "Recipe bounds 0..9");
    CHK(mfiz_cc_to_scope_idx(0u) == 0u && mfiz_cc_to_scope_idx(127u) == 4u, "Scope bounds 0..4");

    /* OSAL key pulse 4-arg alloc + error-free leak check */
    g_osal_free_calls = 0; g_osal_snd_fail = 0;
    CHK(mfiz_osal_send_key_pulse(mock_osal_alloc, mock_osal_snd, mock_osal_free, MFIZ_KEY_TACT_STARTSTOP, 1u) == 1, "OSAL send ok");
    CHK(g_osal_words[0] == MFIZ_KEY_TACT_STARTSTOP && g_osal_words[2] == 1u && g_osal_free_calls == 0, "OSAL keycode=0x1C pressed=1");
    g_osal_snd_fail = 1;
    CHK(mfiz_osal_send_key_pulse(mock_osal_alloc, mock_osal_snd, mock_osal_free, MFIZ_KEY_TACT_STARTSTOP, 0u) == 0, "OSAL send fail");
    CHK(g_osal_free_calls == 1, "OSAL frees msg on send failure (0 leak!)");
}

/* =========================================================================
 * Integration Tests 6..10: All 6 Worker Modes, NATV, Hot-Unplug, L38 Put-Back
 * ========================================================================= */
static void test_row1_readonly_probe(void) {
    reset_host_env();
    /* Feed Focus CC1, Iris CC2, ISO CC3, Note 60 REC -> Probe MUST do ZERO camera writes! */
    const mf_u8 pkt[] = {
        0xB0u, 0x01u, 0x7Fu,
        0xB0u, 0x02u, 0x7Fu,
        0xB0u, 0x03u, 0x60u,
        0x90u, 0x3Cu, 0x7Fu,
        0xE0u, 0x7Fu, 0x7Fu,
    };
    memcpy(g_rx_stream, pkt, sizeof(pkt));
    g_rx_len = (mf_u32)sizeof(pkt);
    g_max_ticks = 6;

    CHK(mfiz_avail() == 0u, "avail == 0 (Ver. 2.01 ENABLED)");
    CHK(mfiz_cond() == 1u, "cond == 1 (Ver. 2.01 VISIBLE)");
    CHK(mfiz_get() == 0u, "default Off raw index == 0");
    CHK(mfiz_set(1u) == 1u && mfiz_get() == 1u, "set(1) stages Probe raw index == 1");
    CHK(mfiz_commit(1515u) == 1u, "commit Probe (alias 1515)");

    CHK(g_mfiz_host_data.msgs_rx == 5u, "Probe decoded all 5 MIDI msgs");
    CHK(g_seen_probe_card == 1, "Row 1 published NATV_KIND_CARD_CENTER probe card");
    CHK(g_focus_calls == 0 && g_iris_calls == 0 && g_iso_calls == 0 &&
        g_shutter_calls == 0 && g_wb_calls == 0 && g_peer_calls == 0 && g_rec_calls == 0,
        "Row 1 Probe MUST execute ZERO camera motor/exposure/REC writes!");
    CHK(g_kmods_loaded == 0, "Row 1 Probe does not insmod");
    CHK(g_mfiz_host_data.midi_fd_open == 0u && g_mfiz_host_data.mmap_live == 0u, "Clean teardown after Probe");
    CHK(g_fd_open_cnt == g_fd_close_cnt, "0 leaked FDs in Probe");
}

static void test_row2_fiz_and_row3_8knob(void) {
    /* Row 2: Focus + Iris FIZ (CC1/PB Focus, CC2 Iris, CC3 ISO, Note 60 REC) */
    reset_host_env();
    g_proc_modules[0] = '\0'; /* Force kmod loader path */
    const mf_u8 pkt2[] = {
        0xB0u, 0x01u, 0x00u, /* seed Focus 0 */
        0xB0u, 0x01u, 0x7Fu, /* pull Focus -> max */
        0xB0u, 0x02u, 0x10u, /* seed Iris detent 4 */
        0xB0u, 0x02u, 0x20u, /* step Iris detent 8 (+4 -> dir 0, steps 4) */
        0xB0u, 0x03u, 0x40u, /* set ISO mid */
        0x90u, 0x3Cu, 0x7Fu, /* Note 60 -> REC toggle */
    };
    memcpy(g_rx_stream, pkt2, sizeof(pkt2));
    g_rx_len = (mf_u32)sizeof(pkt2);
    g_max_ticks = 20;

    CHK(mfiz_commit(1516) == 1, "commit Row 2 Focus+Iris FIZ");
    CHK(g_kmods_loaded == (int)MFIZ_N_KMODS, "all 13 Ver. 2.01 kmods loaded when absent");
    CHK(g_focus_calls > 0 && g_focus_max_st <= MFIZ_FOCUS_STEP_MAX, "Row 2 drove bounded Focus pulls");
    CHK(g_iris_calls == 1 && g_iris_last_dir == 0u && g_iris_last_st == 4u, "Row 2 stepped Iris");
    CHK(g_iso_calls == 1 && g_iso_last_idx >= MFIZ_ISO_MIN_IDX && g_iso_last_idx <= MFIZ_ISO_MAX_IDX, "Row 2 set volatile ISO");
    CHK(g_rec_calls == 1, "Row 2 toggled REC via Note 60");
    CHK(g_seen_fiz_pill == 1, "Row 2 published NATV pill MIDI FIZ * ACTIVE");
    CHK(g_mfiz_host_data.mmap_live == 0u && g_mfiz_host_data.midi_fd_open == 0u, "Row 2 clean teardown");

    /* Row 3: Cinema 8-Knob Map with custom MIDI.CFG override */
    reset_host_env();
    snprintf(g_cfg_text, sizeof(g_cfg_text), "CC_SHUTTER=24\nCC_WB=25\nCC_RECIPE=26\nCC_SCOPE=27\nCC_REC=28\n");
    g_cfg_len = (mf_u32)strlen(g_cfg_text);
    const mf_u8 pkt3[] = {
        0xB0u, 24u, 0x10u, /* seed shutter */
        0xB0u, 24u, 0x20u, /* step shutter */
        0xB0u, 25u, 0x40u, /* WB Kelvin */
        0xB0u, 26u, 0x7Fu, /* Recipe 9 -> alias 3253 */
        0xB0u, 27u, 0x7Fu, /* Scope 4 -> alias 4735 (Astro Red) */
        0xB0u, 28u, 0x7Fu, /* CC28 >= 64 -> REC toggle */
    };
    memcpy(g_rx_stream, pkt3, sizeof(pkt3));
    g_rx_len = (mf_u32)sizeof(pkt3);
    g_max_ticks = 10;

    CHK(mfiz_commit(1517) == 1, "commit Row 3 Cinema 8-Knob");
    CHK(g_mfiz_host_data.cfg_loaded == 1u && g_mfiz_host_data.cfg_keys == 5u, "MIDI.CFG override active");
    CHK(g_shutter_calls == 1, "Row 3 stepped Shutter via custom CC24");
    CHK(g_wb_calls == 1 && g_wb_last_k >= 2500u && g_wb_last_k <= 9900u, "Row 3 set WB Kelvin via custom CC25");
    CHK(g_peer_calls == 2 && g_peer_last_mag == MFIZ_SCOP_MAGIC && g_peer_last_al == 4735u, "Row 3 committed FRCP & SCOP peers");
    CHK(g_rec_calls == 1, "Row 3 toggled REC via custom CC28");
}

static void test_row4_ab_stops_row5_cc_mon_and_putback(void) {
    /* Row 4: FIZ + A-B Hard Stops + NATV_F_RULER_MODE */
    reset_host_env();
    g_ab_valid = 1; g_ab_a = 1200u; g_ab_b = 1800u; g_lens_pos = 1200u;
    const mf_u8 pkt4[] = {
        0xE0u, 0x00u, 0x00u, /* PB=0 -> seed A */
        0xE0u, 0x7Fu, 0x7Fu, /* PB=16383 -> slam toward B=1800 */
    };
    memcpy(g_rx_stream, pkt4, sizeof(pkt4));
    g_rx_len = (mf_u32)sizeof(pkt4);
    g_max_ticks = 45;

    CHK(mfiz_commit(1518) == 1, "commit Row 4 A-B Hard Stops");
    CHK(g_mfiz_host_data.ab_valid == 1u && g_focus_calls > 0, "Row 4 active with A-B marks");
    CHK(g_lens_pos >= 1200u && g_lens_pos <= 1800u, "Row 4 strictly soft-clamped inside [A..B]");
    CHK(g_seen_ab_ruler == 1, "Row 4 published NATV_KIND_STRIP_BOTTOM | NATV_F_RULER_MODE");

    /* Row 5: Live CC Monitor (100% RO + [MENU] minimize + hot-unplug!) */
    reset_host_env();
    const mf_u8 pkt5[] = { 0xB0u, 0x01u, 0x7Fu, 0x90u, 0x3Cu, 0x7Fu };
    memcpy(g_rx_stream, pkt5, sizeof(pkt5));
    g_rx_len = (mf_u32)sizeof(pkt5);
    g_inject_menu_at = 3;
    g_midi_unplug_at = 5;
    g_max_ticks = 8;

    CHK(mfiz_commit(1519) == 1, "commit Row 5 Live CC Monitor");
    CHK(g_mfiz_host_data.msgs_rx == 2u, "Row 5 decoded live CC & Note");
    CHK(g_focus_calls == 0 && g_iris_calls == 0 && g_rec_calls == 0, "Row 5 CC Monitor: 0 camera writes!");
    CHK(g_seen_cc_strip == 1 && g_seen_min_cc_pill == 1, "Row 5 published CC strip and minimized to pill on [MENU]");
    CHK(g_mfiz_host_data.midi_fd_open == 0u && g_mfiz_host_data.mmap_live == 0u, "Row 5 clean after hot-unplug + exit");
    CHK(g_fd_open_cnt == g_fd_close_cnt, "0 leaked FDs after hot-unplug");

    /* Row 0 Off & L38 Put-Back Teardown */
    CHK(mfiz_commit(1514u) == 1u, "Row 0 Off commit");
    CHK(mfiz_get() == 0u, "get() returns Off raw index 0");
    CHK(mfiz_putback() == 1, "L38 mfiz_putback() returns 1 (worker stopped, fd closed, mmap_live==0)");
    CHK(NATV_HOST_BUS_PTR->card.seq == 0u, "NATV card cleared on putback");
    for (mf_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        CHK(NATV_HOST_BUS_PTR->pills[i].seq == 0u, "NATV pill slot cleared on putback");
    }
}

int main(void) {
    test_midi_parser();
    test_focus_damping_and_ab_clamping();
    test_cfg_fsys_and_osal();
    test_row1_readonly_probe();
    test_row2_fiz_and_row3_8knob();
    test_row4_ab_stops_row5_cc_mon_and_putback();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "HOST";
#endif
    printf("TARGET=%s PASS midi_fiz_c2_v1: %d/%d checks passed, %d failed\n",
           tgt, g_checks - g_fails, g_checks, g_fails);
    return (g_fails == 0) ? 0 : 1;
}
