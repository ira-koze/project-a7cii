/*
 * test_usb_audio_mic_v1.c -- Host x86_64 (Ubuntu GCC -Werror) + WSL2 QEMU AArch64 (cortex-a53)
 *                            Unit & Full State-Machine Integration Tests for `usb_audio_mic_c2_v1`.
 *
 * Tests:
 *   1. Exact Ver. 2.01 ALSA PCM ioctl numbers & LP64 struct sizes/offsets
 *   2. `/proc/asound/cards` & `/proc/modules` parsers (DJI Mic 2, Rode Wireless Pro, Zoom F3, dummy ignore)
 *   3. UAC2 S24_3LE, S32_LE, S24_LE, S16_LE (stereo & mono) pure-integer decoding
 *   4. Dual-Mono Safety (-6 dB) channel ratio & bit-exact symmetry
 *   5. +6 dB Gain + Pure-Integer Soft Peak Limiter (monotonicity, linear below -1.16 dBFS, zero wraparound)
 *   6. Pure-Integer dBFS Meter accuracy across full 16-bit range + clip detection
 *   7. 44.1 kHz -> 48.0 kHz integer linear resampler continuity & frame count ratio
 *   8. Full `usb_audio_mic_block.c` worker & callback state machine:
 *      - Row 1 non-invasive RO Probe (0 finit_module calls!)
 *      - Row 2 48 kHz Stereo S24_3LE -> exact 1536-frame 0x1800-B `BTAB` ring writes + heartbeat
 *      - Row 3 Dual-Mono Safety (-6 dB) L/R verification inside `BTAB` ring
 *      - Row 4 Gain +6 dB soft limiter saturation verification inside `BTAB` ring
 *      - Row 5 Test Meter live dBFS + CLIP! UXMB toast emission (no BTAB enable!)
 *      - EPIPE XRUN recovery + ENODEV unplug fallback -> `bt_enable == 0` + toast
 *      - Row 0 Off & L38 `umic_putback()` clean drain (`worker_state == 0`, `alsa_fd_open == 0`, `mmap_live == 0`)!
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

struct natv_bus;
extern volatile struct natv_bus g_mock_natv;
#define NATV_HOST_BUS_PTR (&g_mock_natv)

#include "usb_audio_mic_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); g_fail++; } \
} while (0)

/* =========================================================================
 * Mock Host/QEMU Environment for `usb_audio_mic_block.c`
 * ========================================================================= */
struct umic_hdr  g_umic_hdr;
struct umic_data g_umic_data;
volatile struct natv_bus g_mock_natv;
static void (*g_mock_on_read_iter)(int iter) = NULL;
static int g_mock_skip_worker_spawn = 0;

static u8                  g_mock_mbox_page[4096] __attribute__((aligned(4096)));
#define g_mock_mbox        (*(struct btab_mailbox *)(g_mock_mbox_page + BTAB_MBOX_PAGE_REL))
static u8                  g_mock_ring[BTAB_RING_BYTES] __attribute__((aligned(4096)));
static u64                 g_mock_cntvct = 1000000ULL;
static u32                 g_mock_now_ms = 1000u;
static int                 g_mock_btab_present = 1;
static int                 g_mock_fail_dmm_resolve = 0;
static int                 g_mock_fail_dmm_alloc = 0; /* 1=return 0, 2=return unaligned */
static int                 g_mock_fail_ring_mmap = 0;
static int                 g_mock_devmem_opens = 0;
static int                 g_mock_devmem_closes = 0;
static int                 g_mock_mmap_cnt = 0;
static int                 g_mock_munmap_cnt = 0;
static int                 g_mock_dmm_alloc_cnt = 0;
static int                 g_mock_dmm_free_cnt = 0;
static int                 g_mock_kmod_loaded = 0;
static int                 g_mock_ko_loads = 0;
static int                 g_mock_drop_calls = 0;
static int                 g_mock_prepare_calls = 0;
static int                 g_mock_hw_accept_fmt = (int)UMIC_PCM_FORMAT_S24_3LE;
static u32                 g_mock_hw_accept_ch  = 2u;
static u32                 g_mock_hw_accept_rate = 48000u;
static int                 g_mock_read_iter = 0;
static int                 g_mock_read_limit = 8;
static int                 g_mock_inject_epipe_at = -1;
static int                 g_mock_inject_enodev_at = -1;
static i32                 g_mock_sample_l = 12000;
static i32                 g_mock_sample_r = -6000;
static char                g_mock_cards_txt[512];
static char                g_mock_mods_txt[512];
static int                 g_mock_pcm_node_exists = 1;
static char                g_last_toasts[8][48];
static int                 g_toast_count = 0;

/* Synthetic FD tags */
#define FD_TAG_MODS   100
#define FD_TAG_CARDS  101
#define FD_TAG_KMOD   200
#define FD_TAG_PCM    300
#define FD_TAG_DEVMEM 400
static u32 g_fd_read_off[4];

static int check_pure_ascii_v(const volatile char *s, size_t max_len) {
    size_t i = 0;
    while (i < max_len && s[i] != '\0') {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
        i++;
    }
    return i < max_len;
}

static const volatile struct natv_pill *find_natv_pill(natv_u32 src_id) {
    for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_mock_natv.pills[i].seq != 0u && g_mock_natv.pills[i].src_id == src_id) {
            return &g_mock_natv.pills[i];
        }
    }
    return NULL;
}

static void mock_reset(void) {
    memset(&g_umic_hdr,      0, sizeof(g_umic_hdr));
    memset(&g_umic_data,     0, sizeof(g_umic_data));
    memset((void *)&g_mock_natv, 0, sizeof(g_mock_natv));
    g_mock_on_read_iter = NULL;
    g_mock_skip_worker_spawn = 0;
    memset(g_mock_mbox_page, 0, sizeof(g_mock_mbox_page));
    memset(g_mock_ring,      0, sizeof(g_mock_ring));
    memset(g_last_toasts,    0, sizeof(g_last_toasts));
    g_umic_hdr.magic   = UMIC_MAGIC;
    g_umic_hdr.version = UMIC_VERSION;
    g_mock_mbox.magic   = BTAB_MAGIC;
    g_mock_mbox.version = BTAB_VERSION;
    g_mock_cntvct = 1000000ULL;
    g_mock_now_ms = 1000u;
    g_mock_btab_present = 1;
    g_mock_fail_dmm_resolve = 0;
    g_mock_fail_dmm_alloc = 0;
    g_mock_fail_ring_mmap = 0;
    g_mock_devmem_opens = 0;
    g_mock_devmem_closes = 0;
    g_mock_mmap_cnt = 0;
    g_mock_munmap_cnt = 0;
    g_mock_dmm_alloc_cnt = 0;
    g_mock_dmm_free_cnt = 0;
    g_mock_kmod_loaded = 0;
    g_mock_ko_loads = 0;
    g_mock_drop_calls = 0;
    g_mock_prepare_calls = 0;
    g_mock_hw_accept_fmt = (int)UMIC_PCM_FORMAT_S24_3LE;
    g_mock_hw_accept_ch  = 2u;
    g_mock_hw_accept_rate = 48000u;
    g_mock_read_iter = 0;
    g_mock_read_limit = 14;
    g_mock_inject_epipe_at = -1;
    g_mock_inject_enodev_at = -1;
    g_mock_sample_l = 12000;
    g_mock_sample_r = -6000;
    g_mock_pcm_node_exists = 1;
    g_toast_count = 0;
    strcpy(g_mock_cards_txt,
           " 0 [MIC2           ]: USB-Audio - DJI MIC 2\n"
           "                      DJI Technology DJI MIC 2 at usb-xhci-hcd.0.auto-1, full speed\n");
    strcpy(g_mock_mods_txt, "xhci_hcd 169136 1 xhci_plat_hcd\nusb_portMonitor 44872 0\n");
}

u64  umic_host_cntvct(void) { g_mock_cntvct += 10000ULL; return g_mock_cntvct; }
u64  umic_host_cntfrq(void) { return 24000000ULL; }
u32  umic_host_now_ms(void) { g_mock_now_ms += 100u; return g_mock_now_ms; }
void umic_host_sleep_ms(u32 ms) { g_mock_now_ms += ms; }

struct umic_scratch *umic_host_alloc_scratch(volatile struct umic_data *d) {
    struct umic_scratch *sc = (struct umic_scratch *)calloc(1, sizeof(*sc));
    if (sc && d) d->mmap_live++;
    return sc;
}
void umic_host_free_scratch(volatile struct umic_data *d, struct umic_scratch *sc) {
    if (sc) {
        free(sc);
        if (d && d->mmap_live > 0u) d->mmap_live--;
    }
}

i64 umic_host_open(const char *path, i64 flags) {
    (void)flags;
    if (strcmp(path, "/proc/modules") == 0) {
        g_fd_read_off[0] = 0u;
        return FD_TAG_MODS;
    }
    if (strcmp(path, "/proc/asound/cards") == 0) {
        g_fd_read_off[1] = 0u;
        return FD_TAG_CARDS;
    }
    if (strncmp(path, "/usr/kmod/", 10) == 0) {
        return FD_TAG_KMOD;
    }
    if (strcmp(path, "/dev/mem") == 0) {
        g_mock_devmem_opens++;
        return FD_TAG_DEVMEM;
    }
    if (strcmp(path, "/dev/snd/pcmC0D0c") == 0 && g_mock_pcm_node_exists) {
        return FD_TAG_PCM;
    }
    return -2; /* -ENOENT */
}

i64 umic_host_read(int fd, void *buf, u32 len) {
    const char *src = NULL;
    u32 *offp = NULL;
    if (fd == FD_TAG_MODS)  { src = g_mock_mods_txt;  offp = &g_fd_read_off[0]; }
    if (fd == FD_TAG_CARDS) { src = g_mock_cards_txt; offp = &g_fd_read_off[1]; }
    if (!src) return -9;
    u32 slen = (u32)strlen(src);
    if (*offp >= slen) return 0;
    u32 avail = slen - *offp;
    if (avail > len) avail = len;
    memcpy(buf, src + *offp, avail);
    *offp += avail;
    return (i64)avail;
}

static void encode_mock_sample(u8 *dst, u32 fmt, i32 s16_val) {
    if (fmt == UMIC_PCM_FORMAT_S16_LE) {
        u16 u = (u16)(i16)s16_val;
        dst[0] = (u8)(u & 0xFFu);
        dst[1] = (u8)(u >> 8u);
    } else if (fmt == UMIC_PCM_FORMAT_S24_3LE) {
        i32 s24 = s16_val << 8;
        u32 u = (u32)s24;
        dst[0] = (u8)(u & 0xFFu);
        dst[1] = (u8)((u >> 8u) & 0xFFu);
        dst[2] = (u8)((u >> 16u) & 0xFFu);
    } else if (fmt == UMIC_PCM_FORMAT_S24_LE) {
        i32 s24 = s16_val << 8;
        u32 u = (u32)s24 & 0x00FFFFFFu;
        dst[0] = (u8)(u & 0xFFu);
        dst[1] = (u8)((u >> 8u) & 0xFFu);
        dst[2] = (u8)((u >> 16u) & 0xFFu);
        dst[3] = 0u;
    } else if (fmt == UMIC_PCM_FORMAT_S32_LE) {
        i32 s32 = s16_val << 16;
        u32 u = (u32)s32;
        dst[0] = (u8)(u & 0xFFu);
        dst[1] = (u8)((u >> 8u) & 0xFFu);
        dst[2] = (u8)((u >> 16u) & 0xFFu);
        dst[3] = (u8)((u >> 24u) & 0xFFu);
    }
}

i64 umic_host_ioctl(int fd, u64 req, void *arg) {
    if (fd != FD_TAG_PCM) return -9;
    if (req == UMIC_SNDRV_PCM_IOCTL_PVERSION) {
        *(u32 *)arg = 0x0002000Eu;
        return 0;
    }
    if (req == UMIC_SNDRV_PCM_IOCTL_HW_PARAMS) {
        struct umic_snd_pcm_hw_params *hw = (struct umic_snd_pcm_hw_params *)arg;
        u32 fmt_bit = (u32)g_mock_hw_accept_fmt;
        int fmt_ok = (hw->masks[UMIC_HW_PARAM_FORMAT].bits[fmt_bit >> 5u] & (1u << (fmt_bit & 31u))) != 0u;
        u32 ch   = hw->intervals[UMIC_HW_PARAM_CHANNELS - UMIC_HW_PARAM_FIRST_INTERVAL].min;
        u32 rate = hw->intervals[UMIC_HW_PARAM_RATE - UMIC_HW_PARAM_FIRST_INTERVAL].min;
        if (fmt_ok && ch == g_mock_hw_accept_ch && rate == g_mock_hw_accept_rate) {
            hw->intervals[UMIC_HW_PARAM_PERIOD_SIZE - UMIC_HW_PARAM_FIRST_INTERVAL].min = 256u;
            hw->intervals[UMIC_HW_PARAM_BUFFER_SIZE - UMIC_HW_PARAM_FIRST_INTERVAL].min = 1024u;
            return 0;
        }
        return -22; /* -EINVAL */
    }
    if (req == UMIC_SNDRV_PCM_IOCTL_SW_PARAMS) return 0;
    if (req == UMIC_SNDRV_PCM_IOCTL_PREPARE)   { g_mock_prepare_calls++; return 0; }
    if (req == UMIC_SNDRV_PCM_IOCTL_START)     return 0;
    if (req == UMIC_SNDRV_PCM_IOCTL_DROP)      { g_mock_drop_calls++; return 0; }
    if (req == UMIC_SNDRV_PCM_IOCTL_READI_FRAMES) {
        struct umic_snd_xferi *xf = (struct umic_snd_xferi *)arg;
        if (g_mock_read_iter == g_mock_inject_epipe_at) {
            g_mock_read_iter++;
            return -UMIC_ERRNO_EPIPE;
        }
        if (g_mock_read_iter == g_mock_inject_enodev_at) {
            g_mock_read_iter++;
            g_umic_data.shutdown = 1u; /* stop worker cleanly after unplug handling */
            return -UMIC_ERRNO_ENODEV;
        }
        if (g_mock_on_read_iter) {
            g_mock_on_read_iter(g_mock_read_iter);
        }
        g_mock_read_iter++;
        if (g_mock_read_iter >= g_mock_read_limit) {
            g_umic_data.shutdown = 1u;
        }
        u32 nfr = (u32)xf->frames;
        u32 bps = umic_format_bytes_per_sample((u32)g_mock_hw_accept_fmt);
        u8 *out = (u8 *)xf->buf;
        for (u32 f = 0u; f < nfr; f++) {
            encode_mock_sample(out + f * bps * g_mock_hw_accept_ch, (u32)g_mock_hw_accept_fmt, g_mock_sample_l);
            if (g_mock_hw_accept_ch == 2u) {
                encode_mock_sample(out + f * bps * 2u + bps, (u32)g_mock_hw_accept_fmt, g_mock_sample_r);
            }
        }
        xf->result = (i64)nfr;
        return 0;
    }
    return -22;
}

void umic_host_close(int fd) {
    if (fd == FD_TAG_DEVMEM) g_mock_devmem_closes++;
}
int umic_host_load_ko_fd(int fd) {
    (void)fd;
    g_mock_ko_loads++;
    g_mock_kmod_loaded = 1;
    return 1;
}
int umic_host_btab_probe_ro(void) { return g_mock_btab_present; }

static u64 mock_dmm_alloc(u32 size, u32 *handle) {
    (void)size;
    if (g_mock_fail_dmm_alloc == 1) return 0ULL;
    g_mock_dmm_alloc_cnt++;
    if (handle) *handle = 0x55AA1234u;
    if (g_mock_fail_dmm_alloc == 2) return 0x450000123ULL; /* unaligned -> must free & rollback! */
    return 0x450000000ULL;
}

static u64 mock_dmm_free(u32 handle) {
    (void)handle;
    g_mock_dmm_free_cnt++;
    return 0ULL;
}

int umic_host_resolve_sencore_dmm(volatile struct umic_data *d, dmm_alloc_t *out_alloc, dmm_free_t *out_free) {
    (void)d;
    if (g_mock_fail_dmm_resolve) return 0;
    *out_alloc = mock_dmm_alloc;
    *out_free  = mock_dmm_free;
    return 1;
}

u64 umic_host_devmem_mmap(i64 fd, u64 phys, u64 len) {
    if (fd != FD_TAG_DEVMEM) return 0ULL;
    if (len == 4096ULL && phys == BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE) {
        if (!g_mock_btab_present) return 0ULL;
        g_mock_mmap_cnt++;
        return (u64)(uintptr_t)g_mock_mbox_page;
    }
    if (len == (u64)BTAB_RING_BYTES && phys == 0x450000000ULL) {
        if (g_mock_fail_ring_mmap) return 0ULL;
        g_mock_mmap_cnt++;
        return (u64)(uintptr_t)g_mock_ring;
    }
    return 0ULL;
}

void umic_host_devmem_munmap(u64 addr, u64 len) {
    (void)addr; (void)len;
    g_mock_munmap_cnt++;
}
int umic_host_spawn_worker(void) {
    if (g_mock_skip_worker_spawn) return 1;
    /* Run worker synchronously inside host test harness */
    (void)umic_worker_main(NULL);
    return 1;
}
void umic_host_post_toast(volatile struct umic_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (d) {
        strncpy((char *)d->last_toast, msg, sizeof(d->last_toast) - 1u);
        d->last_toast[sizeof(d->last_toast) - 1u] = '\0';
        d->toasts_posted++;
    }
    if (g_toast_count < 8) {
        strncpy(g_last_toasts[g_toast_count], msg, 47u);
        g_last_toasts[g_toast_count][47] = '\0';
        g_toast_count++;
    }
}

/* =========================================================================
 * Unit Test Suites
 * ========================================================================= */
static void test_alsa_abi_and_parsers(void) {
    CHECK(UMIC_SNDRV_PCM_IOCTL_PVERSION     == 0x80044100UL, "PVERSION exact Ver. 2.01 ioctl");
    CHECK(UMIC_SNDRV_PCM_IOCTL_HW_PARAMS    == 0xC2604111UL, "HW_PARAMS exact Ver. 2.01 ioctl");
    CHECK(UMIC_SNDRV_PCM_IOCTL_SW_PARAMS    == 0xC0884113UL, "SW_PARAMS exact Ver. 2.01 ioctl");
    CHECK(UMIC_SNDRV_PCM_IOCTL_PREPARE      == 0x00004140UL, "PREPARE exact Ver. 2.01 ioctl");
    CHECK(UMIC_SNDRV_PCM_IOCTL_DROP         == 0x00004143UL, "DROP exact Ver. 2.01 ioctl");
    CHECK(UMIC_SNDRV_PCM_IOCTL_READI_FRAMES == 0x80184151UL, "READI_FRAMES exact Ver. 2.01 ioctl");

    const char *cards =
        " 0 [Dummy          ]: Dummy - Dummy 1\n"
        "                      Dummy 1\n"
        " 1 [WirelessPRO    ]: USB-Audio - RODE Wireless PRO RX\n"
        "                      RODE Microphones RODE Wireless PRO RX at usb-xhci-hcd.0.auto-1\n";
    u32 best = 99u, is_usb = 0u;
    char nm[20];
    u32 cnt = umic_parse_asound_cards(cards, (u32)strlen(cards), &best, &is_usb, nm);
    CHECK(cnt == 2u, "parsed 2 ALSA cards");
    CHECK(best == 1u && is_usb == 1u, "selected USB-Audio card 1 over Dummy card 0");
    CHECK(strcmp(nm, "WirelessPRO") == 0, "extracted short card name");

    const char *mods = "soundcore 13936 1 snd\nsnd_usb_audio 220360 0\n";
    CHECK(umic_proc_modules_has(mods, (u32)strlen(mods), "snd-usb-audio") == 1, "hyphen/underscore module match");
    CHECK(umic_proc_modules_has(mods, (u32)strlen(mods), "xhci_hcd") == 0, "absent module returns 0");
}

static void test_uac2_decode_limiter_and_meter(void) {
    /* Test S24_3LE, S32_LE, S24_LE, S16_LE decoding */
    u8 buf24_3[12];
    encode_mock_sample(buf24_3 + 0, UMIC_PCM_FORMAT_S24_3LE, 16000);
    encode_mock_sample(buf24_3 + 3, UMIC_PCM_FORMAT_S24_3LE, -8000);
    encode_mock_sample(buf24_3 + 6, UMIC_PCM_FORMAT_S24_3LE, 24000);
    encode_mock_sample(buf24_3 + 9, UMIC_PCM_FORMAT_S24_3LE, -24000);
    i16 out[4];
    struct umic_dsp_stats st;
    u32 n = umic_decode_and_process_frames(buf24_3, 2u, UMIC_PCM_FORMAT_S24_3LE, 2u, UMIC_MODE_STEREO_48K, out, &st);
    CHECK(n == 2u && out[0] == 16000 && out[1] == -8000 && out[2] == 24000 && out[3] == -24000,
          "S24_3LE stereo exact decode");
    CHECK(st.peak_l == 24000u && st.peak_r == 24000u && st.clip_samples == 0u, "S24_3LE peak stats");

    /* S32_LE mono -> Dual-Mono Safety (-6 dB): L=0dB, R=-6dB exact half amplitude */
    u8 buf32[8];
    encode_mock_sample(buf32 + 0, UMIC_PCM_FORMAT_S32_LE, 20000);
    encode_mock_sample(buf32 + 4, UMIC_PCM_FORMAT_S32_LE, -18000);
    n = umic_decode_and_process_frames(buf32, 2u, UMIC_PCM_FORMAT_S32_LE, 1u, UMIC_MODE_DUAL_SAFETY, out, &st);
    CHECK(n == 2u && out[0] == 20000 && out[1] == 10000, "S32_LE mono dual-mono safety +20000 -> R=+10000 (-6dB)");
    CHECK(out[2] == -18000 && out[3] == -9000,           "S32_LE mono dual-mono safety -18000 -> R=-9000 (-6dB)");

    /* +6 dB Gain + Soft Peak Limiter monotonicity & no wraparound */
    CHECK(umic_soft_limit_s16(0) == 0, "limiter 0");
    CHECK(umic_soft_limit_s16(28672) == 28672 && umic_soft_limit_s16(-28672) == -28672, "limiter linear up to knee");
    i32 prev = 28672;
    int mono_ok = 1;
    for (i32 x = 29000; x <= 120000; x += 2500) {
        i32 y = (i32)umic_soft_limit_s16(x);
        if (y < prev || y > 32767) mono_ok = 0;
        prev = y;
    }
    CHECK(mono_ok && prev > 32000 && prev <= 32767, "soft peak limiter monotonic & bounded <= 32767");
    CHECK((i32)umic_soft_limit_s16(-100000) < -32000 && (i32)umic_soft_limit_s16(-100000) >= -32767, "soft limiter negative symmetry");
    CHECK((i32)umic_soft_limit_s16(-2147483647 - 1) <= -32700 && (i32)umic_soft_limit_s16(-2147483647 - 1) >= -32767, "soft limiter INT32_MIN safe");

    /* Pure-integer dBFS meter checks */
    CHECK(umic_peak_to_dbfs_abs(32767u) == 0u,  "full scale = 0 dBFS");
    CHECK(umic_peak_to_dbfs_abs(16384u) == 6u,  "half scale = -6 dBFS");
    CHECK(umic_peak_to_dbfs_abs(8192u)  == 12u, "quarter scale = -12 dBFS");
    CHECK(umic_peak_to_dbfs_abs(4096u)  == 18u, "1/8 scale = -18 dBFS");
    CHECK(umic_peak_to_dbfs_abs(0u)     == 96u, "silence = -96 dBFS");

    /* 44.1 kHz -> 48.0 kHz resampler ratio check (~48000/44100 = 1.0884x) */
    struct umic_resamp_44_48 rs;
    umic_zero(&rs, (u32)sizeof(rs));
    i16 in44[441 * 2];
    i16 out48[520 * 2];
    for (u32 i = 0u; i < 441u; i++) {
        in44[i * 2u + 0u] = (i16)(i * 20u);
        in44[i * 2u + 1u] = (i16)(-(i32)(i * 10u));
    }
    u32 out_n = umic_resample_44k_to_48k(&rs, in44, 441u, out48, 520u);
    CHECK(out_n >= 478u && out_n <= 482u, "44.1k->48k produces ~480 frames per 441 input frames");
}

static void test_state_machine_and_btab(void) {
    /* 1. Row 1: Non-Invasive Read-Only Probe (must NOT call finit_module!) */
    mock_reset();
    CHECK(umic_avail() == 0u && g_umic_data.label == 1u, "avail returns 0 (Sony ABI ENABLED) and initializes labels");
    CHECK(umic_cond() == 1u, "cond returns 1 (VISIBLE)");
    (void)umic_set(UMIC_MODE_PROBE);
    (void)umic_commit(5202u);
    CHECK(g_mock_ko_loads == 0, "Row 1 Probe is 100% RO (0 kmod loads!)");
    CHECK((g_umic_data.probe_flags & (UMIC_PF_KMOD_FILE | UMIC_PF_ASOUND_CARDS | UMIC_PF_USB_CARD_FOUND | UMIC_PF_PCM_CAP_NODE | UMIC_PF_BTAB_READY))
          == (UMIC_PF_KMOD_FILE | UMIC_PF_ASOUND_CARDS | UMIC_PF_USB_CARD_FOUND | UMIC_PF_PCM_CAP_NODE | UMIC_PF_BTAB_READY),
          "Row 1 Probe detects kmod, USB card, PCM node, and BTAB");
    CHECK(g_umic_data.mmap_live == 0u && g_umic_data.worker_state == UMIC_WORKER_STOPPED, "Probe frees scratch & stops cleanly");
    CHECK(umic_get() == UMIC_MODE_OFF, "One-shot probe returns UI to Off");

    /* 2. Row 2: 48 kHz Stereo S24_3LE -> BTAB 0x40146BF00 ring injection (2+ slots -> bt_enable=1!) */
    mock_reset();
    g_mock_read_limit = 13; /* 13 * 256 = 3,328 frames -> 2 full 1,536-frame BTAB slots! */
    g_mock_sample_l = 14000;
    g_mock_sample_r = -7000;
    (void)umic_commit(5203u);
    CHECK(g_mock_ko_loads >= 9, "Active capture loads missing ALSA+snd-usb-audio kmods");
    CHECK(g_umic_data.slots_pushed == 2u, "2 exact 1536-frame (0x1800 B) slots pushed into BTAB ring");
    CHECK(g_mock_mbox.bt_wp == BTAB_SLOT_BYTES * 2u, "BTAB bt_wp advanced by 2 * 0x1800 B");
    const i16 *ring_s16 = (const i16 *)g_mock_ring;
    CHECK(ring_s16[0] == 14000 && ring_s16[1] == -7000 && ring_s16[3070] == 14000 && ring_s16[3071] == -7000,
          "BTAB ring contains exact decoded stereo S24_3LE samples");
    CHECK(g_umic_data.mmap_live == 0u && g_umic_data.alsa_fd_open == 0u && g_mock_drop_calls >= 1,
          "Clean worker exit drops & closes ALSA FD and unmaps scratch");
    CHECK(g_mock_mbox.bt_enable == 0u, "BTAB disabled cleanly on exit");

    /* 3. Row 3: Dual-Mono Safety (-6 dB) -> verify L=0dB & R=-6dB in BTAB ring! */
    mock_reset();
    g_mock_hw_accept_fmt = (int)UMIC_PCM_FORMAT_S32_LE;
    g_mock_hw_accept_ch  = 1u;
    g_mock_sample_l      = 22000;
    g_mock_read_limit    = 13;
    (void)umic_commit(5204u);
    CHECK(g_umic_data.slots_pushed == 2u, "Dual-Mono Safety pushed 2 BTAB slots");
    CHECK(ring_s16[0] == 22000 && ring_s16[1] == 11000, "Dual-Mono Safety ring L=+22000, R=+11000 (-6dB)");

    /* 4. Row 4: +6 dB Gain w/ Soft Limiter -> 24000*2 = 48000 smoothly soft-limited < 32767! */
    mock_reset();
    g_mock_hw_accept_fmt = (int)UMIC_PCM_FORMAT_S16_LE;
    g_mock_hw_accept_ch  = 2u;
    g_mock_sample_l      = 24000;
    g_mock_sample_r      = -24000;
    g_mock_read_limit    = 7; /* 7 * 256 = 1,792 -> 1 slot */
    (void)umic_commit(5205u);
    CHECK(g_umic_data.slots_pushed == 1u, "Gain +6 dB pushed 1 slot");
    CHECK(ring_s16[0] > 31500 && ring_s16[0] <= 32767 && ring_s16[1] < -31500 && ring_s16[1] >= -32767,
          "Gain +6 dB soft limiter clamps 48000 smoothly without wraparound");

    /* 5. Row 5: Test Meter -> live UXMB dBFS + CLIP! warning without engaging BTAB */
    mock_reset();
    g_mock_sample_l   = 32600;
    g_mock_sample_r   = 16384;
    g_mock_read_limit = 5;
    (void)umic_commit(5206u);
    CHECK(g_umic_data.slots_pushed == 0u && g_umic_data.avcam_linked == 0u, "Test Meter does not touch BTAB");
    CHECK(g_umic_data.clip_events > 0u, "Test Meter recorded clipping events");
    CHECK(strstr((const char *)g_umic_data.last_toast, "CLIP!") != NULL, "Test Meter emitted CLIP! UXMB toast");

    /* 6. EPIPE XRUN recovery + ENODEV unplug fallback */
    mock_reset();
    g_mock_inject_epipe_at  = 2;
    g_mock_inject_enodev_at = 5;
    g_mock_read_limit       = 20;
    (void)umic_commit(5203u);
    CHECK(g_umic_data.xrun_count == 1u && g_mock_prepare_calls >= 2, "EPIPE triggered XRUN recovery via PREPARE");
    CHECK(strstr((const char *)g_umic_data.last_toast, "UNPLUGGED") != NULL, "ENODEV emitted UNPLUGGED toast");
    CHECK(g_umic_data.alsa_fd_open == 0u && g_mock_mbox.bt_enable == 0u, "ENODEV closed FD & disabled BTAB");

    /* 7. L38 Put-Back hook clears mode/ui_mode and sets shutdown=1 */
    g_umic_data.req_mode = UMIC_MODE_STEREO_48K;
    g_umic_data.ui_mode  = UMIC_MODE_STEREO_48K;
    g_umic_data.shutdown = 0u;
    umic_putback();
    CHECK(g_umic_data.shutdown == 1u && umic_get() == UMIC_MODE_OFF, "L38 umic_putback cleanly resets to Off");
}

static void test_avcam_acquire_failure_cleanup(void) {
    /* Regression for transactional umic_avcam_acquire() rollback on DMM/mmap failures:
     * MUST NOT leave partial io->mbox/devmem_fd/mbox_map_base, MUST NOT report fake
     * UMIC_HUD_F_BTAB_LIVE, MUST NOT clobber an active peer's (bt_mic) BTAB mailbox,
     * and MUST allow a clean subsequent retry once DMM succeeds! */
    const u64 PEER_RING_PHYS = 0x41234000ULL;
    const u32 PEER_MAGIC     = 0x4D494342u; /* 'BCIM' active peer */

    /* Case A: umic_resolve_sencore_dmm fails */
    mock_reset();
    g_mock_mbox.bt_enable    = 1u;
    g_mock_mbox.bt_ring_phys = PEER_RING_PHYS;
    g_mock_mbox.ap_magic     = PEER_MAGIC;
    g_mock_fail_dmm_resolve  = 1;

    struct umic_worker_io io;
    memset(&io, 0, sizeof(io));
    io.pcm_fd = -1; io.devmem_fd = -1;
    CHECK(umic_avcam_acquire(&g_umic_data, &io) == 0, "acquire fails cleanly when DMM resolve fails");
    CHECK(io.mbox == NULL && io.mbox_map_base == 0ULL && io.devmem_fd == -1 && io.ring_va == NULL,
          "DMM resolve failure leaves io completely clean (no dangling mbox/fd/map)");
    CHECK(g_mock_devmem_opens == 1 && g_mock_devmem_closes == 1 &&
          g_mock_mmap_cnt == 1 && g_mock_munmap_cnt == 1,
          "DMM resolve failure closes /dev/mem FD and unmaps 4 KB mbox page");
    umic_publish_hud(&g_umic_data, &io, UMIC_MODE_STEREO_48K, 0u, 0u, 0u);
    CHECK((g_umic_data.hud.flags & UMIC_HUD_F_BTAB_LIVE) == 0u,
          "DMM resolve failure does not report fake UMIC_HUD_F_BTAB_LIVE");
    umic_avcam_release(&io);
    CHECK(g_mock_mbox.bt_enable == 1u && g_mock_mbox.bt_ring_phys == PEER_RING_PHYS &&
          g_mock_mbox.ap_magic == PEER_MAGIC,
          "DMM resolve failure + teardown NEVER clobbers active peer BTAB mailbox");

    /* Case B1: fn_dmm_alloc returns 0 */
    mock_reset();
    g_mock_mbox.bt_enable    = 1u;
    g_mock_mbox.bt_ring_phys = PEER_RING_PHYS;
    g_mock_fail_dmm_alloc    = 1;
    memset(&io, 0, sizeof(io));
    io.pcm_fd = -1; io.devmem_fd = -1;
    CHECK(umic_avcam_acquire(&g_umic_data, &io) == 0, "acquire fails cleanly when DMM alloc returns 0");
    CHECK(io.mbox == NULL && io.mbox_map_base == 0ULL && io.devmem_fd == -1 &&
          g_mock_devmem_opens == g_mock_devmem_closes && g_mock_mmap_cnt == g_mock_munmap_cnt,
          "DMM alloc=0 failure rolls back 4 KB mbox mmap and /dev/mem FD");
    umic_avcam_release(&io);
    CHECK(g_mock_mbox.bt_enable == 1u && g_mock_mbox.bt_ring_phys == PEER_RING_PHYS,
          "DMM alloc=0 failure + teardown preserves active peer BTAB");

    /* Case B2: fn_dmm_alloc returns unaligned phys -> must call fn_dmm_free AND rollback! */
    mock_reset();
    g_mock_mbox.bt_enable    = 1u;
    g_mock_mbox.bt_ring_phys = PEER_RING_PHYS;
    g_mock_fail_dmm_alloc    = 2;
    memset(&io, 0, sizeof(io));
    io.pcm_fd = -1; io.devmem_fd = -1;
    CHECK(umic_avcam_acquire(&g_umic_data, &io) == 0, "acquire rejects unaligned DMM phys");
    CHECK(g_mock_dmm_alloc_cnt == 1 && g_mock_dmm_free_cnt == 1 &&
          g_mock_devmem_opens == g_mock_devmem_closes && g_mock_mmap_cnt == g_mock_munmap_cnt &&
          io.mbox == NULL && io.devmem_fd == -1,
          "unaligned DMM phys frees handle, unmaps 4 KB mbox, and closes /dev/mem");

    /* Case C: ring mmap fails -> frees DMM handle, unmaps 4 KB mbox, closes /dev/mem, preserves peer! */
    mock_reset();
    g_mock_mbox.bt_enable    = 1u;
    g_mock_mbox.bt_ring_phys = PEER_RING_PHYS;
    g_mock_fail_ring_mmap    = 1;
    memset(&io, 0, sizeof(io));
    io.pcm_fd = -1; io.devmem_fd = -1;
    CHECK(umic_avcam_acquire(&g_umic_data, &io) == 0, "acquire fails cleanly when ring mmap fails");
    CHECK(g_mock_dmm_alloc_cnt == 1 && g_mock_dmm_free_cnt == 1 &&
          g_mock_devmem_opens == 1 && g_mock_devmem_closes == 1 &&
          g_mock_mmap_cnt == 1 && g_mock_munmap_cnt == 1 &&
          io.mbox == NULL && io.mbox_map_base == 0ULL && io.devmem_fd == -1 && io.ring_va == NULL,
          "ring mmap failure rolls back DMM handle + mbox mmap + /dev/mem FD cleanly");
    umic_avcam_release(&io);
    CHECK(g_mock_mbox.bt_enable == 1u && g_mock_mbox.bt_ring_phys == PEER_RING_PHYS,
          "ring mmap failure + teardown preserves active peer BTAB");

    /* Case D: Retry succeeds cleanly once failure clears, then release frees all resources! */
    g_mock_fail_ring_mmap = 0;
    CHECK(umic_avcam_acquire(&g_umic_data, &io) == 1, "subsequent acquire retry succeeds cleanly");
    CHECK(io.mbox != NULL && io.ring_va != NULL && io.devmem_fd >= 0, "retry populates io atomically");
    umic_publish_hud(&g_umic_data, &io, UMIC_MODE_STEREO_48K, 0u, 0u, 0u);
    CHECK((g_umic_data.hud.flags & UMIC_HUD_F_BTAB_LIVE) != 0u, "HUD reports BTAB_LIVE once acquired");
    umic_avcam_release(&io);
    CHECK(io.mbox == NULL && io.ring_va == NULL && io.devmem_fd == -1 &&
          g_mock_devmem_opens == g_mock_devmem_closes &&
          g_mock_mmap_cnt == g_mock_munmap_cnt &&
          g_mock_dmm_alloc_cnt == g_mock_dmm_free_cnt,
          "clean release balances every open/close, mmap/munmap, and dmm_alloc/dmm_free");
}

static int g_natv_saw_live_strip = 0;
static int g_natv_saw_minimized_pill = 0;
static u32 g_natv_live_ml = 0u, g_natv_live_mr = 0u, g_natv_live_aux = 0u;

static void natv_stream_probe_cb(int iter) {
    if (iter == 2) {
        /* After iter 1 decoded S16_LE 48kHz stereo L=16384 (-6dB -> 90), R=8192 (-12dB -> 80) */
        if (g_mock_natv.card.seq > 0u &&
            g_mock_natv.card.src_id == NATV_SRC_USB_MIC &&
            g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM &&
            g_mock_natv.card.flags == (NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU) &&
            g_mock_natv.card.accent == NATV_ACCENT_TEAL &&
            strstr((const char *)g_mock_natv.card.line1, "USB-C 48KHZ 16B * LIVE") != NULL &&
            strcmp((const char *)g_mock_natv.card.hints, "[MENU] MINIMIZE") == 0 &&
            check_pure_ascii_v(g_mock_natv.card.title, NATV_TITLE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line1, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line2, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.hints, NATV_HINTS_CAP)) {
            g_natv_saw_live_strip = 1;
            g_natv_live_ml  = g_mock_natv.card.meter_l;
            g_natv_live_mr  = g_mock_natv.card.meter_r;
            g_natv_live_aux = g_mock_natv.card.meter_aux;
        }
        /* Simulate [MENU] press via menu_icons_ux key router */
        (void)natv_clear_card(&g_mock_natv, NATV_SRC_USB_MIC);
        (void)natv_push_action(&g_mock_natv, NATV_SRC_USB_MIC, NATV_KEY_MENU);
    } else if (iter == 5) {
        /* Card must stay cleared, corner pill "USB-C 48K" (NATV_PF_SHOW_REC) active while streaming! */
        const volatile struct natv_pill *p = find_natv_pill(NATV_SRC_USB_MIC);
        if (g_mock_natv.card.seq == 0u && p != NULL &&
            p->flags == NATV_PF_SHOW_REC &&
            strcmp((const char *)p->text, "USB-C 48K") == 0 &&
            check_pure_ascii_v(p->text, NATV_PILL_TEXT_CAP)) {
            g_natv_saw_minimized_pill = 1;
        }
    }
}

static void test_natv_card_pill_and_teardown(void) {
    /* 1. Live streaming STRIP_BOTTOM card -> [MENU] minimize to "USB-C 48K" pill -> clean worker exit */
    mock_reset();
    g_natv_saw_live_strip = 0;
    g_natv_saw_minimized_pill = 0;
    g_natv_live_ml = g_natv_live_mr = g_natv_live_aux = 0u;
    g_mock_hw_accept_fmt  = (int)UMIC_PCM_FORMAT_S16_LE;
    g_mock_hw_accept_ch   = 2u;
    g_mock_hw_accept_rate = 48000u;
    g_mock_sample_l       = 16384; /* -6 dBFS -> meter 90 */
    g_mock_sample_r       = 8192;  /* -12 dBFS -> meter 80 */
    g_mock_read_limit     = 14;    /* 14 * 256 = 3584 -> 2 BTAB slots! */
    g_mock_on_read_iter   = natv_stream_probe_cb;
    (void)umic_commit(5203u);

    CHECK(g_natv_saw_live_strip == 1, "NATV STRIP_BOTTOM published live with USB-C 48KHZ 16B * LIVE & [MENU] MINIMIZE");
    CHECK(g_natv_live_ml == 90u && g_natv_live_mr == 80u && g_natv_live_aux == 90u,
          "NATV live L/R dB meters (90/80) & -6 dB safety tick (90) exact");
    CHECK(g_natv_saw_minimized_pill == 1, "NATV_KEY_MENU minimized strip to corner pill 'USB-C 48K' (NATV_PF_SHOW_REC)");
    CHECK(g_umic_data.slots_pushed == 2u, "Live BTAB streaming continued uninterrupted while minimized to pill");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) == NULL,
          "Worker shutdown cleared both NATV card & pill");

    /* 2. Row 0 Off clears BOTH active card AND active pill */
    mock_reset();
    g_mock_skip_worker_spawn = 1;
    CHECK(umic_commit(5203u) == 1u, "commit Row 2 opens NATV card");
    CHECK(g_mock_natv.card.seq > 0u && g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM, "card active on enable");
    CHECK(umic_commit(5201u) == 1u, "Row 0 Off");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) == NULL, "Row 0 Off cleared card");

    CHECK(umic_commit(5204u) == 1u, "commit Row 3 opens card");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_USB_MIC, NATV_KEY_MENU);
    umic_natv_poll_keys(&g_umic_data, 48000u);
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) != NULL, "MENU published pill");
    CHECK(umic_commit(5201u) == 1u, "Row 0 Off from minimized pill");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) == NULL, "Row 0 Off cleared pill");

    /* 3. L38 umic_putback() clears BOTH active card AND active pill */
    CHECK(umic_commit(5205u) == 1u, "commit Row 4 opens card");
    CHECK(g_mock_natv.card.seq > 0u, "card active before L38 putback");
    umic_putback();
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) == NULL, "L38 putback cleared card");

    g_umic_data.shutdown = 0u;
    CHECK(umic_commit(5206u) == 1u, "commit Row 5 opens card");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_USB_MIC, NATV_KEY_MENU);
    umic_natv_poll_keys(&g_umic_data, 48000u);
    CHECK(find_natv_pill(NATV_SRC_USB_MIC) != NULL, "pill active before L38 putback");
    umic_putback();
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_USB_MIC) == NULL, "L38 putback cleared pill");
}

int main(void) {
    test_alsa_abi_and_parsers();
    test_uac2_decode_limiter_and_meter();
    test_avcam_acquire_failure_cleanup();
    test_state_machine_and_btab();
    test_natv_card_pill_and_teardown();
#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "x86_64";
#endif
    printf("TARGET=%s usb_audio_mic_v1: %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
