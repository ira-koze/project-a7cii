#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

stage_sd_card.py — Offline SD-Card Stager for `project_a7cii_bridge.so`

Reads a verified Project a7C II suite plan (AP-only Menus & Tools OR full
volatile-RAM Flagship NTSC/PAL including 0-CP-NAND cp_wake_heal), copies the
exact compiled `libJit_c2_*.so` steps into an offline SD staging directory under
`<out>/pilot/modules/project_a7cii_bridge/`, and generates a SHA-256-pinned
`profile.txt` + `/pilot/modules.json`.

Strictly offline: NEVER opens USB or touches any camera.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent
MAX_STEP_BYTES = 65_536


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def resolve_project_a7cii_repo(explicit: Path | None) -> Path:
    if explicit is not None:
        return explicit
    env = os.environ.get("PROJECT_A7CII_REPO")
    if env:
        return Path(env)
    for cand in (
        ROOT.parent,
        ROOT.parent / "sony-a7cii-feature-research",
        ROOT.parent / "project-a7cii",
    ):
        if (cand / "tools" / "apply_a7cii_suite.py").is_file():
            return cand
    raise FileNotFoundError("Could not locate Project a7C II repo; pass --a7cii-repo <path>")


def resolve_helper_c2_dir(explicit: Path | None, a7cii_repo: Path) -> Path:
    if explicit is not None:
        return explicit
    for base in (a7cii_repo.parent, ROOT.parent):
        for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1"):
            cand = base / name / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
            if cand.is_dir():
                return cand
    raise FileNotFoundError("Could not locate helper_c2 directory; pass --helper-c2 <path>")


def classify_step_kind(level: int) -> str:
    if level in (5, 6, 7, 13, 14, 16, 17):
        return "cp"
    if level in (18, 19, 20):
        return "av"
    return "ap"


def _safe_child_file(base_dir: Path, raw_name: object, label: str) -> Path:
    """Enforce basename-only, non-symlink, and strict containment under base_dir."""
    if not isinstance(raw_name, str) or not raw_name or raw_name in (".", ".."):
        raise ValueError(f"Unsafe {label} filename: {raw_name!r}")
    if "/" in raw_name or "\\" in raw_name or "\x00" in raw_name or Path(raw_name).name != raw_name:
        raise ValueError(f"Unsafe {label} filename (must be basename only): {raw_name!r}")
    if base_dir.is_symlink():
        raise ValueError(f"Refusing symlinked directory for {label}: {base_dir}")
    base_resolved = base_dir.resolve()
    cand = base_dir / raw_name
    if cand.is_symlink():
        raise ValueError(f"Refusing symlinked {label} file: {raw_name!r}")
    resolved = cand.resolve()
    if not resolved.is_relative_to(base_resolved):
        raise ValueError(f"{label} escapes directory root: {raw_name!r}")
    return resolved


def verify_staged_sd_files(sd_root: Path) -> None:
    """Audit modules.json and profile.txt filenames for basename-only, non-symlink, and containment."""
    if sd_root.is_symlink():
        raise ValueError(f"Refusing symlinked SD root: {sd_root}")
    pilot_dir = sd_root / "pilot"
    if pilot_dir.is_symlink():
        raise ValueError(f"Refusing symlinked pilot directory: {pilot_dir}")
    manifest_path = _safe_child_file(pilot_dir, "modules.json", "modules.json")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    mods_dir = pilot_dir / "modules"
    if mods_dir.is_symlink():
        raise ValueError(f"Refusing symlinked modules directory: {mods_dir}")
    for entry in manifest.get("modules", []):
        if not isinstance(entry, dict):
            raise ValueError("Malformed module entry in modules.json")
        mp = _safe_child_file(mods_dir, entry.get("name"), "modules.json module")
        if not mp.is_file():
            raise FileNotFoundError(f"Staged module missing: {mp}")
        if sha256_file(mp) != str(entry.get("sha256", "")).lower():
            raise ValueError(f"SHA-256 mismatch on staged module: {mp.name}")
    bridge_dir = mods_dir / "project_a7cii_bridge"
    if bridge_dir.is_symlink():
        raise ValueError(f"Refusing symlinked bridge directory: {bridge_dir}")
    prof_path = _safe_child_file(bridge_dir, "profile.txt", "profile.txt")
    for raw_line in prof_path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        k, v = line.split("=", 1)
        if k == "step":
            parts = v.split()
            if len(parts) != 3:
                raise ValueError(f"Malformed step line in profile.txt: {line!r}")
            fname, exp_sha, kind = parts
            if kind not in ("ap", "av", "cp") or not re.fullmatch(r"[0-9a-f]{64}", exp_sha.lower()):
                raise ValueError(f"Invalid step kind/sha in profile.txt: {line!r}")
            sp = _safe_child_file(bridge_dir, fname, "profile.txt step")
            if not sp.is_file():
                raise FileNotFoundError(f"Missing step module: {sp}")
            if sha256_file(sp) != exp_sha.lower():
                raise ValueError(f"SHA-256 mismatch on staged step: {sp.name}")


def safe_step_filename(idx: int, level: int, design: str) -> str:
    slug = re.sub(r"[^A-Za-z0-9_.-]+", "_", design).strip("._")[:56]
    return f"s{idx:02d}_l{level}_{slug}.so"


def main() -> int:
    ap = argparse.ArgumentParser(description="Stage SHA-256-verified Project a7C II modules for Pilot SD card.")
    ap.add_argument(
        "--profile",
        choices=("ap-only", "flagship-ntsc", "flagship-pal"),
        default="ap-only",
        help="Profile to stage (ap-only = 0 CP RAM writes; flagship-* = AP + 0-CP-NAND RAM modes + Wake-Heal)",
    )
    ap.add_argument("--pkg-dir", type=Path, default=ROOT / "dist" / "a7c2-pilot-ap-pkg", help="Built AP package directory")
    ap.add_argument("--a7cii-repo", type=Path, default=None, help="Path to sony-a7cii-feature-research")
    ap.add_argument("--helper-c2", type=Path, default=None, help="Path to built helper_c2/*.so directory")
    ap.add_argument("--out-sd", type=Path, default=ROOT / "dist" / "sd_card_staged", help="Offline SD card staging root")
    ap.add_argument("--settle-ms", type=int, default=1500, help="Cold-boot settle delay in ms before step 1 (0..10000)")
    ap.add_argument("--disabled", action="store_true", help="Write enabled=0 in profile.txt (dry-stage)")
    args = ap.parse_args()

    bridge_so = args.pkg_dir / "sd_card_root" / "pilot" / "modules" / "project_a7cii_bridge.so"
    if not bridge_so.is_file():
        raise FileNotFoundError(f"Built bridge module missing ({bridge_so}); run tools/build_ap_package.py first")

    a7cii_repo = resolve_project_a7cii_repo(args.a7cii_repo)
    helper_c2 = resolve_helper_c2_dir(args.helper_c2, a7cii_repo)

    # Import apply_a7cii_suite cleanly (read-only plan generation, 0 USB!)
    sys.path.insert(0, str(a7cii_repo / "tools"))
    import apply_a7cii_suite as suite  # noqa: E402
    sys.path.insert(0, str(suite.KIT_CT6))
    import open_gate_apply_c2 as OG  # noqa: E402

    cli_args: list[str]
    if args.profile == "ap-only":
        # Pure AP-only menus/scopes/rolls/textures/slate/vitals (0 CP RAM steps, 0 orphaned CP menus)
        cli_args = [
            "--mode", "menus-only", "--no-dsq", "--no-shutter", "--no-wake-heal", "--no-xpan",
            "--no-cineei", "--no-ff60p", "--no-focusmap-og", "--no-markers-og",
        ]
    elif args.profile == "flagship-ntsc":
        cli_args = ["--mode", "multi", "--lab-ff60p-2f"]
    else:
        cli_args = ["--mode", "multi", "--pal"]

    parser = suite.build_arg_parser()
    parsed = parser.parse_args(cli_args)
    suite.validate_cli_args(parsed)
    raw_steps = suite.build_plan(parsed, OG)

    # Filter strictly if ap-only requested (belt-and-suspenders: exclude any CP level)
    staged_steps: list[tuple[int, str, Path, str, str]] = []
    for st in raw_steps:
        lvl = int(st[0])
        design = str(st[1])
        expected_pin = str(st[2]).lower() if len(st) > 2 and st[2] else ""
        kind = classify_step_kind(lvl)
        if args.profile == "ap-only" and kind == "cp":
            continue
        src_so = helper_c2 / f"libJit_c2_level{lvl}_{design}.so"
        if not src_so.is_file():
            raise FileNotFoundError(f"Missing compiled step module: {src_so}")
        if src_so.stat().st_size > MAX_STEP_BYTES:
            raise ValueError(f"Step {src_so.name} exceeds 64 KiB limit ({src_so.stat().st_size} B)")
        actual_sha = sha256_file(src_so)
        if expected_pin and actual_sha != expected_pin:
            raise ValueError(f"Pin mismatch on {src_so.name}: disk={actual_sha[:16]} != suite={expected_pin[:16]}")
        staged_steps.append((lvl, design, src_so, kind, actual_sha))

    if args.out_sd.is_symlink():
        raise ValueError(f"Refusing symlinked --out-sd root: {args.out_sd}")
    out_pilot = args.out_sd / "pilot"
    out_mods = out_pilot / "modules"
    out_data = out_mods / "project_a7cii_bridge"
    if out_pilot.is_symlink():
        raise ValueError(f"Refusing symlinked staging directory: {out_pilot}")
    if out_pilot.exists():
        shutil.rmtree(out_pilot)
    out_data.mkdir(parents=True, exist_ok=True)

    dst_bridge = out_mods / "project_a7cii_bridge.so"
    shutil.copy2(bridge_so, dst_bridge)
    bridge_sha = sha256_file(dst_bridge)
    (out_pilot / "modules.json").write_text(
        json.dumps(
            {
                "schema": "pilot.modules.v2",
                "model": "a7c2",
                "firmware": "2.01",
                "require_sha256": True,
                "modules": [
                    {
                        "name": "project_a7cii_bridge.so",
                        "enabled": True,
                        "model": "a7c2",
                        "sha256": bridge_sha,
                    }
                ],
            },
            indent=2,
        ) + "\n",
        encoding="utf-8",
        newline="\n",
    )

    lines = [
        "# Auto-generated by project-a7cii-pilot-ap/tools/stage_sd_card.py (0 CP NAND writes)",
        "schema=a7cii-pilot-bridge.v1",
        "model=a7c2",
        "firmware=2.01",
        f"profile={args.profile}",
        f"enabled={0 if args.disabled else 1}",
        f"wait_cp={1 if any(k == 'cp' for _, _, _, k, _ in staged_steps) else 0}",
        f"settle_ms={max(0, min(10000, args.settle_ms))}",
    ]
    manifest_steps = []
    for idx, (lvl, design, src_so, kind, digest) in enumerate(staged_steps, start=1):
        fname = safe_step_filename(idx, lvl, design)
        dst = out_data / fname
        shutil.copy2(src_so, dst)
        lines.append(f"step={fname} {digest} {kind}")
        manifest_steps.append({
            "index": idx,
            "level": lvl,
            "design": design,
            "kind": kind,
            "file": fname,
            "size_bytes": dst.stat().st_size,
            "sha256": digest,
        })

    (out_data / "profile.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    (out_pilot / "staging_summary.json").write_text(
        json.dumps({
            "profile": args.profile,
            "cp_nand_writes": 0,
            "bridge_so_sha256": sha256_file(out_mods / "project_a7cii_bridge.so"),
            "step_count": len(manifest_steps),
            "steps": manifest_steps,
        }, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )

    verify_staged_sd_files(args.out_sd)
    print(f"Staged SD card tree ({args.profile}, {len(manifest_steps)} steps, 0 CP NAND writes) at: {out_pilot}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
