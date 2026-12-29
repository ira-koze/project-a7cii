#!/usr/bin/env python3
"""Forwarding shim to the authoritative tools/verify_all_modes.py verifier.

All CLI execution and Python imports delegate strictly to tools/verify_all_modes.py
so offline suite mode and selftest verification always uses the current Wave 44 rules.
"""

from __future__ import annotations

import importlib.util
import runpy
import sys
from pathlib import Path

_TOOLS_DIR = Path(__file__).resolve().parent / "tools"
_TARGET = _TOOLS_DIR / "verify_all_modes.py"

if not _TARGET.is_file():
    raise FileNotFoundError(f"Authoritative mode verifier not found: {_TARGET}")

if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

if __name__ == "__main__":
    runpy.run_path(str(_TARGET), run_name="__main__")
else:
    _MOD_NAME = "_tools_verify_all_modes"
    _mod = sys.modules.get(_MOD_NAME)
    if _mod is None:
        _spec = importlib.util.spec_from_file_location(_MOD_NAME, _TARGET)
        if _spec is None or _spec.loader is None:
            raise ImportError(f"Unable to load mode verifier module from {_TARGET}")
        _mod = importlib.util.module_from_spec(_spec)
        sys.modules[_MOD_NAME] = _mod
        _spec.loader.exec_module(_mod)
        del _spec
    globals().update(
        {
            k: v
            for k, v in vars(_mod).items()
            if k not in {"__name__", "__loader__", "__package__", "__spec__", "__file__", "__cached__"}
        }
    )
    if __name__ in sys.modules:
        sys.modules[__name__] = _mod
    del _mod
