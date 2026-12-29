#!/usr/bin/env python3
"""Forwarding shim to the authoritative tools/audit_all_collisions.py auditor.

All CLI execution and Python imports delegate strictly to tools/audit_all_collisions.py
so there is a single source of truth for cross-step collision, .rela.dyn ASLR,
and firmware stock-byte verification.
"""

from __future__ import annotations

import importlib.util
import runpy
import sys
from pathlib import Path

_TOOLS_DIR = Path(__file__).resolve().parent / "tools"
_TARGET = _TOOLS_DIR / "audit_all_collisions.py"

if not _TARGET.is_file():
    raise FileNotFoundError(f"Authoritative auditor not found: {_TARGET}")

if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

if __name__ == "__main__":
    runpy.run_path(str(_TARGET), run_name="__main__")
else:
    _MOD_NAME = "_tools_audit_all_collisions"
    _mod = sys.modules.get(_MOD_NAME)
    if _mod is None:
        _spec = importlib.util.spec_from_file_location(_MOD_NAME, _TARGET)
        if _spec is None or _spec.loader is None:
            raise ImportError(f"Unable to load auditor module from {_TARGET}")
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
