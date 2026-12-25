#!/usr/bin/env python3
"""
verify_hw_cinema_ctrl.py — Independent Outside Verifier for Wave 32
                           Hardware Cinema Control (`hw_cinema_ctrl_c2_v1`).

Independently verifies all staged outputs without modifying anything outside `out/`:
  1. Compiles & executes `test_hw_cinema_ctrl_v1.c` inside WSL2 `qemu-aarch64-static`
     (Cortex-A53 static musl binary, `-O2 -Wall -Wextra -Werror`).
  2. Independently audits all three staged `.so` files (`libJit_c2_level{36,37,38}_hw_cinema_ctrl_c2_v1.so`):
     - Size <= 65,520 B, `DT_SONAME == "libJit.so"`, 0 `DT_NEEDED`, 0 undef dynsyms
     - Strict M11 banner + `appFw.so mapped at ` present
     - Capstone disassembly: 0 FP/SIMD regs, 0 FP-arith, 0 ARMv8.1 LSE, 0 `pwrite64` in L36
     - Embedded `pb_block` magic `0x43574843` ('CHWC'), 0 NVRAM/NAND/clean-room leaks
  3. Verifies byte-identical mirror: `helper/expected_pb_hw_cinema_ctrl_c2_v1.h` == `helper_pp/expected_pb_hw_cinema_ctrl_c2_v1.h`.
  4. Cross-checks `designs/hw_cinema_ctrl_c2_v1.json` SHA-256 hashes & sizes against actual `.so` files.
  5. Writes `out/hw_cinema_ctrl_verify_report.json`.
"""
from __future__ import annotations

import os
import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent

_path_cands = [_HERE_DIR]
if os.environ.get("A7CII_BUILDERS_DIR"):
    _path_cands.append(_Path_p(os.environ["A7CII_BUILDERS_DIR"]))
if os.environ.get("A7CII_MOD_ROOT"):
    _path_cands.append(_Path_p(os.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _HERE_DIR.parents:
    _path_cands.append(_p / "sony-a7cii-feature-research" / "tools" / "builders")

for _cand in _path_cands:
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

MOD_ROOT     = _paths.MOD_ROOT
BENCH_DIR    = MOD_ROOT / "qemu-bench"
PY           = _paths.PY


def main():
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    import build_hw_cinema_ctrl_v1 as B  # type: ignore

    out_dir = B.OUT_DIR
    stage_parent = B.STAGE_PARENT
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Independent QEMU AArch64 execution of unit tests
    qemu_bin, _ = L1.ensure_guest_binaries(PY)
    with tempfile.TemporaryDirectory(dir=stage_parent, prefix="_vjudge_") as td_s:
        td = Path(td_s)
        for fn in ("hw_cinema_ctrl_core.h", "hw_cinema_ctrl_block.c", "ux_toast_bus.h", "test_hw_cinema_ctrl_v1.c"):
            txt = B._find_src(fn).read_text(encoding="utf-8")
            B.audit_clean_and_zero_nvram(txt, fn)
            (td / fn).write_text(txt, encoding="utf-8", newline="\n")

        a64_bin = td / "judge_hw_cinema_ctrl_a64"
        B.run([str(PY), "-B", "-m", "ziglang", "cc",
               "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
               "-Wall", "-Wextra", "-Werror",
               "-I", str(td), str(td / "test_hw_cinema_ctrl_v1.c"), "-o", str(a64_bin)])
        out = B.run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
        ])
        print("  [OUTSIDE JUDGE QEMU A64]", out.strip().replace("\n", "\n  [OUTSIDE JUDGE QEMU A64] "))
        assert "ALL " in out and "UNIT ASSERTIONS PASSED" in out

    # 2. Verify header mirror byte-exactness
    hdr_pp = B.OUT_PP / f"expected_pb_{B.DESIGN}.h"
    hdr_hl = B.OUT_HELPER / f"expected_pb_{B.DESIGN}.h"
    assert hdr_pp.is_file() and hdr_hl.is_file(), "Missing staged expected_pb headers!"
    b_pp = hdr_pp.read_bytes()
    b_hl = hdr_hl.read_bytes()
    assert b_pp == b_hl, "helper/ and helper_pp/ header mirrors diverge!"
    B.audit_clean_and_zero_nvram(b_pp.decode("ascii"), hdr_pp.name)

    # 3. Independently verify all three staged .so files and design JSON hashes
    meta = json.loads((B.OUT_DESIGNS / f"{B.DESIGN}.json").read_text(encoding="utf-8"))
    so_info = {}
    for lv in (36, 37, 38):
        so_p = B.OUT_C2 / f"libJit_c2_level{lv}_{B.DESIGN}.so"
        assert so_p.is_file(), f"Missing staged {so_p.name}"
        B.audit_built_so(so_p, lv)
        raw = so_p.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        assert meta["levels"][str(lv)]["sha256"] == sha, f"Design JSON SHA256 mismatch for L{lv}"
        assert meta["levels"][str(lv)]["bytes"] == len(raw), f"Design JSON size mismatch for L{lv}"
        assert b"CHWC" in raw, f"Missing embedded CHWC PIC block magic in {so_p.name}"
        so_info[str(lv)] = {"bytes": len(raw), "sha256": sha, "m11_banner_ok": True, "zero_fp_simd": True}

    report = {
        "judge": "verify_hw_cinema_ctrl.py (Independent QEMU AArch64 + ELF/Capstone/M11 Verifier)",
        "design": B.DESIGN,
        "all_ok": True,
        "qemu_unit_summary": out.strip().splitlines()[-1],
        "header_mirror_identical": True,
        "header_sha256": hashlib.sha256(b_pp).hexdigest(),
        "levels": so_info,
    }
    rep_path = out_dir / "hw_cinema_ctrl_verify_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    B.audit_clean_and_zero_nvram(rep_path.read_text(encoding="utf-8"), rep_path.name)
    print(f"  OUTSIDE JUDGE PASSED! Wrote {rep_path}")


if __name__ == "__main__":
    main()
