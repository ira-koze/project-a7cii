/*
 * test_evf_dsq_v1.c — Pure-C host test suite + real-binary ARMv7 Thumb-2 execution harness
 *                     for evffill_c2_v1 (Levels 16/17) + dsqmenu_c2_v2 / evf_dsq_block.c (Levels 36/37/38)
 *
 * Compiles with: zig cc -O2 -Wall -Wextra -Werror -DHOST_TEST
 * Executes directly against unpacked Ver. 2.01 cpapp-b.bin:
 *   1. 72/72 bit-exact stock VDF parity across all 6 panels x 6 pic codes x flag235 when Line A=3 & 0x001157c0=0.
 *   2. Full 11x11 Stills + 11x11 Movie (242 transitions) dsq_commit matrix + real Thumb-2 execution of
 *      cpapp-b.bin fit_fn (0x1f8ef8) + ratio_fn (0x1f9120) + evffill_c2_v1 cave (0x00c2fe30) across
 *      OLED EVF (1024x768), Rear LCD (720x480), and HDMI (1920x1080) in Open Gate 3:2 Movie, 16:9 Movie,
 *      and Stills (3:2, 4:3, 1:1, 17:9), plus exact stock restore.
 *   3. Real Thumb-2 execution of all 3 AF/Tracking visibility hooks (0x128610, 0x128f06, 0x129a4a) across
 *      EVF/LCD/HDMI at 1.0x Zoom vs Clear Image / Digital Zoom.
 *   4. Lock-free RAM-only dsq_get() (1,000 consecutive UI polls -> 0 DMM allocations, 0 DMA transfers).
 *   5. Atomic CAS busy serialization, 15 x 20ms DMM unit 0x192 retry backoff, DMM release-before-VDF check,
 *      post-DMA sen_control_cache_cp fault injection, DMA write/readback fault injection & exact rollback,
 *      pre-flight foreign guard refusal, and og_menu LCD_SPEC + is_valid_dsq_state interoperability proof.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { \
    if (!(c)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        exit(1); \
    } \
} while (0)

typedef unsigned long long u64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

struct data;
extern u32  dsq_cond(void);
extern u32  dsq_avail(void);
extern u32  dsq_get(void);
extern void dsq_set(u32 raw);
extern u32  dsq_commit(u32 alias);

#include "evf_dsq_block.c"

/* ------------------------------------------------------------------ Mock OS / HAL Boundary */
struct data g_host_data;
volatile u64 g_host_pb_bridge[2];
static struct ux_toast_bus g_dsq_ux_bus;
static u32 g_sleep_15ms_calls    = 0u;
static u32 g_busy_clear_after    = 0u; /* if >0, clear g_host_data.busy after N sleep_15ms() calls */

/* Wave 26 scope_dmm_yield mock peer */
static volatile struct scope_dmm_yield_ctrl g_sim_sdy;
static int g_sdy_enabled           = 0;
static u32 g_sdy_sleeps            = 0u;
static u32 g_sdy_release_at_sleep  = 0u;
static u32 g_sdy_seen_req_at_alloc = 0u;
static u32 g_sdy_seen_held_at_alloc = 0u;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return g_sdy_enabled ? &g_sim_sdy : NULL;
}

void sdy_host_sleep_2ms(void) {
    g_sdy_sleeps++;
    if (g_sdy_release_at_sleep != 0u && g_sdy_sleeps >= g_sdy_release_at_sleep) {
        __atomic_store_n(&g_sim_sdy.dmm_held, 0u, __ATOMIC_RELEASE);
    }
}

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_dsq_ux_bus;
}

#define CP_BASE_ADDR 0x00108000u
static u8 *g_cp_stock = NULL;
static u8 *g_cp_ram   = NULL;
static u32 g_cp_len   = 0u;

static u32 g_sysmode             = 2u;
static u32 g_vdf_calls           = 0u;
static u32 g_label_calls         = 0u;
static u32 g_dmm_alloc_calls     = 0u;
static u32 g_dmm_alloc_ok_calls  = 0u;
static u32 g_dmm_free_calls      = 0u;
static u32 g_dmm_held            = 0u;
static u32 g_dmm_fail_count      = 0u;
static u32 g_sleep_retry_calls   = 0u;
static u32 g_devmem_open_calls   = 0u;
static u32 g_fail_devmem_open    = 0u;
static u32 g_dma_read_calls      = 0u;
static u32 g_dma_write_calls     = 0u;
static u32 g_cache_inv_calls     = 0u;
static u32 g_fail_on_dma_write   = 0u; /* 1-based write index to fail */
static u32 g_fail_on_dma_write2  = 0u; /* optional 2nd write index (rollback failure) */
static u32 g_silent_corrupt_wr   = 0u; /* write returns 0 (ok) but corrupts readback word */
static u32 g_fail_on_cache_inv   = 0u; /* 1-based cache_inv index to fail */
static u32 g_fail_on_dma_read    = 0u; /* 1-based read index to fail */
static u32 g_cur_write_seq       = 0u;
static u32 g_cur_cache_seq       = 0u;
static u32 g_cur_read_seq        = 0u;
static u32 g_total_checks        = 0u;

#define ASSERT_TEST(c) do { CHECK(c); g_total_checks++; } while (0)

static u32 rd32_mem(const u8 *mem, u32 addr) {
    CHECK(addr >= CP_BASE_ADDR && addr + 4u <= CP_BASE_ADDR + g_cp_len);
    u32 o = addr - CP_BASE_ADDR;
    return (u32)mem[o] | ((u32)mem[o + 1u] << 8) | ((u32)mem[o + 2u] << 16) | ((u32)mem[o + 3u] << 24);
}

static void wr32_mem(u8 *mem, u32 addr, u32 val) {
    CHECK(addr >= CP_BASE_ADDR && addr + 4u <= CP_BASE_ADDR + g_cp_len);
    u32 o = addr - CP_BASE_ADDR;
    mem[o + 0u] = (u8)(val & 0xffu);
    mem[o + 1u] = (u8)((val >> 8) & 0xffu);
    mem[o + 2u] = (u8)((val >> 16) & 0xffu);
    mem[o + 3u] = (u8)((val >> 24) & 0xffu);
}

u32 host_sysmode(void) { return g_sysmode; }

void host_vdf_layout(void) {
    /* Crucial Wave 9 invariant: DMM unit 0x192 MUST be freed BEFORE calling APPFW_VDF_LAYOUT! */
    ASSERT_TEST(g_dmm_held == 0u);
    g_vdf_calls++;
}

int host_label_make(void) {
    g_label_calls++;
    g_host_data.label_id = 0x01000201u;
    return 1;
}

int host_dmm_alloc(void) {
    g_dmm_alloc_calls++;
    if (g_sdy_enabled) {
        g_sdy_seen_req_at_alloc  = __atomic_load_n(&g_sim_sdy.yield_req, __ATOMIC_ACQUIRE);
        g_sdy_seen_held_at_alloc = __atomic_load_n(&g_sim_sdy.dmm_held,  __ATOMIC_ACQUIRE);
    }
    ASSERT_TEST(g_dmm_held == 0u);
    if (g_dmm_fail_count > 0u) {
        g_dmm_fail_count--;
        return -1;
    }
    g_dmm_alloc_ok_calls++;
    g_dmm_held = 1u;
    return 0;
}

void host_dmm_free(void) {
    ASSERT_TEST(g_dmm_held == 1u);
    g_dmm_held = 0u;
    g_dmm_free_calls++;
}

void host_sleep_retry(void) {
    g_sleep_retry_calls++;
}

void host_sleep_15ms(void) {
    g_sleep_15ms_calls++;
    if (g_busy_clear_after > 0u) {
        g_busy_clear_after--;
        if (g_busy_clear_after == 0u) {
            g_host_data.busy = 0u;
        }
    }
}

int host_devmem_open(void) {
    g_devmem_open_calls++;
    if (g_fail_devmem_open) {
        g_fail_devmem_open = 0u;
        return -1;
    }
    return 0;
}

int host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len) {
    ASSERT_TEST(g_dmm_held == 1u);
    ASSERT_TEST((cp_addr & 63ULL) == 0ULL && (len & 63u) == 0u);
    ASSERT_TEST(cp_addr >= CP_BASE_ADDR && cp_addr + len <= (u64)CP_BASE_ADDR + g_cp_len);
    u32 off = (u32)(cp_addr - CP_BASE_ADDR);
    if (dir == 0u) {
        g_dma_read_calls++;
        g_cur_read_seq++;
        if (g_fail_on_dma_read != 0u && g_cur_read_seq == g_fail_on_dma_read) {
            return -1;
        }
        memcpy(buf, g_cp_ram + off, len);
        return 0;
    }
    ASSERT_TEST(dir == 1u);
    /* Enforce runtime ZERO-.text-modification rule: dsqmenu_c2_v2 may ONLY ever write DSQ_REG_CP (0x001157c0)! */
    ASSERT_TEST(cp_addr == DSQ_REG_CP && len == 64u);
    g_dma_write_calls++;
    g_cur_write_seq++;
    if ((g_fail_on_dma_write != 0u && g_cur_write_seq == g_fail_on_dma_write) ||
        (g_fail_on_dma_write2 != 0u && g_cur_write_seq == g_fail_on_dma_write2)) {
        return -1;
    }
    memcpy(g_cp_ram + off, buf, len);
    if (g_silent_corrupt_wr != 0u && g_cur_write_seq == g_silent_corrupt_wr) {
        g_cp_ram[off] ^= 0xffu; /* simulate torn DMA caught by readback */
    }
    return 0;
}

int host_cp_cache_inv(u64 cp_addr, u32 len) {
    ASSERT_TEST(g_dmm_held == 1u);
    ASSERT_TEST(cp_addr == DSQ_REG_CP && len == 64u);
    g_cache_inv_calls++;
    g_cur_cache_seq++;
    if (g_fail_on_cache_inv != 0u && g_cur_cache_seq == g_fail_on_cache_inv) {
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ Pure-C ARMv7 Thumb-2 CPU Simulator */
#define SIM_STACK_BASE 0x20000000u
#define SIM_STACK_SIZE 0x00010000u

struct t2_cpu {
    u8 *cp_mem;
    u32 cp_size;
    u32 pb_mode; /* *(u32 *)0x017890fc: 0/1/4=Rec/LV, 2=Playback, 3=Thumbnail */
    u8  stack[SIM_STACK_SIZE];
    u32 r[16];
    u32 N, Z, C, V;
    u8  it_cond[4];
    u32 it_len;
};

static u8 t2_r8(const struct t2_cpu *c, u32 a) {
    if (a >= CP_BASE_ADDR && a < CP_BASE_ADDR + c->cp_size) return c->cp_mem[a - CP_BASE_ADDR];
    if (a >= SIM_STACK_BASE && a < SIM_STACK_BASE + SIM_STACK_SIZE) return c->stack[a - SIM_STACK_BASE];
    fprintf(stderr, "t2_r8 OOB @ 0x%08x\n", a);
    exit(1);
}

static u16 t2_r16(const struct t2_cpu *c, u32 a) {
    return (u16)((u32)t2_r8(c, a) | ((u32)t2_r8(c, a + 1u) << 8));
}

static u32 t2_r32(const struct t2_cpu *c, u32 a) {
    if (a == 0x017890fcu) return c->pb_mode;
    return (u32)t2_r16(c, a) | ((u32)t2_r16(c, a + 2u) << 16);
}

static void t2_w16(struct t2_cpu *c, u32 a, u16 v) {
    if (a >= SIM_STACK_BASE && a + 2u <= SIM_STACK_BASE + SIM_STACK_SIZE) {
        u32 o = a - SIM_STACK_BASE;
        c->stack[o] = (u8)(v & 0xffu);
        c->stack[o + 1u] = (u8)(v >> 8);
        return;
    }
    fprintf(stderr, "t2_w16 OOB @ 0x%08x\n", a);
    exit(1);
}

static void t2_w32(struct t2_cpu *c, u32 a, u32 v) {
    t2_w16(c, a, (u16)(v & 0xffffu));
    t2_w16(c, a + 2u, (u16)(v >> 16));
}

static int t2_cond_ok(const struct t2_cpu *c, u32 cond) {
    switch (cond & 0xfu) {
        case 0x0u: return c->Z == 1u;                       /* EQ */
        case 0x1u: return c->Z == 0u;                       /* NE */
        case 0x2u: return c->C == 1u;                       /* CS/HS */
        case 0x3u: return c->C == 0u;                       /* CC/LO */
        case 0x4u: return c->N == 1u;                       /* MI */
        case 0x5u: return c->N == 0u;                       /* PL */
        case 0x8u: return c->C == 1u && c->Z == 0u;         /* HI */
        case 0x9u: return c->C == 0u || c->Z == 1u;         /* LS */
        case 0xeu: return 1;                                /* AL */
        default:
            fprintf(stderr, "Unhandled Thumb-2 cond 0x%x\n", cond);
            exit(1);
    }
}

static void t2_set_nz(struct t2_cpu *c, u32 v) {
    c->N = (v >> 31) & 1u;
    c->Z = (v == 0u) ? 1u : 0u;
}

static u32 t2_add_flags(struct t2_cpu *c, u32 a, u32 b, u32 carry) {
    u64 sum = (u64)a + (u64)b + (u64)carry;
    u32 r32 = (u32)sum;
    c->C = (sum > 0xffffffffULL) ? 1u : 0u;
    u32 sa = (a >> 31) & 1u, sb = (b >> 31) & 1u, sr = (r32 >> 31) & 1u;
    c->V = (sa == sb && sr != sa) ? 1u : 0u;
    t2_set_nz(c, r32);
    return r32;
}

static u32 t2_sub_flags(struct t2_cpu *c, u32 a, u32 b) {
    return t2_add_flags(c, a, ~b, 1u);
}

static u32 thumb_expand_imm(u32 i, u32 imm3, u32 imm8) {
    u32 imm12 = (i << 11) | (imm3 << 8) | imm8;
    if ((imm12 >> 10) == 0u) {
        u32 sub = (imm12 >> 8) & 3u;
        u32 b = imm12 & 0xffu;
        if (sub == 0u) return b;
        if (sub == 1u) return (b << 16) | b;
        if (sub == 2u) return (b << 24) | (b << 8);
        return (b << 24) | (b << 16) | (b << 8) | b;
    }
    u32 unrot = 0x80u | (imm12 & 0x7fu);
    u32 rot = (imm12 >> 7) & 0x1fu;
    return (unrot >> rot) | (unrot << (32u - rot));
}

static void t2_run(struct t2_cpu *c, u32 start_pc, u32 stop_pc) {
    c->r[15] = start_pc & ~1u;
    c->it_len = 0u;
    for (u32 step = 0u; step < 500u; step++) {
        u32 pc = c->r[15];
        if (pc == (stop_pc & ~1u)) return;
        u16 hw1 = t2_r16(c, pc);
        int is32 = ((hw1 & 0xe000u) == 0xe000u) && ((hw1 & 0x1800u) != 0u);
        u16 hw2 = is32 ? t2_r16(c, pc + 2u) : 0u;
        c->r[15] = pc + (is32 ? 4u : 2u);

        /* IT instruction (0xbf00..0xbfff, mask != 0) */
        if (!is32 && (hw1 & 0xff00u) == 0xbf00u) {
            u32 mask = hw1 & 0xfu;
            if (mask == 0u) continue; /* NOP */
            u32 fc = (hw1 >> 4) & 0xfu;
            u32 fc0 = fc & 1u;
            c->it_len = 0u;
            c->it_cond[c->it_len++] = (u8)fc;
            while ((mask & 7u) != 0u) {
                u32 bit = (mask >> 3) & 1u;
                c->it_cond[c->it_len++] = (u8)((bit == fc0) ? fc : (fc ^ 1u));
                mask = (mask << 1) & 0xfu;
            }
            continue;
        }

        int in_it = (c->it_len > 0u);
        if (in_it) {
            u8 cc = c->it_cond[0];
            for (u32 k = 1u; k < c->it_len; k++) c->it_cond[k - 1u] = c->it_cond[k];
            c->it_len--;
            if (!t2_cond_ok(c, cc)) continue;
        }

        if (!is32) {
            if ((hw1 >> 11) <= 2u) {
                /* Shift immediate: LSLS (0), LSRS (1), ASRS (2) */
                u32 op = hw1 >> 11;
                u32 imm5 = (hw1 >> 6) & 0x1fu;
                u32 rm = (hw1 >> 3) & 7u, rd = hw1 & 7u;
                u32 v = c->r[rm], res;
                if (op == 0u) {
                    if (imm5 > 0u && !in_it) c->C = (v >> (32u - imm5)) & 1u;
                    res = (imm5 == 0u) ? v : (v << imm5);
                } else if (op == 1u) {
                    u32 sh = (imm5 == 0u) ? 32u : imm5;
                    if (!in_it) c->C = (sh == 32u) ? ((v >> 31) & 1u) : ((v >> (sh - 1u)) & 1u);
                    res = (sh == 32u) ? 0u : (v >> sh);
                } else {
                    u32 sh = (imm5 == 0u) ? 32u : imm5;
                    int32_t sv = (int32_t)v;
                    if (!in_it) c->C = (sh == 32u) ? ((v >> 31) & 1u) : ((v >> (sh - 1u)) & 1u);
                    res = (sh == 32u) ? (u32)(sv >> 31) : (u32)(sv >> sh);
                }
                c->r[rd] = res;
                if (!in_it) t2_set_nz(c, res);
            } else if ((hw1 >> 11) == 3u) {
                /* ADD/SUB 3-reg or imm3 */
                u32 opc = (hw1 >> 9) & 3u;
                u32 rn = (hw1 >> 3) & 7u, rd = hw1 & 7u;
                u32 op2 = (opc & 2u) ? ((hw1 >> 6) & 7u) : c->r[(hw1 >> 6) & 7u];
                if (opc & 1u) {
                    c->r[rd] = in_it ? (c->r[rn] - op2) : t2_sub_flags(c, c->r[rn], op2);
                } else {
                    c->r[rd] = in_it ? (c->r[rn] + op2) : t2_add_flags(c, c->r[rn], op2, 0u);
                }
            } else if ((hw1 >> 13) == 1u) {
                /* MOVS / CMP / ADDS / SUBS imm8 */
                u32 op = (hw1 >> 11) & 3u, rdn = (hw1 >> 8) & 7u, imm8 = hw1 & 0xffu;
                if (op == 0u) {
                    c->r[rdn] = imm8;
                    if (!in_it) t2_set_nz(c, imm8);
                } else if (op == 1u) {
                    (void)t2_sub_flags(c, c->r[rdn], imm8);
                } else if (op == 2u) {
                    c->r[rdn] = in_it ? (c->r[rdn] + imm8) : t2_add_flags(c, c->r[rdn], imm8, 0u);
                } else {
                    c->r[rdn] = in_it ? (c->r[rdn] - imm8) : t2_sub_flags(c, c->r[rdn], imm8);
                }
            } else if ((hw1 >> 10) == 0x10u) {
                /* Data-processing low regs */
                u32 op = (hw1 >> 6) & 0xfu, rm = (hw1 >> 3) & 7u, rdn = hw1 & 7u;
                if (op == 0xau) { /* CMP rdn, rm */
                    (void)t2_sub_flags(c, c->r[rdn], c->r[rm]);
                } else if (op == 0xd) { /* MULS rdn, rm, rdn */
                    c->r[rdn] = c->r[rdn] * c->r[rm];
                    if (!in_it) t2_set_nz(c, c->r[rdn]);
                } else if (op == 0xfu) { /* MVNS rdn, rm */
                    c->r[rdn] = ~c->r[rm];
                    if (!in_it) t2_set_nz(c, c->r[rdn]);
                } else {
                    fprintf(stderr, "Unhandled 16b DP op=0x%x @ 0x%06x\n", op, pc);
                    exit(1);
                }
            } else if ((hw1 >> 10) == 0x11u) {
                /* Special data / BX */
                u32 op = (hw1 >> 8) & 3u;
                u32 rm = (hw1 >> 3) & 0xfu;
                u32 rd = ((hw1 & 0x80u) >> 4) | (hw1 & 7u);
                if (op == 0u) { /* ADD rd, rm */
                    c->r[rd] = c->r[rd] + c->r[rm];
                } else if (op == 1u) { /* CMP rd, rm */
                    (void)t2_sub_flags(c, c->r[rd], c->r[rm]);
                } else if (op == 2u) { /* MOV rd, rm */
                    c->r[rd] = c->r[rm];
                } else { /* BX rm */
                    c->r[15] = c->r[rm] & ~1u;
                }
            } else if ((hw1 >> 11) == 9u) {
                /* LDR rt, [pc, #imm8*4] */
                u32 rt = (hw1 >> 8) & 7u;
                u32 addr = ((pc + 4u) & ~3u) + ((u32)(hw1 & 0xffu) << 2);
                c->r[rt] = t2_r32(c, addr);
            } else if ((hw1 >> 11) == 0xdu) {
                /* LDR rt, [rn, #imm5*4] */
                u32 imm = ((hw1 >> 6) & 0x1fu) << 2, rn = (hw1 >> 3) & 7u, rt = hw1 & 7u;
                c->r[rt] = t2_r32(c, c->r[rn] + imm);
            } else if ((hw1 >> 11) == 0xfu) {
                /* LDRB rt, [rn, #imm5] */
                u32 imm = (hw1 >> 6) & 0x1fu, rn = (hw1 >> 3) & 7u, rt = hw1 & 7u;
                c->r[rt] = t2_r8(c, c->r[rn] + imm);
            } else if ((hw1 >> 11) == 0x13u) {
                /* LDR rt, [sp, #imm8*4] */
                u32 rt = (hw1 >> 8) & 7u;
                c->r[rt] = t2_r32(c, c->r[13] + ((u32)(hw1 & 0xffu) << 2));
            } else if ((hw1 >> 11) == 0x14u) {
                /* ADR rd, label */
                u32 rd = (hw1 >> 8) & 7u;
                c->r[rd] = ((pc + 4u) & ~3u) + ((u32)(hw1 & 0xffu) << 2);
            } else if ((hw1 & 0xffc0u) == 0xb280u) {
                /* UXTH rd, rm */
                u32 rm = (hw1 >> 3) & 7u, rd = hw1 & 7u;
                c->r[rd] = c->r[rm] & 0xffffu;
            } else if ((hw1 & 0xffc0u) == 0xb2c0u) {
                /* UXTB rd, rm */
                u32 rm = (hw1 >> 3) & 7u, rd = hw1 & 7u;
                c->r[rd] = c->r[rm] & 0xffu;
            } else if ((hw1 & 0xf500u) == 0xb100u) {
                /* CBZ / CBNZ */
                u32 nz = (hw1 >> 11) & 1u, i = (hw1 >> 9) & 1u;
                u32 imm5 = (hw1 >> 3) & 0x1fu, rn = hw1 & 7u;
                u32 tgt = pc + 4u + ((i << 6) | (imm5 << 1));
                if ((nz == 0u && c->r[rn] == 0u) || (nz == 1u && c->r[rn] != 0u)) c->r[15] = tgt;
            } else if ((hw1 & 0xfe00u) == 0xb400u) {
                /* PUSH {reglist, M} */
                u32 m = (hw1 >> 8) & 1u, mask = hw1 & 0xffu;
                u32 cnt = m;
                for (u32 k = 0u; k < 8u; k++) if (mask & (1u << k)) cnt++;
                u32 sp = c->r[13] - 4u * cnt, cur = sp;
                for (u32 k = 0u; k < 8u; k++) {
                    if (mask & (1u << k)) { t2_w32(c, cur, c->r[k]); cur += 4u; }
                }
                if (m) t2_w32(c, cur, c->r[14]);
                c->r[13] = sp;
            } else if ((hw1 & 0xfe00u) == 0xbc00u) {
                /* POP {reglist, P} */
                u32 p = (hw1 >> 8) & 1u, mask = hw1 & 0xffu, sp = c->r[13];
                for (u32 k = 0u; k < 8u; k++) {
                    if (mask & (1u << k)) { c->r[k] = t2_r32(c, sp); sp += 4u; }
                }
                if (p) { c->r[15] = t2_r32(c, sp) & ~1u; sp += 4u; }
                c->r[13] = sp;
            } else if ((hw1 >> 12) == 0xdu) {
                /* B<cond> imm8 */
                u32 cond = (hw1 >> 8) & 0xfu;
                int32_t imm8 = (int32_t)(int8_t)(hw1 & 0xffu);
                if (t2_cond_ok(c, cond)) c->r[15] = (u32)((int32_t)(pc + 4u) + (imm8 << 1));
            } else if ((hw1 >> 11) == 0x1cu) {
                /* B imm11 */
                int32_t imm11 = (int32_t)(hw1 & 0x7ffu);
                if (imm11 & 0x400) imm11 -= 0x800;
                c->r[15] = (u32)((int32_t)(pc + 4u) + (imm11 << 1));
            } else {
                fprintf(stderr, "Unhandled 16b insn 0x%04x @ 0x%06x\n", hw1, pc);
                exit(1);
            }
        } else {
            /* 32-bit Thumb-2 */
            if ((hw1 & 0xf800u) == 0xf000u && (hw2 & 0x8000u) == 0x8000u) {
                /* B.W / BL */
                u32 s = (hw1 >> 10) & 1u;
                if ((hw2 & 0xd000u) == 0x9000u || (hw2 & 0xd000u) == 0xd000u) {
                    u32 j1 = (hw2 >> 13) & 1u, j2 = (hw2 >> 11) & 1u;
                    u32 i1 = (~(j1 ^ s)) & 1u, i2 = (~(j2 ^ s)) & 1u;
                    u32 imm25 = (s << 24) | (i1 << 23) | (i2 << 22) | ((u32)(hw1 & 0x3ffu) << 12) | ((u32)(hw2 & 0x7ffu) << 1);
                    int32_t off = (imm25 & (1u << 24)) ? (int32_t)(imm25 | 0xfe000000u) : (int32_t)imm25;
                    if ((hw2 & 0xd000u) == 0xd000u) c->r[14] = (pc + 4u) | 1u; /* BL */
                    c->r[15] = (u32)((int32_t)(pc + 4u) + off);
                } else {
                    fprintf(stderr, "Unhandled 32b branch 0x%04x 0x%04x @ 0x%06x\n", hw1, hw2, pc);
                    exit(1);
                }
            } else if ((hw1 & 0xfbf0u) == 0xf240u && (hw2 & 0x8000u) == 0u) {
                /* MOVW rd, #imm16 */
                u32 i = (hw1 >> 10) & 1u, imm4 = hw1 & 0xfu;
                u32 imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xfu, imm8 = hw2 & 0xffu;
                c->r[rd] = (imm4 << 12) | (i << 11) | (imm3 << 8) | imm8;
            } else if ((hw1 & 0xfa00u) == 0xf000u && (hw2 & 0x8000u) == 0u) {
                /* Modified immediate DP: MOV.W, AND(S).W, CMP.W (1111 0 i 0 op[3:0] S Rn[3:0]) */
                u32 op = (hw1 >> 5) & 0xfu, S = (hw1 >> 4) & 1u, rn = hw1 & 0xfu;
                u32 i = (hw1 >> 10) & 1u, imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xfu, imm8 = hw2 & 0xffu;
                u32 imm = thumb_expand_imm(i, imm3, imm8);
                if (op == 0u) { /* AND / TST */
                    u32 res = c->r[rn] & imm;
                    if (rd != 15u) c->r[rd] = res;
                    if (S && !in_it) t2_set_nz(c, res);
                } else if (op == 2u && rn == 15u) { /* MOV.W rd, #imm */
                    c->r[rd] = imm;
                    if (S && !in_it) t2_set_nz(c, imm);
                } else if (op == 0xdu && rd == 15u && S) { /* CMP.W rn, #imm */
                    (void)t2_sub_flags(c, c->r[rn], imm);
                } else {
                    fprintf(stderr, "Unhandled 32b mod-imm op=0x%x 0x%04x 0x%04x @ 0x%06x\n", op, hw1, hw2, pc);
                    exit(1);
                }
            } else if ((hw1 & 0xffe0u) == 0xea00u && (hw2 & 0x8000u) == 0u) {
                /* AND.W rd, rn, rm, shift */
                u32 S = (hw1 >> 4) & 1u, rn = hw1 & 0xfu, rd = (hw2 >> 8) & 0xfu, rm = hw2 & 0xfu;
                u32 imm5 = (((hw2 >> 12) & 7u) << 2) | ((hw2 >> 6) & 3u);
                u32 stype = (hw2 >> 4) & 3u;
                CHECK(stype == 1u); /* LSR */
                u32 op2 = (imm5 == 0u) ? 0u : (c->r[rm] >> imm5);
                c->r[rd] = c->r[rn] & op2;
                if (S && !in_it) t2_set_nz(c, c->r[rd]);
            } else if ((hw1 & 0xffe0u) == 0xeb00u && (hw2 & 0x8000u) == 0u) {
                /* ADD.W rd, rn, rm, lsr #imm */
                u32 S = (hw1 >> 4) & 1u, rn = hw1 & 0xfu, rd = (hw2 >> 8) & 0xfu, rm = hw2 & 0xfu;
                u32 imm5 = (((hw2 >> 12) & 7u) << 2) | ((hw2 >> 6) & 3u);
                u32 stype = (hw2 >> 4) & 3u;
                CHECK(stype == 1u); /* LSR */
                u32 op2 = (imm5 == 0u) ? 0u : (c->r[rm] >> imm5);
                c->r[rd] = (S && !in_it) ? t2_add_flags(c, c->r[rn], op2, 0u) : (c->r[rn] + op2);
            } else if (hw1 == 0xe8dfu && (hw2 & 0xfff0u) == 0xf000u) {
                /* TBB [pc, rm] */
                u32 rm = hw2 & 0xfu;
                u32 boff = t2_r8(c, pc + 4u + c->r[rm]);
                c->r[15] = pc + 4u + 2u * boff;
            } else if ((hw1 & 0xfff0u) == 0xf850u && (hw2 & 0x0fc0u) == 0x0000u) {
                /* LDR.W rt, [rn, rm, lsl #sh] */
                u32 rn = hw1 & 0xfu, rt = (hw2 >> 12) & 0xfu, sh = (hw2 >> 4) & 3u, rm = hw2 & 0xfu;
                c->r[rt] = t2_r32(c, c->r[rn] + (c->r[rm] << sh));
            } else if ((hw1 & 0xfff0u) == 0xf850u && (hw2 & 0x0f00u) == 0x0c00u) {
                /* LDR.W rt, [rn, #-imm8] */
                u32 rn = hw1 & 0xfu, rt = (hw2 >> 12) & 0xfu, imm8 = hw2 & 0xffu;
                c->r[rt] = t2_r32(c, c->r[rn] - imm8);
            } else if ((hw1 & 0xfff0u) == 0xf8d0u) {
                /* LDR.W rt, [rn, #imm12] */
                u32 rn = hw1 & 0xfu, rt = (hw2 >> 12) & 0xfu, imm12 = hw2 & 0xfffu;
                c->r[rt] = t2_r32(c, c->r[rn] + imm12);
            } else if ((hw1 & 0xfff0u) == 0xf8a0u) {
                /* STRH.W rt, [rn, #imm12] */
                u32 rn = hw1 & 0xfu, rt = (hw2 >> 12) & 0xfu, imm12 = hw2 & 0xfffu;
                t2_w16(c, c->r[rn] + imm12, (u16)(c->r[rt] & 0xffffu));
            } else if ((hw1 & 0xfff0u) == 0xfb00u && (hw2 & 0xf0f0u) == 0xf000u) {
                /* MUL rd, rn, rm */
                u32 rn = hw1 & 0xfu, rd = (hw2 >> 8) & 0xfu, rm = hw2 & 0xfu;
                c->r[rd] = c->r[rn] * c->r[rm];
            } else if ((hw1 & 0xfff0u) == 0xfbb0u && (hw2 & 0xf0f0u) == 0xf0f0u) {
                /* UDIV rd, rn, rm */
                u32 rn = hw1 & 0xfu, rd = (hw2 >> 8) & 0xfu, rm = hw2 & 0xfu;
                c->r[rd] = (c->r[rm] != 0u) ? (c->r[rn] / c->r[rm]) : 0u;
            } else if ((hw1 & 0xfff0u) == 0xfa10u && (hw2 & 0xf0f0u) == 0xf080u) {
                /* UXTAH rd, rn, rm */
                u32 rn = hw1 & 0xfu, rd = (hw2 >> 8) & 0xfu, rm = hw2 & 0xfu;
                c->r[rd] = c->r[rn] + (c->r[rm] & 0xffffu);
            } else {
                fprintf(stderr, "Unhandled 32b insn 0x%04x 0x%04x @ 0x%06x\n", hw1, hw2, pc);
                exit(1);
            }
        }
    }
    fprintf(stderr, "t2_run step limit exceeded from 0x%06x\n", start_pc);
    exit(1);
}

struct rect4 { u16 x, y, w, h; };

static const struct { u16 w, h; const char *name; } PANELS[6] = {
    { 1024u,  768u, "EVF"  },
    {  720u,  480u, "LCD"  },
    { 1920u, 1080u, "HDMI" },
    {  480u,  480u, "1:1"  },
    {  960u,  540u, "c4"   },
    { 1024u,  540u, "c5"   },
};

static const struct { u32 mn, md; const char *name; } STATE_MUL[DSQ_NSTATES] = {
    { 1u, 1u, "Off"     },
    { 3u, 4u, "1.33x"   },
    { 2u, 3u, "1.5x"    },
    { 5u, 8u, "1.6x"    },
    { 5u, 9u, "1.8x"    },
    { 1u, 2u, "2.0x"    },
    { 4u, 3u, "1.33x V" },
    { 3u, 2u, "1.5x V"  },
    { 8u, 5u, "1.6x V"  },
    { 9u, 5u, "1.8x V"  },
    { 2u, 1u, "2.0x V"  },
};

static struct rect4 sim_eval_vdf(struct t2_cpu *cpu, u32 panel_code, u32 pic_code, u32 flag235, u32 *out_fit) {
    const u32 STOP = 0x00c2fe90u;
    u32 sp = SIM_STACK_BASE + 0x8000u;
    memset(cpu->r, 0, sizeof(cpu->r));
    cpu->r[0]  = panel_code;
    cpu->r[1]  = pic_code;
    cpu->r[13] = sp;
    cpu->r[14] = STOP | 1u;
    t2_run(cpu, 0x001f8ef8u, STOP);
    u32 fit = cpu->r[0];
    if (out_fit) *out_fit = fit;

    u32 pw = PANELS[panel_code].w, ph = PANELS[panel_code].h;
    u32 out_ptr = sp + 0x100u;
    for (u32 k = 0u; k < 4u; k++) t2_w16(cpu, out_ptr + 2u * k, 0xffffu);
    t2_w32(cpu, sp + 0u, fit);
    t2_w32(cpu, sp + 4u, flag235);
    t2_w32(cpu, sp + 8u, out_ptr);
    cpu->r[0]  = 0u;
    cpu->r[1]  = (ph << 16) | pw;
    cpu->r[2]  = panel_code;
    cpu->r[3]  = pic_code;
    cpu->r[4]  = 0xdeadbeefu;
    cpu->r[5]  = 0xcafebabeu;
    cpu->r[13] = sp;
    cpu->r[14] = STOP | 1u;
    t2_run(cpu, 0x001f9120u, STOP);
    ASSERT_TEST(cpu->r[4] == 0xdeadbeefu);
    ASSERT_TEST(cpu->r[5] == 0xcafebabeu);
    ASSERT_TEST(cpu->r[13] == sp);

    struct rect4 r;
    r.x = t2_r16(cpu, out_ptr + 0u);
    r.y = t2_r16(cpu, out_ptr + 2u);
    r.w = t2_r16(cpu, out_ptr + 4u);
    r.h = t2_r16(cpu, out_ptr + 6u);
    return r;
}

static void check_rect_geometry(struct rect4 r, u32 pw, u32 ph, double exp_ar) {
    ASSERT_TEST(r.w > 0u && r.h > 0u);
    ASSERT_TEST((u32)r.x + (u32)r.w <= pw);
    ASSERT_TEST((u32)r.y + (u32)r.h <= ph);
    /* Must touch at least one full panel dimension (fill, letterbox, or pillarbox) */
    ASSERT_TEST(r.w == pw || r.h == ph);
    /* Centered to <= 1 px */
    int dx = (int)pw - (int)r.w - 2 * (int)r.x;
    int dy = (int)ph - (int)r.h - 2 * (int)r.y;
    ASSERT_TEST(dx >= -2 && dx <= 2);
    ASSERT_TEST(dy >= -2 && dy <= 2);
    double got_ar = (double)r.w / (double)r.h;
    double rel_err = fabs(got_ar - exp_ar) / exp_ar;
    ASSERT_TEST(rel_err < 0.015);
}

static void install_evffill_c2_v1(u8 *cp) {
    for (u32 k = 0u; k < (DSQ_CAVE_BYTES / 4u); k++) {
        ASSERT_TEST(rd32_mem(cp, (u32)DSQ_CAVE_CP + 4u * k) == 0u);
        wr32_mem(cp, (u32)DSQ_CAVE_CP + 4u * k, EVF_CAVE_WORDS[k]);
    }
    for (u32 k = 0u; k < (EVF_CAVE2_BYTES / 4u); k++) {
        ASSERT_TEST(rd32_mem(cp, (u32)EVF_CAVE2_CP + 4u * k) == 0u);
        wr32_mem(cp, (u32)EVF_CAVE2_CP + 4u * k, EVF_CAVE2_WORDS[k]);
    }
    ASSERT_TEST(rd32_mem(cp, (u32)EVF_CAVE2_LIT_CP) == 0u);
    wr32_mem(cp, (u32)EVF_CAVE2_LIT_CP, EVF_LINE_A_VA);
    for (u32 k = 0u; k < EVF_NHOOK_WORDS; k++) {
        ASSERT_TEST(rd32_mem(cp, EVF_HOOK_WORDS[k].addr) == EVF_HOOK_WORDS[k].stock);
        wr32_mem(cp, EVF_HOOK_WORDS[k].addr, EVF_HOOK_WORDS[k].patched);
    }
}

static void putback_evffill_c2_v1(u8 *cp) {
    for (u32 k = EVF_NHOOK_WORDS; k > 0u; k--) {
        wr32_mem(cp, EVF_HOOK_WORDS[k - 1u].addr, EVF_HOOK_WORDS[k - 1u].stock);
    }
    wr32_mem(cp, (u32)EVF_CAVE2_LIT_CP, 0u);
    for (u32 k = 0u; k < (EVF_CAVE2_BYTES / 4u); k++) {
        wr32_mem(cp, (u32)EVF_CAVE2_CP + 4u * k, 0u);
    }
    for (u32 k = 0u; k < (DSQ_CAVE_BYTES / 4u); k++) {
        wr32_mem(cp, (u32)DSQ_CAVE_CP + 4u * k, 0u);
    }
}

/* Exact og_menu is_valid_dsq_state & LCD_SPEC check (from build_og_menu_v1.py lines 69-81 & og_menu_block.c L645) */
static int og_menu_is_valid_dsq_state(u32 a0, u32 b0, u32 b1) {
    for (u32 k = 0u; k < OG_NDSQ_B; k++) {
        if (OG_DSQ_B[2u * k] == b0 && OG_DSQ_B[2u * k + 1u] == b1) {
            if (k == 0u) return (a0 == 0u || a0 == 3u);
            if (k <= 4u) return (a0 == 3u);
            return (a0 == 2u);
        }
    }
    return 0;
}

static void verify_og_menu_lcd_compat(const u8 *cp, u32 expected_line_a) {
    u32 a0 = rd32_mem(cp, 0x001f8f4cu);
    u32 b0 = rd32_mem(cp, 0x001f9154u);
    u32 b1 = rd32_mem(cp, 0x001f9158u);
    ASSERT_TEST(a0 == expected_line_a);
    ASSERT_TEST(og_menu_is_valid_dsq_state(a0, b0, b1) == 1);
    /* Verify every single og_menu LCD_SPEC guard word (A, B, T0, T1, T2) equals stock cpapp-b.bin! */
    static const u32 og_guard_addrs[] = {
        0x1f8f40u, 0x1f8f44u, 0x1f8f48u, 0x1f8f50u,
        0x1f9150u, 0x1f915cu, 0x1f9160u,
        0xec434cu, 0xec4358u, 0xec435cu, 0xec4360u,
        0xec43c4u, 0xec43d0u, 0xec43d4u, 0xec43d8u,
        0xec4448u, 0xec444cu, 0xec4450u, 0xec4454u,
    };
    for (u32 i = 0u; i < (u32)(sizeof(og_guard_addrs) / sizeof(og_guard_addrs[0])); i++) {
        u32 ga = og_guard_addrs[i];
        ASSERT_TEST(rd32_mem(cp, ga) == rd32_mem(g_cp_stock, ga));
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    FILE *fp = fopen(argv[1], "rb");
    CHECK(fp != NULL);
    CHECK(fseek(fp, 0, SEEK_END) == 0);
    long fsz = ftell(fp);
    CHECK(fsz > 0x01000000L);
    CHECK(fseek(fp, 0, SEEK_SET) == 0);
    g_cp_len = (u32)fsz;
    g_cp_stock = (u8 *)malloc(g_cp_len);
    g_cp_ram   = (u8 *)malloc(g_cp_len);
    CHECK(g_cp_stock != NULL && g_cp_ram != NULL);
    CHECK(fread(g_cp_stock, 1u, g_cp_len, fp) == g_cp_len);
    fclose(fp);
    memcpy(g_cp_ram, g_cp_stock, g_cp_len);

    /* Install evffill_c2_v1 into g_cp_ram (0x001157c0 starts at 0x00000000, stock Line A = 3) */
    ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == 0u);
    install_evffill_c2_v1(g_cp_ram);

    struct t2_cpu cpu_stock, cpu_patch;
    memset(&cpu_stock, 0, sizeof(cpu_stock));
    memset(&cpu_patch, 0, sizeof(cpu_patch));
    cpu_stock.cp_mem = g_cp_stock; cpu_stock.cp_size = g_cp_len;
    cpu_patch.cp_mem = g_cp_ram;   cpu_patch.cp_size = g_cp_len;

    /* 1. Verify 72/72 BIT-EXACT stock parity across all 6 panels x 6 pic codes x flag235 in {0,1} */
    for (u32 pan = 0u; pan < 6u; pan++) {
        for (u32 pic = 0u; pic < 6u; pic++) {
            for (u32 f235 = 0u; f235 <= 1u; f235++) {
                u32 fs = 0u, fp_v = 0u;
                struct rect4 rs = sim_eval_vdf(&cpu_stock, pan, pic, f235, &fs);
                struct rect4 rp = sim_eval_vdf(&cpu_patch, pan, pic, f235, &fp_v);
                ASSERT_TEST(fs == fp_v);
                ASSERT_TEST(rs.x == rp.x && rs.y == rp.y && rs.w == rp.w && rs.h == rp.h);
            }
        }
    }

    /* 2. Verify all 3 AF/Tracking visibility hooks (0x128610, 0x128f06, 0x129a4a) on EVF/LCD/HDMI */
    static const struct { u32 hook, resume; } AF_HOOKS[3] = {
        { 0x00128610u, 0x00128616u },
        { 0x00128f06u, 0x00128f0cu },
        { 0x00129a4au, 0x00129a52u },
    };
    for (u32 h = 0u; h < 3u; h++) {
        for (u32 pan = 0u; pan < 3u; pan++) {
            int pw = (int)PANELS[pan].w;
            const struct { int x0, x1; u32 want; } cases[5] = {
                { 0, pw, 1u },                       /* full width 1.0x */
                { 128, pw - 128, 1u },               /* pillarboxed anamorphic / 3:2 on HDMI 1.0x */
                { -40, pw + 40, 0u },                /* centered Clear Image / Digital Zoom > 1.0x */
                { 0, pw + 2, 0u },                   /* off-center zoom > 1.0x */
                { -60, pw, 0u },                     /* left-shifted zoom > 1.0x */
            };
            for (u32 ci = 0u; ci < 5u; ci++) {
                u32 sp = SIM_STACK_BASE + 0x4000u;
                t2_w32(&cpu_patch, sp + 0x0cu, (u32)cases[ci].x0);
                t2_w32(&cpu_patch, sp + 0x10u, (u32)cases[ci].x1);
                t2_w16(&cpu_patch, sp + 0x14u, (u16)pw);
                cpu_patch.r[13] = sp;
                cpu_patch.r[0]  = 99u;
                cpu_patch.r[5]  = 99u;
                t2_run(&cpu_patch, AF_HOOKS[h].hook, AF_HOOKS[h].resume);
                ASSERT_TEST(cpu_patch.r[0] == cases[ci].want);
            }
        }
    }

    /* 3. Mode gating (Wave 25 [P2-01]: Stills=2, Movie=3, AND Playback=4 enabled!), runtime label init, lock-free get */
    memset(&g_host_data, 0, sizeof(g_host_data));
    memset(&g_dsq_ux_bus, 0, sizeof(g_dsq_ux_bus));
    g_sysmode = 2u;
    ASSERT_TEST(dsq_cond() == 1u);
    ASSERT_TEST(g_label_calls == 1u && g_host_data.label == 1u);
    ASSERT_TEST(dsq_avail() == 0u);
    g_sysmode = 3u;
    ASSERT_TEST(dsq_avail() == 0u);
    g_sysmode = 4u;
    ASSERT_TEST(dsq_avail() == 0u);
    for (u32 bad_sm = 0u; bad_sm <= 6u; bad_sm++) {
        if (bad_sm == 2u || bad_sm == 3u || bad_sm == 4u) continue;
        g_sysmode = bad_sm;
        ASSERT_TEST(dsq_avail() == 1u);
        u32 dma_before = g_dma_read_calls + g_dma_write_calls;
        u32 dmm_before = g_dmm_alloc_calls;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[1]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_BADMODE);
        ASSERT_TEST(g_dma_read_calls + g_dma_write_calls == dma_before);
        ASSERT_TEST(g_dmm_alloc_calls == dmm_before);
    }
    g_sysmode = 2u;
    ASSERT_TEST(dsq_commit(999999u) == 0u && g_host_data.err == DSQ_ERR_BADARG);
    ASSERT_TEST(g_label_calls == 1u); /* ensure_labels remained idempotent */

    /* Lock-free RAM-only dsq_get(): 1,000 calls -> ZERO DMM, ZERO /dev/mem, ZERO DMA! */
    {
        u32 dmm0 = g_dmm_alloc_calls, dma0 = g_dma_read_calls + g_dma_write_calls, dm0 = g_devmem_open_calls;
        for (u32 i = 0u; i < 1000u; i++) {
            if ((i & 15u) == 7u) {
                u32 stg = i % DSQ_NSTATES;
                dsq_set(stg);
                ASSERT_TEST(dsq_get() == stg);
                g_host_data.staged = 0u;
            } else {
                ASSERT_TEST(dsq_get() == 0u);
            }
        }
        ASSERT_TEST(g_dmm_alloc_calls == dmm0);
        ASSERT_TEST(g_dma_read_calls + g_dma_write_calls == dma0);
        ASSERT_TEST(g_devmem_open_calls == dm0);
    }

    /* 4. Full 11x11 transition matrix across BOTH Stills (sysmode=2) AND Movie (sysmode=3) + Open Gate 3:2 & 16:9! */
    for (u32 sm = 2u; sm <= 3u; sm++) {
        g_sysmode = sm;
        /* In Movie test with Open Gate 3:2 active (Line A = 0 @ 0x1f8f4c, matching lcdfill_c2_v2 / og_menu Mode 1..4) */
        wr32_mem(g_cp_ram, 0x001f8f4cu, (sm == 3u) ? 0u : 3u);

        for (u32 src = 0u; src < DSQ_NSTATES; src++) {
            ASSERT_TEST(dsq_commit(DSQ_ALIASES[src]) == 1u);
            for (u32 dst = 0u; dst < DSQ_NSTATES; dst++) {
                u32 vdf_b4   = g_vdf_calls;
                u32 wr_b4    = g_dma_write_calls;
                u32 cinv_b4  = g_cache_inv_calls;
                u32 cur_b4   = dsq_get();
                ASSERT_TEST(cur_b4 == src);

                dsq_set(dst);
                ASSERT_TEST(dsq_get() == dst);
                ASSERT_TEST(dsq_commit(DSQ_ALIASES[dst]) == 1u);
                ASSERT_TEST(g_host_data.err == DSQ_ERR_OK);
                ASSERT_TEST(g_host_data.staged == 0u);
                ASSERT_TEST(dsq_get() == dst);
                ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[dst]);
                ASSERT_TEST(g_host_data.cp_raw == DSQ_WORDS[dst]);

                if (dst == cur_b4) {
                    /* Idempotent commit: 0 DMA writes, 0 VDF layout calls */
                    ASSERT_TEST(g_dma_write_calls == wr_b4);
                    ASSERT_TEST(g_cache_inv_calls == cinv_b4);
                    ASSERT_TEST(g_vdf_calls == vdf_b4);
                } else {
                    /* Real change: exactly 1 DMA write + 1 post-DMA cache inv + 1 VDF refresh */
                    ASSERT_TEST(g_dma_write_calls == wr_b4 + 1u);
                    ASSERT_TEST(g_cache_inv_calls == cinv_b4 + 1u);
                    ASSERT_TEST(g_vdf_calls == vdf_b4 + 1u);
                }

                /* og_menu LCD_SPEC & is_valid_dsq_state compatibility holds on EVERY state! */
                verify_og_menu_lcd_compat(g_cp_ram, (sm == 3u) ? 0u : 3u);

                /* Execute REAL Thumb-2 cpapp-b.bin VDF scaler on EVF, Rear LCD, and HDMI! */
                double mul = (double)STATE_MUL[dst].md / (double)STATE_MUL[dst].mn;

                /* Stills 3:2 (pic=1) on EVF, Rear LCD, HDMI */
                struct rect4 evf_st32  = sim_eval_vdf(&cpu_patch, 0u, 1u, 0u, NULL);
                struct rect4 lcd_st32  = sim_eval_vdf(&cpu_patch, 1u, 1u, 0u, NULL);
                struct rect4 hdmi_st32 = sim_eval_vdf(&cpu_patch, 2u, 1u, 0u, NULL);
                check_rect_geometry(evf_st32,  1024u,  768u, 1.5 * mul);
                check_rect_geometry(lcd_st32,   720u,  480u, 1.5 * mul);
                check_rect_geometry(hdmi_st32, 1920u, 1080u, 1.5 * mul);

                if (sm == 3u) {
                    /* Wave 12 Open Gate 3:2 Movie (Line A = 0, pic = 2): EVF, Rear LCD, AND HDMI ALL match
                     * Stills 3:2 across ALL 11 states (including Off: LCD 720x480 full, EVF 1024x684, HDMI 1620x1080)! */
                    struct rect4 evf_og  = sim_eval_vdf(&cpu_patch, 0u, 2u, 0u, NULL);
                    struct rect4 lcd_og  = sim_eval_vdf(&cpu_patch, 1u, 2u, 0u, NULL);
                    struct rect4 hdmi_og = sim_eval_vdf(&cpu_patch, 2u, 2u, 0u, NULL);
                    ASSERT_TEST(evf_og.x == evf_st32.x && evf_og.y == evf_st32.y &&
                                evf_og.w == evf_st32.w && evf_og.h == evf_st32.h);
                    ASSERT_TEST(lcd_og.x == lcd_st32.x && lcd_og.y == lcd_st32.y &&
                                lcd_og.w == lcd_st32.w && lcd_og.h == lcd_st32.h);
                    ASSERT_TEST(hdmi_og.x == hdmi_st32.x && hdmi_og.y == hdmi_st32.y &&
                                hdmi_og.w == hdmi_st32.w && hdmi_og.h == hdmi_st32.h);
                } else {
                    /* Standard 16:9 Movie (Line A = 3, pic = 2) + Stills 4:3 (0), 1:1 (3), 17:9 (5) */
                    struct rect4 evf_169  = sim_eval_vdf(&cpu_patch, 0u, 2u, 0u, NULL);
                    struct rect4 lcd_169  = sim_eval_vdf(&cpu_patch, 1u, 2u, 0u, NULL);
                    struct rect4 hdmi_169 = sim_eval_vdf(&cpu_patch, 2u, 2u, 0u, NULL);
                    check_rect_geometry(evf_169,  1024u,  768u, (16.0 / 9.0) * mul);
                    check_rect_geometry(lcd_169,   720u,  480u, (16.0 / 9.0) * mul);
                    check_rect_geometry(hdmi_169, 1920u, 1080u, (16.0 / 9.0) * mul);

                    struct rect4 evf_43 = sim_eval_vdf(&cpu_patch, 0u, 0u, 0u, NULL);
                    struct rect4 lcd_43 = sim_eval_vdf(&cpu_patch, 1u, 0u, 0u, NULL);
                    check_rect_geometry(evf_43, 1024u, 768u, (4.0 / 3.0) * mul);
                    check_rect_geometry(lcd_43,  720u, 480u, (4.0 / 3.0) * mul);

                    struct rect4 evf_11 = sim_eval_vdf(&cpu_patch, 0u, 3u, 0u, NULL);
                    struct rect4 lcd_11 = sim_eval_vdf(&cpu_patch, 1u, 3u, 0u, NULL);
                    check_rect_geometry(evf_11, 1024u, 768u, 1.0 * mul);
                    check_rect_geometry(lcd_11,  720u, 480u, 1.0 * mul);

                    if (dst > 0u) {
                        struct rect4 evf_179 = sim_eval_vdf(&cpu_patch, 0u, 5u, 0u, NULL);
                        struct rect4 lcd_179 = sim_eval_vdf(&cpu_patch, 1u, 5u, 0u, NULL);
                        check_rect_geometry(evf_179, 1024u, 768u, (256.0 / 135.0) * mul);
                        check_rect_geometry(lcd_179,  720u, 480u, (256.0 / 135.0) * mul);
                    }
                }

                /* Return back to src for next transition pair */
                ASSERT_TEST(dsq_commit(DSQ_ALIASES[src]) == 1u);
            }
        }
    }

    /* Restore Off (State 0) & stock Line A = 3 and verify bit-exact stock restore! */
    g_sysmode = 2u;
    wr32_mem(g_cp_ram, 0x001f8f4cu, 3u);
    ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 1u);
    ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == 0u && dsq_get() == 0u);
    {
        struct rect4 evf_stock = sim_eval_vdf(&cpu_stock, 0u, 2u, 0u, NULL);
        struct rect4 evf_now   = sim_eval_vdf(&cpu_patch, 0u, 2u, 0u, NULL);
        ASSERT_TEST(evf_stock.x == evf_now.x && evf_stock.y == evf_now.y &&
                    evf_stock.w == evf_now.w && evf_stock.h == evf_now.h);
    }

    /* 5. Wave 25 [P2-01]: Atomic CAS busy 5 x 15 ms spin-retry + persistent busy exhaustion + UXMB toast + Playback toggle! */
    {
        /* 5a. Persistent busy (> 5 x 15 ms retries) -> busy_skip++, 0 DMM allocs! */
        u32 dmm_b4 = g_dmm_alloc_calls, skip_b4 = g_host_data.busy_skip, s15_b4 = g_sleep_15ms_calls;
        g_busy_clear_after = 0u;
        g_host_data.busy = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[3]) == 0u);
        ASSERT_TEST(g_host_data.busy == 1u);
        ASSERT_TEST(g_host_data.busy_skip == skip_b4 + 1u);
        ASSERT_TEST(g_sleep_15ms_calls == s15_b4 + DSQ_BUSY_MAX_RETRIES);
        ASSERT_TEST(g_dmm_alloc_calls == dmm_b4);

        /* 5b. Transient busy (clears after 3 x 15 ms retries) -> succeeds with 0 dropped presses & emits UXMB toast! */
        skip_b4 = g_host_data.busy_skip;
        s15_b4 = g_sleep_15ms_calls;
        g_busy_clear_after = 3u;
        g_host_data.busy = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[2]) == 1u);
        ASSERT_TEST(g_host_data.busy == 0u && g_host_data.busy_skip == skip_b4);
        ASSERT_TEST(g_sleep_15ms_calls == s15_b4 + 3u && dsq_get() == 2u);
        ASSERT_TEST(g_dsq_ux_bus.magic == UXMB_MAGIC && g_dsq_ux_bus.write_seq > 0u);
        /* Verify exact UXMB toast text & accent for 1.50X H */
        int found_150 = 0;
        for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
            if (g_dsq_ux_bus.slots[k].seq == g_dsq_ux_bus.write_seq) {
                found_150 = (g_dsq_ux_bus.slots[k].source_id == UX_SRC_DSQ &&
                             g_dsq_ux_bus.slots[k].accent == UX_ACCENT_CYAN &&
                             strcmp(g_dsq_ux_bus.slots[k].text, "DE-SQUEEZE * 1.50X H") == 0);
            }
        }
        ASSERT_TEST(found_150 == 1);

        /* 5c. Live De-Squeeze toggle in Playback (sm == 4) + OFF toast (UX_ACCENT_SLATE) */
        g_sysmode = 4u;
        ASSERT_TEST(dsq_avail() == 0u);
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 1u && dsq_get() == 0u);
        int found_off = 0;
        for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
            if (g_dsq_ux_bus.slots[k].seq == g_dsq_ux_bus.write_seq) {
                found_off = (g_dsq_ux_bus.slots[k].source_id == UX_SRC_DSQ &&
                             g_dsq_ux_bus.slots[k].accent == UX_ACCENT_SLATE &&
                             strcmp(g_dsq_ux_bus.slots[k].text, "DE-SQUEEZE * OFF") == 0);
            }
        }
        ASSERT_TEST(found_off == 1);
        g_sysmode = 2u;
    }

    /* 6. DMM unit 0x192 15 x 20ms retry backoff + exhaustion + /dev/mem failure */
    {
        for (u32 tr = 1u; tr <= DSQ_DMM_MAX_RETRIES; tr++) {
            u32 ret_b4 = g_host_data.dmm_retry, slp_b4 = g_sleep_retry_calls;
            g_dmm_fail_count = tr;
            u32 tgt = (tr % 10u) + 1u;
            ASSERT_TEST(dsq_commit(DSQ_ALIASES[tgt]) == 1u);
            ASSERT_TEST(g_host_data.dmm_retry == ret_b4 + tr);
            ASSERT_TEST(g_sleep_retry_calls == slp_b4 + tr);
            ASSERT_TEST(dsq_get() == tgt);
        }
        /* 16 consecutive failures -> clean DSQ_ERR_ALLOC abort, state untouched! */
        u32 prev_st = dsq_get();
        u32 df_b4 = g_host_data.dmm_fail, ret_b4 = g_host_data.dmm_retry;
        g_dmm_fail_count = DSQ_DMM_MAX_RETRIES + 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_ALLOC);
        ASSERT_TEST(g_host_data.dmm_fail == df_b4 + 1u);
        ASSERT_TEST(g_host_data.dmm_retry == ret_b4 + DSQ_DMM_MAX_RETRIES);
        ASSERT_TEST(dsq_get() == prev_st && rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[prev_st]);
        g_dmm_fail_count = 0u;

        /* /dev/mem open failure -> DSQ_ERR_DEVMEM, DMM handle freed cleanly */
        g_fail_devmem_open = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_DEVMEM);
        ASSERT_TEST(g_dmm_held == 0u && dsq_get() == prev_st);
    }

    /* 7. Fault injection & rollback: DMA write fail, cache_inv fail, torn readback, readback DMA fail, double-fault */
    ASSERT_TEST(dsq_commit(DSQ_ALIASES[2]) == 1u); /* start at 1.5x (state 2) */
    {
        /* 7a. Primary DMA write failure -> rollback restores state 2 */
        g_cur_write_seq = 0u; g_fail_on_dma_write = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[5]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_WRITE);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2] && dsq_get() == 2u);
        g_fail_on_dma_write = 0u;

        /* 7b. Post-DMA sen_control_cache_cp failure -> rollback overwrites back to state 2 + cache inv */
        g_cur_cache_seq = 0u; g_fail_on_cache_inv = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[5]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_WRITE);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2] && dsq_get() == 2u);
        g_fail_on_cache_inv = 0u;

        /* 7c. Silent torn DMA write caught by readback -> rollback restores state 2! */
        g_cur_write_seq = 0u; g_silent_corrupt_wr = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[5]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_WRITE);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2] && dsq_get() == 2u);
        g_silent_corrupt_wr = 0u;

        /* 7d. Post-write readback DMA failure (with cached caves_verified=1: 2nd DMA read = reg, readback) -> rollback! */
        ASSERT_TEST(g_host_data.caves_verified == 1u);
        g_cur_read_seq = 0u; g_fail_on_dma_read = 2u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[5]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_WRITE);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2] && dsq_get() == 2u);
        g_fail_on_dma_read = 0u;

        /* 7e. Double fault (write 1 AND rollback write 2 both fail) -> DSQ_ERR_ROLLBACK */
        g_cur_write_seq = 0u; g_fail_on_dma_write = 1u; g_fail_on_dma_write2 = 2u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[5]) == 0u);
        ASSERT_TEST(g_host_data.err == DSQ_ERR_ROLLBACK);
        g_fail_on_dma_write = 0u; g_fail_on_dma_write2 = 0u;
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2]);
    }

    /* 8. Pre-flight foreign guard refusal (hook missing, cave corrupt, trailing guard dirty, foreign reg) */
    {
        u32 wr_b4 = g_dma_write_calls;
        /* 8a. evffill_c2_v1 hook @ 0x1f9170 missing (stock bytes) on unverified cold preflight */
        g_host_data.caves_verified = 0u;
        u32 saved = rd32_mem(g_cp_ram, 0x001f9170u);
        wr32_mem(g_cp_ram, 0x001f9170u, rd32_mem(g_cp_stock, 0x001f9170u));
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[4]) == 0u && g_host_data.err == DSQ_ERR_HOOKGUARD);
        ASSERT_TEST(g_host_data.caves_verified == 0u);
        wr32_mem(g_cp_ram, 0x001f9170u, saved);

        /* 8b. Cave word @ 0x00c2fe44 corrupted */
        g_host_data.caves_verified = 0u;
        saved = rd32_mem(g_cp_ram, 0x00c2fe44u);
        wr32_mem(g_cp_ram, 0x00c2fe44u, saved ^ 1u);
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[4]) == 0u && g_host_data.err == DSQ_ERR_CAVEGUARD);
        ASSERT_TEST(g_host_data.caves_verified == 0u);
        wr32_mem(g_cp_ram, 0x00c2fe44u, saved);

        /* 8c. Trailing guard word @ 0x001157c4 non-zero (also invalidates caves_verified!) */
        wr32_mem(g_cp_ram, 0x001157c4u, 0x12345678u);
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[4]) == 0u && g_host_data.err == DSQ_ERR_REGGUARD);
        ASSERT_TEST(g_host_data.caves_verified == 0u);
        wr32_mem(g_cp_ram, 0x001157c4u, 0u);

        /* 8d. Foreign value @ 0x001157c0 */
        saved = rd32_mem(g_cp_ram, (u32)DSQ_REG_CP);
        wr32_mem(g_cp_ram, (u32)DSQ_REG_CP, 0xbadc0de0u);
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[4]) == 0u && g_host_data.err == DSQ_ERR_REGDATA);
        ASSERT_TEST(g_host_data.caves_verified == 0u);
        wr32_mem(g_cp_ram, (u32)DSQ_REG_CP, saved);

        ASSERT_TEST(g_dma_write_calls == wr_b4); /* ZERO DMA writes across all 4 guard refusals! */
    }

    /* 8e. Wave 25 [P2-01]: Verify caves_verified=1 cuts Playback clip-swipe DMAs in half (6 -> 3 total DMAs)! */
    {
        typedef u32 (*pb_fn_t)(u32);
        pb_fn_t pb_set = (pb_fn_t)(uintptr_t)g_host_pb_bridge[1];
        g_host_data.caves_verified = 0u;
        u32 r0 = g_dma_read_calls, w0 = g_dma_write_calls;
        ASSERT_TEST(pb_set(DSQ_PB_3_2) == 1u);
        ASSERT_TEST(g_host_data.caves_verified == 1u);
        u32 cold_dmas = (g_dma_read_calls - r0) + (g_dma_write_calls - w0);
        ASSERT_TEST(cold_dmas == 6u); /* 3 preflight + 1 reg read + 1 reg write + 1 readback */
        u32 r1 = g_dma_read_calls, w1 = g_dma_write_calls;
        ASSERT_TEST(pb_set(DSQ_PB_24_1) == 1u);
        u32 cached_dmas = (g_dma_read_calls - r1) + (g_dma_write_calls - w1);
        ASSERT_TEST(cached_dmas == 3u); /* 0 preflight + 1 reg read + 1 reg write + 1 readback -> 50% fewer DMAs! */
        ASSERT_TEST(pb_set(DSQ_PB_16_9) == 1u);
    }

    /* 9. Wave 12 Zero-Stale-I-Cache LiveView (all 6 OG modes) + Automatic Per-Clip Playback Aspect + Bridge! */
    {
        typedef u32 (*pb_fn_t)(u32);
        ASSERT_TEST(g_host_pb_bridge[0] == PB_BRIDGE_MAGIC && g_host_pb_bridge[1] != 0ULL);
        pb_fn_t pb_set = (pb_fn_t)(uintptr_t)g_host_pb_bridge[1];
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 1u); /* De-Squeeze = Off */

        /* 9a. LiveView (pb_mode = 0) across all 6 OG modes with Line B PERMANENTLY stock 9/16! */
        cpu_patch.pb_mode = 0u;
        for (u32 m = 0u; m < 6u; m++) {
            wr32_mem(g_cp_ram, 0x00115780u, 0x4f470000u | m);
            wr32_mem(g_cp_ram, 0x001f8f4cu, (m == 1u || m == 2u) ? 0u : 3u);
            /* Line B stays stock 9/16! */
            ASSERT_TEST(rd32_mem(g_cp_ram, 0x001f9154u) == rd32_mem(g_cp_stock, 0x001f9154u));
            ASSERT_TEST(rd32_mem(g_cp_ram, 0x001f9158u) == rd32_mem(g_cp_stock, 0x001f9158u));

            struct rect4 evf  = sim_eval_vdf(&cpu_patch, 0u, 2u, 0u, NULL);
            struct rect4 lcd  = sim_eval_vdf(&cpu_patch, 1u, 2u, 0u, NULL);
            struct rect4 hdmi = sim_eval_vdf(&cpu_patch, 2u, 2u, 0u, NULL);
            if (m == 0u) {
                /* Off 16:9 */
                ASSERT_TEST(lcd.w == 720u && (lcd.h == 404u || lcd.h == 405u));
                ASSERT_TEST(evf.w == 1024u && evf.h == 576u);
                ASSERT_TEST(hdmi.w == 1920u && hdmi.h == 1080u);
            } else if (m <= 2u) {
                /* 4K 3:2 / 5.7K 3:2 -> ZERO black bars on Rear LCD! */
                ASSERT_TEST(lcd.x == 0u && lcd.y == 0u && lcd.w == 720u && lcd.h == 480u);
                ASSERT_TEST(evf.w == 1024u && (evf.h == 682u || evf.h == 684u));
                ASSERT_TEST(hdmi.w == 1620u && hdmi.h == 1080u);
            } else {
                /* 6.9K / 5.7K / 4K 2.4:1 -> true 2.40:1 letterbox without touching .text Line B! */
                ASSERT_TEST(lcd.x == 0u && lcd.y == 90u && lcd.w == 720u && lcd.h == 300u);
                ASSERT_TEST(evf.w == 1024u && evf.h == 426u);
                ASSERT_TEST(hdmi.x == 0u && hdmi.y == 140u && hdmi.w == 1920u && hdmi.h == 800u);
            }
            /* Stills 3:2 (pic=1) with DSQ=Off NEVER gets unintended black bars on Rear LCD! */
            struct rect4 lcd_st = sim_eval_vdf(&cpu_patch, 1u, 1u, 0u, NULL);
            ASSERT_TEST(lcd_st.x == 0u && lcd_st.y == 0u && lcd_st.w == 720u && lcd_st.h == 480u);
        }

        /* 9b. Playback (pb_mode = 2, sysmode = 4) per-clip aspect across ALL 6 active LiveView OG modes! */
        g_sysmode = 4u; /* Playback system mode: dsq_set_pb_aspect MUST succeed even when sysmode != 2/3! */
        cpu_patch.pb_mode = 2u;
        static const u32 PB_CASES[3] = { DSQ_PB_16_9, DSQ_PB_3_2, DSQ_PB_24_1 };
        for (u32 m = 0u; m < 6u; m++) {
            wr32_mem(g_cp_ram, 0x00115780u, 0x4f470000u | m);
            wr32_mem(g_cp_ram, 0x001f8f4cu, (m == 1u || m == 2u) ? 0u : 3u);
            for (u32 ci = 0u; ci < 3u; ci++) {
                u32 pbw = PB_CASES[ci];
                ASSERT_TEST(pb_set(pbw) == 1u);
                /* Idempotent call -> 0 DMA writes, 0 VDF calls! */
                u32 wr0 = g_dma_write_calls, vdf0 = g_vdf_calls;
                ASSERT_TEST(pb_set(pbw) == 1u);
                ASSERT_TEST(g_dma_write_calls == wr0 && g_vdf_calls == vdf0);

                struct rect4 evf  = sim_eval_vdf(&cpu_patch, 0u, 2u, 0u, NULL);
                struct rect4 lcd  = sim_eval_vdf(&cpu_patch, 1u, 2u, 0u, NULL);
                struct rect4 hdmi = sim_eval_vdf(&cpu_patch, 2u, 2u, 0u, NULL);
                if (pbw == DSQ_PB_16_9) {
                    ASSERT_TEST(lcd.w == 720u && (lcd.h == 404u || lcd.h == 405u));
                    ASSERT_TEST(evf.w == 1024u && evf.h == 576u);
                    ASSERT_TEST(hdmi.x == 0u && hdmi.y == 0u && hdmi.w == 1920u && hdmi.h == 1080u);
                } else if (pbw == DSQ_PB_3_2) {
                    ASSERT_TEST(lcd.x == 0u && lcd.y == 0u && lcd.w == 720u && lcd.h == 480u);
                    ASSERT_TEST(evf.w == 1024u && (evf.h == 682u || evf.h == 684u));
                    ASSERT_TEST(hdmi.x == 150u && hdmi.y == 0u && hdmi.w == 1620u && hdmi.h == 1080u);
                } else {
                    /* 2.4:1 clip: exact 720x300 LCD, 1024x426 EVF, 1920x800 HDMI! */
                    ASSERT_TEST(lcd.x == 0u && lcd.y == 90u && lcd.w == 720u && lcd.h == 300u);
                    ASSERT_TEST(evf.w == 1024u && evf.h == 426u);
                    ASSERT_TEST(hdmi.x == 0u && hdmi.y == 140u && hdmi.w == 1920u && hdmi.h == 800u);
                }
            }
        }

        /* 9c. Cache-line coexistence (DSQ_REG +0 vs PB_ASPECT_REG +0x10) & fault rollback! */
        g_sysmode = 3u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[2]) == 1u); /* 1.5x DSQ */
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2]);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP + DSQ_PB_REG_OFF) == DSQ_PB_24_1);
        ASSERT_TEST(pb_set(DSQ_PB_3_2) == 1u);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2]);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP + DSQ_PB_REG_OFF) == DSQ_PB_3_2);
        /* Fault on pb_set DMA write -> rolls back PB_ASPECT_REG cleanly & keeps DSQ_REG! */
        g_cur_write_seq = 0u; g_fail_on_dma_write = 1u;
        ASSERT_TEST(pb_set(DSQ_PB_24_1) == 0u && g_host_data.pb_err == DSQ_ERR_WRITE);
        g_fail_on_dma_write = 0u;
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP) == DSQ_WORDS[2]);
        ASSERT_TEST(rd32_mem(g_cp_ram, (u32)DSQ_REG_CP + DSQ_PB_REG_OFF) == DSQ_PB_3_2);
        /* Reject bad pb_word */
        ASSERT_TEST(pb_set(0xdeadbeefu) == 0u && g_host_data.pb_err == DSQ_ERR_BADARG);
        /* 9d. Wave 26 scope_dmm_yield handshake (dsq_commit + Playback bridge + error exits!) */
        memset((void *)&g_sim_sdy, 0, sizeof(g_sim_sdy));
        g_sim_sdy.magic    = SCOPE_DMM_YIELD_MAGIC;
        g_sim_sdy.version  = SCOPE_DMM_YIELD_VERSION;
        g_sim_sdy.dmm_held = 1u;
        g_sdy_enabled          = 1;
        g_sdy_sleeps           = 0u;
        g_sdy_release_at_sleep = 2u;
        u32 dmm_ret0 = g_host_data.dmm_retry;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[3]) == 1u);
        ASSERT_TEST(g_sdy_sleeps == 2u && g_sdy_seen_req_at_alloc == 1u && g_sdy_seen_held_at_alloc == 0u);
        ASSERT_TEST(g_sim_sdy.yield_req == 0u && g_host_data.dmm_retry == dmm_ret0);

        /* Playback bridge dsq_set_pb_aspect() also yields cleanly! (current last_pb == DSQ_PB_3_2 -> switch to DSQ_PB_24_1) */
        g_sim_sdy.dmm_held     = 1u;
        g_sdy_sleeps           = 0u;
        g_sdy_release_at_sleep = 1u;
        ASSERT_TEST(pb_set(DSQ_PB_24_1) == 1u);
        ASSERT_TEST(g_sdy_sleeps == 1u && g_sdy_seen_req_at_alloc == 1u && g_sdy_seen_held_at_alloc == 0u);
        ASSERT_TEST(g_sim_sdy.yield_req == 0u);

        /* DMM alloc exhaustion AND /dev/mem failure MUST release yield_req back to 0! */
        g_sim_sdy.dmm_held     = 1u;
        g_sdy_sleeps           = 0u;
        g_sdy_release_at_sleep = 1u;
        g_dmm_fail_count       = DSQ_DMM_MAX_RETRIES + 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 0u && g_host_data.err == DSQ_ERR_ALLOC);
        ASSERT_TEST(g_sim_sdy.yield_req == 0u);
        g_dmm_fail_count       = 0u;

        g_sim_sdy.dmm_held     = 1u;
        g_sdy_sleeps           = 0u;
        g_sdy_release_at_sleep = 1u;
        g_fail_devmem_open     = 1u;
        ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 0u && g_host_data.err == DSQ_ERR_DEVMEM);
        ASSERT_TEST(g_sim_sdy.yield_req == 0u && g_dmm_held == 0u);

        /* Absent peer -> 0 yield sleeps */
        g_sdy_enabled = 0;
        g_sdy_sleeps  = 0u;
        ASSERT_TEST(pb_set(DSQ_PB_16_9) == 1u && g_sdy_sleeps == 0u);

        /* Reset to clean stock values before Level 17 putback check */
        wr32_mem(g_cp_ram, 0x00115780u, 0u);
        wr32_mem(g_cp_ram, 0x001f8f4cu, 3u);
        wr32_mem(g_cp_ram, (u32)DSQ_REG_CP + DSQ_PB_REG_OFF, 0u);
        cpu_patch.pb_mode = 0u;
    }

    /* 10. Level 17 putback check: restore Off -> putback evffill_c2_v1 -> bit-identical to stock cpapp-b.bin! */
    g_sysmode = 2u;
    ASSERT_TEST(dsq_commit(DSQ_ALIASES[0]) == 1u);
    putback_evffill_c2_v1(g_cp_ram);
    ASSERT_TEST(memcmp(g_cp_ram, g_cp_stock, g_cp_len) == 0);
    ASSERT_TEST(g_dmm_alloc_ok_calls == g_dmm_free_calls && g_dmm_held == 0u);

    printf("[PASS] test_evf_dsq_v1: %u assertions passed (11 ratios, EVF+LCD+HDMI+AF Thumb-2 parity, "
           "lock-free get, 15x20ms DMM retry, rollback, og_menu compat, bit-exact stock restore)!\n",
           g_total_checks);
    free(g_cp_stock);
    free(g_cp_ram);
    return 0;
}
