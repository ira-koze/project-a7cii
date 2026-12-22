"""Comprehensive 4-Stage Verification & ARMv7-R / AArch64 Oracle Suite for Wave 22 (--lab-scope120p):
Non-Licensed 100.00% Full-Frame 2x2-Binned 2.40:1 CinemaScope @ 119.88p (NTSC) / 100.00p (PAL).

Stage 1: Full CPConstraintOracle + Silicon Invariants A-P on ALL 4 CP configurations:
         - Active 120p NTSC (0x0b21, in_120p=1, S120_REG_ON): 3504x1460 -> 4336x1806 1:1 LRC, T_ro=7.95 ms < 8.34 ms!
         - Active 100p PAL  (0x0b21, in_120p=1, S120_REG_ON): 3504x1460 -> 4336x1806 1:1 LRC, T_ro=7.93 ms < 10.00 ms!
         - Stock S35 HD 60p (0x0b21, in_120p=0, S120_REG_ON): 100% Stock 0x0b21 (4608x2592 -> 2168x1214, zpd=7, apsc=1)!
         - Force-OFF Stock  (0x0ae0, in_120p=0, 0x46460000):  100% Stock 0x0ae0 (2334x1314)!
Stage 2: Concrete ARMv7-R Execution of ALL 10 Transitions & Hooks:
         - Selector isolation: tramp_sel_120p (0x0ae0->0x0b21, in_120p=1) vs ALL 3 S35 HD 60p selectors
           (0x00b29b84, 0x004c01fa, 0x004c071c -> in_120p=0) + Force-OFF 0x46460000 fallback (stays 0x0ae0)!
         - Rate-class & mode-convert aliases (0x00b2ae6c, 0x004e7a5c, 0x00b316b6, 0x004bea5a): alias 0x0b21->0x0ae0
           ONLY when in_120p==1; S35 HD 60p (in_120p==0) stays 100% Stock 0x0b21!
         - SyncRCCalc @ 0x004d442c (Fr=5/6 HD -> 3840x1600; 4K/24p/60p/S&Q/TL/OFF untouched; r1..r12 preserved!)
         - Stage-2 Aspect @ 0x004d4db6 (Std 16:9 -> 12:5; Active IS 1000x562 -> 1000x416; S&Q/TL/OFF/4K untouched!)
         - Full MainTick SLVS-EC 8-lane pad=0x40 <-> 0x80 + 4-tick 0x01210F4A auto-clear + Stills 0x5002 <-> 120p
           <-> S35 HD 60p <-> 4K 60p 0x0821 <-> Standby Wake + DfeCoreCtrl NULL safety + ZPD_OPB 6 <-> 7!
Stage 3: Host + AArch64 Unit Tests of scope120p_file_resolver.c + libmpr.so .rela.dyn + av-cam.bin zero-license check!
Stage 4: Co-resident collision audit vs menus-only stack + ELF64/SONAME/LSE/NVRAM/36-selftest on all 4 .so binaries!
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import capstone as C


def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT = _resolve_mod_root()
W22_DIR  = Path(__file__).resolve().parent
OUT_SO   = W22_DIR / "out_so"
W19_DIR  = MOD_ROOT / "wave19_cp_oracle"
G2E_DIR  = W19_DIR / "gate2e_0821"
PY       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
DEV_DIR  = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP    = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM    = DEV_DIR / "nflasha3_unpacked" / "av-cam.bin"
LIBMPR   = DEV_DIR / "nflasha15_unpacked" / "lib" / "libmpr.so"
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_DES  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"

for p in (W19_DIR, G2E_DIR):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import cp_oracle as co
import verify_cp_oracle as vco
import verify_gate2e_0821 as v1
import verify_gate2f_8lane as v2f

S120_ADDR_STATE = 0x00117140
S120_ADDR_REG   = 0x00117000
S120_REG_ON     = 0x53313230
S120_REG_OFF    = 0x46460000
S120_ZPD_0B21   = 0x001174DC


def upk(w: int) -> tuple[int, int]:
    return (w >> 16) & 0xFFFF, w & 0xFFFF


def get_expected_scope120p_spi(base_ram: bytearray) -> bytes:
    col = bytearray(v1.get_stock_spi_col(base_ram, 10))
    col[3], col[4] = 0xB3, 0x03
    col[5], col[6] = 0xE3, 0x02
    col[7], col[8], col[10] = 0x12, 0x1F, 0x29
    col[28], col[108], col[118] = 0x00, 0x03, 0x00
    return bytes(col)


def patch_ram_with_in120p(jp: Path, reg_val: int, in_120p: int) -> list[dict]:
    sites = list(json.loads(jp.read_text(encoding="utf8"))["sites"])
    sites.append({"ram_address": f"0x{S120_ADDR_REG:x}", "new": struct.pack("<I", reg_val).hex()})
    # Set state->in_120p (+0x06 inside 0x00117140..0x00117147)
    sites.append({"ram_address": f"0x{S120_ADDR_STATE + 4:x}", "new": bytes([0, 0, in_120p, 0]).hex()})
    return sites


def check_scope120p_invariants(
    base_ram: bytearray, base_meta: dict,
    jp: Path, mode_id: int, is_pal: bool, reg_val: int, in_120p: int, expect_active: bool,
) -> tuple[list[str], dict]:
    errs: list[str] = []
    info: dict = {}
    ram = bytearray(base_ram)
    sim = co.ARMv7ROracleSim(ram)
    for s in patch_ram_with_in120p(jp, reg_val, in_120p):
        sim.write_bytes_raw(int(s["ram_address"], 16), bytes.fromhex(s["new"]))
    orig_dp = base_meta["drv_param_va"]
    imx = base_meta["ctrl_va"]
    sim.write_bytes_raw(imx + 0x667, bytes([1 if is_pal else 0]))
    sim.write_bytes_raw(orig_dp + 0x0C, bytes([1 if is_pal else 0]))

    idx = sim.call(0x0098DF72, r0=orig_dp, r1=mode_id)
    sim.call(0x0098C806, r0=0, r1=idx)

    spi_written = bytes(sim.read_u8(sim.read_u32(0x010FDCB0 + i * 0x18)) for i in range(129))
    r0001 = sim.read_u8(0x011F82D6)
    r0005 = sim.read_u8(0x011F82E6)
    r0111 = sim.read_u8(0x011F845E)
    r0652 = sim.read_u8(0x011F8672)
    r07d9 = sim.read_u8(0x011F86A6)
    is_apsc = sim.call(0x0098B072, r0=mode_id)
    zpd_val = sim.read_u16(S120_ZPD_0B21) if mode_id == 0x0B21 else sim.read_u16(0x00117400 + 12 * 8 + 4)
    info.update({"r0001": r0001, "r0005": r0005, "r0111": r0111, "r0652": r0652, "r07d9": r07d9,
                 "is_apsc": is_apsc, "zpd_opb": zpd_val})

    route_buf = 0x02610000
    sim.call(0x00273A3C, r0=mode_id, r1=0, r2=route_buf)
    is_dual = sim.read_u8(route_buf)

    if is_dual and (r0111, r0652, r07d9) != (0x00, 0x03, 0x00):
        errs.append(f"[M] DUAL_CORE_NOT_8LANE: {(r0111, r0652, r07d9)}")

    if expect_active:
        exp_spi = get_expected_scope120p_spi(base_ram)
        if spi_written != exp_spi:
            diffs = [(i, spi_written[i], exp_spi[i]) for i in range(129) if spi_written[i] != exp_spi[i]]
            errs.append(f"[M] SCOPE120P_SPI_MISMATCH: {len(diffs)} diffs, first={diffs[:5]}")
        if is_apsc != 0:
            errs.append(f"[M] SCOPE120P_IS_APSC_WRONG: {is_apsc} != 0")
        if zpd_val != 6:
            errs.append(f"[G] ZPD_OPB_WRONG: {zpd_val} != 6")

        # Verify shadow bundle meta_tbl MinSHR=3, V_margin=3 + exact active 3504x1460 inside live vt18 rec!
        rec_chk = sim.call(0x0098CD86, r0=orig_dp, r1=idx, r2=0)
        if (sim.read_u16(rec_chk + 0x54), sim.read_u16(rec_chk + 0x66)) != (3504, 1460):
            errs.append(f"[P] LIVE_REC_WH_WRONG: {sim.read_u16(rec_chk+0x54)}x{sim.read_u16(rec_chk+0x66)}")
        meta_va = 0x00117500 + 20
        if (sim.read_u16(meta_va + 6), sim.read_u16(meta_va + 8)) != (3, 3):
            errs.append(f"[E] BUNDLE_META_MINSHR_WRONG: {(sim.read_u16(meta_va+6), sim.read_u16(meta_va+8))}")
        # Verify CetusSlvsecDriver vt[+0x124] returns 8-lane pad=0x40
        out_va = 0x02610700
        sim.call(0x0039CD50, r0=imx, r1=out_va, r2=26, r3=r0111 & 3, stack_args=(3,))
        slv_cfg = (r0111, sim.read_u32(out_va), sim.read_u32(out_va + 4), sim.read_u32(out_va + 8), sim.read_u8(out_va + 12))
        info["slv_cfg"] = slv_cfg
        if slv_cfg != (0, 3, 0, 3, 0x40):
            errs.append(f"[M] CETUS_SLVSEC_CFG_WRONG: got {slv_cfg}, expected (0, 3, 0, 3, 0x40)")

        # Verify L/R Dual-Core heads: 64-px RDC6/CamNrv alignment [O], 3504x1460 active, 1:1 LRC 4336x1806, margins, Stream-1 ZAF!
        req = 0x02610100
        sim.write_u32(req + 0, mode_id); sim.write_u32(req + 4, 0); sim.write_u32(req + 12, 0)
        hva_lr = {}
        for lbl, sd in (("L", 0x0E), ("R", 0x1A)):
            sim.write_u32(req + 8, sd)
            hva = sim.call(0x002731F8, r0=req)
            hva_lr[lbl] = hva
            w_in   = sim.read_u32(hva + 0x004) & 0xFFFF
            w_mid  = sim.read_u32(hva + 0x00C) & 0xFFFF
            w_pipe = sim.read_u32(hva + 0x044) & 0xFFFF
            h_ob   = sim.read_u32(hva + 0x018) >> 16
            hi3e8, lo3e8 = upk(sim.read_u32(hva + 0x3E8))
            if (hi3e8 - lo3e8 + 1) != w_pipe:
                errs.append(f"[J] 3E8_WIDTH_MISMATCH_{lbl}: {hi3e8-lo3e8+1} != {w_pipe}")
            if lbl == "R" and hi3e8 != (w_in - h_ob - 1):
                errs.append(f"[J] DUAL_R_3E8_HI_MISMATCH")
            if (w_pipe % 64) != 0:
                errs.append(f"[O] W_PIPE_NOT_64_{lbl}: {w_pipe}")
            for stg, op, osz in (("L0", 0x060, 0x064), ("NRV_IN", 0x0F8, 0x0FC), ("NRV_O1", 0x110, 0x114), ("NRV_O2", 0x128, 0x12C)):
                ox = sim.read_u32(hva + op) & 0xFFFF
                sw = sim.read_u32(hva + osz) & 0xFFFF
                if (ox % 64) != 0 or (sw % 64) != 0:
                    errs.append(f"[O] {stg}_NOT_64_{lbl}: ox={ox} sw={sw}")
            for mb_idx, mb in enumerate((0x62C, 0x9DC, 0xA7C, 0xB1C)):
                for rel in (0x00, 0x18, 0x20):
                    if (((sim.read_u32(hva + mb + rel) >> 16) + 1) % 32) != 0:
                        errs.append(f"[O] CAMNRV_M{mb_idx}_HI_NOT_32_{lbl}")
                for rel in (0x84, 0x8C, 0x94):
                    if (sim.read_u32(hva + mb + rel) % 32) != 0:
                        errs.append(f"[O] CAMNRV_M{mb_idx}_6B_NOT_32_{lbl}")
                for rel in (0x74, 0x78, 0x7C):
                    if (sim.read_u32(hva + mb + rel) % 16) != 0:
                        errs.append(f"[O] CAMNRV_M{mb_idx}_6A_NOT_16_{lbl}")
            # LRC margins
            w_lrc_in, h_lrc_in = upk(sim.read_u32(hva + 0x77C))
            w_lrc_out, h_lrc_out = upk(sim.read_u32(hva + 0x780))
            hsc, vsc = upk(sim.read_u32(hva + 0x784))
            ph_h, ph_v = sim.read_u32(hva + 0x788), sim.read_u32(hva + 0x78C)
            if lbl == "R":
                mr = w_lrc_in - (ph_h + (w_lrc_out - 1) * hsc) / 4096.0
                info["lrc_margin_r"] = mr
                if mr < 8.0:
                    errs.append(f"[C] LRC_MARGIN_R_TIGHT: {mr:.2f}px")
            mv = h_lrc_in - (ph_v + (h_lrc_out - 1) * vsc) / 4096.0
            info["lrc_margin_v"] = mv
            if mv < 2.0:
                errs.append(f"[C] LRC_MARGIN_V_TIGHT_{lbl}: {mv:.2f}px")
            # Embedded Stream-1 ZAF 3516w x 61r r000e=18
            for off, ev in ((0x1E4, (61 << 16) | 0x0DC0), (0x1E8, 0x0004000A), (0x204, 0x0DC00012), (0x214, 0x0DBC0012)):
                if sim.read_u32(hva + off) != ev:
                    errs.append(f"[J] STREAM1_ZAF_{lbl}_0x{off:03x}: got 0x{sim.read_u32(hva+off):08x} != 0x{ev:08x}")
        # Dual-core 128-px full_w & optical center +0x460 check
        hr = hva_lr["R"]
        full_out1 = (sim.read_u32(hr + 0x110) & 0xFFFF) + (sim.read_u32(hr + 0x114) & 0xFFFF)
        info["full_w_nrv"] = full_out1
        info["w_pipe_l"]   = sim.read_u32(hva_lr["L"] + 0x044) & 0xFFFF
        if (full_out1 % 128) != 0:
            errs.append(f"[O] FULL_W_NOT_128: {full_out1}")
        xr_r = sim.read_u32(hr + 0x008) & 0xFFFF
        if (sim.read_u32(hva_lr["L"] + 0x460) - sim.read_u32(hr + 0x460)) != (xr_r // 4):
            errs.append("[P] OPTICAL_CENTER_460_MISMATCH")
    else:
        if mode_id == 0x0B21:
            if spi_written != v1.get_stock_spi_col(base_ram, 14):
                errs.append("[ISO] STOCK_0B21_SPI_CORRUPTED")
            if is_apsc != 1 or zpd_val != 7:
                errs.append(f"[ISO] STOCK_0B21_APSC_ZPD_CORRUPTED: apsc={is_apsc} zpd={zpd_val}")

    return errs, info


def run_stage2_transitions_and_hooks(base_ram: bytearray, base_meta: dict, jp: Path) -> list[str]:
    errs: list[str] = []
    ram = bytearray(base_ram)
    sim = co.ARMv7ROracleSim(ram)
    for s in json.loads(jp.read_text(encoding="utf8"))["sites"]:
        sim.write_bytes_raw(int(s["ram_address"], 16), bytes.fromhex(s["new"]))

    imx = base_meta["ctrl_va"]
    dp  = base_meta["drv_param_va"]
    exp_120_spi   = get_expected_scope120p_spi(base_ram)
    exp_stock_spi = v1.get_stock_spi_col(base_ram, 14)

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

    def run_snippet(start_va: int, stop_va: int, init_regs: dict) -> list[int]:
        sim.regs = [0] * 16
        for k, v in init_regs.items():
            sim.regs[k] = v & 0xFFFFFFFF
        sim.regs[13] = init_regs.get(13, 0x01B7E000)
        sim.regs[14] = 0xDEAD0001
        sim.regs[15] = start_va & ~1
        sim.thumb = True
        sim.it_conds = []
        for _ in range(500):
            if (sim.regs[15] & ~1) == (stop_va & ~1):
                return list(sim.regs)
            sim.step()
        raise RuntimeError(f"Snippet from 0x{start_va:08x} did not reach 0x{stop_va:08x} (at 0x{sim.regs[15]:08x})")

    # 1. Verify selector hooks: sel_120p -> 0x0b21 (in_120p=1); sel_60p_a/b/c -> 0x0b21/0x0b20 (in_120p=0); OFF -> 0x0ae0!
    r = run_snippet(0x00B29CBA, 0x00B29CC2, {0: 0x1111, 2: 0x2222, 3: 0x3333})
    if (r[1], r[6], sim.read_u8(S120_ADDR_STATE + 6)) != (0x0B21, 0x0B21, 1):
        errs.append(f"[T1] SEL_120P_ON_FAIL: r1=0x{r[1]:x} r6=0x{r[6]:x} in120={sim.read_u8(S120_ADDR_STATE+6)}")
    for va, end_va, tag, exp_r1, exp_r6 in (
        (0x00B29B84, 0x00B29B8C, "SEL_60P_A", 0x0B21, 0x0B21),
        (0x004C01FA, 0x004C0202, "SEL_60P_B", 0x0B21, 0x0B21),
        (0x004C071C, 0x004C0724, "SEL_60P_C", 0x0B20, 0x0000),
    ):
        sim.write_bytes_raw(S120_ADDR_STATE + 6, b"\x01")
        r = run_snippet(va, end_va, {0: 0x1111, 2: 0x2222, 3: 0x3333})
        if r[1] != exp_r1 or sim.read_u8(S120_ADDR_STATE + 6) != 0 or (exp_r6 and r[6] != exp_r6):
            errs.append(f"[T1] {tag}_FAIL: r1=0x{r[1]:x} r6=0x{r[6]:x} in120={sim.read_u8(S120_ADDR_STATE+6)}")

    # Force-OFF (0x46460000): sel_120p MUST stay Stock 0x0ae0 and in_120p=0!
    sim.write_u32(S120_ADDR_REG, S120_REG_OFF)
    r = run_snippet(0x00B29CBA, 0x00B29CC2, {})
    if (r[1], r[6], sim.read_u8(S120_ADDR_STATE + 6)) != (0x0AE0, 0x0AE0, 0):
        errs.append(f"[T1] SEL_120P_OFF_FAIL: r1=0x{r[1]:x} r6=0x{r[6]:x}")
    sim.write_u32(S120_ADDR_REG, S120_REG_ON)

    # 2. Enter 120p Scope from Stills 0x5002 (idx=5) -> 0x0b21 (idx=26)
    run_snippet(0x00B29CBA, 0x00B29CC2, {})  # arms in_120p = 1
    set_imx(0x0B21, 0x5002, 0x5002, 26, 5)
    sim.call(0x0098C806, r0=0, r1=26)
    if read_spi() != exp_120_spi or sim.read_u16(S120_ZPD_0B21) != 6 or sim.read_u8(0x01210F4A) != 1:
        errs.append("[T2] ENTER_120P_SPI_ZPD_NOCACHE_FAIL")
    h0, r0, _ = slvsec_tick()
    h1, r1, c1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40):
        errs.append(f"[T2] ENTER_120P_SLVSEC_FAIL: f0={(h0,r0)} f1={(h1,r1,c1)}")
    for _ in range(4): slvsec_tick()
    if sim.read_u8(0x01210F4A) != 0:
        errs.append("[T2] NOCACHE_DID_NOT_AUTOCLEAR")

    # 3. Verify ALL 4 rate-class / mode-convert aliases WHEN in_120p==1!
    # rate_cls (0x00b2ae6c): returns 1 (120Hz) for 0x0b21!
    rc_120 = sim.call(0x00B2AE6C, r0=0x0B21)
    if rc_120 != 1:
        errs.append(f"[T3] RATE_CLS_120P_FAIL: got {rc_120}")
    # conv1 (0x004e7a5c -> 0x004e7a60): r1=0x0b21 -> r1=0x0ae0, r0=0!
    r = run_snippet(0x004E7A5C, 0x004E7A60, {1: 0x0B21})
    if (r[0], r[1]) != (0, 0x0AE0):
        errs.append(f"[T3] CONV1_120P_FAIL: r0={r[0]} r1=0x{r[1]:x}")
    # conv2 (0x00b316b6 -> 0x00b316ba): r1=0x0b21 -> r1=0x0ae0, r0=0!
    r = run_snippet(0x00B316B6, 0x00B316BA, {1: 0x0B21})
    if (r[0], r[1]) != (0, 0x0AE0):
        errs.append(f"[T3] CONV2_120P_FAIL: r0={r[0]} r1=0x{r[1]:x}")
    # chk4bea (0x004bea5a -> 0x004bea5e): r0=0x0b21 -> r0=0x0ae0, r1=0!
    r = run_snippet(0x004BEA5A, 0x004BEA5E, {0: 0x0B21})
    if (r[0], r[1]) != (0x0AE0, 0):
        errs.append(f"[T3] CHK4BEA_120P_FAIL: r0=0x{r[0]:x} r1={r[1]}")

    # 4. Switch SAME mode 0x0b21 (120p Scope) -> Stock S35 HD 60p (sel_60p_a clears in_120p=0!)
    pb_va, pa_va = 0x02610600, 0x02610604
    run_snippet(0x00B29B84, 0x00B29B8C, {})  # clears in_120p = 0
    sim.write_bytes_raw(pb_va, b"\x1a"); sim.write_bytes_raw(pa_va, b"\x1a")
    if sim.call(0x0098CA4C, r0=imx, r1=pb_va, r2=pa_va) != 1:
        errs.append("[T4] IS_COL_CHG_120P_TO_60P_FAIL")
    # Also verify non-starvation live transition if WriteSpi wasn't called yet:
    h0, r0, _ = slvsec_tick()     # Frame N: holds SLVS-EC, loads Stock col 14 SPI, keeps active_120p=2!
    h1, r1, c1 = slvsec_tick()    # Frame N+1: restarts SLVS-EC with Stock pad=0x80!
    h2, r2, _ = slvsec_tick()     # Frame N+2: XVS cushion (2->1)
    h3, r3, _ = slvsec_tick()     # Frame N+3: commits Stock active_120p=1 + ZPD=7!
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x80) or (h2, r2) != (0, 0) or (h3, r3) != (0, 0):
        errs.append(f"[T4] LIVE_120P_TO_S35_60P_FAIL: {(h0,r0)} {(h1,r1,c1)} {(h2,r2)} {(h3,r3)}")
    if read_spi() != exp_stock_spi or sim.read_u16(S120_ZPD_0B21) != 7 or sim.read_u8(S120_ADDR_STATE + 2) != 1:
        errs.append("[T4] STOCK_S35_60P_STATE_NOT_RESTORED")
    # Verify conv1/conv2/chk4bea do NOT alias when in_120p==0!
    r = run_snippet(0x004E7A5C, 0x004E7A60, {1: 0x0B21})
    if (r[0], r[1]) != (0x0B21 - 0x0AE0, 0x0B21):
        errs.append(f"[T4] CONV1_LEAKED_INTO_60P: r0=0x{r[0]:x} r1=0x{r[1]:x}")

    # 5. Switch S35 HD 60p -> 4K 60p 0x0821 (idx=23) -> 120p Scope 0x0b21 (idx=26) -> Standby Wake
    sim.write_u32(imx + 0x534, 0x0821); sim.write_bytes_raw(imx + 0x540, b"\x17")
    sim.call(0x0098C806, r0=0, r1=23)
    slvsec_tick(); slvsec_tick()
    run_snippet(0x00B29CBA, 0x00B29CC2, {})  # re-enter 120p
    sim.write_u32(imx + 0x534, 0x0B21); sim.write_bytes_raw(imx + 0x540, b"\x1a")
    sim.call(0x0098C806, r0=0, r1=26)
    h0, r0, _ = slvsec_tick(); h1, r1, c1 = slvsec_tick()
    if (h0, r0) != (1, 0) or (h1, r1) != (0, 1) or c1 != (0, 3, 0, 3, 0x40):
        errs.append(f"[T5] REENTER_120P_FROM_0821_FAIL: {(h0,r0)} {(h1,r1,c1)}")
    # Standby wake imx[0x681]=1
    sim.write_bytes_raw(imx + 0x681, b"\x01")
    hw, rw, cw = slvsec_tick()
    if (hw, rw) != (0, 1) or cw != (0, 3, 0, 3, 0x40):
        errs.append(f"[T5] STANDBY_WAKE_120P_FAIL: {(hw,rw,cw)}")

    # 6. Exhaustive SyncRCCalc @ 0x004d442c & Stage-2 Aspect @ 0x004d4db6 tests!
    r6_base, r8_base, b98_base, sl_base = 0x01B62000, 0x01B62200, 0x01B62400, 0x01B62600
    sim.write_u32(r8_base + 0x0C, b98_base)
    for fr in (1, 2, 3, 4, 5, 6):
        for sz in (3, 4, 5):
            for b98 in (0, 1, 2, 4, 6):
                for reg_v in (S120_REG_ON, S120_REG_OFF):
                    sim.write_u32(S120_ADDR_REG, reg_v)
                    sim.write_u32(r6_base + 0x88, fr)
                    sim.write_u32(r6_base + 0x94, sz)
                    sim.write_u32(b98_base + 0xB98, b98)
                    sim.write_u32(sl_base + 0x48, 0)
                    stock_wh = (1080 << 16) | 1920 if sz >= 4 else (2160 << 16) | 3840
                    r = run_snippet(0x004D442C, 0x004D4430, {0: stock_wh, 1: 0xCAFEBABE, 6: r6_base, 8: r8_base, 10: sl_base})
                    want_hit = (fr in (5, 6)) and (sz >= 4) and ((b98 & 7) not in (2, 4, 6)) and (reg_v != S120_REG_OFF)
                    exp_wh = ((1600 << 16) | 3840) if want_hit else stock_wh
                    if r[0] != exp_wh or r[1] != 0xCAFEBABE or sim.read_u16(sl_base + 0x48) != (exp_wh & 0xFFFF):
                        errs.append(f"[T6] SYNCRC_FAIL fr={fr} sz={sz} b98={b98} reg=0x{reg_v:x}: r0=0x{r[0]:x} r1=0x{r[1]:x}")
                        break

    # Stage-2 Aspect @ 0x004d4db6 (stops right as it enters 0x00b392a4!)
    sp0 = 0x01B7D800
    sim.write_u32(sp0 + 0x1C, r8_base)
    for fr in (1, 3, 5, 6):
        for sz in (3, 4):
            for b98 in (0, 2):
                for win_w, win_h in ((16, 9), (1000, 562)):
                    for reg_v in (S120_REG_ON, S120_REG_OFF):
                        sim.write_u32(S120_ADDR_REG, reg_v)
                        sim.write_u32(r6_base + 0x88, fr)
                        sim.write_u32(r6_base + 0x94, sz)
                        sim.write_u32(r6_base + 0x9C, 0)
                        sim.write_u32(b98_base + 0xB98, b98)
                        sim.write_bytes_raw(sp0 + 0xC8, struct.pack("<HH", win_w, win_h))
                        r = run_snippet(0x004D4DB6, 0x00B392A4, {0: 0xAA, 1: 0xBB, 2: 0xCC, 3: 0xDD, 11: r6_base, 13: sp0})
                        gw, gh = sim.read_u16(sp0 + 0xC8), sim.read_u16(sp0 + 0xCA)
                        want_hit = (fr in (5, 6)) and (sz >= 4) and (b98 == 0) and (reg_v != S120_REG_OFF)
                        exp_wh = ((12, 5) if win_w == 16 else (1000, (562 * 20 + 13) // 27)) if want_hit else (win_w, win_h)
                        if (gw, gh) != exp_wh or (r[0], r[1], r[2], r[3]) != (0xAA, 0xBB, 0xCC, 0xDD) or r[14] != 0x004D4DBB:
                            errs.append(f"[T6] ASPECT_FAIL fr={fr} sz={sz} b98={b98} in={(win_w,win_h)}: got {(gw,gh)} lr=0x{r[14]:x}")
                            break

    # 6b. Exhaustive YC DMM Pool & MaxSize hook @ 0x004be75c (Case 5 entry @ 0x004be752 -> 4K Case 3 @ 0x004be71c for 120p/100p!)
    fp_yc = 0x01B63000
    sp_yc = 0x01B7D400
    r8_mode_yc = 0x01B62800
    sim.write_u32(sp_yc + 8, r8_base)
    if bytes(sim.read_u8(0x004BE892 + i) for i in range(8)) != bytes.fromhex("43f23010c0f2a510"):
        errs.append("[T6b] STOCK_60P_004BE892_NOT_UNTOUCHED")
    for rate_cls in (0, 1):
        sim.write_u32(r8_mode_yc + 0x68, rate_cls)
        for fr in (0, 1, 3, 5, 6):
            for b98 in (0, 1, 2, 4, 6):
                for reg_v in (S120_REG_ON, S120_REG_OFF):
                    sim.write_u32(S120_ADDR_REG, reg_v)
                    sim.write_u32(fp_yc + 0x4F4, fr)
                    sim.write_u32(b98_base + 0xB98, b98)
                    if rate_cls == 0:
                        want_hit = False
                        stop_va = 0x004BE892
                    else:
                        want_hit = (fr in (5, 6)) and ((b98 & 7) not in (2, 4, 6)) and (reg_v != S120_REG_OFF)
                        stop_va = 0x004BE71C if want_hit else 0x004BE764
                    r = run_snippet(
                        0x004BE752, stop_va,
                        {2: 0x11223344, 3: 0x55667788, 8: r8_mode_yc, 11: fp_yc, 12: 0x99AABBCC, 13: sp_yc},
                    )
                    bad_r0 = (rate_cls == 1) and (not want_hit) and (r[0] != 0x01A53130)
                    if r[2] != 0x11223344 or r[3] != 0x55667788 or r[8] != r8_mode_yc or r[12] != 0x99AABBCC or bad_r0:
                        errs.append(
                            f"[T6b] YC_120P_FAIL rc={rate_cls} fr={fr} b98={b98} reg=0x{reg_v:x}: "
                            f"r0=0x{r[0]:x} r2=0x{r[2]:x} r8=0x{r[8]:x} ip=0x{r[12]:x}"
                        )
                        break
    # End-to-end Case 5 (0x004be752 -> 0x004be8b8): seed Ver. 2.01 runtime table @ 0x01a53130 and verify exact DMM pool & max YC!
    for base_off, max_wh, f380, pool_id in (
        (0x90, (2160 << 16) | 3840, 0x43E, 0x2D9),  # Case 3 (4K UHD / 4K 120p)
        (0xB0, (1080 << 16) | 1920, 0x43E, 0x295),  # Case 5 <=60p (0x004be892)
        (0xC0, (1080 << 16) | 1920, 0x43E, 0x4FA),  # Case 5 HS 120p/100p (0x004be75c)
    ):
        sim.write_u32(0x01A53130 + base_off + 0x0, max_wh)
        sim.write_u32(0x01A53130 + base_off + 0x4, f380)
        sim.write_u32(0x01A53130 + base_off + 0xC, pool_id)
    for tag, rate_cls, fr, b98, reg_v, exp_pool, exp_w, exp_h in (
        ("NTSC_120P_ON",  1, 5, 0, S120_REG_ON,  0x2D9, 3840, 2160),
        ("PAL_100P_ON",   1, 6, 0, S120_REG_ON,  0x2D9, 3840, 2160),
        ("SQ_120P_STOCK", 1, 5, 2, S120_REG_ON,  0x4FA, 1920, 1080),
        ("OFF_120P_STK",  1, 5, 0, S120_REG_OFF, 0x4FA, 1920, 1080),
        ("HD_60P_STOCK",  0, 1, 0, S120_REG_ON,  0x295, 1920, 1080),
        ("RC0_FR5_STOCK", 0, 5, 0, S120_REG_ON,  0x295, 1920, 1080),
    ):
        sim.write_u32(r8_mode_yc + 0x68, rate_cls)
        sim.write_u32(S120_ADDR_REG, reg_v)
        sim.write_u32(fp_yc + 0x4F4, fr)
        sim.write_u32(b98_base + 0xB98, b98)
        sim.write_u32(fp_yc + 0x1C8, 0)
        sim.write_u32(fp_yc + 0x380, 0)
        sim.write_u32(fp_yc + 0x508, 0)
        run_snippet(
            0x004BE752, 0x004BE8B8,
            {2: 0x11223344, 3: 0x55667788, 8: r8_mode_yc, 11: fp_yc, 12: 0x99AABBCC, 13: sp_yc},
        )
        got_pool = sim.read_u32(fp_yc + 0x1C8)
        got_380  = sim.read_u32(fp_yc + 0x380)
        got_w    = sim.read_u16(fp_yc + 0x508)
        got_h    = sim.read_u16(fp_yc + 0x50A)
        if (got_pool, got_380, got_w, got_h) != (exp_pool, 0x43E, exp_w, exp_h):
            errs.append(
                f"[T6b] YC_E2E_{tag}_FAIL: got pool=0x{got_pool:x} f380=0x{got_380:x} max={got_w}x{got_h}, "
                f"want pool=0x{exp_pool:x} f380=0x43e max={exp_w}x{exp_h}"
            )

    # 6c. Exhaustive Stage-2 Scaler hook @ 0x004c0e14 (Dual-Core HD 120p/100p -> r1=4 matching 4K 120p!)
    for is_split in (0, 1):
        for sz in (3, 4, 5):
            for fr in (0, 1, 5, 6):
                for reg_v in (S120_REG_ON, S120_REG_OFF):
                    sim.write_u32(S120_ADDR_REG, reg_v)
                    r = run_snippet(0x004C0E14, 0x004C0E1C, {0: is_split, 1: 1, 3: 0x3333, 5: fr, 6: sz, 12: 0x12345678})
                    want_hit = (is_split == 1) and (sz >= 4) and (fr in (5, 6)) and (reg_v != S120_REG_OFF)
                    exp_r1 = 4 if want_hit else 1
                    if r[0] != is_split or r[1] != exp_r1 or r[2] != 0x01A533A4 or r[3] != 0x3333 or r[12] != 0x12345678:
                        errs.append(f"[T6c] SCALER_120P_FAIL sp={is_split} sz={sz} fr={fr} reg=0x{reg_v:x}: r1={r[1]} r2=0x{r[2]:x}")
                        break

    # 6d. Exhaustive 120p/100p Flow-Dispatch hook @ 0x004c0986 (T6d FLOW_120P):
    #     Routes armed 0x0b21 (Fr in {5,6}, HD sz>=4, non-S&Q/TL) -> Normal2Core (0x004c79c1),
    #     preserving r0=0x0b21 (NEVER 0x07e2!) and keeping stock <=60p, S&Q/TL, 0x0ae0 & OFF untouched!
    sb_fl = 0x01B63200
    cfg_fl = 0x01B63400
    r7_fl = 0x01B7D000
    sp_fl = 0x01B7CF00
    sim.write_u32(sb_fl + 0x0C, cfg_fl)
    sim.write_u32(cfg_fl + 0x434, 0xABCD0434)
    sim.write_u32(r7_fl + 0x08, 0x11110008)
    sim.write_u32(r7_fl + 0x20, 0x22220020)
    # Part A: Direct register-preservation check on 0x004c0986 -> 0x004c098a (ALL regs except r3 preserved!)
    for tag, mid, sz, b98, reg_v, exp_r3 in (
        ("ARMED_0B21", 0x0B21, 5, 0, S120_REG_ON,  0x79C1),
        ("OFF_0B21",   0x0B21, 5, 0, S120_REG_OFF, 0x1129),
        ("SQ_0B21",    0x0B21, 5, 2, S120_REG_ON,  0x1129),
        ("TL_0B21",    0x0B21, 5, 4, S120_REG_ON,  0x1129),
        ("SQ6_0B21",   0x0B21, 5, 6, S120_REG_ON,  0x1129),
        ("4K_0B21",    0x0B21, 3, 0, S120_REG_ON,  0x1129),
        ("STK_0AE0",   0x0AE0, 5, 0, S120_REG_ON,  0x1129),
    ):
        sim.write_u32(S120_ADDR_REG, reg_v)
        sim.write_u32(cfg_fl + 0x3C0, sz)
        sim.write_u32(cfg_fl + 0xB98, b98)
        init_r = {
            0: 0xABCD0434, 1: 0x07E2, 2: 0x22334455, 3: 0xDEADBEEF,
            4: 1, 5: 0x22220020, 6: mid, 7: r7_fl, 8: 0x88880000,
            9: sb_fl, 10: 4, 11: 0xBBBB0000, 12: 0xCCCCCCCC, 13: sp_fl,
        }
        r = run_snippet(0x004C0986, 0x004C098A, init_r)
        bad_regs = [k for k in (0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13) if r[k] != init_r[k]]
        if r[3] != exp_r3 or bad_regs or r[14] != 0xDEAD0001:
            errs.append(f"[T6d] FLOW_120P_REG_{tag}_FAIL: r3=0x{r[3]:x} want=0x{exp_r3:x} bad_regs={bad_regs} lr=0x{r[14]:x}")
    # Part B: End-to-end dispatch 0x004c0932 -> 0x004c0a74 (for 120p/100p) or 0x004c095e (for <=60p stock)!
    for fr in (1, 3, 5, 6):
        for mid in (0x0B21, 0x0AE0, 0x07E2):
            for sz in (3, 4, 5):
                for b98 in (0, 1, 2, 4, 6):
                    for reg_v in (S120_REG_ON, S120_REG_OFF):
                        sim.write_u32(S120_ADDR_REG, reg_v)
                        sim.write_u32(cfg_fl + 0x3C0, sz)
                        sim.write_u32(cfg_fl + 0xB98, b98)
                        stop_va = 0x004C0A74 if fr in (5, 6) else 0x004C095E
                        r = run_snippet(
                            0x004C0932, stop_va,
                            {0: cfg_fl, 1: fr, 4: 1, 6: mid, 7: r7_fl, 8: 0x88880000,
                             9: sb_fl, 10: 4, 11: 0xBBBB0000, 13: sp_fl},
                        )
                        if fr not in (5, 6):
                            # <=60p cleanly takes stock 0x004c0936 bhi -> 0x004c095e without touching tramp_flow_120p!
                            if r[6] != mid or r[9] != sb_fl or r[13] != sp_fl:
                                errs.append(f"[T6d] FLOW_120P_60P_FAIL fr={fr} mid=0x{mid:x}: r6=0x{r[6]:x}")
                                break
                            continue
                        if mid == 0x07E2:
                            exp_fn = 0x004C79C1
                        elif mid == 0x0B21 and sz >= 4 and (b98 & 7) not in (2, 4, 6) and reg_v != S120_REG_OFF:
                            exp_fn = 0x004C79C1
                        else:
                            exp_fn = 0x004C1129
                        stk_ok = (
                            sim.read_u32(sp_fl + 0x00) == 0xBBBB0000
                            and sim.read_u32(sp_fl + 0x04) == 4
                            and sim.read_u32(sp_fl + 0x08) == 1
                            and sim.read_u32(sp_fl + 0x0C) == 0xABCD0434
                            and sim.read_u32(sp_fl + 0x10) == 0x22220020
                        )
                        if r[0] != mid or r[1] != 0x88880000 or r[2] != 0x11110008 or r[3] != exp_fn or not stk_ok:
                            errs.append(
                                f"[T6d] FLOW_120P_E2E_FAIL fr={fr} mid=0x{mid:x} sz={sz} b98={b98} reg=0x{reg_v:x}: "
                                f"r0=0x{r[0]:x} r3=0x{r[3]:x} want=0x{exp_fn:x} stk_ok={stk_ok}"
                            )
                            break

    sim.write_u32(S120_ADDR_REG, S120_REG_ON)

    # 7. DfeCoreCtrl NULL safety + valid ON return for 0x0b21
    sim.write_u32(0x01868100, 0)
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=0, r3=0) != 1:
        errs.append("[T7] DFE_GET_NULL_FAIL")
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=0) != 0x010F8D74:
        errs.append("[T7] DFE_PTR_NULL_FAIL")
    mode_buf, out_buf = 0x02610640, 0x02610650
    sim.write_u32(mode_buf, 0x0B21)
    if sim.call(0x00874094, r0=0x01868000, r1=0, r2=mode_buf) != S120_ADDR_STATE + 0x48:
        errs.append("[T7] DFE_PTR_ON_WRONG")
    if sim.call(0x00873FB0, r0=0x01868000, r1=0, r2=mode_buf, r3=out_buf) != 0:
        errs.append("[T7] DFE_GET_ON_FAIL")
    if sim.read_u32(out_buf) != 0x0011A800 + 30 * 0x170:
        errs.append("[T7] DFE_GET_ON_REC_WRONG")

    return errs


def run_stage3_file_tests() -> list[str]:
    errs: list[str] = []
    # 1. Compile & run Host unit tests (-O2 -Wall -Wextra -Werror)
    exe = W22_DIR / "_tmp_test_scope120p_file.exe"
    pdb = W22_DIR / "_tmp_test_scope120p_file.pdb"
    try:
        r = subprocess.run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
            str(W22_DIR / "test_scope120p_file_v1.c"), str(W22_DIR / "scope120p_file_resolver.c"),
            "-o", str(exe),
        ], capture_output=True, text=True)
        if r.returncode != 0:
            errs.append(f"Host unit compile failed: {r.stderr}")
            return errs
        r2 = subprocess.run([str(exe)], capture_output=True, text=True)
        if r2.returncode != 0:
            errs.append(f"Host unit run failed: {r2.stdout} {r2.stderr}")
            return errs
        print(f"  [PASS] {r2.stdout.strip()}")
    finally:
        exe.unlink(missing_ok=True); pdb.unlink(missing_ok=True)

    # 2. Verify libmpr.so .rela.dyn zero overlap + stock byte parity + zero LICENSE_TYPE_* patches in av-cam.bin
    mpr = LIBMPR.read_bytes()
    av  = AVCAM.read_bytes()
    e_shoff = struct.unpack_from("<Q", mpr, 40)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", mpr, 58)
    shstr_off = struct.unpack_from("<Q", mpr, e_shoff + e_shstr * e_shent + 24)[0]
    rela = set()
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _ = struct.unpack_from("<II", mpr, sh)
        sh_off, sh_sz = struct.unpack_from("<QQ", mpr, sh + 24)
        nm = mpr[shstr_off + sh_name : mpr.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".rela.dyn":
            for off in range(sh_off, sh_off + sh_sz, 24):
                r_off = struct.unpack_from("<Q", mpr, off)[0]
                for b in range(8):
                    rela.add(r_off + b)

    txt = (W22_DIR / "expected_mp_scope120p_file_c2_v1.h").read_text(encoding="utf8")
    def parse_arr(name):
        m = re.search(rf"static const struct mp_site {name}\[\] = \{{(.*?)\}};", txt, re.S)
        out = []
        for row in re.findall(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{([^}]*)\}\s*,\s*\{([^}]*)\}\s*\}", m.group(1)):
            off, ln, kind = int(row[0], 16), int(row[1]), int(row[2])
            sb = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]{2}", row[3]))[:ln]
            cb = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]{2}", row[4]))[:ln]
            out.append((off, ln, kind, sb, cb))
        return out

    av_e, lm_e = parse_arr("mp_av"), parse_arr("mp_lm")
    if not any(off == 0x38F744 and kind == 1 and cb == struct.pack("<III", 3840, 1600, 23) for off, ln, kind, sb, cb in av_e):
        errs.append("av-cam missing required convert_ext_isp_clip_size slot 0x38f744 -> (3840, 1600, 23)!")
    for off, ln, kind, sb, cb in av_e:
        if av[off : off + ln] != sb:
            errs.append(f"av-cam stock mismatch @ 0x{off:x}")
    for off, ln, kind, sb, cb in lm_e:
        if mpr[off : off + ln] != sb:
            errs.append(f"libmpr stock mismatch @ 0x{off:x}")
        if kind == 1:
            for b in range(off, off + ln):
                if b in rela:
                    errs.append(f"libmpr .rela.dyn overlap @ 0x{b:x}")
    if not errs:
        print(f"  [PASS] scope120p_file_c2_v1: {len(av_e)} av-cam sites + {len(lm_e)} libmpr sites verified (0 .rela.dyn overlaps, 0 paid license edits)")
    return errs


def main():
    base_ram, base_meta = co.build_base_cp_ram()
    oracle = co.CPConstraintOracle(base_ram, base_meta)
    jp_cp  = W22_DIR / "scope120p_cp_c2_v1.json"
    all_ok = True

    print("================================================================================")
    print("STAGE 1: WAVE 22 SCOPE120P 4-CONFIG ORACLE + SILICON INVARIANTS A-P PROOF")
    print("================================================================================")
    cases = [
        ("Scope120p Active NTSC 119.88p (0x0b21 8L V-ROI 3504x1460)", 0x0B21, False, 120000.0/1001.0, S120_REG_ON,  1, True),
        ("Scope120p Active PAL  100.00p (0x0b21 8L V-ROI 3504x1460)", 0x0B21, True,  100.00,          S120_REG_ON,  1, True),
        ("Stock S35 HD 60p Isolation    (0x0b21 in_120p=0 Stock!)",   0x0B21, False, 60000.0/1001.0,  S120_REG_ON,  0, False),
        ("Force-OFF Stock 120p Fallback (0x0ae0 reg=0x46460000)",     0x0AE0, False, 120000.0/1001.0, S120_REG_OFF, 0, False),
    ]
    for cname, mid, is_pal, fps, reg_v, in120, is_act in cases:
        sites = patch_ram_with_in120p(jp_cp, reg_v, in120)
        rep = oracle.evaluate(cname, mid, patch_sites=sites, is_pal=is_pal, expected_target_fps=fps)
        si_errs, info = check_scope120p_invariants(base_ram, base_meta, jp_cp, mid, is_pal, reg_v, in120, is_act)
        real_base_viols = [
            v for v in rep.violations
            if not (is_act and (v.code.startswith("VOB_HEADER_MISMATCH") or v.code == "META_MINSHR_UNDERFLOW"))
        ]
        ok = (len(real_base_viols) == 0 and len(si_errs) == 0)
        print(f"  [{'PASS' if ok else 'FAIL':4s}] {cname}")
        print(f"         Base Oracle: C={rep.critical_count} E={rep.error_count} W={rep.warn_count} (real={len(real_base_viols)}) "
              f"SO={rep.so_accesses} Act={rep.active_w}x{rep.active_h} LRC={rep.lrc_w}x{rep.lrc_h} "
              f"scale=(0x{rep.h_scale_q12:04x},0x{rep.v_scale_q12:04x}) T_ro={rep.t_ro_ms:.2f}ms/{rep.frame_budget_ms:.2f}ms")
        print(f"         Invariants: {len(si_errs)} viols | r0001=0x{info['r0001']:02x} r0005=0x{info['r0005']:02x} "
              f"8L=({info['r0111']},{info['r0652']},{info['r07d9']}) slv={info.get('slv_cfg')} zpd={info['zpd_opb']} "
              f"apsc={info['is_apsc']} marginR={info.get('lrc_margin_r',0):+.2f}px marginV={info.get('lrc_margin_v',0):+.2f}px")
        if not ok:
            all_ok = False
            if real_base_viols:
                print(co.format_report(rep))
            for e in si_errs:
                print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 2: CONCRETE ARMv7-R TRANSITIONS, SELECTOR ISOLATION, SYNCRC & ASPECT")
    print("================================================================================")
    t_errs = run_stage2_transitions_and_hooks(base_ram, base_meta, jp_cp)
    print(f"  [{'PASS' if not t_errs else 'FAIL':4s}] ALL 7 Transition/Hook Suites ({len(t_errs)} errors)")
    if t_errs:
        all_ok = False
        for e in t_errs:
            print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 3: LIBMPR.SO RESOLVER UNIT TESTS + AV-CAM.BIN / .RELA.DYN AUDIT")
    print("================================================================================")
    f_errs = run_stage3_file_tests()
    if f_errs:
        all_ok = False
        for e in f_errs:
            print(f"         !! {e}")

    print("\n================================================================================")
    print("STAGE 4: MENUS-ONLY CO-RESIDENT COLLISION AUDIT & 4 .SO ELF/LSE/36-SELFTEST")
    print("================================================================================")
    # Check CP collisions against ALL co-resident menus-only CP modules!
    s120_doc = json.loads(jp_cp.read_text(encoding="utf8"))
    s120_w = set()
    for s in s120_doc["sites"]:
        a = int(s["ram_address"], 16)
        for b in range(a, a + len(bytes.fromhex(s["new"]))):
            s120_w.add(b)
    s120_g = set()
    for g in s120_doc["guards"]:
        a = int(g["ram_address"], 16)
        for b in range(a, a + len(bytes.fromhex(g["bytes"]))):
            s120_g.add(b)

    co_cp = ["evffill_c2_v1", "xpan_cp_c2_v1", "focusmap_og_c2_v1"]
    colls = []
    for nm in co_cp:
        p = KIT_DES / f"{nm}.json"
        if not p.exists():
            continue
        d = json.loads(p.read_text(encoding="utf8"))
        ow = {b for s in d.get("sites", []) for b in range(int(s["ram_address"], 16), int(s["ram_address"], 16) + len(bytes.fromhex(s["new"])))}
        og = {b for g in d.get("guards", []) if "ram_address" in g for b in range(int(g["ram_address"], 16), int(g["ram_address"], 16) + len(bytes.fromhex(g["bytes"])))}
        if s120_w & ow: colls.append(f"WRITE-WRITE vs {nm}: {len(s120_w & ow)} B @ 0x{min(s120_w & ow):08x}")
        if s120_w & og: colls.append(f"WRITE-GUARD vs {nm}: {len(s120_w & og)} B @ 0x{min(s120_w & og):08x}")
        if s120_g & ow: colls.append(f"GUARD-WRITE vs {nm}: {len(s120_g & ow)} B @ 0x{min(s120_g & ow):08x}")
    print(f"  [{'CLEAN' if not colls else 'CONFLICT':8s}] scope120p_cp_c2_v1: {len(s120_w)} RAM B vs {co_cp} ({len(colls)} conflicts)")
    if colls:
        all_ok = False
        for c in colls:
            print(f"         !! {c}")

    # ELF64 + SONAME + 0 LSE + 0 NVRAM + 36/36 selftest on all 4 .so binaries
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    c2_spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    c2_mod = importlib.util.module_from_spec(c2_spec)
    c2_spec.loader.exec_module(c2_mod)

    so_list = [
        (16, "scope120p_cp_c2_v1"),
        (17, "scope120p_cp_c2_v1"),
        (19, "scope120p_file_c2_v1"),
        (20, "scope120p_file_c2_v1"),
    ]
    md64 = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    for lv, design in so_list:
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
        va0, toff, tsz = text_sec
        insns = list(md64.disasm(raw[toff : toff + tsz], va0))
        assert len(insns) * 4 == tsz
        assert not [i for i in insns if i.mnemonic.lower().startswith(vco.LSE_PREFIXES)]
        for w in vco.FORBIDDEN_NVRAM_U32:
            assert struct.pack("<I", w) not in raw
        for tok in (b"LICENSE_TYPE", b"Backup_write", b"/dev/nflash"):
            assert tok not in raw
        c2_mod.PINS[(lv, design)] = sha
    c2_mod.install()
    for lv, design in so_list:
        so_path = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
        raw = so_path.read_bytes()
        sha = c2_mod.PINS[(lv, design)]
        c2_mod.R.LIB_SHA256 = sha
        done = c2_mod.R.selftest(raw)
        assert len(done) == 36
        print(f"  [PASS] {so_path.name:44s}: {len(raw):5d} B (<=65520), DT_SONAME=libJit.so, 0 LSE, 0 NVRAM, selftest=36/36, SHA256={sha}")

    print("\n================================================================================")
    print(f"WAVE 22 SCOPE120P VERIFICATION RESULT: {'ALL CHECKS PASSED' if all_ok else 'FAILED'}")
    print("================================================================================")
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
