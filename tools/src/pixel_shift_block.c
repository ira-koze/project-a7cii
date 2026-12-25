/*
 * pixel_shift_block.c — Wave 21.3 / Wave 32.3: 100% Volatile Zero-NVRAM & Suspend-to-RAM Safe
 *                       Native Sony Pixel Shift Multi Shooting (`pixel_shift_c2_v1`)
 *                       Freestanding PIC AArch64 runtime block (Levels 36/37/38, 36 B RX cave, 0 NVRAM, 0 LSE, 0 ADRP)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Menu Placement:
 *   - Native Sony Home: MENU > Shooting > Drive Mode > Pixel Shift Multi Shooting (MID 0x130, leaf 0x05a3c338)
 *   - All 3 native rows (Off / On: 4 Shots / On: 16 Shots @ 0x059f0810..0x059f0a37)
 *     + all 18 native interval sub-rows (Shortest..30s for 4-shot @ 0x05a79f40 & 16-shot @ 0x05a83580) unlocked!
 *   - CP (cpapp-b.bin) PID 0x40ee (PID_SET_TRINITY_MODE) & CaptureManager IBIS stepping are 100% live in stock 2.01!
 *   - Zero LICENSE_TYPE_* checks anywhere in Pixel Shift (free native Sony feature).
 *
 * Zero-NVRAM & Suspend-to-RAM Safe Fail-Closed Guarantee (Wave 32.3 fix):
 *   Why we NEVER zero node->len (+0x1a) in 0x08838b08 / 0x08854a40:
 *     On Suspend-to-RAM resume (Power OFF -> ON), Sony's 0x0209d1e4 -> 0x02e8cb70 (read_backup_multi_save) &
 *     0x02e8cd7c (read_backup_multi_mr) pass every node->len (+0x1a) to backup.ko:Backup_nread_multi (0x002688),
 *     which treats len[i] == 0 as an END-OF-LIST sentinel! Zeroing node->len caused Backup_nread_multi to abort
 *     early, leaving 0x8894a78 zeroed -> SID 0x513 (movie_fmt) = 0 & SID 0x515 = 0 -> ExcMgr INT_MIN SEGV / SIGABRT!
 *   Safe architecture (0 NVRAM writes AND 100% Suspend-to-RAM / Wake-Heal safe):
 *     1. Seg0 36 B RX cave @ 0x01655bc0 hooked from 0x02e90554 (the SOLE enqueue entrypoint for ALL 6 callers of
 *        single-prop & MR-bank Backup_write 0x02ff0ae8 / 0x02ff0a30) silently drops all 5 Pixel Shift SIDs
 *        (0x5db, 0x5dc, 0x5dd, 0x8a8, 0x8a9) while keeping 0x08838b08 & 0x08854a40 100% UNMUTATED (len == 1)!
 *     2. Neutralizes ALL 5 Pixel Shift properties in ALL 4 bulk/power-off/MR Backup RB-trees
 *        (0x088d9260, 0x088d9298, 0x088d92d8, 0x088d9338) by setting node->valid (+0x3a) = 0 & node->active (+0x3b) = 0
 *        -> blocks ALL 5 bulk Backup_write loops (0x02f9b060, 0x02f9bb58, 0x02fada70, 0x02ff06a8, 0x02f62e50) & 0x02ec6b78!
 *     3. Strictly verifies the live 0x02e90554 branch + 36 B cave bit-for-bit, verifies 10/10 hash-map entries remain
 *        intact (len == 1), AND verifies 20/20 RB-tree entries == 0; otherwise fails CLOSED (refuses enable)!
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef u32 *(*mode_t_)(void);
typedef u32  (*native_avail_t)(void);
typedef void (*native_set_t)(u32 val);
typedef u32  (*native_commit_t)(u32 alias);

#ifndef PS_INLINE_HOST_POOL
#include "pixel_shift_pool.h"
#endif
#include "ux_toast_bus.h"

#define PS_MAGIC             0x54464853u /* 'SHFT' */
#define PS_ALIAS_OFF         992u
#define PS_ALIAS_4SHOT       993u
#define PS_ALIAS_16SHOT      994u

#define PS_NSIDS             5u
#define PS_EXPECT_MAPS       10u /* 5 sids x 2 hash maps (0x8838b08 + 0x8854a40) */
#define PS_EXPECT_TREES      20u /* 5 sids x 4 RB-trees (0x88d9260/298/2d8/338)  */
#define PS_MAX_MAP_NODES     16384u
#define PS_MAX_TREE_NODES    8192u
#define PS_MAX_TREE_STACK    64u

#define PS_ERR_OK            0u
#define PS_ERR_NO_BASE       1u
#define PS_ERR_MAP_COUNT     2u
#define PS_ERR_MAP_BADLEN    3u
#define PS_ERR_MAP_VERIFY    4u
#define PS_ERR_TREE_COUNT    5u
#define PS_ERR_TREE_BADACT   6u
#define PS_ERR_TREE_VERIFY   7u
#define PS_ERR_TREE_OVF      8u
#define PS_ERR_PROLOGUE      9u

#define PEER_FILM_LEAF_VA    0x05A22440UL
#define PEER_FILM_MAGIC      0x4D4C4946u /* 'FILM' */
#define FILM_TOAST_CAP_MAGIC 0x544D4232u /* '2BMT' */
#define PS_ACCENT_GOLD       0u
#define PS_ACCENT_TEAL       1u
#define PS_ACCENT_CYAN       2u

#ifndef HOST_TEST
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#else
#define DMB_ISH() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 summary printer:
 *   dw[0..5]:  staged, avail_cnt, commits, last_alias, neuter_ok, neuter_err
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=16):
 *   dw[6..15]: map_zeroed, tree_zeroed, sets, last_set, ok_cnt, refused,
 *              orig_avail_leaf, raw_avail_bytes, cond_cnt, toast_sent
 */
struct data {
    volatile u32 staged;
    volatile u32 avail_cnt;
    volatile u32 commits;
    volatile u32 last_alias;
    volatile u32 neuter_ok;       /* 1 iff 10/10 hash-map entries + 20/20 RB-tree entries verified zeroed */
    volatile u32 neuter_err;
    volatile u32 map_zeroed;      /* expect 10 */
    volatile u32 tree_zeroed;     /* expect 20 */
    volatile u32 sets;
    volatile u32 last_set;
    volatile u32 ok_cnt;
    volatile u32 refused;
    volatile u32 orig_avail_leaf; /* last native 0x1bcc028 return value (0=enabled, 1=inhibited) */
    volatile u32 raw_avail_bytes; /* packed [0x7e6f078 + 0x14..+0x17] bytes */
    volatile u32 cond_cnt;
    volatile u32 toast_sent;
    volatile u32 neuter_lock;     /* 0=idle, 1=running, 2=done */
    volatile u32 cur_val;         /* last sampled [0x7e6f070] (0=Off, 1=4-shot, 2=16-shot) */
};
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

/* All 5 Pixel Shift NVRAM property IDs (mode, secondary, tertiary, 4-shot interval, 16-shot interval). */
static const u32 PS_SIDS[PS_NSIDS] = {
    0x05dbu, 0x05dcu, 0x05ddu, 0x08a8u, 0x08a9u
};

static int is_ps_sid(u32 sid) {
    for (u32 i = 0u; i < PS_NSIDS; i++) {
        if (PS_SIDS[i] == sid) return 1;
    }
    return 0;
}

static int ptr_sane(u64 p) {
    return (p >= 0x10000UL && (p & 7UL) == 0UL) ? 1 : 0;
}

/*
 * Verify (READ-ONLY!) that all matching PS_SIDS in Sony's std::unordered_map<u32 sid, BackupDesc>
 * (0x8838b08 main & 0x8854a40 MR bank) remain 100% intact with stock len == 1!
 *
 * CRITICAL (Wave 32.3 Suspend-to-RAM Fix):
 *   NEVER write 0 to node->len (+0x1a)! backup.ko:Backup_nread_multi (0x002688) treats len[i] == 0 as an
 *   end-of-list sentinel, aborting read_backup_multi_save (0x02e8cb70) on Power OFF -> ON resume!
 *   Single-prop & MR-bank NVRAM writes are blocked cleanly at the 0x02e90554 -> 0x01655bc0 RX cave instead.
 */
static u32 verify_unordered_map_intact(u64 map_addr, u32 *out_cnt) {
    if (!ptr_sane(map_addr)) return PS_ERR_NO_BASE;
    u64 node = *(const volatile u64 *)(map_addr + 0x10UL);
    u32 steps = 0u;
    u32 hit = 0u;
    while (node != 0UL && steps < PS_MAX_MAP_NODES) {
        if (!ptr_sane(node)) return PS_ERR_MAP_COUNT;
        /* Key at node+0x08 is 32-bit int/u32 (appFw.so 0x02e31e48: ldr w2, [x3, #8]); +0x0c..+0x0f is heap padding! */
        u32 sid = *(const volatile u32 *)(node + 0x08UL);
        if (is_ps_sid(sid)) {
            u32 typ = *(const volatile u32 *)(node + 0x10UL);
            u16 flg = *(const volatile u16 *)(node + 0x18UL);
            u16 cur = *(const volatile u16 *)(node + 0x1aUL);
            if (typ != 3u || flg != 0u || cur != 1u) {
                return PS_ERR_MAP_BADLEN;
            }
            hit++;
        }
        node = *(const volatile u64 *)(node + 0x00UL);
        steps++;
    }
    *out_cnt += hit;
    return PS_ERR_OK;
}

/*
 * Neutralize all matching PS_SIDS in a single Sony std::_Rb_tree<u32 bkid, BackupNode>
 * (0x88d9260, 0x88d9298, 0x88d92d8, 0x88d9338).
 * Layout verified from appFw.so 0x2ec6b10 & 0x301ed1c & 0x2f9b060:
 *   tree + 0x10 : void *root
 *   node + 0x10 : void *left
 *   node + 0x18 : void *right
 *   node + 0x28 : u32 sid (0x5db, 0x5dc, 0x5dd, 0x8a8, 0x8a9)
 *   node + 0x3a : u8 valid  (stock == 1 -> 0)
 *   node + 0x3b : u8 active (stock == 1 -> 0; blocks ALL 5 bulk Backup_write loops & 0x2ec6b78!)
 */
static u32 neuter_rb_tree(u64 tree_addr, u32 *out_cnt) {
    if (!ptr_sane(tree_addr)) return PS_ERR_NO_BASE;
    u64 root = *(const volatile u64 *)(tree_addr + 0x10UL);
    if (root == 0UL) return PS_ERR_OK;

    u64 stk[PS_MAX_TREE_STACK];
    u32 sp = 0u;
    stk[sp++] = root;
    u32 steps = 0u;
    u32 hit = 0u;

    while (sp > 0u) {
        if (steps >= PS_MAX_TREE_NODES) return PS_ERR_TREE_OVF;
        u64 n = stk[--sp];
        if (!ptr_sane(n)) return PS_ERR_TREE_COUNT;
        steps++;

        u32 sid = *(const volatile u32 *)(n + 0x28UL);
        if (is_ps_sid(sid)) {
            u8 val_b = *(const volatile u8 *)(n + 0x3aUL);
            u8 act_b = *(const volatile u8 *)(n + 0x3bUL);
            if ((val_b != 0u && val_b != 1u) || (act_b != 0u && act_b != 1u)) {
                return PS_ERR_TREE_BADACT;
            }
            if (val_b != 0u) *(volatile u8 *)(n + 0x3aUL) = 0u;
            if (act_b != 0u) *(volatile u8 *)(n + 0x3bUL) = 0u;
            DMB_ISH();
            if (*(const volatile u8 *)(n + 0x3aUL) != 0u ||
                *(const volatile u8 *)(n + 0x3bUL) != 0u) {
                return PS_ERR_TREE_VERIFY;
            }
            hit++;
        }

        u64 l = *(const volatile u64 *)(n + 0x10UL);
        u64 r = *(const volatile u64 *)(n + 0x18UL);
        if (r != 0UL) {
            if (sp >= PS_MAX_TREE_STACK) return PS_ERR_TREE_OVF;
            stk[sp++] = r;
        }
        if (l != 0UL) {
            if (sp >= PS_MAX_TREE_STACK) return PS_ERR_TREE_OVF;
            stk[sp++] = l;
        }
    }
    *out_cnt += hit;
    return PS_ERR_OK;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    PS_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0u, 0x80u, 0xc0u, 0u, 3u,
    0x100u, { 0u, 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 2u)) return 0u;
    u32 *p = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return p ? *p : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 0u;
    u32 *p = FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 0u;
}

static void ps_wakeup_osd(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
}

static void post_film_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000UL) return;
    u64 film_cond = *(const volatile u64 *)(H.base + PEER_FILM_LEAF_VA + 0x70UL);
    if (film_cond < 0x10000UL) return;
    u64 film_hdr = film_cond - 0x40UL;
    if ((film_hdr & 0xfffUL) != 0UL) return;
    const volatile struct hdr *fh = (const volatile struct hdr *)film_hdr;
    if (fh->magic != PEER_FILM_MAGIC || fh->pad[0] != FILM_TOAST_CAP_MAGIC) return;
    u64 fd = fh->data;
    if (fd < 0x10000UL) return;
    volatile u32  *p_seq = (volatile u32 *)(fd + 0x50UL);
    volatile u32  *p_acc = (volatile u32 *)(fd + 0x54UL);
    volatile u32  *p_dur = (volatile u32 *)(fd + 0x58UL);
    volatile char *p_txt = (volatile char *)(fd + 0x5cUL);
    u32 i = 0u;
    while (i < 35u && msg[i]) { p_txt[i] = msg[i]; i++; }
    while (i < 36u) { p_txt[i++] = '\0'; }
    *p_acc = accent;
    *p_dur = dur_ms;
    DMB_ISH();
    *p_seq = (*p_seq) + 1u;
    ps_wakeup_osd();
    DATA()->toast_sent++;
}

static int verify_enqueue_cave_active(void) {
    if (H.base < 0x10000UL) return 0;
    if (*(const volatile u32 *)(H.base + APPFW_BK_ENQUEUE_FN) != PS_ENQ_BRANCH_WORD) return 0;
    if (!prologue_ok(H.base, APPFW_PS_CAVE_VA, G_PS_CAVE, 9u)) return 0;
    return 1;
}

static u64 get_map_addr(u32 idx) {
    if (H.base < 0x10000UL) return 0UL;
    return H.base + (idx == 0u ? APPFW_BK_MAP_MAIN : APPFW_BK_MAP_MR);
}

static u64 get_tree_addr(u32 idx) {
    if (H.base < 0x10000UL) return 0UL;
    static const u64 T_OFFS[4] = {
        APPFW_BK_TREE0, APPFW_BK_TREE1, APPFW_BK_TREE2, APPFW_BK_TREE3
    };
    return H.base + T_OFFS[idx];
}

static u32 call_native_avail(u32 *out_raw_bytes, u32 *out_cur_val) {
    if (H.base < 0x10000UL) return 1u;
    if (out_raw_bytes) {
        const volatile u8 *p = (const volatile u8 *)(H.base + APPFW_PS_META_VA + 0x14UL);
        *out_raw_bytes = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
    }
    if (out_cur_val) {
        *out_cur_val = *(const volatile u32 *)(H.base + APPFW_PS_VAL_VA);
    }
    if (!prologue_ok(H.base, APPFW_PS_AVAIL_FN, G_PS_AVAIL, 4u)) return 1u;
    return FN(native_avail_t, APPFW_PS_AVAIL_FN)();
}

static int call_native_set(u32 val) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_PS_SET_FN, G_PS_SET, 4u)) return 0;
    FN(native_set_t, APPFW_PS_SET_FN)(val);
    return 1;
}

static int call_native_commit(u32 alias, u32 *out_ret) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_PS_COMMIT_FN, G_PS_COMMIT, 4u)) return 0;
    u32 r = FN(native_commit_t, APPFW_PS_COMMIT_FN)(alias);
    if (out_ret) *out_ret = r;
    return 1;
}
#else
extern struct data g_ps_host_data;
#define DATA() (&g_ps_host_data)
extern u32  host_read_sysmode(void);
extern u32  host_read_rec_status(void);
extern int  host_verify_enqueue_cave_active(void);
extern u64  host_get_map_addr(u32 idx);
extern u64  host_get_tree_addr(u32 idx);
extern u32  host_call_native_avail(u32 *out_raw_bytes, u32 *out_cur_val);
extern int  host_call_native_set(u32 val);
extern int  host_call_native_commit(u32 alias, u32 *out_ret);
extern void host_post_toast(const char *msg, u32 accent, u32 dur_ms);
#define read_sysmode()                   host_read_sysmode()
#define read_rec_status()                host_read_rec_status()
#define verify_enqueue_cave_active()     host_verify_enqueue_cave_active()
#define get_map_addr(i)                  host_get_map_addr((i))
#define get_tree_addr(i)                 host_get_tree_addr((i))
#define call_native_avail(rb, cv)        host_call_native_avail((rb), (cv))
#define call_native_set(v)               host_call_native_set((v))
#define call_native_commit(a, r)         host_call_native_commit((a), (r))
#define post_film_toast(m, a, d)         host_post_toast((m), (a), (d))
static void ps_wakeup_osd(void) {}
#endif

static void ps_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
#ifndef HOST_TEST
    ux_u64 ux_base = H.base;
#else
    ux_u64 ux_base = 0ULL;
#endif
    if (ux_post_toast(ux_base, UX_SRC_PSHIFT, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
        ps_wakeup_osd();
        DATA()->toast_sent++;
        return;
    }
    u32 leg_acc = (accent <= 3u) ? accent : PS_ACCENT_CYAN;
    post_film_toast(msg, leg_acc, dur_ms);
}

__attribute__((noinline))
static u32 nvram_neuter_once(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->neuter_ok, __ATOMIC_ACQUIRE) == 1u) return 1u;

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->neuter_lock, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return __atomic_load_n(&d->neuter_ok, __ATOMIC_ACQUIRE);
    }

    u32 err = PS_ERR_OK;
    u32 map_cnt = 0u;
    u32 tree_cnt = 0u;

    /* 1. Fail-closed check: 0x02e90554 -> 0x01655bc0 RX cave MUST be live before allowing enable! */
    if (!verify_enqueue_cave_active()) {
        err = PS_ERR_PROLOGUE;
    }
    /* 2. Verify (read-only!) all 10/10 hash-map entries keep stock len == 1 (Suspend-to-RAM safe!) */
    if (err == PS_ERR_OK) {
        for (u32 m = 0u; m < 2u; m++) {
            err = verify_unordered_map_intact(get_map_addr(m), &map_cnt);
            if (err != PS_ERR_OK) break;
        }
    }
    if (err == PS_ERR_OK && map_cnt != PS_EXPECT_MAPS) {
        err = PS_ERR_MAP_COUNT;
    }
    /* 3. Neutralize all 20/20 bulk/power-off/MR Backup RB-tree nodes (valid=0, active=0) */
    if (err == PS_ERR_OK) {
        for (u32 t = 0u; t < 4u; t++) {
            err = neuter_rb_tree(get_tree_addr(t), &tree_cnt);
            if (err != PS_ERR_OK) break;
        }
    }
    if (err == PS_ERR_OK && tree_cnt != PS_EXPECT_TREES) {
        err = PS_ERR_TREE_COUNT;
    }

    d->map_zeroed  = map_cnt;
    d->tree_zeroed = tree_cnt;
    d->neuter_err  = err;

    if (err == PS_ERR_OK) {
        __atomic_store_n(&d->neuter_ok, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->neuter_lock, 2u, __ATOMIC_RELEASE);
        return 1u;
    }

    /* Fail closed, allow future retry if tables were still initializing */
    __atomic_store_n(&d->neuter_ok, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->neuter_lock, 0u, __ATOMIC_RELEASE);
    return 0u;
}

__attribute__((section(".text.1avail"), used))
u32 ps_avail(void) {
    volatile struct data *d = DATA();
    d->avail_cnt++;
    u32 ok = nvram_neuter_once();
    u32 sm = read_sysmode();
    u32 rec = read_rec_status();
    if (sm != 2u || rec != 0u || ok != 1u) {
        return 1u;
    }
    u32 raw_b = 0u, cv = 0u;
    u32 orig = call_native_avail(&raw_b, &cv);
    d->orig_avail_leaf = orig;
    d->raw_avail_bytes = raw_b;
    d->cur_val = cv;
    return orig;
}

__attribute__((section(".text.2set"), used))
void ps_set(u32 val) {
    volatile struct data *d = DATA();
    d->sets++;
    d->last_set = val;
    u32 ok = nvram_neuter_once();
    if (val != 0u && ok != 1u) {
        d->refused++;
        return;
    }
    if (!call_native_set(val)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
    }
}

__attribute__((section(".text.3commit"), used))
u32 ps_commit(u32 alias) {
    volatile struct data *d = DATA();
    d->commits++;
    d->last_alias = alias;
    u32 ok = nvram_neuter_once();
    if (alias != PS_ALIAS_OFF && ok != 1u) {
        d->refused++;
        ps_post_toast("Pixel Shift Blocked (NVRAM Guard)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    u32 ret = 0u;
    if (!call_native_commit(alias, &ret)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
        return 0u;
    }
    d->ok_cnt++;
    if (alias == PS_ALIAS_4SHOT) {
        ps_post_toast("PIXEL SHIFT * 4-SHOT (0 NVRAM SAFE)", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
    } else if (alias == PS_ALIAS_16SHOT) {
        ps_post_toast("PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
    } else if (alias == PS_ALIAS_OFF) {
        ps_post_toast("PIXEL SHIFT * OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
    }
    return ret;
}

__attribute__((section(".text.4cond"), used))
u32 ps_cond(void) {
    volatile struct data *d = DATA();
    d->cond_cnt++;
    (void)nvram_neuter_once();
    return 1u;
}
