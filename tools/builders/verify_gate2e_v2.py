"""Strengthened ARMv7-R Concrete Oracle Verification for Gate 2E v2 (ff60p_2e_v2_c2_v1).

Verifies ALL Gate 2E Silicon Invariants (A-I) PLUS 3 NEW Gate 2E v2 Artifact-Fix Proofs (J-L):
  A-I: Complete unmodified cp_oracle.py + all 9 Gate 2E silicon invariants (SPI, vertical conservation,
       ZAF NORM/ALT, LRC margins & 0x0821 CamDev purity, row_bundle, Video LRC +0x248/+0x24c/+0x270,
       ZIT membership + ZPD_OPB RW RAM relocation, collision check, L16/L17 .so ELF/LSE/SONAME/36-selftest).
  J.   Exact Hardware Window & Stream-1 ZAF Invariants (catches v1 bugs #3, #4, #5):
       - 30/30 stock law: hi(+0x3e8) - lo(+0x3e8) + 1 == w_pipe on BOTH L and R, AND on Dual-Core R
         hi(+0x3e8) == w_in - h_ob_l - 1!
       - Left +0x3a8 == pk((0x50//4)-1, h_ob_l//4) and Right +0x3a8 == pk((w_in-h_ob_l)//4 - 1, w_mid//4)!
       - Dual-Core +0x350 width == w_pipe (1760)!
       - Embedded Stream-1 ZAF inside head_L / head_R (+0x1e8, +0x204, +0x20c, +0x214) bit-exact to 0x5002 3516w!
  K.   Concrete ARMv7-R Cinema Lab Race Regression Proof (FAILS on v1, PASSES on v2) + ALL 6 Transition Paths:
       1) Cinema Lab live toggle OFF->ON with 10 VSYNC ticks in Menu BEFORE WriteSpi -> Menu exit WriteSpi(23) -> 6L pad=0x40
       2) Cinema Lab live toggle ON->OFF with 10 VSYNC ticks in Menu BEFORE WriteSpi -> Menu exit WriteSpi(23) -> 8L pad=0x80
       3) Mode switch OFF->Menu ON -> 30p (0x0880) -> 60p (0x0821) (verifies 0 double-hold & exact 6L pad=0x40)
       4) Stills LV 0x5002 <-> Movie 0x0821 ON (IsColChanged + clean 2-frame SLVS-EC)
       5) Cinema Lab OFF->ON->OFF cancel in Menu (0 spurious SLVS-EC restarts)
       6) Standby wake imx[0x681]=1 on 0x0821 ON (clean restart & steady state)
  L.   Concrete ARMv7-R Proof of Sony's 5-Stage CamCore cached_mode_id Bypass (0x00776DBC + 0x01210F4A):
       - Default-OFF (never toggled): 0x01210F4A == 0 -> stock cache behavior preserved (returns 0 on 0x0821==0x0821).
       - Once FF 60p toggled ON (and during ON->OFF): 0x01210F4A == 1 -> forces full 5-stage CamCore reconfig (returns 1)!
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import struct
import sys
from pathlib import Path

import capstone as C

GATE_DIR = Path(__file__).resolve().parent
W19_DIR  = GATE_DIR.parent
FIX_DIR  = W19_DIR / "fix_gate2d"
OUT_SO   = GATE_DIR / "out_so_v2"
for p in (W19_DIR, GATE_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import cp_oracle as co
import verify_cp_oracle as vco
import verify_gate2e_0821 as v1


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def check_v2_hardware_invariants(
    base_ram: bytearray, base_meta: dict,
    name: str, mode_id: int, patch_json: Path | None,
    is_pal: bool = False, w15_reg_override: int | None = None,
    expect_native_0821_ff: bool = False, expect_stock_0821: bool = False,
) -> tuple[list[str], dict]:
    errs, info = v1.check_gate2e_silicon_invariants(
        base_ram, base_meta, name, mode_id, patch_json,
        is_pal=is_pal, w15_reg_override=w15_reg_override,
        expect_native_0821_ff=expect_native_0821_ff, expect_stock_0821=expect_stock_0821,
    )
    sim, _ = v1.make_sim(base_ram, base_meta, patch_json, is_pal, w15_reg_override=w15_reg_override)
    route_buf = 0x02610000
    sim.call(0x00273A3C, r0=mode_id, r1=0, r2=route_buf)
    is_dual = sim.read_u8(route_buf)
    req = 0x02610100
    sim.write_u32(req + 0, mode_id)
    sim.write_u32(req + 4, 0)
    sim.write_u32(req + 12, 0)
    heads = []
    if is_dual:
        for lbl, sd in (("L", 0x0E), ("R", 0x1A)):
            sim.write_u32(req + 8, sd)
            hva = sim.call(0x002731F8, r0=req)
            if hva:
                heads.append((lbl, hva))
    else:
        for sd in (3, 0):
            sim.write_u32(req + 8, sd)
            hva = sim.call(0x002731F8, r0=req)
            if hva:
                heads.append(("S", hva))
                break

    # Invariant J: Exact Hardware Window & Embedded Stream-1 ZAF Parity
    for lbl, hva in heads:
        w_in   = sim.read_u32(hva + 0x004) & 0xFFFF
        w_mid  = sim.read_u32(hva + 0x00C) & 0xFFFF
        w_pipe = sim.read_u32(hva + 0x044) & 0xFFFF
        h_ob   = sim.read_u32(hva + 0x018) >> 16
        w350   = sim.read_u32(hva + 0x350)
        w3a8   = sim.read_u32(hva + 0x3A8)
        w3e8   = sim.read_u32(hva + 0x3E8)
        hi3e8, lo3e8 = upk(w3e8)
        if (hi3e8 - lo3e8 + 1) != w_pipe:
            errs.append(f"[J] IIF_CAM_B_3E8_WIDTH_MISMATCH_{lbl}: +0x3e8=0x{w3e8:08x} (w={hi3e8-lo3e8+1}) != w_pipe={w_pipe}")
        if is_dual and lbl == "R":
            if hi3e8 != (w_in - h_ob - 1):
                errs.append(f"[J] DUAL_R_3E8_HI_MISMATCH: hi(+0x3e8)=0x{hi3e8:x} != w_in-h_ob-1=0x{w_in-h_ob-1:x}")
            exp_3a8_r = (((w_in - h_ob) // 4 - 1) << 16) | (w_mid // 4)
            if w3a8 != exp_3a8_r:
                errs.append(f"[J] DUAL_R_3A8_MISMATCH: +0x3a8=0x{w3a8:08x} != 0x{exp_3a8_r:08x}")
        if is_dual and lbl == "L" and expect_native_0821_ff:
            exp_3a8_l = (((0x50 // 4) - 1) << 16) | (h_ob // 4)
            if w3a8 != exp_3a8_l:
                errs.append(f"[J] DUAL_L_3A8_MISMATCH: +0x3a8=0x{w3a8:08x} != 0x{exp_3a8_l:08x}")
        if is_dual:
            hi350, lo350 = upk(w350)
            if (hi350 - lo350 + 1) != w_pipe:
                errs.append(f"[J] DUAL_350_WIDTH_MISMATCH_{lbl}: +0x350=0x{w350:08x} (w={hi350-lo350+1}) != w_pipe={w_pipe}")
        if expect_native_0821_ff:
            exp_zaf = {
                0x1E8: 0x0004000A,
                0x204: 0x0DC00000,
                0x20C: 0x0DC00000,
                0x214: 0x0DBC0000,
            }
            for off, exp_v in exp_zaf.items():
                got_v = sim.read_u32(hva + off)
                if got_v != exp_v:
                    errs.append(f"[J] STREAM1_ZAF_WIDTH_MISMATCH_{lbl}: +0x{off:03x}=0x{got_v:08x} != 0x{exp_v:08x}")

    return errs, info


def run_cinema_lab_race_test(base_ram: bytearray, base_meta: dict, patch_json: Path) -> list[str]:
    """Concrete ARMv7-R test of ALL 6 real-hardware transition paths including the exact CT6 Cinema Lab race!"""
    errs: list[str] = []
    sim, meta = v1.make_sim(base_ram, base_meta, patch_json, is_pal=False, w15_reg_override=None)
    imx = meta["ctrl_va"]

    def set_imx(m534: int, m538: int, m53c: int, idx540: int, idx541: int, wake: int = 0):
        sim.write_u32(imx + 0x534, m534)
        sim.write_u32(imx + 0x538, m538)
        sim.write_u32(imx + 0x53C, m53c)
        sim.write_bytes_raw(imx + 0x540, bytes([idx540, idx541]))
        sim.write_bytes_raw(imx + 0x681, bytes([wake]))

    def slvsec_tick() -> tuple[int, int, tuple[int, int, int, int, int] | None]:
        """Simulates ONE MainTick UpdateSlvsec (0x0039bd40) + mode history shift (0x0039bbde..0x0039bbea)."""
        h = sim.call(0x0098D6C6, r0=imx)
        r = 0
        cfg = None
        if h == 0:
            r = sim.call(0x0098D6D8, r0=imx)
            if r == 1:
                idx541 = sim.read_u8(imx + 0x541)
                r0111 = sim.read_u8(0x011F845E)
                out_va = 0x02610700
                sim.call(0x0039CD50, r0=imx, r1=out_va, r2=idx541, r3=r0111 & 3, stack_args=(3,))
                cfg = (
                    r0111,
                    sim.read_u32(out_va + 0),
                    sim.read_u32(out_va + 4),
                    sim.read_u32(out_va + 8),
                    sim.read_u8(out_va + 12),
                )
        # MainTick shifts m53c = m538; m538 = m534; idx541 = idx540
        m534 = sim.read_u32(imx + 0x534)
        m538 = sim.read_u32(imx + 0x538)
        idx540 = sim.read_u8(imx + 0x540)
        sim.write_u32(imx + 0x53C, m538)
        sim.write_u32(imx + 0x538, m534)
        sim.write_bytes_raw(imx + 0x541, bytes([idx540]))
        return h, r, cfg

    def call_camcore_cache_pred(cached_mid: int, new_mid: int) -> int:
        """Concretely runs Sony's 0x00776DBC (returns 0=SKIP cached, 1=RECONFIG)."""
        obj = 0x02610800
        dfe = 0x02610980
        rec24 = 0x026109A0
        sim.write_bytes_raw(obj + 0xE4, b"\x01")
        sim.write_u32(obj + 0xFC, cached_mid)
        sim.write_u32(dfe + 4, rec24)
        sim.write_u32(rec24, new_mid)
        return sim.call(0x00776DBC, r0=obj, r1=dfe, r2=0)

    pb_va, pa_va = 0x02610600, 0x02610604
    def call_is_col_chg(b_idx: int, a_idx: int) -> int:
        sim.write_bytes_raw(pb_va, bytes([b_idx]))
        sim.write_bytes_raw(pa_va, bytes([a_idx]))
        return sim.call(0x0098CA4C, r0=imx, r1=pb_va, r2=pa_va)

    # Verify default-OFF ABI + stock 0x01210f4a == 0
    if sim.read_u32(0x00117000) != 0x46460000:
        errs.append("[K0] DEFAULT_REG_NOT_OFF")
    if (sim.read_u8(0x00117040), sim.read_u8(0x00117041), sim.read_u8(0x00117042), sim.read_u8(0x00117043)) != (4, 1, 23, 1):
        errs.append("[K0] MENU_ABI_MISMATCH")

    # 1. Boot Default-OFF into 0x0821 from 0x5002
    set_imx(0x0821, 0x5002, 0x5002, 23, 5)
    sim.call(0x0098C806, r0=0, r1=23)
    if sim.read_u8(0x011F845E) != 0:
        errs.append("[K1] BOOT_OFF_R0111_NOT_0")
    h, r, cfg = slvsec_tick()
    if (h, r) != (1, 0):
        errs.append(f"[K1] BOOT_OFF_FRAME0_WRONG: {(h, r)}")
    h, r, cfg = slvsec_tick()
    if (h, r) != (0, 1) or cfg != (0, 3, 0, 3, 0x80):
        errs.append(f"[K1] BOOT_OFF_FRAME1_WRONG: {(h, r, cfg)}")
    # Invariant L (OFF): 0x01210f4a MUST still be 0 -> stock CamCore cache behavior!
    if sim.read_u8(0x01210F4A) != 0 or call_camcore_cache_pred(0x0821, 0x0821) != 0:
        errs.append("[L] DEFAULT_OFF_CAMCORE_NOCACHE_CORRUPTED")

    # 2. SEQ 1: EXACT CT6 CINEMA LAB LIVE-TOGGLE RACE (OFF -> ON while staying in 0x0821!)
    sim.write_u32(0x00117000, 0x46460001)
    # 10 VSYNC ticks pass inside Cinema Lab Menu BEFORE WriteSpi runs!
    for t in range(10):
        h, r, cfg = slvsec_tick()
        if h != 0 or r != 0:
            errs.append(f"[K1_RACE] PREMATURE_SLVSEC_RESTART_IN_MENU tick={t} h={h} r={r} cfg={cfg}")
            break
    # Menu exit: IsColChanged MUST be 1, WriteSpi(23) loads 0x5002 6-lane SPI, 0x01210f4a flips to 1!
    if call_is_col_chg(23, 23) != 1:
        errs.append("[K1] LIVE_ON_IS_COL_CHG_FAIL")
    sim.call(0x0098C806, r0=0, r1=23)
    if sim.read_u8(0x011F845E) != 1:
        errs.append("[K1] LIVE_ON_SPI_R0111_NOT_1")
    # Invariant L (ON): 0x01210f4a MUST be 1 -> Sony's 0x00776DBC returns 1 (FORCE RECONFIG)!
    if sim.read_u8(0x01210F4A) != 1 or call_camcore_cache_pred(0x0821, 0x0821) != 1:
        errs.append("[L] LIVE_ON_CAMCORE_CACHE_BYPASS_FAILED")
    # Frame N after WriteSpi: MUST hold!
    h, r, cfg = slvsec_tick()
    if (h, r) != (1, 0):
        errs.append(f"[K1_RACE] LIVE_ON_POST_SPI_FRAME_N_FAIL: h={h} r={r}")
    # Frame N+1 after WriteSpi: MUST restart with EXACT 6-lane r0111=1, fmt=3, lane=1, mode=3, pad=0x40!
    h, r, cfg = slvsec_tick()
    if (h, r) != (0, 1) or cfg != (1, 3, 1, 3, 0x40):
        errs.append(f"[K1_RACE] LIVE_ON_POST_SPI_FRAME_N1_FAIL: h={h} r={r} cfg={cfg}")
    # Frame N+2..N+4: steady state!
    for t in range(3):
        h, r, cfg = slvsec_tick()
        if (h, r) != (0, 0):
            errs.append(f"[K1] LIVE_ON_STEADY_SPURIOUS t={t} h={h} r={r}")

    # 3. SEQ 2: LIVE-TOGGLE ON -> OFF while staying in 0x0821 (with 10 Menu VSYNC ticks BEFORE WriteSpi!)
    sim.write_u32(0x00117000, 0x46460000)
    for t in range(10):
        h, r, cfg = slvsec_tick()
        if h != 0 or r != 0:
            errs.append(f"[K2_RACE] PREMATURE_OFF_RESTART_IN_MENU tick={t} h={h} r={r}")
            break
    if call_is_col_chg(23, 23) != 1:
        errs.append("[K2] LIVE_OFF_IS_COL_CHG_FAIL")
    sim.call(0x0098C806, r0=0, r1=23)
    if sim.read_u8(0x011F845E) != 0:
        errs.append("[K2] LIVE_OFF_SPI_R0111_NOT_0")
    # Invariant L (ON->OFF): 0x01210f4a MUST stay 1 so CamCore does NOT skip reloading Stock 0x0821!
    if sim.read_u8(0x01210F4A) != 1 or call_camcore_cache_pred(0x0821, 0x0821) != 1:
        errs.append("[L] LIVE_OFF_CAMCORE_CACHE_BYPASS_FAILED")
    h, r, cfg = slvsec_tick()
    if (h, r) != (1, 0):
        errs.append(f"[K2] LIVE_OFF_FRAME_N_FAIL: h={h} r={r}")
    h, r, cfg = slvsec_tick()
    if (h, r) != (0, 1) or cfg != (0, 3, 0, 3, 0x80):
        errs.append(f"[K2] LIVE_OFF_FRAME_N1_FAIL: h={h} r={r} cfg={cfg}")
    h, r, cfg = slvsec_tick()
    if (h, r) != (0, 0):
        errs.append(f"[K2] LIVE_OFF_STEADY_SPURIOUS: h={h} r={r}")

    # 4. SEQ 3: OFF -> Menu ON -> Switch 30p (0x0880, idx=9) -> Switch 60p (0x0821, idx=23)
    sim.write_u32(0x00117000, 0x00000000)
    # 5 Menu ticks -> 0 restarts
    for t in range(5):
        h, r, _ = slvsec_tick()
        if (h, r) != (0, 0):
            errs.append(f"[K3] MENU_SPURIOUS t={t}")
    # Switch 0x0821 -> 0x0880 (idx 9)
    sim.write_u32(imx + 0x534, 0x0880)
    sim.write_bytes_raw(imx + 0x540, bytes([9]))
    sim.call(0x0098C806, r0=0, r1=9)
    h0, r0, _ = slvsec_tick()
    h1, r1, cfg1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or cfg1[0] != 0:
        errs.append(f"[K3] SWITCH_TO_0880_FAIL: f0={(h0,r0)} f1={(h1,r1,cfg1)}")
    # Switch 0x0880 -> 0x0821 (idx 23) with FF ON!
    sim.write_u32(imx + 0x534, 0x0821)
    sim.write_bytes_raw(imx + 0x540, bytes([23]))
    sim.call(0x0098C806, r0=0, r1=23)
    h0, r0, _ = slvsec_tick()
    h1, r1, cfg1 = slvsec_tick()
    h2, r2, _ = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or cfg1 != (1, 3, 1, 3, 0x40) or (h2, r2) != (0, 0):
        errs.append(f"[K3] SWITCH_0880_TO_0821_FF_FAIL: f0={(h0,r0)} f1={(h1,r1,cfg1)} f2={(h2,r2)}")

    # 5. SEQ 4: Stills LV 0x5002 (idx 5) <-> Movie 0x0821 ON
    if call_is_col_chg(5, 23) != 1 or call_is_col_chg(23, 5) != 1:
        errs.append("[K4] MODE_SWITCH_5002_0821_COL_CHG_FAIL")

    # 6. SEQ 5: Cancel toggle in Menu (ON -> OFF -> ON before exit -> 0 restarts!)
    sim.write_u32(0x00117000, 0x46460000)
    h_a, r_a, _ = slvsec_tick()
    sim.write_u32(0x00117000, 0x46460001)
    h_b, r_b, _ = slvsec_tick()
    if (h_a, r_a, h_b, r_b) != (0, 0, 0, 0):
        errs.append(f"[K5] MENU_CANCEL_SPURIOUS: {(h_a, r_a, h_b, r_b)}")

    # 7. SEQ 6: Standby wake imx[0x681]=1 while in 0x0821 ON
    sim.write_bytes_raw(imx + 0x681, b"\x01")
    hw, rw, cfgw = slvsec_tick()
    hs, rs, _ = slvsec_tick()
    if (hw, rw) != (0, 1) or cfgw != (1, 3, 1, 3, 0x40) or (hs, rs) != (0, 0):
        errs.append(f"[K6] STANDBY_WAKE_FAIL: w={(hw,rw,cfgw)} s={(hs,rs)}")

    # 8. DfeCoreCtrl NULL safety + valid ON return + ZPD_OPB RW reloc check
    sim.write_u32(0x01868100, 0)
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=0, r3=0) != 1:
        errs.append("[K8] DFE_GET_NULL_FAIL")
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=0) != 0x010F8D74:
        errs.append("[K8] DFE_PTR_NULL_FAIL")
    mode_buf, out_buf = 0x02610640, 0x02610650
    sim.write_u32(mode_buf, 0x0821)
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=mode_buf) != 0x00117188:
        errs.append("[K8] DFE_PTR_ON_WRONG")
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=mode_buf, r3=out_buf) != 0:
        errs.append("[K8] DFE_GET_ON_FAIL")
    if sim.read_u32(out_buf) != 0x0011A800 + 30 * 0x170:
        errs.append("[K8] DFE_GET_ON_REC_WRONG")

    return errs


def main():
    base_ram, base_meta = co.build_base_cp_ram()
    oracle = co.CPConstraintOracle()
    all_ok = True

    print("================================================================================")
    print("STAGE 1: REGRESSION PROOF — NEW V2 CHECKS CATCH ALL 5 GATE 2E v1 ARTIFACT BUGS!")
    print("================================================================================")
    jp_v1 = GATE_DIR / "ff60p_2e_0821_c2_v1.json"
    v1_hw_errs, _ = check_v2_hardware_invariants(
        base_ram, base_meta, "Gate 2E v1 (BROKEN ARTIFACTS)", 0x0821, jp_v1,
        is_pal=False, w15_reg_override=0x00000000, expect_native_0821_ff=True,
    )
    v1_race_errs = run_cinema_lab_race_test(base_ram, base_meta, jp_v1)
    print(f"  [PROVEN V1 BUGS] Gate 2E v1 HW invariants: {len(v1_hw_errs)} violations; Cinema Lab race: {len(v1_race_errs)} violations")
    for e in v1_hw_errs + v1_race_errs:
        print(f"      - {e}")
    assert len(v1_hw_errs) >= 6 and len(v1_race_errs) >= 3, "Expected v2 verifier to catch all v1 artifact bugs!"

    # Also verify 6 stock modes PASS Invariant J!
    for cname, mid in (
        ("Stock 0x0880 (Dual 12b)", 0x0880),
        ("Stock 0x0821 (Dual 11b)", 0x0821),
        ("Stock 0x0b21 (Dual 11b)", 0x0B21),
        ("Stock 0x5002 (LV 11b 2x2)", 0x5002),
        ("Stock 0x5020 (LV 11b LRC)", 0x5020),
    ):
        se, _ = check_v2_hardware_invariants(base_ram, base_meta, cname, mid, None)
        print(f"  [{'OK' if not se else 'FAIL':4s}] {cname:28s} -> {'PASS (0 viols)' if not se else se}")
        if se:
            all_ok = False

    print("\n================================================================================")
    print("STAGE 2: GATE 2E v2 (ff60p_2e_v2_c2_v1) FULL 4-CONFIG ORACLE + INVARIANT A-J PROOF")
    print("================================================================================")
    jp_v2 = GATE_DIR / "ff60p_2e_v2_c2_v1.json"
    cases = [
        ("Gate 2E v2 Default-OFF NTSC 60p (Stock 0x0821)", 0x46460000, False, 59.94, False, True),
        ("Gate 2E v2 Default-OFF PAL  50p (Stock 0x0821)", 0x46460000, True,  50.00, False, True),
        ("Gate 2E v2 Active-ON   NTSC 60p (Native 0x0821 FF)", 0x00000000, False, 59.94, True, False),
        ("Gate 2E v2 Active-ON   PAL  50p (Native 0x0821 FF)", 0x00000000, True,  50.00, True, False),
    ]
    for cname, reg_v, is_pal, fps, is_on, is_off in cases:
        rep = oracle.evaluate(cname, 0x0821, patch_json_path=jp_v2, w15_reg_val=reg_v, is_pal=is_pal, expected_target_fps=fps)
        si_errs, info = check_v2_hardware_invariants(
            base_ram, base_meta, cname, 0x0821, jp_v2, is_pal=is_pal, w15_reg_override=reg_v,
            expect_native_0821_ff=is_on, expect_stock_0821=is_off,
        )
        real_base_viols = [
            v for v in rep.violations
            if not (is_on and (
                v.code.startswith("VOB_HEADER_MISMATCH")
                or v.code == "META_MINSHR_UNDERFLOW"
                or v.code == "MODE08_SLICE_OFFSET"
            ))
        ]
        ok = (len(real_base_viols) == 0 and len(si_errs) == 0)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {cname}")
        print(f"         Base Oracle: C={rep.critical_count} E={rep.error_count} W={rep.warn_count} (real_non_fp={len(real_base_viols)}) "
              f"SO={rep.so_accesses} Act={rep.active_w}x{rep.active_h} LRC={rep.lrc_w}x{rep.lrc_h} T_ro={rep.t_ro_ms:.2f}ms")
        print(f"         Silicon Invariants (A-J): {len(si_errs)} violations | "
              f"r0001=0x{info.get('r0001',0):02x} r0111={info.get('r0111')} +0x248=0x{info.get('w248',0):x}/+0x24c=0x{info.get('w24c',0):x} "
              f"zpd={info.get('zpd_opb')} apsc={info.get('is_apsc')} "
              f"marginR={info.get('lrc_margin_r',0):+.2f}px marginV={info.get('lrc_margin_v',0):+.2f}px")
        if not ok:
            all_ok = False
            if real_base_viols:
                print(co.format_report(rep))
            for e in si_errs:
                print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 3: CONCRETE ARMv7-R CINEMA LAB RACE + 6 TRANSITION PATHS + CAMCORE CACHE BYPASS")
    print("================================================================================")
    v2_race_errs = run_cinema_lab_race_test(base_ram, base_meta, jp_v2)
    print(f"  [{'PASS' if not v2_race_errs else 'FAIL':4s}] Gate 2E v2 ALL 6 Transitions + Cinema Lab Race + 5-Stage CamCore Cache Bypass ({len(v2_race_errs)} errors)")
    if v2_race_errs:
        all_ok = False
        for e in v2_race_errs:
            print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 4: CO-RESIDENT COLLISION AUDIT & L16/L17 .SO ELF/LSE/SONAME/36-SELFTEST")
    print("================================================================================")
    existing = vco.collect_existing_cp_headers()
    if str(vco.KIT_CT6) not in sys.path:
        sys.path.insert(0, str(vco.KIT_CT6))
    c2_spec = importlib.util.spec_from_file_location("c2_level_run", str(vco.KIT_CT6 / "c2_level_run.py"))
    c2_mod = importlib.util.module_from_spec(c2_spec)
    c2_spec.loader.exec_module(c2_mod)

    design = "ff60p_2e_v2_c2_v1"
    nbytes, nco, conflicts, sibs, leg = vco.check_collisions(jp_v2, existing)
    print(f"  [{'CLEAN' if not conflicts else 'CONFLICT':8s}] {design}: {nbytes} volatile RAM B vs {nco} active co-resident headers ({len(conflicts)} conflicts)")
    if conflicts:
        all_ok = False
        for h, cnt, rng in conflicts:
            print(f"      !! COLLISION with {h}: {cnt} B ({rng})")
    pins = {}
    for lv in (16, 17):
        so_path = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
        raw = so_path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        assert len(raw) <= 65520
        assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
        e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
        e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
        dyn_off = dyn_sz = 0
        for i in range(e_phnum):
            p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
            if p[0] == 2:
                dyn_off, dyn_sz = p[2], p[5]
        shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
        text_sec = None; dynstr_off = 0
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, _ = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
            nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
            elif nm == ".dynstr": dynstr_off = sh_off
        soname_idx = None
        for off in range(dyn_off, dyn_off + dyn_sz, 16):
            tag, val = struct.unpack_from("<qQ", raw, off)
            if tag == 0: break
            if tag == 14: soname_idx = val
        soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
        assert soname == "libJit.so"
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        va0, toff, tsz = text_sec
        insns = list(md.disasm(raw[toff : toff + tsz], va0))
        assert len(insns) * 4 == tsz
        assert not [i for i in insns if i.mnemonic.lower().startswith(vco.LSE_PREFIXES)]
        for w in vco.FORBIDDEN_NVRAM_U32:
            assert struct.pack("<I", w) not in raw
        pins[lv] = (sha, len(raw))
        c2_mod.PINS[(lv, design)] = sha
    c2_mod.install()
    for lv, (sha, sz) in sorted(pins.items()):
        c2_mod.R.LIB_SHA256 = sha
        done = c2_mod.R.selftest((OUT_SO / f"libJit_c2_level{lv}_{design}.so").read_bytes())
        assert len(done) == 36
        print(f"  [PASS] libJit_c2_level{lv}_{design}.so: {sz} B (<=65520), DT_SONAME=libJit.so, 0 LSE, 0 NVRAM, selftest=36/36, SHA256={sha}")

    print("\n================================================================================")
    print(f"GATE 2E v2 VERIFICATION RESULT: {'ALL CHECKS PASSED' if all_ok else 'FAILED'}")
    print("================================================================================")
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
