"""Portable path resolution for the a7C II QEMU smoke bench (no hardcoded user paths).

  A7CII_MOD_ROOT    dir holding YOUR OWN unpacked_201/ (+ a7cii-open-gate-kit-v1/, a7cii-open-gate-test/)
  A7CII_QEMU_BENCH  runtime state dir (wsl-tools/, .cache/, optional a7c2-qemu/ clone);
                    default: $A7CII_MOD_ROOT/qemu-bench

Scripts and sources (guest_smoke_runner.c, wsl_guest_exec.py, ...) are always taken from this
directory (SCRIPT_DIR); generated binaries and caches only ever go to BENCH_DIR, never into the repo.
"""
import os
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent


def find_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    for d in (Path.cwd(), *Path.cwd().parents, *SCRIPT_DIR.parents):
        if (d / "unpacked_201").is_dir() and (d / "a7cii-open-gate-kit-v1").is_dir():
            return d
    raise SystemExit("A7CII_MOD_ROOT not set and no parent dir contains unpacked_201/ + a7cii-open-gate-kit-v1/")


MOD_ROOT = find_mod_root()
BENCH_DIR = Path(os.environ.get("A7CII_QEMU_BENCH") or (MOD_ROOT / "qemu-bench")).resolve()
