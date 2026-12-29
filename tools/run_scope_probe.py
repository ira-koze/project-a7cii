#!/usr/bin/env python3
"""
run_scope_probe.py — Standalone 3-second ZERO-WRITE USB runner for `scope_probe_c2_v1`
                     on Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Wraps `c2_level_run` + `ct6_level1_run` WITHOUT modifying any existing suite files:
  - Registers pinned Level 31 `libJit_c2_level31_scope_probe_c2_v1.so` (100% read-only)
  - Supports `--selftest`, `--dry-run`, `--remove-only`, and `--go --firmware-shown 2.01`
  - After a live `--go` run, automatically locates the newly saved `readcheck_result.txt`
    in `camera_private/` and prints the decoded `parse_scope_probe.py` GO/NO-GO report!

Usage:
  python -B run_scope_probe.py --selftest
  python -B run_scope_probe.py --dry-run
  python -B run_scope_probe.py --go --firmware-shown 2.01
"""

import argparse
import hashlib
import os
import sys
from pathlib import Path


def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, here.parent, here.parent.parent, Path.cwd()):
        if (cand / "a7cii-open-gate-test").is_dir() or (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand.resolve()
    return Path.cwd().resolve()


TOOLS_DIR = Path(__file__).resolve().parent
MOD_ROOT = _resolve_mod_root()
CT6_DIR  = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
CAM_PRIV = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "camera_private"

PROBE_LEVEL  = 31
PROBE_DESIGN = "scope_probe_c2_v1"
PROBE_SO     = "libJit_c2_level31_scope_probe_c2_v1.so"
PROBE_SHA256 = "542713dbee8cd90b9817b5bdbea1aff2228d70456d23d0dbf045fd103097c6ec"


def main() -> int:
    ap = argparse.ArgumentParser(description="Run 100% read-only a7C II scope_probe_c2_v1 over USB")
    ap.add_argument("--selftest", action="store_true", help="Run full CT6 simulated-camera self-test (no USB)")
    ap.add_argument("--dry-run",  action="store_true", help="Print exact plan without touching USB")
    ap.add_argument("--go",       action="store_true", help="Run live 3-second zero-write probe over USB")
    ap.add_argument("--remove-only", action="store_true", help="Only delete a leftover library from camera")
    ap.add_argument("--firmware-shown", default=None, help="Required with --go: must be 2.01")
    ap.add_argument("--remove-library", default=None, help="Optional SHA-256 of an unknown leftover library")
    args = ap.parse_args()

    so_path = CT6_DIR / "helper_c2" / PROBE_SO
    if not so_path.is_file():
        raise SystemExit(f"Missing {so_path}; run build_scope_probe_v1.py first.")
    actual_sha = hashlib.sha256(so_path.read_bytes()).hexdigest()
    if actual_sha != PROBE_SHA256:
        raise SystemExit(f"SHA-256 mismatch on {so_path.name}: got {actual_sha}, pinned {PROBE_SHA256}")

    sys.path.insert(0, str(CT6_DIR))
    sys.path.insert(0, str(TOOLS_DIR))
    sys.path.insert(0, str(MOD_ROOT))
    import c2_level_run as C2
    import ct6_level1_run as R
    import parse_scope_probe as PSP

    # Build exact argv for ct6_level1_run.main() and extract --remove-library BEFORE C2.install()!
    argv = [
        "c2_level_run.py",
        "--level", str(PROBE_LEVEL),
        "--design", PROBE_DESIGN,
    ]
    if args.remove_library:
        argv += ["--remove-library", args.remove_library]
    if args.selftest:
        argv.append("--selftest")
    elif args.dry_run:
        argv.append("--dry-run")
    elif args.remove_only:
        argv += ["--go", "--remove-only", "--firmware-shown", args.firmware_shown or "2.01", "--library-sha256", PROBE_SHA256]
    elif args.go:
        if args.firmware_shown != "2.01":
            raise SystemExit("Live probe requires --go --firmware-shown 2.01 (camera in Movie Live View!). Nothing sent.")
        argv += ["--go", "--firmware-shown", "2.01", "--library-sha256", PROBE_SHA256]
    else:
        ap.error("specify one of --selftest, --dry-run, --go --firmware-shown 2.01, or --remove-only")

    # Register our read-only Level 31 probe in memory only (0 edits to c2_level_run.py / ct6_level1_run.py)
    C2.PINS[(PROBE_LEVEL, PROBE_DESIGN)] = PROBE_SHA256
    cleaned_argv = C2.take_remove_library(argv)
    C2.install()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, C2.c, service_required=bool(args.go or args.remove_only))

    before = set(CAM_PRIV.glob("CT6_*")) if CAM_PRIV.is_dir() else set()
    sys.argv = cleaned_argv
    R.main()

    # After any live --go or --remove-only run, verify session status, helper absence, and result file!
    if args.go or args.remove_only:
        import json as _json
        after = sorted(set(CAM_PRIV.glob("CT6_*")) - before) if CAM_PRIV.is_dir() else []
        if not after:
            print("ERROR: No new CT6 session folder created by run_scope_probe.py.")
            return 1
        newest = after[-1]
        mpath = newest / "manifest.json"
        if not mpath.is_file():
            print(f"ERROR: missing manifest.json in {newest.name}.")
            return 1
        try:
            m = _json.loads(mpath.read_text(encoding="utf-8"))
        except Exception as exc:
            print(f"ERROR: malformed manifest.json in {newest.name}: {exc}")
            return 1
        ct6 = (m.get("results") or {}).get("ct6") or {}
        if m.get("status") != "completed":
            print(f"ERROR: scope probe session {newest.name} did not complete (status={m.get('status')!r}).")
            return 1
        if ct6.get("library_on_camera_after") is not False:
            print(f"ERROR: helper /tmp/jiritsu/libJit.so removal not confirmed in {newest.name} (library_on_camera_after={ct6.get('library_on_camera_after')!r}).")
            return 1
        if args.go and not args.remove_only:
            decoded = False
            for d in reversed(after):
                rc_file = d / "readcheck_result.txt"
                if rc_file.is_file():
                    print(f"\n=== Auto-Decoding {rc_file} ===")
                    res = PSP.parse_probe_text(rc_file.read_text(encoding="utf-8", errors="replace"))
                    print(PSP.format_report(res))
                    decoded = True
                    break
            if not decoded:
                print("ERROR: No readcheck_result.txt was captured by scope probe.")
                return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
