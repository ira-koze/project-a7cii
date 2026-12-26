"""Automated WSL2 QEMU AArch64 & `appFw.so` Smoke-Test Harness for Sony ILCE-7CM2 (Ver. 2.01).

One-command end-to-end verification before any `.so` touches a real camera:
  python -B run_wave10_smoke.py --mode multi
  python -B run_wave10_smoke.py --mode multi --pal
  python -B run_wave10_smoke.py --mode multi --extra-pb <new_wave10_menu_design>
  python -B run_wave10_smoke.py --all-modes

Executes:
  1. Layer 1 (Live AArch64 Machine-Code Guest under WSL2 `unshare -Ur -m` + `qemu-aarch64-static`):
     - Maps real Ver. 2.01 `appFw.so`, `libObj.so`, `libmpr.so`, `libsencore.so`, `cpapp-b.bin` (+ DMM/DrvParam),
       and `av-cam.bin` (`0x401000000`) with genuine Linux `/proc/self/maps` & `/proc/self/mem`.
     - Runs every step's `libJit_c2_level*.so` `DT_INIT_ARRAY` constructor (`DONE`) + idempotent re-apply.
     - Auto-discovers EVERY patched Level 37 `pb_block` leaf across all 1,425 `appFw.so` leaves and
       executes real AArch64 calls to `cond()`, `avail()` (Stills/Movie/Playback), `get()`, `set(raw)` +
       `commit(alias)` across all `0..nrows-1` choices, restores initial mode, verifies `0x01xxxxxx`
       runtime label synthesis (`libObj::mktext` + `/proc/self/mem` RELRO write), and tests `libObj ops`.
     - Auto-discovers and executes all patched `appFw.so` `st_accessor` & direct-ADRP getter RX caves.
     - Walks the post-apply `appFw.so` process memory (`112` containers, `1,425` leaves, `5,424` options,
       both Red-Black trees `0x7602f70` & `0x7603030`, Fn/Custom Key/Dial tables, and `10,322` UXC icons).
     - Executes companion Level 36 read-only checks (`verdict: APPLIED`) and full reverse-order Put-Back
       (`Levels 38 -> 20 -> 17 -> 14 -> 6`), verifying clean stock restoration & `0` leaked DMM handles.
  2. Layer 2 (`chocotan/a7c2-qemu` Ver. 2.01 Asset Pin Verification & System/Menu Boot Probe when provisioned).

100% read-only on `apply_a7cii_suite.py`, `KIT_C2`, `TEST_C2`, and all `.so` files.
"""
import argparse
import hashlib
import json
import re
import sys
import time
from pathlib import Path

sys.dont_write_bytecode = True

_HERE = Path(__file__).resolve().parent
if (_HERE / "bench_paths.py").is_file():
    sys.path.insert(0, str(_HERE))
    import bench_paths as _BP
    MOD_ROOT = _BP.MOD_ROOT
    BENCH_DIR = _BP.SCRIPT_DIR
    _SUITE_DIR = _HERE.parent
else:
    MOD_ROOT = _HERE
    BENCH_DIR = MOD_ROOT / "qemu-bench"
    _SUITE_DIR = MOD_ROOT
KIT_CT6 = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_C2 = KIT_CT6 / "helper_c2"
TEST_C2 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(KIT_CT6))
sys.path.insert(0, str(BENCH_DIR))
sys.path.insert(0, str(MOD_ROOT))
sys.path.insert(0, str(_SUITE_DIR))

import apply_a7cii_suite as SUITE  # noqa: E402
import c2_level_run as C2_RUN      # noqa: E402
import open_gate_apply_c2 as OG    # noqa: E402
import layer1_qemu_harness as L1   # noqa: E402
import probe_layer2_a7c2_qemu as L2  # noqa: E402

SO_NAME_RE = re.compile(r"^libJit_c2_level(\d+)_(.+)\.so$")


def merged_pins() -> dict[tuple[int, str], str]:
    pins = dict(C2_RUN.PINS)
    pins.update(SUITE.CUSTOM_PINS)
    return pins


def sha256_bytes(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def resolve_so_readonly(level: int, design_or_path: str, pins: dict[tuple[int, str], str], strict_pins: bool = False) -> tuple[int, str, Path, str, str]:
    """Resolve `(level, design_or_path)` without ever copying or mutating files in KIT_C2/TEST_C2."""
    cand_path = Path(design_or_path)
    if cand_path.suffix == ".so" and cand_path.is_file():
        m = SO_NAME_RE.match(cand_path.name)
        lv = int(m.group(1)) if m else level
        des = m.group(2) if m else cand_path.stem
        sha = sha256_bytes(cand_path)
        want = pins.get((lv, des))
        pin_tag = "PINNED" if (want and sha == want) else ("WAVE10-UPDATED" if want else "EXTRA")
        if strict_pins and want and sha != want:
            raise SystemExit(f"STRICT-PIN MISMATCH for L{lv} {des}: got {sha}, expected {want}")
        return lv, des, cand_path.resolve(), sha, pin_tag

    design = design_or_path
    fname = f"libJit_c2_level{level}_{design}.so"
    want = pins.get((level, design))

    # Prefer TEST_C2 when recently rebuilt in Wave 10, falling back to KIT_C2
    candidates = [p for p in (TEST_C2 / fname, KIT_C2 / fname) if p.is_file()]
    if not candidates:
        raise FileNotFoundError(f"Missing {fname} in {TEST_C2} and {KIT_C2}")

    # If TEST_C2 and KIT_C2 differ, prefer TEST_C2 (active build tree) unless --strict-pins is set
    chosen = candidates[0]
    if strict_pins and want:
        for p in candidates:
            if sha256_bytes(p) == want:
                chosen = p
                break
    sha = sha256_bytes(chosen)
    if strict_pins and want and sha != want:
        raise SystemExit(f"STRICT-PIN MISMATCH for L{level} {design} ({chosen}): got {sha}, expected {want}")

    pin_tag = "PINNED" if (want and sha == want) else ("WAVE10-UPDATED" if want else "EXTRA")
    return level, design, chosen.resolve(), sha, pin_tag


def find_optional_companion_so(level: int, design: str, pins: dict[tuple[int, str], str], extra_dir: Path | None = None) -> Path | None:
    fname = f"libJit_c2_level{level}_{design}.so"
    dirs = []
    if extra_dir:
        dirs.append(extra_dir)
    dirs.extend([TEST_C2, KIT_C2])
    for d in dirs:
        p = d / fname
        if p.is_file():
            return p.resolve()
    _ = pins
    return None


def discover_unlisted_wave10_designs(pins: dict[tuple[int, str], str]) -> list[tuple[int, str, Path, str]]:
    known_designs = {des for (_, des) in pins}
    found: dict[tuple[int, str], tuple[Path, str]] = {}
    for folder in (TEST_C2, KIT_C2):
        if not folder.is_dir():
            continue
        for p in sorted(folder.glob("libJit_c2_level*.so")):
            m = SO_NAME_RE.match(p.name)
            if not m:
                continue
            lv, des = int(m.group(1)), m.group(2)
            if lv in (5, 13, 16, 19, 37) and des not in known_designs:
                found.setdefault((lv, des), (p.resolve(), sha256_bytes(p)))
    return [(lv, des, path, sha) for (lv, des), (path, sha) in sorted(found.items())]


def build_suite_steps_for_args(args, pins: dict[tuple[int, str], str]) -> tuple[str, list[dict], list[dict], list[dict]]:
    """Construct the exact ordered suite steps matching apply_a7cii_suite.py + any --extra-* overrides."""
    # Single source of truth: apply_a7cii_suite.validate_cli_args() + build_plan() (Wave 10 Phase 2).
    class CompatArgs:
        pass

    ca = CompatArgs()
    for attr in (
        "mode", "pal", "hevc25", "hevc30", "pro_bitrate", "si", "si_hevc", "legacy_4k", "precap",
        "no_dsq", "no_focusmap_og", "no_markers_og", "no_shutter", "no_fx3", "no_big6", "no_cineei", "no_main_ctrl", "no_sleepers",
        "no_battery", "no_big6_pro", "no_cinema_pro", "no_frontier", "no_scopes",
        "no_play2560", "no_play57proxy", "no_play_cinema", "no_film_rolls", "no_xpan", "no_stills_fx",
        "no_frame_guides", "no_film_recipes", "no_mlut_ram", "no_focus_rack", "no_cinema_lab", "no_pixel_shift", "no_ff60p",
        "no_digital_slate", "no_lcd_cal", "no_sd_unlock", "no_precap_timeshift", "no_evf_debounce", "no_cinema_textures", "no_astro_macro", "no_film_fx_live", "no_motion_lab", "no_raw_stack", "no_ghost_overlay", "no_pro_audio", "no_cinema_vitals", "no_cine_fiz", "no_session_snap", "no_proxy_autogate", "no_swipe_clean_ui", "no_hw_ctrl", "no_shutter_sound", "no_vertical_ntsc", "no_ddx", "no_auto_recog", "no_focus_hold", "no_ultra_hdr", "no_ibis_assist", "no_menu_icons", "no_rec_mag", "unfilter_lens", "arcade", "unlock_lang", "force_english", "imola_master", "tune_grain", "bt_mic", "bt_a2dp", "bt_earbud_mic", "field_triggers", "vintage_lens", "wifi_gallery", "apple_live_photo", "face_af_burst", "melanin_lab", "af_pro", "usb_mic", "qr_labs", "srt_monitor", "anamorphic_ibis", "tc_jamsync", "freed_vp", "midi_fiz", "no_wake_heal", "lab_wake_heal", "af_spot",
        "highfps_scope", "lab_scope120p", "lab_allfps", "lab_6k30p_scope", "lab_sq240p", "lab_58k_50p", "lab_og1080_hfr", "lab_og1080_120p", "lab_gate3_pal50", "lab_og30p_4k", "lab_scope30p_12b",
        "lab_pal50_ff", "lab_ff60p", "lab_ff60p_2a", "lab_ff60p_dual",
        "lab_ff60p_2d", "lab_ff60p_2d_4336", "lab_ff60p_2e", "lab_ff60p_2f", "lab_ff60p_og32", "lab_ff60p_baseline", "lab_raw_video",
    ):
        setattr(ca, attr, getattr(args, attr))
    ca.clear_result = None
    ca.remove_library = None
    SUITE.validate_cli_args(ca)

    family = "PAL" if (args.pal or args.mode in SUITE.PAL_ONLY_MODES) else "NTSC"
    for k, sha in SUITE.CUSTOM_PINS.items():
        C2_RUN.PINS.setdefault(k, sha)
    raw_plan: list[tuple[int, str]] = [(s[0], s[1]) for s in SUITE.build_plan(ca, OG)]

    # Append or replace Wave 10 --extra-cp / --extra-mp / --extra-pb / --extra-so modules!
    extra_specs: list[tuple[int, str]] = []
    for item in (args.extra_cp or []):
        extra_specs.append((16, item))
    for item in (args.extra_mp or []):
        extra_specs.append((19, item))
    for item in (args.extra_pb or []):
        extra_specs.append((37, item))
    for item in (args.extra_so or []):
        if ":" in item and not Path(item).is_file():
            lv_s, des_s = item.split(":", 1)
            extra_specs.append((int(lv_s), des_s))
        else:
            p = Path(item)
            m = SO_NAME_RE.match(p.name)
            if not m:
                raise SystemExit(f"--extra-so must be <level>:<design> or path to libJit_c2_level<L>_<design>.so: {item}")
            extra_specs.append((int(m.group(1)), str(p)))

    apply_steps = []
    for lv, des in raw_plan:
        rlv, rdes, path, sha, tag = resolve_so_readonly(lv, des, pins, strict_pins=args.strict_pins)
        apply_steps.append({"level": rlv, "design": rdes, "so_path": path, "sha256": sha, "pin_tag": tag})

    for lv, spec in extra_specs:
        rlv, rdes, path, sha, tag = resolve_so_readonly(lv, spec, pins, strict_pins=args.strict_pins)
        replaced = False
        for existing in apply_steps:
            if existing["level"] == rlv and existing["design"] == rdes:
                existing.update({"so_path": path, "sha256": sha, "pin_tag": tag})
                replaced = True
                break
        if not replaced:
            apply_steps.append({"level": rlv, "design": rdes, "so_path": path, "sha256": sha, "pin_tag": tag})

    check36_steps = []
    for st in apply_steps:
        if st["level"] == 37:
            c36 = find_optional_companion_so(36, st["design"], pins, extra_dir=st["so_path"].parent)
            if c36 is not None:
                check36_steps.append({"level": 36, "design": st["design"], "so_path": c36})

    putback_steps = []
    if not args.no_putback:
        for st in reversed(apply_steps):
            pb_lv = st["level"] + 1
            pb_so = find_optional_companion_so(pb_lv, st["design"], pins, extra_dir=st["so_path"].parent)
            if pb_so is None:
                raise FileNotFoundError(f"Missing companion put-back L{pb_lv} .so for {st['design']}")
            putback_steps.append({"level": pb_lv, "design": st["design"], "so_path": pb_so})

    return family, apply_steps, check36_steps, putback_steps


def run_single_profile(args, pins: dict[tuple[int, str], str], quiet_steps: bool = False) -> dict:
    t0 = time.monotonic()
    family, apply_steps, check36_steps, putback_steps = build_suite_steps_for_args(args, pins)

    if not quiet_steps:
        print("=" * 88)
        print(f"ILCE-7CM2 (Ver. 2.01) QEMU AArch64 Smoke Plan: mode={args.mode} ({family}), {len(apply_steps)} steps")
        print("=" * 88)
        for idx, st in enumerate(apply_steps, 1):
            print(f"  Step {idx:2d}: L{st['level']:2d} {st['design']:28s} [{st['sha256'][:12]}...] ({st['pin_tag']})")

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        test_reapply=not args.no_reapply,
        run_menu_walker=not args.no_walker,
    )

    if not args.no_layer2:
        shot = Path(args.screenshot_out).resolve() if args.screenshot_out else None
        rep["layer2_a7c2_qemu"] = L2.probe_layer2(
            screenshot_out=shot,
            run_live_boot_if_ready=args.layer2_boot,
        )
        if not rep["layer2_a7c2_qemu"]["firmware_pins"].get("ok"):
            rep["all_ok"] = False

    rep["profile"] = {
        "mode": args.mode,
        "family": family,
        "step_count": len(apply_steps),
        "updated_wave10_steps": [
            f"L{s['level']} {s['design']} ({s['sha256'][:12]})"
            for s in apply_steps
            if s["pin_tag"] != "PINNED"
        ],
    }
    rep["wall_ms"] = round((time.monotonic() - t0) * 1000.0, 2)

    if not quiet_steps:
        n_ap_ok = sum(1 for x in rep["apply_steps"] if x["ok"])
        n_re_ok = sum(1 for x in rep["apply_steps"] if x["reapply_ok"])
        n_c36_ok = sum(1 for x in rep["check36_steps"] if x["ok"])
        n_pb_ok = sum(1 for x in rep["putback_steps"] if x["ok"])
        rx = rep["rx_cave_hooks"]
        hs = rep["hal_stats"]
        pbc = rep["putback_clean"]

        print("\n--- Layer 1: Live AArch64 Process & Callback Execution (`qemu-aarch64-static`) ---")
        print(f"  Apply constructors   : {n_ap_ok}/{len(rep['apply_steps'])} DONE")
        if not args.no_reapply:
            print(f"  Idempotent re-apply  : {n_re_ok}/{len(rep['apply_steps'])} PASS")
        print(f"  Level 37 pb_blocks   : {len(rep['pb_callbacks'])} patched menu leaves discovered & exercised ({hs['pb_commits_executed']} live commits, {hs['mktext_labels']} runtime 0x01xxxxxx labels):")
        for leaf in rep["pb_callbacks"]:
            status = "PASS" if leaf["ok"] else "FAIL"
            print(
                f"    [{status}] didx={leaf['didx']:5s} leaf_va={leaf['leaf_va']} sid={leaf['sid']:5s} "
                f"nrows={leaf['nrows']} transitions={leaf['transitions_ok']}/{leaf['nrows']} "
                f"mode_guard={'OK' if leaf.get('mode_guard_ok', True) else 'FAIL'} "
                f"avail(S/M/PB)=({leaf['avail_stills']},{leaf['avail_movie']},{leaf['avail_playback']}) "
                f"rt_labels={1 if leaf['leaf_title_runtime'] else 0}+{leaf['row_runtime_labels']} "
                f"aliases={leaf['aliases']}"
            )
        print(
            f"  appFw RX cave hooks  : {rx['st_accessor_ok']}/{rx['st_accessor_run']} st_accessors + "
            f"{rx['direct_getters_ok']}/{rx['direct_getters_run']} direct-ADRP getters PASS ({rx['callback_phase_ms']:.1f} ms)"
        )
        pbr = rep.get("pb_aspect_bridge")
        if pbr and pbr.get("expected"):
            br_st = "PASS" if pbr.get("ok") else "FAIL"
            dc_tag = "via cave_hook_decclose" if pbr.get("decclose_tested") else "direct"
            print(
                f"  PB Aspect 0x459f10   : {br_st} (present={pbr.get('present')}, 2.4:1->3:2->16:9 reset {dc_tag}, "
                f"CP[0x1157d0]={pbr.get('cp_pb_final')})"
            )
        print(f"  Level 36 APPLIED chk : {n_c36_ok}/{len(rep['check36_steps'])} APPLIED")
        if not args.no_putback:
            print(
                f"  Reverse Put-Back     : {n_pb_ok}/{len(rep['putback_steps'])} DONE "
                f"(appFw .text stock={pbc['appfw_text_restored']}, CP diff bytes={pbc['cp_diff_bytes']}, "
                f"DMM alloc/free={hs['dmm_alloc']}/{hs['dmm_free']})"
            )

        if "menu_walker" in rep:
            mw = rep["menu_walker"]
            w_status = "PASS" if mw["ok"] else "FAIL"
            print(f"\n--- Post-Apply `appFw.so` Menu-Tree, RB-Tree & UXC Icon Walker [{w_status}] ---")
            print(
                f"  Walked {mw['containers_walked']} containers ({mw['container_children_checked']} children), "
                f"{mw['leaves_walked']} leaves ({mw['leaf_rows_walked']} rows), {mw['option_index_checked']} option_index slots"
            )
            print(
                f"  RB-trees: 0x7602f70={mw['rbtree_opt_nodes']} nodes, 0x7603030={mw['rbtree_evt_nodes']} nodes | "
                f"Patched leaves={mw['patched_leaves_count']} | Fn words={mw['fn_changed_words']} | "
                f"CustomKey words={mw['custom_key_changed_words']} | UXC icons verified={len(mw['uxc_modified_icons_verified'])}/{mw['uxc_icons_indexed']}"
            )
            for err in mw.get("errors", []):
                print(f"  !! WALKER ERROR: {err}")

        if "menu_list_bounds" in rep:
            mlb = rep["menu_list_bounds"]
            b_st = "PASS" if mlb.get("ok") else "FAIL"
            t0_desc = ", ".join(f"G{g['group']:02d}={g['n_items']}(gid={g['gid']})" for g in mlb.get("tab0_groups", []))
            print(
                f"  Menu List Bounds [{b_st}]: tab0_n_groups={mlb.get('tab0_n_groups')} [{t0_desc}] | "
                f"cid=0x008={mlb.get('cont_008_children')} (limits <= {mlb.get('max_group_items_limit')}/{mlb.get('max_container_children_limit')})"
            )
        if "live_leaf_row_leaks" in rep:
            ll = rep["live_leaf_row_leaks"]
            l_st = "PASS" if ll.get("ok") else "FAIL"
            print(
                f"  Live-Leaf Leaks  [{l_st}]: leaks={len(ll.get('leaks', []))} across "
                f"{ll.get('live_leaves_checked', 0)} live leaves / {ll.get('live_rows_checked', 0)} rows"
            )

        if "layer2_a7c2_qemu" in rep:
            l2 = rep["layer2_a7c2_qemu"]
            fp = l2["firmware_pins"]
            print(f"\n--- Layer 2: `chocotan/a7c2-qemu` Asset Pins & System VM Status ---")
            print(
                f"  Ver. 2.01 pins       : {'PASS' if fp['ok'] else 'FAIL'} "
                f"(INPUTS {fp.get('inputs_verified')}, KEYS {fp.get('keys_verified')})"
            )
            print(f"  Full-system VM       : {l2['status']} (setup: qemu-bench/setup_wsl2_a7c2_qemu.sh)")

        verdict = "PASS" if rep.get("all_ok") else "FAIL"
        print("\n" + "=" * 88)
        print(
            f"SMOKE VERDICT: {verdict} | AArch64 guest={rep['total_guest_ms']:.0f} ms | "
            f"WSL2 total={rep['wsl_total_ms']:.0f} ms | Wall={rep['wall_ms']:.0f} ms"
        )
        print("=" * 88)

    return rep


def build_arg_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument(
        "--mode",
        choices=("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "shutter-only", "menus-only"),
        default="multi",
        help="Suite mode profile to smoke-test (default: multi)",
    )
    ap.add_argument("--pal", action="store_true", help="PAL (25p) instead of NTSC (24p)")
    ap.add_argument("--hevc25", action="store_true", help="PAL 25p 10-bit 4:2:2 HEVC (hevc25_c2_v1)")
    ap.add_argument("--hevc30", action="store_true", help="NTSC 30p 10-bit 4:2:2 HEVC (hevc25_c2_v1)")
    ap.add_argument("--pro-bitrate", action="store_true", help="4k/menus-only High-Bitrate 4K Cinema Encoder")
    ap.add_argument("--si", action="store_true", help="5.7k XAVC S-I AVC")
    ap.add_argument("--si-hevc", action="store_true", help="5.7k XAVC S-I HEVC 300 Mbps")
    ap.add_argument("--legacy-4k", action="store_true", help="Legacy unconditional 4K Open Gate")
    ap.add_argument("--precap", action="store_true", help="Experimental Pre-Capture (requires --no-sleepers)")

    ap.add_argument("--no-dsq", action="store_true")
    ap.add_argument("--no-focusmap-og", action="store_true")
    ap.add_argument("--no-markers-og", action="store_true")
    ap.add_argument("--no-shutter", action="store_true")
    ap.add_argument("--no-fx3", action="store_true")
    ap.add_argument("--no-big6", action="store_true")
    ap.add_argument("--no-cineei", action="store_true")
    ap.add_argument("--no-main-ctrl", action="store_true")
    ap.add_argument("--no-sleepers", action="store_true")
    ap.add_argument("--no-battery", action="store_true")
    ap.add_argument("--no-big6-pro", action="store_true")
    ap.add_argument("--no-cinema-pro", action="store_true")
    ap.add_argument("--no-frontier", action="store_true")
    ap.add_argument("--no-scopes", action="store_true")
    ap.add_argument("--no-play2560", action="store_true")
    ap.add_argument("--no-play57proxy", action="store_true")
    ap.add_argument("--no-play-cinema", action="store_true")
    ap.add_argument("--no-film-rolls", action="store_true")
    ap.add_argument("--no-xpan", action="store_true")
    ap.add_argument("--no-stills-fx", action="store_true")
    ap.add_argument("--no-frame-guides", action="store_true")
    ap.add_argument("--no-film-recipes", action="store_true")
    ap.add_argument("--no-mlut-ram", action="store_true")
    ap.add_argument("--no-focus-rack", action="store_true")
    ap.add_argument("--no-cinema-lab", action="store_true")
    ap.add_argument("--no-pixel-shift", action="store_true")
    ap.add_argument("--no-ff60p", action="store_true")
    ap.add_argument("--no-digital-slate", action="store_true")
    ap.add_argument("--no-lcd-cal", action="store_true")
    ap.add_argument("--no-sd-unlock", action="store_true")
    ap.add_argument("--no-precap-timeshift", action="store_true")
    ap.add_argument("--no-evf-debounce", action="store_true")
    ap.add_argument("--no-cinema-textures", action="store_true")
    ap.add_argument("--no-astro-macro", action="store_true")
    ap.add_argument("--no-film-fx-live", action="store_true")
    ap.add_argument("--no-motion-lab", action="store_true")
    ap.add_argument("--no-raw-stack", action="store_true")
    ap.add_argument("--no-ghost-overlay", action="store_true")
    ap.add_argument("--no-pro-audio", action="store_true")
    ap.add_argument("--no-cinema-vitals", action="store_true")
    ap.add_argument("--no-cine-fiz", action="store_true")
    ap.add_argument("--no-session-snap", action="store_true")
    ap.add_argument("--no-proxy-autogate", action="store_true")
    ap.add_argument("--no-swipe-clean-ui", action="store_true")
    ap.add_argument("--no-hw-ctrl", action="store_true")
    ap.add_argument("--no-shutter-sound", action="store_true")
    ap.add_argument("--no-vertical-ntsc", action="store_true")
    ap.add_argument("--no-ddx", action="store_true")
    ap.add_argument("--no-auto-recog", action="store_true")
    ap.add_argument("--no-focus-hold", action="store_true")
    ap.add_argument("--no-ultra-hdr", action="store_true")
    ap.add_argument("--no-ibis-assist", action="store_true")
    ap.add_argument("--no-menu-icons", action="store_true")
    ap.add_argument("--no-rec-mag", action="store_true")
    ap.add_argument("--unfilter-lens", action="store_true", help="Wave 33.0 Opt-In 3rd-Party Lens Unfilter & 12-Bit E-Shutter Burst Lab")
    ap.add_argument("--arcade", "--arcade-optin", dest="arcade", action="store_true", help="Wave 34.0 Opt-In Camera Arcade Suite")
    ap.add_argument("--unlock-lang", action="store_true")
    ap.add_argument("--force-english", action="store_true")
    ap.add_argument("--imola-master", action="store_true", help="Wave 27 Opt-In Imola2 Hardware Cinema Mastering (SM_NONE + SAO=0 + DBF=-6)")
    ap.add_argument("--tune-grain", action="store_true", help="Legacy Wave 25 Opt-In Imola2 --tune-grain (prefer --imola-master)")
    ap.add_argument("--bt-mic", action="store_true", help="Wave 28 Opt-In Relocated Camera-Side Bluetooth Wireless Mic (avcam_bt_audio + bt_mic)")
    ap.add_argument("--bt-a2dp", action="store_true", help="Wave 35 Opt-In Wireless Bluetooth A2DP Headphone Monitoring (bt_a2dp_mon_c2_v1)")
    ap.add_argument("--bt-earbud-mic", action="store_true", help="Wave 36 Opt-In Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (bt_earbud_mic_c2_v1 + avcam_bt_audio)")
    ap.add_argument("--field-triggers", action="store_true", help="Wave 36 Opt-In Trap/Motion/Lightning/Clap Field Triggers (field_triggers_c2_v1)")
    ap.add_argument("--vintage-lens", action="store_true", help="Wave 36 Opt-In Vintage Manual Lens Sharpness Bar & 8-Slot Auto-IBIS Bank (vintage_lens_c2_v1)")
    ap.add_argument("--wifi-gallery", action="store_true", help="Wave 36 Opt-In PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & .cube Uploader (wifi_gallery_c2_v1)")
    ap.add_argument("--apple-live-photo", action="store_true", help="Wave 37 Opt-In Full-Frame Apple Live Photo Paired JPEG + .MOV (apple_live_photo_c2_v1)")
    ap.add_argument("--face-af-burst", action="store_true", help="Wave 37 Opt-In Face-Only Video AF Hold & Smart Burst Buffer Throttle (face_af_burst_c2_v1)")
    ap.add_argument("--melanin-lab", action="store_true", help="Wave 38 Opt-In Real-Tone Melanin Cinema Lab: MST 1-10 False Color + 4 Spectral MLUTs + Spot Meter (melanin_tone_c2_v1)")
    ap.add_argument("--af-pro", action="store_true", help="Wave 38 Opt-In AF Pro & Melanin-Safe Face AE Tuning (af_pro_tune_c2_v1)")
    ap.add_argument("--usb-mic", action="store_true", help="Wave 39 Opt-In USB-C UAC2 Digital Wireless Mic (usb_audio_mic_c2_v1 + avcam_bt_audio)")
    ap.add_argument("--qr-labs", action="store_true", help="Wave 39 Opt-In Optical QR Sync & On-Screen Crew QR Renderer (qr_labs_c2_v1)")
    ap.add_argument("--srt-monitor", action="store_true", help="Wave 39 Opt-In Native Hardware SRT (:9000) + PIN Browser Live Monitor (:8089, srt_stream_c2_v1)")
    ap.add_argument("--anamorphic-ibis", action="store_true", help="Wave 39 Opt-In True Anamorphic IBIS Directional Scaling + 90deg Vertiscope Auto-Sync (anamorphic_ibis_c2_v1)")
    ap.add_argument("--tc-jamsync", action="store_true", help="Wave 43 Opt-In Dual-Mode Studio Timecode Jam-Sync (tc_jamsync_c2_v1 + avcam_bt_audio)")
    ap.add_argument("--freed-vp", action="store_true", help="Wave 43 Opt-In Native FreeD D1 60Hz VP Tracker + camdkit Sidecar Logger (freed_vp_c2_v1)")
    ap.add_argument("--midi-fiz", action="store_true", help="Wave 43 Opt-In Zero-Motor USB-C MIDI/HID Cinema FIZ Deck (midi_fiz_c2_v1)")
    ap.add_argument("--no-wake-heal", action="store_true")
    ap.add_argument("--lab-wake-heal", action="store_true")
    ap.add_argument("--af-spot", action="store_true", help="Wave 24 Opt-In Custom Spot AF Box XS/XL & Cinema Bars (requires --no-wake-heal on Flagship 2F/PAL)")
    ap.add_argument("--highfps-scope", action="store_true", help="Mode A S35 4K 2.4:1 (3840x1600) @ 50p/60p (--mode menus-only)")
    ap.add_argument("--lab-allfps", action="store_true", help="Wave 30 Opt-In Lab R&D: Unified All-FPS 3:2 Open Gate (--mode menus-only)")
    ap.add_argument("--lab-6k30p-scope", action="store_true", help="Wave 31 Opt-In Lab R&D: 12-Bit 6K 5760x2400 2.40:1 CinemaScope @ 29.97p (--mode menus-only)")
    ap.add_argument("--lab-sq240p", action="store_true", help="Wave 32 Opt-In Lab R&D: True 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q (--mode menus-only)")
    ap.add_argument("--lab-58k-50p", action="store_true", help="Wave 35 Opt-In Lab R&D: 5.8K (5760x2400) 12-Bit Unbinned PAL 50p + FF 3.5K Oversampled 1080p 50/59.94p (--mode menus-only)")
    ap.add_argument("--lab-scope120p", action="store_true", help="Wave 22 Opt-In Lab R&D: Non-Licensed 100%% FF 2.40:1 CinemaScope @ 119.88p/100p (--mode menus-only)")
    ap.add_argument("--lab-og1080-hfr", action="store_true", help="Wave 24 Opt-In Lab R&D: 1080p 3:2 Open Gate @ 50/59.94/100p PAL (--mode menus-only)")
    ap.add_argument("--lab-og1080-120p", action="store_true", help="Wave 28 Opt-In Lab R&D: 1080p 3:2 Open Gate @ 119.88p NTSC / 100p PAL (Winner A4, --mode menus-only)")
    ap.add_argument("--lab-gate3-pal50", action="store_true", help="Wave 24 Opt-In Lab R&D: Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1 (--mode menus-only --pal)")
    ap.add_argument("--lab-og30p-4k", action="store_true", help="Wave 27 Opt-In Lab R&D: Full-Frame 4K 3:2 Open Gate @29.97p (+20.96ms, 0 V-ROI, --mode menus-only)")
    ap.add_argument("--lab-scope30p-12b", action="store_true", help="Wave 27 Opt-In Lab R&D: 12-bit Unbinned 4K 2.40:1 CinemaScope @29.97p (+12.23ms, --mode menus-only)")
    ap.add_argument("--lab-raw-video", action="store_true", help="Wave 34 Path A Opt-In Lab R&D: Continuous 24p Internal Bayer RAW Video (raw_video_cp_c2_v1 + raw_video_c2_v1)")
    ap.add_argument("--lab-pal50-ff", action="store_true", help="Lab R&D Mode B: PAL 50p 95%%-FF 2.4:1 (requires --pal)")
    ap.add_argument("--lab-ff60p-2f", action="store_true", help="Wave 19e Native-0x0821 8-Lane Dual-Core Gate 2F FF 4K 60p (ff60p_2f_8lane_c2_v1, 8-lane MODE_SEL=0x08 r0111=0/r0652=3/r07d9=0 + live same-mode 0x0821->0x0821 SPI+SLVS-EC toggle, default-OFF)")
    ap.add_argument("--lab-ff60p-2e", action="store_true", help="Wave 19d Native-0x0821 Dual-Core Gate 2E v2 FF 4K 60p (ff60p_2e_v2_c2_v1, 6-lane 0x5002 SPI; superseded by --lab-ff60p-2f)")
    ap.add_argument("--lab-ff60p-2d", action="store_true", help="[DEPRECATED] Legacy Wave 19b Gate 2D-Fixed (use --lab-ff60p-2e)")
    ap.add_argument("--lab-ff60p-2d-4336", action="store_true", help="[DEPRECATED] Legacy Wave 19b Gate 2D-Fixed 4336 (use --lab-ff60p-2e)")
    ap.add_argument("--lab-ff60p-2a", action="store_true", help="[DEPRECATED] Lab R&D Gate 2A: MODE_SEL=0x08 2:1 H-decim probe")
    ap.add_argument("--lab-ff60p", action="store_true", help="Lab R&D Gate 2B Mode C: Uncropped FF 3.5K->4K 60p")
    ap.add_argument("--lab-ff60p-dual", action="store_true", help="[DEPRECATED] Lab R&D Gate 2C: True Dual-Core 3504x1968 -> 4K 60p")
    ap.add_argument("--lab-ff60p-og32", action="store_true", help="Lab R&D Mode C: 3:2 Open Gate 60p/50p companion")
    ap.add_argument("--lab-ff60p-baseline", action="store_true", help="Lab R&D Gate 1: 0x0b20 12-bit Control Baseline")

    # Wave 10 candidate injection & batch verification flags
    ap.add_argument("--extra-pb", action="append", default=[], help="Append/override Level 37 design name or .so path")
    ap.add_argument("--extra-mp", action="append", default=[], help="Append/override Level 19 design name or .so path")
    ap.add_argument("--extra-cp", action="append", default=[], help="Append/override Level 16 design name or .so path")
    ap.add_argument("--extra-so", action="append", default=[], help="Append/override <level>:<design> or .so path")
    ap.add_argument("--discover-wave10", action="store_true", help="List unlisted Wave 10 candidate .so modules in helper_c2")
    ap.add_argument("--all-modes", action="store_true", help="Run full multi-profile QEMU AArch64 smoke matrix")
    ap.add_argument("--strict-pins", action="store_true", help="Fail if any step .so differs from apply_a7cii_suite.py pins")
    ap.add_argument("--no-putback", action="store_true", help="Skip reverse-order Put-Back verification")
    ap.add_argument("--no-reapply", action="store_true", help="Skip idempotent re-apply verification")
    ap.add_argument("--no-walker", action="store_true", help="Skip post-apply appFw.so menu-tree walker")
    ap.add_argument("--no-layer2", action="store_true", help="Skip Layer 2 a7c2-qemu pin/status check")
    ap.add_argument("--layer2-boot", action="store_true", help="Attempt live Layer 2 qemu-system-aarch64 boot if ready")
    ap.add_argument("--screenshot-out", default=None, help="Output PNG path if Layer 2 captures OSD screenshot")
    ap.add_argument("--json-out", default=None, help="Write full structured JSON smoke report to path")
    return ap


def main() -> int:
    ap = build_arg_parser()
    args = ap.parse_args()
    pins = merged_pins()

    if args.discover_wave10:
        unlisted = discover_unlisted_wave10_designs(pins)
        print(f"Discovered {len(unlisted)} unlisted candidate apply .so module(s) in helper_c2:")
        for lv, des, path, sha in unlisted:
            print(f"  L{lv:2d} {des:30s} [{sha[:12]}...] -> {path}")
        if not args.all_modes and len(sys.argv) == 2:
            return 0

    if args.all_modes:
        matrix = [
            ["--mode", "multi"],
            ["--mode", "multi", "--pal"],
            ["--mode", "multi", "--hevc30"],
            ["--mode", "multi", "--pal", "--hevc25"],
            ["--mode", "multi", "--lab-ff60p"],
            ["--mode", "multi", "--lab-ff60p-og32"],
            ["--mode", "multi", "--lab-ff60p-baseline"],
            ["--mode", "multi", "--pal", "--lab-pal50-ff"],
            ["--mode", "4k"],
            ["--mode", "4k", "--pro-bitrate"],
            ["--mode", "5.7k"],
            ["--mode", "5.7k", "--pal"],
            ["--mode", "6.9k"],
            ["--mode", "6.1k", "--hevc25"],
            ["--mode", "6.5k"],
            ["--mode", "5.7k-4x3"],
            ["--mode", "menus-only"],
            ["--mode", "menus-only", "--lab-ff60p"],
            ["--mode", "menus-only", "--lab-ff60p-baseline"],
            ["--mode", "menus-only", "--highfps-scope"],
            ["--mode", "menus-only", "--precap", "--no-sleepers"],
            ["--mode", "shutter-only"],
            ["--mode", "menus-only", "--no-dsq"],
            ["--mode", "multi", "--no-cinema-lab", "--no-film-recipes"],
            ["--mode", "multi", "--no-dsq", "--no-film-rolls", "--no-xpan", "--no-stills-fx"],
        ]
        all_reports = []
        t_batch0 = time.monotonic()
        print(f"=== Running Full {len(matrix)}-Profile QEMU AArch64 Smoke Matrix ===")
        failures = 0
        for flags in matrix:
            sub_flags = flags + ["--no-layer2"] + (["--strict-pins"] if args.strict_pins else [])
            sub_args = ap.parse_args(sub_flags)
            rep = run_single_profile(sub_args, pins, quiet_steps=True)
            ok = bool(rep.get("all_ok"))
            if not ok:
                failures += 1
            label = " ".join(flags)
            pb_cnt = len(rep["pb_callbacks"])
            commits = rep["hal_stats"]["pb_commits_executed"]
            print(
                f"  [{'PASS' if ok else 'FAIL'}] {label:44s} -> "
                f"{rep['profile']['step_count']:2d} steps, {pb_cnt} pb_menus ({commits:2d} commits), "
                f"guest={rep['total_guest_ms']:6.0f} ms, wall={rep['wall_ms']:6.0f} ms"
            )
            all_reports.append({"flags": flags, "ok": ok, "summary": rep["profile"], "guest_ms": rep["total_guest_ms"]})
        l2_rep = L2.probe_layer2(run_live_boot_if_ready=False)
        batch_ms = (time.monotonic() - t_batch0) * 1000.0
        print(
            f"\nBATCH SUMMARY: {len(matrix) - failures}/{len(matrix)} profiles PASSED on QEMU AArch64 "
            f"(Layer 2 Ver. 2.01 pins={'PASS' if l2_rep['firmware_pins']['ok'] else 'FAIL'}, total={batch_ms / 1000.0:.1f}s)"
        )
        if args.json_out:
            Path(args.json_out).write_text(
                json.dumps({"all_ok": failures == 0, "profiles": all_reports, "layer2": l2_rep}, indent=2) + "\n",
                encoding="utf8",
            )
        return 0 if failures == 0 else 1

    rep = run_single_profile(args, pins)
    if args.json_out:
        Path(args.json_out).write_text(json.dumps(rep, indent=2) + "\n", encoding="utf8")
    return 0 if rep.get("all_ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
