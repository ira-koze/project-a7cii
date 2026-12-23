#!/usr/bin/env python3
"""Clean-room builder for ogfile57_proxy_c2_v5 & ogfile69_proxy_c2_v5 (Levels 19/20).

Derives proxy-safe 5.7K and 6.9K encoder/MP4 headers from upstream
expected_mp_ogfile57r300m1_c2_v4.h and expected_mp_ogfile69r300m1_c2_v4.h by removing
only the 3 unconditional PROF width overwrites (0x221e1c, 0x222258, 0x22229c) so
play57proxy_c2_v2 owns those 3 sites cleanly with conditional proxy-preserving clamping.
"""
from __future__ import annotations

import hashlib
import re
import subprocess
import sys
from pathlib import Path

if str(Path(__file__).resolve().parent) not in sys.path:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import _paths  # noqa: E402

_paths.ensure_sys_paths()

HELPER = _paths.HELPER_DIR
OUT_C2 = _paths.HELPER_C2_DIR
PY = _paths.PY

CC_SO = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]


def run(cmd, cwd=None) -> str:
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=str(cwd) if cwd else None, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def build_proxy_safe_ogfile(src_design: str, dst_design: str) -> dict[int, str]:
    print(f"\n=== Building {dst_design} (from {src_design}) ===")
    src_h = HELPER / f"expected_mp_{src_design}.h"
    if not src_h.is_file():
        raise SystemExit(f"Missing upstream header: {src_h}")
    txt = src_h.read_text(encoding="utf-8")
    assert f'#define MP_DESIGN "{src_design}"' in txt
    txt = txt.replace(f'#define MP_DESIGN "{src_design}"', f'#define MP_DESIGN "{dst_design}"', 1)

    drop_addrs = {"0x221e1c", "0x222258", "0x22229c"}
    out_lines = []
    removed = []
    for line in txt.splitlines():
        m = re.match(r"^\s*\{\s*(0x[0-9a-fA-F]+)\s*,\s*4\s*,\s*1\s*,", line)
        if m and m.group(1).lower() in drop_addrs:
            removed.append(m.group(1).lower())
            continue
        out_lines.append(line)
    assert set(removed) == drop_addrs, f"Expected to remove {drop_addrs}, got {removed}"

    out_h = HELPER / f"expected_mp_{dst_design}.h"
    out_h.write_text("\n".join(out_lines) + "\n", encoding="utf-8", newline="\n")

    OUT_C2.mkdir(parents=True, exist_ok=True)
    shas: dict[int, str] = {}
    for lv in (19, 20):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{dst_design}.so"
        run(
            CC_SO + [
                f"-DLEVEL={lv}",
                f'-DMP_H="expected_mp_{dst_design}.h"',
                "-DAVCAM_PHYS=0x401000000UL",
                "readcheck.c",
                "-o", str(out_so),
            ],
            cwd=HELPER,
        )
        data = out_so.read_bytes()
        assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B: {len(data)} B"
        assert b"libJit.so\x00" in data, f"Missing DT_SONAME in {out_so.name}"
        sha = hashlib.sha256(data).hexdigest()
        shas[lv] = sha
        print(f"  BUILT {out_so.name}: {len(data)} B, SHA256={sha}")
    return shas


def main() -> None:
    s57 = build_proxy_safe_ogfile("ogfile57r300m1_c2_v4", "ogfile57_proxy_c2_v5")
    s69 = build_proxy_safe_ogfile("ogfile69r300m1_c2_v4", "ogfile69_proxy_c2_v5")
    for design, shas in (("ogfile57_proxy_c2_v5", s57), ("ogfile69_proxy_c2_v5", s69)):
        for lv, sha in shas.items():
            print(f'    ({lv}, "{design}"): "{sha}",')


if __name__ == "__main__":
    main()
