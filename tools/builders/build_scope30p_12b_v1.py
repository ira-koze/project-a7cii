#!/usr/bin/env python3
"""Clean-Room Builder Entrypoint for Wave 27 12-bit Unbinned 2.40:1 CinemaScope @ 29.97p (scope30p_12b_{cp,file}_c2_v1)."""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import build_wave27_30p_silicon_v1 as w30  # noqa: E402


def main() -> None:
    w30.build_variant("scope30p_12b", _paths.work_dir("build_scope30p_12b_v1"))


if __name__ == "__main__":
    main()
