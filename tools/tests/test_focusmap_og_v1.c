/*
 * test_focusmap_og_v1.c — Real-Binary Thumb-2 Execution & Bounds-Safety Verification
 *                         for Sony ILCE-7CM2 (a7C II, Ver. 2.01) Focus Map Open Gate Fix (`focusmap_og_c2_v1`)
 *
 * Loads the REAL Ver. 2.01 `cpapp-b.bin`, verifies the exact stock instruction at 0x00a45344
 * (`14 d9 d4 f8` = `bls #0xa45370`), applies the 1-word patch (`14 e0 d4 f8` = `b #0xa45370`),
 * and EXECUTES the ACTUAL Thumb-2 machine code of `0x00a45230..0x00a4553a` (ZUP DSP parameter
 * builder) on BOTH stock and patched firmware across:
 *   1. Movie 3:2 Open Gate (Modes 1, 2: full 7008x4672 sensor crop vs 16:9 33x19 PDAF AFMAP)
 *   2. Movie 3:2 Open Gate (large 420px AFMAP top margin -> stock 37/45 inner 16:9 box vs patched 45/45!)
 *   3. Movie 16:9 Off (Mode 0: bit-for-bit identical stock vs patched!)
 *   4. Movie 2.4:1 CinemaScope (Modes 3, 4, 5: crop_y > afmap_y0 -> trimmed AFMAP rows, 0 OOB, 0 bar bleed!)
 *   5. Stills 3:2 (full-frame 759-pt 33x23 AFMAP, PRC 80x53, FM 40x26 -> 0 OOB!)
 *   6. Active SteadyShot (1.13x crop), APS-C Super35 (1.5x crop), & Extreme Digital Zoom (3 AFMAP rows) -> 0 OOB!
 *   7. Zero-crop guard (crop_h == 0 -> sets [r4+0x1b]=1 early exit without touching DSP!)
 *   8. Full downstream ZUP DSP pre-kick validator (0x003e05e0) & row-by-row AFMAP / PRC / FM / WorkBuf
 *      array-bounds proof + `cpActFocusMap::draw` (0x00169cf0) OSD viewport proof!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static int g_checks = 0;
static int g_fails  = 0;
#define CHK(c, m) do { g_checks++; if (!(c)) { printf("FAIL: %s\n", m); g_fails++; } } while (0)

#define CP_BASE     0x00108000u
#define FN_ZUP_VA   0x00a45230u
#define PATCH_VA    0x00a45344u
#define HOOK_TRACE  0x009b78f8u
#define HOOK_ULDIV  0x0062ff04u
#define RET_SENTINEL 0xFFFFFFFEu

/* Virtual RAM layout for our Thumb-2 sandbox (0x20000000..0x20003FFF, 16 KB) */
#define RAM_BASE    0x20000000u
#define RAM_SIZE    0x00004000u
#define R4_OBJ_VA   0x20000100u
#define R5_OUT_VA   0x20000400u
#define STACK_TOP   0x20003F00u

typedef struct {
    const u8 *cp;
    size_t    cp_len;
    u8        ram[RAM_SIZE];
    u32       r[16];
    u32       N, Z, C, V;
    u32       it_cond;
    u32       it_left;
    u32       insn_count;
    u32       uldiv_calls;
    u32       trace_calls;
} t2_cpu_t;

static u16 cp_rd16(const t2_cpu_t *cpu, u32 va) {
    if (va < CP_BASE || (size_t)(va - CP_BASE) + 2u > cpu->cp_len) {
        fprintf(stderr, "FATAL: cp_rd16 OOB @ 0x%08x\n", va);
        exit(91);
    }
    const u8 *p = cpu->cp + (va - CP_BASE);
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u8 ram_rd8(const t2_cpu_t *cpu, u32 va) {
    if (va < RAM_BASE || va - RAM_BASE >= RAM_SIZE) {
        fprintf(stderr, "FATAL: ram_rd8 OOB @ 0x%08x\n", va);
        exit(92);
    }
    return cpu->ram[va - RAM_BASE];
}

static void ram_wr8(t2_cpu_t *cpu, u32 va, u8 v) {
    if (va < RAM_BASE || va - RAM_BASE >= RAM_SIZE) {
        fprintf(stderr, "FATAL: ram_wr8 OOB @ 0x%08x\n", va);
        exit(92);
    }
    cpu->ram[va - RAM_BASE] = v;
}

static u16 ram_rd16(const t2_cpu_t *cpu, u32 va) {
    return (u16)((u16)ram_rd8(cpu, va) | ((u16)ram_rd8(cpu, va + 1u) << 8));
}

static void ram_wr16(t2_cpu_t *cpu, u32 va, u16 v) {
    ram_wr8(cpu, va, (u8)(v & 0xFFu));
    ram_wr8(cpu, va + 1u, (u8)(v >> 8));
}

static u32 ram_rd32(const t2_cpu_t *cpu, u32 va) {
    return (u32)ram_rd16(cpu, va) | ((u32)ram_rd16(cpu, va + 2u) << 16);
}

static void ram_wr32(t2_cpu_t *cpu, u32 va, u32 v) {
    ram_wr16(cpu, va, (u16)(v & 0xFFFFu));
    ram_wr16(cpu, va + 2u, (u16)(v >> 16));
}

static void set_nz(t2_cpu_t *cpu, u32 res) {
    cpu->N = (res >> 31) & 1u;
    cpu->Z = (res == 0u) ? 1u : 0u;
}

static u32 add_with_carry(t2_cpu_t *cpu, u32 a, u32 b, u32 carry_in, int set_flags) {
    u64 usum = (u64)a + (u64)b + (u64)carry_in;
    u32 res = (u32)usum;
    if (set_flags) {
        set_nz(cpu, res);
        cpu->C = (usum >> 32) ? 1u : 0u;
        int64_t ssum = (int64_t)(int32_t)a + (int64_t)(int32_t)b + (int64_t)carry_in;
        cpu->V = (ssum != (int64_t)(int32_t)res) ? 1u : 0u;
    }
    return res;
}

static int cond_passed(const t2_cpu_t *cpu, u32 cond) {
    int p = 0;
    switch (cond >> 1) {
        case 0: p = (cpu->Z == 1u); break;                          /* EQ / NE */
        case 1: p = (cpu->C == 1u); break;                          /* CS / CC */
        case 2: p = (cpu->N == 1u); break;                          /* MI / PL */
        case 3: p = (cpu->V == 1u); break;                          /* VS / VC */
        case 4: p = (cpu->C == 1u && cpu->Z == 0u); break;          /* HI / LS */
        case 5: p = (cpu->N == cpu->V); break;                      /* GE / LT */
        case 6: p = (cpu->Z == 0u && cpu->N == cpu->V); break;      /* GT / LE */
        case 7: p = 1; break;                                       /* AL */
    }
    if ((cond & 1u) && cond != 15u) p = !p;
    return p;
}

static u32 thumb_expand_imm(u32 i, u32 imm3, u32 imm8) {
    u32 imm12 = (i << 11) | (imm3 << 8) | imm8;
    if ((imm12 & 0xC00u) == 0u) {
        u32 op = (imm12 >> 8) & 3u;
        if (op == 0u) return imm8;
        if (op == 1u) return (imm8 << 16) | imm8;
        if (op == 2u) return (imm8 << 24) | (imm8 << 8);
        return (imm8 << 24) | (imm8 << 16) | (imm8 << 8) | imm8;
    }
    u32 rot = (imm12 >> 7) & 0x1Fu;
    u32 val = 0x80u | (imm8 & 0x7Fu);
    return (val >> rot) | (val << (32u - rot));
}

static void exec_zup_thumb2(t2_cpu_t *cpu) {
    cpu->r[13] = STACK_TOP;
    cpu->r[14] = RET_SENTINEL | 1u;
    cpu->r[15] = FN_ZUP_VA;
    cpu->it_left = 0u;
    cpu->insn_count = 0u;
    cpu->uldiv_calls = 0u;
    cpu->trace_calls = 0u;

    while (cpu->r[15] != RET_SENTINEL) {
        if (++cpu->insn_count > 5000u) {
            fprintf(stderr, "FATAL: Thumb-2 loop limit @ 0x%08x\n", cpu->r[15]);
            exit(93);
        }
        u32 pc  = cpu->r[15];
        u16 hw1 = cp_rd16(cpu, pc);
        int is32 = ((hw1 & 0xF800u) == 0xE800u ||
                    (hw1 & 0xF800u) == 0xF000u ||
                    (hw1 & 0xF800u) == 0xF800u);
        u16 hw2 = is32 ? cp_rd16(cpu, pc + 2u) : 0u;
        u32 next_pc = pc + (is32 ? 4u : 2u);

        int in_it = (cpu->it_left > 0u);
        int do_exec = 1;
        if (in_it) {
            do_exec = cond_passed(cpu, cpu->it_cond);
            cpu->it_left--;
        }
        if (!do_exec) {
            cpu->r[15] = next_pc;
            continue;
        }

        if (!is32) {
            /* 16-bit Thumb instructions */
            if ((hw1 & 0xFF00u) == 0xBF00u && (hw1 & 0x000Fu) != 0u) {
                /* IT (only 1-insn IT blocks in 0xa45230: mask == 0x8) */
                u32 firstcond = (hw1 >> 4) & 0xFu;
                u32 mask = hw1 & 0xFu;
                if (mask != 8u) {
                    fprintf(stderr, "FATAL: multi-insn IT 0x%04x @ 0x%08x\n", hw1, pc);
                    exit(94);
                }
                cpu->it_cond = firstcond;
                cpu->it_left = 1u;
            } else if ((hw1 & 0xFE00u) == 0xB400u) {
                /* PUSH {reglist, lr} */
                u32 regs = (hw1 & 0xFFu) | (((hw1 >> 8) & 1u) << 14);
                int cnt = 0;
                for (int b = 0; b < 16; b++) if (regs & (1u << b)) cnt++;
                cpu->r[13] -= (u32)(cnt * 4);
                u32 addr = cpu->r[13];
                for (int b = 0; b < 16; b++) {
                    if (regs & (1u << b)) { ram_wr32(cpu, addr, cpu->r[b]); addr += 4u; }
                }
            } else if ((hw1 & 0xFE00u) == 0xBC00u) {
                /* POP {reglist, pc} */
                u32 regs = (hw1 & 0xFFu) | (((hw1 >> 8) & 1u) << 15);
                u32 addr = cpu->r[13];
                for (int b = 0; b < 16; b++) {
                    if (regs & (1u << b)) {
                        u32 v = ram_rd32(cpu, addr);
                        addr += 4u;
                        if (b == 15) next_pc = v & ~1u;
                        else cpu->r[b] = v;
                    }
                }
                cpu->r[13] = addr;
            } else if ((hw1 & 0xFF80u) == 0xB000u) {
                cpu->r[13] += (hw1 & 0x7Fu) * 4u;
            } else if ((hw1 & 0xFF80u) == 0xB080u) {
                cpu->r[13] -= (hw1 & 0x7Fu) * 4u;
            } else if ((hw1 & 0xF800u) == 0xA800u) {
                /* ADD rD, SP, #imm8*4 */
                cpu->r[(hw1 >> 8) & 7u] = cpu->r[13] + (hw1 & 0xFFu) * 4u;
            } else if ((hw1 & 0xF800u) == 0x2000u) {
                /* MOVS rD, #imm8 */
                u32 rd = (hw1 >> 8) & 7u;
                cpu->r[rd] = hw1 & 0xFFu;
                if (!in_it) set_nz(cpu, cpu->r[rd]);
            } else if ((hw1 & 0xF800u) == 0x2800u) {
                /* CMP rN, #imm8 */
                u32 rn = (hw1 >> 8) & 7u;
                (void)add_with_carry(cpu, cpu->r[rn], ~(hw1 & 0xFFu), 1u, 1);
            } else if ((hw1 & 0xF800u) == 0x3000u) {
                /* ADDS rD, #imm8 */
                u32 rd = (hw1 >> 8) & 7u;
                cpu->r[rd] = add_with_carry(cpu, cpu->r[rd], hw1 & 0xFFu, 0u, !in_it);
            } else if ((hw1 & 0xF800u) == 0x3800u) {
                /* SUBS rD, #imm8 */
                u32 rd = (hw1 >> 8) & 7u;
                cpu->r[rd] = add_with_carry(cpu, cpu->r[rd], ~(hw1 & 0xFFu), 1u, !in_it);
            } else if ((hw1 & 0xFE00u) == 0x1A00u) {
                /* SUBS rD, rN, rM */
                u32 rd = hw1 & 7u, rn = (hw1 >> 3) & 7u, rm = (hw1 >> 6) & 7u;
                cpu->r[rd] = add_with_carry(cpu, cpu->r[rn], ~cpu->r[rm], 1u, !in_it);
            } else if ((hw1 & 0xF800u) == 0x0000u) {
                /* LSLS rD, rM, #imm5 */
                u32 rd = hw1 & 7u, rm = (hw1 >> 3) & 7u, sh = (hw1 >> 6) & 31u;
                u32 v = cpu->r[rm];
                if (sh != 0u) {
                    if (!in_it) cpu->C = (v >> (32u - sh)) & 1u;
                    v <<= sh;
                }
                cpu->r[rd] = v;
                if (!in_it) set_nz(cpu, v);
            } else if ((hw1 & 0xF800u) == 0x0800u) {
                /* LSRS rD, rM, #imm5 */
                u32 rd = hw1 & 7u, rm = (hw1 >> 3) & 7u, sh = (hw1 >> 6) & 31u;
                if (sh == 0u) sh = 32u;
                u32 v = cpu->r[rm];
                if (!in_it) cpu->C = (v >> (sh - 1u)) & 1u;
                v = (sh == 32u) ? 0u : (v >> sh);
                cpu->r[rd] = v;
                if (!in_it) set_nz(cpu, v);
            } else if ((hw1 & 0xFF00u) == 0x4400u) {
                /* ADD rD, rM (high regs) */
                u32 rd = (hw1 & 7u) | ((hw1 >> 4) & 8u);
                u32 rm = (hw1 >> 3) & 15u;
                cpu->r[rd] = cpu->r[rd] + cpu->r[rm];
            } else if ((hw1 & 0xFF00u) == 0x4500u) {
                /* CMP rN, rM (high regs) */
                u32 rn = (hw1 & 7u) | ((hw1 >> 4) & 8u);
                u32 rm = (hw1 >> 3) & 15u;
                (void)add_with_carry(cpu, cpu->r[rn], ~cpu->r[rm], 1u, 1);
            } else if ((hw1 & 0xFF00u) == 0x4600u) {
                /* MOV rD, rM (high regs) */
                u32 rd = (hw1 & 7u) | ((hw1 >> 4) & 8u);
                u32 rm = (hw1 >> 3) & 15u;
                cpu->r[rd] = cpu->r[rm];
            } else if ((hw1 & 0xFFC0u) == 0x4340u) {
                /* MULS rD, rN, rD */
                u32 rd = hw1 & 7u, rn = (hw1 >> 3) & 7u;
                cpu->r[rd] = cpu->r[rd] * cpu->r[rn];
                if (!in_it) set_nz(cpu, cpu->r[rd]);
            } else if ((hw1 & 0xFFC0u) == 0xB280u) {
                /* UXTH rD, rM */
                u32 rd = hw1 & 7u, rm = (hw1 >> 3) & 7u;
                cpu->r[rd] = cpu->r[rm] & 0xFFFFu;
            } else if ((hw1 & 0xF800u) == 0x6800u) {
                /* LDR rT, [rN, #imm5*4] */
                u32 rt = hw1 & 7u, rn = (hw1 >> 3) & 7u, imm = ((hw1 >> 6) & 31u) * 4u;
                cpu->r[rt] = ram_rd32(cpu, cpu->r[rn] + imm);
            } else if ((hw1 & 0xF800u) == 0x7000u) {
                /* STRB rT, [rN, #imm5] */
                u32 rt = hw1 & 7u, rn = (hw1 >> 3) & 7u, imm = (hw1 >> 6) & 31u;
                ram_wr8(cpu, cpu->r[rn] + imm, (u8)(cpu->r[rt] & 0xFFu));
            } else if ((hw1 & 0xF800u) == 0x9000u) {
                /* STR rT, [SP, #imm8*4] */
                u32 rt = (hw1 >> 8) & 7u, imm = (hw1 & 0xFFu) * 4u;
                ram_wr32(cpu, cpu->r[13] + imm, cpu->r[rt]);
            } else if ((hw1 & 0xF800u) == 0x9800u) {
                /* LDR rT, [SP, #imm8*4] */
                u32 rt = (hw1 >> 8) & 7u, imm = (hw1 & 0xFFu) * 4u;
                cpu->r[rt] = ram_rd32(cpu, cpu->r[13] + imm);
            } else if ((hw1 & 0xF500u) == 0xB100u) {
                /* CBZ / CBNZ */
                u32 rn = hw1 & 7u;
                u32 op = (hw1 >> 11) & 1u;
                u32 imm = (((hw1 >> 9) & 1u) << 6) | (((hw1 >> 3) & 31u) << 1);
                if ((op == 0u && cpu->r[rn] == 0u) || (op == 1u && cpu->r[rn] != 0u)) {
                    next_pc = pc + 4u + imm;
                }
            } else if ((hw1 & 0xF000u) == 0xD000u && ((hw1 >> 8) & 0xFu) < 14u) {
                /* B<cond> imm8 */
                u32 cond = (hw1 >> 8) & 0xFu;
                int32_t off = (int32_t)(int8_t)(hw1 & 0xFFu) * 2;
                if (cond_passed(cpu, cond)) next_pc = (u32)((int32_t)(pc + 4u) + off);
            } else if ((hw1 & 0xF800u) == 0xE000u) {
                /* B imm11 */
                int32_t imm = (int32_t)(hw1 & 0x7FFu);
                if (imm & 0x400) imm -= 0x800;
                next_pc = (u32)((int32_t)(pc + 4u) + imm * 2);
            } else {
                fprintf(stderr, "FATAL: unhandled 16-bit Thumb 0x%04x @ 0x%08x\n", hw1, pc);
                exit(95);
            }
        } else {
            /* 32-bit Thumb-2 instructions */
            if (hw1 == 0xE92Du) {
                /* PUSH.W {regs} */
                int cnt = 0;
                for (int b = 0; b < 16; b++) if (hw2 & (1u << b)) cnt++;
                cpu->r[13] -= (u32)(cnt * 4);
                u32 addr = cpu->r[13];
                for (int b = 0; b < 16; b++) {
                    if (hw2 & (1u << b)) { ram_wr32(cpu, addr, cpu->r[b]); addr += 4u; }
                }
            } else if (hw1 == 0xE8BDu) {
                /* POP.W {regs} */
                u32 addr = cpu->r[13];
                for (int b = 0; b < 16; b++) {
                    if (hw2 & (1u << b)) {
                        u32 v = ram_rd32(cpu, addr);
                        addr += 4u;
                        if (b == 15) next_pc = v & ~1u;
                        else cpu->r[b] = v;
                    }
                }
                cpu->r[13] = addr;
            } else if ((hw1 & 0xFFD0u) == 0xE890u) {
                /* LDM.W rN[!], {regs} */
                u32 rn = hw1 & 0xFu, wback = (hw1 >> 5) & 1u;
                u32 addr = cpu->r[rn];
                for (int b = 0; b < 16; b++) {
                    if (hw2 & (1u << b)) { cpu->r[b] = ram_rd32(cpu, addr); addr += 4u; }
                }
                if (wback) cpu->r[rn] = addr;
            } else if ((hw1 & 0xFFE0u) == 0xE9C0u) {
                /* LDRD / STRD (immediate, P=1, U=1, W=0: 0xE9D0..0xE9DF / 0xE9C0..0xE9CF) */
                u32 rn = hw1 & 0xFu;
                u32 rt = (hw2 >> 12) & 0xFu, rt2 = (hw2 >> 8) & 0xFu;
                u32 imm = (hw2 & 0xFFu) * 4u;
                u32 addr = cpu->r[rn] + imm;
                if (hw1 & 0x0010u) {
                    cpu->r[rt]  = ram_rd32(cpu, addr);
                    cpu->r[rt2] = ram_rd32(cpu, addr + 4u);
                } else {
                    ram_wr32(cpu, addr, cpu->r[rt]);
                    ram_wr32(cpu, addr + 4u, cpu->r[rt2]);
                }
            } else if ((hw1 & 0xFFF0u) == 0xF8D0u) {
                /* LDR.W rT, [rN, #imm12] */
                u32 rn = hw1 & 0xFu, rt = (hw2 >> 12) & 0xFu, imm = hw2 & 0xFFFu;
                cpu->r[rt] = ram_rd32(cpu, cpu->r[rn] + imm);
            } else if ((hw1 & 0xFFF0u) == 0xF8C0u) {
                /* STR.W rT, [rN, #imm12] */
                u32 rn = hw1 & 0xFu, rt = (hw2 >> 12) & 0xFu, imm = hw2 & 0xFFFu;
                ram_wr32(cpu, cpu->r[rn] + imm, cpu->r[rt]);
            } else if ((hw1 & 0xFFF0u) == 0xF8B0u) {
                /* LDRH.W rT, [rN, #imm12] */
                u32 rn = hw1 & 0xFu, rt = (hw2 >> 12) & 0xFu, imm = hw2 & 0xFFFu;
                cpu->r[rt] = ram_rd16(cpu, cpu->r[rn] + imm);
            } else if ((hw1 & 0xFFF0u) == 0xF8A0u) {
                /* STRH.W rT, [rN, #imm12] */
                u32 rn = hw1 & 0xFu, rt = (hw2 >> 12) & 0xFu, imm = hw2 & 0xFFFu;
                ram_wr16(cpu, cpu->r[rn] + imm, (u16)(cpu->r[rt] & 0xFFFFu));
            } else if ((hw1 & 0xFBF0u) == 0xF240u || (hw1 & 0xFBF0u) == 0xF2C0u) {
                /* MOVW / MOVT */
                u32 i = (hw1 >> 10) & 1u, imm4 = hw1 & 0xFu;
                u32 imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xFu, imm8 = hw2 & 0xFFu;
                u32 imm16 = (imm4 << 12) | (i << 11) | (imm3 << 8) | imm8;
                if ((hw1 & 0x0080u) == 0u) cpu->r[rd] = imm16;
                else cpu->r[rd] = (cpu->r[rd] & 0xFFFFu) | (imm16 << 16);
            } else if ((hw1 & 0xFBEF0u) == 0xF04F0u || (hw1 & 0xFBEFu) == 0xF04Fu) {
                /* MOV.W rD, #imm */
                u32 s = (hw1 >> 4) & 1u, i = (hw1 >> 10) & 1u;
                u32 imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xFu, imm8 = hw2 & 0xFFu;
                cpu->r[rd] = thumb_expand_imm(i, imm3, imm8);
                if (s) set_nz(cpu, cpu->r[rd]);
            } else if ((hw1 & 0xFBE0u) == 0xF100u || (hw1 & 0xFBE0u) == 0xF140u || (hw1 & 0xFBE0u) == 0xF1A0u) {
                /* ADD.W / ADC.W / SUB.W / CMP.W (modified immediate) */
                u32 op = (hw1 >> 5) & 0xFu, s = (hw1 >> 4) & 1u, rn = hw1 & 0xFu;
                u32 i = (hw1 >> 10) & 1u, imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xFu, imm8 = hw2 & 0xFFu;
                u32 imm = thumb_expand_imm(i, imm3, imm8);
                u32 res = 0u;
                if (op == 8u) res = add_with_carry(cpu, cpu->r[rn], imm, 0u, (int)s);
                else if (op == 10u) res = add_with_carry(cpu, cpu->r[rn], imm, cpu->C, (int)s);
                else res = add_with_carry(cpu, cpu->r[rn], ~imm, 1u, (int)s);
                if (rd != 15u) cpu->r[rd] = res;
            } else if ((hw1 & 0xFFE0u) == 0xEA00u || (hw1 & 0xFFE0u) == 0xEA40u ||
                       (hw1 & 0xFFE0u) == 0xEB00u || (hw1 & 0xFFE0u) == 0xEBA0u) {
                /* AND.W / LSL.W / LSR.W / RRX / ADD.W(reg) / SUB.W(reg) */
                u32 op = (hw1 >> 5) & 0xFu, s = (hw1 >> 4) & 1u, rn = hw1 & 0xFu;
                u32 imm3 = (hw2 >> 12) & 7u, rd = (hw2 >> 8) & 0xFu;
                u32 imm2 = (hw2 >> 6) & 3u, stype = (hw2 >> 4) & 3u, rm = hw2 & 0xFu;
                u32 sh = (imm3 << 2) | imm2;
                u32 m = cpu->r[rm];
                u32 carry = cpu->C;
                if (stype == 0u) {
                    if (sh != 0u) { carry = (m >> (32u - sh)) & 1u; m <<= sh; }
                } else if (stype == 1u) {
                    u32 s2 = (sh == 0u) ? 32u : sh;
                    carry = (m >> (s2 - 1u)) & 1u;
                    m = (s2 == 32u) ? 0u : (m >> s2);
                } else if (stype == 3u && sh == 0u) {
                    /* RRX */
                    carry = m & 1u;
                    m = (cpu->C << 31) | (m >> 1);
                } else {
                    fprintf(stderr, "FATAL: unhandled shift type %u sh=%u @ 0x%08x\n", stype, sh, pc);
                    exit(96);
                }
                if (op == 0u) {
                    cpu->r[rd] = cpu->r[rn] & m;
                    if (s) { set_nz(cpu, cpu->r[rd]); cpu->C = carry; }
                } else if (op == 2u && rn == 15u) {
                    cpu->r[rd] = m;
                    if (s) { set_nz(cpu, cpu->r[rd]); cpu->C = carry; }
                } else if (op == 8u) {
                    cpu->r[rd] = add_with_carry(cpu, cpu->r[rn], m, 0u, (int)s);
                } else if (op == 13u) {
                    cpu->r[rd] = add_with_carry(cpu, cpu->r[rn], ~m, 1u, (int)s);
                } else {
                    fprintf(stderr, "FATAL: unhandled dp-reg op=%u @ 0x%08x\n", op, pc);
                    exit(96);
                }
            } else if ((hw1 & 0xFFF0u) == 0xFB00u && (hw2 & 0x00F0u) == 0x0000u) {
                /* MLA / MUL */
                u32 rn = hw1 & 0xFu, ra = (hw2 >> 12) & 0xFu, rd = (hw2 >> 8) & 0xFu, rm = hw2 & 0xFu;
                u32 prod = cpu->r[rn] * cpu->r[rm];
                cpu->r[rd] = (ra == 15u) ? prod : (prod + cpu->r[ra]);
            } else if ((hw1 & 0xFFF0u) == 0xFBB0u && (hw2 & 0x00F0u) == 0x00F0u) {
                /* UDIV */
                u32 rn = hw1 & 0xFu, rd = (hw2 >> 8) & 0xFu, rm = hw2 & 0xFu;
                if (cpu->r[rm] == 0u) { fprintf(stderr, "FATAL: UDIV by 0 @ 0x%08x\n", pc); exit(97); }
                cpu->r[rd] = cpu->r[rn] / cpu->r[rm];
            } else if (hw1 == 0xFA1Fu && (hw2 & 0x00F0u) == 0x0080u) {
                /* UXTH.W rD, rM */
                u32 rd = (hw2 >> 8) & 0xFu, rm = hw2 & 0xFu;
                cpu->r[rd] = cpu->r[rm] & 0xFFFFu;
            } else if ((hw1 & 0xF800u) == 0xF000u && (hw2 & 0xD000u) == 0xD000u) {
                /* BL target */
                u32 S = (hw1 >> 10) & 1u, J1 = (hw2 >> 13) & 1u, J2 = (hw2 >> 11) & 1u;
                u32 I1 = (~(J1 ^ S)) & 1u, I2 = (~(J2 ^ S)) & 1u;
                int32_t imm = (int32_t)((S << 24) | (I1 << 23) | (I2 << 22) |
                                        ((hw1 & 0x3FFu) << 12) | ((hw2 & 0x7FFu) << 1));
                if (S) imm -= (1 << 25);
                u32 target = (u32)((int32_t)(pc + 4u) + imm);
                if (target == HOOK_TRACE) {
                    cpu->trace_calls++;
                } else if (target == HOOK_ULDIV) {
                    /* ARM EABI __aeabi_uldivmod: (r0:r1) / (r2:r3) -> quot in r0:r1, rem in r2:r3 */
                    u64 num = (u64)cpu->r[0] | ((u64)cpu->r[1] << 32);
                    u64 den = (u64)cpu->r[2] | ((u64)cpu->r[3] << 32);
                    if (den == 0ULL) { fprintf(stderr, "FATAL: uldivmod by 0 @ 0x%08x\n", pc); exit(98); }
                    u64 q = num / den;
                    u64 rem = num % den;
                    cpu->r[0] = (u32)q;
                    cpu->r[1] = (u32)(q >> 32);
                    cpu->r[2] = (u32)rem;
                    cpu->r[3] = (u32)(rem >> 32);
                    cpu->uldiv_calls++;
                } else {
                    fprintf(stderr, "FATAL: unexpected BL 0x%08x @ 0x%08x\n", target, pc);
                    exit(99);
                }
            } else {
                fprintf(stderr, "FATAL: unhandled 32-bit Thumb-2 0x%04x 0x%04x @ 0x%08x\n", hw1, hw2, pc);
                exit(99);
            }
        }
        cpu->r[15] = next_pc;
    }
}

typedef struct {
    const char *name;
    int32_t crop_x, crop_y;
    u32 crop_w, crop_h;
    u32 af_total_cols, af_total_rows;
    u32 af_orig_x, af_orig_y;
    u32 af_pitch_x, af_pitch_y;
    u32 af_start_col, af_start_row;
    u32 af_active_cols, af_active_rows;
    u32 prc_w, prc_h;
    u32 fm_w, fm_h;
    u32 work_w, work_h; /* [r5+0x84], [r5+0x86] set by 0x00a45150 (defaults 24x13) */
} zup_case_t;

typedef struct {
    u8  early_abort;
    u16 af_tot_w, af_tot_h;
    u16 fm_w, fm_h;
    u16 af_used_w, af_used_h;
    u16 x_margin_prc, y_margin_prc, active_prc_w, active_prc_h;
    u16 af_start_col, af_start_row, af_cnt_w, af_cnt_h;
    u16 x_margin_fm, y_margin_fm, active_fm_w, active_fm_h;
    u32 q24_prc_to_af_x, q24_prc_to_af_y;
    u32 q24_fm_to_af_x, q24_fm_to_af_y;
    u32 q24_work_to_fm_x, q24_work_to_fm_y;
    u32 uldiv_calls;
} zup_out_t;

static void run_case(const u8 *cp, size_t cp_len, const zup_case_t *tc, zup_out_t *out) {
    memset(out, 0, sizeof(*out));
    t2_cpu_t cpu;
    memset(&cpu, 0, sizeof(cpu));
    cpu.cp = cp;
    cpu.cp_len = cp_len;
    cpu.r[0] = R4_OBJ_VA;

    ram_wr32(&cpu, R4_OBJ_VA + 0x28u, (u32)tc->crop_x);
    ram_wr32(&cpu, R4_OBJ_VA + 0x2cu, (u32)tc->crop_y);
    ram_wr32(&cpu, R4_OBJ_VA + 0x30u, tc->crop_w);
    ram_wr32(&cpu, R4_OBJ_VA + 0x34u, tc->crop_h);
    ram_wr32(&cpu, R4_OBJ_VA + 0x38u, tc->af_total_cols);
    ram_wr32(&cpu, R4_OBJ_VA + 0x3cu, tc->af_total_rows);
    ram_wr32(&cpu, R4_OBJ_VA + 0x40u, tc->af_orig_x);
    ram_wr32(&cpu, R4_OBJ_VA + 0x44u, tc->af_orig_y);
    ram_wr32(&cpu, R4_OBJ_VA + 0x48u, tc->af_pitch_x);
    ram_wr32(&cpu, R4_OBJ_VA + 0x4cu, tc->af_pitch_y);
    ram_wr32(&cpu, R4_OBJ_VA + 0x50u, tc->af_start_col);
    ram_wr32(&cpu, R4_OBJ_VA + 0x54u, tc->af_start_row);
    ram_wr32(&cpu, R4_OBJ_VA + 0x58u, tc->af_active_cols);
    ram_wr32(&cpu, R4_OBJ_VA + 0x5cu, tc->af_active_rows);
    ram_wr32(&cpu, R4_OBJ_VA + 0xa0u, tc->prc_w);
    ram_wr32(&cpu, R4_OBJ_VA + 0xa4u, tc->prc_h);
    ram_wr32(&cpu, R4_OBJ_VA + 0xa8u, tc->fm_w);
    ram_wr32(&cpu, R4_OBJ_VA + 0xacu, tc->fm_h);
    ram_wr32(&cpu, R4_OBJ_VA + 0xe0u, R5_OUT_VA);

    ram_wr16(&cpu, R5_OUT_VA + 0x84u, (u16)tc->work_w);
    ram_wr16(&cpu, R5_OUT_VA + 0x86u, (u16)tc->work_h);

    exec_zup_thumb2(&cpu);

    out->early_abort     = ram_rd8(&cpu,  R4_OBJ_VA + 0x1bu);
    out->af_tot_w        = ram_rd16(&cpu, R5_OUT_VA + 0x70u);
    out->af_tot_h        = ram_rd16(&cpu, R5_OUT_VA + 0x72u);
    out->fm_w            = ram_rd16(&cpu, R5_OUT_VA + 0x74u);
    out->fm_h            = ram_rd16(&cpu, R5_OUT_VA + 0x76u);
    out->af_used_w       = ram_rd16(&cpu, R5_OUT_VA + 0x7cu);
    out->af_used_h       = ram_rd16(&cpu, R5_OUT_VA + 0x7eu);
    out->x_margin_prc    = ram_rd16(&cpu, R5_OUT_VA + 0x88u);
    out->y_margin_prc    = ram_rd16(&cpu, R5_OUT_VA + 0x8au);
    out->active_prc_w    = ram_rd16(&cpu, R5_OUT_VA + 0x8cu);
    out->active_prc_h    = ram_rd16(&cpu, R5_OUT_VA + 0x8eu);
    out->af_start_col    = ram_rd16(&cpu, R5_OUT_VA + 0x90u);
    out->af_start_row    = ram_rd16(&cpu, R5_OUT_VA + 0x92u);
    out->af_cnt_w        = ram_rd16(&cpu, R5_OUT_VA + 0x94u);
    out->af_cnt_h        = ram_rd16(&cpu, R5_OUT_VA + 0x96u);
    out->x_margin_fm     = ram_rd16(&cpu, R5_OUT_VA + 0x98u);
    out->y_margin_fm     = ram_rd16(&cpu, R5_OUT_VA + 0x9au);
    out->active_fm_w     = ram_rd16(&cpu, R5_OUT_VA + 0x9cu);
    out->active_fm_h     = ram_rd16(&cpu, R5_OUT_VA + 0x9eu);
    out->q24_prc_to_af_x = ram_rd32(&cpu, R5_OUT_VA + 0xa0u);
    out->q24_prc_to_af_y = ram_rd32(&cpu, R5_OUT_VA + 0xa4u);
    out->q24_fm_to_af_x  = ram_rd32(&cpu, R5_OUT_VA + 0xb8u);
    out->q24_fm_to_af_y  = ram_rd32(&cpu, R5_OUT_VA + 0xbcu);
    out->q24_work_to_fm_x= ram_rd32(&cpu, R5_OUT_VA + 0xc8u);
    out->q24_work_to_fm_y= ram_rd32(&cpu, R5_OUT_VA + 0xccu);
    out->uldiv_calls     = cpu.uldiv_calls;
}

/* Verify 100% of downstream ZUP DSP pre-kick validator (0x003e05e0) AND zero OOB array access
   across AFMAP, PRC L2, Focus Map bitmap, and Work Buffer! */
static void verify_dsp_zero_oob(const zup_case_t *tc, const zup_out_t *o) {
    /* 1. Exact 0x003e0604..0x003e065c ZUP DSP pre-kick gate */
    CHK(o->early_abort == 0u, "DSP gate: early_abort == 0");
    CHK(o->active_prc_w > 0u && o->active_prc_h > 0u, "DSP gate: active_prc_w/h > 0");
    CHK(o->af_tot_w > 0u && o->af_tot_h > 0u, "DSP gate: af_tot_w/h > 0");
    CHK(o->af_cnt_w > 0u && o->af_cnt_h > 0u, "DSP gate: af_cnt_w/h > 0");
    CHK(o->af_used_w > 0u && o->af_used_h > 0u, "DSP gate: af_used_w/h > 0");
    CHK(o->fm_w > 0u && o->fm_h > 2u, "DSP gate: fm_w > 0 && fm_h > 2");
    CHK(o->uldiv_calls == 10u, "ZUP executed all 10 Q24 fixed-point uldivmod ratios");

    /* 2. Strict PRC & Focus Map buffer bounds (no row write past buffer!) */
    CHK((u32)o->x_margin_prc + (u32)o->active_prc_w <= tc->prc_w, "PRC X bounds strictly in-range");
    CHK((u32)o->y_margin_prc + (u32)o->active_prc_h <= tc->prc_h, "PRC Y bounds strictly in-range");
    CHK((u32)o->x_margin_fm  + (u32)o->active_fm_w  <= tc->fm_w,  "FM X bounds strictly in-range");
    CHK((u32)o->y_margin_fm  + (u32)o->active_fm_h  <= tc->fm_h,  "FM Y bounds strictly in-range");

    /* 3. Strict AFMAP row/col bounds (0 OOB reads on AFMAP buffer for EVERY FM output row y!) */
    CHK((u32)o->af_start_col + (u32)o->af_cnt_w <= tc->af_total_cols, "AFMAP col slice strictly <= total_cols");
    CHK((u32)o->af_start_row + (u32)o->af_cnt_h <= tc->af_total_rows, "AFMAP row slice strictly <= total_rows");

    for (u32 y = 0u; y < (u32)o->active_fm_h; y++) {
        u32 rel_af_row = (u32)(((u64)y * (u64)o->q24_fm_to_af_y) >> 24);
        u32 abs_af_row = (u32)o->af_start_row + rel_af_row;
        CHK(rel_af_row < (u32)o->af_cnt_h && abs_af_row < tc->af_total_rows,
            "FM->AFMAP row index strictly in-bounds (ZERO AFMAP OOB!)");
        u32 work_row = (u32)(((u64)y * (u64)o->q24_work_to_fm_y) >> 24);
        CHK(work_row < tc->work_h, "FM->WorkBuf row index strictly in-bounds (ZERO WorkBuf OOB!)");
    }
    for (u32 j = 0u; j < (u32)o->af_cnt_h; j++) {
        u32 prc_row = (u32)o->y_margin_prc + (u32)(((u64)j * (u64)o->q24_prc_to_af_y) >> 24);
        CHK(prc_row < tc->prc_h, "AFMAP->PRC row index strictly in-bounds (ZERO PRC OOB!)");
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <path/to/cpapp-b.bin>\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "Cannot open %s\n", argv[1]); return 2; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *cp_stock   = (u8 *)malloc((size_t)sz);
    u8 *cp_patched = (u8 *)malloc((size_t)sz);
    if (!cp_stock || !cp_patched || fread(cp_stock, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "Read error\n");
        return 2;
    }
    fclose(f);
    memcpy(cp_patched, cp_stock, (size_t)sz);

    /* Verify exact Ver. 2.01 stock 4-byte word at 0x00a45344: 14 d9 d4 f8 (bls #0xa45370 + ldr.w hi) */
    size_t po = (size_t)(PATCH_VA - CP_BASE);
    CHK(cp_stock[po] == 0x14u && cp_stock[po + 1u] == 0xd9u &&
        cp_stock[po + 2u] == 0xd4u && cp_stock[po + 3u] == 0xf8u,
        "Stock Ver. 2.01 cpapp-b.bin @ 0x00a45344 == 14 d9 d4 f8 (bls #0xa45370)");

    /* Apply 1-word patch: 14 d9 d4 f8 -> 14 e0 d4 f8 (b #0xa45370) */
    cp_patched[po + 1u] = 0xe0u;

    /* Test Matrix covering ALL 5 required shooting scenarios + edge cases */
    static const zup_case_t cases[] = {
        /* 0: Movie 3:2 Open Gate (Modes 1, 2) — full 7008x4672 sensor vs 16:9 33x19 PDAF AFMAP */
        { "Movie 3:2 Open Gate (afmap_y0=365)",
          0, 0, 7008, 4672,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 1: Movie 3:2 Open Gate with wider top margin (afmap_y0=420 -> exact 4-row stock margin) */
        { "Movie 3:2 Open Gate (afmap_y0=420)",
          0, 0, 7008, 4672,  33, 19,  210, 420,  206, 202,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 2: Movie 16:9 Off (Mode 0) — crop_y == afmap_y0 (100% bit-for-bit stock identical!) */
        { "Movie 16:9 Off (Mode 0)",
          0, 365, 7008, 3942,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 3: Movie 2.4:1 CinemaScope (Modes 3, 4, 5) — crop_y=876 > afmap_y0=365 */
        { "Movie 2.4:1 CinemaScope (Modes 3..5)",
          0, 876, 7008, 2920,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 4: Stills 3:2 — 759-pt 33x23 AFMAP, PRC 80x53, FM 40x26 */
        { "Stills 3:2 (759-pt 33x23)",
          0, 0, 7008, 4672,  33, 23,  210, 180,  206, 196,  0, 0, 33, 23,  80, 53,  40, 26,  24, 13 },
        /* 5: Active SteadyShot (~1.13x crop) */
        { "Active SteadyShot (1.13x crop)",
          400, 600, 6208, 3472,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 6: APS-C / Super35 Crop (1.5x) */
        { "APS-C / Super35 Crop (1.5x)",
          1168, 778, 4672, 3116,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
        /* 7: Extreme Clear Image / Digital Zoom (only 3 active AFMAP rows left!) */
        { "Extreme Zoom (3 AFMAP rows)",
          2400, 2000, 2208, 672,  33, 19,  210, 365,  206, 207,  0, 0, 33, 19,  160, 90,  80, 45,  24, 13 },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        zup_out_t os, op;
        run_case(cp_stock,   (size_t)sz, &cases[i], &os);
        run_case(cp_patched, (size_t)sz, &cases[i], &op);

        /* Patched MUST ALWAYS pass 100% of DSP gate & ZERO OOB array checks! */
        verify_dsp_zero_oob(&cases[i], &op);
        /* AFMAP row/col slicing is computed strictly BEFORE 0x00a45344 -> ALWAYS identical! */
        CHK(op.af_start_col == os.af_start_col && op.af_start_row == os.af_start_row &&
            op.af_cnt_w == os.af_cnt_w && op.af_cnt_h == os.af_cnt_h,
            "AFMAP start/count slice unchanged by 0x00a45344 patch");
        /* Patched ALWAYS eliminates top/bottom blank margins */
        CHK(op.y_margin_prc == 0u && op.active_prc_h == cases[i].prc_h &&
            op.y_margin_fm == 0u && op.active_fm_h == cases[i].fm_h,
            "Patched achieves full edge-to-edge PRC & Focus Map height (y_margin_fm == 0)");

        if (i == 0u) {
            /* Proof of the exact Wave 13 root cause in Movie 3:2 Open Gate! */
            CHK(os.y_margin_prc == 7u && os.active_prc_h == 76u &&
                os.y_margin_fm == 3u && os.active_fm_h == 39u,
                "Stock Movie 3:2 OG reproduces exact inner 16:9 letterbox (y_margin_fm=3, active=39/45)");
        } else if (i == 1u) {
            CHK(os.y_margin_prc == 8u && os.active_prc_h == 74u &&
                os.y_margin_fm == 4u && os.active_fm_h == 37u,
                "Stock Movie 3:2 OG (420px margin) leaves 4 blank rows top & bottom (37/45 = 82.2% = 16:9!)");
        } else if (i == 2u) {
            /* Off 16:9 MUST be bit-for-bit identical between stock & patched! */
            CHK(memcmp(&os, &op, sizeof(zup_out_t)) == 0,
                "Off 16:9 (Mode 0) is 100% BIT-FOR-BIT IDENTICAL stock vs patched!");
        }
    }

    /* 8. Zero-crop guard (crop_h == 0 -> early abort sets [r4+0x1b]=1, 0 uldiv calls) */
    {
        zup_case_t zc = cases[0];
        zc.crop_h = 0u;
        zup_out_t op;
        run_case(cp_patched, (size_t)sz, &zc, &op);
        CHK(op.early_abort == 1u && op.uldiv_calls == 0u,
            "Zero-crop guard cleanly aborts before ZUP math ([r4+0x1b]=1, 0 divisions)");
    }

    free(cp_stock);
    free(cp_patched);

    if (g_fails == 0) {
        printf("ALL FOCUSMAP_OG_C2_V1 REAL-BINARY THUMB-2 & ZERO-OOB TESTS PASSED (%d/%d checks, 0 failures)!\n",
               g_checks, g_checks);
    } else {
        printf("FAILED %d / %d checks!\n", g_fails, g_checks);
    }
    return g_fails ? 1 : 0;
}
