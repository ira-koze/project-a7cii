/*
 * mlut_usb_uploader.c — Wave 15 Track 3: Single-Shot Freestanding AArch64 USB .cube Loader
 *                       Template ELF (`libJit_mlut_usb_template.so`, DT_SONAME=libJit.so, <= 65,520 B)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Stamped in-place by `push_mlut_cube.py` with a compiled 48,128 B (0xbc00) IPSX hardware binary,
 * 63-char display name, slot index (0..15), flags (--go / Display LUT), and IEEE CRC32.
 *
 * Runtime behavior inside im.elf (via dlopen("/tmp/jiritsu/libJit.so")):
 *   - 100% volatile RAM-only: 0 NAND writes, 0 NVRAM writes, 0 libc imports, 0 LSE atomics.
 *   - Writes one status report to `/tmp_wbshd/readcheck_result.txt` (O_CREAT|O_EXCL).
 *   - Pooled mode (mlut_ram_c2_v1 loaded at 0x059eca18): copies IPSX binary + name into the
 *     16-slot anonymous mmap RAM pool (lazily allocating it if needed), marks label dirty,
 *     and optionally live-activates via mlut_ram's e_activate_slot (DMM + PID 0x4155 + Toast).
 *   - Standalone mode (--go without mlut_ram_c2_v1 loaded): directly allocates/reuses Sony's
 *     DMM pool 0x62a, calls lut_copy_to_dmm (0x30210c8), updates pure-RAM Select/Display LUT,
 *     and fires PID 0x4155 (0x34cfac8) + SetVfxMlutParam (0x34c6418) for instant next-vsync output!
 */

#define MLUT_NO_LABELS 1
#include "mlut_ram_abi.h"
#include "mlut_ram_pool.h"

#ifndef TEST_ROOT
#define TEST_ROOT ""
#endif
#define RESULT_PATH TEST_ROOT "/tmp_wbshd/readcheck_result.txt"

typedef void (*prop_notify_t)(u32 prop_id);
typedef u32  (*lut_mem_alloc_t)(void);
typedef u32  (*lut_copy_dmm_t)(const struct appfw_lut_buf *buf);
typedef void (*ipc_set_user_t)(const struct appfw_set_user_lut_in *in, u32 *out_err);
typedef void (*mpr_set_vfx_t)(const struct appfw_set_vfx_mlut_in *in, u32 *out_err);
typedef u32  (*activate_slot_t)(u32 slot_idx, u32 ensure_disp_on);

/* Patchable 48,256 B payload materialized in .rodata (byte 0 != 0 prevents .bss placement!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".rodata.mlut_payload"), aligned(64), used))
#else
__attribute__((aligned(64), used))
#endif
static const volatile struct mlut_usb_payload PAYLOAD = {
    MLUT_USB_MAGIC,
    MLUT_ABI_VERSION,
    0u,
    MLUT_USB_FLAG_GO | MLUT_USB_FLAG_DISP_ON,
    0u,
    { 0x50544C4Du, 0x31565355u, 0x42554321u }, /* unique template signature words */
    "MLUT_TEMPLATE_PLACEHOLDER_V1",
    { 0x57u }, /* non-zero initializer forces full 48,128 B into .rodata */
    { 0u }
};

/* ------------------------------------------------------------------ AArch64 Raw Syscalls */
#define NR_openat    56L
#define NR_close     57L
#define NR_read      63L
#define NR_write     64L
#define NR_pread64   67L
#define NR_munmap   215L
#define NR_mmap     222L

#define AT_FDCWD   (-100L)
#define F_RDONLY     0L
#define F_NEW       (1L | 0x40L | 0x80L) /* O_WRONLY | O_CREAT | O_EXCL */
#define DMB_ISH()   __asm__ volatile("dmb ish" ::: "memory")

static inline i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a;
    register i64 x1 __asm__("x1") = b;
    register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d;
    register i64 x4 __asm__("x4") = e;
    register i64 x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static i64 sys_open(const char *p, i64 flags, i64 mode) { return sc(NR_openat, AT_FDCWD, (i64)p, flags, mode, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)             { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n)      { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_pread(int fd, void *b, u64 n, u64 off)   { return sc(NR_pread64, fd, (i64)b, (i64)n, (i64)off, 0, 0); }
static i64 sys_close(int fd)                            { return sc(NR_close, fd, 0, 0, 0, 0, 0); }

/* ------------------------------------------------------------------ Result File Output */
static int g_fd = -1;

static void out_raw(const void *b, u64 n) {
    if (g_fd < 0) return;
    const u8 *p = (const u8 *)b;
    while (n) {
        i64 w = sys_write(g_fd, p, n);
        if (w <= 0) { g_fd = -1; return; }
        p += w; n -= (u64)w;
    }
}

static void out_s(const char *s) {
    u64 n = 0u;
    while (s[n]) n++;
    out_raw(s, n);
}

static void out_u(u64 v) {
    char t[24];
    int i = 23;
    t[i] = 0;
    do { t[--i] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    out_s(t + i);
}

static void out_x(u64 v) {
    static const char d[] = "0123456789abcdef";
    char t[19];
    t[0] = '0'; t[1] = 'x';
    int pos = 2;
    int started = 0;
    for (int s = 60; s >= 0; s -= 4) {
        u32 nib = (u32)((v >> s) & 0xfu);
        if (nib || started || s == 0) {
            t[pos++] = d[nib];
            started = 1;
        }
    }
    t[pos] = 0;
    out_s(t);
}

/* ------------------------------------------------------------------ Helpers */
static u32 crc32_ieee(const u8 *p, u64 n) {
    u32 crc = 0xFFFFFFFFu;
    for (u64 i = 0u; i < n; i++) {
        crc ^= (u32)p[i];
        for (u32 b = 0u; b < 8u; b++) {
            crc = (crc >> 1u) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static void zero_b(void *dst, u64 n) {
    u8 *p = (u8 *)dst;
    for (u64 i = 0u; i < n; i++) p[i] = 0u;
}

static void copy_b(void *dst, const void *src, u64 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u64 i = 0u; i < n; i++) d[i] = s[i];
}

static int parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0u;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    *pp = p;
    *out = v;
    return n;
}

static u64 find_appfw_base(void) {
    static const char want[] = "/appFw.so";
    u64 w = sizeof(want) - 1u;
    u8 buf[2048];
    char line[512];
    u64 n = 0u;
    int over = 0;
    u64 found_base = 0u;

    i64 fd = sys_open(TEST_ROOT "/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0u;

    for (;;) {
        i64 r = sys_read((int)fd, buf, sizeof(buf));
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') {
                if (n + 1u < sizeof(line)) line[n++] = c;
                else over = 1;
                continue;
            }
            line[n] = 0;
            if (!over && !found_base && n >= w) {
                int match = 1;
                for (u64 k = 0u; k < w; k++) {
                    if (line[n - w + k] != want[k]) { match = 0; break; }
                }
                if (match) {
                    const char *p = line;
                    u64 lo = 0u, hi = 0u, foff = 1u;
                    if (parse_hex(&p, &lo) && *p++ == '-' && parse_hex(&p, &hi) && *p++ == ' ') {
                        for (int k = 0; k < 4 && *p; k++) p++;
                        if (*p++ == ' ' && parse_hex(&p, &foff) && foff == 0u && hi > lo) {
                            found_base = lo;
                        }
                    }
                }
            }
            n = 0u; over = 0;
        }
    }
    sys_close((int)fd);
    return found_base;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 nwords) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < nwords; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

static void set_ram_prop_standalone(u64 base, u32 prop_id, u32 val) {
    u64 val_off = 0UL, shad_off = 0UL, inh_off = 0UL, fn_off = 0UL;
    const u32 *g_fn = 0;
    if (prop_id == MLUT_PROP_DISP_LUT_ID) {
        val_off = MLUT_OFF_DISP_LUT_VAL; shad_off = MLUT_OFF_DISP_LUT_SHAD;
        inh_off = MLUT_OFF_DISP_LUT_INH; fn_off   = MLUT_FN_DISP_LUT_VAL;
        g_fn    = G_DISP_LUT_FN;
    } else if (prop_id == MLUT_PROP_SEL_LUT_ID) {
        val_off = MLUT_OFF_SEL_LUT_VAL; shad_off = MLUT_OFF_SEL_LUT_SHAD;
        inh_off = MLUT_OFF_SEL_LUT_INH; fn_off   = MLUT_FN_SEL_LUT_VAL;
        g_fn    = G_SEL_LUT_FN;
    } else {
        return;
    }
    if (!prologue_ok(base, fn_off, g_fn, 5u)) return;

    volatile u32 *vptr = (volatile u32 *)(base + val_off);
    u32 prev = __atomic_load_n(vptr, __ATOMIC_ACQUIRE);
    u64 shad_va = *(const volatile u64 *)(base + shad_off);
    if (shad_va >= 0x10000ULL && shad_va < 0xffffffffffff0000ULL && (shad_va & 3ULL) == 0ULL) {
        volatile u32 *sptr = (volatile u32 *)shad_va;
        if (__atomic_load_n(sptr, __ATOMIC_ACQUIRE) == prev) {
            __atomic_store_n(sptr, val, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(vptr, val, __ATOMIC_RELEASE);
    DMB_ISH();

    if (*(const volatile u8 *)(base + inh_off) != 0u) return;
    if (*(const volatile u8 *)(base + MLUT_OFF_PROP_READY1) == 0u) return;
    if (*(const volatile u8 *)(base + MLUT_OFF_PROP_READY2) == 0u) return;
    if (*(const volatile u64 *)(base + MLUT_OFF_PROP_BUCKETS) == 0UL) return;
    u64 obs_map = *(const volatile u64 *)(base + MLUT_OFF_PROP_OBSMAP);
    if (!obs_map || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return;
    if (!prologue_ok(base, MLUT_FN_PROP_NOTIFY1, G_PROP_NOTIFY1, 6u)) return;
    if (!prologue_ok(base, MLUT_FN_PROP_NOTIFY2, G_PROP_NOTIFY2, 2u)) return;

    ((prop_notify_t)(base + MLUT_FN_PROP_NOTIFY1))(prop_id);
    ((prop_notify_t)(base + MLUT_FN_PROP_NOTIFY2))(prop_id);
}

static void post_upload_toast(volatile struct mlut_data *d, u64 base, u32 slot_idx) {
    static const char pfx[] = "USB LUT -> RAM #";
    u32 pos = 0u;
    for (u32 i = 0u; pfx[i] != '\0' && pos < 30u; i++) d->toast_text[pos++] = pfx[i];
    u32 num = slot_idx + 1u;
    if (num >= 10u) d->toast_text[pos++] = (char)('0' + (num / 10u));
    d->toast_text[pos++] = (char)('0' + (num % 10u));
    d->toast_text[pos] = '\0';
    d->toast_accent = MLUT_ACCENT_TEAL;
    d->toast_dur_ms = MLUT_TOAST_NORM_MS;
    DMB_ISH();
    __atomic_fetch_add(&d->toast_seq, 1u, __ATOMIC_RELEASE);

    /* Wake xpan_stills redraw if guarded */
    if (prologue_ok(base, MLUT_FN_DRAW_STATE_B, G_DRAW_STATE_B, 7u) &&
        *(const volatile u64 *)(base + MLUT_GOT_DRAW_STATE_B) == base + MLUT_OFF_DRAW_STATE_B) {
        volatile u32 *dsb = (volatile u32 *)(base + MLUT_OFF_DRAW_STATE_B);
        u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
        while (cur > 1u && cur <= 3u) {
            if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
        }
    }
}

/* ------------------------------------------------------------------ Main Uploader Logic */
static void run_uploader(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    g_fd = (int)fd;

    out_s("mlut_usb_uploader 1 (Wave 15 Track 3, 100% volatile RAM)\n");

    /* Optimization barrier prevents Clang from constant-folding template PAYLOAD fields! */
    const volatile struct mlut_usb_payload *pl_v = &PAYLOAD;
    __asm__ volatile("" : "+r"(pl_v));
    const struct mlut_usb_payload *pl = (const struct mlut_usb_payload *)pl_v;
    u32 pl_magic = pl_v->magic;
    u32 pl_ver   = pl_v->version;
    u32 pl_slot  = pl_v->slot_idx;
    u32 pl_flags = pl_v->flags;
    u32 pl_crc   = pl_v->payload_crc32;
    if (pl_magic != MLUT_USB_MAGIC || pl_ver != MLUT_ABI_VERSION || pl_slot >= MLUT_MAX_SLOTS) {
        out_s("!! INVALID PAYLOAD HEADER magic="); out_x(pl_magic);
        out_s(" ver="); out_u(pl_ver); out_s(" slot="); out_u(pl_slot); out_s("\n");
        goto done;
    }

    u32 got_crc = crc32_ieee((const u8 *)pl->name, 64u + MLUT_IPSX_BIN_SIZE);
    if (got_crc != pl_crc) {
        out_s("!! PAYLOAD CRC32 MISMATCH got="); out_x(got_crc);
        out_s(" exp="); out_x(pl_crc); out_s("; nothing written\n");
        goto done;
    }

    u64 base = find_appfw_base();
    if (!base) {
        out_s("!! appFw.so not found in /proc/self/maps; nothing written\n");
        goto done;
    }
    const volatile u8 *eh = (const volatile u8 *)base;
    if (eh[0] != 0x7fu || eh[1] != 'E' || eh[2] != 'L' || eh[3] != 'F') {
        out_s("!! appFw.so ELF magic mismatch at "); out_x(base); out_s("\n");
        goto done;
    }
    if (!prologue_ok(base, MLUT_FN_MEM_ALLOC, G_MEM_ALLOC, 6u) ||
        !prologue_ok(base, MLUT_FN_COPY_TO_DMM, G_COPY_TO_DMM, 6u) ||
        !prologue_ok(base, MLUT_FN_IPC_SET_USER, G_IPC_SET_USER, 6u) ||
        !prologue_ok(base, MLUT_FN_MPR_SET_VFX, G_MPR_SET_VFX, 6u)) {
        out_s("!! appFw.so Ver. 2.01 MLUT prologue guard failed; nothing written\n");
        goto done;
    }

    char clean_name[64];
    u32 nlen = 0u;
    while (nlen < 63u && pl->name[nlen] != '\0') { clean_name[nlen] = pl->name[nlen]; nlen++; }
    clean_name[nlen] = '\0';
    if (nlen == 0u) { clean_name[0] = 'L'; clean_name[1] = 'U'; clean_name[2] = 'T'; clean_name[3] = '\0'; }

    u32 slot = pl_slot;
    u32 do_go = (pl_flags & MLUT_USB_FLAG_GO) ? 1u : 0u;
    u32 disp_on = (pl_flags & MLUT_USB_FLAG_DISP_ON) ? 1u : 0u;

    /* Probe whether mlut_ram_c2_v1 is loaded (via safe pread64 on /proc/self/mem) */
    int pooled = 0;
    u64 blk = 0u;
    struct mlut_hdr hdr;
    zero_b(&hdr, sizeof(hdr));
    i64 pm = sys_open(TEST_ROOT "/proc/self/mem", F_RDONLY, 0);
    if (pm >= 0) {
        u64 avail_fn = 0u;
        if (sys_pread((int)pm, &avail_fn, 8u, base + MLUT_LEAF_VA + 0xa8UL) == 8 && avail_fn > 0x10040UL) {
            u64 cand = avail_fn - 0x40UL;
            if ((cand & 0xfffUL) == 0UL &&
                sys_pread((int)pm, &hdr, sizeof(hdr), cand) == (i64)sizeof(hdr) &&
                hdr.magic == MLUT_HDR_MAGIC && hdr.version == MLUT_ABI_VERSION &&
                hdr.base == base && hdr.data >= 0x10000UL && (hdr.data & 0xfffUL) == 0UL &&
                hdr.e_avail == 0x40u && hdr.e_activate_slot >= 0x40u && hdr.e_activate_slot < 0x10000u) {
                pooled = 1;
                blk = cand;
            }
        }
        sys_close((int)pm);
    }

    if (pooled) {
        volatile struct mlut_data *d = (volatile struct mlut_data *)hdr.data;
        u64 p = __atomic_load_n(&d->pool_ptr, __ATOMIC_ACQUIRE);
        struct mlut_ram_pool *pool = 0;
        if (p >= 0x10000UL) {
            struct mlut_ram_pool *ex = (struct mlut_ram_pool *)p;
            if (ex->magic == MLUT_POOL_MAGIC && ex->version == MLUT_ABI_VERSION) pool = ex;
        }
        if (!pool) {
            i64 m = sc(NR_mmap, 0, (i64)sizeof(struct mlut_ram_pool), 3, 0x22, -1, 0);
            if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000UL) {
                out_s("!! mmap volatile RAM pool failed\n");
                goto done;
            }
            struct mlut_ram_pool *cand = (struct mlut_ram_pool *)m;
            cand->magic = MLUT_POOL_MAGIC;
            cand->version = MLUT_ABI_VERSION;
            cand->valid_mask = 0u;
            cand->active_slot = MLUT_SLOT_NONE;
            cand->upload_count = 0u;
            DMB_ISH();
            u64 zero = 0u;
            if (__atomic_compare_exchange_n(&d->pool_ptr, &zero, (u64)cand, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                pool = cand;
            } else {
                sc(NR_munmap, m, (i64)sizeof(struct mlut_ram_pool), 0, 0, 0, 0);
                pool = (struct mlut_ram_pool *)__atomic_load_n(&d->pool_ptr, __ATOMIC_ACQUIRE);
            }
        }
        if (!pool || pool->magic != MLUT_POOL_MAGIC) {
            out_s("!! RAM pool invalid\n");
            goto done;
        }

        copy_b(pool->slots[slot], pl->ipsx_bin, MLUT_IPSX_BIN_SIZE);
        zero_b(pool->names[slot], 64u);
        copy_b(pool->names[slot], clean_name, nlen);
        DMB_ISH();

        __atomic_fetch_or(&pool->valid_mask, (1u << slot), __ATOMIC_RELEASE);
        pool->upload_count++;
        d->valid_mask = pool->valid_mask;
        __atomic_fetch_or(&d->label_dirty_mask, (1u << slot), __ATOMIC_RELEASE);

        u32 act = 0u;
        if (do_go) {
            act = ((activate_slot_t)(blk + hdr.e_activate_slot))(slot, disp_on);
        } else {
            post_upload_toast(d, base, slot);
        }

        out_s("DONE: MLUT mode=pooled slot="); out_u(slot + 1u);
        out_s(" name="); out_s(clean_name);
        out_s(" go="); out_u(do_go);
        out_s(" activated="); out_u(act);
        out_s(" valid_mask="); out_x(pool->valid_mask);
        out_s(" ok="); out_u((!do_go || act) ? 1u : 0u);
        out_s("\n");
        goto done;
    }

    /* Standalone mode (mlut_ram_c2_v1 not loaded) */
    if (!do_go) {
        out_s("!! MLUT mode=standalone requires --go (or load mlut_ram_c2_v1 first)\n");
        goto done;
    }

    u64 p0 = *(const volatile u64 *)(base + MLUT_PTR_DMM_SLOT0);
    u64 p1 = *(const volatile u64 *)(base + MLUT_PTR_DMM_SLOT1);
    if (p0 < 0x10000UL || p1 < 0x10000UL) {
        out_s("!! DMM handle pointers NULL\n");
        goto done;
    }
    if (*(const volatile u32 *)(p0 + 4UL) == 0u || *(const volatile u32 *)(p1 + 4UL) == 0u) {
        (void)((lut_mem_alloc_t)(base + MLUT_FN_MEM_ALLOC))();
    }
    u32 dmm_h0 = *(const volatile u32 *)(p0 + 4UL);
    u32 dmm_h1 = *(const volatile u32 *)(p1 + 4UL);
    if (dmm_h0 == 0u || dmm_h1 == 0u) {
        out_s("!! lut_memory_alloc failed\n");
        goto done;
    }

    struct appfw_lut_buf lbuf;
    lbuf.size = MLUT_IPSX_BIN_SIZE;
    lbuf.pad  = 0u;
    lbuf.ptr  = (u8 *)pl->ipsx_bin;
    if ((((lut_copy_dmm_t)(base + MLUT_FN_COPY_TO_DMM))(&lbuf) & 0xffu) == 0u) {
        out_s("!! lut_copy_to_dmm failed\n");
        goto done;
    }

    u32 sel_val = 3u + slot;
    set_ram_prop_standalone(base, MLUT_PROP_SEL_LUT_ID, sel_val);
    if (disp_on) set_ram_prop_standalone(base, MLUT_PROP_DISP_LUT_ID, MLUT_DISP_LUT_ON);

    struct appfw_set_user_lut_in ipc_in;
    zero_b(&ipc_in, sizeof(ipc_in));
    ipc_in.user_idx    = slot;
    ipc_in.pool_id     = MLUT_DMM_POOL_ID;
    ipc_in.dmm_handle  = dmm_h1;
    ipc_in.l3d_off     = 0u;
    ipc_in.l3d_size    = MLUT_IPSX_SRAM_SIZE;
    ipc_in.reg_off     = MLUT_IPSX_REG_OFF;
    ipc_in.reg_size    = MLUT_IPSX_REG_SIZE;
    ipc_in.is_ipsx_bin = 1u;
    copy_b(ipc_in.name, clean_name, nlen);
    u32 ipc_err = 0u;
    ((ipc_set_user_t)(base + MLUT_FN_IPC_SET_USER))(&ipc_in, &ipc_err);

    struct appfw_set_vfx_mlut_in vfx_in;
    vfx_in.select_lut = sel_val;
    vfx_in.dmm_handle = dmm_h1;
    vfx_in.l3d_off    = 0u;
    vfx_in.zero_pad   = 0u;
    vfx_in.l3d_size   = MLUT_IPSX_SRAM_SIZE;
    vfx_in.reg_off    = MLUT_IPSX_REG_OFF;
    vfx_in.reg_size   = MLUT_IPSX_REG_SIZE;
    u32 vfx_err = 0u;
    ((mpr_set_vfx_t)(base + MLUT_FN_MPR_SET_VFX))(&vfx_in, &vfx_err);

    out_s("DONE: MLUT mode=standalone slot="); out_u(slot + 1u);
    out_s(" name="); out_s(clean_name);
    out_s(" go=1 activated="); out_u(ipc_err == 0u ? 1u : 0u);
    out_s(" ipc_err="); out_u(ipc_err);
    out_s(" vfx_err="); out_u(vfx_err);
    out_s(" ok="); out_u(ipc_err == 0u ? 1u : 0u);
    out_s("\n");

done:
    if (g_fd >= 0) sys_close(g_fd);
    g_fd = -1;
}

__attribute__((constructor))
static void mlut_usb_uploader_ctor(void) {
    run_uploader();
}
