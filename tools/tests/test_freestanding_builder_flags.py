"""Regression tests for Issue #19 (freestanding -shared -nostdlib flags) and Frontier CLI aliases."""
import ast
import importlib.util
import pathlib
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILDERS_DIR = REPO_ROOT / "tools" / "builders"
SUITE_PY = REPO_ROOT / "tools" / "apply_a7cii_suite.py"


class TestFreestandingBuilderFlags(unittest.TestCase):
    """Ensure no -shared -nostdlib builder omits -ffreestanding or -fno-builtin (GitHub Issue #19)."""

    def test_all_shared_nostdlib_builders_disable_builtins(self):
        offenders = []
        inspected = 0
        for py_path in sorted(BUILDERS_DIR.glob("*.py")):
            tree = ast.parse(py_path.read_text(encoding="utf-8"), filename=str(py_path))
            for node in ast.walk(tree):
                if not isinstance(node, ast.List):
                    continue
                strs = [
                    elt.value
                    for elt in node.elts
                    if isinstance(elt, ast.Constant) and isinstance(elt.value, str)
                ]
                if "-shared" in strs and "-nostdlib" in strs:
                    inspected += 1
                    missing = [f for f in ("-ffreestanding", "-fno-builtin") if f not in strs]
                    if missing:
                        offenders.append(f"{py_path.name}:{node.lineno} missing {missing}")
        self.assertGreaterEqual(inspected, 100, "Expected >= 100 -shared -nostdlib builder compiles")
        self.assertEqual(
            offenders,
            [],
            "Issue #19 regression: builders missing freestanding/no-builtin flags:\n" + "\n".join(offenders),
        )


class TestFrontierCliAliases(unittest.TestCase):
    """Verify user-friendly Frontier CLI flag aliases parse identically to canonical flags."""

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("_apply_suite_alias_test", str(SUITE_PY))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        cls.suite = mod

    def test_frontier_aliases_parse(self):
        ap = self.suite.build_arg_parser()
        ns = ap.parse_args([
            "--mode", "multi",
            "--lab-ff60p-2f",
            "--arcade",
            "--melanin-lab",
            "--wifi-gallery",
            "--live-photo",
            "--auto-triggers",
            "--tc-jamsync",
            "--freed-vp",
        ])
        self.assertTrue(ns.apple_live_photo)
        self.assertTrue(ns.field_triggers)
        self.assertTrue(ns.melanin_lab)
        self.assertTrue(ns.wifi_gallery)
        self.assertTrue(ns.tc_jamsync)
        self.assertTrue(ns.freed_vp)
        self.assertTrue(ns.arcade)
        self.assertTrue(ns.lab_ff60p_2f)

    def test_secondary_frontier_aliases(self):
        ap = self.suite.build_arg_parser()
        ns = ap.parse_args([
            "--bt-a2dp-mon",
            "--melanin-tone",
            "--usb-audio-mic",
            "--srt-stream",
            "--af-pro-tune",
            "--raw-video-lab",
        ])
        self.assertTrue(ns.bt_a2dp)
        self.assertTrue(ns.melanin_lab)
        self.assertTrue(ns.usb_mic)
        self.assertTrue(ns.srt_monitor)
        self.assertTrue(ns.af_pro)
        self.assertTrue(ns.lab_raw_video)


if __name__ == "__main__":
    unittest.main()
