/*
 * cinema_lab_block.c — Wave 28: Unified Two-Group "Cinema Lab" Hub PIC Labelizer Block
 *                      (installed into Container 0x008 +0x20 cond() @ 0x05acd2e8)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Strictly 100% RAM-Only, 0 NVRAM, 0 RX cave, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 .data/.bss/.got/.rela.
 * Synthesizes crisp runtime 0x01xxxxxx text IDs via libObj.so ResourceManager::makeText:
 *   - "Cinema Lab: Video"      -> 0x051dfbc4 (Tab 0 G01 title, gid=63, 13 items <= 18)
 *   - "Cinema Lab: Tools"      -> 0x051dfea4 (Tab 0 G02 title, gid=65, 15 items <= 18, incl. RAW NR Stack + Ghost & Spot IRE)
 *   - "Cinema Lab"             -> 0x05acd2c8 (Container 0x008 title, capped at 18 children <= 18)
 *   - "All Cinema & Film Mods" -> 0x05acd2cc (Container 0x008 help)
 *
 * Wave 28/30 real-silicon SEGV fix: Sony's 3rd-column Menu Group List View (x24 @ appFw 0x180dcac)
 * uses hard-coded 20-element fixed arrays. Splitting 28 Cinema Lab leaves into two My Menu
 * groups (G01=13 + G02=15, both <= 18) and capping Container cid=0x008 at stock 18 children eliminates all >20 overflow!
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);

#ifndef CLAB_INLINE_HOST_POOL
#include "cinema_lab_pool.h"
#endif

#define CLAB_N_G01_ITEMS     17u
#define CLAB_N_G02_ITEMS     18u
#define CLAB_N_G03_ITEMS     13u
#define CLAB_N_G04_ITEMS     18u
#define CLAB_N_CONT_CHILDREN 18u
#define CLAB_N_CHILDREN      (CLAB_N_G01_ITEMS + CLAB_N_G02_ITEMS + CLAB_N_G03_ITEMS + CLAB_N_G04_ITEMS)

_Static_assert(CLAB_N_G01_ITEMS <= 18u,     "Tab 0 G01 must stay <= 18 items (Sony x24 20-item array cap)");
_Static_assert(CLAB_N_G02_ITEMS <= 18u,     "Tab 0 G02 must stay <= 18 items (Sony x24 20-item array cap)");
_Static_assert(CLAB_N_G03_ITEMS <= 18u,     "Tab 0 G03 must stay <= 18 items (Sony x24 20-item array cap)");
_Static_assert(CLAB_N_G04_ITEMS <= 18u,     "Tab 0 G04 must stay <= 18 items (Sony x24 20-item array cap)");
_Static_assert(CLAB_N_CONT_CHILDREN <= 18u, "Container cid=0x008 must stay <= 18 children (stock cap)");

/* 64-byte Level 37 PIC block header at offset 0x00 of pb_block (matches readcheck.c & scope_osd ABI) */
struct clab_hdr {
    u32 magic, version;        /* +0x00: CLAB_MAGIC ('CLAB'), +0x04: 3 (Wave 28 two-group split) */
    u64 base;                  /* +0x08: appFw.so load base */
    u64 data;                  /* +0x10: 4 KB RW anonymous data page */
    u32 e_cond;                /* +0x18: 0x40 (clab_cond) */
    u32 n_children;            /* +0x1c: 66 total across G01 (17) + G02 (18) + G03 (13) + G04 (18) */
    u32 pad[8];                /* +0x20..+0x3f */
};

_Static_assert(sizeof(struct clab_hdr) == 0x40u, "clab_hdr must be 64 bytes");

/*
 * First 6 u32 words match standard Level 36 dw[0..5] summary layout:
 *   dw[0]: calls, dw[1]: ok_labels, dw[2]: retries, dw[3]: n_children, dw[4]: label_state, dw[5]: title_id
 */
struct clab_data {
    volatile u32 calls;        /* dw[0] +0x00 */
    volatile u32 ok_labels;    /* dw[1] +0x04 */
    volatile u32 retries;      /* dw[2] +0x08 */
    volatile u32 n_children;   /* dw[3] +0x0c */
    volatile u32 label;        /* dw[4] +0x10: 0=uninit, 1=ok, 2=bad_libobj, 3=no_table, 4=bad_slot, 5=write_err, 9=busy */
    volatile u32 label_id;     /* dw[5] +0x14: synthesized 0x01xxxxxx "Cinema Lab" text ID */
    volatile u32 help_id;      /* dw[6] +0x18: synthesized 0x01xxxxxx help text ID */
    volatile u32 g01_id;       /* dw[7] +0x1c: synthesized 0x01xxxxxx "Cinema Lab: Video" text ID */
    volatile u32 g02_id;       /* dw[8] +0x20: synthesized 0x01xxxxxx "Cinema Lab: Tools" text ID */
    volatile u32 g03_id;       /* dw[9]  +0x24: synthesized 0x01xxxxxx "Cinema Lab: Pro Lab" text ID */
    volatile u32 g04_id;       /* dw[10] +0x28: synthesized 0x01xxxxxx "Cinema Lab: Frontier" text ID */
    u64 rec_title[2];          /* libObj mktext RecordPtr (16 B) */
    u64 rec_help[2];           /* libObj mktext RecordPtr (16 B) */
    u64 rec_g01[2];            /* libObj mktext RecordPtr (16 B) */
    u64 rec_g02[2];            /* libObj mktext RecordPtr (16 B) */
    u64 rec_g03[2];            /* libObj mktext RecordPtr (16 B) */
    u64 rec_g04[2];            /* libObj mktext RecordPtr (16 B) */
};

_Static_assert(sizeof(struct clab_data) <= 4096u, "clab_data fits in 4 KB page");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct clab_hdr H = {
    CLAB_MAGIC, 3u, 0UL, 0UL, 0x40u, CLAB_N_CHILDREN, { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct clab_data *)H.data)

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[]  = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]    __attribute__((aligned(8))) = "/proc/self/mem";
    static const char s_title[] = "Cinema Lab";
    static const char s_help[]  = "All Cinema & Film Mods";
    static const char s_g01[]   = "Cinema Lab: Video";
    static const char s_g02[]   = "Cinema Lab: Tools";
    static const char s_g03[]   = "Cinema Lab: Pro Lab";
    static const char s_g04[]   = "Cinema Lab: Frontier";

    volatile struct clab_data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) {
        /* Dynamic PLT GOT not yet linked (e.g. static mmap harness Phase 1) -> safe retry later */
        d->retries++;
        return 0u;
    }

    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) {
        /* ResourceManager not initialized yet (e.g., QEMU Phase 1) -> allow clean retry later! */
        d->retries++;
        return 0u;
    }

    u32 cur_g01   = *(const volatile u32 *)(H.base + CLAB_TAB0_G01_TITLE_VA);
    u32 cur_g02   = *(const volatile u32 *)(H.base + CLAB_TAB0_G02_TITLE_VA);
    u32 cur_g03   = *(const volatile u32 *)(H.base + CLAB_TAB0_G03_TITLE_VA);
    u32 cur_g04   = *(const volatile u32 *)(H.base + CLAB_TAB0_G04_TITLE_VA);
    u32 cur_ctit  = *(const volatile u32 *)(H.base + CLAB_CONT_TITLE_VA);
    u32 cur_chelp = *(const volatile u32 *)(H.base + CLAB_CONT_HELP_VA);
    if (!(cur_g01   == 0u || cur_g01 == CLAB_CONT_TITLE_STOCK || (cur_g01   >> 24u) == 1u)) return 4u;
    if (!(cur_g02   == 0u || cur_g02 == CLAB_CONT_TITLE_STOCK || (cur_g02   >> 24u) == 1u)) return 4u;
    if (!(cur_g03   == 0u || cur_g03 == CLAB_CONT_TITLE_STOCK || (cur_g03   >> 24u) == 1u)) return 4u;
    if (!(cur_g04   == 0u || cur_g04 == CLAB_CONT_TITLE_STOCK || (cur_g04   >> 24u) == 1u)) return 4u;
    if (!(cur_ctit  == CLAB_CONT_TITLE_STOCK                  || (cur_ctit  >> 24u) == 1u)) return 4u;
    if (!(cur_chelp == CLAB_CONT_HELP_STOCK                   || (cur_chelp >> 24u) == 1u)) return 4u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    int id_title = mk((void *)table, s_title, (void *)&d->rec_title[0]);
    int id_help  = mk((void *)table, s_help,  (void *)&d->rec_help[0]);
    int id_g01   = mk((void *)table, s_g01,   (void *)&d->rec_g01[0]);
    int id_g02   = mk((void *)table, s_g02,   (void *)&d->rec_g02[0]);
    int id_g03   = mk((void *)table, s_g03,   (void *)&d->rec_g03[0]);
    int id_g04   = mk((void *)table, s_g04,   (void *)&d->rec_g04[0]);
    if (id_title == -1 || ((u32)id_title >> 24u) != 1u ||
        id_help  == -1 || ((u32)id_help  >> 24u) != 1u ||
        id_g01   == -1 || ((u32)id_g01   >> 24u) != 1u ||
        id_g02   == -1 || ((u32)id_g02   >> 24u) != 1u ||
        id_g03   == -1 || ((u32)id_g03   >> 24u) != 1u ||
        id_g04   == -1 || ((u32)id_g04   >> 24u) != 1u) {
        return 3u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    volatile u32 vt = (u32)id_title;
    volatile u32 vh = (u32)id_help;
    volatile u32 v1 = (u32)id_g01;
    volatile u32 v2 = (u32)id_g02;
    volatile u32 v3 = (u32)id_g03;
    volatile u32 v4 = (u32)id_g04;
    u32 code = 1u;
    if (sc4(68, fd, (long)&v1, 4, (long)(H.base + CLAB_TAB0_G01_TITLE_VA)) != 4 ||
        sc4(68, fd, (long)&v2, 4, (long)(H.base + CLAB_TAB0_G02_TITLE_VA)) != 4 ||
        sc4(68, fd, (long)&v3, 4, (long)(H.base + CLAB_TAB0_G03_TITLE_VA)) != 4 ||
        sc4(68, fd, (long)&v4, 4, (long)(H.base + CLAB_TAB0_G04_TITLE_VA)) != 4 ||
        sc4(68, fd, (long)&vt, 4, (long)(H.base + CLAB_CONT_TITLE_VA))     != 4 ||
        sc4(68, fd, (long)&vh, 4, (long)(H.base + CLAB_CONT_HELP_VA))      != 4) {
        code = 5u;
    }
    sc1(57, fd);
    if (code == 1u) {
        d->label_id = (u32)id_title;
        d->help_id  = (u32)id_help;
        d->g01_id   = (u32)id_g01;
        d->g02_id   = (u32)id_g02;
        d->g03_id   = (u32)id_g03;
        d->g04_id   = (u32)id_g04;
        d->ok_labels++;
    }
    return code;
}
#else
extern struct clab_data g_clab_host_data;
#define DATA() (&g_clab_host_data)
extern u32 clab_host_label_init(void);
static u32 label_init_once(void) { return clab_host_label_init(); }
#endif

/* Pinned at pb_block + 0x40 (.text.1cond): Container 0x008 +0x20 cond() -> always returns 1 (visible). */
#ifndef HOST_TEST
__attribute__((section(".text.1cond"), used))
#endif
u32 clab_cond(void) {
    volatile struct clab_data *d = DATA();
    d->calls++;
    d->n_children = CLAB_N_CHILDREN;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_init_once();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}
