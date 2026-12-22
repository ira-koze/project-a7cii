"""Strengthened ARMv7-R Concrete Oracle Verification for Gate 2D-Fixed.

Runs ALL 6 stages of wave19_cp_oracle/cp_oracle.py PLUS 6 newly proven hardware silicon
invariants that caught the exact root causes of the CT6 070914Z immediate halt:
  A. IMX710 Image+ZAF V-ROI SPI law (r0005 & 1, 2*r0008_09 == actA + vob2 + post, r0006_07 % 4 == 3)
  B. IIF_CAM_A -> IIF_CAM_B -> CamHead_A -> CamArc/Cas/Nrv vertical conservation laws (29/29 stock law)
  C. Concrete execution of ExlWrapper::writeIifPreSgcTable(ZAF), writeIifZpdSgcTable(ZAF),
     writeZpdPreSgcTable(ZAF), writeStrTable, writeCamArcSgcTable, writeCamDcvSgcTable, writeCamSigSgcTable
     + ZAF NORM/ALT vtot & r0111=1 framing match vs head
  D. CamLrc right-edge & bottom-edge input buffer tap margins + head_L H-OB padding hygiene
  E. row_bundle win1[9] vs r0111 and ro_tbl[16] (FdBlmMinSHR_ZAF) bounds
  F. Safe default-OFF at USB exit (0x00117000 == 0x46460000 -> stock 0x0821), Cinema Lab toggle-ON
     (0x00117000 = 0x00000000 -> Dual-Core 0x0820), and defensive NULL r2 guard at 0x00873fb0/0x00874094
  G. Full volatile-RAM integrity, 50-header co-resident collision audit, L16/L17 .so ELF/LSE/SONAME/selftest
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import struct
import sys
from pathlib import Path

import capstone as C

FIX_DIR = Path(__file__).resolve().parent
W19_DIR = FIX_DIR.parent
OUT_SO  = FIX_DIR / "out_so"
for p in (W19_DIR, FIX_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import cp_oracle as co
import verify_cp_oracle as vco


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def make_sim(base_ram: bytearray, base_meta: dict, patch_json: Path | None, is_pal: bool,
             w15_reg_override: int | None) -> tuple[co.ARMv7ROracleSim, dict]:
    ram = bytearray(base_ram)
    if patch_json is not None:
        j = json.loads(patch_json.read_text(encoding="utf8"))
        for s in j["sites"]:
            va = int(s["ram_address"], 16)
            nb = bytes.fromhex(s["new"])
            ram[va - co.CP_BASE : va - co.CP_BASE + 4] = nb
    if is_pal:
        ram[(base_meta["ctrl_va"] + 0x667) - co.CP_BASE] = 1
        ram[(base_meta["drv_param_va"] + 0x0C) - co.CP_BASE] = 1
    if w15_reg_override is not None:
        struct.pack_into("<I", ram, 0x00117000 - co.CP_BASE, w15_reg_override)
    sim = co.ARMv7ROracleSim(ram)
    return sim, base_meta


def check_new_silicon_invariants(
    base_ram: bytearray, base_meta: dict,
    name: str, mode_id: int, patch_json: Path | None, is_pal: bool = False,
    w15_reg_override: int | None = None, expect_default_off: bool = False,
) -> list[str]:
    errs: list[str] = []

    # Check F (Default-OFF + Toggle + NULL r2) using unmodified patch bytes
    if patch_json is not None and expect_default_off:
        sim_def, meta_def = make_sim(base_ram, base_meta, patch_json, is_pal, w15_reg_override=None)
        reg_def = sim_def.read_u32(0x00117000)
        if reg_def != 0x46460000:
            errs.append(f"[F] DEFAULT_OFF_MISSING: 0x00117000=0x{reg_def:08x}, expected 0x46460000")
        try:
            # Stub IMX710 singleton getter 0x00989d4a -> ctrl_va and mode-exists helper 0x00989e8a -> real DrvParam_find!
            def _stub_get_imx(s):
                s.regs[0] = meta_def["ctrl_va"]
                s.regs[15] = s.regs[14] & ~1
            def _stub_has_mode(s):
                mid_chk = s.regs[1]
                saved = list(s.regs)
                saved_flags = (s.n, s.z, s.c, s.v)
                idx_chk = s.call(0x0098DF72, r0=meta_def["drv_param_va"], r1=mid_chk)
                s.regs[:] = saved
                s.n, s.z, s.c, s.v = saved_flags
                s.regs[0] = 1 if (0 <= idx_chk <= 30) else 0
                s.regs[15] = s.regs[14] & ~1
            sim_def.stubs[0x00989D4A] = _stub_get_imx
            sim_def.stubs[0x00989E8A] = _stub_has_mode
            # SelectSensorMode_4K60p_50p(is_apsc=1, size_class=3, special=0, flag=0) -> MUST stay stock 0x0821!
            r_mode_off = sim_def.call(0x00B29AB0, r0=1, r1=3, r2=0, r3=0)
            if r_mode_off != 0x0821:
                errs.append(f"[F] DEFAULT_OFF_SEL_MISMATCH: SelectSensorMode_4K60 returned 0x{r_mode_off:x} instead of stock 0x0821")
            r_idx_off = sim_def.call(0x0098DF72, r0=meta_def["drv_param_va"], r1=0x0820)
            if r_idx_off == 30:
                errs.append(f"[F] DEFAULT_OFF_FIND_LEAK: DrvParam_find(0x0820) returned 30 while OFF!")
            # Simulate Cinema Lab toggle ON: write 0x00000000 to 0x00117000
            sim_def.write_u32(0x00117000, 0x00000000)
            r_mode_on = sim_def.call(0x00B29AB0, r0=1, r1=3, r2=0, r3=0)
            if r_mode_on != 0x0820:
                errs.append(f"[F] TOGGLE_ON_SEL_FAIL: SelectSensorMode_4K60 returned 0x{r_mode_on:x} instead of 0x0820")
            r_idx_on = sim_def.call(0x0098DF72, r0=meta_def["drv_param_va"], r1=0x0820)
            if r_idx_on != 30:
                errs.append(f"[F] TOGGLE_ON_FIND_FAIL: DrvParam_find(0x0820) returned {r_idx_on} instead of 30")
            # Defensive NULL r2 test on DfeCoreCtrl::GetDrvParam (0x00873fb0) & GetDrvParamPtr (0x00874094)
            sim_def.write_u32(0x01868100, 0)
            r_dfe_g = sim_def.call(0x00873FB0, r0=0x01868000, r1=0, r2=0, r3=0)
            if r_dfe_g != 1:
                errs.append(f"[F] DFE_GET_NULL_R2_FAIL: returned {r_dfe_g} (expected 1)")
            r_dfe_p = sim_def.call(0x00874094, r0=0x01868000, r1=0, r2=0)
            if r_dfe_p != 0x010F8D74:
                errs.append(f"[F] DFE_PTR_NULL_R2_FAIL: returned 0x{r_dfe_p:08x} (expected fallback 0x010f8d74)")
        except Exception as exc:
            errs.append(f"[F] DEFAULT_OFF_OR_NULL_EXCEPTION: {type(exc).__name__}: {exc}")

    sim, meta = make_sim(base_ram, base_meta, patch_json, is_pal, w15_reg_override=w15_reg_override)
    orig_dp = meta["drv_param_va"]

    try:
        idx = sim.call(0x0098DF72, r0=orig_dp, r1=mode_id)
        if idx < 0 or idx > 30:
            errs.append(f"[S1] DrvParam_find(0x{mode_id:x}) failed: {idx}")
            return errs

        rec_va = sim.call(0x0098CD86, r0=orig_dp, r1=idx, r2=0)
        sim.call(0x0098C806, r0=0, r1=idx)  # WriteSPI
        r0001 = sim.read_u8(0x011F82D6)
        r0005 = sim.read_u8(0x011F82E6)
        r0006_07 = sim.read_u8(0x011F82EA) | (sim.read_u8(0x011F82EE) << 8)
        r0008_09 = sim.read_u8(0x011F82F2) | (sim.read_u8(0x011F82F6) << 8)
        r0111 = sim.read_u8(0x011F845E)

        win0 = [sim.read_u16(rec_va + 0x4C + 2 * i) for i in range(19)]
        win1 = [sim.read_u16(rec_va + 0x72 + 2 * i) for i in range(19)]
        ro16 = sim.read_u16(rec_va + 0x148)
        hv_va = sim.call(0x0098CDBE, r0=orig_dp, r1=idx, r2=0)
        vmax = sim.read_u32(hv_va + 4)

        route_buf = 0x02610000
        sim.call(0x00273A3C, r0=mode_id, r1=0, r2=route_buf)
        is_dual = sim.read_u8(route_buf)

        req = 0x02610100
        sim.write_u32(req + 0, mode_id)
        sim.write_u32(req + 4, 0)
        sim.write_u32(req + 12, 0)
        heads: list[tuple[str, int]] = []
        if is_dual:
            for lbl, sd in (("L", 0x0E), ("R", 0x1A)):
                sim.write_u32(req + 8, sd)
                hva = sim.call(0x002731F8, r0=req)
                if hva == 0:
                    errs.append(f"[S3] CamCore_Head(0x{mode_id:x}, {lbl}) returned 0")
                else:
                    heads.append((lbl, hva))
        else:
            for sd in (3, 0):
                sim.write_u32(req + 8, sd)
                hva = sim.call(0x002731F8, r0=req)
                if hva != 0:
                    heads.append(("S", hva))
                    break
            if not heads:
                errs.append(f"[S3] CamCore_Head(0x{mode_id:x}, S) returned 0")

        if not heads:
            return errs

        h0 = heads[0][1]
        vtot_ref = sim.read_u32(h0 + 0x2A0)
        w318_ref = sim.read_u32(h0 + 0x318)
        _, w31clo_ref = upk(sim.read_u32(h0 + 0x31C))
        actA_ref = w31clo_ref - w318_ref + 1
        post_ref = vtot_ref - w31clo_ref
        vob2_ref = win0[11]

        # Invariant A: IMX710 Image V-ROI SPI Law
        if r0001 == 0x08 and actA_ref != 2344:
            if (r0005 & 1) == 0:
                errs.append(f"[A] IMX710_IMAGE_VROI_DISABLED: MODE_SEL=0x08 expects actA={actA_ref} != 2344, but r0005=0x{r0005:02x} (bit0=0 -> sensor streams full 2344 lines!)")
            else:
                exp_2r08 = actA_ref + vob2_ref + post_ref
                if 2 * r0008_09 != exp_2r08:
                    errs.append(f"[A] IMX710_VROI_LEN_MISMATCH: 2*r0008_09={2*r0008_09} != actA({actA_ref})+vob2({vob2_ref})+post({post_ref})={exp_2r08}")
                if (r0006_07 & 3) != 3:
                    errs.append(f"[A] IMX710_VROI_START_PHASE: r0006_07={r0006_07} (%4={r0006_07&3}, expected 3)")
        elif (r0005 & 1) != 0:
            exp_2r08 = actA_ref + vob2_ref + post_ref
            if 2 * r0008_09 != exp_2r08:
                errs.append(f"[A] IMX710_VROI_LEN_MISMATCH: 2*r0008_09={2*r0008_09} != {exp_2r08}")

        # Invariant B & D on EVERY head
        for lbl, hva in heads:
            h_in, _ = upk(sim.read_u32(hva + 0x004))
            v_ob, _ = upk(sim.read_u32(hva + 0x008))
            h_mid, _ = upk(sim.read_u32(hva + 0x00C))
            w310 = sim.read_u32(hva + 0x310)
            _, w314lo = upk(sim.read_u32(hva + 0x314))
            w318 = sim.read_u32(hva + 0x318)
            _, w31clo = upk(sim.read_u32(hva + 0x31C))
            vobA = w314lo - w310 + 1
            actA = w31clo - w318 + 1
            totA = w31clo - w310 + 1
            _, w384lo = upk(sim.read_u32(hva + 0x384))
            w390 = sim.read_u32(hva + 0x390) & 0xFFFF
            w408lo = sim.read_u32(hva + 0x408) & 0xFFFF
            w498 = sim.read_u32(hva + 0x498)
            w49c = sim.read_u32(hva + 0x49C)
            _, w4c0lo = upk(sim.read_u32(hva + 0x4C0))
            _, w590lo = upk(sim.read_u32(hva + 0x590))
            w698 = sim.read_u32(hva + 0x698)

            if totA != h_in or (w384lo + 1) != totA:
                errs.append(f"[B] IIF_CAM_A_B_TOTAL_STARVATION_{lbl}: totA={totA}, h_in={h_in}, +0x384lo+1={w384lo+1}")
            if vobA != v_ob or w390 != v_ob or w408lo != v_ob or (2 * w498) != v_ob:
                errs.append(f"[B] VOB_PIPELINE_MISMATCH_{lbl}: vobA={vobA}, v_ob={v_ob}, +0x390={w390}, +0x408lo={w408lo}, 2*(+0x498)={2*w498}")
            if actA != h_mid or (w4c0lo != 0 and w4c0lo != actA):
                errs.append(f"[B] ACTIVE_LINE_STARVATION_{lbl}: actA={actA}, h_mid={h_mid}, +0x4c0lo={w4c0lo}")
            if w49c != h_in // 2:
                errs.append(f"[B] STAT_HALF_HIN_MISMATCH_{lbl}: +0x49c={w49c} != h_in//2={h_in//2}")
            if w4c0lo != 0:
                if w590lo != h_mid // 4:
                    errs.append(f"[B] CAMCAS_590_MISMATCH_{lbl}: +0x590lo={w590lo} != h_mid//4={h_mid//4}")
                if w698 != ((h_mid // 2 + 7) & ~7):
                    errs.append(f"[B] CAMNRV_698_ALIGN_{lbl}: +0x698={w698} != {(h_mid//2+7)&~7}")

                # Execute additional ExlWrapper writers skipped by base cp_oracle
                desc_va = 0x02610200
                sim.write_u32(desc_va + 0, 0)
                sim.write_u32(desc_va + 4, hva)
                for fn_va in (0x0026A548, 0x0026A6AC, 0x0026A73C, 0x00787A2A):
                    sim.call(fn_va, r0=desc_va, r1=0x90020000)

                w_lrc_in, h_lrc_in = upk(sim.read_u32(hva + 0x77C))
                w_lrc_out, h_lrc_out = upk(sim.read_u32(hva + 0x780))
                hs, vs = upk(sim.read_u32(hva + 0x784))
                ph_h = sim.read_u32(hva + 0x788)
                ph_v = sim.read_u32(hva + 0x78C)
                if lbl == "R":
                    max_in_r = (ph_h + (w_lrc_out - 1) * hs) / 4096.0
                    if max_in_r > w_lrc_in - 1.0:
                        errs.append(f"[D] LRC_RIGHT_OVERRUN_R: max_in_r={max_in_r:.2f} > w_lrc_in={w_lrc_in} (margin={w_lrc_in - max_in_r:+.2f}px)")
                max_in_v = (ph_v + (h_lrc_out - 1) * vs) / 4096.0
                if max_in_v > h_lrc_in - 1.0:
                    errs.append(f"[D] LRC_BOTTOM_OVERRUN_{lbl}: max_in_v={max_in_v:.2f} > h_lrc_in={h_lrc_in} (margin={h_lrc_in - max_in_v:+.2f}px)")
                if lbl == "L":
                    hi_1c, _ = upk(sim.read_u32(hva + 0x01C))
                    w_40 = sim.read_u32(hva + 0x040)
                    if hi_1c != 0 or w_40 != 0:
                        errs.append(f"[D] HEAD_L_HOB_PAD_NONZERO: +0x01c=0x{sim.read_u32(hva+0x01c):08x}, +0x040=0x{w_40:08x}")

        # Invariant C: Concrete Execution & Framing Verification of CamCore_ZAF (NORM & ALT)
        zaf_req = 0x02610300
        sim.write_u32(zaf_req + 0, mode_id)
        sim.write_u32(zaf_req + 4, 0)
        sim.write_u32(zaf_req + 8, 0)
        h290 = sim.read_u32(h0 + 0x290)
        h2b4 = sim.read_u32(h0 + 0x2B4)
        h_flags = [sim.read_u32(h0 + off) for off in (0x260, 0x264, 0x26C, 0x270)]
        zaf_h = win1[13]
        for is_alt, ztag in ((0, "NORM"), (1, "ALT")):
            sim.write_bytes_raw(zaf_req + 10, bytes([is_alt]))
            zva = sim.call(0x002736B8, r0=zaf_req)
            if zva == 0:
                errs.append(f"[C] ZAF_{ztag}_NULL: CamCore_ZAF(0x{mode_id:x}, alt={is_alt}) returned 0")
                continue
            zdesc = 0x02610400
            sim.write_u32(zdesc + 0, 3)  # desc[0]==3 -> ZAF path!
            sim.write_u32(zdesc + 4, 0)
            sim.write_u32(zdesc + 8, zva)
            mmio_base = 0x90040000 if is_alt == 0 else 0x90050000
            mmio_rel = mmio_base - co.MMIO_BASE
            sim.mmio_writes.clear()
            sim.call(0x0026A448, r0=zdesc, r1=mmio_base, r2=mmio_base + 0x8000)  # writeIifPreSgcTable(ZAF)
            sim.call(0x0026A5B4, r0=zdesc, r1=mmio_base)  # writeIifZpdSgcTable(ZAF)
            sim.call(0x0026A838, r0=zdesc, r1=mmio_base)  # writeZpdPreSgcTable(ZAF)
            mmio = dict(sim.mmio_writes)
            z_vtot = mmio.get(mmio_rel + 0x1434, -1)
            z_a4   = mmio.get(mmio_rel + 0x1424, -1)
            z_c8   = mmio.get(mmio_rel + 0x1454, -1)
            z_flags = [sim.read_u32(zva + off) for off in (0x074, 0x078, 0x080, 0x084)]
            if is_alt == 0:
                if z_vtot != vtot_ref:
                    errs.append(f"[C] ZAF_NORM_VTOT_MISMATCH: MMIO+0x1434={z_vtot} (0x{z_vtot:x}) != head+0x2a0={vtot_ref} (0x{vtot_ref:x})")
                if z_a4 != h290:
                    errs.append(f"[C] ZAF_NORM_END_MISMATCH: MMIO+0x1424={z_a4} != head+0x290={h290}")
                if z_c8 != h2b4:
                    errs.append(f"[C] ZAF_NORM_WIN_MISMATCH: MMIO+0x1454=0x{z_c8:08x} != head+0x2b4=0x{h2b4:08x}")
            else:
                exp_alt_vtot = vtot_ref + zaf_h - (27 if r0111 == 1 else 25)
                if z_vtot != exp_alt_vtot:
                    errs.append(f"[C] ZAF_ALT_VTOT_MISMATCH: MMIO+0x1434={z_vtot} != expected {exp_alt_vtot}")
            if z_flags != h_flags:
                errs.append(f"[C] ZAF_{ztag}_FLAGS_MISMATCH: zaf={[hex(x) for x in z_flags]} != head={[hex(x) for x in h_flags]}")

        # Invariant E: row_bundle Hygiene
        exp_win1_9 = 22 if r0111 == 1 else 20
        if win1[9] != exp_win1_9:
            errs.append(f"[E] WIN1_VOB_OFF_MISMATCH: win1[9]={win1[9]} != expected {exp_win1_9} for r0111={r0111}")
        tbl_b_va = sim.call(0x0098CDE4, r0=orig_dp, r1=idx, r2=0)
        vmax_mult = max(1, sim.read_u8(tbl_b_va + 8))
        vmax_eff = vmax * vmax_mult
        if ro16 >= (vmax_eff // 2):
            errs.append(f"[E] RO_TBL16_FDBLM_TOO_LARGE: ro_tbl[16]={ro16} >= VMAX_eff/2 ({vmax_eff//2})")
        if sim.assert_logs:
            errs.append(f"[LOG] FIRMWARE_ASSERT_LOGS: {sim.assert_logs}")
    except Exception as exc:
        errs.append(f"[CPU] EXCEPTION: {type(exc).__name__}: {exc}")
    return errs


def main():
    base_ram, base_meta = co.build_base_cp_ram()
    oracle = co.CPConstraintOracle()
    all_ok = True

    print("================================================================================")
    print("STAGE 1: NEW SILICON INVARIANTS CALIBRATION (5 STOCK MODES + HALTING OLD GATE 2D)")
    print("================================================================================")
    calib = [
        ("Stock 0x0880 (Dual 12b 1x1)", 0x0880, None, False, None, False, True),
        ("Stock 0x0821 (Dual 11b 1x1)", 0x0821, None, False, None, False, True),
        ("Stock 0x0b20 (Single 12b 3x3)", 0x0B20, None, False, None, False, True),
        ("Stock 0x5002 (LV 11b 2x2 NO-ROI)", 0x5002, None, False, None, False, True),
        ("Stock 0x5004 (LV 11b 2x2 r0005=0x05)", 0x5004, None, False, None, False, True),
        ("OLD HALTING ff60p_2d_proven_c2_v1", 0x0820, W19_DIR / "ff60p_2d_proven_c2_v1.json", False, 0x00000000, False, False),
    ]
    for cname, mid, jp, pal, reg, def_off, exp_pass in calib:
        errs = check_new_silicon_invariants(base_ram, base_meta, cname, mid, jp, is_pal=pal, w15_reg_override=reg, expect_default_off=def_off)
        passed = (len(errs) == 0)
        ok = (passed == exp_pass)
        print(f"  [{'OK' if ok else 'UNEXPECTED':10s}] {cname:40s} -> {'PASS' if passed else f'FAIL ({len(errs)} violations)'}")
        if not ok:
            all_ok = False
        if not passed:
            for e in errs:
                print(f"      - {e}")

    print("\n================================================================================")
    print("STAGE 2: GATE 2D-FIXED FULL 6-STAGE BASE ORACLE + ALL 6 NEW SILICON INVARIANTS")
    print("================================================================================")
    fixed_cases = [
        ("Gate 2D-Fixed Primary (NTSC 60p): ff60p_2d_fixed_c2_v1", FIX_DIR / "ff60p_2d_fixed_c2_v1.json", False, 59.94),
        ("Gate 2D-Fixed Primary (PAL 50p):  ff60p_2d_fixed_c2_v1", FIX_DIR / "ff60p_2d_fixed_c2_v1.json", True,  50.00),
        ("Gate 2D-Fixed 4336 A/B (NTSC 60p): ff60p_2d_fixed_4336_c2_v1", FIX_DIR / "ff60p_2d_fixed_4336_c2_v1.json", False, 59.94),
        ("Gate 2D-Fixed 4336 A/B (PAL 50p):  ff60p_2d_fixed_4336_c2_v1", FIX_DIR / "ff60p_2d_fixed_4336_c2_v1.json", True,  50.00),
    ]
    for cname, jp, is_pal, fps in fixed_cases:
        rep = oracle.evaluate(cname, 0x0820, patch_json_path=jp, w15_reg_val=0x00000000, is_pal=is_pal, expected_target_fps=fps)
        new_errs = check_new_silicon_invariants(base_ram, base_meta, cname, 0x0820, jp, is_pal=is_pal, w15_reg_override=0x00000000, expect_default_off=True)
        # Note: base cp_oracle emits an informational WARN MODE08_SLICE_OFFSET for intentional 8px centered inset [28..3515]
        # (which provides symmetric 12px L/R margin and fixes the -5.02px R LRC overrun); ZERO non-slice warnings allowed!
        unexpected_warns = [v for v in rep.violations if v.severity == "WARN" and v.code != "MODE08_SLICE_OFFSET"]
        ok = rep.passed and len(unexpected_warns) == 0 and len(new_errs) == 0
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {cname}")
        print(f"         Base 6-Stage Oracle: C={rep.critical_count} E={rep.error_count} W={rep.warn_count} (non-slice W={len(unexpected_warns)}) "
              f"SO={rep.so_accesses} Act={rep.active_w}x{rep.active_h} LRC={rep.lrc_w}x{rep.lrc_h} T_ro={rep.t_ro_ms:.2f}ms")
        print(f"         New 6 Silicon Invariants + Default-OFF/Toggle/NULL-r2: {len(new_errs)} violations")
        if not ok:
            all_ok = False
            if not rep.passed or unexpected_warns:
                print(co.format_report(rep))
            for e in new_errs:
                print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 3: CO-RESIDENT HEADER COLLISION AUDIT & L16/L17 .SO ELF/SELFTEST AUDIT")
    print("================================================================================")
    existing = vco.collect_existing_cp_headers()
    if str(vco.KIT_CT6) not in sys.path:
        sys.path.insert(0, str(vco.KIT_CT6))
    c2_spec = importlib.util.spec_from_file_location("c2_level_run", str(vco.KIT_CT6 / "c2_level_run.py"))
    c2_mod = importlib.util.module_from_spec(c2_spec)
    c2_spec.loader.exec_module(c2_mod)

    for design in ("ff60p_2d_fixed_c2_v1", "ff60p_2d_fixed_4336_c2_v1"):
        jp = FIX_DIR / f"{design}.json"
        nbytes, nco, conflicts, sibs, leg = vco.check_collisions(jp, existing)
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
    print(f"GATE 2D-FIXED VERIFICATION RESULT: {'ALL CHECKS PASSED' if all_ok else 'FAILED'}")
    print("================================================================================")
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
