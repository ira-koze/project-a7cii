#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii contributors
SPDX-License-Identifier: GPL-3.0-only

Thin test entrypoint forwarding `tests/test_super_loader.py` to `tools/tests/test_super_loader.py`.
"""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parent.parent
TOOLS_TESTS = REPO_ROOT / "tools" / "tests"
if str(TOOLS_TESTS) not in sys.path:
    sys.path.insert(0, str(TOOLS_TESTS))

from test_super_loader import *  # noqa: E402, F401, F403

if __name__ == "__main__":
    unittest.main(verbosity=2)
