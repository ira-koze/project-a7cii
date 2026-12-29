#!/usr/bin/env python3
"""Unit & integration test suite for Project a7C II Forensics Doctor (`forensics_analyzer.py`).

Uses 100% clean-room, anonymized fixtures derived from real Ver. 2.01 CT6 readcheck,
AVCAM_ULOG, klog, dump_wave10_telemetry, SLATE.JSON, and Studio Hub log layouts.
Zero real camera serial numbers, zero personal usernames/paths, zero binary payloads.
"""
from __future__ import annotations

import json
from pathlib import Path
import sys
import tempfile
import unittest

TOOLS_DIR = Path(__file__).resolve().parents[1]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import forensics_analyzer as FA  # noqa: E402


def _make_wake_heal_words(
    *,
    ticks: int = 8639,
    wake_triggers: int = 1,
    probe_attempts: int = 2,
    heal_ok_cnt: int = 1,
    heal_fail_cnt: int = 0,
    last_err: int = 0,
    heal_pending: int = 0,
    icache_receipt: int = 11,
    last_heal_ms: int = 911,
    l16_spans_wrote: int = 92,
    icache_step: int = 10,
    icache_fn_rb: int = 0x00BEF5C3,
    icache_stub_rb: int = 1,
    dmm_used: int = 1,
    dmm_final_rb: int = 0x00BEF5C3,
    dmm_success: int = 1,
) -> str:
    w = [0] * 104
    w[0] = ticks
    w[1] = wake_triggers
    w[2] = probe_attempts
    w[5] = heal_ok_cnt
    w[6] = heal_fail_cnt
    w[7] = last_err
    w[8] = heal_pending
    w[10] = icache_receipt
    w[18] = last_heal_ms
    w[26] = l16_spans_wrote
    w[40] = icache_step
    w[44] = icache_fn_rb
    w[47] = icache_stub_rb
    w[80] = dmm_used
    w[94] = dmm_final_rb
    w[96] = dmm_success
    hex_str = " ".join(f"0x{x:02x}" for x in w)
    return (
        "readcheck 1 level 36\n"
        "euid 0\n"
        "== level 36: check (read-only) the sites of cp_wake_heal_c2_v1 in appFw.so\n"
        f"data words: {hex_str}\n"
        "== level 36 verdict: APPLIED: every site holds the design's bytes\n"
    )


class TestForensicsSignatures(unittest.TestCase):
    def test_01_proxy_on_avcam_ulog_crash_and_escalation(self) -> None:
        raw_dump = (
            b"readcheck 1 level 9\n"
            b"== file /proc/version\n"
            b"Linux version 4.9.337-scel+ (build@host) #1 SMP PREEMPT Sat Oct 11 04:09:59 JST 2025\n"
            b"== klog raw (256 B)\n"
            b"[    0.000000] WARMBOOT\n"
            b"[    0.012000] magic wrong nbit: 20(0x00000000)\n"
            b"[    1.120000] cnflasha6: Volume was not properly unmounted\n"
            b"== klog end\n"
            b"== AVCAM_ULOG raw (512 B)\n"
            b"\x00\x01\x02[STATE     ]mcMode = 0x06(ENC_PROXY)\x00\x00"
            b"[TSKVIDENC ][RcvINF]VIDEO_ENC_OPEN\x00\x00"
            b"[TSKVIDENC ] .stream_type = 0x14(XAVC_PROXY_AVC)\x00\x00"
            b"[ENCHANDLER]XAVC_PROXY_AVC coding_frame_rate:59_94 PROGRESSIVE QT6M w:1280 h:720\x00\x00"
            b"[ENCHANDLER]found CreateCh Table tbl_index:284 id:116100\x00\x00"
            b"[IMLCMNWRAP]Enc CreateCh Done iml_ch:1 cmn_ch:1 usecase:ENC_PROXY\x00\x00"
            b"== AVCAM_ULOG end\n"
        )
        rep = FA.analyze_inputs([("CT6_20261222T210042Z_rec_crash_diag/readcheck_result.txt", raw_dump)])
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertEqual(rep["overall_health"], "critical")
        self.assertIn("PROXY_ON_ENC_OPEN_CRASH", ids)
        self.assertEqual(ids["PROXY_ON_ENC_OPEN_CRASH"]["severity"], "critical")
        self.assertIn("Proxy Recording = Off", ids["PROXY_ON_ENC_OPEN_CRASH"]["remediation"])
        self.assertIn("HARD_REBOOT_WDT_DETECTED", ids)

    def test_02_wake_heal_healthy_and_failure_checks(self) -> None:
        # Healthy silicon-proven Wake-Heal capture (911 ms, 92 spans, dmm_success=1, 0x00bef5c3)
        ok_txt = _make_wake_heal_words()
        rep_ok = FA.analyze_text(ok_txt, "cp_wake_heal_c2_v1_readcheck_result.txt")
        ids_ok = {f["id"]: f for f in rep_ok["findings"]}
        self.assertEqual(rep_ok["overall_health"], "healthy")
        self.assertIn("WAKE_HEAL_HEALTHY", ids_ok)
        wh = rep_ok["metrics"]["wake_heal"]
        self.assertEqual(wh["last_heal_ms"], 911)
        self.assertEqual(wh["l16_spans_wrote"], 92)
        self.assertEqual(wh["dmm_success"], 1)
        self.assertEqual(wh["icache_fn_rb"], "0x00bef5c3")
        self.assertEqual(wh["heal_fail_cnt"], 0)

        # Failure case: WH_ERR_ICACHE_FLUSH (16), dmm_success=0, wrong icache_fn_rb, wrong spans
        bad_txt = _make_wake_heal_words(
            heal_ok_cnt=0,
            heal_fail_cnt=1,
            last_err=16,
            l16_spans_wrote=40,
            dmm_success=0,
            icache_fn_rb=0x00C2FF00,
        )
        rep_bad = FA.analyze_text(bad_txt, "cp_wake_heal_c2_v1_readcheck_result.txt")
        ids_bad = {f["id"]: f for f in rep_bad["findings"]}
        self.assertEqual(rep_bad["overall_health"], "critical")
        self.assertIn("WAKE_HEAL_FAILURE", ids_bad)
        self.assertIn("WH_ERR_ICACHE_FLUSH", ids_bad["WAKE_HEAL_FAILURE"]["summary"])
        self.assertIn("0x00bef5c3", ids_bad["WAKE_HEAL_FAILURE"]["summary"])
        self.assertIn("dmm_success=0", ids_bad["WAKE_HEAL_FAILURE"]["summary"])

        # Pending case (woke in Movie mode)
        pend_txt = _make_wake_heal_words(heal_ok_cnt=0, wake_triggers=0, heal_pending=1, l16_spans_wrote=0)
        rep_p = FA.analyze_text(pend_txt, "cp_wake_heal_c2_v1_readcheck_result.txt")
        self.assertIn("WAKE_HEAL_PENDING", {f["id"] for f in rep_p["findings"]})

    def test_03_dmyl_contention_and_dmm_fallback(self) -> None:
        log = (
            "== level 36: check (read-only) the sites of scope_osd_c2_v1 in appFw.so + libObj.so\n"
            "  scope telemetry: mode=1 shut=0 worker=2 clr=0 rseq=42 dseq=42 drawn=1 dmode=1 fidx=0 fmode=1 fwh=256x128 uird=0 err=0 stage=6\n"
            "  scope worker: cap=42 blit=42 dma_err=0 dcd_ref=0 vph=640x360 wl=1280 dcd=0 stride=1280 lock=1 sw=640 swl=1280 sid=0x0 sm=3 spawns=1 exits=0 dmm_ok=40 dmm_fail=2 cd=0\n"
            "  scope diag: dirty_n=100 swap_n=100 inact_n=0 rseq0_n=0 ob_fail=0 ob_fmt=1 ob_wh=640x480 vph_st=0 vph_phys=0x450000000 pt_rc=0 rec_p=0 wake=10\n"
            "  scope prc: src=2 prc=640x360 phys=0x450000000 cnt=100 mode=1 gate=0 cfail=0 wipes=0 rows=180\n"
            "  dmm_fast_used=35 dmm_fallback_used=5 dup_prc_skips=18 DMYL yield_releases=3 persistent_hits=30\n"
            "== level 36 verdict: APPLIED: every site holds the design's bytes\n"
        )
        rep = FA.analyze_text(log, "scope_osd_c2_v1_readcheck_result.txt")
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("DMYL_DMM_CONTENTION", ids)
        self.assertEqual(ids["DMYL_DMM_CONTENTION"]["severity"], "critical")
        self.assertEqual(ids["DMYL_DMM_CONTENTION"]["evidence"]["total_dmm_fail"], 2)
        self.assertEqual(ids["DMYL_DMM_CONTENTION"]["evidence"]["total_dmm_fallback"], 5)
        self.assertEqual(rep["metrics"]["dmyl"]["yield_releases"], 3)

    def test_04_cineei_tier1c_stock_boot_nvram_hazard(self) -> None:
        items = [
            (
                "rec_diag.txt",
                "appFw live state: sysmode=3 log_shoot=2 BaseSens=0xff\n",
            ),
            (
                "cineei_cp_c2_v1_readcheck_result.txt",
                "== level 36: check (read-only) the sites of cineei_cp_c2_v1 in cpapp\n"
                "== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n",
            ),
        ]
        rep = FA.analyze_inputs(items)
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("CINEEI_TIER1C_NVRAM_HAZARD", ids)
        self.assertEqual(ids["CINEEI_TIER1C_NVRAM_HAZARD"]["severity"], "critical")
        self.assertIn("Flexible ISO", ids["CINEEI_TIER1C_NVRAM_HAZARD"]["remediation"])

    def test_05_film_rolls_preflight_region_decoder(self) -> None:
        # Exact dw[15] = 0xE6100174 -> reg=6 (CC1 banks 8..15, base 0x01795000) +0x100 -> CP 0x01795100
        txt = (
            "--- [9/20] film_rolls_c2_v1 -> verdict APPLIED ---\n"
            "dw[6..11]:  0x00000008 0x00000002 0x000005ff 0x00000001 0x00000000 0x00000001\n"
            "dw[12..17]: 0x00000000 0x00000000 0x00000000 0xe6100174 0x00000000 0x00000000\n"
        )
        rep = FA.analyze_text(txt, "dump_wave10_telemetry.log")
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("FILM_ROLLS_PREFLIGHT_FAIL", ids)
        pf = ids["FILM_ROLLS_PREFLIGHT_FAIL"]["evidence"]["preflight"]
        self.assertEqual(pf["region_index"], 6)
        self.assertEqual(pf["cp_va"], "0x01795100")
        self.assertEqual(pf["diff_offset"], "+0x100")
        self.assertEqual(pf["got_byte"], "0x74")
        self.assertEqual(pf["pass0_cand_name"], "Stock Sony")

        # Also test non-zero roll candidate (reg=13, +0x040 -> 0x0179b140, Kodak/Cine 6, pp_zero=1)
        pf2 = FA.decode_film_preflight_diag(0xED040AAA)
        assert pf2 is not None
        self.assertEqual(pf2["region_index"], 13)
        self.assertEqual(pf2["cp_va"], "0x0179b140")
        self.assertEqual(pf2["pass0_cand_name"], "Kodak/Cine 6")
        self.assertEqual(pf2["pp_zero"], 1)

    def test_06_og_menu_and_xpan_cp_reloaded_wake_loss(self) -> None:
        txt = (
            "--- [1/20] og_menu_c2_v1 -> verdict APPLIED ---\n"
            "dw[6..11]: 0x00000013 0x00000002 0x00000241 0x00000000 0x00000001 0x00000000\n"
            "--- [8/20] xpan_stills_c2_v1 -> verdict APPLIED ---\n"
            "dw[6..11]: 0x0000000c 0x00000002 0x000005fb 0x00000001 0x00000002 0x00000001\n"
        )
        rep = FA.analyze_text(txt, "telemetry.log")
        ids = {f["id"] for f in rep["findings"]}
        self.assertIn("OG_CP_RELOADED", ids)
        self.assertIn("XPAN_CP_RELOADED", ids)

    def test_07_scope_osd_prc_tier_a_and_embed_lut_block(self) -> None:
        txt = (
            "== level 36: check (read-only) the sites of scope_osd_c2_v1 in appFw.so + libObj.so\n"
            "  scope telemetry: mode=9 shut=0 worker=2 clr=0 rseq=12 dseq=12 drawn=1 dmode=9 fidx=0 fmode=9 fwh=640x240 uird=0 err=0 stage=6\n"
            "  scope worker: cap=12 blit=12 dma_err=0 dcd_ref=0 vph=640x360 wl=1280 dcd=0 stride=1280 lock=1 sw=640 swl=1280 sid=0x0 sm=3 spawns=1 exits=0 dmm_ok=12 dmm_fail=0 cd=0\n"
            "  scope diag: dirty_n=50 swap_n=50 inact_n=0 rseq0_n=0 ob_fail=0 ob_fmt=1 ob_wh=640x480 vph_st=0 vph_phys=0x450000000 pt_rc=0 rec_p=0 wake=2\n"
            "  scope prc: src=2 prc=640x360 phys=0x450000000 cnt=50 mode=1 gate=0 cfail=0 wipes=0 rows=180\n"
            "  tier_a_active=0 tier_a_embed_blocks=3 dmm_fast_used=12 dmm_fallback_used=0 dup_prc_skips=38\n"
        )
        rep = FA.analyze_text(txt, "scope_osd_c2_v1_readcheck_result.txt")
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("SCOPE_TIER_A_EMBED_LUT_BLOCK", ids)
        self.assertIn("Embed LUT File = Off", ids["SCOPE_TIER_A_EMBED_LUT_BLOCK"]["remediation"])
        self.assertIn("SCOPE_OSD_HEALTHY", ids)

        # Tier-A healthy 0-DMA path
        txt_a = (
            "== level 36: check (read-only) the sites of scope_osd_c2_v1 in appFw.so + libObj.so\n"
            "  scope telemetry: mode=9 shut=0 worker=2 clr=0 rseq=1 dseq=1 drawn=1 dmode=9 fidx=0 fmode=9 fwh=352x20 uird=0 err=0 stage=6\n"
            "  tier_a_active=1 tier_a_embed_blocks=0 dmm_fast_used=0 dmm_fallback_used=0\n"
        )
        rep_a = FA.analyze_text(txt_a, "scope_osd_c2_v1_readcheck_result.txt")
        self.assertIn("SCOPE_OSD_HEALTHY", {f["id"] for f in rep_a["findings"]})
        self.assertIn("Tier-A", next(f["title"] for f in rep_a["findings"] if f["id"] == "SCOPE_OSD_HEALTHY"))

    def test_08_film_fx_live_scratch_dmm_and_mutual_exclusion(self) -> None:
        # Mutual exclusion yield to full-field scope_osd
        txt_yield = (
            "== level 36: check (read-only) the sites of film_fx_live_c2_v1 in appFw.so\n"
            "  film_fx_live: preset=6 cap=0 blit=0 dup=0 yield=14 rec_p=0 dmm60k=0 dmm4k=0\n"
        )
        rep_y = FA.analyze_text(txt_yield, "film_fx_live_c2_v1_readcheck_result.txt")
        self.assertIn("FILM_FX_MUTUAL_EXCLUSION", {f["id"] for f in rep_y["findings"]})

        # Scratch mmap failure (FFX_ERR_SCRATCH = 2) + DMM fallback
        txt_err = (
            "--- [18/20] film_fx_live_c2_v1 -> verdict APPLIED ---\n"
            "data words: 0x0 0x7 0x2 0x6 0x1 0x1000080 0x2 0x0 0x0 0x6 0x0 0x0 0x0 0x0 0x0 0x0 0x0 0x0 0x0 0x3\n"
        )
        rep_e = FA.analyze_text(txt_err, "telemetry.log")
        ids_e = {f["id"]: f for f in rep_e["findings"]}
        self.assertIn("FILM_FX_LIVE_ERROR", ids_e)
        self.assertEqual(ids_e["FILM_FX_LIVE_ERROR"]["severity"], "critical")
        self.assertIn("FFX_ERR_SCRATCH", ids_e["FILM_FX_LIVE_ERROR"]["title"])
        self.assertIn("DMYL_DMM_CONTENTION", ids_e)

    def test_09_astro_macro_thermal_and_lens_swap_guards(self) -> None:
        txt = (
            "--- [17/20] astro_macro_lab_c2_v1 -> verdict APPLIED ---\n"
            "data words: 0x0 0x8 0x3 0x6 0x1 0x1000070 0x8 0x0 0x2 0x1 0x2 0x0 0x0 0x4 0x0 0x0 0x1 0x20 0x15 0x1\n"
            "HUD: BULB 05/25 042S CMOS 49C GAP*2!\n"
        )
        rep = FA.analyze_text(txt, "astro_session.log")
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("ASTRO_LENS_SWAP_GUARD", ids)
        self.assertIn("ASTRO_THERMAL_COOLING", ids)
        self.assertEqual(ids["ASTRO_THERMAL_COOLING"]["evidence"]["cmos_temp_c"], 49)
        self.assertTrue(ids["ASTRO_THERMAL_COOLING"]["evidence"]["gap_doubled"])

    def test_10_digital_slate_json_sidecar_and_sd_bench_tiers(self) -> None:
        slate_json = json.dumps(
            {
                "schema": "a7cii.slate.v1",
                "camera": "ILCE-7CM2",
                "firmware": "2.01",
                "clip": "C0042",
                "roll": 2,
                "scene": 5,
                "take": 3,
                "tc": "01:14:22:08",
                "cmos_c": 38,
                "board_c": 41,
                "log_shooting": True,
            }
        )
        # Slow sub-V30 SD card + JSON failure
        slow_log = (
            "== level 36: check (read-only) the sites of digital_slate_c2_v1 in appFw.so\n"
            "  slate state: R2 S5 T3 auto=1 beep_ok=4 json_ok=3 json_fail=1\n"
            "TOAST: SD 18MB/S (144M) * SLOW CARD\n"
        )
        rep = FA.analyze_inputs([("C0042_SLATE.JSON", slate_json), ("digital_slate_c2_v1_readcheck_result.txt", slow_log)])
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertIn("DIGITAL_SLATE_SIDECAR", ids)
        self.assertEqual(ids["DIGITAL_SLATE_SIDECAR"]["severity"], "ok")
        self.assertIn("DIGITAL_SLATE_JSON_IO_FAIL", ids)
        self.assertIn("DIGITAL_SLATE_SD_BENCH", ids)
        self.assertEqual(ids["DIGITAL_SLATE_SD_BENCH"]["severity"], "critical")

        # V90 fast SD card
        rep_v90 = FA.analyze_text("TOAST: SD 142MB/S (1136M) * 5.7K 300M OK\n", "studio_hub.log")
        ids_v90 = {f["id"]: f for f in rep_v90["findings"]}
        self.assertEqual(ids_v90["DIGITAL_SLATE_SD_BENCH"]["severity"], "ok")
        self.assertIn("V90", ids_v90["DIGITAL_SLATE_SD_BENCH"]["title"])

    def test_11_firmware_version_mismatch_guard(self) -> None:
        manifest_bad = json.dumps({"results": {"firmware_shown_on_camera": "1.02"}})
        rep = FA.analyze_inputs([("CT6_20261223T000000Z/manifest.json", manifest_bad)])
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertEqual(rep["overall_health"], "critical")
        self.assertIn("FIRMWARE_VERSION_MISMATCH", ids)
        self.assertEqual(ids["FIRMWARE_VERSION_MISMATCH"]["evidence"]["detected_firmware"], "1.02")

        # Unexpected kernel build timestamp
        bad_kern = "== file /proc/version\nLinux version 4.9.337-scel+ (b@h) #1 SMP PREEMPT Mon Jan 01 00:00:00 JST 2024\n"
        rep_k = FA.analyze_text(bad_kern, "readcheck_result.txt")
        self.assertIn("FIRMWARE_VERSION_MISMATCH", {f["id"] for f in rep_k["findings"]})

    def test_12_pii_redactor_and_safe_github_issue_bundle(self) -> None:
        # Synthetic placeholder PII (built dynamically so zero user-path literals appear in source)
        win_pfx = "C:" + "\\Users\\"
        mac_pfx = "/Us" + "ers/"
        dirty_text = (
            r"PNPDeviceID: USB\VID_054C&PID_0E8A\000000AABBCCDDEEFF" + "\n"
            r'serial_number="SN998877665544"' + "\n"
            f"Path: {win_pfx}demo_filmmaker\\Documents\\sony-mod\\run.log\n"
            f"WSL: /mnt/c{mac_pfx}demo_filmmaker/project/test.txt\n"
            f"Mac: {mac_pfx}demo_filmmaker/Desktop/dump.txt\n"
            r"UUID: 12345678-9abc-4def-8123-456789abcdef" + "\n"
            r"X-Hub-Token: SuperSecretHubToken1234567890" + "\n"
            r"Contact: filmmaker@example.org from 192.168.1.42 (local 127.0.0.1 OK)" + "\n"
            r"TOAST: SD 142MB/S (1136M) * 5.7K 300M OK" + "\n"
        )
        scrubbed, counts = FA.redact_text(dirty_text)
        for secret in (
            "AABBCCDDEEFF",
            "SN998877665544",
            "demo_filmmaker",
            "12345678-9abc-4def-8123-456789abcdef",
            "SuperSecretHubToken1234567890",
            "filmmaker@example.org",
            "192.168.1.42",
        ):
            self.assertNotIn(secret, scrubbed, f"Failed to redact {secret}")
        self.assertIn("127.0.0.1", scrubbed)
        self.assertGreaterEqual(sum(counts.values()), 7)

        # Verify end-to-end safe issue bundle & CLI directory ingestion
        with tempfile.TemporaryDirectory() as td:
            ct6_dir = Path(td) / "CT6_20261223T120000Z_demo"
            ct6_dir.mkdir()
            (ct6_dir / "session.log").write_text(dirty_text, encoding="utf-8")
            (ct6_dir / "cp_wake_heal_c2_v1_readcheck_result.txt").write_text(_make_wake_heal_words(), encoding="utf-8")
            bundle = FA.build_safe_issue_bundle([ct6_dir])
            serialized = json.dumps(bundle)
            for secret in ("AABBCCDDEEFF", "SN998877665544", "demo_filmmaker", "SuperSecretHubToken1234567890"):
                self.assertNotIn(secret, serialized)
            self.assertTrue(bundle["safe_issue_bundle"])
            self.assertGreater(bundle["redaction"]["excerpt_scrubbed_total"], 0)
            md = FA.format_markdown_issue_bundle(bundle)
            self.assertIn("Project a7C II Forensics Doctor Report", md)
            self.assertIn("WAKE_HEAL_HEALTHY", md)

            out_json = Path(td) / "report.json"
            out_md = Path(td) / "report.md"
            rc = FA.main([str(ct6_dir), "--out-json", str(out_json), "--out-md", str(out_md)])
            self.assertEqual(rc, 0)
            self.assertTrue(out_json.is_file() and out_md.is_file())

    def test_13_cli_fail_on_critical_exit_code(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "manifest.json"
            p.write_text(json.dumps({"results": {"firmware_shown_on_camera": "2.00"}}), encoding="utf-8")
            rc = FA.main([str(p), "--json", "--fail-on-critical"])
            self.assertEqual(rc, 2)

    def test_14_json_escaped_usb_serial_and_win_path_redaction(self) -> None:
        # Regression test: JSON-escaped double backslashes (\\) and SetupAPI (#) paths must be redacted 100%
        win_pfx = "C:" + "\\Users\\"
        fake_serial = "FA5E1234ABCD"
        fake_user = "secret_filmmaker"
        transcript_row = json.dumps({
            "event": "usb_open",
            "pnp_id": f"USB\\VID_054C&PID_0E8A\\{fake_serial}",
            "setupapi": f"\\\\?\\usb#vid_054c&pid_0e8a#{fake_serial}#{{a5dcbf10-6530-11d2-901f-00c04fb951ed}}",
            "path": f"{win_pfx}{fake_user}\\Documents\\dump\\transcript.jsonl",
            "nested": json.dumps({"inner_path": f"{win_pfx}{fake_user}\\inner.txt", "serial": fake_serial}),
        })
        scrubbed, counts = FA.redact_text(transcript_row)
        self.assertNotIn(fake_serial, scrubbed)
        self.assertNotIn(fake_user, scrubbed)
        self.assertGreaterEqual(counts.get("usb_serial", 0), 2)
        self.assertGreaterEqual(counts.get("win_user_path", 0), 2)

        # Also test build_safe_issue_bundle with both include_excerpts=True and include_excerpts=False
        b_with = FA.build_safe_issue_bundle([("transcript.jsonl", transcript_row)], include_excerpts=True)
        self.assertEqual(len(b_with["redacted_excerpts"]), 1)
        self.assertNotIn(fake_serial, json.dumps(b_with))
        self.assertNotIn(fake_user, json.dumps(b_with))
        self.assertGreaterEqual(b_with["redaction"]["excerpt_scrubbed_total"], 4)

        b_without = FA.build_safe_issue_bundle([("transcript.jsonl", transcript_row)], include_excerpts=False)
        self.assertEqual(b_without["redacted_excerpts"], [])
        self.assertEqual(b_without["redaction"]["excerpt_scrubbed_total"], 0)

    def test_15_cli_stdin_redact_bundle_preserves_findings_and_excerpts(self) -> None:
        # Regression test: `forensics_analyzer.py - --redact-bundle out.json` must preserve stdin data & redact PII
        import subprocess

        win_pfx = "C:" + "\\Users\\"
        fake_serial = "BEAD9876CAFE"
        fake_user = "stdin_secret_user"
        stdin_payload = (
            json.dumps({"pnp": f"USB\\VID_054C&PID_0E8A\\{fake_serial}", "log": f"{win_pfx}{fake_user}\\run.log"})
            + "\n"
            + "REC-CRASH: AVCAM_ULOG: XAVC_PROXY_AVC VIDEO_ENC_OPEN_EVT\n"
            + "[  42.100000] klog: Reboot by watchdog (hard reset during menu exit)\n"
        )
        with tempfile.TemporaryDirectory() as td:
            bundle_path = Path(td) / "stdin_bundle.json"
            proc = subprocess.run(
                [sys.executable, "-B", str(TOOLS_DIR / "forensics_analyzer.py"), "-", "--redact-bundle", str(bundle_path)],
                input=stdin_payload,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertTrue(bundle_path.is_file())
            bundle = json.loads(bundle_path.read_text(encoding="utf-8"))
            serialized = json.dumps(bundle)
            self.assertEqual(bundle["overall_health"], "critical")
            self.assertIn("PROXY_ON_ENC_OPEN_CRASH", {f["id"] for f in bundle["findings"]})
            self.assertEqual(len(bundle["redacted_excerpts"]), 1)
            self.assertIn("<REDACTED_SERIAL>", bundle["redacted_excerpts"][0]["excerpt"])
            self.assertIn("<USER_HOME>", bundle["redacted_excerpts"][0]["excerpt"])
            self.assertNotIn(fake_serial, serialized)
            self.assertNotIn(fake_user, serialized)

    def test_16_preflight_site_and_guard_mismatch_detector(self) -> None:
        # Case A: Real-silicon av-cam.bin LIRO Page 0 preflight refusal (`holds neither set of bytes; nothing is written`)
        av_fail = (
            "readcheck 1 level 19\n"
            "euid 0\n"
            "== file /proc/version\n"
            "Linux version 4.9.337-scel+ (build@host) #1 SMP PREEMPT Sat Oct 11 04:09:59 JST 2025\n"
            "== file /proc/driver/pcie/0\n"
            "!! read failed -21\n"
            "== level 19: apply the main-processor sites of avcam_bt_audio_c2_v1\n"
            "CTR_EL0 0x84448004: instruction cache VIPT\n"
            "av-cam.bin at physical 0x0401000000, 109 entries; libmpr.so mapped at 0x7f6e804000-0x7f6eae9000 r-xp, 1 entries\n"
            "!! av site 0x0200: holds neither set of bytes; nothing is written\n"
            "== done, bytes written before this line: 94866\n"
        )
        rep = FA.analyze_inputs([("CT6_20261223T142436Z_demo/avcam_bt_audio_c2_v1_readcheck_result.txt", av_fail)])
        ids = {f["id"]: f for f in rep["findings"]}
        self.assertEqual(rep["overall_health"], "critical")
        self.assertIn("PREFLIGHT_SITE_MISMATCH", ids)
        f = ids["PREFLIGHT_SITE_MISMATCH"]
        self.assertEqual(f["severity"], "critical")
        self.assertEqual(f["module"], "avcam_bt_audio_c2_v1")
        self.assertEqual(f["evidence"]["site_offset"], "0x0200")
        self.assertEqual(f["evidence"]["target_region"], "av site")
        self.assertTrue(f["evidence"]["nothing_written"])
        self.assertTrue(f["evidence"]["avcam_page0_liro_conflict"])
        self.assertIn("0x0200", f["title"])
        self.assertIn("avcam_bt_audio_c2_v1", f["title"])
        self.assertIn("0x089020", f["remediation"])
        # Ensure normal /proc/driver/pcie `!! read failed -21` never triggers false positives
        self.assertEqual(len([x for x in rep["findings"] if x["id"] == "PREFLIGHT_SITE_MISMATCH"]), 1)

        # Case B: Explicit `!! av guard` mismatch on non-Page-0 offset
        guard_fail = (
            "readcheck 1 level 19\n"
            "== level 19: apply the main-processor sites of avcam_aspect_compat_c2_v1\n"
            "!! av guard 0x23c678: is not as in the file; nothing is written\n"
        )
        rep_g = FA.analyze_text(guard_fail, "avcam_aspect_compat_c2_v1_readcheck_result.txt")
        ids_g = {x["id"]: x for x in rep_g["findings"]}
        self.assertEqual(rep_g["overall_health"], "critical")
        self.assertIn("PREFLIGHT_SITE_MISMATCH", ids_g)
        fg = ids_g["PREFLIGHT_SITE_MISMATCH"]
        self.assertEqual(fg["module"], "avcam_aspect_compat_c2_v1")
        self.assertEqual(fg["evidence"]["site_offset"], "0x23c678")
        self.assertEqual(fg["evidence"]["target_region"], "av guard")
        self.assertFalse(fg["evidence"]["avcam_page0_liro_conflict"])
        self.assertIn("Ver. 2.01", fg["remediation"])

        # Case C: Healthy readcheck with only benign /proc/driver/pcie `!! read failed -21` -> 0 false positives!
        healthy_rc = (
            "readcheck 1 level 19\n"
            "== file /proc/driver/pcie/0\n"
            "!! read failed -21\n"
            "== level 19: apply the main-processor sites of avcam_bt_audio_c2_v1\n"
            "checks passed: every guard is as in the file\n"
            "DONE: every site holds the target bytes (apply)\n"
        )
        rep_ok = FA.analyze_text(healthy_rc, "avcam_bt_audio_c2_v1_readcheck_result.txt")
        self.assertNotIn("PREFLIGHT_SITE_MISMATCH", {x["id"] for x in rep_ok["findings"]})

    def test_17_bridge_token_redaction_symlink_skip_and_bounded_read(self) -> None:
        from unittest import mock

        t1 = "BridgeSecretToken0123456789ABCDEF"
        t2 = "BearerLineSecret0123456789ABCDEFG"
        t3 = "JsonQuotedSecret0123456789ABCDEFH"
        t4 = "PairingUriSecret0123456789ABCDEFI"
        raw = (
            f"X-Bridge-Token: {t1}\n"
            f"Bearer Token : {t2}\n"
            + json.dumps({"token": t3, "bridge_token": t1}) + "\n"
            + f"Pairing URI  : a7cii-bridge://192.168.1.50:8742?token={t4}\n"
        )
        scrubbed, counts = FA.redact_text(raw)
        for secret in (t1, t2, t3, t4):
            self.assertNotIn(secret, scrubbed)
        self.assertIn("<REDACTED_TOKEN>", scrubbed)
        self.assertGreaterEqual(counts.get("auth_token", 0), 4)
        self.assertEqual(counts.get("bridge_pairing_uri", 0), 1)

        # Symlink skipping & bounded streaming read
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            good = root / "session.log"
            good.write_text("ok\n", encoding="utf-8")
            fake_sym = root / "linked.log"
            fake_sym.write_text("secret\n", encoding="utf-8")
            orig_sym = FA._is_symlink_or_junction
            with mock.patch.object(FA, "_is_symlink_or_junction", side_effect=lambda p: p.name == "linked.log" or orig_sym(p)):
                found = FA.collect_input_files([root])
            self.assertEqual([f.name for f in found], ["session.log"])
            with mock.patch.object(FA, "_is_symlink_or_junction", return_value=True):
                self.assertEqual(FA.collect_input_files([good]), [])

            big = root / "big.log"
            big.write_bytes(b"A" * 1024)
            with mock.patch.object(Path, "read_bytes", side_effect=AssertionError("must use bounded fh.read")):
                chunk = FA._read_file_bounded(big, max_bytes=128)
            self.assertEqual(len(chunk), 128)


if __name__ == "__main__":
    unittest.main(verbosity=2)
