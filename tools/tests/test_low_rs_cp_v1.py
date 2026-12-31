#!/usr/bin/env python3
"""Comprehensive ARMv7-R Behavioral, Silicon Oracle A-P, Live-Toggle, Co-Residency & Dual-Kit
Test Suite for Wave 46 low_rs_cp_c2_v1 (Zero-Crop FF 4K 9.75 ms + FF HD 6.50 ms).

Run with:
  python -B tools/tests/test_low_rs_cp_v1.py
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import struct
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILDERS_DIR = REPO_ROOT / "tools" / "builders"
if str(BUILDERS_DIR) not in sys.path:
    sys.path.insert(0, str(BUILDERS_DIR))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402
import build_low_rs_cp_v1 as blrs  # noqa: E402

DESIGN      = "low_rs_cp_c2_v1"
LRS_REG_VA  = 0x00117000
LRS_REG_OFF = 0x4C525330  # 'LRS0'
LRS_REG_ON  = 0x4C525331  # 'LRS1'
LRS_ALIAS   = 0x46460001  # ff60p_menu compat alias
LRS_STATE   = 0x00117140
LRS_ZPD     = 0x00117400


def parse_expected_words(path: Path) -> list[tuple[int, bytes, bytes]]:
    txt = path.read_text(encoding="utf-8")
    m = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    assert m, f"ram_words[] not found in {path}"
    out = []
    for mm in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}", m.group(1)):
        va = int(mm.group(1), 16)
        ob = bytes(int(x, 0) for x in mm.group(2).split(","))
        nb = bytes(int(x, 0) for x in mm.group(3).split(","))
        out.append((va, ob, nb))
    return out


class TestLowRsCpV1(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.base_ram, cls.base_meta = co.build_base_cp_ram()
        cls.des_path = _paths.DESIGNS_DIR / f"{DESIGN}.json"
        cls.hdr_path = _paths.HELPER_DIR / f"expected_words_{DESIGN}.h"
        cls.doc = json.loads(cls.des_path.read_text(encoding="utf-8"))
        cls.sites = cls.doc["sites"]
        cls.hdr_words = parse_expected_words(cls.hdr_path)

    def _make_sim(self, reg_val: int = LRS_REG_OFF) -> co.ARMv7ROracleSim:
        ram = bytearray(self.base_ram)
        for s in self.sites:
            va = int(s["ram_address"], 16)
            nb = bytes.fromhex(s["new"])
            ram[va - co.CP_BASE : va - co.CP_BASE + len(nb)] = nb
        sim = co.ARMv7ROracleSim(ram)
        sim.write_u32(LRS_REG_VA, reg_val)
        # Seed MCLK=72 MHz table pointer at dp+0x18 so BuildRec computes exact Q8 us ReadoutDuration!
        dp = self.base_meta["drv_param_va"]
        imx = self.base_meta["ctrl_va"]
        mclk_va = 0x02611800
        sim.write_bytes_raw(mclk_va, struct.pack("<HHHH", 0, 72, 0, 0))
        sim.write_u32(dp + 0x18, mclk_va)
        sim.write_u32(imx + 0x684, dp)
        return sim

    def test_01_cave_bounds_wake_heal_receipt_and_header_match(self):
        """RX cave strictly < 0x00C2FD80, Wake-Heal receipt strictly zero, header matches JSON."""
        self.assertEqual(len(self.hdr_words), len(self.sites))
        rx_vas = []
        for (hva, hob, hnb), s in zip(self.hdr_words, self.sites):
            sva = int(s["ram_address"], 16)
            self.assertEqual(hva, sva)
            self.assertEqual(hob.hex(), s["old"])
            self.assertEqual(hnb.hex(), s["new"])
            # Strictly no writes in Wake-Heal receipt 0x00117380..0x001173BF
            self.assertFalse(0x00117380 <= hva < 0x001173C0, f"Wake-Heal receipt hit @ 0x{hva:08x}")
            # Strictly no writes past 0x00C2FD80 (leaves 0x00C2FD80..0x00C2FEFF for @rs-gyro-isp/af_spot/evffill)
            self.assertFalse(0x00C2FD80 <= hva < 0x00C30000, f"RX cave overrun @ 0x{hva:08x}")
            # Strictly 0 BKID mirror writes (0x01a00000..0x01b00000)
            self.assertFalse(0x01A00000 <= hva < 0x01B00000, f"Forbidden BKID write @ 0x{hva:08x}")
            if 0x00C2F400 <= hva < 0x00C2FD80:
                rx_vas.append(hva)
        self.assertTrue(rx_vas)
        self.assertEqual(min(rx_vas), 0x00C2F400)
        self.assertLess(max(rx_vas) + 4, 0x00C2FD80)
        # Default mailbox value in header MUST be OFF ('LRS0')
        reg_entries = [nb for va, _, nb in self.hdr_words if va == LRS_REG_VA]
        self.assertEqual(reg_entries, [struct.pack("<I", LRS_REG_OFF)])

    def test_02_default_off_and_failsafe_invalid_magics_are_stock(self):
        """'LRS0', 0x00000000, 0x46460000, and garbage values all fail-safe to 100% stock Sony readout."""
        dp = self.base_meta["drv_param_va"]
        stock_recs = self.base_meta["stock_recs"]
        for magic in (LRS_REG_OFF, 0x00000000, 0x46460000, 0xDEADBEEF, 0x4C525339):
            sim = self._make_sim(reg_val=magic)
            for mid, idx, exp_ms in ((0x08C0, 10, 0x10), (0x0880, 9, 0x10), (0x0821, 23, 0x15), (0x0B20, 12, 0x12), (0x0BC0, 13, 0x12)):
                sim.call(0x0098C806, r0=0, r1=idx, r2=0)
                self.assertEqual(sim.read_u8(0x011F82D6), exp_ms, f"magic={magic:#x} mid={mid:#x} SPI MS mismatch")
                rec_ptr = sim.call(0x0098CD86, r0=dp, r1=idx, r2=0)
                self.assertEqual(rec_ptr, stock_recs + idx * 0x170, f"magic={magic:#x} mid={mid:#x} not stock rec")
            self.assertEqual(sim.call(0x0098B072, r0=0x0821), 1, f"magic={magic:#x} 0x0821 must stay APS-C stock")

    def test_03_buildrec_rtmd_readout_duration_and_lrs_on_alias(self):
        """Verify exact Sony BuildRec rec+0xE8 (Q8 us) ReadoutDuration across ALL 5 modes for 'LRS1' & 0x46460001 alias."""
        dp = self.base_meta["drv_param_va"]
        imx = self.base_meta["ctrl_va"]
        for magic in (LRS_REG_ON, LRS_ALIAS):
            sim = self._make_sim(reg_val=magic)
            expected = [
                # (mid, idx, is_pal, exp_ms, exp_act_h, exp_tro_ms, exp_zpd, exp_cc_in_ram)
                (0x08C0, 10, 0, 0x08, 1972,  9.7915, 2, True),
                (0x0880,  9, 1, 0x08, 1972,  9.7619, 2, True),
                (0x0880,  9, 0, 0x08, 1972,  9.7509, 2, True),
                (0x0821, 23, 0, 0x08, 1972,  9.7509, 2, True),
                (0x0821, 23, 1, 0x08, 1972,  9.7619, 2, True),
                (0x0B20, 12, 0, 0x13, 1314,  6.4973, 4, False),
                (0x0B20, 12, 1, 0x13, 1314,  6.5050, 4, False),
                (0x0BC0, 13, 0, 0x13, 1314,  6.5244, 4, False),
            ]
            for mid, idx, is_pal, exp_ms, exp_h, exp_tro, exp_zpd, cc_in_ram in expected:
                sim.write_bytes_raw(dp + 0x0C, bytes([is_pal]))
                sim.write_bytes_raw(imx + 0x667, bytes([is_pal]))
                sim.call(0x0098C806, r0=0, r1=idx, r2=0)
                self.assertEqual(sim.read_u8(0x011F82D6), exp_ms)
                # Verify 8-lane SLVS-EC triplet (0, 3, 0) on every active Low-RS mode!
                self.assertEqual(
                    (sim.read_u8(0x011F845E), sim.read_u8(0x011F8672), sim.read_u8(0x011F86A6)),
                    (0x00, 0x03, 0x00),
                )
                rec_ptr = sim.call(0x0098CD86, r0=dp, r1=idx, r2=0)
                self.assertTrue(0x00118000 <= rec_ptr < 0x00118800, f"Unexpected rec_ptr {rec_ptr:#x}")
                self.assertEqual(sim.read_u16(rec_ptr + 0x66), exp_h)
                tro_ms = sim.read_u32(rec_ptr + 0xE8) / 256000.0
                self.assertAlmostEqual(tro_ms, exp_tro, delta=0.002, msg=f"mid={mid:#x} pal={is_pal} BuildRec T_ro")
                # Check ZPD_OPB
                zoff = {9: 0x54, 10: 0x5C, 23: 0xC4, 12: 0x6C, 13: 0x74}[idx]
                self.assertEqual(sim.read_u16(LRS_ZPD + zoff), exp_zpd)
                # Check CamCore Head L (and R for 4K) vs stock 0x00D5AAF8 (2160x1218 EIS-ready) for HD!
                req = 0x02610980
                if cc_in_ram:
                    sim.write_bytes_raw(req, struct.pack("<IIII", mid, 0, 0x0E, 0))
                    cc_l = sim.call(0x002731F8, r0=req)
                    sim.write_bytes_raw(req, struct.pack("<IIII", mid, 0, 0x1A, 0))
                    cc_r = sim.call(0x002731F8, r0=req)
                    self.assertEqual(cc_l, 0x00118800)
                    self.assertEqual(cc_r, 0x00118800 + 3000)
                    sim.write_bytes_raw(req, struct.pack("<IIBBH", mid, 0, 0, 0, 0))
                    self.assertEqual(sim.call(0x002736B8, r0=req), 0x00118800 + 6000)
                    sim.write_bytes_raw(req, struct.pack("<IIBBH", mid, 0, 0, 0, 1))
                    self.assertEqual(sim.call(0x002736B8, r0=req), 0x00118800 + 6624)
                else:
                    sim.write_bytes_raw(req, struct.pack("<IIII", mid, 0, 3, 0))
                    self.assertEqual(sim.call(0x002731F8, r0=req), 0x00D5AAF8)
                    sim.write_bytes_raw(req, struct.pack("<IIBBH", mid, 0, 0, 0, 0))
                    self.assertEqual(sim.call(0x002736B8, r0=req), 0x00D6C240)
                # Check DfeCoreCtrl_GetPtr & Get
                mva = 0x026109C0
                out24 = 0x026109E0
                sim.write_u32(mva, mid)
                dfe_p = sim.call(0x00874094, r0=0, r1=0, r2=mva)
                self.assertTrue(0x00117BA0 <= dfe_p < 0x00117C20)
                self.assertEqual(sim.read_u32(dfe_p), rec_ptr)
                self.assertEqual(sim.call(0x00873FB0, r0=0, r1=0, r2=mva, r3=out24), 0)
                self.assertEqual(sim.read_u32(out24), rec_ptr)
            # is_apsc(0x0821) MUST return 0 (Full-Frame!) when ON && in_5060p==1
            self.assertEqual(sim.call(0x0098B072, r0=0x0821), 0)

    def test_04_live_same_mode_off_on_off_maintick_protocol(self):
        """Exercise real MainTick SlvsecHold -> SlvsecRestart -> vt1c pad sync -> 2-tick ON->OFF drain."""
        dp = self.base_meta["drv_param_va"]
        imx = self.base_meta["ctrl_va"]
        stock_recs = self.base_meta["stock_recs"]

        for mid, idx, stock_ms, lrs_ms, stock_zpd, lrs_zpd in (
            (0x08C0, 10, 0x10, 0x08, 3, 2),
            (0x0880,  9, 0x10, 0x08, 3, 2),
            (0x0821, 23, 0x15, 0x08, 7, 2),
            (0x0B20, 12, 0x12, 0x13, 4, 4),
        ):
            sim = self._make_sim(reg_val=LRS_REG_OFF)
            # Enter mode in steady state (m0 == m1 == m2 == mid, stock WriteSpi ran)
            sim.write_bytes_raw(imx + 0x534, struct.pack("<III", mid, mid, mid))
            sim.write_bytes_raw(imx + 0x681, b"\x00")
            sim.call(0x0098C806, r0=0, r1=idx, r2=0)
            self.assertEqual(sim.read_u8(0x011F82D6), stock_ms)
            self.assertEqual(sim.call(0x0098D6C6, r0=imx), 0)
            self.assertEqual(sim.call(0x0098D6D8, r0=imx), 0)

            # LIVE TOGGLE: OFF -> ON (no mode switch!)
            sim.write_u32(LRS_REG_VA, LRS_REG_ON)
            # Frame N: SlvsecHold loads Low-RS SPI, pulses nocache=1, holds SLVS-EC (returns 1)
            self.assertEqual(sim.call(0x0098D6C6, r0=imx), 1)
            self.assertEqual(sim.read_u8(0x011F82D6), lrs_ms)
            self.assertEqual(sim.read_u8(0x01210F4A), 1)
            zoff = {9: 0x54, 10: 0x5C, 23: 0xC4, 12: 0x6C}[idx]
            self.assertEqual(sim.read_u16(LRS_ZPD + zoff), lrs_zpd)
            # Frame N+1: SlvsecRestart returns 1, vt1c serves Low-RS rec (pad=0x40!)
            self.assertEqual(sim.call(0x0098D6D8, r0=imx), 1)
            rec_on = sim.call(0x0098CD9E, r0=dp, r1=idx, r2=0)
            self.assertTrue(0x00118000 <= rec_on < 0x00118800)
            # Steady-state ticks: nocache auto-clears to 0 within 4 ticks, hold/restart stay 0
            for _ in range(5):
                self.assertEqual(sim.call(0x0098D6C6, r0=imx), 0)
                self.assertEqual(sim.call(0x0098D6D8, r0=imx), 0)
            self.assertEqual(sim.read_u8(0x01210F4A), 0)

            # LIVE TOGGLE: ON -> OFF (no mode switch!)
            sim.write_u32(LRS_REG_VA, LRS_REG_OFF)
            # Frame N: SlvsecHold restores stock SPI, arms camcore_pending_sync=2, returns 1 (HOLD)
            self.assertEqual(sim.call(0x0098D6C6, r0=imx), 1)
            self.assertEqual(sim.read_u8(0x011F82D6), stock_ms)
            # vt1c IMMEDIATELY returns stock rec (matching live stock SPI!) for Frame N+1 UpdateSlvsec!
            self.assertEqual(sim.call(0x0098CD9E, r0=dp, r1=idx, r2=0), stock_recs + idx * 0x170)
            # Frame N+1: SlvsecRestart returns 1
            self.assertEqual(sim.call(0x0098D6D8, r0=imx), 1)
            # Drain 2 camcore_pending_sync ticks -> restores active_tag=STOCK & ZPD=stock_zpd!
            self.assertEqual(sim.call(0x0098D6C6, r0=imx), 0)
            self.assertEqual(sim.call(0x0098D6C6, r0=imx), 0)
            self.assertEqual(sim.read_u16(LRS_ZPD + zoff), stock_zpd)
            self.assertEqual(sim.call(0x0098CD86, r0=dp, r1=idx, r2=0), stock_recs + idx * 0x170)

    def _run_hook_to(self, sim: co.ARMv7ROracleSim, start_va: int, stop_va: int,
                     r0: int = 0x11111111, r2: int = 0x22222222, r3: int = 0x33333333,
                     r12: int = 0xCCCCCCCC) -> None:
        sim.regs[0] = r0
        sim.regs[1] = 0xDEAD0001
        sim.regs[2] = r2
        sim.regs[3] = r3
        sim.regs[6] = 0xDEAD0006
        sim.regs[12] = r12
        sim.regs[13] = 0x027F0000
        sim.regs[14] = 0x00108001
        sim.regs[15] = start_va
        sim.thumb = True
        sim.it_conds.clear()
        for _ in range(256):
            if sim.regs[15] == stop_va:
                return
            sim.step()
        self.fail(f"Hook @ 0x{start_va:08x} did not reach stop_va 0x{stop_va:08x} (pc=0x{sim.regs[15]:08x})")

    def test_05_apsc_25p_30p_and_unmanaged_modes_isolation(self):
        """Real selector hooks (tramp_sel_25p/50p_a/b), APS-C 4K 25/30p isolation & unmanaged modes stay 100% Stock."""
        dp = self.base_meta["drv_param_va"]
        stock_recs = self.base_meta["stock_recs"]
        sim = self._make_sim(reg_val=LRS_REG_ON)

        # Execute ALL FOUR real hooked selector sites in ARMv7-R sim & verify register preservation + in_5060p!
        for hook_va, exp_in5060 in (
            (0x004C01CC, 0),  # tramp_sel_25p_a
            (0x00B29B5C, 1),  # tramp_sel_50p_a
            (0x004C02A4, 0),  # tramp_sel_25p_b
            (0x00B29B70, 1),  # tramp_sel_50p_b
        ):
            self._run_hook_to(sim, hook_va, hook_va + 8)
            self.assertEqual(sim.regs[1], 0x0821, f"hook 0x{hook_va:08x} must restore r1=0x0821")
            self.assertEqual(sim.regs[6], 0x0821, f"hook 0x{hook_va:08x} must restore r6=0x0821")
            self.assertEqual(sim.regs[0], 0x11111111, f"hook 0x{hook_va:08x} clobbered r0")
            self.assertEqual(sim.regs[2], 0x22222222, f"hook 0x{hook_va:08x} clobbered r2")
            self.assertEqual(sim.regs[3], 0x33333333, f"hook 0x{hook_va:08x} clobbered r3")
            self.assertEqual(sim.regs[12], 0xCCCCCCCC, f"hook 0x{hook_va:08x} clobbered ip")
            self.assertEqual(sim.read_u8(LRS_STATE + 0xA8), exp_in5060, f"hook 0x{hook_va:08x} in_5060p mismatch")

        # Enter APS-C 25p/30p via real Selector_25p_30p hook -> stays 100% Stock (MS=0x15, ZPD=7, is_apsc=1)!
        self._run_hook_to(sim, 0x004C01CC, 0x004C01D4)
        self.assertEqual(sim.call(0x0098B072, r0=0x0821), 1, "APS-C 25/30p 0x0821 must stay is_apsc=1")
        sim.call(0x0098C806, r0=0, r1=23, r2=0)
        self.assertEqual(sim.read_u8(0x011F82D6), 0x15, "APS-C 25/30p 0x0821 must use stock MS=0x15")
        self.assertEqual(sim.read_u16(LRS_ZPD + 0xC4), 7, "APS-C 25/30p 0x0821 must keep stock ZPD=7")
        self.assertEqual(sim.call(0x0098CD86, r0=dp, r1=23, r2=0), stock_recs + 23 * 0x170)

        # Switch APS-C 25/30p -> FF 50/60p via real Selector_50p_60p hook!
        # Must flip is_apsc=0 immediately, signal IsColChanged(23,23)=1, and re-arm WriteSpi(23) to MS=0x08!
        self._run_hook_to(sim, 0x00B29B5C, 0x00B29B64)
        self.assertEqual(sim.call(0x0098B072, r0=0x0821), 0, "FF 50/60p 0x0821 must return is_apsc=0")
        p_idx = 0x02611900
        sim.write_bytes_raw(p_idx, bytes([23, 23]))
        self.assertEqual(sim.call(0x0098CA4C, r0=0, r1=p_idx, r2=p_idx + 1), 1, "APS-C 30p -> FF 60p must set IsColChanged=1")
        sim.call(0x0098C806, r0=0, r1=23, r2=0)
        self.assertEqual(sim.read_u8(0x011F82D6), 0x08, "FF 50/60p 0x0821 must program MS=0x08")
        self.assertEqual(sim.read_u16(LRS_ZPD + 0xC4), 2, "FF 50/60p 0x0821 must program ZPD=2")

        # Unmanaged modes stay 100% stock even while 'LRS1' is active
        for mid, idx, exp_ms in ((0x08C1, 24, 0x15), (0x0AE0, 11, 0x13), (0x5002, 5, 0x08), (0xA000, 7, 0x01)):
            sim.call(0x0098C806, r0=0, r1=idx, r2=0)
            self.assertEqual(sim.read_u8(0x011F82D6), exp_ms, f"Unmanaged {mid:#x} SPI corrupted")
            self.assertEqual(sim.call(0x0098CD86, r0=dp, r1=idx, r2=0), stock_recs + idx * 0x170)

    def test_06_zero_collision_with_lab_cp_peers_and_dual_kit_parity(self):
        """Verify 0 CP byte collisions with all Lab co-resident CP peers + byte-identical dual-kit deploy."""
        lrs_addrs = {va for va, _, _ in self.hdr_words}
        for peer in (
            "expected_words_evffill_c2_v1.h",
            "expected_words_lcdfill_c2_v2.h",
            "expected_words_focusmap_og_c2_v1.h",
            "expected_words_xpan_cp_c2_v1.h",
            "expected_words_cineei_cp_c2_v1.h",
            "expected_words_af_spot_custom_cp_c2_v1.h",
        ):
            p = _paths.HELPER_DIR / peer
            if not p.is_file():
                continue
            p_addrs = {va for va, _, _ in parse_expected_words(p)}
            overlap = lrs_addrs & p_addrs
            self.assertEqual(overlap, set(), f"Collision with {peer}: {[hex(x) for x in sorted(overlap)]}")

        # Also check @rs-gyro-isp peer if already deployed in helper/
        for cand in ("expected_words_rs_gyro_rtmd_cp_c2_v1.h", "expected_ram_rs_gyro_rtmd_cp_c2_v1.h"):
            p = _paths.HELPER_DIR / cand
            if p.is_file():
                p_addrs = {va for va, _, _ in parse_expected_words(p)}
                overlap = lrs_addrs & p_addrs
                self.assertEqual(overlap, set(), f"Collision with {cand}: {[hex(x) for x in sorted(overlap)]}")

        # Dual-kit byte-identical parity check (when default workspace has both sibling kits)
        if not os.environ.get("A7CII_OUT_C2") and not os.environ.get("A7CII_HELPER_DIR"):
            test_ct6 = _paths.MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
            kit_ct6  = _paths.MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
            if test_ct6.is_dir() and kit_ct6.is_dir():
                for rel in (
                    f"helper/expected_words_{DESIGN}.h",
                    f"helper_c2/libJit_c2_level16_{DESIGN}.so",
                    f"helper_c2/libJit_c2_level17_{DESIGN}.so",
                ):
                    a = (test_ct6 / rel).read_bytes()
                    b = (kit_ct6  / rel).read_bytes()
                    self.assertEqual(hashlib.sha256(a).hexdigest(), hashlib.sha256(b).hexdigest(), f"Dual-kit mismatch: {rel}")

    def test_07_wake_heal_zero_scratch_self_heal(self):
        """Simulate Wake-Heal Lab suspend/wake zeroing 0x00118000..0x0011CEFF while cc_unpacked=1 & synced_key[*] survive."""
        dp = self.base_meta["drv_param_va"]
        sim = self._make_sim(reg_val=LRS_REG_ON)
        req_cc  = 0x02611940
        req_zaf = 0x02611960

        # 1. Pre-sleep: run 4K 0x08C0 -> unpacks LRS_ADDR_CC_4K (0x00118800..0x0011A450) & builds shadow rec!
        sim.call(0x0098C806, r0=0, r1=10, r2=0)
        sim.write_bytes_raw(req_cc, struct.pack("<IIIH", 0x08C0, 0, 0x0E, 0))
        cc_l_pre = sim.call(0x002731F8, r0=req_cc)
        self.assertEqual(cc_l_pre, 0x00118800)
        self.assertEqual(sim.read_u8(LRS_STATE + 0xA9), 1, "cc_unpacked must be 1 after first unpack")
        self.assertEqual(sim.read_u32(0x00118804), 0x09360878, "cc_4k_l[1] sentinel mismatch")
        pre_cc_blob = bytes(sim.ram[0x00118800 - co.CP_BASE : (0x00118800 + 7248) - co.CP_BASE])
        rec_pre = sim.call(0x0098CD86, r0=dp, r1=10, r2=0)
        self.assertEqual(sim.read_u16(rec_pre + 0x66), 1972)

        # 2. Switch to Stills (idx=7) -> Wake-Heal Lab snapshots 0x00117000..0x0011737F with cc_unpacked=1!
        sim.call(0x0098C806, r0=0, r1=7, r2=0)
        self.assertEqual(sim.read_u8(LRS_STATE + 0xA9), 1)

        # 3. Simulate suspend-to-RAM CP cold-boot + Wake-Heal restore:
        #    0x00118000..0x0011CEFF (skipped scratch) is completely zeroed, while cc_unpacked=1 & synced_key[*] remain!
        sim.ram[0x00118000 - co.CP_BASE : 0x0011CF00 - co.CP_BASE] = b"\x00" * (0x0011CF00 - 0x00118000)
        self.assertEqual(sim.read_u32(0x00118804), 0)
        self.assertEqual(sim.read_u16(rec_pre + 0x66), 0)
        self.assertEqual(sim.read_u8(LRS_STATE + 0xA9), 1)

        # 4. Re-enter Movie 4K 0x08C0 -> BOTH lrs_get_cc (CamCore+ZAF) and lrs_sync_shadow MUST self-heal byte-identically!
        sim.call(0x0098C806, r0=0, r1=10, r2=0)
        cc_l_post = sim.call(0x002731F8, r0=req_cc)
        self.assertEqual(cc_l_post, 0x00118800)
        self.assertEqual(sim.read_u32(0x00118804), 0x09360878, "Post-wake lrs_get_cc failed to re-unpack cc_4k!")
        post_cc_blob = bytes(sim.ram[0x00118800 - co.CP_BASE : (0x00118800 + 7248) - co.CP_BASE])
        self.assertEqual(post_cc_blob, pre_cc_blob, "Post-wake unpacked CamCore+ZAF tables differ from pre-sleep!")

        # Also verify ZAF ALT path returns exact pointer after self-heal
        sim.write_bytes_raw(req_zaf, struct.pack("<IIHB", 0x08C0, 0, 0, 1))
        self.assertEqual(sim.call(0x002736B8, r0=req_zaf), 0x00118800 + 6624)

        # And verify vt18 shadow rec self-heals with exact active_h=1972 & ReadoutDuration=9.7915 ms!
        rec_post = sim.call(0x0098CD86, r0=dp, r1=10, r2=0)
        self.assertEqual(sim.read_u16(rec_post + 0x66), 1972)
        self.assertAlmostEqual(sim.read_u32(rec_post + 0xE8) / 256000.0, 9.7915, places=3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
