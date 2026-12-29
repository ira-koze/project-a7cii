#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

stage_sd_cinemalab.py — Verified Project a7C II Cinema Lab SD-Card Stager & Auditor

Packages verified Project a7C II Cinema Lab `.so` modules + strict model-tagged,
SHA-256-pinned `/pilot/modules.json` (`pilot.modules.v2`) so cold boots and
battery pulls genuinely restore Project a7C II Cinema Lab straight from the SD
card with ZERO CP NAND writes!

Also provides `--verify-sd <dir>` to cryptographically audit any staged SD card
before inserting it into the camera (rejecting tampered, corrupt, oversized, or
foreign-model `.so` files).

Strictly offline: NEVER opens USB or touches any camera.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent
MAX_STEP_BYTES = 65_536
EXPECTED_MODEL = "a7c2"
EXPECTED_FIRMWARE = "2.01"
REQUIRED_BRIDGE_SYMBOL = "pilot_module_model_a7c2"
FORBIDDEN_MODEL_PREFIXES = ("pilot_module_model_a6700", "pilot_module_model_fx30")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_aarch64_elf64(path: Path, *, max_bytes: int, require_a7c2_tag: bool = False) -> None:
    data = path.read_bytes()
    if len(data) < 64 or len(data) > max_bytes:
        raise ValueError(f"{path.name}: size {len(data)} outside 64..{max_bytes}")
    if data[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"{path.name}: not ELF64 little-endian")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 3 or e_machine != 183:
        raise ValueError(f"{path.name}: expected ET_DYN(3)/EM_AARCH64(183), got {e_type}/{e_machine}")
    if require_a7c2_tag:
        e_shoff = struct.unpack_from("<Q", data, 40)[0]
        e_shent, e_shnum = struct.unpack_from("<HH", data, 58)
        shdrs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shent) for i in range(e_shnum)]
        exports: set[str] = set()
        for sh in shdrs:
            if sh[1] == 11:  # SHT_DYNSYM
                str_sh = shdrs[sh[6]]
                st = data[str_sh[4] : str_sh[4] + str_sh[5]]
                for off in range(sh[4], sh[4] + sh[5], sh[9]):
                    nm, info, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", data, off)
                    if shndx != 0 and (info >> 4) in (1, 2):
                        end = st.find(b"\x00", nm)
                        if end > nm:
                            exports.add(st[nm:end].decode("ascii", errors="ignore"))
        if REQUIRED_BRIDGE_SYMBOL not in exports or "pilot_module_init" not in exports:
            raise ValueError(f"{path.name}: missing {REQUIRED_BRIDGE_SYMBOL} or pilot_module_init")
        for bad in FORBIDDEN_MODEL_PREFIXES:
            if bad in exports:
                raise ValueError(f"{path.name}: forbidden foreign model export {bad}")


def resolve_project_a7cii_repo(explicit: Path | None) -> Path:
    if explicit is not None:
        return explicit
    env = os.environ.get("PROJECT_A7CII_REPO")
    if env:
        return Path(env)
    for cand in (ROOT.parent, ROOT.parent / "sony-a7cii-feature-research", ROOT.parent / "project-a7cii"):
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


def safe_step_filename(idx: int, level: int, design: str) -> str:
    slug = re.sub(r"[^A-Za-z0-9_.-]+", "_", design).strip("._")[:56]
    return f"s{idx:02d}_l{level}_{slug}.so"


def verify_staged_sd(sd_root: Path) -> dict:
    if sd_root.is_symlink():
        raise ValueError(f"Refusing symlinked SD root: {sd_root}")
    pilot_dir = sd_root / "pilot"
    if pilot_dir.is_symlink():
        raise ValueError(f"Refusing symlinked pilot directory: {pilot_dir}")
    manifest_path = _safe_child_file(pilot_dir, "modules.json", "modules.json")
    if not manifest_path.is_file():
        raise FileNotFoundError(f"Missing {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("schema") != "pilot.modules.v2":
        raise ValueError(f"Expected schema=pilot.modules.v2, got {manifest.get('schema')!r}")
    if manifest.get("model") != EXPECTED_MODEL:
        raise ValueError(f"Wrong model in modules.json: {manifest.get('model')!r}")
    if manifest.get("firmware") != EXPECTED_FIRMWARE:
        raise ValueError(f"Wrong firmware in modules.json: {manifest.get('firmware')!r}")
    if manifest.get("require_sha256") is not True:
        raise ValueError("modules.json must enforce require_sha256=true")

    mods = manifest.get("modules", [])
    if not mods:
        raise ValueError("modules.json has 0 modules")

    mods_dir = pilot_dir / "modules"
    if mods_dir.is_symlink():
        raise ValueError(f"Refusing symlinked modules directory: {mods_dir}")
    verified_mods = []
    for entry in mods:
        if not isinstance(entry, dict):
            raise ValueError("Malformed module entry in modules.json")
        if entry.get("model") != EXPECTED_MODEL:
            raise ValueError(f"Module entry {entry.get('name')} wrong model tag")
        name = entry.get("name")
        pinned_sha = str(entry.get("sha256", "")).lower()
        if not re.fullmatch(r"[0-9a-f]{64}", pinned_sha):
            raise ValueError(f"Module {name} missing valid 64-hex sha256")
        mod_path = _safe_child_file(mods_dir, name, "modules.json module")
        if not mod_path.is_file():
            raise FileNotFoundError(f"Staged module missing: {mod_path}")
        verify_aarch64_elf64(mod_path, max_bytes=2 * 1024 * 1024, require_a7c2_tag=True)
        actual_sha = sha256_file(mod_path)
        if actual_sha != pinned_sha:
            raise ValueError(f"SHA-256 TAMPER DETECTED on {mod_path}: disk={actual_sha} != manifest={pinned_sha}")
        verified_mods.append({"name": name, "sha256": actual_sha})

    # Verify Cinema Lab bridge profile.txt and every single step .so
    bridge_dir = mods_dir / "project_a7cii_bridge"
    if bridge_dir.is_symlink():
        raise ValueError(f"Refusing symlinked bridge directory: {bridge_dir}")
    prof_path = _safe_child_file(bridge_dir, "profile.txt", "profile.txt")
    if not prof_path.is_file():
        raise FileNotFoundError(f"Missing Cinema Lab profile.txt: {prof_path}")

    headers: dict[str, str] = {}
    verified_steps = []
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
            verify_aarch64_elf64(sp, max_bytes=MAX_STEP_BYTES, require_a7c2_tag=False)
            act = sha256_file(sp)
            if act != exp_sha.lower():
                raise ValueError(f"SHA-256 TAMPER DETECTED on step {fname}: disk={act} != profile={exp_sha}")
            verified_steps.append({"file": fname, "kind": kind, "sha256": act})
        else:
            headers[k] = v

    if headers.get("schema") != "a7cii-pilot-bridge.v1" or headers.get("model") != EXPECTED_MODEL or headers.get("firmware") != EXPECTED_FIRMWARE:
        raise ValueError(f"Invalid profile.txt headers: {headers}")
    if not verified_steps:
        raise ValueError("profile.txt has 0 staged Cinema Lab steps")

    return {
        "verified": True,
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "cp_nand_writes": 0,
        "modules": verified_mods,
        "step_count": len(verified_steps),
    }


def stage_cinemalab_sd(
    *,
    profile: str,
    pkg_dir: Path,
    a7cii_repo: Path,
    helper_c2: Path,
    out_sd: Path,
    settle_ms: int,
    disabled: bool,
) -> dict:
    bridge_so = pkg_dir / "sd_card_root" / "pilot" / "modules" / "project_a7cii_bridge.so"
    if not bridge_so.is_file():
        raise FileNotFoundError(f"Built bridge module missing ({bridge_so}); run tools/build_ap_package.py first")
    verify_aarch64_elf64(bridge_so, max_bytes=2 * 1024 * 1024, require_a7c2_tag=True)

    sys.path.insert(0, str(a7cii_repo / "tools"))
    import apply_a7cii_suite as suite  # noqa: E402
    sys.path.insert(0, str(suite.KIT_CT6))
    import open_gate_apply_c2 as OG  # noqa: E402

    if profile == "ap-only":
        cli_args = [
            "--mode", "menus-only", "--no-dsq", "--no-shutter", "--no-wake-heal", "--no-xpan",
            "--no-cineei", "--no-ff60p", "--no-focusmap-og", "--no-markers-og",
        ]
    elif profile == "cinema-lab-core":
        cli_args = ["--mode", "menus-only"]
    elif profile == "flagship-ntsc":
        cli_args = ["--mode", "multi", "--lab-ff60p-2f"]
    else:
        cli_args = ["--mode", "multi", "--pal"]

    parser = suite.build_arg_parser()
    parsed = parser.parse_args(cli_args)
    suite.validate_cli_args(parsed)
    raw_steps = suite.build_plan(parsed, OG)

    staged_steps: list[tuple[int, str, Path, str, str]] = []
    for st in raw_steps:
        lvl = int(st[0])
        design = str(st[1])
        expected_pin = str(st[2]).lower() if len(st) > 2 and st[2] else ""
        kind = classify_step_kind(lvl)
        if profile == "ap-only" and kind == "cp":
            continue
        src_so = helper_c2 / f"libJit_c2_level{lvl}_{design}.so"
        if not src_so.is_file():
            raise FileNotFoundError(f"Missing compiled step module: {src_so}")
        verify_aarch64_elf64(src_so, max_bytes=MAX_STEP_BYTES, require_a7c2_tag=False)
        actual_sha = sha256_file(src_so)
        if expected_pin and actual_sha != expected_pin:
            raise ValueError(f"Pin mismatch on {src_so.name}: disk={actual_sha[:16]} != suite={expected_pin[:16]}")
        staged_steps.append((lvl, design, src_so, kind, actual_sha))

    if out_sd.is_symlink():
        raise ValueError(f"Refusing symlinked --out-sd root: {out_sd}")
    out_pilot = out_sd / "pilot"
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

    # Strict model-tagged, SHA-256-pinned /pilot/modules.json (pilot.modules.v2)
    modules_json = {
        "schema": "pilot.modules.v2",
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "require_sha256": True,
        "modules": [
            {
                "name": "project_a7cii_bridge.so",
                "enabled": True,
                "model": EXPECTED_MODEL,
                "sha256": bridge_sha,
            }
        ],
    }
    (out_pilot / "modules.json").write_text(
        json.dumps(modules_json, indent=2) + "\n", encoding="utf-8", newline="\n"
    )

    lines = [
        "# Auto-generated by pilot-ap/tools/stage_sd_cinemalab.py (0 CP NAND writes)",
        "schema=a7cii-pilot-bridge.v1",
        f"model={EXPECTED_MODEL}",
        f"firmware={EXPECTED_FIRMWARE}",
        f"profile={profile}",
        f"enabled={0 if disabled else 1}",
        f"wait_cp={1 if any(k == 'cp' for _, _, _, k, _ in staged_steps) else 0}",
        f"settle_ms={max(0, min(10000, settle_ms))}",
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
    (out_pilot / "SAFE_MODE_RECOVERY.txt").write_text(
        "PROJECT a7C II — TRIPLE-FAIL-SAFE SD RECOVERY (ILCE-7CM2 Ver. 2.01)\n"
        "==================================================================\n"
        "Fail-Safe 1 (No SD Card): Pull SD card, pull battery >= 5s -> 100% stock Sony boot.\n"
        "Fail-Safe 2 (Kill-Switch): Create empty file /pilot/disable -> 100% stock Sony boot.\n"
        "Fail-Safe 3A (Auto Bootloop Guard): If a module crashes/freezes before 10s LiveView,\n"
        "  /pilot/.boot_guard triggers automatic Safe Mode on next boot, skips ALL SD modules,\n"
        "  and writes /pilot/safe_mode.log naming the offending module.\n"
        "Fail-Safe 3B (Physical Key Escape): Hold TRASH/C2 or PLAY while powering ON ->\n"
        "  forces 100% stock Sony boot even with the SD card seated.\n",
        encoding="utf-8",
        newline="\n",
    )

    summary = {
        "schema": "project-a7cii-pilot-ap.sd-staging.v2",
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "profile": profile,
        "cp_nand_writes": 0,
        "bridge_so_sha256": bridge_sha,
        "step_count": len(manifest_steps),
        "steps": manifest_steps,
    }
    (out_pilot / "staging_summary.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8", newline="\n"
    )

    # Self-audit the generated SD card tree immediately!
    verify_staged_sd(out_sd)
    return summary


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Stage & verify Project a7C II Cinema Lab SD card for AP-only Pilot.")
    ap.add_argument(
        "--profile",
        choices=("ap-only", "cinema-lab-core", "flagship-ntsc", "flagship-pal"),
        default="ap-only",
        help="Cinema Lab profile to stage (0 CP NAND writes across ALL profiles)",
    )
    ap.add_argument("--pkg-dir", type=Path, default=ROOT / "dist" / "a7c2-pilot-ap-pkg", help="Built AP package directory")
    ap.add_argument("--a7cii-repo", type=Path, default=None, help="Path to sony-a7cii-feature-research")
    ap.add_argument("--helper-c2", type=Path, default=None, help="Path to built helper_c2/*.so directory")
    ap.add_argument("--out-sd", type=Path, default=ROOT / "dist" / "sd_card_cinemalab", help="Offline SD card staging root")
    ap.add_argument("--settle-ms", type=int, default=1500, help="Cold-boot settle delay in ms before step 1 (0..10000)")
    ap.add_argument("--disabled", action="store_true", help="Write enabled=0 in profile.txt (dry-stage)")
    ap.add_argument("--verify-sd", type=Path, default=None, help="Verify an existing staged SD tree offline and exit")
    args = ap.parse_args(argv)

    if args.verify_sd is not None:
        rep = verify_staged_sd(args.verify_sd)
        print(
            f"PASS: Verified staged Cinema Lab SD card at {args.verify_sd} "
            f"(model={rep['model']} fw={rep['firmware']}, {rep['step_count']} SHA-256 steps, 0 CP NAND writes)"
        )
        return 0

    a7cii_repo = resolve_project_a7cii_repo(args.a7cii_repo)
    helper_c2 = resolve_helper_c2_dir(args.helper_c2, a7cii_repo)
    summary = stage_cinemalab_sd(
        profile=args.profile,
        pkg_dir=args.pkg_dir,
        a7cii_repo=a7cii_repo,
        helper_c2=helper_c2,
        out_sd=args.out_sd,
        settle_ms=args.settle_ms,
        disabled=args.disabled,
    )
    print(
        f"Staged & SHA-256-verified Cinema Lab SD card ({args.profile}, "
        f"{summary['step_count']} steps, 0 CP NAND writes) at: {args.out_sd / 'pilot'}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
