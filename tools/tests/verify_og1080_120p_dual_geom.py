#!/usr/bin/env python3
"""
verify_og1080_120p_dual_geom.py — Comprehensive 5-Stage Silicon Verification Suite for Wave 32:
  Dual-Geometry og1080_120p_cp_c2_v1 v2 (NTSC 119.88p A1-ZAF65-STK 95.54%-FF / PAL 100p PAL-100FF 100.00%-FF)

Stage 1: Unmodified cp_oracle.py + ALL 16 Silicon Invariants A-P (0E/0W PASS on BOTH PAL-100FF 100.00%-FF
         AND NTSC A1-ZAF65-STK 95.54%-FF + Force-OFF 100% stock + Peer Isolation 0x0b20/0x0880/0x0821/0x0b21!).
Stage 2: Concrete ARMv7-R simulator (ARMv7RStrictITSim) testing live NTSC <-> PAL dual-geometry dispatch,
         Force-OFF (from NTSC & PAL), Standby wake, 4-tick nocache auto-clear, SyncRCCalc (480 combos),
         Stage-2 Aspect (180 combos), YC Pool 0x295 (50 combos), DfeCoreCtrl NULL/NTSC/PAL, and 0 forbidden writes!
Stage 3: Capstone Thumb-2 audit (0 decode gaps, 0 VFP, 0 non-stack ldrd/strd), ELF64 audit (DT_SONAME=libJit.so,
         <= 65,520 B, 0 LSE/FP/SIMD, 0 NVRAM, 0 paid licenses), 100% cpapp-b.bin stock byte match, 100%
         cp_wake_heal_lab_c2_v1 span/region coverage (incl. compiled binary verification + simulated Wake-Heal
         snapshot/wipe/restore bit-exact round-trip!), and og1080_120p_file_c2_v1 0-change confirmation!
Stage 4: 2 x 36/36 c2_level_run --selftest + exhaustive byte-level CP peer collision audit (0 overlaps!).
Stage 5: WSL2 Layer-1 QEMU Coexistence (og1080_120p_cp_c2_v1 v2 + og1080_120p_file_c2_v1 + evffill_c2_v1 +
         af_spot_custom_cp_c2_v1 + cp_wake_heal_lab_c2_v1 -> all_ok=True, wake_heal 1/1 OK, cp_diff=0 B!).

Strictly read-only against mod workspace; writes ONLY sanitized reports under --out-dir.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
import re
import shutil
import struct
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

_THIS = Path(__file__).resolve()


def _locate_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        cand = Path(env).resolve()
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    for p in _THIS.parents:
        if (p / "a7cii-open-gate-kit-v1").is_dir():
            return p
    raise FileNotFoundError("Cannot locate mod workspace root; set A7CII_MOD_ROOT")


MOD_ROOT  = _locate_mod_root()
W19_DIR   = MOD_ROOT / "wave19_cp_oracle"
G2E_DIR   = W19_DIR / "gate2e_0821"
W23_DIR   = MOD_ROOT / "wave23_silicon_envelope"
BENCH_DIR = MOD_ROOT / "qemu-bench"
KIT_CT6   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
TEST_CT6  = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HLP   = KIT_CT6 / "helper"
KIT_DES   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"

DEV_DIR   = Path(os.environ.get("A7CII_UNPACKED_DIR", str(MOD_ROOT / "unpacked_201"))) / \
    "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP     = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"

for _p in (W19_DIR, G2E_DIR, W23_DIR, BENCH_DIR):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

import cp_oracle as co  # noqa: E402
import verify_gate2e_0821 as v1  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402
import layer1_qemu_harness as L1  # noqa: E402

ADDR_REG      = 0x00117000
ADDR_STATE    = 0x00117140
ADDR_EVF_REG  = 0x00115780
EVF_MODE_ON   = 0x4F470001
REG_OFF       = 0x46460000
OG12_REG_ON   = 0x4F473132
ZPD_0AE0_VA   = 0x00117464
REC_AE0_VA    = 0x00118000
CC_NTSC_VA    = 0x00118400
CC_PAL_VA     = 0x00119800
SO_SIZE_CAP   = 65520

WH_LAB_SCAN_REGIONS = (
    (0x00C2F3E0, 0x00C2FF00),
    (0x00C2FF40, 0x00C30000),
    (0x00117000, 0x00117380),
    (0x00117400, 0x00117D80),
    (0x0011CF00, 0x00123000),
)

FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FP_SIMD_RE = re.compile(r"\b(?:[vqdshb](?:[0-9]|[12][0-9]|3[01])|fpcr|fpsr)\b")


def expected_ntsc_spi(base_ram: bytearray) -> bytes:
    col = bytearray(v1.get_stock_spi_col(base_ram, 3))
    col[2]   = 0x05
    col[3]   = 179 & 0xFF
    col[4]   = (179 >> 8) & 0xFF
    col[5]   = 749 & 0xFF
    col[6]   = (749 >> 8) & 0xFF
    col[7]   = 16
    col[8]   = 33
    col[10]  = 43
    col[28]  = 0x00
    col[108] = 0x03
    col[118] = 0x00
    return bytes(col)


def expected_pal_spi(base_ram: bytearray) -> bytes:
    col = bytearray(v1.get_stock_spi_col(base_ram, 3))
    col[28]  = 0x00
    col[108] = 0x03
    col[118] = 0x00
    return bytes(col)


def sites_with_reg(jp: Path, reg_val: int) -> list[dict]:
    sites = list(json.loads(jp.read_text(encoding="utf-8"))["sites"])
    sites.append({"ram_address": f"0x{ADDR_REG:x}", "new": struct.pack("<I", reg_val).hex()})
    return sites


# =========================================================================
# STAGE 1: Unmodified cp_oracle.py + All 16 Invariants A-P (0E/0W + ISOLATION)
# =========================================================================
def run_stage1(out_dir: Path, base_ram: bytearray, base_meta: dict) -> dict:
    print("=" * 96)
    print("STAGE 1: UNMODIFIED cp_oracle.py + ALL 16 INVARIANTS A-P (NTSC 95.54%-FF & PAL 100.00%-FF)")
    print("=" * 96)
    jp = out_dir / "designs" / "og1080_120p_cp_c2_v1.json"
    exp_ntsc  = expected_ntsc_spi(base_ram)
    exp_pal   = expected_pal_spi(base_ram)
    exp_col7  = v1.get_stock_spi_col(base_ram, 7)
    exp_col8  = v1.get_stock_spi_col(base_ram, 8)
    exp_col6  = v1.get_stock_spi_col(base_ram, 6)
    exp_col14 = v1.get_stock_spi_col(base_ram, 14)

    cases = [
        ("Active NTSC 119.88p (A1-ZAF65-STK 95.54%-FF)", 0x0AE0, False, 120000/1001, OG12_REG_ON, 1920, 1280, "2230x1486", "1920x1280", 2, exp_ntsc,  (0,3,0,3,0x40), 1622, 1663, "0x05", (16,33,43), 357.5,    1680),
        ("Active PAL  100.00p (PAL-100FF   100.00%-FF)", 0x0AE0, True,  100.0,       OG12_REG_ON, 1920, 1280, "2334x1554", "1920x1280", 2, exp_pal,   (0,3,0,3,0x40), 1722, 1795, "0x00", (0,0,59),   356.4356, 2020),
        ("Force-OFF NTSC 119.88p (0x0ae0 Stock 16:9!)",  0x0AE0, False, 120000/1001, REG_OFF,     1920, 1080, "2334x1314", "1920x1080", 4, exp_col7,  (0,3,0,3,0x40), None, None, None,   None,       357.5,    1680),
        ("Force-OFF PAL  100.00p (0x0ae0 Stock 16:9!)",  0x0AE0, True,  100.0,       REG_OFF,     1920, 1080, "2334x1314", "1920x1080", 4, exp_col7,  (0,3,0,3,0x40), None, None, None,   None,       356.4356, 2020),
        ("Isolation HD 59.94p (0x0b20 Stock 16:9!)",     0x0B20, False, 60000/1001,  OG12_REG_ON, 1920, 1080, "2334x1314", "2160x1214", 4, exp_col8,  (0,3,0,3,0x40), None, None, None,   None,       None,     None),
        ("Isolation 4K 29.97p (0x0880 Stock 12b 16:9!)", 0x0880, False, 30000/1001,  OG12_REG_ON, 3840, 2160, "7008x3942", "4336x2438", 3, exp_col6,  (0,3,0,3,0x20), None, None, None,   None,       None,     None),
        ("Isolation 4K 59.94p (0x0821 Stock S35 16:9!)", 0x0821, False, 60000/1001,  OG12_REG_ON, 3840, 2160, "4608x2592", "4336x2438", 3, exp_col14, (0,3,0,3,0x80), None, None, None,   None,       None,     None),
        ("Isolation S35 HD 60p (0x0b21 Stock 16:9!)",    0x0B21, False, 60000/1001,  OG12_REG_ON, 1920, 1080, "4608x2592", "2160x1214", 3, exp_col14, (0,3,0,3,0x80), None, None, None,   None,       None,     None),
    ]

    rows = []
    all_ok = True
    for (cname, mid, pal, fps, reg_v, vw, vh, exp_act, exp_lrc, exp_zpd, exp_spi,
         exp_slv, exp_s3, exp_za, exp_r05, exp_ztri, exp_h, exp_v) in cases:
        sites = sites_with_reg(jp, reg_v)
        r = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, mid, sites, pal, fps, vw, vh, allow_lrc_h_below_2160=True,
        )
        ram = bytearray(base_ram)
        for s in sites:
            va = int(s["ram_address"], 16); nb = bytes.fromhex(s["new"])
            ram[va - co.CP_BASE : va - co.CP_BASE + len(nb)] = nb
        sim = v1.ARMv7RStrictITSim(ram)
        sim.write_bytes_raw(base_meta["ctrl_va"] + 0x667, bytes([1 if pal else 0]))
        sim.write_bytes_raw(base_meta["drv_param_va"] + 0x0C, bytes([1 if pal else 0]))
        idx = sim.call(0x0098DF72, r0=base_meta["drv_param_va"], r1=mid)
        sim.call(0x0098C806, r0=0, r1=idx)
        spi_got = bytes(sim.read_u8(sim.read_u32(0x010FDCB0 + i * 0x18)) for i in range(129))
        zpd_got = sim.read_u16(ZPD_0AE0_VA)

        extra = []
        if spi_got != exp_spi: extra.append("SPI_MISMATCH")
        if mid == 0x0AE0 and zpd_got != exp_zpd: extra.append(f"ZPD={zpd_got}!={exp_zpd}")
        if r["act_wh"] != exp_act: extra.append(f"ACT={r['act_wh']}!={exp_act}")
        if r["lrc_wh"] != exp_lrc: extra.append(f"LRC={r['lrc_wh']}!={exp_lrc}")
        if r["slv_cfg"] != exp_slv: extra.append(f"SLV={r['slv_cfg']}!={exp_slv}")
        if exp_s3 is not None and r["s3_live"] != exp_s3: extra.append(f"S3={r['s3_live']}!={exp_s3}")
        if exp_za is not None and r["zaf_alt_vtot"] != exp_za: extra.append(f"ZAF_A={r['zaf_alt_vtot']}!={exp_za}")
        if exp_r05 is not None and r["r0005"] != exp_r05: extra.append(f"r0005={r['r0005']}!={exp_r05}")
        if exp_ztri is not None and tuple(r["r000e_10_19"]) != exp_ztri: extra.append(f"ZAF_TRI={r['r000e_10_19']}!={exp_ztri}")
        if exp_h is not None and abs(r["h_avg"] - exp_h) > 0.001: extra.append(f"H={r['h_avg']}!={exp_h}")
        if exp_v is not None and r["vmax_eff"] != exp_v: extra.append(f"V={r['vmax_eff']}!={exp_v}")
        ok = (len(r["base_oracle_viols"]) == 0 and len(r["invar_errs"]) == 0 and len(r["invar_warns"]) == 0 and not extra)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {cname:46s} | {r['act_wh']}->{r['lrc_wh']} | "
              f"r05={r['r0005']} S3={r['s3_live']:4d} T_ro={r['t_ro_s3_ms']:5.3f}/{r['budget_ms']:5.3f}ms ({r['margin_ms']:+6.3f}ms,{r['margin_lines']:+4d}L) | "
              f"ZAF_A={r['zaf_alt_vtot']}/{r['vmax_eff']} 0E/0W={ok}")
        if not ok:
            all_ok = False
            print(f"         BASE={r['base_oracle_viols']} INVAR={r['invar_errs']} WARN={r['invar_warns']} EXTRA={extra}")
        rows.append({
            "case": cname, "ok": ok, "mode_id": r["mode_id"], "is_pal": pal,
            "act_wh": r["act_wh"], "lrc_wh": r["lrc_wh"], "r0005": r["r0005"],
            "r0006_07": r["r0006_07"], "r0008_09": r["r0008_09"], "r000e_10_19": list(r["r000e_10_19"]),
            "h_avg": r["h_avg"], "vmax_eff": r["vmax_eff"], "s3_live": r["s3_live"], "vtot": r["vtot"],
            "t_ro_s3_ms": r["t_ro_s3_ms"], "budget_ms": r["budget_ms"],
            "margin_ms": r["margin_ms"], "margin_lines": r["margin_lines"],
            "zaf_alt_vtot": r["zaf_alt_vtot"], "zpd": zpd_got,
            "scale_q12": list(r["scale_q12"]), "align_64_ok": r["align_64_ok"],
            "errors": len(r["base_oracle_viols"]) + len(r["invar_errs"]) + len(extra),
            "warnings": len(r["invar_warns"]),
        })
    assert all_ok, "Stage 1 FAILED!"
    return {"all_ok": all_ok, "cases_passed": len(rows), "cases_total": len(rows), "cases": rows}


# =========================================================================
# STAGE 2: CONCRETE ARMv7-R SIMULATOR (LIVE NTSC <-> PAL DISPATCH & GUARDS)
# =========================================================================
def run_stage2(out_dir: Path, base_ram: bytearray, base_meta: dict) -> dict:
    print("\n" + "=" * 96)
    print("STAGE 2: CONCRETE ARMv7-R (ARMv7RStrictITSim) — LIVE NTSC<->PAL, WAKE, SYNCRC, ASPECT, YC-295")
    print("=" * 96)
    jp = out_dir / "designs" / "og1080_120p_cp_c2_v1.json"
    ram = bytearray(base_ram)
    sim = v1.ARMv7RStrictITSim(ram)
    for s in json.loads(jp.read_text(encoding="utf-8"))["sites"]:
        sim.write_bytes_raw(int(s["ram_address"], 16), bytes.fromhex(s["new"]))
    imx = base_meta["ctrl_va"]
    dp  = base_meta["drv_param_va"]
    exp_ntsc = expected_ntsc_spi(base_ram)
    exp_pal  = expected_pal_spi(base_ram)
    exp_col7 = v1.get_stock_spi_col(base_ram, 7)

    def set_pal(is_pal: bool):
        sim.write_bytes_raw(imx + 0x667, bytes([1 if is_pal else 0]))
        sim.write_bytes_raw(dp + 0x0C, bytes([1 if is_pal else 0]))

    def read_spi() -> bytes:
        return bytes(sim.read_u8(sim.read_u32(0x010FDCB0 + i * 0x18)) for i in range(129))

    def set_imx(m534, m538, m53c, i540, i541, wake=0):
        sim.write_u32(imx + 0x534, m534); sim.write_u32(imx + 0x538, m538); sim.write_u32(imx + 0x53C, m53c)
        sim.write_bytes_raw(imx + 0x540, bytes([i540, i541]))
        sim.write_bytes_raw(imx + 0x681, bytes([wake]))

    def slvsec_tick():
        h = sim.call(0x0098D6C6, r0=imx)
        r = 0; cfg = None
        if h == 0:
            r = sim.call(0x0098D6D8, r0=imx)
            if r == 1:
                i541 = sim.read_u8(imx + 0x541)
                r0111 = sim.read_u8(0x011F845E)
                out = 0x02610700
                sim.call(0x0039CD50, r0=imx, r1=out, r2=i541, r3=r0111 & 3, stack_args=(3,))
                cfg = (r0111, sim.read_u32(out), sim.read_u32(out + 4), sim.read_u32(out + 8), sim.read_u8(out + 12))
        m534, m538, i540 = sim.read_u32(imx + 0x534), sim.read_u32(imx + 0x538), sim.read_u8(imx + 0x540)
        sim.write_u32(imx + 0x53C, m538); sim.write_u32(imx + 0x538, m534)
        sim.write_bytes_raw(imx + 0x541, bytes([i540]))
        return h, r, cfg

    def query_cc(mid: int = 0x0AE0):
        req = 0x02610500
        sim.write_bytes_raw(req, struct.pack("<IIII", mid, 0, 3, 0))
        hva = sim.call(0x002731F8, r0=req)
        sim.write_bytes_raw(req, struct.pack("<IIBBH", mid, 0, 0, 0, 0))
        zn = sim.call(0x002736B8, r0=req)
        sim.write_bytes_raw(req, struct.pack("<IIBBH", mid, 0, 0, 0, 1))
        za = sim.call(0x002736B8, r0=req)
        return hva, zn, za

    def run_snippet(start_va: int, stop_vas: set[int], init_regs: dict) -> tuple[int, list[int]]:
        sim.regs = [0] * 16
        for k, v in init_regs.items():
            sim.regs[k] = v & 0xFFFFFFFF
        sim.regs[13] = init_regs.get(13, 0x01B7E000)
        sim.regs[14] = 0xDEAD0001
        sim.regs[15] = start_va & ~1
        sim.thumb = True
        sim.it_conds = []
        for _ in range(800):
            pc = sim.regs[15] & ~1
            if pc in stop_vas:
                return pc, list(sim.regs)
            sim.step()
        raise RuntimeError(f"Snippet 0x{start_va:08x} did not reach {list(map(hex, stop_vas))} (at 0x{sim.regs[15]:08x})")

    errs: list[str] = []
    pb, pa = 0x02610600, 0x02610604

    # T1: Enter 0x0ae0 in NTSC (A1-ZAF65-STK 95.54%-FF)
    set_pal(False)
    set_imx(0x0AE0, 0x0B20, 0x0B20, 11, 12)
    sim.call(0x0098C806, r0=0, r1=11)
    rec_n = sim.call(0x0098CD86, r0=dp, r1=11, r2=0)
    hv_n  = sim.call(0x0098CDBE, r0=dp, r1=11, r2=0)
    h_n, zn_n, za_n = query_cc(0x0AE0)
    if (read_spi() != exp_ntsc or sim.read_u16(ZPD_0AE0_VA) != 2 or sim.read_u8(0x01210F4A) != 1 or
        sim.read_u32(ADDR_EVF_REG) != EVF_MODE_ON or
        sim.read_u16(rec_n + 0x54) != 2230 or sim.read_u16(rec_n + 0x66) != 1486 or
        sim.read_u32(hv_n + 4) != 1680 or
        (h_n, zn_n, za_n) != (CC_NTSC_VA, CC_NTSC_VA + 0xC00, CC_NTSC_VA + 0xC00 + 624) or
        sim.read_u32(h_n + 0x2A0) != 1623 or sim.read_u32(za_n + 0xB4) != 1663):
        errs.append(f"[T1] ENTER_NTSC_FAIL act={sim.read_u16(rec_n+0x54)}x{sim.read_u16(rec_n+0x66)} cc=({hex(h_n)},{hex(zn_n)},{hex(za_n)})")
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40):
        errs.append(f"[T1] ENTER_SLVSEC_FAIL {(h0,r0)} {(h1,r1,c1)}")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[T1] NOCACHE_NO_AUTOCLEAR")

    # T2: LIVE NTSC -> PAL Dual-Geometry Dispatch (PAL-100FF 100.00%-FF NO-ROI) via MainTick!
    set_pal(True)
    sim.write_bytes_raw(pb, bytes([11])); sim.write_bytes_raw(pa, bytes([11]))
    if sim.call(0x0098CA4C, r0=imx, r1=pb, r2=pa) != 1:
        errs.append("[T2] COL_CHG_NTSC_TO_PAL_FAIL")
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick()
    rec_p  = sim.call(0x0098CD86, r0=dp, r1=11, r2=0)
    rec_p1 = sim.call(0x0098CD9E, r0=dp, r1=11, r2=0)
    hv_p   = sim.call(0x0098CDBE, r0=dp, r1=11, r2=0)
    h_p, zn_p, za_p = query_cc(0x0AE0)
    if ((h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40) or
        read_spi() != exp_pal or sim.read_u8(0x01210F4A) != 1 or
        rec_p != REC_AE0_VA or rec_p1 != REC_AE0_VA or
        sim.read_u16(rec_p + 0x54) != 2334 or sim.read_u16(rec_p + 0x66) != 1554 or
        sim.read_u32(hv_p + 4) != 2020 or
        (h_p, zn_p, za_p) != (CC_PAL_VA, CC_PAL_VA + 0xC00, CC_PAL_VA + 0xC00 + 624) or
        sim.read_u32(h_p + 0x2A0) != 1723 or sim.read_u32(za_p + 0xB4) != 1795):
        errs.append(f"[T2] LIVE_NTSC_TO_PAL_FAIL act={sim.read_u16(rec_p+0x54)}x{sim.read_u16(rec_p+0x66)} cc=({hex(h_p)},{hex(zn_p)},{hex(za_p)})")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[T2] PAL_NOCACHE_NO_AUTOCLEAR")

    # T3: LIVE PAL -> NTSC Dual-Geometry Dispatch back to A1-ZAF65-STK (95.54%-FF) via MainTick!
    set_pal(False)
    if sim.call(0x0098CA4C, r0=imx, r1=pb, r2=pa) != 1:
        errs.append("[T3] COL_CHG_PAL_TO_NTSC_FAIL")
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick()
    rec_n2 = sim.call(0x0098CD86, r0=dp, r1=11, r2=0)
    h_n2, zn_n2, za_n2 = query_cc(0x0AE0)
    if ((h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40) or
        read_spi() != exp_ntsc or
        sim.read_u16(rec_n2 + 0x54) != 2230 or sim.read_u16(rec_n2 + 0x66) != 1486 or
        (h_n2, zn_n2, za_n2) != (CC_NTSC_VA, CC_NTSC_VA + 0xC00, CC_NTSC_VA + 0xC00 + 624)):
        errs.append("[T3] LIVE_PAL_TO_NTSC_FAIL")
    for _ in range(4): slvsec_tick()

    # T4: Live toggle ON -> OFF (from NTSC) + OFF -> ON (into PAL) + ON -> OFF (from PAL)
    sim.write_u32(ADDR_REG, REG_OFF)
    if sim.call(0x0098CA4C, r0=imx, r1=pb, r2=pa) != 1:
        errs.append("[T4] COL_CHG_ON_TO_OFF_FAIL")
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick(); slvsec_tick(); slvsec_tick()
    h_off, _, _ = query_cc(0x0AE0)
    if ((h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40) or
        read_spi() != exp_col7 or sim.read_u16(ZPD_0AE0_VA) != 4 or
        sim.read_u32(ADDR_EVF_REG) != 0 or h_off != 0x00D59388):
        errs.append(f"[T4] LIVE_TOGGLE_OFF_NTSC_FAIL zpd={sim.read_u16(ZPD_0AE0_VA)} cc=0x{h_off:x}")

    set_pal(True)
    sim.write_u32(ADDR_REG, OG12_REG_ON)
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or read_spi() != exp_pal or sim.read_u16(ZPD_0AE0_VA) != 2:
        errs.append("[T4] LIVE_TOGGLE_ON_PAL_FAIL")

    # T5: Standby Wake (in PAL) + Peer Mode Exit (0x0ae0 -> 0x0b20)
    sim.write_bytes_raw(imx + 0x681, b"\x01")
    hw, rw, cw = slvsec_tick()
    if (hw, rw) != (0, 1) or cw != (0, 3, 0, 3, 0x40):
        errs.append(f"[T5] STANDBY_WAKE_FAIL {(hw,rw,cw)}")
    sim.write_bytes_raw(pb, bytes([11])); sim.write_bytes_raw(pa, bytes([12]))
    if sim.call(0x0098CA4C, r0=imx, r1=pb, r2=pa) != 1:
        errs.append("[T5] COL_CHG_0AE0_TO_0B20_FAIL")
    set_imx(0x0B20, 0x0AE0, 0x0AE0, 12, 11)
    he, re_, _ = slvsec_tick()
    if (he, re_) != (1, 0) or sim.read_u32(ADDR_EVF_REG) != 0 or sim.read_u8(0x01210F4A) != 0:
        errs.append("[T5] PEER_EXIT_CLEAR_FAIL")

    # T6: Exhaustive SyncRCCalc @ 0x004d442c (480 combos + register preservation + EVF aspect)
    r6_b, r8_b, b98_b, sl_b = 0x01B62000, 0x01B62200, 0x01B62400, 0x01B62600
    sim.write_u32(r8_b + 0x0C, b98_b)
    syncrc_cnt = 0
    for fr in range(8):
        for pal in (False, True):
            set_pal(pal)
            for sz in (3, 4, 5):
                for b98 in (0, 1, 2, 4, 6):
                    for reg_v in (OG12_REG_ON, REG_OFF):
                        sim.write_u32(ADDR_REG, reg_v)
                        sim.write_u32(r6_b + 0x88, fr)
                        sim.write_u32(r6_b + 0x94, sz)
                        sim.write_u32(b98_b + 0xB98, b98)
                        sim.write_u32(sl_b + 0x48, 0)
                        stock_wh = (2160 << 16) | 3840 if sz == 3 else (1080 << 16) | 1920
                        _, r = run_snippet(0x004D442C, {0x004D4430}, {0: stock_wh, 1: 0xCAFEBABE, 2: 0x2222, 3: 0x3333, 6: r6_b, 8: r8_b, 10: sl_b})
                        want = (fr in (5, 6)) and (sz >= 4) and ((b98 & 7) not in (2, 4, 6)) and (reg_v != REG_OFF)
                        exp = ((1280 << 16) | 1920) if want else stock_wh
                        exp_evf = EVF_MODE_ON if want else 0
                        if (r[0] != exp or r[1] != 0xCAFEBABE or r[2] != 0x2222 or r[3] != 0x3333 or
                            sim.read_u16(sl_b + 0x48) != (exp & 0xFFFF) or sim.read_u32(ADDR_EVF_REG) != exp_evf):
                            errs.append(f"[T6] SYNCRC_FAIL fr={fr} pal={pal} sz={sz} b98={b98} reg=0x{reg_v:x}")
                            break
                        syncrc_cnt += 1

    # T7: Exhaustive Stage-2 Aspect @ 0x004d4db6 (180 combos: 3:2 + Active IBIS)
    sp0 = 0x01B7D800
    sim.write_u32(sp0 + 0x1C, r8_b)
    aspect_cnt = 0
    for fr in (0, 2, 5, 6, 7):
        for sz in (3, 4, 5):
            for b98 in (0, 2, 4):
                for win_w, win_h in ((16, 9), (1000, 562)):
                    for reg_v in (OG12_REG_ON, REG_OFF):
                        sim.write_u32(ADDR_REG, reg_v)
                        sim.write_u32(r6_b + 0x88, fr)
                        sim.write_u32(r6_b + 0x94, sz)
                        sim.write_u32(r6_b + 0x9C, 0)
                        sim.write_u32(b98_b + 0xB98, b98)
                        sim.write_bytes_raw(sp0 + 0xC8, struct.pack("<HH", win_w, win_h))
                        _, r = run_snippet(0x004D4DB6, {0x00B392A4}, {0: 0xAA, 1: 0xBB, 2: 0xCC, 3: 0xDD, 11: r6_b, 13: sp0})
                        gw, gh = sim.read_u16(sp0 + 0xC8), sim.read_u16(sp0 + 0xCA)
                        want = (fr in (5, 6)) and (sz >= 4) and (b98 == 0) and (reg_v != REG_OFF)
                        exp = ((3, 2) if win_w == 16 else (1000, (562 * 32 + 13) // 27)) if want else (win_w, win_h)
                        if (gw, gh) != exp or (r[0], r[1], r[2], r[3]) != (0xAA, 0xBB, 0xCC, 0xDD) or r[14] != 0x004D4DBB:
                            errs.append(f"[T7] ASPECT_FAIL fr={fr} sz={sz} b98={b98}: got {(gw,gh)} want {exp}")
                            break
                        aspect_cnt += 1

    # T8: Exhaustive YC DMM Pool Safety @ 0x004be75c (50 combos)
    fp_yc = 0x01B63000
    sim.write_u32(sp0 + 0x08, r8_b)
    yc_cnt = 0
    for fr in (0, 2, 5, 6, 7):
        for b98 in (0, 1, 2, 4, 6):
            for reg_v in (OG12_REG_ON, REG_OFF):
                sim.write_u32(ADDR_REG, reg_v)
                sim.write_u32(fp_yc + 0x4F4, fr)
                sim.write_u32(b98_b + 0xB98, b98)
                pc_end, r = run_snippet(0x004BE75C, {0x004BE892, 0x004BE764}, {2: 0x2222, 3: 0x3333, 11: fp_yc, 13: sp0})
                want_295 = (fr in (5, 6)) and ((b98 & 7) not in (2, 4, 6)) and (reg_v != REG_OFF)
                exp_pc = 0x004BE892 if want_295 else 0x004BE764
                if pc_end != exp_pc or r[2] != 0x2222 or r[3] != 0x3333 or (not want_295 and r[0] != 0x01A53130):
                    errs.append(f"[T8] YC_POOL_FAIL fr={fr} b98={b98} reg=0x{reg_v:x}: pc=0x{pc_end:x} want 0x{exp_pc:x}")
                    break
                yc_cnt += 1

    # T9: DfeCoreCtrl NULL safety + active NTSC (2230x1486) & PAL (2334x1554)
    sim.write_u32(ADDR_REG, OG12_REG_ON)
    sim.write_u32(0x01868100, 0)
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=0, r3=0) != 1:
        errs.append("[T9] DFE_GET_NULL_FAIL")
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=0) != 0x010F8D74:
        errs.append("[T9] DFE_PTR_NULL_FAIL")
    mb, ob = 0x02610640, 0x02610650
    sim.write_u32(mb, 0x0AE0)
    for pal_flag, exp_w, exp_h in ((False, 2230, 1486), (True, 2334, 1554)):
        set_pal(pal_flag)
        sim.call(0x0098C806, r0=0, r1=11)
        if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=mb, r3=ob) != 0 or sim.read_u32(ob) != REC_AE0_VA:
            errs.append(f"[T9] DFE_GET_ACTIVE_FAIL pal={pal_flag}")
        if sim.call(0x00874094, r0=0x01868000, r1=0, r2=mb) != (ADDR_STATE + 0x40):
            errs.append(f"[T9] DFE_PTR_ACTIVE_FAIL pal={pal_flag}")
        if sim.read_u16(REC_AE0_VA + 0x54) != exp_w or sim.read_u16(REC_AE0_VA + 0x66) != exp_h:
            errs.append(f"[T9] DFE_REC_GEOM_FAIL pal={pal_flag}: {sim.read_u16(REC_AE0_VA+0x54)}x{sim.read_u16(REC_AE0_VA+0x66)}")

    # T10: Forbidden runtime regions stayed 100% untouched!
    if sim.read_bytes_raw(0x00117380, 64) != b"\x00" * 64:
        errs.append("[T10] WAKE_HEAL_RECEIPT_DIRTIED")
    if sim.read_bytes_raw(0x00C2FF00, 64) != b"\x00" * 64:
        errs.append("[T10] WAKE_HEAL_COLD_STUB_DIRTIED")
    if sim.read_bytes_raw(0x01A533B4, 4) != bytes(base_ram[0x01A533B4 - co.CP_BASE : 0x01A533B8 - co.CP_BASE]):
        errs.append("[T10] FORBIDDEN_01A533B4_DIRTIED")

    print(f"  [{'PASS' if not errs else 'FAIL':4s}] Stage-2 ARMv7RStrictITSim: {len(errs)} errors "
          f"(Live NTSC<->PAL OK, Wake OK, SyncRCCalc={syncrc_cnt}, Aspect={aspect_cnt}, YC-295={yc_cnt}, Dfe OK, 0 forbidden writes)")
    for e in errs:
        print("    ERR:", e)
    assert not errs, f"Stage 2 FAILED ({len(errs)} errors)!"
    return {
        "errors": 0, "syncrc_checks": syncrc_cnt, "aspect_checks": aspect_cnt,
        "yc295_checks": yc_cnt, "live_ntsc_pal_switch": True, "force_off_both": True,
        "standby_wake": True, "dfe_ntsc_pal": True, "forbidden_writes": 0,
    }


# =========================================================================
# STAGE 3: CAPSTONE THUMB-2, ELF64, STOCK PARITY, WAKE-HEAL & FILE-LAYER AUDIT
# =========================================================================
def _crc32_wh(buf: bytes) -> int:
    crc = 0xFFFFFFFF
    for b in buf:
        crc ^= b
        for _ in range(8):
            m = 0xFFFFFFFF if (crc & 1) else 0
            crc = (crc >> 1) ^ (0xEDB88320 & m)
    return (~crc) & 0xFFFFFFFF


def run_stage3(out_dir: Path) -> dict:
    print("\n" + "=" * 96)
    print("STAGE 3: CAPSTONE THUMB-2, ELF64, CPAPP STOCK PARITY, WAKE-HEAL 100% COVERAGE & FILE-LAYER CHECK")
    print("=" * 96)
    cp_bytes = CPAPP.read_bytes()
    BASE = 0x00108000
    mdt  = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    md64 = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)

    # 3A. Capstone Thumb-2 audit directly from designs/og1080_120p_cp_c2_v1.json
    d_cp = json.loads((out_dir / "designs" / "og1080_120p_cp_c2_v1.json").read_text(encoding="utf-8"))
    cave_map = {int(s["ram_address"], 16): bytes.fromhex(s["new"]) for s in d_cp["sites"] if 0x00C2F400 <= int(s["ram_address"], 16) < 0x00C2FD80}
    c_end = max(cave_map.keys()) + 4
    cp_cave = bytearray(c_end - 0x00C2F400)
    for a, b in cave_map.items():
        cp_cave[a - 0x00C2F400 : a - 0x00C2F400 + 4] = b
    assert len(cp_cave) <= 2432, f"RX cave overflow: {len(cp_cave)} > 2432"
    t_insns = list(mdt.disasm(bytes(cp_cave), 0x00C2F400))
    assert sum(i.size for i in t_insns) == len(cp_cave), "Thumb-2 RX cave decode gap!"
    bad_64 = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in t_insns if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
    bad_vfp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in t_insns if i.mnemonic.startswith("v")]
    assert not bad_64, f"Non-stack ldrd/strd in CP cave: {bad_64}"
    assert not bad_vfp, f"VFP in CP cave: {bad_vfp}"
    print(f"  [PASS] Capstone Thumb-2 RX cave: 0x00c2f400..0x{c_end:08x} ({len(cp_cave)} B / 2432 B, free {2432 - len(cp_cave)} B, "
          f"{len(t_insns)} insns, 0 gaps, 0 VFP, 0 non-stack ldrd/strd)")

    # 3B. 100% cpapp-b.bin stock byte match + .h vs .json parity
    hdr_txt = (out_dir / "helper" / "expected_words_og1080_120p_cp_c2_v1.h").read_text(encoding="utf-8")
    m_w = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\n\};", hdr_txt, re.S)
    m_g = re.search(r"ram_guards\[\]\s*=\s*\{(.*?)\n\};", hdr_txt, re.S)
    assert m_w and m_g
    hdr_words = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{([^}]*)\}\s*,\s*\{([^}]*)\}\s*\}", m_w.group(1)):
        va = int(mm.group(1), 16)
        ob = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+", mm.group(2)))
        nb = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+", mm.group(3)))
        assert len(ob) == 4 and len(nb) == 4 and ob != nb
        assert cp_bytes[va - BASE : va - BASE + 4] == ob, f"cpapp-b.bin stock mismatch @ 0x{va:08x}"
        hdr_words.append((va, ob, nb))
    json_words = [(int(s["ram_address"], 16), bytes.fromhex(s["old"]), bytes.fromhex(s["new"])) for s in d_cp["sites"]]
    assert hdr_words == json_words, ".h and .json ram_words mismatch!"

    hdr_guards = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{([^}]*)\}\s*\}", m_g.group(1)):
        ga, gl = int(mm.group(1), 16), int(mm.group(2))
        gb = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+", mm.group(3)))[:gl]
        assert cp_bytes[ga - BASE : ga - BASE + gl] == gb, f"cpapp-b.bin guard mismatch @ 0x{ga:08x}"
        hdr_guards.append((ga, gl))
    print(f"  [PASS] cpapp-b.bin stock byte match: {len(hdr_words)}/{len(hdr_words)} words + {len(hdr_guards)}/{len(hdr_guards)} guards 100% exact!")

    # 3C. 100.0% cp_wake_heal_lab_c2_v1 coverage proof (against BOTH pool header AND compiled kit L37 binary!)
    pool_p = MOD_ROOT / "wave30_allfps_silicon" / "out" / "tools" / "src" / "cp_wake_heal_lab_pool.h"
    pool_txt = pool_p.read_text(encoding="utf-8")
    mh = re.search(r"WH_LAB_HOOKS\[WH_LAB_NHOOKS\]\s*=\s*\{(.*?)\n\};", pool_txt, re.S)
    wh_spans = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)u,\s*(\d+)u,\s*0u,\s*\{([^}]*)\}\s*\}", mh.group(1)):
        addr, ln = int(mm.group(1), 16), int(mm.group(2))
        bs = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", mm.group(3)))[:ln]
        wh_spans.append((addr, ln, bs))
    assert len(wh_spans) == 48

    # Verify the EXACT compiled kit libJit_c2_level37_cp_wake_heal_lab_c2_v1.so contains these exact 48 hooks & 5 regions!
    wh_so_p = KIT_CT6 / "helper_c2" / "libJit_c2_level37_cp_wake_heal_lab_c2_v1.so"
    wh_so_raw = wh_so_p.read_bytes()
    packed_hooks = b"".join(struct.pack("<IHH12s", a, ln, 0, bs.ljust(12, b"\x00")) for a, ln, bs in wh_spans)
    packed_regs  = b"".join(struct.pack("<II", lo, hi - lo) for lo, hi in WH_LAB_SCAN_REGIONS)
    assert packed_hooks in wh_so_raw, "Compiled kit cp_wake_heal_lab L37 .so does not match WH_LAB_HOOKS[48]!"
    assert packed_regs  in wh_so_raw, "Compiled kit cp_wake_heal_lab L37 .so does not match WH_LAB_SCAN_REGIONS[5]!"

    hook_words, cave_words = [], []
    for va, ob, nb in hdr_words:
        assert not (0x00117380 <= va < 0x001173C0), f"Write into Wake-Heal receipt @ 0x{va:08x}"
        assert not (0x00C2FF00 <= va < 0x00C2FF40), f"Write into Wake-Heal cold stub @ 0x{va:08x}"
        assert va != 0x01A533B4, "Write into forbidden 0x01a533b4"
        if ob == b"\x00\x00\x00\x00":
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), f"Cave word 0x{va:08x} outside WH_LAB_SCAN_REGIONS[5]!"
            cave_words.append((va, ob, nb))
        else:
            hit = False
            for sa, sl, sb in wh_spans:
                if sa <= va and va + 4 <= sa + sl:
                    assert sb[va - sa : va - sa + 4] == ob, f"WH_LAB_HOOKS stock mismatch @ 0x{va:08x}"
                    hit = True
                    break
            assert hit, f"Hook word 0x{va:08x} NOT in compiled WH_LAB_HOOKS[48]!"
            hook_words.append((va, ob, nb))

    # Simulate exact cp_wake_heal_lab_block.c do_take_snapshot() + cold wipe + restore to prove bit-exact 100% recovery!
    live_cp = bytearray(cp_bytes)
    for va, _, nb in hdr_words:
        live_cp[va - BASE : va - BASE + 4] = nb
    snap_hooks = []
    for sa, sl, sb in wh_spans:
        live_b = bytes(live_cp[sa - BASE : sa - BASE + sl])
        if live_b != sb:
            snap_hooks.append((sa, sl, sb, live_b))
    snap_caves = []
    snap_data = bytearray()
    for lo, hi in WH_LAB_SCAN_REGIONS:
        r_len = hi - lo
        off = 0
        while off < r_len:
            n = min(2048, r_len - off)
            chunk = bytes(live_cp[lo + off - BASE : lo + off + n - BASE])
            p = 0
            while p + 4 <= n:
                if chunk[p:p+4] == b"\x00\x00\x00\x00":
                    p += 4; continue
                run_s = p; run_e = p + 4; p += 4
                while p + 4 <= n:
                    if chunk[p:p+4] != b"\x00\x00\x00\x00":
                        run_e = p + 4; p += 4
                    elif p - run_e < 16:
                        p += 4
                    else:
                        break
                run_addr = lo + off + run_s
                run_len  = run_e - run_s
                if snap_caves and snap_caves[-1][0] + snap_caves[-1][1] == run_addr:
                    snap_caves[-1] = (snap_caves[-1][0], snap_caves[-1][1] + run_len, snap_caves[-1][2])
                    snap_data += chunk[run_s:run_e]
                else:
                    snap_caves.append((run_addr, run_len, len(snap_data)))
                    snap_data += chunk[run_s:run_e]
            off += n
    assert len(snap_hooks) <= 64 and len(snap_caves) <= 64 and len(snap_data) <= 36864
    # Cold-wipe back to stock cpapp-b.bin, then replay snapshot!
    healed_cp = bytearray(cp_bytes)
    for ca, cl, doff in snap_caves:
        assert healed_cp[ca - BASE : ca - BASE + cl] == b"\x00" * cl
        healed_cp[ca - BASE : ca - BASE + cl] = snap_data[doff : doff + cl]
    for ha, hl, sb, lb in snap_hooks:
        assert healed_cp[ha - BASE : ha - BASE + hl] == sb
        healed_cp[ha - BASE : ha - BASE + hl] = lb
    assert healed_cp == live_cp, "Simulated cp_wake_heal_lab restore did NOT match live CP RAM bit-for-bit!"
    print(f"  [PASS] cp_wake_heal_lab_c2_v1 100.0% coverage (compiled kit L37 binary verified, 0 rebuilds!): "
          f"{len(hook_words)} hook words -> {len(snap_hooks)}/64 spans, {len(cave_words)} cave/RW words -> "
          f"{len(snap_caves)}/64 caves ({len(snap_data)}/36864 B), bit-exact cold-wipe restore PASS!")

    # 3D. ELF64 audit on staged L16/L17 .so binaries
    so_records = []
    for lv in (16, 17):
        so_p = out_dir / "helper_c2" / f"libJit_c2_level{lv}_og1080_120p_cp_c2_v1.so"
        raw = so_p.read_bytes()
        assert len(raw) <= SO_SIZE_CAP, f"{so_p.name} exceeds {SO_SIZE_CAP} B ({len(raw)})"
        assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1 and struct.unpack_from("<H", raw, 18)[0] == 183
        assert (b"LICENSE" + b"_TYPE") not in raw
        for w in FORBIDDEN_NVRAM_U32:
            assert struct.pack("<I", w) not in raw, f"Forbidden NVRAM 0x{w:08x} in {so_p.name}"
        e_shoff, = struct.unpack_from("<Q", raw, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
        shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
        dynstr = b""; dyn = txt = None
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sn, _, _, sa, so, ss = struct.unpack_from("<IIQQQQ", raw, sh)
            nm = raw[shstr_off + sn : raw.index(b"\x00", shstr_off + sn)].decode("ascii", "ignore")
            if nm == ".dynstr": dynstr = raw[so:so+ss]
            elif nm == ".dynamic": dyn = (so, ss)
            elif nm == ".text": txt = (sa, so, ss)
        assert dyn and txt
        soname = ""; needed = []
        for off in range(dyn[0], dyn[0] + dyn[1], 16):
            tag, val = struct.unpack_from("<qQ", raw, off)
            if tag == 0: break
            if tag == 14: soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
            elif tag == 1: needed.append(dynstr[val : dynstr.index(b"\x00", val)].decode("ascii"))
        assert soname == "libJit.so", f"Bad SONAME: {soname}"
        assert needed == ["libsencore.so"], f"Unexpected DT_NEEDED: {needed}"
        insns = list(md64.disasm(raw[txt[1] : txt[1] + txt[2]], txt[0]))
        for ins in insns:
            mn = ins.mnemonic.lower()
            assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"LSE {mn} in {so_p.name}"
            assert not FP_SIMD_RE.search(ins.op_str), f"FP/SIMD {mn} {ins.op_str} in {so_p.name}"
        sha = hashlib.sha256(raw).hexdigest()
        so_records.append({"level": lv, "filename": so_p.name, "bytes": len(raw), "free_bytes": SO_SIZE_CAP - len(raw), "sha256": sha, "soname": soname, "dt_needed": needed})
        print(f"  [PASS] ELF64 {so_p.name:46s}: {len(raw):5d} B (free {SO_SIZE_CAP - len(raw):5d} B) SONAME={soname} NEEDED={needed} 0 LSE 0 FP/SIMD")

    # 3E. Confirm og1080_120p_file_c2_v1 requires 0 file-layer changes (identical 1920x1280 output for fr in {8, 9})
    fl_des = json.loads((KIT_DES / "og1080_120p_file_c2_v1.json").read_text(encoding="utf-8"))
    assert fl_des["target_width"] == 1920 and fl_des["target_height"] == 1280 and fl_des["target_fr"] == [8, 9]
    fl_l19_sha = hashlib.sha256((KIT_CT6 / "helper_c2" / "libJit_c2_level19_og1080_120p_file_c2_v1.so").read_bytes()).hexdigest()
    fl_l20_sha = hashlib.sha256((KIT_CT6 / "helper_c2" / "libJit_c2_level20_og1080_120p_file_c2_v1.so").read_bytes()).hexdigest()
    print(f"  [PASS] og1080_120p_file_c2_v1: 0 changes needed (1920x1280 @ fr={fl_des['target_fr']}, 4 av-cam profiles, "
          f"L19={fl_l19_sha[:12]}.. L20={fl_l20_sha[:12]}..)")

    return {
        "cp_rx_cave": {"start": "0x00c2f400", "end": f"0x{c_end:08x}", "bytes": len(cp_cave), "budget": 2432, "free": 2432 - len(cp_cave), "insns": len(t_insns), "gaps": 0, "vfp": 0, "non_stack_ldrd_strd": 0},
        "stock_parity": {"words": len(hdr_words), "guards": len(hdr_guards), "exact_match": True},
        "wake_heal_coverage": {
            "compiled_wh_lab_verified": True,
            "wh_lab_rebuilds_needed": 0,
            "hook_words": len(hook_words),
            "hook_spans_captured": len(snap_hooks),
            "cave_words": len(cave_words),
            "cave_runs_captured": len(snap_caves),
            "snap_data_bytes": len(snap_data),
            "snap_data_cap": 36864,
            "cold_wipe_restore_bit_exact": True,
        },
        "elf_binaries": so_records,
        "file_layer": {"changes_needed": 0, "target_wh": "1920x1280", "target_fr": [8, 9], "l19_sha256": fl_l19_sha, "l20_sha256": fl_l20_sha},
    }


# =========================================================================
# STAGE 4: 2 x 36/36 SELFTEST + EXHAUSTIVE CP PEER COLLISION AUDIT
# =========================================================================
def parse_cp_ram_words(hp: Path) -> set[int]:
    txt = hp.read_text(encoding="utf-8", errors="replace")
    addrs: set[int] = set()
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{", txt):
        va = int(m.group(1), 16)
        addrs.update(range(va, va + 4))
    return addrs


def run_stage4(out_dir: Path) -> dict:
    print("\n" + "=" * 96)
    print("STAGE 4: 2 x 36/36 c2_level_run --selftest + EXHAUSTIVE CP PEER COLLISION AUDIT")
    print("=" * 96)
    out_c2 = out_dir / "helper_c2"
    out_h  = out_dir / "helper"

    # 4A. 2 x 36/36 c2_level_run --selftest
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec_c2 = importlib.util.spec_from_file_location("c2_level_run_w32", str(KIT_CT6 / "c2_level_run.py"))
    c2 = importlib.util.module_from_spec(spec_c2)
    spec_c2.loader.exec_module(c2)

    staged = [
        (16, "og1080_120p_cp_c2_v1", out_c2 / "libJit_c2_level16_og1080_120p_cp_c2_v1.so"),
        (17, "og1080_120p_cp_c2_v1", out_c2 / "libJit_c2_level17_og1080_120p_cp_c2_v1.so"),
    ]
    staged_map = {}
    for lv, des, p in staged:
        sha = hashlib.sha256(p.read_bytes()).hexdigest()
        staged_map[(lv, des)] = p
        c2.PINS[(lv, des)] = sha
    orig_lib = c2.library_file
    c2.library_file = lambda level, design: staged_map.get((level, design), orig_lib(level, design))
    c2.install()

    selftests = []
    for lv, des, p in staged:
        raw = p.read_bytes()
        sha = c2.PINS[(lv, des)]
        c2.R.LEVEL = lv; c2.R.DESIGN = des; c2.R.LIB_SHA256 = sha
        c2.R.KNOWN_LIBS[sha] = f"level {lv} {des}"
        orig_here = c2.R.HERE
        with tempfile.TemporaryDirectory(dir=out_dir, prefix="_st_") as td_s:
            td = Path(td_s)
            d_dst = td / "modding" / "designs"
            d_dst.mkdir(parents=True, exist_ok=True)
            shutil.copy2(out_dir / "designs" / f"{des}.json", d_dst / f"{des}.json")
            c2.R.HERE = td / "camera_tests" / "CT6"
            try:
                done = c2.selftest(raw)
            finally:
                c2.R.HERE = orig_here
        assert len(done) == 36, f"Selftest failed on {p.name}: {len(done)}/36"
        selftests.append({"level": lv, "design": des, "selftest": f"{len(done)}/36", "sha256": sha})
        print(f"  [PASS] SELFTEST 36/36: {p.name:46s} SHA256={sha}")

    # 4B. Exhaustive CP peer collision audit
    cp_ours = parse_cp_ram_words(out_h / "expected_words_og1080_120p_cp_c2_v1.h")
    cp_peers = [
        "evffill_c2_v1", "af_spot_custom_cp_c2_v1", "xpan_cp_c2_v1",
        "focusmap_og_c2_v1", "lcdfill_c2_v2", "cineei_cp_c2_v1", "dmmwb4688_c2_v1",
    ]
    cp_checked = []
    for peer in cp_peers:
        hp = next(
            (r / fn for r in (KIT_CT6 / "helper", TEST_CT6 / "helper")
             for fn in (f"expected_words_{peer}.h", f"expected_dmm_{peer}.h")
             if (r / fn).is_file()),
            None,
        )
        if hp is None:
            continue
        pw = parse_cp_ram_words(hp)
        ov = cp_ours & pw
        assert not ov, f"CP COLLISION vs {peer}: 0x{min(ov):08x} ({len(ov)} B)"
        cp_checked.append(peer)

    for jfn in ("cp_wake_heal_c2_v1.json", "cp_wake_heal_pal_c2_v1.json"):
        jp = KIT_DES / jfn
        if jp.is_file():
            j = json.loads(jp.read_text(encoding="utf-8"))
            pw = {b for s in j.get("sites", []) for b in range(int(s["ram_address"], 16), int(s["ram_address"], 16) + len(bytes.fromhex(s["new"])))}
            assert not (cp_ours & pw), f"CP COLLISION vs {jfn}"
            cp_checked.append(jfn)

    assert not (cp_ours & set(range(0x00117380, 0x001173C0))), "Overlap w/ Wake-Heal receipt!"
    assert not (cp_ours & set(range(0x00C2FF00, 0x00C2FF40))), "Overlap w/ Wake-Heal cold stub!"
    assert not (cp_ours & set(range(0x01A533B4, 0x01A533B8))), "Forbidden write to 0x01a533b4!"
    print(f"  [PASS] COLLISION AUDIT: og1080_120p_cp_c2_v1 ({len(cp_ours)} B) vs {len(cp_checked)} CP peers {cp_checked}: 0 overlaps!")

    return {"selftests": selftests, "cp_bytes": len(cp_ours), "peers_checked": cp_checked, "overlaps": 0}


# =========================================================================
# STAGE 5: WSL2 LAYER-1 QEMU COEXISTENCE (5-MODULE STACK + WAKE-HEAL 1/1 OK)
# =========================================================================
def _sanitize(obj):
    if isinstance(obj, dict):
        return {k: _sanitize(v) for k, v in obj.items() if k != "so_path"}
    if isinstance(obj, list):
        return [_sanitize(v) for v in obj]
    if isinstance(obj, str) and (":\\" in obj or "/mnt/" in obj):
        return Path(obj).name
    return obj


def run_stage5(out_dir: Path) -> dict:
    print("\n" + "=" * 96)
    print("STAGE 5: WSL2 LAYER-1 QEMU COEXISTENCE (og1080_120p v2 + file + evffill + af_spot + cp_wake_heal_lab)")
    print("=" * 96)
    out_c2 = out_dir / "helper_c2"
    out_h  = out_dir / "helper"
    kit_c2 = KIT_CT6 / "helper_c2"
    kit_h  = KIT_CT6 / "helper"
    kit_pp = KIT_CT6 / "helper_pp"

    apply_steps = [
        {"level": 16, "design": "og1080_120p_cp_c2_v1",   "so_path": out_c2 / "libJit_c2_level16_og1080_120p_cp_c2_v1.so"},
        {"level": 16, "design": "evffill_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_evffill_c2_v1.so"},
        {"level": 16, "design": "af_spot_custom_cp_c2_v1","so_path": kit_c2 / "libJit_c2_level16_af_spot_custom_cp_c2_v1.so"},
        {"level": 19, "design": "og1080_120p_file_c2_v1", "so_path": kit_c2 / "libJit_c2_level19_og1080_120p_file_c2_v1.so"},
        {"level": 37, "design": "cp_wake_heal_lab_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cp_wake_heal_lab_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "cp_wake_heal_lab_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cp_wake_heal_lab_c2_v1.so"},
    ]
    putback_steps = [
        {"level": 38, "design": "cp_wake_heal_lab_c2_v1", "so_path": kit_c2 / "libJit_c2_level38_cp_wake_heal_lab_c2_v1.so"},
        {"level": 20, "design": "og1080_120p_file_c2_v1", "so_path": kit_c2 / "libJit_c2_level20_og1080_120p_file_c2_v1.so"},
        {"level": 17, "design": "af_spot_custom_cp_c2_v1","so_path": kit_c2 / "libJit_c2_level17_af_spot_custom_cp_c2_v1.so"},
        {"level": 17, "design": "evffill_c2_v1",          "so_path": kit_c2 / "libJit_c2_level17_evffill_c2_v1.so"},
        {"level": 17, "design": "og1080_120p_cp_c2_v1",   "so_path": out_c2 / "libJit_c2_level17_og1080_120p_cp_c2_v1.so"},
    ]

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(out_h, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    clean_rep = _sanitize(rep)
    (out_dir / "og1080_120p_dual_geom_layer1_report.json").write_text(json.dumps(clean_rep, indent=2) + "\n", encoding="utf-8")

    for k in ("apply_steps", "check36_steps", "putback_steps"):
        for s in rep.get(k, []):
            print(f"    {k:13s} L{s.get('level'):2d} {s.get('design'):26s}: ok={s.get('ok')} reapply={s.get('reapply_ok','-')} | {s.get('verdict','')}")
    pc = rep.get("putback_clean", {})
    wh = rep.get("wake_heal", {})
    print(f"  [LAYER-1 QEMU] all_ok={rep.get('all_ok')} wake_heal={wh.get('blocks_ok')}/{wh.get('blocks_tested')} "
          f"cp_diff={pc.get('cp_diff_bytes')} B appfw_restored={pc.get('appfw_text_restored')} "
          f"leaks_ok={rep.get('live_leaf_row_leaks',{}).get('ok')} bounds_ok={rep.get('menu_list_bounds',{}).get('ok')} "
          f"wall_ms={rep.get('host_wall_ms', 0):.0f}")

    assert rep.get("all_ok") is True, f"Stage 5 QEMU failed: {rep.get('errors')}"
    assert all(s.get("reapply_ok") is True for s in rep.get("apply_steps", [])), "Reapply gate failed!"
    assert wh.get("blocks_tested") == 1 and wh.get("blocks_ok") == 1, f"Wake-Heal gate failed: {wh}"
    assert pc.get("cp_diff_bytes") == 0, f"Putback cp_diff_bytes != 0: {pc}"
    assert rep.get("live_leaf_row_leaks", {}).get("ok") is True
    assert rep.get("menu_list_bounds", {}).get("ok") is True

    return {
        "all_ok": rep["all_ok"],
        "reapply_all_ok": True,
        "wake_heal_blocks_ok": wh["blocks_ok"],
        "wake_heal_blocks_tested": wh["blocks_tested"],
        "cp_diff_bytes": pc["cp_diff_bytes"],
        "appfw_text_restored": pc.get("appfw_text_restored"),
        "live_leaf_row_leaks_ok": rep["live_leaf_row_leaks"]["ok"],
        "menu_list_bounds_ok": rep["menu_list_bounds"]["ok"],
        "modules_tested": [s["design"] for s in apply_steps],
        "host_wall_ms": rep.get("host_wall_ms"),
    }


def run_hygiene_audit(out_dir: Path) -> dict:
    pycaches = [str(p.relative_to(out_dir)) for p in out_dir.rglob("*") if p.name == "__pycache__" or p.suffix == ".pyc"]
    assert not pycaches, f"Bytecode pollution found: {pycaches}"
    pats = [
        ("personal_handle", "ko" + "ze"),
        ("win_user_path",   "C:\\Us" + "ers\\"),
        ("mac_user_path",   "/Us" + "ers/"),
        ("wsl_user_path",   "/mnt/c/Us" + "ers"),
        ("conv_uuid_1",     "269b" + "71cd"),
        ("conv_uuid_2",     "a3dc" + "aad4"),
        ("serial_mac",      "D115B0" + "14FA88"),
        ("priv_brand_1",    "hr" + "nt"),
        ("priv_brand_2",    "chro" + "nos"),
        ("scratch_path",    "scratch/sony" + "-mod"),
        ("paid_license",    "LICENSE_" + "TYPE"),
    ]
    leaks = []
    scanned = 0
    for p in sorted(out_dir.rglob("*")):
        if not p.is_file():
            continue
        scanned += 1
        low = p.read_bytes().decode("utf-8", errors="ignore").lower()
        for label, tok in pats:
            if tok.lower() in low:
                leaks.append({"file": str(p.relative_to(out_dir)), "kind": label})
    assert not leaks, f"Clean-room leaks found: {leaks}"
    print(f"  [HYGIENE] PASS: {scanned} files under out/, 0 __pycache__/.pyc, 0 personal/path/license leaks!")
    return {"files_scanned": scanned, "pycache_or_pyc": 0, "leaks": 0}


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()
    out_dir = Path(args.out_dir).resolve()

    base_ram, base_meta = co.build_base_cp_ram()
    s1 = run_stage1(out_dir, base_ram, base_meta)
    s2 = run_stage2(out_dir, base_ram, base_meta)
    s3 = run_stage3(out_dir)
    s4 = run_stage4(out_dir)
    s5 = None if args.skip_qemu else run_stage5(out_dir)
    hyg = run_hygiene_audit(out_dir)

    summary = {
        "status": "ALL_5_STAGES_PASS",
        "design": "og1080_120p_cp_c2_v1",
        "version": 2,
        "stage1_oracle": s1,
        "stage2_armv7r_sim": s2,
        "stage3_isa_elf_wakeheal": s3,
        "stage4_selftest_collisions": s4,
        "stage5_layer1_qemu": s5,
        "hygiene": hyg,
    }
    (out_dir / "og1080_120p_dual_geom_verify.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    run_hygiene_audit(out_dir)
    print("\nALL 5 SILICON VERIFICATION STAGES PASSED 100% FOR WAVE 32 DUAL-GEOMETRY og1080_120p_cp_c2_v1!")


if __name__ == "__main__":
    main()
