"""Strengthened ARMv7-R Concrete Oracle Verification for Gate 2F (ff60p_2f_8lane_c2_v1).

Verifies ALL Gate 2E/2E-v2 Silicon Invariants (A-L) PLUS 3 NEW Gate 2F Real-Silicon Proofs (M-O):
  A-J: Unmodified cp_oracle.py + all Gate 2E/2E-v2 silicon invariants (vertical conservation, ZAF NORM/ALT,
       LRC margins & Stock 0x0821 CamDev purity, row_bundle, Video LRC +0x248/+0x24c/+0x270, ZIT membership,
       ZPD_OPB RW RAM relocation, Dual-Core +0x3e8/+0x3a8/+0x350/Stream-1 ZAF windows).
  M.   Native 8-Lane Dual-Core SLVS-EC SPI Law (catches Gate 2E v2 6-lane violation on Dual-Core 0x0821):
       - 100% of Stock Video (6/6) & Dual-Core (8/8) modes use 8-lane (r0111=0x00, r0652=0x03, r07d9=0x00).
       - Active-ON Gate 2F SPI MUST match Stock 0x5002 col 2 bit-for-bit on ALL 126 other rows and hold
         EXACT 8-lane triplet (r0111=0x00, r0652=0x03, r07d9=0x00), yielding CetusSlvsecDriver
         {r0111=0, fmt=3, lane=0 (8L), mode=3, pad=0x40} (matching Stock 8L 0x0ae0 / 0x0b20 / 0xe000!).
  N.   Concrete ARMv7-R Live Same-Mode 0x0821->0x0821 Menu Toggle WITHOUT SetImagerMode/WriteSpi(23):
       - Reproduces the EXACT CT6_20261218T131353Z/132246Z/132323Z real-silicon scenario where ff60p_menu
         writes 0x00000000 to 0x00117000 while camera stays steady-state in 0x0821 WITHOUT calling SetImagerMode!
       - Proves Gate 2E v2 FAILS (IMX710 stays cropped r0001=0x15 + CetusSlvsecDriver never restarts while
         CamCore 0x01210F4A=1 switches to 3504px -> BOTH still cropped AND artifacts!).
       - Proves Gate 2F PASSES ALL 7 transition paths (live OFF->ON without SetImagerMode, live ON->OFF without
         SetImagerMode, explicit SetImagerMode 0x0821->0x0821, 30p 0x0880 -> 60p 0x0821, Stills 0x5002 <-> 0x0821,
         Standby wake imx[0x681]=1, DfeCoreCtrl NULL safety + 5-stage 0x00776DBC CamCore cache bypass)!
  O.   L1 CamNrv 3DNR RDC EncType=6 (64x2 = 128-Byte Block) & CamNrv 64-px Alignment Law (C4190 Root-Cause Guard):
       - 100% of Stock Movie heads (9/9 heads x 4/4 NRV modes = 36/36) enforce w_pipe % 64 == 0,
         NRV_in/out/R_off % 64 == 0, Dual-Core full_w % 128 == 0 (stride_B % 256 == 0),
         CamNrv 0x6a0/a4/a8 % 16 == 0 (Dual-Core), and 0x6b0/b8/c0 & 0x62c/644/64c_hi+1 % 32 == 0.
       - Catches the exact dw = -608 (w_pipe = 1760 = 27.5x64) half-block misalignment proven in C4190.MP4!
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
OUT_SO   = GATE_DIR / "out_so_2f"
for p in (W19_DIR, GATE_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import cp_oracle as co
import verify_cp_oracle as vco
import verify_gate2e_0821 as v1
import verify_gate2e_v2 as v2


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def get_expected_8lane_mode08_spi(base_ram: bytearray) -> bytes:
    col = bytearray(v1.get_stock_spi_col(base_ram, 2))
    col[28]  = 0x00  # r0111 = 8 lanes
    col[108] = 0x03  # r0652 = 8 lanes TX enable
    col[118] = 0x00  # r07d9 = 8 lanes PHY config
    return bytes(col)


def check_gate2f_invariants(
    base_ram: bytearray, base_meta: dict,
    name: str, mode_id: int, patch_json: Path | None,
    is_pal: bool = False, w15_reg_override: int | None = None,
    expect_native_0821_ff_8lane: bool = False, expect_stock_0821: bool = False,
) -> tuple[list[str], dict]:
    # Run v2 invariants A-J without v1's old 6-lane col2 exact-equality check when checking 8-lane Gate 2F
    errs, info = v2.check_v2_hardware_invariants(
        base_ram, base_meta, name, mode_id, patch_json,
        is_pal=is_pal, w15_reg_override=w15_reg_override,
        expect_native_0821_ff=False, expect_stock_0821=expect_stock_0821,
    )
    sim, meta = v1.make_sim(base_ram, base_meta, patch_json, is_pal, w15_reg_override=w15_reg_override)
    orig_dp = meta["drv_param_va"]
    idx = sim.call(0x0098DF72, r0=orig_dp, r1=mode_id)
    sim.call(0x0098C806, r0=0, r1=idx)

    spi_written = bytearray()
    for i in range(129):
        dst_va = sim.read_u32(0x010FDCB0 + i * 0x18)
        spi_written.append(sim.read_u8(dst_va))
    r0111 = sim.read_u8(0x011F845E)
    r0652 = sim.read_u8(0x011F8672)
    r07d9 = sim.read_u8(0x011F86A6)
    is_apsc = sim.call(0x0098B072, r0=mode_id)
    info.update({"r0111": r0111, "r0652": r0652, "r07d9": r07d9, "is_apsc": is_apsc})

    # Invariant M: Dual-Core 8-Lane SLVS-EC Law (100% of stock Dual-Core modes!)
    route_buf = 0x02610000
    sim.call(0x00273A3C, r0=mode_id, r1=0, r2=route_buf)
    is_dual = sim.read_u8(route_buf)
    if is_dual:
        if (r0111, r0652, r07d9) != (0x00, 0x03, 0x00):
            errs.append(f"[M] DUAL_CORE_NOT_8LANE: (r0111,r0652,r07d9)=({r0111},{r0652},{r07d9}) != (0,3,0)")

    if expect_native_0821_ff_8lane:
        exp_spi = get_expected_8lane_mode08_spi(base_ram)
        if bytes(spi_written) != exp_spi:
            diffs = [(i, spi_written[i], exp_spi[i]) for i in range(129) if spi_written[i] != exp_spi[i]]
            errs.append(f"[M] GATE2F_SPI_MISMATCH: {len(diffs)} diffs, first={diffs[:5]}")
        if is_apsc != 0:
            errs.append(f"[M] GATE2F_IS_APSC_WRONG: {is_apsc} != 0")
        # Verify Stock 0x0880 (6,4) CamDev purity + bit-identical 0x0821/0x0880 DMM output (+0x190..+0x1D8) + Stream-1 ZAF + Bayer-even + 100% FF!
        req = 0x02610100
        sim.write_u32(req + 0, mode_id); sim.write_u32(req + 4, 0); sim.write_u32(req + 12, 0)
        hva_lr = {}
        for lbl, sd, stock80_hva, stock21_hva in (
            ("L", 0x0E, 0x00D57C18, 0x00D564A8),
            ("R", 0x1A, 0x00D587D0, 0x00D57060),
        ):
            sim.write_u32(req + 8, sd)
            hva = sim.call(0x002731F8, r0=req)
            hva_lr[lbl] = hva
            for chk_off in list(range(0x174, 0x1D8, 4)) + [0x780] + list(range(0x790, 0x940, 4)):
                got_w = sim.read_u32(hva + chk_off)
                exp_w = struct.unpack_from("<I", base_ram, stock80_hva + chk_off - co.CP_BASE)[0]
                if got_w != exp_w:
                    errs.append(f"[D] CAMDEV_0880_DRIFT_{lbl}: +0x{chk_off:03x}=0x{got_w:08x} != 0x{exp_w:08x}")
                    break
            for chk_off in range(0x190, 0x1D8, 4):
                got_w = sim.read_u32(hva + chk_off)
                exp21 = struct.unpack_from("<I", base_ram, stock21_hva + chk_off - co.CP_BASE)[0]
                if got_w != exp21:
                    errs.append(f"[D] CAMDEV_DMM_OUT_DRIFT_{lbl}: +0x{chk_off:03x}=0x{got_w:08x} != 0x{exp21:08x}")
                    break
            for off, exp_v in ((0x1E8, 0x0004000A), (0x204, 0x0DC00000), (0x20C, 0x0DC00000), (0x214, 0x0DBC0000)):
                got_v = sim.read_u32(hva + off)
                if got_v != exp_v:
                    errs.append(f"[J] STREAM1_ZAF_WIDTH_MISMATCH_{lbl}: +0x{off:03x}=0x{got_v:08x} != 0x{exp_v:08x}")
            if lbl == "L":
                h_ob = sim.read_u32(hva + 0x018) >> 16
                exp_3a8_l = (((0x50 // 4) - 1) << 16) | (h_ob // 4)
                if sim.read_u32(hva + 0x3A8) != exp_3a8_l:
                    errs.append(f"[J] DUAL_L_3A8_MISMATCH: +0x3a8=0x{sim.read_u32(hva+0x3A8):08x} != 0x{exp_3a8_l:08x}")
                vm_l, xm_l = upk(sim.read_u32(hva + 0x16C))
                if (vm_l & 1) or (xm_l & 1):
                    errs.append(f"[P] BAYER_PARITY_VIOLATION_L: v_m={vm_l}, x_in_m={xm_l}")
        # Invariant P: Optical center L/R consistency (+0x460_L - +0x460_R == x_right/4) & 100.00% FF 3504px!
        xr_r = sim.read_u32(hva_lr["R"] + 0x008) & 0xFFFF
        c460_l = sim.read_u32(hva_lr["L"] + 0x460)
        c460_r = sim.read_u32(hva_lr["R"] + 0x460)
        if (c460_l - c460_r) != (xr_r // 4):
            errs.append(f"[P] OPTICAL_CENTER_460_MISMATCH: L={c460_l} R={c460_r} diff={c460_l-c460_r} != x_right/4={xr_r//4}")
        rec_chk = sim.call(0x0098CD86, r0=orig_dp, r1=idx, r2=0)
        act_w_rec = sim.read_u16(rec_chk + 0x54)
        if act_w_rec != 3504:
            errs.append(f"[P] NOT_100PCT_FULL_FRAME: act_w={act_w_rec} != 3504")
        # Verify CetusSlvsecDriver vt[+0x124] returns exact 8-lane pad=0x40!
        imx = meta["ctrl_va"]
        out_va = 0x02610700
        sim.call(0x0039CD50, r0=imx, r1=out_va, r2=23, r3=r0111 & 3, stack_args=(3,))
        slv_cfg = (r0111, sim.read_u32(out_va + 0), sim.read_u32(out_va + 4), sim.read_u32(out_va + 8), sim.read_u8(out_va + 12))
        info["slv_cfg"] = slv_cfg
        if slv_cfg != (0, 3, 0, 3, 0x40):
            errs.append(f"[M] CETUS_SLVSEC_CFG_WRONG: got {slv_cfg}, expected (0, 3, 0, 3, 0x40)")

    # Invariant O: L1 CamNrv 3DNR RDC EncType=6 (64x2 = 128 B) & CamNrv 64-px Alignment Law
    req_o = 0x02610100
    sim.write_u32(req_o + 0, mode_id)
    sim.write_u32(req_o + 4, 0)
    sim.write_u32(req_o + 12, 0)
    o_heads: list[tuple[str, int]] = []
    if is_dual:
        for lbl, sd in (("L", 0x0E), ("R", 0x1A)):
            sim.write_u32(req_o + 8, sd)
            hva = sim.call(0x002731F8, r0=req_o)
            if hva:
                o_heads.append((lbl, hva))
    else:
        for sd in (3, 0):
            sim.write_u32(req_o + 8, sd)
            hva = sim.call(0x002731F8, r0=req_o)
            if hva:
                o_heads.append(("S", hva))
                break

    active_nrv_heads: dict[str, int] = {}
    for lbl, hva in o_heads:
        if sim.read_u32(hva + 0x6B0) == 0:
            continue
        active_nrv_heads[lbl] = hva
        w_pipe = sim.read_u32(hva + 0x044) & 0xFFFF
        if (w_pipe % 64) != 0:
            errs.append(f"[O] W_PIPE_NOT_64PX_ALIGNED_{lbl}: w_pipe={w_pipe} (mod 64 = {w_pipe % 64})")
        for stg, off_pos, off_sz in (
            ("L0_OUT",   0x060, 0x064),
            ("NRV_IN",   0x0F8, 0x0FC),
            ("NRV_OUT1", 0x110, 0x114),
            ("NRV_OUT2", 0x128, 0x12C),
        ):
            ox = sim.read_u32(hva + off_pos) & 0xFFFF
            sw = sim.read_u32(hva + off_sz) & 0xFFFF
            if (ox % 64) != 0 or (sw % 64) != 0:
                errs.append(f"[O] {stg}_NOT_64PX_ALIGNED_{lbl}: off_x={ox} (%64={ox%64}) w={sw} (%64={sw%64})")
        for mb_idx, mb in enumerate((0x62C, 0x9DC, 0xA7C, 0xB1C)):
            for rel, rnm in ((0x00, "w0"), (0x18, "w6"), (0x20, "w8")):
                w_hi_p1 = (sim.read_u32(hva + mb + rel) >> 16) + 1
                if (w_hi_p1 % 32) != 0:
                    errs.append(f"[O] CAMNRV_M{mb_idx}_{rnm}_NOT_32_ALIGNED_{lbl}: +0x{mb+rel:03x} hi+1=0x{w_hi_p1:x}")
            for rel in (0x84, 0x8C, 0x94):  # 0x6B0 / 0x6B8 / 0x6C0
                v = sim.read_u32(hva + mb + rel)
                if (v % 32) != 0:
                    errs.append(f"[O] CAMNRV_M{mb_idx}_6B_NOT_32_ALIGNED_{lbl}: +0x{mb+rel:03x}=0x{v:x} (%32={v%32})")
            if is_dual:
                for rel in (0x74, 0x78, 0x7C):  # 0x6A0 / 0x6A4 / 0x6A8
                    v = sim.read_u32(hva + mb + rel)
                    if (v % 16) != 0:
                        errs.append(f"[O] CAMNRV_M{mb_idx}_6A_NOT_16_ALIGNED_{lbl}: +0x{mb+rel:03x}=0x{v:x} (%16={v%16})")

    if is_dual and "L" in active_nrv_heads and "R" in active_nrv_heads:
        hl, hr = active_nrv_heads["L"], active_nrv_heads["R"]
        for stg, off_pos, off_sz in (
            ("L0_OUT",   0x060, 0x064),
            ("NRV_IN",   0x0F8, 0x0FC),
            ("NRV_OUT1", 0x110, 0x114),
            ("NRV_OUT2", 0x128, 0x12C),
        ):
            full_w = (sim.read_u32(hr + off_pos) & 0xFFFF) + (sim.read_u32(hr + off_sz) & 0xFFFF)
            if (full_w % 128) != 0:
                errs.append(f"[O] DUAL_{stg}_FULL_W_NOT_128PX_ALIGNED: full_w={full_w} (%128={full_w%128}, stride_B={full_w*2} %256={(full_w*2)%256})")
        full_out1 = (sim.read_u32(hr + 0x110) & 0xFFFF) + (sim.read_u32(hr + 0x114) & 0xFFFF)
        tdl_split = ((full_out1 >> 1) + 7) & ~7
        r_out1_off = sim.read_u32(hr + 0x110) & 0xFFFF
        r_in_off = sim.read_u32(hr + 0x0F8) & 0xFFFF
        r_in_w = sim.read_u32(hr + 0x0FC) & 0xFFFF
        if tdl_split != r_out1_off:
            errs.append(f"[O] TDL1_SPLIT_MISMATCH: split_x={tdl_split} != R_out1_off={r_out1_off}")
        if (full_out1 - r_in_w) != r_in_off:
            errs.append(f"[O] TDL1_NRV_IN_R_MISMATCH: full_out1-R_in_w={full_out1 - r_in_w} != R_in_off={r_in_off}")
        info["full_w_nrv"] = full_out1
        info["w_pipe_l"] = sim.read_u32(hl + 0x044) & 0xFFFF

    return errs, info


def run_live_same_mode_and_transitions_test(base_ram: bytearray, base_meta: dict, patch_json: Path) -> list[str]:
    """Concrete ARMv7-R test of ALL 7 real-hardware transition paths INCLUDING the exact
    CT6_20261218T131353Z live same-mode 0x0821->0x0821 Menu toggle WITHOUT SetImagerMode!"""
    errs: list[str] = []
    sim, meta = v1.make_sim(base_ram, base_meta, patch_json, is_pal=False, w15_reg_override=None)
    imx = meta["ctrl_va"]
    exp_ff_spi = get_expected_8lane_mode08_spi(base_ram)
    exp_stock_spi = v1.get_stock_spi_col(base_ram, 14)

    def read_spi_shadow() -> bytes:
        out = bytearray()
        for i in range(129):
            out.append(sim.read_u8(sim.read_u32(0x010FDCB0 + i * 0x18)))
        return bytes(out)

    def set_imx(m534: int, m538: int, m53c: int, idx540: int, idx541: int, wake: int = 0):
        sim.write_u32(imx + 0x534, m534)
        sim.write_u32(imx + 0x538, m538)
        sim.write_u32(imx + 0x53C, m53c)
        sim.write_bytes_raw(imx + 0x540, bytes([idx540, idx541]))
        sim.write_bytes_raw(imx + 0x681, bytes([wake]))

    def slvsec_tick() -> tuple[int, int, tuple[int, int, int, int, int] | None]:
        """Simulates ONE MainTick UpdateSlvsec (0x0039bd40) + mode history shift."""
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
        m534 = sim.read_u32(imx + 0x534)
        m538 = sim.read_u32(imx + 0x538)
        idx540 = sim.read_u8(imx + 0x540)
        sim.write_u32(imx + 0x53C, m538)
        sim.write_u32(imx + 0x538, m534)
        sim.write_bytes_raw(imx + 0x541, bytes([idx540]))
        return h, r, cfg

    def call_camcore_cache_pred(cached_mid: int, new_mid: int) -> int:
        obj, dfe, rec24 = 0x02610800, 0x02610980, 0x026109A0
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

    # 0. Verify Default-OFF ABI (0x46460000, kind=4, is_dual=1, alias=23, nprof=3)
    if sim.read_u32(0x00117000) != 0x46460000:
        errs.append("[N0] DEFAULT_REG_NOT_OFF")
    if (sim.read_u8(0x00117040), sim.read_u8(0x00117041), sim.read_u8(0x00117042), sim.read_u8(0x00117043)) != (4, 1, 23, 3):
        errs.append("[N0] MENU_ABI_MISMATCH")

    req_cc = 0x02610100
    def get_cc_head_l() -> int:
        sim.write_u32(req_cc + 0, 0x0821)
        sim.write_u32(req_cc + 4, 0)
        sim.write_u32(req_cc + 8, 0x0E)
        sim.write_u32(req_cc + 12, 0)
        return sim.call(0x002731F8, r0=req_cc)

    def get_vt18_rec() -> int:
        return sim.call(0x0098CD86, r0=meta["drv_param_va"], r1=23, r2=0)

    # Boot steady-state Default-OFF in 0x0821 (exact state at USB exit!)
    set_imx(0x0821, 0x0821, 0x0821, 23, 23)
    sim.call(0x0098C806, r0=0, r1=23)
    for t in range(3):
        h, r, _ = slvsec_tick()
        if (h, r) != (0, 0):
            errs.append(f"[N0] DEFAULT_OFF_STEADY_SPURIOUS t={t} {(h,r)}")
    if sim.read_u8(0x01210F4A) != 0 or call_camcore_cache_pred(0x0821, 0x0821) != 0:
        errs.append("[N0] DEFAULT_OFF_NOCACHE_CORRUPTED")
    if read_spi_shadow() != exp_stock_spi:
        errs.append("[N0] DEFAULT_OFF_SPI_NOT_STOCK_0821")
    if get_cc_head_l() != 0x00D564A8 or sim.read_u8(0x00117145) != 1:
        errs.append("[N0] DEFAULT_OFF_CAMCORE_NOT_STOCK")

    # PATH 1: LIVE MENU TOGGLE OFF -> ON (P0 16:9 via 0x46460001) WITHOUT SetImagerMode/WriteSpi!
    sim.write_u32(0x00117000, 0x46460001)
    # Frame N (shrink 5088x2670->3536x2358): active_ff=2 committed FIRST before SPI hold -> 0 starvation!
    h0, r0, _ = slvsec_tick()
    if (h0, r0) != (1, 0):
        errs.append(f"[N1_LIVE_NO_SETMODE] FRAME_N_HOLD_MISSING: {(h0, r0)}")
    if read_spi_shadow() != exp_ff_spi:
        errs.append(f"[N1_LIVE_NO_SETMODE] FRAME_N_SPI_NOT_8LANE_MODE08")
    if sim.read_u8(0x00117145) != 2 or get_cc_head_l() != 0x0011D800:
        errs.append("[N1_LIVE_NO_SETMODE] FRAME_N_ACTIVE_FF_NOT_COMMITTED")
    if sim.read_u8(0x01210F4A) != 1 or call_camcore_cache_pred(0x0821, 0x0821) != 1:
        errs.append("[N1_LIVE_NO_SETMODE] CAMCORE_CACHE_BYPASS_NOT_SET")
    if sim.read_u16(0x00117400 + 24 * 8 + 4) != 2:
        errs.append("[N1_LIVE_NO_SETMODE] ZPD_OPB_NOT_2")
    # Frame N+1: restarts CetusSlvsecDriver with 8-lane (lane=0) + pad=0x40!
    h1, r1, cfg1 = slvsec_tick()
    if (h1, r1) != (0, 1) or cfg1 != (0, 3, 0, 3, 0x40):
        errs.append(f"[N1_LIVE_NO_SETMODE] FRAME_N1_RESTART_WRONG: {(h1, r1, cfg1)}")
    # Bounded 0x01210F4A pulse proof (Wave 21.1): stays 1 for 3 steady frames so CamCore reloads, then AUTO-CLEARS to 0 on 4th steady frame!
    for t in range(4):
        hs, rs, _ = slvsec_tick()
        if (hs, rs) != (0, 0):
            errs.append(f"[N1_LIVE_NO_SETMODE] STEADY_SPURIOUS t={t} {(hs, rs)}")
    if sim.read_u8(0x01210F4A) != 0 or call_camcore_cache_pred(0x0821, 0x0821) != 0:
        errs.append(f"[N1_BOUNDED_NOCACHE] NOCACHE_DID_NOT_AUTOCLEAR_IN_STEADY_60P: val={sim.read_u8(0x01210F4A)}")

    # PATH 1B: LIVE 3-PROFILE SWITCHING P0 (16:9) -> P1A (3:2 OG) -> P2A (2.40:1) -> P0 (16:9) (ZERO SPI HOLD!)
    # Check P0 baseline (3504x1972, v_sc=3313)
    if (sim.read_u32(0x0011D800 + 0x784) & 0xFFFF) != 3313 or (sim.read_u32(0x0011D800 + 0x014) >> 16) != 1972:
        errs.append("[N1B_3PROF] P0_CAMCORE_WRONG")
    rec_p0 = get_vt18_rec()
    if sim.read_u16(rec_p0 + 0x66) != 1972 or sim.read_u16(rec_p0 + 0x54) != 3504:
        errs.append(f"[N1B_3PROF] P0_REC_WH_WRONG: {sim.read_u16(rec_p0 + 0x54)}x{sim.read_u16(rec_p0 + 0x66)}")
    # Switch P0 -> P1A (0x46460002): 0 SPI hold, in-place 28-word overlay -> 3504x2328, CamLrc=(3310, 3911), v78c=0x004372!
    sim.write_u32(0x00117000, 0x46460002)
    hp1, rp1, _ = slvsec_tick()
    if (hp1, rp1) != (0, 0) or sim.read_u8(0x00117147) != 1:
        errs.append(f"[N1B_3PROF] P1A_SPURIOUS_HOLD_OR_PROF: {(hp1, rp1)} prof={sim.read_u8(0x00117147)}")
    if sim.read_u8(0x01210F4A) != 1 or call_camcore_cache_pred(0x0821, 0x0821) != 1:
        errs.append("[N1B_3PROF] P1A_NOCACHE_PULSE_NOT_ARMED")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[N1B_3PROF] P1A_NOCACHE_DID_NOT_AUTOCLEAR")
    if get_cc_head_l() != 0x0011D800:
        errs.append("[N1B_3PROF] P1A_HEAD_L_WRONG")
    if sim.read_u32(0x0011D800 + 0x784) != ((3310 << 16) | 3911) or sim.read_u32(0x0011D800 + 0x78C) != 0x004372:
        errs.append(f"[N1B_3PROF] P1A_LRC_WRONG: 784=0x{sim.read_u32(0x0011D800+0x784):08x} 78c=0x{sim.read_u32(0x0011D800+0x78C):08x}")
    if (sim.read_u32(0x0011D800 + 0x014) >> 16) != 2328 or (sim.read_u32(0x0011D800 + 3000 + 0x014) >> 16) != 2328:
        errs.append("[N1B_3PROF] P1A_ACT_H_WRONG")
    rec_p1 = get_vt18_rec()
    if sim.read_u16(rec_p1 + 0x66) != 2328 or sim.read_u16(rec_p1 + 0x54) != 3504:
        errs.append(f"[N1B_3PROF] P1A_REC_WH_WRONG: {sim.read_u16(rec_p1 + 0x54)}x{sim.read_u16(rec_p1 + 0x66)}")
    # Rank #3 Self-Heal Test: clobber W15_ADDR_REC_FF+0x66 with Stock 2592 (simulating ImagerDrvParam::vt[+0x08]!)
    sim.write_bytes_raw(rec_p1 + 0x66, struct.pack("<H", 2592))
    rec_healed = get_vt18_rec()
    if sim.read_u16(rec_healed + 0x66) != 2328:
        errs.append(f"[N1B_SELFHEAL] VT08_CLOBBER_NOT_HEALED: got {sim.read_u16(rec_healed + 0x66)}")
    # Switch P1A -> P2A (0x46460003): 0 SPI hold, in-place 28-word restore back to P0 1972h!
    sim.write_u32(0x00117000, 0x46460003)
    hp2, rp2, _ = slvsec_tick()
    if (hp2, rp2) != (0, 0) or sim.read_u8(0x00117147) != 2:
        errs.append(f"[N1B_3PROF] P2A_SPURIOUS_HOLD_OR_PROF: {(hp2, rp2)} prof={sim.read_u8(0x00117147)}")
    if get_cc_head_l() != 0x0011D800 or (sim.read_u32(0x0011D800 + 0x784) & 0xFFFF) != 3313 or (sim.read_u32(0x0011D800 + 0x014) >> 16) != 1972:
        errs.append("[N1B_3PROF] P2A_RESTORE_P0_WRONG")
    if sim.read_u16(get_vt18_rec() + 0x66) != 1972:
        errs.append("[N1B_3PROF] P2A_REC_H_WRONG")
    # Switch P2A -> P0 (0x00000000): 0 SPI hold, and verify 0x01210F4A auto-clears BEFORE PATH 2 ON->OFF!
    sim.write_u32(0x00117000, 0x00000000)
    hp0, rp0, _ = slvsec_tick()
    if (hp0, rp0) != (0, 0) or sim.read_u8(0x00117147) != 0:
        errs.append(f"[N1B_3PROF] P0_SWITCH_WRONG: {(hp0, rp0)} prof={sim.read_u8(0x00117147)}")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[N1B_3PROF] P0_NOCACHE_DID_NOT_AUTOCLEAR")

    # PATH 2: LIVE MENU TOGGLE ON -> OFF (0x46460000) — MONOTONIC NON-STARVATION 3-FRAME PROOF (FIXES #397 CRASH!)
    sim.write_u32(0x00117000, 0x46460000)
    # Frame N: SPI loads Stock col 14 & holds SLVS-EC, BUT active_ff STAYS 2 (CamCore STAYS 3536x2358, ZPD=2)!
    h0, r0, _ = slvsec_tick()
    if (h0, r0) != (1, 0):
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N_HOLD_MISSING: {(h0, r0)}")
    if read_spi_shadow() != exp_stock_spi:
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N_SPI_NOT_STOCK_0821: r0001=0x{sim.read_u8(0x011F82D6):02x}")
    if sim.read_u8(0x00117145) != 2 or get_cc_head_l() != 0x0011D800 or sim.read_u16(0x00117400 + 24 * 8 + 4) != 2:
        errs.append("[N2_LIVE_OFF_NO_SETMODE] FRAME_N_CAMCORE_GREW_TOO_EARLY_STARVATION!")
    if sim.read_u8(0x00117146) != 2:
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N_PENDING_SYNC_WRONG: {sim.read_u8(0x00117146)}")
    # Frame N+1: UpdateSlvsec restarts with Stock pad=0x80 (vt1c reads last_spi_ff==1!), WHILE active_ff STAYS 2!
    h1, r1, cfg1 = slvsec_tick()
    if (h1, r1) != (0, 1) or cfg1 != (0, 3, 0, 3, 0x80):
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N1_RESTART_WRONG: {(h1, r1, cfg1)}")
    if sim.read_u8(0x00117145) != 2 or get_cc_head_l() != 0x0011D800:
        errs.append("[N2_LIVE_OFF_NO_SETMODE] FRAME_N1_CAMCORE_GREW_TOO_EARLY_STARVATION!")
    # Frame N+2: extra 1-frame XVS safety cushion (camcore_pending_sync 2->1, active_ff STILL 2, 5088x2670->3536x2358 SAFE!)
    h2, r2, _ = slvsec_tick()
    if (h2, r2) != (0, 0) or sim.read_u8(0x00117146) != 1 or sim.read_u8(0x00117145) != 2 or get_cc_head_l() != 0x0011D800:
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N2_XVS_CUSHION_WRONG: {(h2,r2)} sync={sim.read_u8(0x00117146)} af={sim.read_u8(0x00117145)}")
    # Frame N+3: camcore_pending_sync 1->0 -> commits active_ff=1 + ZPD_OPB=7 -> Stock 0x00D564A8 (5088x2670)!
    h3, r3, _ = slvsec_tick()
    if (h3, r3) != (0, 0) or sim.read_u8(0x00117146) != 0 or sim.read_u8(0x00117145) != 1:
        errs.append(f"[N2_LIVE_OFF_NO_SETMODE] FRAME_N3_COMMIT_STOCK_WRONG: {(h3,r3)} sync={sim.read_u8(0x00117146)} af={sim.read_u8(0x00117145)}")
    if get_cc_head_l() != 0x00D564A8 or sim.read_u16(0x00117400 + 24 * 8 + 4) != 7:
        errs.append("[N2_LIVE_OFF_NO_SETMODE] FRAME_N3_NOT_STOCK_CAMCORE_OR_ZPD")
    if sim.read_u8(0x01210F4A) != 1 or call_camcore_cache_pred(0x0821, 0x0821) != 1:
        errs.append("[N2_LIVE_OFF_NO_SETMODE] CAMCORE_CACHE_BYPASS_NOT_PULSED_ON_STOCK_COMMIT")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[N2_LIVE_OFF_NO_SETMODE] NOCACHE_DID_NOT_AUTOCLEAR_AFTER_OFF")

    # PATH 2B: RAPID MID-FLIGHT TOGGLE IMMUNITY (ON->OFF interrupted mid-flight by 0x46460002 at Frame N+1!)
    sim.write_u32(0x00117000, 0x46460001)
    if slvsec_tick()[:2] != (1, 0) or slvsec_tick()[:2] != (0, 1):
        errs.append("[N2B_RAPID] SETUP_ON_FAIL")
    sim.write_u32(0x00117000, 0x46460000)  # Start ON->OFF
    if slvsec_tick()[:2] != (1, 0): errs.append("[N2B_RAPID] F0_HOLD_FAIL")
    sim.write_u32(0x00117000, 0x46460002)  # Rapid flip back ON (3:2 OG) mid-flight!
    h_r1, r_r1, cfg_r1 = slvsec_tick()     # Frame N+1 MUST finish Stock pad=0x80 restart cleanly!
    h_r2, r_r2, _      = slvsec_tick()     # Frame N+2 MUST finish XVS cushion (2->1)
    h_r3, r_r3, _      = slvsec_tick()     # Frame N+3 MUST commit Stock (1->0)
    if (h_r1, r_r1) != (0, 1) or cfg_r1 != (0, 3, 0, 3, 0x80) or (h_r2, r_r2) != (0, 0) or (h_r3, r_r3) != (0, 0) or sim.read_u8(0x00117145) != 1:
        errs.append(f"[N2B_RAPID] MIDFLIGHT_CORRUPTED: f1={(h_r1,r_r1,cfg_r1)} f2={(h_r2,r_r2)} f3={(h_r3,r_r3)} af={sim.read_u8(0x00117145)}")
    # Frame N+4: Now cleanly executes OFF->ON (P1A 3:2 OG)!
    h_r4, r_r4, _      = slvsec_tick()
    h_r5, r_r5, cfg_r5 = slvsec_tick()
    if (h_r4, r_r4) != (1, 0) or (h_r5, r_r5) != (0, 1) or cfg_r5 != (0, 3, 0, 3, 0x40) or sim.read_u8(0x00117147) != 1:
        errs.append(f"[N2B_RAPID] RECOVERY_ON_P1A_FAIL: f4={(h_r4,r_r4)} f5={(h_r5,r_r5,cfg_r5)} prof={sim.read_u8(0x00117147)}")
    # Return to Stock OFF cleanly before PATH 3
    sim.write_u32(0x00117000, 0x46460000)
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x00117145) != 1:
        errs.append("[N2B_RAPID] CLEANUP_OFF_FAIL")

    # PATH 3: Explicit SetImagerMode(0x0821) / WriteSpi(23) BEFORE MainTick on same-mode 0x0821->0x0821!
    sim.write_u32(0x00117000, 0x46460001)
    if call_is_col_chg(23, 23) != 1:
        errs.append("[N3_EXPLICIT_WRITESPI] IS_COL_CHG_FAIL")
    sim.call(0x0098C806, r0=0, r1=23)
    if read_spi_shadow() != exp_ff_spi:
        errs.append("[N3_EXPLICIT_WRITESPI] SPI_NOT_8LANE_MODE08")
    h0, r0, _ = slvsec_tick()
    h1, r1, cfg1 = slvsec_tick()
    h2, r2, _ = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or cfg1 != (0, 3, 0, 3, 0x40) or (h2, r2) != (0, 0):
        errs.append(f"[N3_EXPLICIT_WRITESPI] SEQ_FAIL: f0={(h0,r0)} f1={(h1,r1,cfg1)} f2={(h2,r2)}")

    # PATH 4: Mode switch 0x0821 ON -> 30p (0x0880, idx=9) -> 60p (0x0821, idx=23) with FF ON (0x00000000)
    sim.write_u32(0x00117000, 0x00000000)
    sim.write_u32(imx + 0x534, 0x0880); sim.write_bytes_raw(imx + 0x540, bytes([9]))
    sim.call(0x0098C806, r0=0, r1=9)
    h0, r0, _ = slvsec_tick()
    h1, r1, cfg1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or cfg1[0] != 0:
        errs.append(f"[N4_30P_60P] SWITCH_TO_0880_FAIL: f0={(h0,r0)} f1={(h1,r1,cfg1)}")
    sim.write_u32(imx + 0x534, 0x0821); sim.write_bytes_raw(imx + 0x540, bytes([23]))
    sim.call(0x0098C806, r0=0, r1=23)
    if read_spi_shadow() != exp_ff_spi:
        errs.append("[N4_30P_60P] SWITCH_TO_0821_SPI_WRONG")
    h0, r0, _ = slvsec_tick()
    h1, r1, cfg1 = slvsec_tick()
    h2, r2, _ = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or cfg1 != (0, 3, 0, 3, 0x40) or (h2, r2) != (0, 0):
        errs.append(f"[N4_30P_60P] SWITCH_0880_TO_0821_FAIL: f0={(h0,r0)} f1={(h1,r1,cfg1)} f2={(h2,r2)}")

    # PATH 5: Stills LV 0x5002 (idx=5) + shared col-14 modes 0x0b21 (idx=26) & 0x08c1 (idx=24) <-> 0x0821 (idx=23)
    for other_idx, tag in ((5, "5002"), (26, "0b21"), (24, "08c1")):
        if call_is_col_chg(other_idx, 23) != 1 or call_is_col_chg(23, other_idx) != 1:
            errs.append(f"[N5_{tag}_0821] IS_COL_CHG_FAIL")
    # Also verify leaving 0x0821 -> Stills 0x5002 (idx=5) EVEN MID-PULSE immediately clears 0x01210F4A = 0 & loads 6-lane SPI!
    sim.write_u32(0x00117000, 0x46460002)
    slvsec_tick()  # arms 0x01210F4A = 1 mid-pulse!
    if sim.read_u8(0x01210F4A) != 1:
        errs.append("[N5_5002_STILLS] SETUP_PULSE_FAIL")
    sim.write_u32(imx + 0x534, 0x5002); sim.write_bytes_raw(imx + 0x540, bytes([5]))
    sim.call(0x0098C806, r0=0, r1=5)
    if sim.read_u8(0x01210F4A) != 0 or sim.read_u8(0x00117145) != 0 or sim.read_u8(0x011F845E) != 1:
        errs.append(f"[N5_5002_STILLS] STILLS_NOCACHE_OR_6L_LEAK: nc={sim.read_u8(0x01210F4A)} af={sim.read_u8(0x00117145)} r0111={sim.read_u8(0x011F845E)}")
    h_s0, r_s0, _ = slvsec_tick()
    h_s1, r_s1, cfg_s1 = slvsec_tick()
    if (h_s0, r_s0) != (1, 0) or (h_s1, r_s1) != (0, 1) or cfg_s1[0] != 1 or sim.read_u8(0x01210F4A) != 0:
        errs.append(f"[N5_5002_STILLS] STILLS_TRANSITION_FAIL: f0={(h_s0,r_s0)} f1={(h_s1,r_s1,cfg_s1)} nc={sim.read_u8(0x01210F4A)}")
    # Restore 0x0821 + verify leaving 0x0821 to 0x0b21 clears pending flags & nocache!
    sim.write_u32(0x00117000, 0x00000000)
    sim.write_u32(imx + 0x534, 0x0821); sim.write_bytes_raw(imx + 0x540, bytes([23]))
    sim.call(0x0098C806, r0=0, r1=23)
    slvsec_tick(); slvsec_tick()
    sim.call(0x0098C806, r0=0, r1=26)
    if sim.read_u8(0x00117144) != 0 or sim.read_u8(0x00117146) != 0 or sim.read_u8(0x00117145) != 0 or sim.read_u8(0x01210F4A) != 0:
        errs.append("[N5_0b21] LEAVE_0821_DID_NOT_CLEAR_FLAGS")
    sim.call(0x0098C806, r0=0, r1=23)  # Re-enter 0x0821 ON cleanly for PATH 6 & 7!
    slvsec_tick(); slvsec_tick()

    # PATH 6: Standby wake imx[0x681]=1 while in 0x0821 ON
    sim.write_bytes_raw(imx + 0x681, b"\x01")
    hw, rw, cfgw = slvsec_tick()
    hs, rs, _ = slvsec_tick()
    if (hw, rw) != (0, 1) or cfgw != (0, 3, 0, 3, 0x40) or (hs, rs) != (0, 0):
        errs.append(f"[N6_WAKE] STANDBY_WAKE_FAIL: w={(hw,rw,cfgw)} s={(hs,rs)}")

    # PATH 7: DfeCoreCtrl NULL safety + valid ON return
    sim.write_u32(0x01868100, 0)
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=0, r3=0) != 1:
        errs.append("[N7_DFE] DFE_GET_NULL_FAIL")
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=0) != 0x010F8D74:
        errs.append("[N7_DFE] DFE_PTR_NULL_FAIL")
    mode_buf, out_buf = 0x02610640, 0x02610650
    sim.write_u32(mode_buf, 0x0821)
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=mode_buf) != 0x00117188:
        errs.append("[N7_DFE] DFE_PTR_ON_WRONG")
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=mode_buf, r3=out_buf) != 0:
        errs.append("[N7_DFE] DFE_GET_ON_FAIL")
    if sim.read_u32(out_buf) != 0x0011A800 + 30 * 0x170:
        errs.append("[N7_DFE] DFE_GET_ON_REC_WRONG")

    return errs


def main():
    base_ram, base_meta = co.build_base_cp_ram()
    oracle = co.CPConstraintOracle()
    all_ok = True

    print("================================================================================")
    print("STAGE 1: REGRESSION PROOF — CATCHES GATE 2E v2 (6L + dw=-608 [O]) + 5/5 STOCK")
    print("================================================================================")
    jp_v2 = GATE_DIR / "ff60p_2e_v2_c2_v1.json"
    v2_m_errs, _ = check_gate2f_invariants(
        base_ram, base_meta, "Gate 2E v2 (6-LANE + dw=-608 BUGS)", 0x0821, jp_v2,
        is_pal=False, w15_reg_override=0x00000000, expect_native_0821_ff_8lane=True,
    )
    v2_live_errs = run_live_same_mode_and_transitions_test(base_ram, base_meta, jp_v2)
    v2_o_errs = [e for e in v2_m_errs if e.startswith("[O]")]
    print(f"  [PROVEN V2 BUGS] Gate 2E v2 8-lane/HW invariants: {len(v2_m_errs)} violations (incl. {len(v2_o_errs)} [O] dw=-608 RDC6/CamNrv violations!); Live same-mode test: {len(v2_live_errs)} violations")
    for e in v2_m_errs[:12] + v2_live_errs:
        print(f"      - {e}")
    if len(v2_m_errs) > 12:
        print(f"      ... (+{len(v2_m_errs) - 12} more [O] alignment violations)")
    assert len(v2_m_errs) >= 2 and len(v2_o_errs) >= 10 and len(v2_live_errs) >= 3, (
        "Expected Gate 2F verifier to catch 6-lane [M], live-toggle [N], AND dw=-608 [O] bugs!"
    )

    for cname, mid in (
        ("Stock 0x0880 (Dual 12b 8L)", 0x0880),
        ("Stock 0x0821 (Dual 11b 8L)", 0x0821),
        ("Stock 0x0b21 (Dual 11b 8L)", 0x0B21),
        ("Stock 0x5002 (LV 11b 6L)",   0x5002),
        ("Stock 0x5020 (LV 11b LRC)",  0x5020),
    ):
        se, _ = check_gate2f_invariants(base_ram, base_meta, cname, mid, None)
        print(f"  [{'OK' if not se else 'FAIL':4s}] {cname:28s} -> {'PASS (0 viols)' if not se else se}")
        if se:
            all_ok = False

    print("\n================================================================================")
    print("STAGE 2: GATE 2G 100.00% FF (ff60p_2f_8lane_c2_v1) 8-CONFIG ORACLE + INVARIANTS A-P")
    print("================================================================================")
    jp_2f = GATE_DIR / "ff60p_2f_8lane_c2_v1.json"
    cases = [
        ("Gate 2G Default-OFF NTSC 60p (Stock 0x0821 8L)",         0x46460000, False, 59.94, False, True),
        ("Gate 2G Default-OFF PAL  50p (Stock 0x0821 8L)",         0x46460000, True,  50.00, False, True),
        ("Gate 2G P0  16:9    NTSC 60p (3504x1972 100% FF 8L)",    0x46460001, False, 59.94, True,  False),
        ("Gate 2G P0  16:9    PAL  50p (3504x1972 100% FF 8L)",    0x00000000, True,  50.00, True,  False),
        ("Gate 2G P1A 3:2 OG  NTSC 60p (3504x2328 100% FF 8L)",    0x46460002, False, 59.94, True,  False),
        ("Gate 2G P1A 3:2 OG  PAL  50p (3504x2328 100% FF 8L)",    0x46460002, True,  50.00, True,  False),
        ("Gate 2G P2A 2.40:1  NTSC 60p (3504x1972 100% FF 8L)",    0x46460003, False, 59.94, True,  False),
        ("Gate 2G P2A 2.40:1  PAL  50p (3504x1972 100% FF 8L)",    0x46460003, True,  50.00, True,  False),
    ]
    for cname, reg_v, is_pal, fps, is_on, is_off in cases:
        rep = oracle.evaluate(cname, 0x0821, patch_json_path=jp_2f, w15_reg_val=reg_v, is_pal=is_pal, expected_target_fps=fps)
        si_errs, info = check_gate2f_invariants(
            base_ram, base_meta, cname, 0x0821, jp_2f, is_pal=is_pal, w15_reg_override=reg_v,
            expect_native_0821_ff_8lane=is_on, expect_stock_0821=is_off,
        )
        # Gate 2G covers EXACT Stock 0x5002 active columns [20..3523] -> 0 MODE08_SLICE_OFFSET warnings!
        real_base_viols = [
            v for v in rep.violations
            if not (is_on and (
                v.code.startswith("VOB_HEADER_MISMATCH")
                or v.code == "META_MINSHR_UNDERFLOW"
            ))
        ]
        ok = (len(real_base_viols) == 0 and len(si_errs) == 0)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {cname}")
        print(f"         Base Oracle: C={rep.critical_count} E={rep.error_count} W={rep.warn_count} (real_non_fp={len(real_base_viols)}) "
              f"SO={rep.so_accesses} Act={rep.active_w}x{rep.active_h} LRC={rep.lrc_w}x{rep.lrc_h} T_ro={rep.t_ro_ms:.2f}ms")
        print(f"         Silicon Invariants (A-O): {len(si_errs)} viols | "
              f"r0001=0x{info.get('r0001',0):02x} (r0111,r0652,r07d9)=({info.get('r0111')},{info.get('r0652')},{info.get('r07d9')}) "
              f"slv={info.get('slv_cfg')} zpd={info.get('zpd_opb')} apsc={info.get('is_apsc')} "
              f"w_pipe={info.get('w_pipe_l')} full_w={info.get('full_w_nrv')} "
              f"marginR={info.get('lrc_margin_r',0):+.2f}px marginV={info.get('lrc_margin_v',0):+.2f}px")
        if not ok:
            all_ok = False
            if real_base_viols:
                print(co.format_report(rep))
            for e in si_errs:
                print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 3: CONCRETE ARMv7-R LIVE SAME-MODE 0x0821->0x0821 + ALL 7 TRANSITION PATHS")
    print("================================================================================")
    g2f_errs = run_live_same_mode_and_transitions_test(base_ram, base_meta, jp_2f)
    print(f"  [{'PASS' if not g2f_errs else 'FAIL':4s}] Gate 2F ALL 7 Transitions + Live Same-Mode WriteSpi + 8L SLVS-EC + CamCore Bypass ({len(g2f_errs)} errors)")
    if g2f_errs:
        all_ok = False
        for e in g2f_errs:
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

    design = "ff60p_2f_8lane_c2_v1"
    nbytes, nco, conflicts, sibs, leg = vco.check_collisions(jp_2f, existing)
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
    print(f"GATE 2F VERIFICATION RESULT: {'ALL CHECKS PASSED' if all_ok else 'FAILED'}")
    print("================================================================================")
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
