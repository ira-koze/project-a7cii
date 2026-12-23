
import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import os
"""Build proxy-safe Beyond-5.7K Open Gate encoders (6.1K 3:2, 6.5K 3:2, 5.7K 4:3) for a7C II Ver. 2.01:
Strips ONLY the 3 unconditional PROF width writes (0x221e1c, 0x222258, 0x22229c) so play57proxy_c2_v2
handles PROF conditionally (clamping 4097..7679 -> 3840 while preserving 720p/1080p Proxy PROF IDs)
and provides instant in-camera proxy playback for 6.1K / 6.5K / 5.7K-4:3!
"""
import hashlib, re, shutil, subprocess
from pathlib import Path

ROOT      = _paths.MOD_ROOT
PY        = _paths.PY
KIT_H     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
TEST_H    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

PROF_ADDRS = ("0x221e1c", "0x222258", "0x22229c")

def run(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)

TARGETS = [
    ("ogfile6144x4096_c2_v1", "ogfile6144x4096_proxy_c2_v1"),
    ("ogfile6528x4288_c2_v1", "ogfile6528x4288_proxy_c2_v1"),
    ("ogfile5760x4224_c2_v1", "ogfile5760x4224_proxy_c2_v1"),
]

for src_name, dst_name in TARGETS:
    src_h = KIT_H / f"expected_mp_{src_name}.h"
    lines = src_h.read_text(encoding="utf8").splitlines()
    out_lines = []
    removed = 0
    for ln in lines:
        if f'#define MP_DESIGN "{src_name}"' in ln:
            out_lines.append(f'#define MP_DESIGN "{dst_name}"')
            continue
        if any(f"{{ {a}, 4, 1," in ln for a in PROF_ADDRS):
            removed += 1
            continue
        out_lines.append(ln)
    assert removed == 3, f"Expected to strip exactly 3 PROF writes in {src_name}, got {removed}"
    dst_h = TEST_H / f"expected_mp_{dst_name}.h"
    dst_h.write_text("\n".join(out_lines) + "\n", encoding="utf8")
    _paths.safe_copy2(dst_h, KIT_H / dst_h.name)

    for lv in (19, 20):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{dst_name}.so"
        run([
            str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
            f"-DLEVEL={lv}", f'-DMP_H="{dst_h.name}"',
            "-DAVCAM_PHYS=0x401000000UL",
            "readcheck.c", "-o", str(out_so),
        ], cwd=str(TEST_H))
        raw = out_so.read_bytes()
        assert len(raw) <= 65520
        sha = hashlib.sha256(raw).hexdigest()
        _paths.safe_copy2(out_so, KIT_C2 / out_so.name)
        print(f'    ({lv}, "{dst_name}"): "{sha}",  # {len(raw)} B')
print("ALL 3 PROXY-SAFE BEYOND-5.7K ENCODERS BUILT CLEANLY!")
