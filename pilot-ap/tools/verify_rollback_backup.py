#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

verify_rollback_backup.py — Offline verifier for original appFw.so and WBI2
header backups before/after an AP-only Pilot installation or rollback.

Never touches USB or the camera.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True

STOCK_APPFW_SIZE = 99_960_744
STOCK_APPFW_SHA256 = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
PATCHED_APPFW_SHA256 = "2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b"
WBI2_MAGIC = b"WBI2"
WBI_VALID_SIZES = (512, 4096, 65536)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_appfw_image(path: Path, map_path: Path | None) -> tuple[bool, dict]:
    if not path.is_file():
        return False, {"error": f"appFw backup not found: {path}"}
    size = path.stat().st_size
    digest = sha256_file(path)
    state = "unknown"
    if size == STOCK_APPFW_SIZE and digest == STOCK_APPFW_SHA256:
        state = "stock_canonical_2.01"
    elif size == STOCK_APPFW_SIZE and digest == PATCHED_APPFW_SHA256:
        state = "patched_ap_only_2.01"

    win_report = []
    if map_path and map_path.is_file():
        cfg = json.loads(map_path.read_text(encoding="utf-8"))
        if "cp" in cfg or cfg.get("cp_patching_allowed", True) is not False:
            return False, {"error": "map violates strict AP-only policy"}
        with path.open("rb") as f:
            for p in cfg["patches"]:
                off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
                length = int(p["length"])
                f.seek(off)
                cur = f.read(length)
                orig = bytes.fromhex(p["original_bytes"])
                targ = bytes.fromhex(p["target_bytes"])
                wstate = "stock" if cur == orig else ("patched" if cur == targ else "unexpected")
                win_report.append({"id": p["id"], "offset": hex(off), "length": length, "state": wstate})

    ok = state == "stock_canonical_2.01" and all(w["state"] == "stock" for w in win_report)
    return ok, {
        "path": str(path),
        "size_bytes": size,
        "sha256": digest,
        "state": state,
        "windows": win_report,
    }


def verify_wbi_backup(path: Path, expected_sha256: str | None = None) -> tuple[bool, dict]:
    if not path.is_file():
        return False, {"error": f"WBI2 backup not found: {path}"}
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    size_ok = len(raw) in WBI_VALID_SIZES
    is_zeroed = all(b == 0 for b in raw)
    has_wbi2 = raw[:4] == WBI2_MAGIC
    sha_ok = (expected_sha256 is None) or (digest == expected_sha256.lower())

    # A valid rollback WBI backup is either an intact WBI2 header (magic 'WBI2')
    # or an already-zeroed header snapshot (e.g. cold-booted state), never truncated/corrupt.
    ok = size_ok and sha_ok and (has_wbi2 or is_zeroed)
    return ok, {
        "path": str(path),
        "size_bytes": len(raw),
        "sha256": digest,
        "magic_hex": raw[:4].hex(),
        "has_wbi2_magic": has_wbi2,
        "all_zero": is_zeroed,
        "sha_matches_manifest": sha_ok,
        "verdict": "VALID_WBI2_HEADER" if has_wbi2 else ("VALID_CLEARED_WBI_HEADER" if is_zeroed else "INVALID_OR_CORRUPT"),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify original appFw.so and WBI2 rollback backups offline.")
    ap.add_argument("--appfw-backup", type=Path, help="Path to backed-up original appFw.so")
    ap.add_argument("--wbi-backup", type=Path, help="Path to backed-up pilot_wbi_hdr.bak (/dev/nflasha5 header)")
    ap.add_argument("--wbi-sha256", help="Optional expected SHA-256 of WBI2 backup")
    ap.add_argument("--map", type=Path, default=Path(__file__).resolve().parent.parent / "targets" / "a7c2" / "patch.ap-only.json")
    ap.add_argument("--json", action="store_true", help="Emit machine-readable JSON")
    args = ap.parse_args()

    if not args.appfw_backup and not args.wbi_backup:
        ap.error("Provide at least one of --appfw-backup or --wbi-backup")

    out: dict = {"ok": True}
    if args.appfw_backup:
        ok, rep = verify_appfw_image(args.appfw_backup, args.map)
        out["appfw"] = rep
        out["ok"] = out["ok"] and ok
    if args.wbi_backup:
        ok, rep = verify_wbi_backup(args.wbi_backup, args.wbi_sha256)
        out["wbi"] = rep
        out["ok"] = out["ok"] and ok

    if args.json:
        print(json.dumps(out, indent=2))
    else:
        print(f"Rollback Backup Verification: {'PASS' if out['ok'] else 'FAIL'}")
        if "appfw" in out:
            a = out["appfw"]
            print(f"  appFw.so : {a.get('state', a.get('error'))} ({a.get('size_bytes', 0)} B, sha256={a.get('sha256', '-')[:16]}...)")
        if "wbi" in out:
            w = out["wbi"]
            print(f"  WBI2 hdr : {w.get('verdict', w.get('error'))} ({w.get('size_bytes', 0)} B, sha256={w.get('sha256', '-')[:16]}...)")

    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
