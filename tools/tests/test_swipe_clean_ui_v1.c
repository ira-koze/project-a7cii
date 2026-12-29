/*
 * test_swipe_clean_ui_v1.c — Host C Reference + REAL WSL2 QEMU AArch64 Machine-Code Execution Tests
 *                            for Wave 32.3 / v33.0 Round 2 Smart Progressive Horizontal Touch-Swipe Clean UI
 *                            (`swipe_clean_ui_c2_v1`)
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;
typedef uint8_t  u8;

#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#include "swipe_clean_ui_cave_bytes.h"
#endif

static int g_pass = 0, g_fail = 0;
#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

#define UXMB_MAGIC            0x424D5855u
#define XPAN_MAGIC            0x4E415058u
#define UX_SRC_SWIPE          32u
#define UX_PRIO_WARN          0u
#define UX_ACCENT_TEAL        1u
#define UX_ACCENT_SLATE       4u
#define UX_HINT_DUR_MS        1400u
#define UX_TF_REPLACE_SRC     1u

#define APPFW_LEAF_AVAIL_OFF  (0x05A31D60UL + 0xA8UL)
#define APPFW_DSB_GOT_OFF     0x05B884E0UL
#define APPFW_DSB_OFF         0x05C1EFE0UL
#define APPFW_SYSMODE_OFF     0x07E5D428UL
#define APPFW_GUARD183_OFF    0x07E5D650UL
#define APPFW_SW_RIGHT_OFF    0x07E72E48UL
#define APPFW_SW_LEFT_OFF     0x07E72E68UL
#define APPFW_DISP_MON_OFF     0x07E76C90UL /* PRM 0x0930 (disp_mode_shoot_monitor) */
#define APPFW_DISP_ST_MON_OFF  0x07E76D70UL /* PRM 0x0937 (disp_mode_still_shoot_monitor) */
#define APPFW_DISP_MV_MON_OFF  0x07E76E50UL /* PRM 0x093E (disp_mode_movie_shoot_monitor) */
#define APPFW_DISP_LV_UNIF_OFF 0x07E81B50UL /* PRM 0x0F3B (LiveView Unified Monitor DISP) */
#define APPFW_DISP_1A61_OFF    0x07EDA5C0UL /* PRM 0x1A61 (Synced LV Monitor DISP status) */
#define APPFW_DISP_LV_ST_OFF   0x0802B428UL /* PRM 0x3552 (LiveView Stills Monitor DISP) */
#define APPFW_DISP_LV_MV_OFF   0x0802B450UL /* PRM 0x3553 (LiveView Movie Monitor DISP) */
#define APPFW_ICON_LEFT_OFF   0x07EF5E28UL
#define APPFW_ICON_RIGHT_OFF  0x07EF5E48UL

#define APPFW_PRM_LOCK_OFF    0x02E06CC0UL
#define APPFW_PRM_UNLOCK_OFF  0x02E068CCUL
#define APPFW_PRM_FF0_OFF     0x02506FF0UL
#define APPFW_PRM_218_OFF     0x02506218UL
#define APPFW_PROP_FLUSH_OFF  0x024CB494UL
#define APPFW_CPW_INST_OFF    0x017937FCUL
#define APPFW_CPW_HIDE_OFF    0x01793BB4UL

#define XPAN_SAVED_DISP_OFF   0x0114u
#define XPAN_UXMB_OFF         0x0DA0u
#define XPAN_SWIPE_MUTE_OFF   0x0FE4u
#define XPAN_SWIPE_OV_OFF     0x0FE8u
#define XPAN_SWIPE_CNT_OFF    0x0FECu

#define DISP_ALL_INFO         0u
#define DISP_NO_INFO          1u
#define DISP_HISTOGRAM        2u
#define DISP_MON_OFF          6u

struct ux_toast_slot {
    u32  seq;
    u32  prio;
    u32  accent;
    u32  dur_ms;
    u32  source_id;
    u32  flags;
    char text[48];
};

struct ux_toast_bus {
    u32 magic;
    u32 version;
    u32 lock;
    u32 write_seq;
    u32 read_seq;
    u32 dropped_cnt;
    u32 active_prio;
    u32 reserved;
    struct ux_toast_slot slots[4];
};

struct fake_xpan_hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, e_hook;
    u32 uxmb_magic, uxmb_data_off;
};

/* ---- Pure-C Reference Model (verified on BOTH Host x86_64 and AArch64) ---- */
enum { ACT_HIDE_R = 0, ACT_HIDE_L = 1, ACT_SHOW_R = 2, ACT_SHOW_L = 3 };

struct ref_cam {
    u32 sm, guard183, sw_right, sw_left, icon_left, icon_right;
    u32 disp_still, disp_movie, saved_disp;
    u32 has_xpan, swipe_mute, swipe_ov, swipe_cnt;
    u32 dsb_val;
    int stock_called;
    char last_hint[48];
    u32 last_accent;
};

static void ref_apply_stock(struct ref_cam *c, int act) {
    c->stock_called = 1;
    if (c->guard183 == 1u) return;
    if (act == ACT_HIDE_R) {
        c->icon_right = 0u;
        if (c->sw_left == 1u) c->icon_left = 0u;
    } else if (act == ACT_HIDE_L) {
        c->icon_left = 0u;
        if (c->sw_right == 1u) c->icon_right = 0u;
    } else if (act == ACT_SHOW_R) {
        c->icon_right = 1u;
        if (c->sw_left == 1u) c->icon_left = 1u;
    } else if (act == ACT_SHOW_L) {
        c->icon_left = 1u;
        if (c->sw_right == 1u) c->icon_right = 1u;
    }
}

static void ref_swipe(struct ref_cam *c, int act) {
    c->stock_called = 0;
    c->last_hint[0] = '\0';
    c->last_accent = 99u;
    if ((c->sm != 2u && c->sm != 3u) || c->guard183 == 1u || !c->has_xpan) {
        ref_apply_stock(c, act);
        return;
    }
    u32 *pdisp = (c->sm == 3u) ? &c->disp_movie : &c->disp_still;
    u32 shift  = (c->sm == 3u) ? 4u : 0u;
    if (act == ACT_HIDE_R || act == ACT_HIDE_L) {
        int touch_vis = (act == ACT_HIDE_R)
            ? (c->icon_right == 1u || (c->sw_left == 1u && c->icon_left == 1u))
            : (c->icon_left  == 1u || (c->sw_right == 1u && c->icon_right == 1u));
        int disp_vis = (*pdisp != DISP_NO_INFO && *pdisp != DISP_MON_OFF);
        if (disp_vis) {
            u32 enc = ((*pdisp) & 7u) + 1u;
            c->saved_disp = (c->saved_disp & ~(0xFu << shift)) | (enc << shift);
            *pdisp = DISP_NO_INFO;
        }
        if (touch_vis || disp_vis) {
            if (!c->swipe_mute) {
                c->swipe_cnt++;
                strcpy(c->last_hint, act == ACT_HIDE_R ? "SONY OFF \xC2\xB7 SWIPE 2X"
                                                       : "SONY OFF \xC2\xB7 SWIPE 2X");
                c->last_accent = UX_ACCENT_SLATE;
                if (c->dsb_val == 2u || c->dsb_val == 3u) c->dsb_val = 1u;
            }
            ref_apply_stock(c, act);
            return;
        }
        if (c->swipe_mute) return;
        c->swipe_mute = 1u;
        c->swipe_cnt++;
        strcpy(c->last_hint, act == ACT_HIDE_R ? "CLEAN VIEW \xC2\xB7 SWIPE SHOW"
                                               : "CLEAN VIEW \xC2\xB7 SWIPE SHOW");
        c->last_accent = UX_ACCENT_SLATE;
        if (c->dsb_val == 2u || c->dsb_val == 3u) c->dsb_val = 1u;
        return;
    }
    if (!c->swipe_mute) {
        u32 enc = (c->saved_disp >> shift) & 0xFu;
        if (enc != 0u) {
            c->saved_disp &= ~(0xFu << shift);
            if (*pdisp == DISP_NO_INFO) *pdisp = enc - 1u;
        }
        ref_apply_stock(c, act);
        return;
    }
    c->swipe_mute = 0u;
    c->swipe_cnt++;
    int sony_hid = (((c->saved_disp >> shift) & 0xFu) != 0u) ||
        ((act == ACT_SHOW_R)
            ? (c->icon_right == 0u || (c->sw_left == 1u && c->icon_left == 0u))
            : (c->icon_left  == 0u || (c->sw_right == 1u && c->icon_right == 0u)));
    if (sony_hid) {
        strcpy(c->last_hint, act == ACT_SHOW_R ? "HUD ON \xC2\xB7 SWIPE SONY"
                                               : "HUD ON \xC2\xB7 SWIPE SONY");
    } else {
        strcpy(c->last_hint, "CINEMA HUD \xC2\xB7 RESTORED");
    }
    c->last_accent = UX_ACCENT_TEAL;
    if (c->dsb_val == 2u || c->dsb_val == 3u) c->dsb_val = 1u;
}

static void test_reference_model(void) {
    struct ref_cam c;

    /* 1. Double Swipe Right (Sony DISP=ALL_INFO + Touch Icons visible -> #1 hides ALL Sony native icons; #2 hides Cinema HUD!) */
    memset(&c, 0, sizeof(c));
    c.sm = 3u; c.sw_right = 1u; c.sw_left = 1u; c.icon_left = 1u; c.icon_right = 1u;
    c.disp_movie = DISP_HISTOGRAM; c.has_xpan = 1u; c.swipe_ov = 1u; c.dsb_val = 2u;
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.stock_called == 1 && c.disp_movie == DISP_NO_INFO && ((c.saved_disp >> 4u) & 0xFu) == (DISP_HISTOGRAM + 1u) &&
        c.icon_right == 0u && c.icon_left == 0u && c.swipe_mute == 0u &&
        strcmp(c.last_hint, "SONY OFF \xC2\xB7 SWIPE 2X") == 0 && c.dsb_val == 1u,
        "Ref: 1st Swipe Right hides Sony DISP (NO_INFO) + Touch Icons & posts repeat hint");
    c.dsb_val = 3u;
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.stock_called == 0 && c.swipe_mute == 1u &&
        strcmp(c.last_hint, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0 && c.dsb_val == 1u,
        "Ref: 2nd Swipe Right hides ALL Cinema Lab overlays & posts restore hint");
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.stock_called == 0 && c.swipe_mute == 1u && c.last_hint[0] == '\0',
        "Ref: 3rd Swipe Right in Clean View is silent no-op");

    /* 2. Progressive 2-Step Swipe Left (1st restores Cinema HUD; 2nd restores Sony DISP=HISTOGRAM + Touch Icons!) */
    c.dsb_val = 2u;
    ref_swipe(&c, ACT_SHOW_R);
    CHK(c.stock_called == 0 && c.swipe_mute == 0u && c.disp_movie == DISP_NO_INFO &&
        c.icon_right == 0u && c.icon_left == 0u &&
        strcmp(c.last_hint, "HUD ON \xC2\xB7 SWIPE SONY") == 0 && c.last_accent == UX_ACCENT_TEAL,
        "Ref: 1st Swipe Left restores Cinema HUD while keeping Sony native hidden");
    ref_swipe(&c, ACT_SHOW_R);
    CHK(c.stock_called == 1 && c.swipe_mute == 0u && c.disp_movie == DISP_HISTOGRAM &&
        c.saved_disp == 0u && c.icon_right == 1u && c.icon_left == 1u && c.last_hint[0] == '\0',
        "Ref: 2nd Swipe Left restores exact Sony DISP mode (HISTOGRAM) + native Touch Icons");

    /* 3. Smart Single-Swipe Edge Case: Sony DISP already NO_INFO & Touch Icons hidden -> 1 swipe hides Cinema HUD! */
    c.disp_movie = DISP_NO_INFO; c.icon_left = 0u; c.icon_right = 0u; c.swipe_mute = 0u; c.swipe_ov = 1u;
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.stock_called == 0 && c.swipe_mute == 1u &&
        strcmp(c.last_hint, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0,
        "Ref: Smart Single-Swipe hides Cinema HUD on 1st swipe when Sony DISP & Touch Icons already hidden");

    /* 4. Real-silicon bug fix: Touch Icons ALREADY hidden (0) but Sony DISP still ALL_INFO (0) ->
     *    Swipe #1 hides Sony DISP to NO_INFO, Swipe #2 hides Cinema HUD! */
    c.sm = 2u; c.disp_still = DISP_ALL_INFO; c.icon_left = 0u; c.icon_right = 0u; c.swipe_mute = 0u; c.swipe_ov = 1u;
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.disp_still == DISP_NO_INFO && (c.saved_disp & 0xFu) == 1u && c.swipe_mute == 0u,
        "Ref: Touch Icons already hidden + DISP=ALL_INFO -> Swipe #1 switches Sony DISP to NO_INFO");
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.swipe_mute == 1u, "Ref: Swipe #2 then hides Cinema Lab overlays");

    /* 5. Wave 41: Movie/Stills with ZERO Cinema Lab overlays (swipe_ov == 0) STILL enters Stage 2 Clean Glass! */
    memset(&c, 0, sizeof(c));
    c.sm = 3u; c.sw_right = 1u; c.icon_right = 1u; c.disp_movie = DISP_ALL_INFO;
    c.has_xpan = 1u; c.swipe_ov = 0u; c.dsb_val = 2u;
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.disp_movie == DISP_NO_INFO && c.swipe_mute == 0u &&
        strcmp(c.last_hint, "SONY OFF \xC2\xB7 SWIPE 2X") == 0,
        "Ref W41 (ov==0): 1st Swipe Right hides Sony DISP & posts SWIPE 2X hint");
    ref_swipe(&c, ACT_HIDE_R);
    CHK(c.swipe_mute == 1u && strcmp(c.last_hint, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0,
        "Ref W41 (ov==0): 2nd Swipe Right enters Stage 2 True Clean Glass even with 0 overlays!");
    ref_swipe(&c, ACT_SHOW_R);
    CHK(c.swipe_mute == 0u, "Ref W41 (ov==0): 1st Swipe Left exits Clean Glass");
    ref_swipe(&c, ACT_SHOW_R);
    CHK(c.disp_movie == DISP_ALL_INFO && c.icon_right == 1u,
        "Ref W41 (ov==0): 2nd Swipe Left restores Sony DISP + Touch Icons");
}

#if defined(__aarch64__) && defined(__linux__)
static u64 run_swipe_tramp(u8 *arena, u64 tramp_off, int *regs_ok, int *sp_ok) {
    u64 entry = (u64)(arena + tramp_off);
    u64 io[8] = {
        0xCAFE0000ULL, 0xCAFE0001ULL, 0xCAFE0002ULL, 0xCAFE0003ULL,
        0xCAFE0004ULL, 0xCAFE0005ULL, 0xCAFE0006ULL, 0xCAFE0007ULL
    };
    u64 save[8];
    memcpy(save, io, sizeof(io));
    u64 sp_before = 0, sp_after = 0;
    u64 csave_ok = 0;
    __asm__ volatile(
        "mov x19, %[io]\n\t"
        "mov x20, %[fn]\n\t"
        "mov x21, #0x123\n\t"
        "mov x22, #0x567\n\t"
        "mov x23, #0x9ab\n\t"
        "mov %[sp0], sp\n\t"
        "ldp x0, x1, [x19, #0]\n\t"
        "ldp x2, x3, [x19, #16]\n\t"
        "ldp x4, x5, [x19, #32]\n\t"
        "ldp x6, x7, [x19, #48]\n\t"
        "blr x20\n\t"
        "mov %[sp1], sp\n\t"
        "stp x0, x1, [x19, #0]\n\t"
        "stp x2, x3, [x19, #16]\n\t"
        "stp x4, x5, [x19, #32]\n\t"
        "stp x6, x7, [x19, #48]\n\t"
        "mov %[cok], #0\n\t"
        "cmp x21, #0x123\n\t"
        "b.ne 1f\n\t"
        "cmp x22, #0x567\n\t"
        "b.ne 1f\n\t"
        "cmp x23, #0x9ab\n\t"
        "b.ne 1f\n\t"
        "mov %[cok], #1\n\t"
        "1:\n\t"
        : [sp0] "=&r"(sp_before), [sp1] "=&r"(sp_after), [cok] "=&r"(csave_ok)
        : [io] "r"(io), [fn] "r"(entry)
        : "x0","x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x16","x17",
          "x19","x20","x21","x22","x23","x30","cc","memory"
    );
    *sp_ok = (sp_before == sp_after);
    *regs_ok = (csave_ok == 1u &&
                io[1] == save[1] && io[2] == save[2] && io[3] == save[3] &&
                io[4] == save[4] && io[5] == save[5] && io[6] == save[6] && io[7] == save[7]);
    return io[0];
}

/* Simulate entering tramp_movie_020f from 0x01AC66F0 -> 0x01AC6A7C:
 *   stp x29, x30, [sp, #-0x30]!; mov x29, sp; str x19, [sp, #0x10];
 *   x19 = this_ptr, x1 = ev_ptr, w2 = ev_id. */
__attribute__((noinline)) static u64 run_movie_base_020f_tramp(u8 *arena, void *this_ptr, void *ev_ptr, u32 ev_id,
                                     int *regs_ok, int *sp_ok) {
    u64 entry = (u64)(arena + SWCU_TRAMP_MOVIE_020F);
    u64 args[4] = { (u64)this_ptr, (u64)ev_ptr, (u64)ev_id, entry };
    u64 sp_before = 0, sp_after = 0, csave_ok = 0, ret_v = 0;
    __asm__ volatile(
        "mov x9, %[args]\n\t"
        "mov x19, #0x191\n\t"
        "mov x20, #0x202\n\t"
        "mov x21, #0x212\n\t"
        "mov x22, #0x222\n\t"
        "mov x23, #0x232\n\t"
        "mov %[sp0], sp\n\t"
        "adr x30, 2f\n\t"
        "stp x29, x30, [sp, #-0x30]!\n\t"
        "mov x29, sp\n\t"
        "str x19, [sp, #0x10]\n\t"
        "ldp x19, x1, [x9, #0]\n\t"
        "ldp x2, x10, [x9, #16]\n\t"
        "br  x10\n\t"
        "2:\n\t"
        "mov %[rv], x0\n\t"
        "mov %[sp1], sp\n\t"
        "mov %[cok], #0\n\t"
        "cmp x19, #0x191\n\t"
        "b.ne 3f\n\t"
        "cmp x20, #0x202\n\t"
        "b.ne 3f\n\t"
        "cmp x21, #0x212\n\t"
        "b.ne 3f\n\t"
        "cmp x22, #0x222\n\t"
        "b.ne 3f\n\t"
        "cmp x23, #0x232\n\t"
        "b.ne 3f\n\t"
        "mov %[cok], #1\n\t"
        "3:\n\t"
        : [sp0] "=&r"(sp_before), [sp1] "=&r"(sp_after),
          [cok] "=&r"(csave_ok), [rv] "=&r"(ret_v)
        : [args] "r"(args)
        : "x0","x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x16","x17",
          "x19","x20","x21","x22","x23","x30","cc","memory"
    );
    *sp_ok = (sp_before == sp_after);
    *regs_ok = (csave_ok == 1u);
    return ret_v;
}

/* Mock sub-controller vtable[+0x10] process_event(sub_this, ev_ptr, ev_id) */
static u64 g_sub_last_this = 0, g_sub_last_ev = 0;
static u32 g_sub_last_id = 0, g_sub_calls = 0;
__attribute__((noinline)) static u32 mock_subctrl_process_event(void *sub_this, void *ev_ptr, u32 ev_id) {
    g_sub_last_this = (u64)sub_this;
    g_sub_last_ev   = (u64)ev_ptr;
    g_sub_last_id   = ev_id;
    g_sub_calls++;
    return 0x20F0u | (ev_id & 0xFu);
}

static void emit_stock_cont_stub(u32 *p, u32 tag_val) {
    p[0] = 0x52800009u | ((tag_val & 0xFFFFu) << 5); /* movz w9, #tag_val */
    p[1] = 0xD350FC0Au;                              /* lsr  x10, x0, #16 */
    p[2] = 0x52995FCBu;                              /* movz w11, #0xCAFE */
    p[3] = 0x6B0B015Fu;                              /* cmp  w10, w11 */
    p[4] = 0x52975A0Au;                              /* movz w10, #0xBAD0 */
    p[5] = 0x1A8A0120u;                              /* csel w0, w9, w10, eq */
    p[6] = 0xA8C47BFDu;                              /* ldp  x29, x30, [sp], #0x40 */
    p[7] = 0xD65F03C0u;                              /* ret */
}

/* Emit realistic AArch64 stubs matching Ver. 2.01 prologues at PRM_LOCK/UNLOCK/FF0/218!
 * Each stub logs its call into a counters block via PC-relative ADR so we prove every call fired! */
static void emit_prm_stub(u32 *p, u32 prologue_w0, u32 is_218) {
    if (is_218) {
        /* 0x02506218 stock prologue[0] = mov w1, #1 (0x52800021) */
        p[0] = prologue_w0;        /* mov w1, #1 */
        p[1] = 0x100000E9u;        /* adr x9, .+28 (points to p[8] counter) */
        p[2] = 0xB940012Au;        /* ldr w10, [x9] */
        p[3] = 0x1100054Au;        /* add w10, w10, #1 */
        p[4] = 0xB900012Au;        /* str w10, [x9] */
        p[5] = 0xB9000520u;        /* str w0, [x9, #4] (last prm_id) */
        p[6] = 0xD65F03C0u;        /* ret */
        p[7] = 0xD503201Fu;        /* nop */
        p[8] = 0u;                 /* call_count */
        p[9] = 0u;                 /* last_arg0 */
    } else {
        /* prologue_w0 = #-0x70! (0xA9B97BFD), #-0x40! (0xA9BC7BFD), or #-0x30! (0xA9BD7BFD) */
        u32 epilogue = (prologue_w0 == 0xA9B97BFDu) ? 0xA8C77BFDu
                     : (prologue_w0 == 0xA9BD7BFDu) ? 0xA8C37BFDu : 0xA8C47BFDu;
        p[0] = prologue_w0;
        p[1] = 0x10000109u;        /* adr x9, .+32 (points to p[9] counter) */
        p[2] = 0xB940012Au;        /* ldr w10, [x9] */
        p[3] = 0x1100054Au;        /* add w10, w10, #1 */
        p[4] = 0xB900012Au;        /* str w10, [x9] */
        p[5] = 0xB9000520u;        /* str w0, [x9, #4] (last arg0 low32) */
        p[6] = epilogue;
        p[7] = 0xD65F03C0u;        /* ret */
        p[8] = 0xD503201Fu;        /* nop */
        p[9] = 0u;                 /* call_count */
        p[10] = 0u;                /* last_arg0 */
    }
}

/* Emit realistic AArch64 stubs for osd_transfer_sender::getInstance (0x017937FC) & hideCpWidget (0x01793BB4)! */
static void emit_cpw_inst_stub(u32 *p) {
    p[0] = 0xA9BD7BFDu;        /* stp x29, x30, [sp, #-0x30]! (exact Ver. 2.01 prologue!) */
    p[1] = 0x100000A0u;        /* adr x0, .+20 (returns non-null fake mgr @ p[6]) */
    p[2] = 0xA8C37BFDu;        /* ldp x29, x30, [sp], #0x30 */
    p[3] = 0xD65F03C0u;        /* ret */
    p[4] = 0xD503201Fu;
    p[5] = 0xD503201Fu;
    p[6] = 0x4D575043u;        /* fake mgr magic 'CPWM' */
}

static void emit_cpw_hide_stub(u32 *p) {
    p[0] = 0xA9BE7BFDu;        /* stp x29, x30, [sp, #-0x20]! (exact Ver. 2.01 prologue!) */
    p[1] = 0x10000109u;        /* adr x9, .+32 (points to p[9] counter) */
    p[2] = 0xB940012Au;        /* ldr w10, [x9] */
    p[3] = 0x1100054Au;        /* add w10, w10, #1 */
    p[4] = 0xB900012Au;        /* str w10, [x9] */
    p[5] = 0xB9000521u;        /* str w1, [x9, #4] (last hide arg) */
    p[6] = 0xA8C27BFDu;        /* ldp x29, x30, [sp], #0x20 */
    p[7] = 0xD65F03C0u;        /* ret */
    p[8] = 0xD503201Fu;
    p[9] = 0u;                 /* call_count */
    p[10] = 99u;               /* last_hide_mode */
}

static struct ux_toast_slot *find_latest_uxmb(struct ux_toast_bus *bus) {
    struct ux_toast_slot *best = NULL;
    for (int k = 0; k < 4; k++) {
        if (bus->slots[k].seq > bus->read_seq) {
            if (!best || bus->slots[k].seq > best->seq) best = &bus->slots[k];
        }
    }
    return best;
}

static void consume_uxmb(struct ux_toast_bus *bus) {
    bus->read_seq = bus->write_seq;
}

static void test_real_aarch64_cave(void) {
    size_t span = 0x08040000UL;
    u8 *arena = (u8 *)mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(arena != MAP_FAILED, "AArch64 129MB appFw arena mmap");
    if (arena == MAP_FAILED) return;

    CHK(mprotect(arena + 0x01654000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "cave page RWX");
    CHK(mprotect(arena + 0x01793000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "cpwidget pages RWX");
    CHK(mprotect(arena + 0x01AC6000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "base_020f page RWX");
    CHK(mprotect(arena + 0x020E0000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "hook pages RWX");
    CHK(mprotect(arena + 0x024CB000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "prop_flush page RWX");
    CHK(mprotect(arena + 0x02506000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "prm notify pages RWX");
    CHK(mprotect(arena + 0x02E06000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "prm lock pages RWX");
    CHK(mprotect(arena + 0x05A31000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "xpan leaf page RW");
    CHK(mprotect(arena + 0x05B88000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "dsb GOT page RW");
    CHK(mprotect(arena + 0x05C1E000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "dsb bss page RW");
    CHK(mprotect(arena + 0x07E5D000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "sysmode/guard page RW");
    CHK(mprotect(arena + 0x07E72000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "swipe settings page RW");
    CHK(mprotect(arena + 0x07E76000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "disp_mon_0930_093E page RW");
    CHK(mprotect(arena + 0x07E81000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "disp_lv_0F3B page RW");
    CHK(mprotect(arena + 0x07EDA000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "disp_1A61 page RW");
    CHK(mprotect(arena + 0x0802B000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "disp_lv_3552_3553 page RW");
    CHK(mprotect(arena + 0x07EF5000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "icon active page RW");

    memcpy(arena + SWCU_CAVE_VA, SWCU_CAVE_BYTES, sizeof(SWCU_CAVE_BYTES));
    CHK(*(u32 *)(arena + SWCU_CAVE_VA) == 0x55435753u, "A64 cave header magic == 'SWCU'");
    CHK(*(u32 *)(arena + SWCU_CAVE_VA + 4u) == 1u,     "A64 cave header version == 1");

    emit_stock_cont_stub((u32 *)(arena + 0x020E107CUL), 0x1001u);
    emit_stock_cont_stub((u32 *)(arena + 0x020E1000UL), 0x1002u);
    emit_stock_cont_stub((u32 *)(arena + 0x020E0E64UL), 0x1003u);
    emit_stock_cont_stub((u32 *)(arena + 0x020E0DE8UL), 0x1004u);
    /* Exact Ver. 2.01 0x01AC67D4 sub-controller tail-call sequence */
    {
        u32 *bcont = (u32 *)(arena + 0x01AC67D4UL);
        bcont[0] = 0xF9400003u; /* ldr x3, [x0] */
        bcont[1] = 0xF9400BF3u; /* ldr x19, [sp, #0x10] */
        bcont[2] = 0xF9400863u; /* ldr x3, [x3, #0x10] */
        bcont[3] = 0xA8C37BFDu; /* ldp x29, x30, [sp], #0x30 */
        bcont[4] = 0xD61F0060u; /* br x3 */
    }

    u32 *st_lock   = (u32 *)(arena + APPFW_PRM_LOCK_OFF);
    u32 *st_unlock = (u32 *)(arena + APPFW_PRM_UNLOCK_OFF);
    u32 *st_ff0    = (u32 *)(arena + APPFW_PRM_FF0_OFF);
    u32 *st_218    = (u32 *)(arena + APPFW_PRM_218_OFF);
    u32 *st_flush  = (u32 *)(arena + APPFW_PROP_FLUSH_OFF);
    u32 *st_cpwi   = (u32 *)(arena + APPFW_CPW_INST_OFF);
    u32 *st_cpwh   = (u32 *)(arena + APPFW_CPW_HIDE_OFF);
    emit_prm_stub(st_lock,   0xA9B97BFDu, 0u);
    emit_prm_stub(st_unlock, 0xA9B97BFDu, 0u);
    emit_prm_stub(st_ff0,    0xA9BC7BFDu, 0u);
    emit_prm_stub(st_218,    0x52800021u, 1u);
    emit_prm_stub(st_flush,  0xA9BD7BFDu, 0u);
    emit_cpw_inst_stub(st_cpwi);
    emit_cpw_hide_stub(st_cpwh);

    u8 *xpan_mem = (u8 *)mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(xpan_mem != MAP_FAILED, "AArch64 xpan_stills mock pages mmap");
    memset(xpan_mem, 0, 0x2000);
    struct fake_xpan_hdr *xh = (struct fake_xpan_hdr *)xpan_mem;
    u8 *xdata = xpan_mem + 0x1000;
    struct ux_toast_bus *bus = (struct ux_toast_bus *)(xdata + XPAN_UXMB_OFF);
    volatile u32 *p_saved = (volatile u32 *)(xdata + XPAN_SAVED_DISP_OFF);
    volatile u32 *p_mute  = (volatile u32 *)(xdata + XPAN_SWIPE_MUTE_OFF);
    volatile u32 *p_ov    = (volatile u32 *)(xdata + XPAN_SWIPE_OV_OFF);
    volatile u32 *p_cnt   = (volatile u32 *)(xdata + XPAN_SWIPE_CNT_OFF);

    xh->magic = XPAN_MAGIC;
    xh->version = 1u;
    xh->base = (u64)arena;
    xh->data = (u64)xdata;
    xh->e_avail = 0x40u;
    xh->uxmb_magic = UXMB_MAGIC;
    xh->uxmb_data_off = XPAN_UXMB_OFF;

    *(u64 *)(arena + APPFW_LEAF_AVAIL_OFF) = (u64)(xpan_mem + 0x40u);
    *(u64 *)(arena + APPFW_DSB_GOT_OFF)    = (u64)(arena + APPFW_DSB_OFF);

    volatile u32 *p_sm         = (volatile u32 *)(arena + APPFW_SYSMODE_OFF);
    volatile u32 *p_g183       = (volatile u32 *)(arena + APPFW_GUARD183_OFF);
    volatile u32 *p_sw_r       = (volatile u32 *)(arena + APPFW_SW_RIGHT_OFF);
    volatile u32 *p_sw_l       = (volatile u32 *)(arena + APPFW_SW_LEFT_OFF);
    volatile u32 *p_disp_mon   = (volatile u32 *)(arena + APPFW_DISP_LV_UNIF_OFF);
    volatile u32 *p_disp_mon8  = (volatile u32 *)(arena + APPFW_DISP_LV_UNIF_OFF + 0x08UL);
    volatile u32 *p_disp_st    = (volatile u32 *)(arena + APPFW_DISP_LV_ST_OFF);
    volatile u32 *p_disp_st8   = (volatile u32 *)(arena + APPFW_DISP_LV_ST_OFF   + 0x08UL);
    volatile u32 *p_disp_mv    = (volatile u32 *)(arena + APPFW_DISP_LV_MV_OFF);
    volatile u32 *p_disp_mv8   = (volatile u32 *)(arena + APPFW_DISP_LV_MV_OFF   + 0x08UL);
    volatile u32 *p_m_unif     = (volatile u32 *)(arena + APPFW_DISP_MON_OFF);
    volatile u32 *p_m_st       = (volatile u32 *)(arena + APPFW_DISP_ST_MON_OFF);
    volatile u32 *p_m_mv       = (volatile u32 *)(arena + APPFW_DISP_MV_MON_OFF);
    volatile u32 *p_1a61       = (volatile u32 *)(arena + APPFW_DISP_1A61_OFF);
    volatile u32 *p_1a61_8     = (volatile u32 *)(arena + APPFW_DISP_1A61_OFF    + 0x08UL);
    volatile u32 *p_meta_mon   = (volatile u32 *)(arena + APPFW_DISP_LV_UNIF_OFF + 0x18UL);
    volatile u32 *p_meta_st    = (volatile u32 *)(arena + APPFW_DISP_LV_ST_OFF   + 0x18UL);
    volatile u32 *p_meta_mv    = (volatile u32 *)(arena + APPFW_DISP_LV_MV_OFF   + 0x18UL);
    volatile u32 *p_vis_l      = (volatile u32 *)(arena + APPFW_ICON_LEFT_OFF);
    volatile u32 *p_vis_l8     = (volatile u32 *)(arena + APPFW_ICON_LEFT_OFF    + 0x08UL);
    volatile u32 *p_vis_r      = (volatile u32 *)(arena + APPFW_ICON_RIGHT_OFF);
    volatile u32 *p_vis_r8     = (volatile u32 *)(arena + APPFW_ICON_RIGHT_OFF   + 0x08UL);
    volatile u32 *p_dsb        = (volatile u32 *)(arena + APPFW_DSB_OFF);
    u32 shad_mon = 0u, shad_still = 0u, shad_movie = 0u, shad_093e = 0u, shad_1a61 = 0u, shad_vl = 0u;
    *(u64 *)(arena + APPFW_DISP_LV_UNIF_OFF + 0x10UL) = (u64)&shad_mon;
    *(u64 *)(arena + APPFW_DISP_LV_ST_OFF   + 0x10UL) = (u64)&shad_still;
    *(u64 *)(arena + APPFW_DISP_LV_MV_OFF   + 0x10UL) = (u64)&shad_movie;
    *(u64 *)(arena + APPFW_DISP_MV_MON_OFF  + 0x10UL) = (u64)&shad_093e;
    *(u64 *)(arena + APPFW_DISP_1A61_OFF    + 0x10UL) = (u64)&shad_1a61;
    *(u64 *)(arena + APPFW_ICON_LEFT_OFF    + 0x10UL) = (u64)&shad_vl;
    /* Sentinel flags in [+0x18] (PrmMeta mode-enable flags): MUST NEVER be clobbered! */
    *p_meta_mon = 0x01010101u;
    *p_meta_st  = 0x01010101u;
    *p_meta_mv  = 0x01010101u;

    __builtin___clear_cache((char *)(arena + 0x01654000UL), (char *)(arena + 0x01656000UL));
    __builtin___clear_cache((char *)(arena + 0x01793000UL), (char *)(arena + 0x01795000UL));
    __builtin___clear_cache((char *)(arena + 0x01AC6000UL), (char *)(arena + 0x01AC8000UL));
    __builtin___clear_cache((char *)(arena + 0x020E0000UL), (char *)(arena + 0x020E2000UL));
    __builtin___clear_cache((char *)(arena + 0x024CB000UL), (char *)(arena + 0x024CD000UL));
    __builtin___clear_cache((char *)(arena + 0x02506000UL), (char *)(arena + 0x02508000UL));
    __builtin___clear_cache((char *)(arena + 0x02E06000UL), (char *)(arena + 0x02E08000UL));

    int rok = 0, sok = 0;
    u64 r;
    struct ux_toast_slot *sl;

    /* ---- Case A: Movie Double Swipe Right (DISP=HISTOGRAM + Touch Icons -> #1 hides ALL 5 DISP PRMs + PROP_FLUSH + CP widgets; #2 hides Cinema HUD!) ---- */
    *p_sm = 3u; *p_g183 = 0u; *p_sw_r = 1u; *p_sw_l = 1u; *p_vis_l = 1u; *p_vis_r = 1u;
    *p_disp_mon = DISP_ALL_INFO; *p_disp_mon8 = DISP_ALL_INFO; shad_mon = DISP_ALL_INFO; /* stale unified=0 while Movie=2! */
    *p_disp_mv = DISP_HISTOGRAM; *p_disp_mv8 = DISP_HISTOGRAM; shad_movie = DISP_HISTOGRAM;
    *p_m_unif = DISP_HISTOGRAM; *p_m_mv = DISP_HISTOGRAM; shad_093e = DISP_HISTOGRAM;
    *p_1a61 = 5u; *p_1a61_8 = 5u; shad_1a61 = 5u; *p_saved = 0u;
    *p_mute = 0u; *p_ov = 1u; *p_cnt = 0u; *p_dsb = 2u;

    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    sl = find_latest_uxmb(bus);
    CHK(r == 0x1001u && rok && sok, "A64: 1st Swipe Right passes to stock HIDE_RIGHT with regs/sp intact");
    CHK(*p_disp_mon == DISP_NO_INFO && *p_disp_mon8 == DISP_NO_INFO && shad_mon == DISP_NO_INFO &&
        *p_disp_mv == DISP_NO_INFO && *p_disp_mv8 == DISP_NO_INFO && shad_movie == DISP_NO_INFO &&
        *p_m_unif == DISP_NO_INFO && *p_m_mv == DISP_NO_INFO && shad_093e == DISP_NO_INFO &&
        *p_1a61 == 3u && *p_1a61_8 == 3u && shad_1a61 == 3u &&
        *p_meta_mon == 0x01010101u && *p_meta_mv == 0x01010101u &&
        ((*p_saved >> 4u) & 0xFu) == (DISP_HISTOGRAM + 1u),
        "A64: 1st Swipe Right switches ALL 5 DISP PRMs (0x0F3B/0x3553/0x0930/0x093E->1, 0x1A61->3), preserves [+0x18], & saves true Movie DISP=2!");
    CHK(st_lock[9] == 1u && st_unlock[9] == 1u && st_ff0[9] == 7u && st_ff0[10] == 0x22F5u &&
        st_218[8] == 7u && st_218[9] == 0x22F5u && st_flush[9] == 1u && st_cpwh[9] == 1u && st_cpwh[10] == 1u &&
        *p_vis_l == 0u && *p_vis_r == 0u && (*p_saved & 0x300u) == 0x300u,
        "A64: 1st Swipe Right hides & notifies ALL 7 PRMs (5 DISP + 0x22F4/0x22F5) + PROP_FLUSH + hideCpWidget(1)!");
    CHK(*p_mute == 0u && *p_cnt == 1u && *p_dsb == 1u && sl != NULL &&
        strcmp(sl->text, "SONY OFF \xC2\xB7 SWIPE 2X") == 0,
        "A64: 1st Swipe Right posts 'SONY OFF · SWIPE 2X' & wakes GFX");

    *p_vis_r = 0u; *p_vis_l = 0u; *p_dsb = 3u;

    /* 2nd Swipe Right: Sony DISP==NO_INFO & Touch Icons==0 -> sets swipe_clean_mute=1 & guarantees hideCpWidget(1)! */
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    sl = find_latest_uxmb(bus);
    CHK(r == 1u && rok && sok && *p_mute == 1u && *p_cnt == 2u && *p_dsb == 1u &&
        st_cpwh[9] == 2u && st_cpwh[10] == 1u &&
        sl != NULL && strcmp(sl->text, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0,
        "A64: 2nd Swipe Right hides ALL Cinema Lab overlays, keeps hideCpWidget(1) & posts restore hint");
    consume_uxmb(bus);

    /* 3rd Swipe Right while in Clean View -> silent consumed no-op! */
    *p_dsb = 2u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 1u && rok && sok && *p_mute == 1u && *p_cnt == 2u && find_latest_uxmb(bus) == NULL && *p_dsb == 2u,
        "A64: 3rd Swipe Right in Clean View is silent no-op");

    /* ---- Case B: Progressive 2-Step Swipe Left (1st restores Cinema HUD; 2nd restores Sony DISP=HISTOGRAM + Touch!) ---- */
    *p_dsb = 2u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    sl = find_latest_uxmb(bus);
    CHK(r == 1u && rok && sok && *p_mute == 0u && *p_disp_mv == DISP_NO_INFO &&
        sl != NULL && sl->accent == UX_ACCENT_TEAL &&
        strcmp(sl->text, "HUD ON \xC2\xB7 SWIPE SONY") == 0,
        "A64: 1st Swipe Left restores Cinema HUD while keeping Sony DISP at NO_INFO");
    consume_uxmb(bus);

    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && rok && sok && *p_disp_mon == DISP_HISTOGRAM && *p_disp_mon8 == DISP_HISTOGRAM && shad_mon == DISP_HISTOGRAM &&
        *p_disp_mv == DISP_HISTOGRAM && *p_disp_mv8 == DISP_HISTOGRAM && shad_movie == DISP_HISTOGRAM &&
        *p_m_unif == DISP_HISTOGRAM && *p_m_mv == DISP_HISTOGRAM && shad_093e == DISP_HISTOGRAM &&
        *p_1a61 == 5u && *p_1a61_8 == 5u && shad_1a61 == 5u && *p_meta_mv == 0x01010101u &&
        *p_saved == 0u && *p_vis_l == 1u && *p_vis_r == 1u && st_ff0[9] == 14u && st_218[8] == 14u && st_flush[9] == 2u &&
        st_cpwh[9] == 3u && st_cpwh[10] == 0u,
        "A64: 2nd Swipe Left restores ALL 7 PRMs (DISP=HISTOGRAM, 0x1A61=5, 0x22F4/0x22F5=1) + PROP_FLUSH + hideCpWidget(0)!");
    *p_vis_r = 1u; *p_vis_l = 1u;

    /* ---- Case C: Stills Mode (sm==2) with Touch Icons ALREADY OFF (0) & 0x3552==NO_INFO but unified 0x0F3B==ALL_INFO! ---- */
    *p_sm = 2u; *p_vis_r = 0u; *p_vis_l = 0u;
    *p_disp_mon = DISP_ALL_INFO; *p_disp_mon8 = DISP_ALL_INFO; shad_mon = DISP_ALL_INFO;
    *p_disp_st = DISP_NO_INFO; *p_disp_st8 = DISP_NO_INFO; shad_still = DISP_NO_INFO;
    *p_m_st = DISP_ALL_INFO; *p_1a61 = 1u;
    *p_mute = 0u; *p_ov = 1u; *p_dsb = 2u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 0x1001u && rok && sok && *p_disp_mon == DISP_NO_INFO && *p_disp_mon8 == DISP_NO_INFO && shad_mon == DISP_NO_INFO &&
        *p_disp_st == DISP_NO_INFO && *p_disp_st8 == DISP_NO_INFO && shad_still == DISP_NO_INFO &&
        *p_m_st == DISP_NO_INFO && *p_1a61 == 3u && *p_meta_st == 0x01010101u &&
        (*p_saved & 0xFu) == 1u && st_flush[9] == 3u &&
        st_cpwh[10] == 1u && *p_mute == 0u,
        "A64: Stills Swipe #1 catches unified PRM 0x0F3B==ALL_INFO, updates 0x0937+0x1A61+PROP_FLUSH & hides CP!");
    consume_uxmb(bus);

    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 1u, "A64: Stills Swipe #2 then enters Full Clean View");
    consume_uxmb(bus);

    /* Restore Stills step 1 -> Cinema HUD, step 2 -> DISP=ALL_INFO + hideCpWidget(0)! */
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 0u && *p_disp_mon == DISP_NO_INFO && *p_disp_st == DISP_NO_INFO,
        "A64: Stills Show #1 restores Cinema HUD");
    consume_uxmb(bus);
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && *p_disp_mon == DISP_ALL_INFO && shad_mon == DISP_ALL_INFO &&
        *p_disp_st == DISP_ALL_INFO && shad_still == DISP_ALL_INFO && *p_m_st == DISP_ALL_INFO &&
        *p_1a61 == 1u && (*p_saved & 0xFu) == 0u && st_flush[9] == 4u &&
        st_cpwh[10] == 0u,
        "A64: Stills Show #2 restores ALL 5 Stills DISP PRMs (ALL_INFO, 0x1A61=1) + PROP_FLUSH + hideCpWidget(0)!");

    /* ---- Case D: Smart Single-Swipe when BOTH Sony DISP PRMs ALREADY NO_INFO & Touch Icons ALREADY 0 ---- */
    *p_disp_mon = DISP_NO_INFO; *p_disp_st = DISP_NO_INFO; *p_vis_r = 0u; *p_vis_l = 0u; *p_mute = 0u; *p_ov = 1u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 1u && st_cpwh[10] == 1u,
        "A64: Smart Single-Swipe enters Clean View & calls hideCpWidget(1) even when DISP==NO_INFO");
    consume_uxmb(bus);

    /* Unconditional hideCpWidget(0) on Swipe Left restore even when saved_disp == 0 (manual DISP or pre-existing NO_INFO)! */
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 0u, "A64: Show #1 restores Cinema HUD from Smart Single-Swipe");
    consume_uxmb(bus);
    u32 cpw_before = st_cpwh[9];
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && st_cpwh[9] == cpw_before + 1u && st_cpwh[10] == 0u,
        "A64: Show #2 UNCONDITIONALLY calls hideCpWidget(0) even when saved_disp == 0!");

    /* ---- Case F (Wave 40 Movie Asymmetric Touch-Swipe Fix): sw_left_cfg == 0 while left touch icons (0x22F4) == 1! ---- */
    *p_sm = 3u; *p_sw_r = 1u; *p_sw_l = 0u; *p_vis_r = 0u; *p_vis_l = 1u; *p_vis_l8 = 1u; shad_vl = 1u;
    *p_disp_mon = DISP_NO_INFO; *p_disp_mv = DISP_NO_INFO; *p_saved = 0u; *p_mute = 0u; *p_ov = 1u;
    u32 flush_before_f = st_flush[9];
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 0x1001u && rok && sok && *p_vis_l == 0u && *p_vis_l8 == 0u && shad_vl == 0u &&
        (*p_saved & 0x100u) == 0x100u && st_ff0[10] == 0x22F4u && st_218[9] == 0x22F4u &&
        st_flush[9] == flush_before_f + 1u && st_cpwh[10] == 1u && *p_mute == 0u,
        "A64: Movie Swipe Right hides opposite-side Left touch icon (PRM 0x22F4) even when sw_left_cfg==0 + PROP_FLUSH!");
    consume_uxmb(bus);

    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 1u, "A64: 2nd Swipe Right then enters Full Clean View");
    consume_uxmb(bus);

    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 1u && *p_mute == 0u && *p_vis_l == 0u, "A64: Show #1 restores Cinema HUD while keeping 0x22F4 hidden");
    consume_uxmb(bus);

    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && *p_vis_l == 1u && *p_vis_l8 == 1u && shad_vl == 1u &&
        (*p_saved & 0x300u) == 0u && st_ff0[10] == 0x22F4u && st_218[9] == 0x22F4u &&
        st_flush[9] == flush_before_f + 2u && st_cpwh[10] == 0u,
        "A64: Show #2 restores opposite-side Left touch icon (PRM 0x22F4=1) + PROP_FLUSH + hideCpWidget(0)!");
    (void)p_vis_r8;

    /* ---- Case G (Wave 41): 0-Overlay Movie User (XPAN_SWIPE_OV_OFF == 0) Double-Swipe -> Clean Glass! ---- */
    *p_sm = 3u; *p_g183 = 0u; *p_sw_r = 1u; *p_sw_l = 1u; *p_vis_l = 1u; *p_vis_r = 1u;
    *p_disp_mon = DISP_ALL_INFO; *p_disp_mv = DISP_ALL_INFO; *p_m_unif = DISP_ALL_INFO; *p_m_mv = DISP_ALL_INFO;
    *p_saved = 0u; *p_mute = 0u; *p_ov = 0u; *p_dsb = 2u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    sl = find_latest_uxmb(bus);
    CHK(r == 0x1001u && rok && sok && *p_disp_mv == DISP_NO_INFO && *p_mute == 0u &&
        sl != NULL && strcmp(sl->text, "SONY OFF \xC2\xB7 SWIPE 2X") == 0,
        "A64 W41 (ov==0): 1st Swipe Right hides Sony DISP & posts SWIPE 2X hint even with 0 overlays!");
    consume_uxmb(bus);
    *p_vis_l = 0u; *p_vis_r = 0u; *p_dsb = 3u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_HIDE_R, &rok, &sok);
    sl = find_latest_uxmb(bus);
    CHK(r == 1u && rok && sok && *p_mute == 1u && *p_dsb == 1u &&
        sl != NULL && strcmp(sl->text, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0,
        "A64 W41 (ov==0): 2nd Swipe Right activates Stage 2 Clean Glass (swipe_mute==1) with 0 overlays!");
    consume_uxmb(bus);
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 1u && rok && sok && *p_mute == 0u,
        "A64 W41 (ov==0): 1st Swipe Left clears swipe_mute==0");
    consume_uxmb(bus);
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && rok && sok && *p_disp_mv == DISP_ALL_INFO && *p_vis_r == 1u && *p_saved == 0u,
        "A64 W41 (ov==0): 2nd Swipe Left restores Sony Movie DISP + Touch Icons cleanly!");

    /* ---- Case H (Wave 45 Photo 4 Fix): Movie/S&Q/EVF Base Controller 0x01AC6A7C (0x020F010A..010D)! ---- */
    {
        u64 fake_vtbl[4] = { 0ULL, 0ULL, (u64)&mock_subctrl_process_event, 0ULL };
        u64 fake_sub[2]  = { (u64)fake_vtbl, 0x55AAULL };
        u8  fake_ctrl[0x100];
        u32 fake_ev[4]   = { 0u, 0u, 0x020F010Du, 0u };
        memset(fake_ctrl, 0, sizeof(fake_ctrl));
        *(u64 *)(fake_ctrl + 0x80) = (u64)fake_sub;

        *p_sm = 3u; *p_g183 = 0u; *p_sw_r = 1u; *p_sw_l = 1u; *p_vis_l = 1u; *p_vis_r = 1u;
        *p_disp_mon = DISP_ALL_INFO; *p_disp_mv = DISP_ALL_INFO; *p_m_unif = DISP_ALL_INFO; *p_m_mv = DISP_ALL_INFO;
        *p_1a61 = 1u; *p_saved = 0u; *p_mute = 0u; *p_ov = 1u; *p_dsb = 2u;
        g_sub_calls = 0u;

        /* 1st Movie Swipe Right (0x020F010D = HIDE_R) via 0x01AC6A7C */
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F010Du, &rok, &sok);
        sl = find_latest_uxmb(bus);
        CHK(r == 0x20FDu && rok && sok && g_sub_calls == 1u &&
            g_sub_last_this == (u64)fake_sub && g_sub_last_ev == (u64)fake_ev && g_sub_last_id == 0x020F010Du &&
            *p_disp_mv == DISP_NO_INFO && *p_disp_mon == DISP_NO_INFO && *p_1a61 == 3u &&
            *p_vis_l == 0u && *p_vis_r == 0u && st_cpwh[10] == 1u && *p_mute == 0u &&
            sl != NULL && strcmp(sl->text, "SONY OFF \xC2\xB7 SWIPE 2X") == 0,
            "A64 W45 Movie 0x01AC6A7C: 1st Swipe Right (0x020F010D) hides ALL Movie DISP PRMs + Touch + CPW & forwards to [x19,#0x80]!");
        consume_uxmb(bus);

        /* 2nd Movie Swipe Right -> Stage 2 Clean Glass (consumes & pops [sp,#0x30] frame cleanly!) */
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F010Du, &rok, &sok);
        sl = find_latest_uxmb(bus);
        CHK(r == 1u && rok && sok && g_sub_calls == 1u && *p_mute == 1u && st_cpwh[10] == 1u &&
            sl != NULL && strcmp(sl->text, "CLEAN VIEW \xC2\xB7 SWIPE SHOW") == 0,
            "A64 W45 Movie 0x01AC6A7C: 2nd Swipe Right enters Clean Glass & pops 0x30 frame without calling sub-ctrl!");
        consume_uxmb(bus);

        /* 1st Movie Swipe Left (0x020F010C = SHOW_R) -> restores Cinema HUD */
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F010Cu, &rok, &sok);
        CHK(r == 1u && rok && sok && g_sub_calls == 1u && *p_mute == 0u && *p_disp_mv == DISP_NO_INFO,
            "A64 W45 Movie 0x01AC6A7C: 1st Swipe Left (0x020F010C) restores Cinema HUD");
        consume_uxmb(bus);

        /* 2nd Movie Swipe Left (0x020F010C = SHOW_R) -> restores Movie DISP=ALL_INFO + Touch Icons + hideCpWidget(0) */
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F010Cu, &rok, &sok);
        CHK(r == 0x20FCu && rok && sok && g_sub_calls == 2u && g_sub_last_id == 0x020F010Cu &&
            *p_disp_mv == DISP_ALL_INFO && *p_1a61 == 1u && *p_vis_l == 1u && *p_vis_r == 1u &&
            st_cpwh[10] == 0u && *p_saved == 0u,
            "A64 W45 Movie 0x01AC6A7C: 2nd Swipe Left restores ALL Movie DISP PRMs + Touch + hideCpWidget(0)!");

        /* Unrelated 0x020F0001 event passes straight through untouched */
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F0001u, &rok, &sok);
        CHK(r == 0x20F1u && rok && sok && g_sub_calls == 3u && g_sub_last_id == 0x020F0001u,
            "A64 W45 Movie 0x01AC6A7C: non-swipe 0x020F0001 passes straight through untouched");

        /* NULL [x19, #0x80] guard pops 0x30 frame cleanly and returns 0 */
        *(u64 *)(fake_ctrl + 0x80) = 0ULL;
        r = run_movie_base_020f_tramp(arena, fake_ctrl, fake_ev, 0x020F0001u, &rok, &sok);
        CHK(r == 0u && rok && sok && g_sub_calls == 3u,
            "A64 W45 Movie 0x01AC6A7C: NULL [x19,#0x80] safely pops 0x30 frame and returns 0");
    }

    /* ---- Case E: Non-LiveView & xpan unloaded passthrough safety ---- */
    *p_sm = 4u; *p_mute = 1u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && rok && sok && *p_mute == 1u, "A64: Playback sm==4 passes straight through");
    *p_sm = 3u; *p_g183 = 1u;
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && rok && sok && *p_mute == 1u, "A64: guard_0x183==1 passes straight through");
    *p_g183 = 0u;
    *(u64 *)(arena + APPFW_LEAF_AVAIL_OFF) = (u64)(arena + 0x01800000UL);
    r = run_swipe_tramp(arena, SWCU_TRAMP_SHOW_R, &rok, &sok);
    CHK(r == 0x1003u && rok && sok && *p_mute == 1u, "A64: xpan unloaded passes straight through");

    munmap(xpan_mem, 0x2000);
    munmap(arena, span);
}
#endif

int main(void) {
    test_reference_model();
#if defined(__aarch64__) && defined(__linux__)
    test_real_aarch64_cave();
#endif
    if (g_fail) {
        fprintf(stderr, "FAILED: %d passed, %d failed\n", g_pass, g_fail);
        return 1;
    }
    printf("ALL %d ASSERTIONS PASSED (test_swipe_clean_ui_v1%s)\n",
           g_pass,
#if defined(__aarch64__) && defined(__linux__)
           " + REAL AArch64 cave"
#else
           " host"
#endif
    );
    return 0;
}
