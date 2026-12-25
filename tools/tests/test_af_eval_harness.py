#!/usr/bin/env python3
"""Offline deterministic unit & regression tests for tools/af_bench/af_eval_harness.py.

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "tools" / "af_bench"))

import af_eval_harness as H  # noqa: E402


class TestAfEvalHarness(unittest.TestCase):
    def test_default_benchmark_suite_all_pass_and_deterministic(self):
        rep1 = H.run_benchmark_suite()
        rep2 = H.run_benchmark_suite()
        self.assertEqual(rep1, rep2, "Benchmark suite must be 100% deterministic")
        self.assertTrue(rep1["all_pass"])
        self.assertEqual(len(rep1["scenarios"]), 5)

        by_name = {r["scenario"]: r for r in rep1["scenarios"]}

        # 1. Low-light MST 8-10 portrait: lock retention higher, BG jumps slashed, AE over-lift < 0.15 EV, hunt blocked
        ll = by_name["low_light_mst8_10_dark_skin_portrait"]
        self.assertTrue(ll["pass"])
        self.assertGreater(ll["af_pro"]["lock_retention_pct"], ll["stock"]["lock_retention_pct"])
        self.assertLess(ll["af_pro"]["false_bg_jumps"], ll["stock"]["false_bg_jumps"])
        self.assertGreater(ll["stock"]["dark_skin_ae_overlift_ev"], 1.0)
        self.assertLess(ll["af_pro"]["dark_skin_ae_overlift_ev"], 0.15)
        self.assertLess(ll["af_pro"]["focus_hunt_oscillations"], ll["stock"]["focus_hunt_oscillations"])

        # 2. Mixed-complexion two-shot: Face-AE over-lift eliminated (<0.12 EV) & zero false window jumps
        mx = by_name["mixed_complexion_two_shot"]
        self.assertTrue(mx["pass"])
        self.assertEqual(mx["af_pro"]["false_bg_jumps"], 0)
        self.assertLess(mx["af_pro"]["dark_skin_ae_overlift_ev"], 0.12)

        # 3. Fast lateral pan with 0.8s occlusion: smooth pan untouched, BG jumps cut, faster re-acq
        pan = by_name["fast_lateral_pan_occlusion_08s"]
        self.assertTrue(pan["pass"])
        self.assertLess(pan["af_pro"]["false_bg_jumps"], pan["stock"]["false_bg_jumps"])
        self.assertLessEqual(pan["af_pro"]["reacq_latency_frames"], pan["stock"]["reacq_latency_frames"])
        self.assertEqual(pan["af_pro"]["lock_retention_pct"], 100.0)

        # 4. Foreground walk-through distractor: lens-encoder depth-snap guard rejects 2.4m -> 0.85m snap!
        fg = by_name["foreground_walkthrough_distractor"]
        self.assertTrue(fg["pass"])
        self.assertEqual(fg["af_pro"]["false_bg_jumps"], 0)
        self.assertGreaterEqual(fg["af_pro"]["dist_guard_hits"], 1)
        self.assertLess(fg["af_pro"]["reacq_latency_frames"], fg["stock"]["reacq_latency_frames"])

        # 5. 180-deg inverted overhead framing: jitter tolerated (0 spurious holds), far distractor blocked
        inv = by_name["inverted_180_overhead_framing"]
        self.assertTrue(inv["pass"])
        self.assertEqual(inv["af_pro"]["false_bg_jumps"], 0)
        self.assertEqual(inv["af_pro"]["hold_events"], 1)

    def test_clip_loaders_jsonl_csv_and_ppm(self):
        with tempfile.TemporaryDirectory() as td_s:
            td = Path(td_s)
            # JSONL clip
            jl = td / "sample.jsonl"
            jl.write_text(
                "\n".join(
                    json.dumps({
                        "frame_idx": i, "now_ms": i * 40, "gt_visible": True,
                        "gt_x": 320, "gt_y": 240, "gt_dist_mm": 2000,
                        "mst_band": 9, "det_x": 320, "det_y": 240, "det_side": 80,
                        "raw_dist_mm": 2000, "stock_face_ae_overlift_ev": 1.1,
                    })
                    for i in range(12)
                ) + "\n",
                encoding="utf-8",
            )
            ev_jl = H.load_telemetry_clip(jl)
            self.assertEqual(len(ev_jl), 12)
            m_jl = H.evaluate_sequence("jl", ev_jl, H.AFPR_ROW_MELANIN_AE)
            self.assertEqual(m_jl.lock_retention_pct, 100.0)
            self.assertLess(m_jl.dark_skin_ae_overlift_ev, 0.12)

            # CSV clip
            cs = td / "sample.csv"
            cs.write_text(
                "frame_idx,now_ms,gt_visible,gt_x,gt_y,gt_dist_mm,mst_band,det_x,det_y,det_side,raw_dist_mm,stock_face_ae_overlift_ev\n"
                "0,0,1,320,240,2000,8,320,240,80,2000,0.9\n"
                "1,40,1,320,240,2000,8,322,240,80,2000,0.9\n",
                encoding="utf-8",
            )
            ev_cs = H.load_telemetry_clip(cs)
            self.assertEqual(len(ev_cs), 2)

            # P6 PPM frame sequence
            fdir = td / "frames"
            fdir.mkdir()
            for i in range(4):
                pix = bytes([160, 120, 90] * (16 * 12))
                (fdir / f"frame_{i:03d}.ppm").write_bytes(b"P6\n16 12\n255\n" + pix)
            ev_ppm = H.load_ppm_frame_sequence(fdir)
            self.assertEqual(len(ev_ppm), 4)
            self.assertFalse(ev_ppm[0].det_lost)

            # CLI JSON + Markdown export
            jo = td / "out.json"
            mo = td / "out.md"
            rc = H.main(["--suite", "default", "--json-out", str(jo), "--md-out", str(mo)])
            self.assertEqual(rc, 0)
            parsed = json.loads(jo.read_text(encoding="utf-8"))
            self.assertTrue(parsed["all_pass"])
            md_txt = mo.read_text(encoding="utf-8")
            self.assertIn("low_light_mst8_10_dark_skin_portrait", md_txt)
            self.assertIn("PASS", md_txt)


if __name__ == "__main__":
    unittest.main(verbosity=2)
