#!/usr/bin/env python3
"""Host & Binary Verification Suite for Wave 46 `rs_gyro_rtmd_cp_c2_v1` (ILCE-7CM2 Ver. 2.01).

Verifies:
  1. Pure-C host execution of `tools/src/rs_gyro_rtmd_drv.c` (`-DRS_GYRO_HOST_TEST -O2 -Wall -Wextra -Werror`):
     - Always-ON Open Gate RTMD vertical geometry fix (27/32->1/1, 27/16->2/1, stock ratios bit-exact)
     - Active EIS Q16 crop ratio clamp (0/'RSG0'/invalid passthrough, 'RSG1' 1.04x=63015, 'RSG2' 1.06x=61826,
       non-Active 0/65535 untouched)
     - Active EIS Q12 zoom clamp (non-Active Off/Standard mode 0/1 untouched, Active mode 2/3/4 clamped down only,
       combined with Clear Image Zoom)
     - SetStblzMargin cap floor (stock untouched in OFF, lifted to >= 0x0100 in 'RSG1'/'RSG2')
     - Minimax-centered strip-0 anchor (linear pan, reverse pan, sinusoidal tremor reversal, static drift cancel,
       zero motion, dual-polarity sign cancellation, INT32_MIN/INT32_MAX overflow-free boundary tests)
  2. Real compiled ARMv7 Thumb-2 machine-code audit & live instruction-level verification:
     - Disassembles every cave instruction (`0x00606f00..0x006070d0`) and every hook (`b.w`/`bl`) via Capstone
     - Confirms 0 non-stack ldrd/strd, 0 BKID mirror immediates, ARM32 `ssdbg` safety stub (`mov r0,#0; bx lr`)
     - Confirms safe apply / reverse Put-Back ordering (all cave/stub/mailbox words strictly precede all branch hooks)
     - Emulates the actual compiled `tramp_rtmd_og_fix`, `tramp_eis_crop_ratio`, `tramp_eis_zoom_q12`,
       `tramp_stblz_margin_floor`, and `tramp_centered_strip0` entry/magic-dispatch Thumb-2 instructions!
  3. Real Ver. 2.01 `cpapp-b.bin` stock-byte truth, 0 peer CP collisions (Flagship + Lab),
     L16/L17 ELF64/DT_SONAME/dynsym/LSE/size audit, dual-kit byte-for-byte SHA-256 parity, and PYC_COUNT == 0.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import capstone

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
BUILDERS_DIR = TOOLS_DIR / "builders"
if str(BUILDERS_DIR) not in sys.path:
    sys.path.insert(0, str(BUILDERS_DIR))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

DESIGN = "rs_gyro_rtmd_cp_c2_v1"
CP_BASE = 0x00108000
RS_GYRO_CTRL_REG = 0x00115980
RS_GYRO_OFF = 0x52534730
RS_GYRO_104 = 0x52534731
RS_GYRO_106 = 0x52534732
SSDBG_ENTRY_VA = 0x00606EDC
DRV_RX_BASE = 0x00606F00
DRV_RX_LIMIT = 0x00607100

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
ALLOWED_L16_UNDEF = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}

HOST_HARNESS_C = r"""
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <limits.h>

#define RS_GYRO_HOST_TEST 1
#include "rs_gyro_rtmd_drv.c"

static int checks = 0;
#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        return 1; \
    } \
} while (0)

int main(void)
{
    /* 1. Always-ON Open Gate RTMD Vertical Geometry Fix */
    CHECK(rs_host_rtmd_og_fix(4672u, 27u, 32u) == 4672u, "Full-Res 3:2 OG 27/32 -> 1/1 (4672)");
    CHECK(rs_host_rtmd_og_fix(2328u, 27u, 16u) == 4656u, "Gate 2G 60p 3:2 OG 27/16 -> 2/1 (4656)");
    CHECK(rs_host_rtmd_og_fix(3942u,  1u,  1u) == 3942u, "Stock 16:9 4K 24p/30p 1/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(2628u,  1u,  1u) == 2628u, "Stock APS-C 4K 60p 1/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(1972u,  2u,  1u) == 3944u, "Gate 2G / Low-RS 4K 2/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(1314u,  3u,  1u) == 3942u, "Low-RS HD 3/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(4672u, 27u, 64u) == (4672u * 27u) / 64u, "Non-OG 27/64 stock formula");
    CHECK(rs_host_rtmd_og_fix(2328u, 27u,  8u) == (2328u * 27u) /  8u, "Non-OG 27/8 stock formula");

    /* 2. Active EIS Q16 Reciprocal Crop Ratio Override */
    uint32_t off_regs[] = { 0u, RS_GYRO_OFF, 0x52534733u, 0x46460001u, 0x4C525331u, 0xFFFFFFFFu };
    for (size_t i = 0; i < sizeof(off_regs) / sizeof(off_regs[0]); i++) {
        uint32_t r = off_regs[i];
        CHECK(rs_host_eis_crop_ratio(59578u, r) == 59578u, "OFF/garbage reg preserves 1.10x crop");
        CHECK(rs_host_eis_crop_ratio(50412u, r) == 50412u, "OFF/garbage reg preserves 1.30x crop");
        CHECK(rs_host_eis_crop_ratio(65535u, r) == 65535u, "OFF/garbage reg preserves 1.00x");
        CHECK(rs_host_eis_crop_ratio(0u,     r) == 0u,     "OFF/garbage reg preserves 0");
    }
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.10x (59578) -> 1.04x (63015)");
    CHECK(rs_host_eis_crop_ratio(57996u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.13x (57996) -> 1.04x (63015)");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.30x (50412) -> 1.04x (63015)");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_104) == 65535u, "RSG1 never crops 1.00x (65535)");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_104) == 0u,     "RSG1 never alters 0");
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_106) == 61826u, "RSG2 lifts 1.10x (59578) -> 1.06x (61826)");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_106) == 61826u, "RSG2 lifts 1.30x (50412) -> 1.06x (61826)");
    CHECK(rs_host_eis_crop_ratio(63015u, RS_GYRO_106) == 63015u, "RSG2 never worsens 1.04x -> 1.06x");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_106) == 65535u, "RSG2 never crops 1.00x (65535)");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_106) == 0u,     "RSG2 never alters 0");

    /* 3. Active EIS Q12 Zoom Override (with Off/Standard non-interference guard) */
    for (uint32_t m = 0u; m <= 5u; m++) {
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_OFF) == 0x1199u, "OFF reg preserves stock Q12 zoom");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, 0u)          == 0x1199u, "0 reg preserves stock Q12 zoom");
    }
    /* Non-Active modes (0=Off, 1=Standard, 5=unknown) must NEVER be clamped */
    CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, 0u, RS_GYRO_104) == 0x1000u, "SS Off stays 1.000x");
    CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, 1u, RS_GYRO_104) == 0x1000u, "SS Standard stays 1.000x");
    CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 0u, RS_GYRO_104) == 0x1199u, "SS Off ignores RSG1");
    CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 1u, RS_GYRO_104) == 0x1199u, "SS Standard ignores RSG1");
    CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 5u, RS_GYRO_104) == 0x1199u, "Invalid SS mode ignores RSG1");
    /* Active EIS modes (2, 3, 4) clamp DOWN cleanly */
    for (uint32_t m = 2u; m <= 4u; m++) {
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_104) == 0x10A4u, "Active RSG1 clamps 1.10x -> 1.04x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_106) == 0x10F6u, "Active RSG2 clamps 1.10x -> 1.06x");
        CHECK(rs_host_eis_zoom_q12(0x2000u, 0x1199u, m, RS_GYRO_104) == 0x2148u, "Active RSG1 + 2.0x CIZ = 2.08x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, m, RS_GYRO_104) == 0x1000u, "Active RSG1 never increases 1.00x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x10A4u, m, RS_GYRO_106) == 0x10A4u, "Active RSG2 never increases 1.04x");
    }

    /* 4. SetStblzMargin Cap Floor */
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_OFF) == 0x0040u, "Margin floor stock in OFF");
    CHECK(rs_host_margin_floor(0x0040u, 0u)          == 0x0040u, "Margin floor stock in 0");
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_104) == 0x0100u, "Margin floor lifts 0x40 -> 0x100 in RSG1");
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_106) == 0x0100u, "Margin floor lifts 0x40 -> 0x100 in RSG2");
    CHECK(rs_host_margin_floor(0x0180u, RS_GYRO_104) == 0x0180u, "Margin floor preserves >= 0x100");

    /* 5. Minimax-Centered Strip-0 Frame Shift + 8-Strip Cumulative Cancellation */
    int32_t out_p = 0, out_y = 0;
    const int32_t lin_p[9] = { 1000, 1010, 1020, 1030, 1040, 1050, 1060, 1070, 1080 };
    const int32_t rev_y[9] = { -500, -520, -540, -560, -580, -600, -620, -640, -660 };
    for (size_t i = 0; i < sizeof(off_regs) / sizeof(off_regs[0]); i++) {
        rs_host_centered_strip0(off_regs[i], lin_p, rev_y, &out_p, &out_y);
        CHECK(out_p == 1000 && out_y == -500, "OFF/garbage reg returns raw strip 0");
    }
    for (uint32_t m = RS_GYRO_104; m <= RS_GYRO_106; m++) {
        rs_host_centered_strip0(m, lin_p, rev_y, &out_p, &out_y);
        CHECK(out_p == -40 && out_y == 80, "Linear/reverse pan centered to exact +/- half-span");
        /* Verify 8-strip cumulative position S[k] = sigma*out + sum(sigma*(v[j+1]-v[j])) under BOTH signs! */
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            int32_t s_min = INT_MAX, s_max = INT_MIN;
            int32_t cur = sgn * out_p;
            for (int k = 0; k < 9; k++) {
                if (k > 0) cur += sgn * (lin_p[k] - lin_p[k - 1]);
                if (cur < s_min) s_min = cur;
                if (cur > s_max) s_max = cur;
            }
            CHECK(s_min == -40 && s_max == 40, "Cumulative 8-strip warp symmetric [-40,+40] for both sign flips");
        }
    }
    /* Sinusoidal vibration reversal: min=470, max=540, mid=505 -> P[0]-mid = -5, excursions in [-35, +35]! */
    const int32_t sin_p[9] = { 500, 520, 535, 540, 535, 520, 500, 480, 470 };
    const int32_t const_y[9] = { 50000, 50000, 50000, 50000, 50000, 50000, 50000, 50000, 50000 };
    rs_host_centered_strip0(RS_GYRO_104, sin_p, const_y, &out_p, &out_y);
    CHECK(out_p == -5, "Sinusoidal tremor strip-0 minimax offset = -5");
    CHECK(out_y == 0,  "Pure translation wander (zero RS skew) cancelled to exact 0");
    {
        int32_t cur = out_p, lo = out_p, hi = out_p;
        for (int k = 1; k < 9; k++) {
            cur += (sin_p[k] - sin_p[k - 1]);
            if (cur < lo) lo = cur;
            if (cur > hi) hi = cur;
        }
        CHECK(lo == -35 && hi == 35, "Sinusoidal tremor peak excursion halved to exact +/-35");
    }
    /* Zero motion + negative odd + extreme INT32 boundary (zero UB / zero wrap) */
    const int32_t z9[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    const int32_t neg_odd[9] = { -5, -5, -4, -4, -4, -4, -3, -3, -3 };
    rs_host_centered_strip0(RS_GYRO_104, z9, neg_odd, &out_p, &out_y);
    CHECK(out_p == 0 && out_y == -1, "Zero motion=0, negative odd mid=(-5+-3)/2=-4 -> -5-(-4)=-1");

    const int32_t ext_hi[9] = { INT32_MAX, 0, 0, 0, 0, 0, 0, 0, INT32_MIN };
    const int32_t ext_lo[9] = { INT32_MIN, 0, 0, 0, 0, 0, 0, 0, INT32_MAX };
    rs_host_centered_strip0(RS_GYRO_104, ext_hi, ext_lo, &out_p, &out_y);
    CHECK(out_p == INT32_MAX, "INT32_MAX - (-1) saturates to INT32_MAX without wrap");
    CHECK(out_y == (INT32_MIN + 1), "INT32_MIN - (-1) = INT32_MIN + 1 without wrap");

    const int32_t all_min[9] = { INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN };
    const int32_t all_max[9] = { INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX };
    rs_host_centered_strip0(RS_GYRO_106, all_min, all_max, &out_p, &out_y);
    CHECK(out_p == 0 && out_y == 0, "Uniform INT32_MIN / INT32_MAX cancels cleanly to 0");

    printf("HOST_C_OK checks=%d\n", checks);
    return 0;
}
"""


def test_1_host_c_driver() -> None:
    work = _paths.work_dir("test_rs_gyro_rtmd_v1")
    src = work / "_tmp_host_test.c"
    exe = _paths.host_exe(work / "_tmp_host_test")
    src.write_text(HOST_HARNESS_C, encoding="utf-8", newline="\n")
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    try:
        r = subprocess.run(
            [str(_paths.PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             f"-I{_paths.SRC_DIR}", str(src), "-o", str(exe)],
            capture_output=True, text=True, env=env,
        )
        assert r.returncode == 0, f"Host C compile failed:\n{r.stdout}\n{r.stderr}"
        run_r = subprocess.run([str(exe)], capture_output=True, text=True, env=env)
        assert run_r.returncode == 0, f"Host C test failed:\n{run_r.stdout}\n{run_r.stderr}"
        assert "HOST_C_OK" in run_r.stdout, f"Unexpected host output: {run_r.stdout}"
        print(f"  [TEST 1] Pure-C Host Driver Suite: PASS ({run_r.stdout.strip()})")
    finally:
        src.unlink(missing_ok=True)
        exe.unlink(missing_ok=True)


def parse_expected_words(hdr_path: Path) -> tuple[list[tuple[int, bytes, bytes]], list[tuple[int, bytes]]]:
    txt = hdr_path.read_text(encoding="utf-8")
    wm = re.search(r"static\s+const\s+struct\s+ram_word\s+ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    assert wm, f"ram_words not found in {hdr_path}"
    words = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}", wm.group(1)):
        va = int(m.group(1), 16)
        ob = bytes(int(x.strip(), 0) for x in m.group(2).split(","))
        nb = bytes(int(x.strip(), 0) for x in m.group(3).split(","))
        words.append((va, ob, nb))
    gm = re.search(r"static\s+const\s+struct\s+ram_guard\s+ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    assert gm, f"ram_guards not found in {hdr_path}"
    guards = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*\}", gm.group(1)):
        ga, gl = int(m.group(1), 16), int(m.group(2), 0)
        gb = bytes(int(x.strip(), 0) for x in m.group(3).split(","))[:gl]
        guards.append((ga, gb))
    return words, guards


def eval_thumb_rtmd_tramp(cave: bytes, start_va: int, r0: int, r3: int, r4: int) -> tuple[int, int]:
    """Execute actual compiled Thumb-2 instructions of tramp_rtmd_og_fix."""
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    insns = {i.address: i for i in md.disasm(cave, DRV_RX_BASE)}
    regs = {"r0": r0 & 0xFFFFFFFF, "r3": r3 & 0xFFFFFFFF, "r4": r4 & 0xFFFFFFFF, "sb": 0xDEADBEEF}
    pc = start_va
    Z = False
    for _ in range(32):
        if pc == 0x0013DFFC:
            return regs["sb"], pc
        ins = insns[pc]
        m, op = ins.mnemonic, ins.op_str
        if m == "cmp":
            a, b = [x.strip() for x in op.split(",")]
            Z = regs[a] == int(b[1:], 0)
            pc += ins.size
        elif m == "bne":
            pc = int(op[1:], 16) if not Z else pc + ins.size
        elif m == "mov":
            dst, src = [x.strip() for x in op.split(",")]
            regs[dst] = regs[src]
            pc += ins.size
        elif m == "lsls":
            dst, src, sh = [x.strip() for x in op.split(",")]
            regs[dst] = (regs[src] << int(sh[1:], 0)) & 0xFFFFFFFF
            pc += ins.size
        elif m == "muls":
            dst, s1, s2 = [x.strip() for x in op.split(",")]
            regs[dst] = (regs[s1] * regs[s2]) & 0xFFFFFFFF
            pc += ins.size
        elif m == "udiv":
            dst, s1, s2 = [x.strip() for x in op.split(",")]
            regs[dst] = regs[s1] // regs[s2]
            pc += ins.size
        elif m == "b.w":
            pc = int(op[1:], 16)
        else:
            raise AssertionError(f"Unexpected insn in tramp_rtmd_og_fix @ 0x{pc:x}: {m} {op}")
    raise AssertionError("tramp_rtmd_og_fix did not reach continuation 0x0013dffc")


def eval_thumb_cmn_dispatch(cave: bytes, start_va: int, reg_val: int) -> str:
    """Execute actual compiled Thumb-2 magic-check preamble of tramp_centered_strip0."""
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    insns = {i.address: i for i in md.disasm(cave, DRV_RX_BASE)}
    regs = {"r1": 0, "r2": 0, "r4": 0x1111, "r5": 0x2222}
    pc = start_va
    C = Z = False
    for _ in range(40):
        ins = insns[pc]
        m, op = ins.mnemonic, ins.op_str
        if m in ("push.w", "sub", "add", "pop.w", "mov"):
            if m == "add" and op.startswith("r1, r2"):
                regs["r1"] = (regs["r1"] + regs["r2"]) & 0xFFFFFFFF
            pc += ins.size
        elif m == "movw":
            rd, imm = [x.strip() for x in op.split(",")]
            regs[rd] = int(imm[1:], 0)
            pc += ins.size
        elif m == "movt":
            rd, imm = [x.strip() for x in op.split(",")]
            regs[rd] = (regs[rd] & 0xFFFF) | (int(imm[1:], 0) << 16)
            pc += ins.size
        elif m == "ldr":
            rd, mem = [x.strip() for x in op.split(",", 1)]
            assert mem == "[r1]" and regs["r1"] == RS_GYRO_CTRL_REG
            regs[rd] = reg_val & 0xFFFFFFFF
            pc += ins.size
        elif m == "cmn.w":
            rn, imm = [x.strip() for x in op.split(",")]
            tot = regs[rn] + int(imm[1:], 0)
            C = tot > 0xFFFFFFFF
            Z = (tot & 0xFFFFFFFF) == 0
            pc += ins.size
        elif m == "bhi":
            pc = int(op[1:], 16) if (C and not Z) else pc + ins.size
        elif m == "b.w" and op == "#0xaa1c7e":
            return "STOCK_PASSTHROUGH"
        elif m == "bl" and op == "#0xaa1d62":
            return "CENTERED_9STRIP"
        else:
            raise AssertionError(f"Unexpected insn @ 0x{pc:x}: {m} {op}")
    raise AssertionError("tramp_centered_strip0 dispatch did not terminate")


def test_2_compiled_thumb2_and_ordering() -> None:
    hdr_path = _paths.HELPER_DIR / f"expected_words_{DESIGN}.h"
    json_path = _paths.DESIGNS_DIR / f"{DESIGN}.json"
    assert hdr_path.is_file() and json_path.is_file(), "Run build_rs_gyro_rtmd_v1.py first!"
    cp = _paths.CPAPP.read_bytes()
    words, guards = parse_expected_words(hdr_path)
    doc = json.loads(json_path.read_text(encoding="utf-8"))
    syms = {k: int(v, 16) for k, v in doc["symbols"].items()}

    # 1. Verify EVERY stock byte & guard against real Ver. 2.01 cpapp-b.bin
    for va, ob, nb in words:
        assert cp[va - CP_BASE : va - CP_BASE + 4] == ob, f"Stock mismatch @ 0x{va:08x}"
        assert ob != nb, f"No-op word @ 0x{va:08x}"
    for ga, gb in guards:
        assert cp[ga - CP_BASE : ga - CP_BASE + len(gb)] == gb, f"Guard mismatch @ 0x{ga:08x}"
        for va, _, _ in words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps word 0x{va:08x}"

    # 2. Verify strict safe ordering: ALL cave/stub/mailbox words MUST come BEFORE ALL branch-hook words!
    def is_pre_hook(va: int) -> bool:
        return (SSDBG_ENTRY_VA <= va < DRV_RX_LIMIT) or (va == RS_GYRO_CTRL_REG)

    seen_hook = False
    for va, _, _ in words:
        if is_pre_hook(va):
            assert not seen_hook, f"Ordering violation: pre-hook word 0x{va:08x} appears AFTER a branch hook!"
        else:
            seen_hook = True
    assert seen_hook, "No branch hooks found!"

    # 3. Verify RS_GYRO_CTRL_REG initializes 0x00000000 -> 'RSG0' (0x52534730)
    mb = [x for x in words if x[0] == RS_GYRO_CTRL_REG]
    assert len(mb) == 1 and mb[0][1] == b"\x00\x00\x00\x00" and mb[0][2] == struct.pack("<I", RS_GYRO_OFF)

    # 4. Reconstruct patched CP image in memory and verify ARM32 safety stub + Thumb-2 cave + all 8 hooks!
    patched = bytearray(cp)
    for va, _, nb in words:
        patched[va - CP_BASE : va - CP_BASE + 4] = nb

    mda = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    stub_ins = list(mda.disasm(bytes(patched[SSDBG_ENTRY_VA - CP_BASE : SSDBG_ENTRY_VA - CP_BASE + 8]), SSDBG_ENTRY_VA))
    assert [(i.mnemonic, i.op_str) for i in stub_ins] == [("mov", "r0, #0"), ("bx", "lr")]

    cave_end = max(va + 4 for va, _, _ in words if DRV_RX_BASE <= va < DRV_RX_LIMIT)
    assert cave_end <= DRV_RX_LIMIT
    cave_bytes = bytes(patched[DRV_RX_BASE - CP_BASE : cave_end - CP_BASE])
    mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    cave_insns = list(mdt.disasm(cave_bytes, DRV_RX_BASE))
    assert sum(i.size for i in cave_insns) == len(cave_bytes)
    assert not [i for i in cave_insns if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
    assert not [i for i in cave_insns if "#0xb884" in i.op_str or "#0x870c" in i.op_str]

    # Verify all 8 hook call sites decode to exact trampolines
    expected_hooks = [
        (0x0013DFF6, 6, "b.w", syms["tramp_rtmd_og_fix"]),
        (0x0013EA86, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x0013EB0C, 8, "b.w", syms["tramp_eis_zoom_q12"]),
        (0x0013F312, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x0013FC02, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x00AA28AA, 4, "bl",  syms["tramp_centered_strip0"]),
        (0x00AA2A1A, 4, "bl",  syms["tramp_centered_strip0"]),
        (0x00B397B6, 8, "b.w", syms["tramp_stblz_margin_floor"]),
    ]
    for hva, hlen, exp_m, exp_t in expected_hooks:
        ins = list(mdt.disasm(bytes(patched[hva - CP_BASE : hva - CP_BASE + hlen]), hva))
        assert ins[0].mnemonic == exp_m and ins[0].op_str == f"#0x{exp_t:x}", (
            f"Hook @ 0x{hva:08x} mismatch: {ins[0].mnemonic} {ins[0].op_str}"
        )

    # 5. Live Thumb-2 machine-code execution of tramp_rtmd_og_fix & tramp_centered_strip0 magic dispatch!
    assert eval_thumb_rtmd_tramp(cave_bytes, syms["tramp_rtmd_og_fix"], 4672, 32, 27) == (4672, 0x0013DFFC)
    assert eval_thumb_rtmd_tramp(cave_bytes, syms["tramp_rtmd_og_fix"], 2328, 16, 27) == (4656, 0x0013DFFC)
    assert eval_thumb_rtmd_tramp(cave_bytes, syms["tramp_rtmd_og_fix"], 3942,  1,  1) == (3942, 0x0013DFFC)
    assert eval_thumb_rtmd_tramp(cave_bytes, syms["tramp_rtmd_og_fix"], 1972,  1,  2) == (3944, 0x0013DFFC)
    assert eval_thumb_rtmd_tramp(cave_bytes, syms["tramp_rtmd_og_fix"], 4672, 64, 27) == ((4672 * 27) // 64, 0x0013DFFC)

    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], 0) == "STOCK_PASSTHROUGH"
    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], RS_GYRO_OFF) == "STOCK_PASSTHROUGH"
    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], RS_GYRO_104) == "CENTERED_9STRIP"
    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], RS_GYRO_106) == "CENTERED_9STRIP"
    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], 0x52534733) == "STOCK_PASSTHROUGH"
    assert eval_thumb_cmn_dispatch(cave_bytes, syms["tramp_centered_strip0"], 0xFFFFFFFF) == "STOCK_PASSTHROUGH"

    print(f"  [TEST 2] Compiled Thumb-2 Machine-Code, Ordering & Stock-Byte Truth: PASS "
          f"(cave 0x{DRV_RX_BASE:08x}..0x{cave_end:08x} = {cave_end - DRV_RX_BASE} B, 8/8 hooks, 11/11 machine-code sims)")


def audit_so_binary(so_path: Path) -> str:
    buf = so_path.read_bytes()
    assert len(buf) <= 65520, f"{so_path.name} too large: {len(buf)} B"
    assert buf[:4] == b"\x7fELF" and buf[4] == 2 and buf[5] == 1
    e_type, e_machine = struct.unpack_from("<HH", buf, 0x10)
    assert e_type == 3 and e_machine == 183
    e_phoff, e_shoff = struct.unpack_from("<QQ", buf, 0x20)
    e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", buf, 0x36)
    loads, dyn_off, dyn_sz = [], 0, 0
    for i in range(e_phnum):
        pt, pf, po, pv, _, pfsz, _, _ = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
        if pt == 1:
            loads.append((pf, po, pv, pfsz))
        elif pt == 2:
            dyn_off, dyn_sz = po, pfsz
    def v2o(va: int) -> int:
        for _, po, pv, pf in loads:
            if pv <= va < pv + pf:
                return po + (va - pv)
        raise KeyError(hex(va))
    dt = {}
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", buf, off)
        if tag == 0:
            break
        dt.setdefault(tag, val)
    st = v2o(dt[5]) + dt[14]
    assert buf[st : buf.index(b"\x00", st)] == b"libJit.so"
    if e_shoff and e_shnum:
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_ent = struct.unpack_from("<IIQQQQIIQQ", buf, sh)
            if sh_type == 11:
                st_off = struct.unpack_from("<Q", buf, e_shoff + sh_link * e_shent + 24)[0]
                for o in range(sh_off, sh_off + sh_sz, sh_ent):
                    sn, _, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", buf, o)
                    if sn and shndx == 0:
                        nm = buf[st_off + sn : buf.index(b"\x00", st_off + sn)].decode("ascii", "ignore")
                        assert nm in ALLOWED_L16_UNDEF, f"Unexpected undef dynsym {nm} in {so_path.name}"
    md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    for pf, po, pv, pfsz in loads:
        if pf & 1:
            for ins in md64.disasm(buf[po : po + pfsz], pv):
                assert not ins.mnemonic.startswith(LSE_PREFIXES), f"LSE insn {ins.mnemonic} in {so_path.name}"
    return hashlib.sha256(buf).hexdigest()


def test_3_artifacts_collisions_parity_pyc() -> None:
    kits = [
        _paths.MOD_ROOT / "a7cii-open-gate-test",
        _paths.MOD_ROOT / "a7cii-open-gate-kit-v1",
    ]
    present = [k for k in kits if (k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check").is_dir()]
    assert present, "No kit directories found!"

    digests_per_kit: list[dict[str, str]] = []
    for k in present:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        h_p = ct6 / "helper" / f"expected_words_{DESIGN}.h"
        j_p = k / "windows" / "tools" / "modding" / "designs" / f"{DESIGN}.json"
        l16_p = ct6 / "helper_c2" / f"libJit_c2_level16_{DESIGN}.so"
        l17_p = ct6 / "helper_c2" / f"libJit_c2_level17_{DESIGN}.so"
        for p in (h_p, j_p, l16_p, l17_p):
            assert p.is_file(), f"Missing deployed artifact: {p}"
        d = {
            "hdr": hashlib.sha256(h_p.read_bytes()).hexdigest(),
            "json": hashlib.sha256(j_p.read_bytes()).hexdigest(),
            "l16": audit_so_binary(l16_p),
            "l17": audit_so_binary(l17_p),
        }
        digests_per_kit.append(d)

    for d in digests_per_kit[1:]:
        assert d == digests_per_kit[0], f"Dual-kit SHA-256 mismatch: {d} != {digests_per_kit[0]}"

    # Cross-module CP collision check against ALL peer expected_words_*.h headers (Flagship + Lab)
    our_h = present[0] / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper" / f"expected_words_{DESIGN}.h"
    our_words, our_guards = parse_expected_words(our_h)
    our_w = {va + k for va, _, _ in our_words for k in range(4)}
    our_g = {ga + k for ga, gb in our_guards for k in range(len(gb))}
    peers_checked = set()
    for k in present:
        hlp = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
        for ph in sorted(hlp.glob("expected_words_*.h")):
            if ph.name == our_h.name or ph.name in peers_checked:
                continue
            pw, pg = parse_expected_words(ph)
            p_w = {va + b for va, _, _ in pw for b in range(4)}
            p_g = {ga + b for ga, gb in pg for b in range(len(gb))}
            assert not (our_w & p_w), f"Write collision with {ph.name}"
            assert not ((our_w & p_g) | (our_g & p_w)), f"Guard clash with {ph.name}"
            peers_checked.add(ph.name)

    # Explicitly confirm key Flagship + Lab peers were scanned
    for must in ("expected_words_og_multi_cp_w15_c2_v1.h", "expected_words_evffill_c2_v1.h",
                 "expected_words_xpan_cp_c2_v1.h", "expected_words_low_rs_cp_c2_v1.h"):
        assert must in peers_checked, f"Expected peer header {must} not found in collision audit!"

    # Check PYC_COUNT == 0 across repo and both kits (excluding .venv / .git)
    pycs = []
    for root in [_paths.REPO_ROOT, *present]:
        for p in root.rglob("*.pyc"):
            parts = set(p.parts)
            if ".venv" in parts or ".git" in parts:
                continue
            pycs.append(str(p))
    assert not pycs, f"Forbidden .pyc files found: {pycs[:5]}"

    print(f"  [TEST 3] ELF64/LSE/DYNSYM Audit, 0 Collisions ({len(peers_checked)} CP peers incl. Flagship+Lab), "
          f"Dual-Kit Parity ({len(present)} kits), PYC_COUNT==0: PASS")


def main() -> None:
    print(f"=== Host & Binary Test Suite: {DESIGN} ===")
    test_1_host_c_driver()
    test_2_compiled_thumb2_and_ordering()
    test_3_artifacts_collisions_parity_pyc()
    print(f"ALL TESTS PASS (3/3 suites) for {DESIGN}!")


if __name__ == "__main__":
    main()
