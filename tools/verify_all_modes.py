"""
Wave 44 Complete Suite Verifier:
  - Validates exact Wave 44 step counts (`multi` = 68, `multi --lab-ff60p-2f` / `multi --pal` = 69,
    `4k`/`5.7k`/`6.9k`/`6.5k`/`5.7k-4x3` = 65, `menus-only` = 57, `menus-only --highfps-scope` = 61,
    `menus-only --lab-scope120p` = 62 w/ Lab Wake-Heal, `--telemetry all` = 58)
  - Validates Wave 19e opt-in Native-0x0821 8-Lane Dual-Core Gate 2F default-OFF flag `--lab-ff60p-2f` (`ff60p_2f_8lane_c2_v1`),
    Wave 19d `--lab-ff60p-2e` (`ff60p_2e_v2_c2_v1`), default `--mode multi` (`ff60p_base_c2_v1`), `--no-play-cinema`, `--no-ff60p`, and deprecation warnings on
    legacy `--lab-ff60p-2d` / `--lab-ff60p-2d-4336` / `--lab-ff60p-2a` / `--lab-ff60p-dual`
  - Validates all 13 individual + 2 batch Level 36 read-only telemetry selftests
  - Zero USB traffic: runs 100% offline against simulated camera selftest!
"""
import os
import pathlib
import subprocess
import sys
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM


def _resolve_mod_root() -> pathlib.Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return pathlib.Path(env_root).resolve()
    here = pathlib.Path(__file__).resolve().parent
    for cand in (here, here.parent, here.parent.parent, here.parent.parent.parent, pathlib.Path.cwd().resolve()):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD = _resolve_mod_root()
VENV_PY = MOD / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
PY = pathlib.Path(os.environ.get("A7CII_PYTHON", str(VENV_PY if VENV_PY.is_file() else sys.executable)))
LAUNCHER = (
    pathlib.Path(__file__).resolve().parent / "apply_a7cii_suite.py"
    if (pathlib.Path(__file__).resolve().parent / "apply_a7cii_suite.py").is_file()
    else MOD / "apply_a7cii_suite.py"
)

# 1. Verify every external branch and every adrp in play57proxy_v2.bin
proxy_bin = MOD / "play57proxy_v2.bin"
if proxy_bin.is_file():
    b = proxy_bin.read_bytes()
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    known = {
        0x7cdc0: "Fsys_Open",
        0x7f550: "Fsys_Seek",
        0x7eb30: "Fsys_Read",
        0x7e150: "Fsys_Close",
        0x808c0: "std_string_assign_cstr",
        0x1159c0: "execopen_pass",
        0x11598c: "execopen_cont",
        0x221e20: "prof_ret_w3",
        0x22225c: "prof_ret_422",
        0x2222a0: "prof_ret_420",
        0x10c9c0: "convlib_cont",
        0x1811b0: "cmpres_w_cont",
        0x21ead8: "szenum_w_cont",
        0x241ec8: "xavckey1_w_cont",
        0x241fa8: "xavckey2_w_cont",
        0x2421a4: "xavckey3_w_cont",
    }
    print("=== 1. External branch & ADRP/ADR verification in play57proxy_v2.bin ===")
    ext_calls = 0
    for ins in md.disasm(b, 0x2e4ac0):
        if ins.mnemonic in ("b", "bl"):
            t = int(ins.op_str.lstrip("#"), 16)
            if not (0x2e4ac0 <= t < 0x2e5000):
                assert t in known, f"Unexpected external target 0x{t:x} at 0x{ins.address:x}"
                print(f"  0x{ins.address:06x}: {ins.mnemonic:3s} 0x{t:06x} -> {known[t]}")
                ext_calls += 1
        elif ins.mnemonic in ("adrp", "adr"):
            raise AssertionError(f"Unexpected {ins.mnemonic.upper()} at 0x{ins.address:x}: {ins.op_str}")
    print(f"PASS: {ext_calls} external branches verified, 0 ADRP/ADR instructions, 100% self-contained cave!\n")

# 2. Run ALL Wave 30 one-session selftests (modes + Gate 2F + FF 4K 60p + --imola-master + --bt-mic + --lab-allfps + Universal Lab Wake-Heal + ghost_overlay + opt-outs)
modes = [
    (["--mode", "multi"], 68),
    (["--mode", "multi", "--pal"], 69),
    (["--mode", "multi", "--pal", "--tune-grain"], 70),
    (["--mode", "multi", "--pal", "--imola-master", "--bt-mic"], 72),
    (["--mode", "multi", "--hevc30"], 69),
    (["--mode", "multi", "--pal", "--hevc25"], 70),
    (["--mode", "multi", "--lab-ff60p-2f"], 69),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-ghost-overlay"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-raw-stack"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--tune-grain"], 70),
    (["--mode", "multi", "--lab-ff60p-2f", "--imola-master"], 70),
    (["--mode", "multi", "--lab-ff60p-2f", "--imola-master", "--bt-mic"], 72),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-wake-heal"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--af-spot", "--no-wake-heal"], 71),
    (["--mode", "multi", "--pal", "--af-spot", "--no-wake-heal"], 71),
    (["--mode", "multi", "--af-spot"], 71),
    (["--mode", "multi", "--lab-ff60p-2e"], 68),
    (["--mode", "multi", "--lab-ff60p-2d"], 68),
    (["--mode", "multi", "--lab-ff60p-2d-4336"], 68),
    (["--mode", "multi", "--lab-ff60p"], 68),
    (["--mode", "multi", "--lab-ff60p-og32"], 68),
    (["--mode", "multi", "--lab-ff60p", "--lab-ff60p-og32"], 68),
    (["--mode", "multi", "--lab-ff60p-baseline"], 68),
    (["--mode", "multi", "--pal", "--lab-pal50-ff"], 68),
    (["--mode", "multi", "--lab-raw-video"], 68),
    (["--mode", "multi", "--no-ff60p"], 66),
    (["--mode", "multi", "--no-play-cinema"], 66),
    (["--mode", "multi", "--no-motion-lab"], 67),
    (["--mode", "multi", "--no-raw-stack"], 67),
    (["--mode", "multi", "--no-ghost-overlay"], 67),
    (["--mode", "multi", "--no-cinema-textures", "--no-astro-macro", "--no-film-fx-live", "--no-motion-lab", "--no-raw-stack", "--no-ghost-overlay"], 62),
    (["--mode", "multi", "--no-digital-slate", "--no-lcd-cal", "--no-sd-unlock", "--no-precap-timeshift", "--no-evf-debounce"], 62),
    (["--mode", "4k"], 65),
    (["--mode", "4k", "--pro-bitrate"], 66),
    (["--mode", "4k", "--hevc30", "--pro-bitrate"], 67),
    (["--mode", "4k", "--pal", "--hevc25", "--pro-bitrate"], 67),
    (["--mode", "5.7k"], 65),
    (["--mode", "5.7k", "--si-hevc"], 66),
    (["--mode", "5.7k", "--pal"], 65),
    (["--mode", "6.9k"], 65),
    (["--mode", "6.1k", "--hevc25"], 66),
    (["--mode", "6.5k"], 65),
    (["--mode", "5.7k-4x3"], 65),
    (["--mode", "menus-only"], 57),
    (["--mode", "menus-only", "--tune-grain"], 58),
    (["--mode", "menus-only", "--imola-master", "--bt-mic"], 60),
    (["--mode", "menus-only", "--no-pixel-shift"], 56),
    (["--mode", "menus-only", "--no-ff60p"], 55),
    (["--mode", "menus-only", "--highfps-scope"], 61),
    (["--mode", "menus-only", "--highfps-scope", "--pro-bitrate"], 62),
    (["--mode", "menus-only", "--highfps-scope", "--no-play-cinema"], 59),
    (["--mode", "menus-only", "--highfps-scope", "--no-play2560"], 57),
    (["--mode", "menus-only", "--lab-scope120p"], 62),
    (["--mode", "menus-only", "--lab-scope120p", "--lab-wake-heal"], 62),
    (["--mode", "menus-only", "--lab-scope120p", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-scope120p", "--pal"], 62),
    (["--mode", "menus-only", "--lab-scope120p", "--pro-bitrate"], 63),
    (["--mode", "menus-only", "--lab-scope120p", "--no-play-cinema"], 60),
    (["--mode", "menus-only", "--lab-scope120p", "--no-play2560"], 58),
    (["--mode", "menus-only", "--lab-allfps"], 63),
    (["--mode", "menus-only", "--lab-allfps", "--pal"], 63),
    (["--mode", "menus-only", "--lab-allfps", "--lab-wake-heal"], 63),
    (["--mode", "menus-only", "--lab-allfps", "--no-wake-heal"], 62),
    (["--mode", "menus-only", "--lab-allfps", "--af-spot", "--no-wake-heal"], 65),
    (["--mode", "menus-only", "--lab-og1080-hfr"], 62),
    (["--mode", "menus-only", "--lab-og1080-hfr", "--pal"], 62),
    (["--mode", "menus-only", "--lab-og1080-hfr", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-og1080-120p"], 62),
    (["--mode", "menus-only", "--lab-og1080-120p", "--pal"], 62),
    (["--mode", "menus-only", "--lab-og1080-120p", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-gate3-pal50", "--pal"], 62),
    (["--mode", "menus-only", "--lab-gate3-pal50", "--pal", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-og30p-4k"], 62),
    (["--mode", "menus-only", "--lab-og30p-4k", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-scope30p-12b"], 62),
    (["--mode", "menus-only", "--lab-scope30p-12b", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-58k-50p", "--pal"], 64),
    (["--mode", "menus-only", "--lab-ff60p-2f"], 57),
    (["--mode", "menus-only", "--lab-ff60p-2e"], 57),
    (["--mode", "menus-only", "--lab-ff60p-2d"], 57),
    (["--mode", "menus-only", "--lab-ff60p-2d-4336"], 57),
    (["--mode", "menus-only", "--lab-ff60p"], 57),
    (["--mode", "menus-only", "--lab-ff60p-baseline"], 57),
    (["--mode", "menus-only", "--pro-bitrate"], 58),
    (["--mode", "menus-only", "--hevc30", "--pro-bitrate"], 59),
    (["--mode", "menus-only", "--precap", "--no-sleepers"], 57),
    (["--mode", "shutter-only"], 1),
    (["--mode", "verify-subset"], 2),
    (["--mode", "menus-only", "--no-dsq"], 55),
    (["--mode", "menus-only", "--no-focusmap-og"], 56),
    (["--mode", "menus-only", "--no-markers-og"], 56),
    (["--mode", "multi", "--no-focusmap-og"], 67),
    (["--mode", "multi", "--no-markers-og"], 67),
    (["--mode", "multi", "--no-cinema-lab"], 66),
    (["--mode", "multi", "--no-frame-guides", "--no-mlut-ram", "--no-focus-rack", "--no-cinema-lab", "--no-film-recipes"], 62),
    (["--mode", "multi", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx"], 62),
    (["--mode", "4k", "--no-xpan"], 63),
    (["--mode", "multi", "--pal", "--no-film-rolls", "--no-stills-fx"], 67),
    (["--mode", "multi", "--lab-ff60p-2f", "--unlock-lang"], 70),
    (["--mode", "multi", "--lab-ff60p-2f", "--force-english"], 70),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-pro-audio"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-cinema-vitals"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-cine-fiz"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-session-snap"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-pro-audio", "--no-cinema-vitals", "--no-cine-fiz", "--no-session-snap"], 65),
    (["--mode", "menus-only", "--lab-6k30p-scope"], 64),
    (["--mode", "menus-only", "--lab-6k30p-scope", "--lab-wake-heal"], 64),
    (["--mode", "menus-only", "--lab-6k30p-scope", "--no-wake-heal"], 63),
    (["--mode", "menus-only", "--lab-6k30p-scope", "--no-play57proxy"], 63),
    (["--mode", "menus-only", "--lab-6k30p-scope", "--af-spot", "--no-wake-heal"], 66),
    (["--mode", "multi", "--lab-ff60p-2f", "--putback"], 69),
    (["--mode", "menus-only", "--lab-6k30p-scope", "--putback"], 64),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-hw-ctrl"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-vertical-ntsc"], 68),
    (["--mode", "multi", "--lab-ff60p-2f", "--no-hw-ctrl", "--no-vertical-ntsc"], 67),
    (["--mode", "menus-only", "--lab-sq240p"], 62),
    (["--mode", "menus-only", "--lab-sq240p", "--pal"], 62),
    (["--mode", "menus-only", "--lab-sq240p", "--no-wake-heal"], 61),
    (["--mode", "menus-only", "--lab-sq240p", "--putback"], 62),
]
env = dict(os.environ)
env["PYTHONDONTWRITEBYTECODE"] = "1"
print(f"=== 2. Running ALL {len(modes)} Wave 44 one-session simulated-camera selftests ===")
for m, expected_steps in modes:
    cmd = [str(PY), "-B", str(LAUNCHER), *m, "--selftest"]
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        print("FAIL:", " ".join(m))
        print(r.stdout)
        print(r.stderr)
        sys.exit(1)
    summary_lines = [ln for ln in r.stdout.splitlines() if "PASSED ONE-SESSION SELFTEST" in ln]
    assert summary_lines, f"Missing summary line for {m}"
    summary_line = summary_lines[-1]
    assert f"ALL {expected_steps} STEPS PASSED" in summary_line, f"Step count mismatch for {m}: {summary_line} (want {expected_steps})"
    if "--lab-scope120p" in m:
        assert "scope120p_cp_c2_v1" in r.stdout and "scope120p_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected scope120p_cp+file for {m}"
    elif "--lab-allfps" in m:
        assert "dmmwb4688_c2_v1" in r.stdout and "og_allfps_cp_c2_v1" in r.stdout and "og_allfps_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected dmmwb4688+og_allfps_cp+file for {m}"
    elif "--lab-6k30p-scope" in m:
        assert "dmmwb4688_c2_v1" in r.stdout and "og6k30p_scope_cp_c2_v1" in r.stdout and "og6k30p_scope_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected dmmwb4688+og6k30p_scope_cp+file for {m}"
        if "--no-play57proxy" not in m:
            assert "play57proxy_c2_v2" in r.stdout, f"Expected play57proxy_c2_v2 for {m}"
        if "--no-wake-heal" in m:
            assert "cp_wake_heal_lab_c2_v1" not in r.stdout, f"Unexpected cp_wake_heal_lab_c2_v1 for {m}"
        else:
            assert "cp_wake_heal_lab_c2_v1" in r.stdout, f"Expected cp_wake_heal_lab_c2_v1 for {m}"
    elif "--lab-sq240p" in m:
        assert "sq240p_cp_c2_v1" in r.stdout and "sq240p_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected sq240p_cp+file for {m}"
        if "--no-wake-heal" in m:
            assert "cp_wake_heal_lab_c2_v1" not in r.stdout, f"Unexpected cp_wake_heal_lab_c2_v1 for {m}"
        else:
            assert "cp_wake_heal_lab_c2_v1" in r.stdout, f"Expected cp_wake_heal_lab_c2_v1 for {m}"
    elif "--lab-og1080-hfr" in m:
        assert "og1080_hfr_cp_c2_v1" in r.stdout and "og1080_hfr_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected og1080_hfr_cp+file for {m}"
    elif "--lab-og1080-120p" in m:
        assert "og1080_120p_cp_c2_v1" in r.stdout and "og1080_120p_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected og1080_120p_cp+file for {m}"
    elif "--lab-gate3-pal50" in m:
        assert "gate3_pal50_12b_cp_c2_v1" in r.stdout and "gate3_pal50_12b_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected gate3_pal50_12b_cp+file for {m}"
    elif "--lab-og30p-4k" in m:
        assert "og30p_4k_cp_c2_v1" in r.stdout and "og30p_4k_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected og30p_4k_cp+file for {m}"
    elif "--lab-scope30p-12b" in m:
        assert "scope30p_12b_cp_c2_v1" in r.stdout and "scope30p_12b_file_c2_v1" in r.stdout and "ff60p_menu_c2_v1" not in r.stdout, f"Expected scope30p_12b_cp+file for {m}"
    elif "--lab-ff60p-2f" in m:
        assert "ff60p_2f_8lane_c2_v1" in r.stdout and "ff60p_2e_v2_c2_v1" not in r.stdout, f"Expected ff60p_2f_8lane_c2_v1 for {m}"
    elif "--lab-ff60p-2e" in m:
        assert "ff60p_2e_v2_c2_v1" in r.stdout and "ff60p_2e_0821_c2_v1" not in r.stdout, f"Expected ff60p_2e_v2_c2_v1 for {m}"
    elif "--lab-ff60p-2d" in m:
        assert "ff60p_2d_fixed_c2_v1" in r.stdout and "ff60p_2d_proven_c2_v1" not in r.stdout, f"Expected ff60p_2d_fixed_c2_v1 for {m}"
    elif "--lab-ff60p-2d-4336" in m:
        assert "ff60p_2d_fixed_4336_c2_v1" in r.stdout and "ff60p_2d_4336_c2_v1" not in r.stdout, f"Expected ff60p_2d_fixed_4336_c2_v1 for {m}"
    elif m == ["--mode", "multi"]:
        assert "ff60p_base_c2_v1" in r.stdout, f"Expected default Gate 1 ff60p_base_c2_v1 for {m}"
    if "--imola-master" in m:
        assert "imola_cinema_master_c2_v1" in r.stdout, f"Expected imola_cinema_master_c2_v1 for {m}"
    if "--bt-mic" in m:
        assert "avcam_bt_audio_c2_v1" in r.stdout and "bt_mic_c2_v1" in r.stdout, f"Expected avcam_bt_audio+bt_mic for {m}"
    print(f"  PASS {' '.join(m):56s} -> {summary_line}")

# 3. Verify Wave 6-19 conflict guards reject invalid flag combinations cleanly
bad_combos = [
    ["--mode", "multi", "--pro-bitrate"],
    ["--mode", "5.7k", "--pro-bitrate"],
    ["--mode", "6.9k", "--pro-bitrate"],
    ["--mode", "6.1k", "--pro-bitrate"],
    ["--mode", "6.5k", "--pro-bitrate"],
    ["--mode", "5.7k-4x3", "--pro-bitrate"],
    ["--mode", "shutter-only", "--pro-bitrate"],
    ["--mode", "4k", "--pal", "--hevc30"],
    ["--mode", "6.1k", "--hevc30"],
    ["--mode", "4k", "--hevc25", "--hevc30"],
    ["--mode", "4k", "--hevc25"],
    ["--mode", "multi", "--precap"],
    ["--mode", "menus-only", "--precap"],
    ["--mode", "4k", "--no-fx3"],
    ["--telemetry", "dsqmenu_c2_v1"],
    ["--mode", "multi", "--lab-pal50-ff"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p-og32"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p-2f"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p-2e"],
    ["--mode", "multi", "--pal", "--lab-pal50-ff", "--lab-ff60p-2d"],
    ["--mode", "multi", "--lab-ff60p-2f", "--lab-ff60p-2e"],
    ["--mode", "multi", "--lab-ff60p-2f", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--lab-ff60p-2e", "--lab-ff60p-2d"],
    ["--mode", "multi", "--lab-ff60p-2e", "--lab-ff60p-2d-4336"],
    ["--mode", "multi", "--lab-ff60p-2e", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--lab-ff60p-2d", "--lab-ff60p-2d-4336"],
    ["--mode", "multi", "--lab-ff60p-2d", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--lab-ff60p-2d-4336", "--lab-ff60p"],
    ["--mode", "multi", "--lab-ff60p", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--lab-ff60p-og32", "--lab-ff60p-baseline"],
    ["--mode", "4k", "--lab-ff60p"],
    ["--mode", "4k", "--lab-ff60p-2f"],
    ["--mode", "4k", "--lab-ff60p-2e"],
    ["--mode", "4k", "--lab-ff60p-2d"],
    ["--mode", "4k", "--lab-ff60p-2d-4336"],
    ["--mode", "4k", "--lab-ff60p-baseline"],
    ["--mode", "menus-only", "--lab-ff60p-og32"],
    ["--mode", "menus-only", "--pal", "--lab-pal50-ff"],
    ["--mode", "multi", "--highfps-scope"],
    ["--mode", "4k", "--highfps-scope"],
    ["--mode", "shutter-only", "--highfps-scope"],
    ["--mode", "multi", "--lab-scope120p"],
    ["--mode", "4k", "--lab-scope120p"],
    ["--mode", "shutter-only", "--lab-scope120p"],
    ["--mode", "menus-only", "--lab-scope120p", "--highfps-scope"],
    ["--mode", "menus-only", "--lab-scope120p", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-scope120p", "--lab-ff60p-baseline"],
    ["--mode", "multi", "--lab-ff60p-2f", "--af-spot"],
    ["--mode", "multi", "--pal", "--af-spot"],
    ["--mode", "shutter-only", "--af-spot"],
    ["--mode", "multi", "--lab-og1080-hfr"],
    ["--mode", "menus-only", "--lab-og1080-hfr", "--lab-scope120p"],
    ["--mode", "menus-only", "--lab-og1080-hfr", "--highfps-scope"],
    ["--mode", "menus-only", "--lab-og1080-hfr", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-gate3-pal50"],
    ["--mode", "multi", "--pal", "--lab-gate3-pal50"],
    ["--mode", "menus-only", "--pal", "--lab-gate3-pal50", "--lab-og1080-hfr"],
    ["--mode", "menus-only", "--pal", "--lab-gate3-pal50", "--lab-scope120p"],
    ["--mode", "shutter-only", "--tune-grain"],
    ["--mode", "shutter-only", "--imola-master"],
    ["--mode", "shutter-only", "--bt-mic"],
    ["--mode", "multi", "--lab-og30p-4k"],
    ["--mode", "menus-only", "--pal", "--lab-og30p-4k"],
    ["--mode", "multi", "--lab-scope30p-12b"],
    ["--mode", "menus-only", "--pal", "--lab-scope30p-12b"],
    ["--mode", "menus-only", "--lab-og30p-4k", "--lab-scope30p-12b"],
    ["--mode", "menus-only", "--lab-og30p-4k", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-scope30p-12b", "--lab-scope120p"],
    ["--mode", "multi", "--lab-og1080-120p"],
    ["--mode", "4k", "--lab-og1080-120p"],
    ["--mode", "shutter-only", "--lab-og1080-120p"],
    ["--mode", "menus-only", "--lab-og1080-120p", "--lab-scope120p"],
    ["--mode", "menus-only", "--lab-og1080-120p", "--lab-og1080-hfr"],
    ["--mode", "menus-only", "--lab-og1080-120p", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-og1080-120p", "--highfps-scope"],
    ["--mode", "multi", "--lab-allfps"],
    ["--mode", "4k", "--lab-allfps"],
    ["--mode", "shutter-only", "--lab-allfps"],
    ["--mode", "menus-only", "--lab-allfps", "--lab-og30p-4k"],
    ["--mode", "menus-only", "--lab-allfps", "--lab-og1080-120p"],
    ["--mode", "menus-only", "--lab-allfps", "--lab-scope120p"],
    ["--mode", "menus-only", "--lab-allfps", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-allfps", "--af-spot"],
    ["--mode", "menus-only", "--lab-allfps", "--lab-wake-heal", "--no-wake-heal"],
    ["--mode", "multi", "--lab-ff60p-2f", "--lab-wake-heal"],
    ["--mode", "menus-only", "--lab-wake-heal"],
    ["--mode", "menus-only", "--lab-58k-50p"],
    ["--mode", "menus-only", "--highfps-scope", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--highfps-scope", "--anamorphic-ibis"],
    ["--mode", "multi", "--lab-ff60p-2f", "--af-spot", "--no-wake-heal", "--anamorphic-ibis"],
    ["--mode", "multi", "--no-ff60p", "--lab-ff60p-2f"],
    ["--mode", "multi", "--pal", "--no-ff60p", "--lab-pal50-ff"],
    ["--mode", "multi", "--lab-6k30p-scope"],
    ["--mode", "menus-only", "--pal", "--lab-6k30p-scope"],
    ["--mode", "menus-only", "--lab-6k30p-scope", "--lab-allfps"],
    ["--mode", "menus-only", "--lab-6k30p-scope", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-6k30p-scope", "--af-spot"],
    ["--mode", "multi", "--unlock-lang", "--force-english"],
    ["--mode", "shutter-only", "--unlock-lang"],
    ["--mode", "shutter-only", "--force-english"],
    ["--mode", "multi", "--lab-sq240p"],
    ["--mode", "4k", "--lab-sq240p"],
    ["--mode", "shutter-only", "--lab-sq240p"],
    ["--mode", "menus-only", "--lab-sq240p", "--lab-allfps"],
    ["--mode", "menus-only", "--lab-sq240p", "--lab-ff60p-2f"],
    ["--mode", "menus-only", "--lab-sq240p", "--af-spot"],
    ["--telemetry", "all", "--putback"],
]
print(f"\n=== 3. Verifying {len(bad_combos)} Wave 19 CLI conflict guards ===")
for m in bad_combos:
    r = subprocess.run([str(PY), "-B", str(LAUNCHER), *m], capture_output=True, text=True, env=env)
    assert r.returncode != 0, f"Expected failure for invalid combo {m}!"
    err_line = (r.stderr or r.stdout).strip().splitlines()[-1]
    print(f"  REJECT OK {' '.join(m):46s} -> {err_line[:80]}")

# 4. Non-fatal warnings: --no-fx3 without --no-film-rolls + CP-oracle deprecation warnings on --lab-ff60p-2a & --lab-ff60p-dual
print("\n=== 4. Verifying Wave 19 non-fatal dependency & CP-oracle deprecation warnings ===")
wm = ["--mode", "menus-only", "--no-fx3", "--no-main-ctrl", "--selftest"]
r = subprocess.run([str(PY), "-B", str(LAUNCHER), *wm], capture_output=True, text=True, env=env)
assert r.returncode == 0 and "WARNING: --no-fx3 without --no-film-rolls" in r.stderr and "ALL 55 STEPS PASSED" in r.stdout, r.stderr + r.stdout
r2 = subprocess.run([str(PY), "-B", str(LAUNCHER), *wm[:-1], "--no-film-rolls", "--selftest"], capture_output=True, text=True, env=env)
assert r2.returncode == 0 and "WARNING" not in r2.stderr and "ALL 54 STEPS PASSED" in r2.stdout, r2.stderr + r2.stdout
print("  WARN OK  --no-fx3 (film rolls on) -> warning + 55 steps; with --no-film-rolls -> silent + 54 steps")

r_2d = subprocess.run([str(PY), "-B", str(LAUNCHER), "--mode", "multi", "--lab-ff60p-2d"], capture_output=True, text=True, env=env)
assert r_2d.returncode == 0 and "DEPRECATED" in r_2d.stderr and "--lab-ff60p-2e" in r_2d.stderr, r_2d.stderr + r_2d.stdout
r_2d4 = subprocess.run([str(PY), "-B", str(LAUNCHER), "--mode", "multi", "--lab-ff60p-2d-4336"], capture_output=True, text=True, env=env)
assert r_2d4.returncode == 0 and "DEPRECATED" in r_2d4.stderr and "--lab-ff60p-2e" in r_2d4.stderr, r_2d4.stderr + r_2d4.stdout
print("  WARN OK  --lab-ff60p-2d & --lab-ff60p-2d-4336 emit prominent DEPRECATED warnings pointing to --lab-ff60p-2e")

r_2a = subprocess.run([str(PY), "-B", str(LAUNCHER), "--mode", "multi", "--lab-ff60p-2a"], capture_output=True, text=True, env=env)
assert r_2a.returncode == 0 and "DEPRECATED" in r_2a.stderr and "SILICON HANG" in r_2a.stderr, r_2a.stderr + r_2a.stdout
r_du = subprocess.run([str(PY), "-B", str(LAUNCHER), "--mode", "multi", "--lab-ff60p-dual"], capture_output=True, text=True, env=env)
assert r_du.returncode == 0 and "DEPRECATED" in r_du.stderr and "SILICON HALT" in r_du.stderr, r_du.stderr + r_du.stdout
print("  WARN OK  --lab-ff60p-2a & --lab-ff60p-dual emit prominent DEPRECATED CP-oracle hang/halt warnings")

# 5. Level 36 read-only telemetry wrapper (simulated camera) for every Level 37 menu + batch --telemetry all
print("\n=== 5. Level 36 read-only telemetry selftests ===")
tele = [
    "af_spot_custom_c2_v1",
    "astro_macro_lab_c2_v1",
    "bt_mic_c2_v1",
    "cinema_lab_label_c2_v1",
    "cinema_textures_c2_v1",
    "cp_wake_heal_c2_v1",
    "cp_wake_heal_lab_c2_v1",
    "cp_wake_heal_pal_c2_v1",
    "digital_slate_c2_v1",
    "dsqmenu_c2_v2",
    "evf_auto_debounce_c2_v1",
    "ff60p_menu_c2_v1",
    "film_fx_live_c2_v1",
    "film_recipes_c2_v1",
    "film_rolls_c2_v1",
    "focus_rack_c2_v1",
    "frame_guides_c2_v1",
    "ghost_overlay_c2_v1",
    "lcd_d65_cal_c2_v1",
    "mlut_ram_c2_v1",
    "motion_lab_c2_v1",
    "og_menu_c2_v1",
    "og_menu_pal_c2_v1",
    "pixel_shift_c2_v1",
    "precap_timeshift_c2_v1",
    "raw_stack_c2_v1",
    "scope_osd_c2_v1",
    "stills_fx_c2_v1",
    "cine_fiz_cue_c2_v1",
    "cinema_vitals_c2_v1",
    "lang_force_en_c2_v1",
    "lang_unlock_c2_v1",
    "pro_audio_lab_c2_v1",
    "session_snap_c2_v1",
    "hw_cinema_ctrl_c2_v1",
    "vertical_ntsc_c2_v1",
    "xpan_stills_c2_v1",
]
for d in tele:
    r = subprocess.run([str(PY), "-B", str(LAUNCHER), "--telemetry", d, "--selftest"], capture_output=True, text=True, env=env)
    assert r.returncode == 0 and "all checks passed; nothing was sent to any device" in r.stdout, f"telemetry {d}: {r.stderr[-400:]}"
    print(f"  PASS --telemetry {d:24s} --selftest (Level 36 read-only)")
for extra in ([], ["--pal"]):
    r = subprocess.run([str(PY), "-B", str(LAUNCHER), "--telemetry", "all", *extra, "--selftest"], capture_output=True, text=True, env=env)
    assert r.returncode == 0 and "ALL 58 LEVEL-36 TELEMETRY STEPS PASSED ONE-SESSION SELFTEST" in r.stdout, f"telemetry all {extra}: {r.stdout[-400:]}\n{r.stderr[-400:]}"
    tag = "all --pal" if extra else "all"
    print(f"  PASS --telemetry {tag:24s} --selftest (58/58 Level 36 one-session read-only)")

print(f"\nALL {len(modes)} SUITE PROFILES + {len(bad_combos)} CONFLICT GUARDS + 6 WARNING CHECKS + {len(tele) + 2} L36 TELEMETRY SELFTESTS PASSED!")
