#!/usr/bin/env python3
"""
verify_30p_oracle_assault.py — Wave 27 Concrete ARMv7-R Silicon Oracle Assault on 29.97p / 30p Open Gate
Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Evaluates ALL candidate 29.97p / 30p Open Gate & CinemaScope paths against:
  - Unmodified Ver. 2.01 cpapp-b.bin concrete ARMv7-R execution (cp_oracle.py)
  - All 16 Silicon Invariants A through P (verify_wave23_envelope.py)
  - Exact IMX710 readout physics (T_ro, VMAX, HMAX floor, ZAF_ALT, SLVS-EC Gbps/MP/s)
  - Exact av-cam.bin Imola2 encoder descriptors (UseCore, split height, eSRAM, AVC/HEVC level, DmmCfg)

Strictly offline RAM-model verification — ZERO hardware or kit/test mutations.
"""
from __future__ import annotations

import json
import os
import struct
import sys
from pathlib import Path

def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents):
        if (cand / "wave19_cp_oracle").is_dir():
            return cand
    return here

MOD_ROOT = _resolve_mod_root()
W27_DIR  = Path(__file__).resolve().parent
OUT_DIR  = W27_DIR / "out"
OUT_DIR.mkdir(parents=True, exist_ok=True)

W19_DIR  = MOD_ROOT / "wave19_cp_oracle"
W23_DIR  = MOD_ROOT / "wave23_silicon_envelope"
G2F_DIR  = W19_DIR / "gate2e_0821"
DEV_DIR  = Path(os.environ.get(
    "A7CII_UNPACKED_DIR",
    str(MOD_ROOT / "unpacked_201"),
)) / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP_P  = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM_P  = DEV_DIR / "nflasha3_unpacked" / "av-cam.bin"

for d in (str(W19_DIR), str(W23_DIR), str(G2F_DIR)):
    if d not in sys.path:
        sys.path.insert(0, d)

import cp_oracle as co
import verify_wave23_envelope as w23
import build_gate2f_8lane as g2f

BASE = 0x00108000
MCLK_HZ = 72_000_000.0


def build_msel08_3x2_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    target_mode_id: int, target_idx: int,
    h_act: int, vmult: int, vmax_raw: int, is_pal: bool,
) -> list[dict]:
    """Synthesizes Gate 2G 11-bit 8-lane MODE_SEL=0x08 (3504x2328, r0005=0x00 NO-ROI) on 0x0880 (29.97p) or 0x0821 (59.94p)."""
    spi = bytes(g2f.get_spi_col2_8lane())
    act_w = 3504
    v_ob = 14
    v_m = (2344 - h_act) // 2
    h_in = h_act + 2 * v_m + v_ob
    assert h_in == 2358 and (v_m & 1) == 0
    crop_y = (2336 - h_act) // 2
    assert (crop_y & 1) == 0

    crop = bytearray(w23.get_row(cp, co.ADDR_IMX710_CROP_TBL, 20, 5))  # stock 0x5002 (idx=5)
    struct.pack_into("<HHHH", crop, 4, 0, crop_y, act_w, h_act)
    meta = bytearray(w23.get_row(cp, co.ADDR_IMX710_META_TBL, 28, target_idx))
    zalign = bytearray(w23.get_row(cp, co.ADDR_IMX710_ZAF_ALIGN, 14, 5))
    tbl_b = bytearray(w23.get_row(cp, co.ADDR_IMX710_TBL_B, 28, 5))
    struct.pack_into("<I", tbl_b, 0, 0)      # Video class = 0
    tbl_b[8]  = vmult                         # 2 for 29.97p (3374*2=6748), 1 for 59.94p (3374*1=3374)
    tbl_b[10] = 11                            # 11-bit ADC
    stride = bytearray(w23.get_row(cp, co.ADDR_IMX710_TBL_STRIDE, 12, 5))  # Stock 0x5002 3504px stride = 1760!

    # Exact H = 356 + 1/60 = 356.016667 (Stock 0x5002 / Gate 2G proven 11-bit 8L timing!)
    # 72,000,000 / (356.0166667 * 6748) = 29.970030 fps (exact 30000/1001!)
    # 72,000,000 / (356.0166667 * 3374) = 59.940060 fps (exact 60000/1001!)
    ntsc_hv = struct.pack("<IIBBBBIIBBBB", 356, vmax_raw, 1, 60, 1, 0, 356, vmax_raw, 1, 60, 1, 0)
    # PAL 25.000 fps if vmult=2: H=360, V=4000*2=8000 -> 25.000 fps; 50.000 fps if vmult=1: V=4000
    pal_hv  = struct.pack("<IIBBBBIIBBBB", 360, 4000, 0, 0, 0, 0, 360, 4000, 0, 0, 0, 0)

    win0 = bytearray(w23.get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 5))
    struct.pack_into("<HHH", win0, 6, 12, act_w, 12)
    struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)
    win1 = bytearray(w23.get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 5))
    zaf_out = bytearray(w23.get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 5))
    ro = bytearray(w23.get_row(cp, co.ADDR_IMX710_RO_TBL, 20, 5))
    struct.pack_into("<H", ro, 12, 2500)      # Video 11-bit ro[6]=2500
    struct.pack_into("<H", ro, 16, 1255)      # S3/2 = 1255 (strictly < VMAX_eff/2 = 3374 or 1687!)

    cc_l, vtot = g2f.synth_dual_core_0821_gate2f(False, h_act=h_act)
    cc_r, _    = g2f.synth_dual_core_0821_gate2f(True,  h_act=h_act)
    zaf_n = g2f.make_stock_5002_zaf_video_flags(0x00D6D5C0)
    zaf_a = g2f.make_stock_5002_zaf_video_flags(0x00D6D830)

    return w23.make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=target_mode_id, target_idx=target_idx,
        spi_col_bytes=spi,
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=ntsc_hv, new_pal_hv=pal_hv,
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_l, head_r_words=cc_r, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=2, is_pal=is_pal,
    )


def build_12bit_3x2_0880_floor_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    h_base: int, v_raw: int, vmult: int, h_en: int, h_den: int, h_num: int,
) -> list[dict]:
    """Synthesizes 12-bit unbinned 7008x4672 (3:2) on 0x0880 (idx=9) with explicit (H, V, vmult) timing."""
    sites = w23.build_4k_3x2_0880_sites(
        cp, base_ram, base_meta, is_pal=False, tighten_2997=False, clean_zaf_and_698=True,
    )
    # Override tbl_b[8] (vmult) & ntsc_hv[9] & rebuild stock_recs[9]
    ram = bytearray(base_ram)
    for s in sites:
        va = int(s["ram_address"], 16)
        b = bytes.fromhex(s["new"])
        ram[va - BASE : va - BASE + len(b)] = b

    tb_va = co.ADDR_IMX710_TBL_B + 9 * 28
    hv_va = co.ADDR_IMX710_NTSC_HV + 9 * 24
    new_hv = struct.pack("<IIBBBBIIBBBB", h_base, v_raw, h_en, h_den, h_num, 0, h_base, v_raw, h_en, h_den, h_num, 0)
    ram[(tb_va + 8) - BASE] = vmult
    ram[hv_va - BASE : hv_va - BASE + 24] = new_hv
    sites.append({"ram_address": f"0x{tb_va + 8:x}", "new": bytes([vmult]).hex()})
    sites.append({"ram_address": f"0x{hv_va:x}", "new": new_hv.hex()})

    # Rebuild stock_recs[9] via real cpapp BuildRec
    sim = co.ARMv7ROracleSim(ram)
    dp = base_meta["drv_param_va"]
    imx = base_meta["ctrl_va"]
    sim.write_bytes_raw(imx + 0x667, b"\x00")
    sim.write_bytes_raw(dp + 0x0C, b"\x00")
    rec_va = base_meta["stock_recs"] + 9 * 0x170
    sim.call(co.FN_BUILD_REC, r0=dp, r1=imx + 0x54C, r2=hv_va, r3=9, stack_args=(rec_va, 0))
    sites.append({"ram_address": f"0x{rec_va:x}", "new": sim.read_bytes_raw(rec_va, 0x170).hex()})
    return sites


def build_12bit_vroi_240_0880_sites(
    cp: bytes, base_ram: bytearray, base_meta: dict,
    blocks: int = 30, new_lrc_h: int = 1782,
) -> list[dict]:
    """Synthesizes 12-bit unbinned MODE_SEL=0x02 30-block V-ROI (7008x2880, 2.40:1) on native 0x0880 (idx=9)
    using 100% STOCK 0x0880 NTSC timing (H=500.5, V=2400*2=4800 -> exact 29.970030 fps, ZERO HMAX overclock!)."""
    if blocks == 30:
        # 30 blocks x 96 = 2880 active lines (native 6912x2880 / 5760x2400 / 3840x1600 2.40:1!)
        # Centered in 4672: (4672 - 2880)/2 = 896 -> r000e=19 (19*48 + 95 = 1007, 1007%4 == 3!)
        # Exact ZAF block law from stock 41-blk (0x0880: zaf_h=81, r000e=8, r0010=41, r0019=51):
        #   zaf_h = 2*blocks - 1 = 59, r0019 = blocks + 10 = 40
        new_h, new_zaf_h, r000e, r0010, r0019 = 2880, 59, 19, 30, 40
        crop_y = 894   # even, centered: (4672-2880)/2 = 896, align with 19*48 - 18 = 894 (matches 29-blk 20*48-18=942, 28-blk 21*48-18=990!)
        r0006_07 = 19 * 48 + 95  # 1007 (1007 & 3 == 3!)
    elif blocks == 28:
        new_h, new_zaf_h, r000e, r0010, r0019 = 2688, 55, 21, 28, 38
        crop_y = 990
        r0006_07 = 21 * 48 + 95
    else:
        raise ValueError(blocks)

    spi = w23.get_spi_col(cp, 5)  # Stock col 5: MODE_SEL=0x02 (12-bit unbinned, 8-lane SLVS-EC!)
    actA = new_h + 16             # 2896
    r0008_09 = (actA + 2 + 2) // 2  # 1450 (2*1450 == 2896 + 2 + 2!)
    spi[2]  = 0x05                # Image V-ROI (bit 0) + ZAF V-ROI (bit 2) ENABLED
    spi[3]  = r0006_07 & 0xFF
    spi[4]  = (r0006_07 >> 8) & 0xFF
    spi[5]  = r0008_09 & 0xFF
    spi[6]  = (r0008_09 >> 8) & 0xFF
    spi[7]  = r000e
    spi[8]  = r0010
    spi[10] = r0019

    crop   = w23.get_row(cp, co.ADDR_IMX710_CROP_TBL,   20, 9)
    struct.pack_into("<H", crop, 6, crop_y)
    struct.pack_into("<H", crop, 18, r000e)
    meta   = w23.get_row(cp, co.ADDR_IMX710_META_TBL,   28, 9)
    zalign = w23.get_row(cp, co.ADDR_IMX710_ZAF_ALIGN,  14, 9)
    struct.pack_into("<H", zalign, 8, crop_y)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b  = w23.get_row(cp, co.ADDR_IMX710_TBL_B,      28, 9)  # KEEP STOCK vmult=2!
    stride = w23.get_row(cp, co.ADDR_IMX710_TBL_STRIDE, 12, 9)
    ntsc_hv = w23.get_row(cp, co.ADDR_IMX710_NTSC_HV,   24, 9)  # KEEP 100% STOCK H=500.5, V=2400*2=4800!
    pal_hv  = w23.get_row(cp, co.ADDR_IMX710_PAL_HV,    24, 9)  # KEEP 100% STOCK PAL 25p!

    win0 = w23.get_row(cp, co.ADDR_IMX710_WIN0_TBL, 38, 9)
    struct.pack_into("<H", win0, 26, new_h)
    win1 = w23.get_row(cp, co.ADDR_IMX710_WIN1_TBL, 38, 9)
    struct.pack_into("<H", win1, 26, new_zaf_h)
    zaf_out = w23.get_row(cp, co.ADDR_IMX710_ZAF_OUT, 16, 9)
    ro = w23.get_row(cp, co.ADDR_IMX710_RO_TBL, 20, 9)
    h_in = new_h + 16 + 26
    struct.pack_into("<H", ro, 8, r0019)
    struct.pack_into("<H", ro, 12, 1600)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 22)  # 1483 << VMAX_eff/2 = 2400!

    cc_l, vtot = w23.synth_mode_b_dual_head(cp, 0x00D57C18, False, new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    cc_r, _    = w23.synth_mode_b_dual_head(cp, 0x00D587D0, True,  new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    w318 = cc_l[0x318 // 4]
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, new_zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot + new_zaf_h - 25
    alt_c8_hi = w318 + new_zaf_h - 25
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, new_zaf_h, r000e, alt_vtot, alt_c8_hi, alt_mode=True)

    return w23.make_inmemory_mode_patch_sites(
        base_ram, base_meta, target_mode_id=0x0880, target_idx=9,
        spi_col_bytes=bytes(spi),
        new_crop=bytes(crop), new_meta=bytes(meta), new_zalign=bytes(zalign),
        new_tbl_b=bytes(tbl_b), new_stride=bytes(stride),
        new_ntsc_hv=bytes(ntsc_hv), new_pal_hv=bytes(pal_hv),
        new_win0=bytes(win0), new_win1=bytes(win1), new_zaf_out=bytes(zaf_out), new_ro=bytes(ro),
        head_l_words=cc_l, head_r_words=cc_r, zaf_n_words=zaf_n, zaf_a_words=zaf_a,
        new_zpd_val=3, is_pal=False,
    )


def inspect_avcam_descriptors(av: bytes) -> dict:
    """Inspects Ver. 2.01 av-cam.bin descriptors for 4K (3840x2160) across f8 in {0=59.94p, 1=50p, 2=29.97p, 3=25p, 5=23.98p}."""
    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096, 5760):
            prof_by_key[k] = poff

    D0 = 0x39188C
    by_f8 = {}
    key_users = {}
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        if key == 0:
            continue
        key_users.setdefault(key, []).append((idx, f0, f4, f8, w, h))
        if f4 == 0 and f0 in (0x04, 0x18, 0x0E) and (w, h) == (3840, 2160) and f8 in (0, 1, 2, 3, 5):
            poff = prof_by_key.get(key)
            if poff is None:
                continue
            esram = struct.unpack_from("<I", av, poff + 0x4C)[0]
            use_core = av[poff + 0x55] if poff else 0
            u_54 = struct.unpack_from("<HH", av, poff + 0x54)
            avc_lv = av[poff + 0xA7]
            hevc_lv = av[poff + 0x9E]
            d_core = struct.unpack_from("<I", av, base + 0x24)[0]
            use_core_d = struct.unpack_from("<I", av, base + 0x6C)[0]
            by_f8.setdefault(f8, []).append({
                "idx": idx, "f0": f"0x{f0:02x}", "key": key, "poff": f"0x{poff:x}",
                "esram": f"0x{esram:x}", "p54_56": u_54, "avc_lv": f"0x{avc_lv:02x}",
                "hevc_lv": f"0x{hevc_lv:02x}", "d_core": d_core, "use_core_6c": use_core_d,
                "dbase": f"0x{base:x}",
            })

    # Check exclusivity for f8 == 2
    f8_2_rows = by_f8.get(2, [])
    f8_2_excl = all(len(key_users[r["key"]]) == 1 for r in f8_2_rows)
    # Also inspect profile byte diffs between f8==0 (59.94p 2-core) and f8==2 (29.97p) for XAVC S / S-I / HS
    diffs_0_vs_2 = {}
    for fmt_hex in ("0x04", "0x18", "0x0e"):
        r0 = next((r for r in by_f8.get(0, []) if r["f0"] == fmt_hex), None)
        r2 = next((r for r in by_f8.get(2, []) if r["f0"] == fmt_hex), None)
        if r0 and r2:
            p0 = int(r0["poff"], 16)
            p2 = int(r2["poff"], 16)
            diffs_0_vs_2[fmt_hex] = [
                (f"+0x{o:02x}", f"0x{av[p0+o]:02x}", f"0x{av[p2+o]:02x}")
                for o in range(0x100) if av[p0+o] != av[p2+o] and o not in (0x20, 0x21, 0x22, 0x23)
            ]
    desc_diffs_0_vs_2 = {}
    for fmt_hex in ("0x04", "0x18", "0x0e"):
        r0 = next((r for r in by_f8.get(0, []) if r["f0"] == fmt_hex), None)
        r2 = next((r for r in by_f8.get(2, []) if r["f0"] == fmt_hex), None)
        if r0 and r2:
            d0 = int(r0["dbase"], 16)
            d2 = int(r2["dbase"], 16)
            desc_diffs_0_vs_2[fmt_hex] = [
                (f"+0x{o:02x}", f"0x{struct.unpack_from('<I', av, d0+o)[0]:x}", f"0x{struct.unpack_from('<I', av, d2+o)[0]:x}")
                for o in range(0, 0x90, 4) if av[d0+o:d0+o+4] != av[d2+o:d2+o+4]
            ]
    return {
        "counts_by_f8": {str(k): len(v) for k, v in sorted(by_f8.items())},
        "f8_2_exclusive": f8_2_excl,
        "f8_2_descs": f8_2_rows,
        "f8_0_sample": by_f8.get(0, [])[:6],
        "diffs_f8_0_vs_2": diffs_0_vs_2,
        "desc_diffs_f8_0_vs_2": desc_diffs_0_vs_2,
    }


def main() -> None:
    cp = CPAPP_P.read_bytes()
    av = AVCAM_P.read_bytes()
    base_ram, base_meta = co.build_base_cp_ram()

    cases = []

    def run_case(cid: str, label: str, mode_id: int, sites, is_pal: bool, fps: float, vw: int, vh: int, notes: str = ""):
        res = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, mode_id=mode_id, patch_sites=sites,
            is_pal=is_pal, target_fps=fps, venc_w=vw, venc_h=vh,
            allow_lrc_h_below_2160=(vh < 2160),
        )
        n_err = len(res["invar_errs"]) + len(res["base_oracle_viols"])
        n_wrn = len(res["invar_warns"])
        if n_err > 0:
            verdict = "FAIL"
        elif n_wrn > 0:
            verdict = "CONDITIONAL_WARN"
        else:
            verdict = "PASS_0E_0W"
        res["case_id"] = cid
        res["label"] = label
        res["verdict"] = verdict
        res["notes"] = notes
        cases.append(res)
        print(
            f"[{cid:2s}] {verdict:16s} | {label:44s} | MSEL={res['mode_sel']} {res['adc_bits']:2d}b "
            f"r05={res['r0005']} | act={res['act_wh']:9s} LRC={res['lrc_wh']:9s} VENC={res['venc_wh']:9s} | "
            f"H={res['h_avg']:7.3f} V={res['vmax_eff']:4d} ({res['actual_fps']:6.3f}p) | "
            f"T_ro={res['t_ro_s3_ms']:6.3f}/{res['budget_ms']:6.3f}ms ({res['margin_ms']:+7.3f}ms {res['margin_lines']:+5d}L) "
            f"ZAF_A={res['zaf_alt_vtot']:4d} duty={res['duty_cycle_pct']:5.1f}% | "
            f"VENC={res['venc_mps']:6.1f}MP/s (Imola2 {res['imola2_headroom_pct']:+5.1f}%) | "
            f"E={n_err} W={n_wrn}"
        )
        for e in res["base_oracle_viols"] + res["invar_errs"]:
            print(f"       ERR : {e}")
        for w in res["invar_warns"]:
            print(f"       WARN: {w}")

    print("=" * 150)
    print("WAVE 27 CONCRETE ARMv7-R SILICON ORACLE ASSAULT — 29.97p / 30p OPEN GATE & CINEMASCOPE (Ver. 2.01 cpapp-b.bin)")
    print("=" * 150)

    # S0: Stock 0x0880 4K 29.97p 16:9 baseline calibration
    run_case("S0", "Stock 0x0880 4K 29.97p 16:9 (12b 7008x3942)", 0x0880, None, False, 29.97, 3840, 2160,
             "Calibration baseline")

    # A1: Path (a) WINNER #1 — 11-bit 8-lane MODE_SEL=0x08 (3504x2328, r0005=0x00 NO-ROI) -> 4K 3:2 Open Gate @ 29.97p!
    s_a1 = build_msel08_3x2_sites(cp, base_ram, base_meta, 0x0880, 9, h_act=2328, vmult=2, vmax_raw=3374, is_pal=False)
    run_case("A1", "Path(a) 4K 3:2 OG @29.97p (11b 8L MSEL=0x08)", 0x0880, s_a1, False, 29.97, 3840, 2560,
             "ZERO V-ROI (r0005=0x00), Gate 2G silicon-proven SPI & Dual-Core L/R head, +20.96ms margin!")

    # A2: Path (a) Cross-check — 11-bit 8-lane MODE_SEL=0x08 -> 4K 3:2 Open Gate @ 59.94p (Gate 2G parity)
    s_a2 = build_msel08_3x2_sites(cp, base_ram, base_meta, 0x0821, 23, h_act=2328, vmult=1, vmax_raw=3374, is_pal=False)
    run_case("A2", "Path(a) 4K 3:2 OG @59.94p (11b 8L MSEL=0x08)", 0x0821, s_a2, False, 59.94, 3840, 2560,
             "Gate 2G 60p parity cross-check")

    # A3: Path (a) 5.7K check (same 3504x2328 sensor -> 5760x3840 upscaled — honest quantification)
    run_case("A3", "Path(a) 5.7K 3:2 @29.97p on 11b 3504x2328", 0x0880, s_a1, False, 29.97, 5760, 3840,
             "Sensor passes Oracle, but 3504x2328 -> 5760x3840 is 1.64x digital upscale + needs >4K DmmCfg (not native 5.7K)")

    # B1: Path (b) 12-bit unbinned 7008x4672 (3:2) @ 29.97p — STOCK H=500.5, V=2400*2=4800
    s_b1 = w23.build_4k_3x2_0880_sites(cp, base_ram, base_meta, is_pal=False, tighten_2997=False, clean_zaf_and_698=True)
    run_case("B1", "Path(b) 4K 3:2 12b 7008x4672 @29.97p STOCK H", 0x0880, s_b1, False, 29.97, 3840, 2560,
             "Stock H=500.5 V=4800 hard readout overflow: -528 us / -76 lines!")

    # B2: Path (b) 12-bit unbinned 7008x4672 (3:2) @ 29.97p — TIGHTENED H=490+2/7, V=2450*2=4900
    s_b2 = w23.build_4k_3x2_0880_sites(cp, base_ram, base_meta, is_pal=False, tighten_2997=True, clean_zaf_and_698=True)
    run_case("B2", "Path(b) 4K 3:2 12b 7008x4672 @29.97p H=490.3", 0x0880, s_b2, False, 29.97, 3840, 2560,
             "Razor +163 us (+24L) readout, 99.5% duty, ZAF_ALT=4955 > 4900 (+55L / +375 us) overflow!")

    # B3: Path (b) 12-bit unbinned 7008x4672 (3:2) @ 29.97p — ABSOLUTE IMX710 FLOOR H=488.0, V=4923 (vmult=1)
    s_b3 = build_12bit_3x2_0880_floor_sites(cp, base_ram, base_meta, h_base=488, v_raw=4923, vmult=1, h_en=0, h_den=0, h_num=0)
    run_case("B3", "Path(b) 4K 3:2 12b 7008x4672 @29.97p H=488 FLR", 0x0880, s_b3, False, 29.97, 3840, 2560,
             "Absolute 12b H=488 floor (1008 MP/s): +318 us readout, ZAF_ALT=4955 > 4923 STILL +32L (+217 us) OVERFLOW!")

    # B4: Path (b) 5.7K 3:2 12-bit unbinned 7008x4672 @ 29.97p (same H=488 floor + 662.9 MP/s Imola2)
    run_case("B4", "Path(b) 5.7K 3:2 12b 7008x4672 @29.97p H=488", 0x0880, s_b3, False, 29.97, 5760, 3840,
             "Same unavoidable ZAF_ALT +217 us physics wall + 662.9 MP/s Imola2 + needs dmmwb4688!")

    # C1: Path (c) WINNER #2 — 12-bit unbinned 30-block V-ROI 7008x2880 (2.40:1) @ 29.97p STOCK H=500.5 -> 4K 2.40:1 (3840x1600)
    s_c1 = build_12bit_vroi_240_0880_sites(cp, base_ram, base_meta, blocks=30, new_lrc_h=1782)
    run_case("C1", "Path(c) 4K 2.4:1 12b 7008x2880 @29.97p STK H", 0x0880, s_c1, False, 29.97, 3840, 1600,
             "100% STOCK H=500.5 V=4800 (+12.23ms / +1760L!), ZAF_ALT=3075<<4800, 0 codec bumps, stock DmmCfg 0x57f!")

    # C2: Path (c) 5.7K 2.40:1 (5760x2400 @ 29.97p) on same 30-block 7008x2880 sensor
    run_case("C2", "Path(c) 5.7K 2.4:1 12b 7008x2880 @29.97p", 0x0880, s_c1, False, 29.97, 5760, 2400,
             "Sensor +12.23ms margin; Imola2 414.3 MP/s (58.3% headroom); needs UseCore=2 + >4K DmmCfg/LRC")

    # C3: Path (c) 6.9K 2.40:1 (6912x2880 @ 29.97p) on same 30-block 7008x2880 sensor
    run_case("C3", "Path(c) 6.9K 2.4:1 12b 7008x2880 @29.97p", 0x0880, s_c1, False, 29.97, 6912, 2880,
             "Sensor +12.23ms margin; Imola2 596.6 MP/s (40.0% headroom); needs UseCore=2 + HEVC L6.0 + Row3 mem reorder + DmmCfg")

    av_info = inspect_avcam_descriptors(av)
    print("\n=== Ver. 2.01 av-cam.bin 4K Descriptor Audit (f8=0:59.94p, 1:50p, 2:29.97p, 3:25p, 5:23.98p) ===")
    print("  counts_by_f8:", av_info["counts_by_f8"], "| f8==2 100% exclusive:", av_info["f8_2_exclusive"])
    for r in av_info["f8_2_descs"]:
        print(f"    f8=2 idx={r['idx']:3d} fmt={r['f0']} key={r['key']:6d} poff={r['poff']} esram={r['esram']} p54_56={r['p54_56']} avc={r['avc_lv']} hevc={r['hevc_lv']} d_core={r['d_core']}")
    print("  Profile byte diffs (f8=0 59.94p vs f8=2 29.97p):")
    for fmt_hex, dlist in av_info["diffs_f8_0_vs_2"].items():
        print(f"    fmt {fmt_hex} ({len(dlist)} diffs): {dlist[:20]}")

    print("  Descriptor u32 diffs (f8=0 59.94p vs f8=2 29.97p):")
    for fmt_hex, dlist in av_info["desc_diffs_f8_0_vs_2"].items():
        print(f"    fmt {fmt_hex}: {dlist}")
    out_json = OUT_DIR / "wave27_30p_oracle_results.json"
    out_json.write_text(json.dumps({"cases": cases, "avcam_4k_audit": av_info}, indent=2), encoding="utf8")
    print(f"\nSaved Oracle assault matrix -> {out_json}")


if __name__ == "__main__":
    main()
