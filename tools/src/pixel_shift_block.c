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
#include "natv_card_bus.h"

#define PS_MAGIC             0x54464853u /* 'SHFT' */
#define PS_ALIAS_OFF         992u
#define PS_ALIAS_4SHOT       993u
#define PS_ALIAS_16SHOT      994u
#define PS_SUB4_ALIAS_MIN    0x1AEu
#define PS_SUB4_ALIAS_MAX    0x1B6u
#define PS_SUB16_ALIAS_MIN   0x1B7u
#define PS_SUB16_ALIAS_MAX   0x1BFu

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

/* Wave 38 Ver. 2.01 Sony Pixel Shift Prerequisite Bitmask (CP CaptureManager.cpp:2082 & appFw 0x3538160 guards) */
#define PS_PREQ_OK            0x00u
#define PS_PREQ_STILLS        0x01u /* SystemMode != 2 (not Stills) */
#define PS_PREQ_STANDBY       0x02u /* RecStatus != 0 (busy / recording) */
#define PS_PREQ_PASM          0x04u /* ExposureMode not in 1..4 (Ver. 2.01: 0=AUTO, 1=P, 2=A, 3=S, 4=M, 5+=SCN/Movie/S&Q) */
#define PS_PREQ_ESHUTTER      0x08u /* Shutter Type != Electronic (1) AND Silent Mode != On (0) */
#define PS_PREQ_RAW           0x10u /* Still File Format > 2 (requires RAW=0, RAW+JPG=1, or RAW+HEIF=2; rejects JPG/HEIF) */
#define PS_PREQ_SINGLE_DRIVE  0x20u /* Drive Mode != 0 (requires Single Shooting; rejects Cont/Bracket/Self-Timer) */
#define PS_PREQ_FLASH_OFF     0x40u /* External Flash attached (0x7E5BCD8 != 0) AND Flash Mode != 0 (Flash Off) */
#define PS_PREQ_PROLOGUE_FAIL 0x80u /* Any Ver. 2.01 getter prologue mismatch (fail-closed) */
#define PS_READ_FAIL          0xFFFFFFFFu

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
    volatile u32 neuter_lock;     /* dw[16] +0x40: 0=idle, 1=running, 2=done */
    volatile u32 cur_val;         /* dw[17] +0x44: last sampled [0x7e6f070] (0=Off, 1=4-shot, 2=16-shot) [PEER ABI!] */
    volatile u32 prereq_mask;     /* dw[18] +0x48: Wave 38 unmet prerequisite bitmask (0 = all Sony prereqs met) */
    volatile u32 sanitized_cnt;   /* dw[19] +0x4c: Wave 38 out-of-range 0x8a8/0x8a9/0xf76 RAM clamps to 0 */
    volatile u32 last_exp_mode;   /* dw[20] +0x50: last sampled ExposureMode (0=AUTO,1=P,2=A,3=S,4=M) */
    volatile u32 last_shut_type;  /* dw[21] +0x54: last sampled SID 0x5e7 Shutter Type (0=Mech,1=Elec,2='-') */
    volatile u32 last_silent_mode;/* dw[22] +0x58: last sampled SID 0x5e1 Silent Mode (0=On,1=Off) */
    volatile u32 last_file_fmt;   /* dw[23] +0x5c: last sampled SID 0x500 File Format (0=RAW,1=RAW+JPG,2=RAW+HEIF) */
    volatile u32 last_drive_mode; /* dw[24] +0x60: last sampled SID 0x5c2 Drive Mode (0=Single) */
    volatile u32 last_flash_mode; /* dw[25] +0x64: last sampled SID 0x657 Flash Mode (0=Flash Off,2=Fill) */
    volatile u32 last_flash_stat; /* dw[26] +0x68: last sampled 0x7E5BCD8 External Flash Attached (0=None) */
    volatile u32 sub_commits;     /* dw[27] +0x6c: Wave 40 interval sub-row commit calls */
};
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");
_Static_assert(__builtin_offsetof(struct data, cur_val) == 17u * 4u, "Peer ABI: dw[17] cur_val @ +0x44");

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
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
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

static u32 read_guarded_u32(u64 fn_off, const u32 *want, u64 ram_off) {
    if (H.base < 0x10000UL) return PS_READ_FAIL;
    if (!prologue_ok(H.base, fn_off, want, 5u)) return PS_READ_FAIL;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 read_sysmode(void) {
    u32 v = read_guarded_u32(APPFW_SYSTEM_MODE, G_SYSMODE, APPFW_SYSMODE_OFF);
    return (v == PS_READ_FAIL) ? 0u : v;
}

static u32 read_rec_status(void) {
    u32 v = read_guarded_u32(APPFW_REC_STAT_FN, G_RECSTAT, APPFW_REC_STAT_OFF);
    return (v == PS_READ_FAIL) ? 1u : v;
}

static u32 read_exp_mode(void) {
    return read_guarded_u32(APPFW_EXP_MODE_FN, G_EXPMODE, APPFW_EXP_MODE_OFF);
}

static u32 read_shut_type(void) {
    return read_guarded_u32(APPFW_SHUT_TYPE_FN, G_SHUTTYPE, APPFW_SHUT_TYPE_OFF);
}

static u32 read_silent_mode(void) {
    return read_guarded_u32(APPFW_SILENT_MODE_FN, G_SILENT, APPFW_SILENT_MODE_OFF);
}

static u32 read_file_fmt(void) {
    return read_guarded_u32(APPFW_FILE_FMT_FN, G_FILEFMT, APPFW_FILE_FMT_OFF);
}

static u32 read_drive_mode(void) {
    return read_guarded_u32(APPFW_DRIVE_MODE_FN, G_DRIVEMODE, APPFW_DRIVE_MODE_OFF);
}

static u32 read_flash_mode(void) {
    return read_guarded_u32(APPFW_FLASH_MODE_FN, G_FLASHMODE, APPFW_FLASH_MODE_OFF);
}

static u32 read_flash_stat(void) {
    return read_guarded_u32(APPFW_FLASH_STAT_FN, G_FLASHSTAT, APPFW_FLASH_STAT_OFF);
}

static u32 read_ps_cur_val(void) {
    if (H.base < 0x10000UL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_PS_VAL_VA);
}

/*
 * Sanitize SID 0x8a8 (4-shot interval, valid 0..8), SID 0x8a9 (16-shot interval, valid 0..8),
 * and SID 0xf76 (Trinity state, valid 0..1) in volatile RAM BEFORE calling 0x1bf905c / 0x1c24b6c!
 * Prevents appFw.so 0x03538160 (set_trinity_mode) & 0x034a18c4 (pixel_shift_multi_shoot_start_proc)
 * from hitting 0x035aa4b4 FATAL assert-abort on out-of-range values!
 */
static u32 sanitize_trinity_regs(void) {
    u32 clamped = 0u;
    if (H.base < 0x10000UL) return 0u;
    if (prologue_ok(H.base, APPFW_PS_INT4_FN, G_PS_INT4, 5u)) {
        volatile u32 *p = (volatile u32 *)(H.base + APPFW_PS_INT4_OFF);
        if (*p > 8u) { *p = 0u; clamped++; }
    }
    if (prologue_ok(H.base, APPFW_PS_INT16_FN, G_PS_INT16, 5u)) {
        volatile u32 *p = (volatile u32 *)(H.base + APPFW_PS_INT16_OFF);
        if (*p > 8u) { *p = 0u; clamped++; }
    }
    if (prologue_ok(H.base, APPFW_PS_F76_FN, G_PS_F76, 5u)) {
        volatile u32 *p = (volatile u32 *)(H.base + APPFW_PS_F76_OFF);
        if (*p > 1u) { *p = 0u; clamped++; }
    }
    if (clamped) {
        DMB_ISH();
        DATA()->sanitized_cnt += clamped;
    }
    return clamped;
}

/*
 * Wave 38 CAS-lower DRAW_STATE_B wakeup (0x01E4C4DC lower-only contract!):
 * NEVER write 1u unconditionally when DRAW_STATE_B == 0; only CAS-lower cur in [1..3] -> 0u!
 */
static void ps_wakeup_osd(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            volatile u32 *p_dsb = (volatile u32 *)dsb_va;
            u32 cur = __atomic_load_n(p_dsb, __ATOMIC_RELAXED);
            if (cur > 0u && cur <= 3u) {
                (void)__atomic_compare_exchange_n(p_dsb, &cur, 0u, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
            }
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

static int call_native_sub4_commit(u32 sub_alias, u32 *out_ret) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_PS_SUB4_COM_FN, G_PS_SUB4_COM, 4u)) return 0;
    u32 r = FN(native_commit_t, APPFW_PS_SUB4_COM_FN)(sub_alias);
    if (out_ret) *out_ret = r;
    return 1;
}

static int call_native_sub16_commit(u32 sub_alias, u32 *out_ret) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_PS_SUB16_COM_FN, G_PS_SUB16_COM, 4u)) return 0;
    u32 r = FN(native_commit_t, APPFW_PS_SUB16_COM_FN)(sub_alias);
    if (out_ret) *out_ret = r;
    return 1;
}
#else
extern struct data g_ps_host_data;
#define DATA() (&g_ps_host_data)
extern u32  host_read_sysmode(void);
extern u32  host_read_rec_status(void);
extern u32  host_read_exp_mode(void);
extern u32  host_read_shut_type(void);
extern u32  host_read_silent_mode(void);
extern u32  host_read_file_fmt(void);
extern u32  host_read_drive_mode(void);
extern u32  host_read_flash_mode(void);
extern u32  host_read_flash_stat(void);
extern u32  host_read_ps_cur_val(void);
extern u32  host_sanitize_trinity_regs(void);
extern int  host_verify_enqueue_cave_active(void);
extern u64  host_get_map_addr(u32 idx);
extern u64  host_get_tree_addr(u32 idx);
extern u32  host_call_native_avail(u32 *out_raw_bytes, u32 *out_cur_val);
extern int  host_call_native_set(u32 val);
extern int  host_call_native_commit(u32 alias, u32 *out_ret);
extern int  host_call_native_sub4_commit(u32 sub_alias, u32 *out_ret);
extern int  host_call_native_sub16_commit(u32 sub_alias, u32 *out_ret);
extern void host_post_toast(const char *msg, u32 accent, u32 dur_ms);
#define read_sysmode()                   host_read_sysmode()
#define read_rec_status()                host_read_rec_status()
#define read_exp_mode()                  host_read_exp_mode()
#define read_shut_type()                 host_read_shut_type()
#define read_silent_mode()               host_read_silent_mode()
#define read_file_fmt()                  host_read_file_fmt()
#define read_drive_mode()                host_read_drive_mode()
#define read_flash_mode()                host_read_flash_mode()
#define read_flash_stat()                host_read_flash_stat()
#define read_ps_cur_val()                host_read_ps_cur_val()
#define sanitize_trinity_regs()          host_sanitize_trinity_regs()
#define verify_enqueue_cave_active()     host_verify_enqueue_cave_active()
#define get_map_addr(i)                  host_get_map_addr((i))
#define get_tree_addr(i)                 host_get_tree_addr((i))
#define call_native_avail(rb, cv)        host_call_native_avail((rb), (cv))
#define call_native_set(v)               host_call_native_set((v))
#define call_native_commit(a, r)         host_call_native_commit((a), (r))
#define call_native_sub4_commit(a, r)    host_call_native_sub4_commit((a), (r))
#define call_native_sub16_commit(a, r)   host_call_native_sub16_commit((a), (r))
#define post_film_toast(m, a, d)         host_post_toast((m), (a), (d))
static void ps_wakeup_osd(void) {}
#endif

/* Wave 41: Crisp corner pill ("PSHIFT 4-SHOT" / "PSHIFT 16-SHOT"), cleared on Off (992) & L38 */
__attribute__((noinline))
static void ps_sync_natv_pill(u32 live_val) {
#ifndef HOST_TEST
    u64 base = H.base;
#else
    u64 base = 0ULL;
#endif
    volatile struct natv_bus *nb = natv_discover_bus(base);
    if (!nb) return;
    if (live_val == 1u) {
        (void)natv_publish_pill(nb, NATV_SRC_PSHIFT, NATV_ACCENT_CYAN, 0u, 0u, 0u, "PSHIFT 4-SHOT");
    } else if (live_val == 2u) {
        (void)natv_publish_pill(nb, NATV_SRC_PSHIFT, NATV_ACCENT_CYAN, 0u, 0u, 0u, "PSHIFT 16-SHOT");
    } else {
        (void)natv_clear_card(nb, NATV_SRC_PSHIFT);
        (void)natv_clear_pill(nb, NATV_SRC_PSHIFT);
    }
    ps_wakeup_osd();
}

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

/*
 * Evaluate EVERY Sony Ver. 2.01 Stills Pixel Shift prerequisite required by CP CaptureManager
 * (cpapp-b.bin:0x00b0e138 -> 0x00476c4c -> 0x0047511c -> 0x00475ac0; prevents CaptureManager.cpp:2082
 * FATAL and UIPC QID[1cfe111] semi-crash!).
 */
__attribute__((noinline))
static u32 ps_eval_prereqs(volatile struct data *d) {
    u32 mask = PS_PREQ_OK;
    u32 sm = read_sysmode();
    u32 rec = read_rec_status();
    u32 em = read_exp_mode();
    u32 st = read_shut_type();
    u32 sl = read_silent_mode();
    u32 ff = read_file_fmt();
    u32 dm = read_drive_mode();
    u32 fl = read_flash_mode();
    u32 fs = read_flash_stat();

    d->last_exp_mode    = em;
    d->last_shut_type   = st;
    d->last_silent_mode = sl;
    d->last_file_fmt    = ff;
    d->last_drive_mode  = dm;
    d->last_flash_mode  = fl;
    d->last_flash_stat  = fs;

    if (em == PS_READ_FAIL || st == PS_READ_FAIL || sl == PS_READ_FAIL ||
        ff == PS_READ_FAIL || dm == PS_READ_FAIL || fl == PS_READ_FAIL || fs == PS_READ_FAIL) {
        mask |= PS_PREQ_PROLOGUE_FAIL;
    }
    if (sm != 2u) mask |= PS_PREQ_STILLS;
    if (rec != 0u) mask |= PS_PREQ_STANDBY;
    /* Verified Ver. 2.01 SID 0xf8a (0x07E825F0): 0=STILL_AUTO, 1=P, 2=A, 3=S, 4=M, 5..11=SCN/MR, 12+=Movie/S&Q! */
    if (em != PS_READ_FAIL && (em < 1u || em > 4u)) mask |= PS_PREQ_PASM;
    /* Electronic Shutter (SID 0x5e7 == 1) OR Silent Mode On (SID 0x5e1 == 0) required by CP 0x00b0e138! */
    if (st != PS_READ_FAIL && sl != PS_READ_FAIL && !(st == 1u || sl == 0u)) mask |= PS_PREQ_ESHUTTER;
    /* RAW (0), RAW+JPEG (1), or RAW+HEIF (2) required; rejects JPEG-only (3) and HEIF-only (4) */
    if (ff != PS_READ_FAIL && ff > 2u) mask |= PS_PREQ_RAW;
    /* Single Shooting (SID 0x5c2 == 0) required so CP promotes cap_mode 2 -> 0x17 TrinityShot! */
    if (dm != PS_READ_FAIL && dm != 0u) mask |= PS_PREQ_SINGLE_DRIVE;
    /* Verified appFw 0x034a7724..0x034a773c: ILCE-7CM2 has no built-in pop-up flash and defaults
     * SID 0x657 to 2 (Fill-flash) with Flash menu greyed out when no external flash is mounted
     * (0x07E5BCD8 == 0)! Block ONLY when an external flash IS attached (fs != 0) AND fl != 0! */
    if (fl != PS_READ_FAIL && fs != PS_READ_FAIL && fl != 0u && fs != 0u) mask |= PS_PREQ_FLASH_OFF;

    d->prereq_mask = mask;
    return mask;
}

static void ps_toast_prereq_hint(u32 mask) {
    if (mask & (PS_PREQ_STILLS | PS_PREQ_STANDBY)) {
        ps_post_toast("PIXEL SHIFT * USE STILLS MODE", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_PROLOGUE_FAIL) {
        ps_post_toast("PIXEL SHIFT * FW GUARD BLOCKED", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_PASM) {
        ps_post_toast("PIXEL SHIFT * SET P/A/S/M MODE", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_ESHUTTER) {
        ps_post_toast("PIXEL SHIFT * SET E-SHUTTER / SILENT", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_RAW) {
        ps_post_toast("PIXEL SHIFT * SET RAW / RAW+JPG", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_SINGLE_DRIVE) {
        ps_post_toast("PIXEL SHIFT * SET SINGLE DRIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (mask & PS_PREQ_FLASH_OFF) {
        ps_post_toast("PIXEL SHIFT * TURN FLASH OFF", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ps_avail(void) {
    volatile struct data *d = DATA();
    d->avail_cnt++;
    /* 100% Fail-Closed 0-NVRAM Guard FIRST: never allow enable unless RX cave + 10/10 maps + 20/20 RB-trees pass! */
    u32 ok = nvram_neuter_once();
    u32 sm = read_sysmode();
    u32 rec = read_rec_status();
    if (sm != 2u || rec != 0u || ok != 1u) {
        (void)ps_eval_prereqs(d);
        return 1u;
    }
    /* Sample stock Sony inhibit state + live prerequisite bitmask for Level 36 telemetry.
     * Keep item clickable in Stills Standby so clicking 4-Shot / 16-Shot with an unmet prerequisite
     * yields an exact actionable toast (while ps_set & ps_commit strictly block illegal states!). */
    u32 raw_b = 0u, cv = 0u;
    u32 orig = call_native_avail(&raw_b, &cv);
    d->orig_avail_leaf = orig;
    d->raw_avail_bytes = raw_b;
    d->cur_val = cv;
    (void)ps_eval_prereqs(d);
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void ps_set(u32 val) {
    volatile struct data *d = DATA();
    d->sets++;
    d->last_set = val;
    /* Reject invalid values (>2) before 0x1bf905c can poison SID 0x5db and assert-abort 0x3538160! */
    if (val > 2u) {
        d->refused++;
        return;
    }
    u32 ok = nvram_neuter_once();
    if (val != 0u) {
        if (ok != 1u) {
            d->refused++;
            return;
        }
        /* Strictly block non-Off staging unless ALL Sony Ver. 2.01 prerequisites hold! */
        if (ps_eval_prereqs(d) != PS_PREQ_OK) {
            d->refused++;
            return;
        }
        (void)sanitize_trinity_regs();
    }
    if (!call_native_set(val)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ps_commit(u32 alias) {
    volatile struct data *d = DATA();
    d->commits++;
    d->last_alias = alias;
    /* Strictly validate alias in {992, 993, 994}: unknown alias makes 0x1b6eb2c return -1 -> 0x353821c ABORT! */
    if (alias != PS_ALIAS_OFF && alias != PS_ALIAS_4SHOT && alias != PS_ALIAS_16SHOT) {
        d->refused++;
        return 0u;
    }
    u32 ok = nvram_neuter_once();
    if (alias != PS_ALIAS_OFF) {
        if (ok != 1u) {
            d->refused++;
            ps_post_toast("Pixel Shift Blocked (NVRAM Guard)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
            return 0u;
        }
        u32 pmask = ps_eval_prereqs(d);
        if (pmask != PS_PREQ_OK) {
            d->refused++;
            ps_toast_prereq_hint(pmask);
            return 0u;
        }
        (void)sanitize_trinity_regs();
    }
    u32 ret = 0u;
    if (!call_native_commit(alias, &ret)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
        return 0u;
    }
    u32 live_val = read_ps_cur_val();
    d->cur_val = live_val;
    d->ok_cnt++;
    ps_sync_natv_pill((alias == PS_ALIAS_OFF) ? 0u : live_val);
    if (alias == PS_ALIAS_4SHOT) {
        if (live_val == 1u) {
            ps_post_toast("PIXEL SHIFT * 4-SHOT (0 NVRAM SAFE)", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
        } else {
            ps_post_toast("PIXEL SHIFT * CHECK SONY SETTINGS", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        }
    } else if (alias == PS_ALIAS_16SHOT) {
        if (live_val == 2u) {
            ps_post_toast("PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
        } else {
            ps_post_toast("PIXEL SHIFT * CHECK SONY SETTINGS", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        }
    } else {
        ps_post_toast("PIXEL SHIFT * OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
    }
    return ret;
}

/* Wave 40: Hook Row 993 (+0x80) & Row 994 (+0x80) interval sub-menu commits so selecting
 * an interval inside On: 4 Shots / On: 16 Shots ALSO arms SID 0x5db (1/2) & PID 0x40ee! */
__attribute__((used, noinline))
u32 ps_sub4_commit(u32 sub_alias) {
    volatile struct data *d = DATA();
    d->sub_commits++;
    if (sub_alias < PS_SUB4_ALIAS_MIN || sub_alias > PS_SUB4_ALIAS_MAX) {
        d->refused++;
        return 0u;
    }
    if (nvram_neuter_once() != 1u) {
        d->refused++;
        ps_post_toast("Pixel Shift Blocked (NVRAM Guard)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    (void)sanitize_trinity_regs();
    u32 ret = 0u;
    if (!call_native_sub4_commit(sub_alias, &ret)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
        return 0u;
    }
    if (read_ps_cur_val() != 1u) {
        (void)ps_commit(PS_ALIAS_4SHOT);
    } else {
        ps_sync_natv_pill(1u);
    }
    return ret;
}

__attribute__((used, noinline))
u32 ps_sub16_commit(u32 sub_alias) {
    volatile struct data *d = DATA();
    d->sub_commits++;
    if (sub_alias < PS_SUB16_ALIAS_MIN || sub_alias > PS_SUB16_ALIAS_MAX) {
        d->refused++;
        return 0u;
    }
    if (nvram_neuter_once() != 1u) {
        d->refused++;
        ps_post_toast("Pixel Shift Blocked (NVRAM Guard)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    (void)sanitize_trinity_regs();
    u32 ret = 0u;
    if (!call_native_sub16_commit(sub_alias, &ret)) {
        d->neuter_err = PS_ERR_PROLOGUE;
        d->refused++;
        return 0u;
    }
    if (read_ps_cur_val() != 2u) {
        (void)ps_commit(PS_ALIAS_16SHOT);
    } else {
        ps_sync_natv_pill(2u);
    }
    return ret;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ps_cond(void) {
    volatile struct data *d = DATA();
    d->cond_cnt++;
    (void)nvram_neuter_once();
    return 1u;
}
