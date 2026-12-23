"""Cross-platform path and toolchain resolver for Project a7C II builders.

Works identically on macOS, Linux, and Windows from any repository clone directory
without hardcoded user paths, repo folder names, or Windows-only .venv assumptions.

Environment variables (all optional; auto-detected when omitted):
  A7CII_MOD_ROOT           Workspace root containing unpacked_201/ & a7cii-open-gate-test/
  A7CII_UNPACKED_DIR       Path to unpacked official Ver. 2.01 firmware directory
  A7CII_UPSTREAM_DIR       Path to upstream ArcaneLantern/a7cii-open-gate-test checkout
  A7CII_OUT_C2             Output directory for compiled libJit_c2_*.so helpers
  A7CII_HELPER_DIR         Directory for readcheck.c and generated expected_*.h headers
  A7CII_DESIGNS_DIR        Directory for generated *_c2_v*.json design metadata
  A7CII_WORK_DIR           Scratch directory for intermediate .o/.elf/.bin/host tests
  A7CII_PYTHON             Python interpreter with ziglang & capstone installed
  A7CII_SKIP_QEMU          Set to "1" to skip optional WSL2/QEMU smoke steps
  A7CII_SKIP_HOST_TESTS    Set to "1" to skip compiling/running C host unit tests
  A7CII_SKIP_BUILDER_SELFTEST  Set to "1" to defer c2_level_run --selftest to orchestrator
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

BUILDERS_DIR = Path(__file__).resolve().parent
TOOLS_DIR    = BUILDERS_DIR.parent
REPO_ROOT    = TOOLS_DIR.parent
SRC_DIR      = TOOLS_DIR / "src"
TESTS_DIR    = TOOLS_DIR / "tests"
SCRIPTS_DIR  = REPO_ROOT / "scripts"
LUTS_DIR     = REPO_ROOT / "luts"

EXE_SUFFIX = ".exe" if os.name == "nt" else ""


def _first_existing(candidates: list[Path], check_fn=Path.is_dir) -> Path:
    for cand in candidates:
        if check_fn(cand):
            return cand.resolve()
    return candidates[0].resolve()


def resolve_mod_root() -> Path:
    for env_key in ("A7CII_MOD_ROOT", "SONY_MOD_ROOT"):
        val = os.environ.get(env_key)
        if val:
            return Path(val).expanduser().resolve()
    for cand in (REPO_ROOT, REPO_ROOT.parent, Path.cwd().resolve()):
        if (
            (cand / "a7cii-open-gate-test").is_dir()
            or (cand / "a7cii-open-gate-kit-v1").is_dir()
            or (cand / "unpacked_201").is_dir()
        ):
            return cand.resolve()
    return REPO_ROOT


def resolve_upstream_dir(mod_root: Path | None = None) -> Path:
    env = os.environ.get("A7CII_UPSTREAM_DIR")
    if env:
        return Path(env).expanduser().resolve()
    mr = mod_root or resolve_mod_root()
    candidates = [
        REPO_ROOT / "a7cii-open-gate-test",
        TOOLS_DIR / "a7cii-open-gate-test",
        mr / "a7cii-open-gate-test",
        mr / "a7cii-open-gate-kit-v1",
        REPO_ROOT / "a7cii-open-gate-kit-v1",
    ]
    # Prefer a checkout that actually has one_session.py (commit b526851+)
    for cand in candidates:
        if (cand / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py").is_file():
            return cand.resolve()
    return _first_existing(candidates)


def resolve_unpacked_dir(mod_root: Path | None = None) -> Path:
    env = os.environ.get("A7CII_UNPACKED_DIR")
    if env:
        return Path(env).expanduser().resolve()
    mr = mod_root or resolve_mod_root()
    return _first_existing([
        REPO_ROOT / "unpacked_201",
        mr / "unpacked_201",
        REPO_ROOT / "unpacked",
        mr / "unpacked",
    ])


MOD_ROOT     = resolve_mod_root()
UPSTREAM_DIR = resolve_upstream_dir(MOD_ROOT)
UNPACKED_DIR = resolve_unpacked_dir(MOD_ROOT)

DEV_DIR      = UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW        = DEV_DIR / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ       = DEV_DIR / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSENCORE   = DEV_DIR / "nflasha15_unpacked" / "lib" / "libsencore.so"
LIBMPR       = DEV_DIR / "nflasha15_unpacked" / "lib" / "libmpr.so"
CPAPP        = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM        = DEV_DIR / "nflasha3_unpacked" / "av-cam.bin"
UXC_DIR      = DEV_DIR / "nflasha15_unpacked" / "share" / "app"

UPSTREAM_TOOLS = UPSTREAM_DIR / "windows" / "tools"
CT6_DIR        = UPSTREAM_TOOLS / "camera_tests" / "CT6_memory_read_check"
HELPER_DIR     = Path(os.environ.get("A7CII_HELPER_DIR", str(CT6_DIR / "helper"))).expanduser().resolve()
HELPER_C2_DIR  = Path(os.environ.get("A7CII_OUT_C2", str(CT6_DIR / "helper_c2"))).expanduser().resolve()
HELPER_PP_DIR  = CT6_DIR / "helper_pp"
DESIGNS_DIR    = Path(os.environ.get("A7CII_DESIGNS_DIR", str(UPSTREAM_TOOLS / "modding" / "designs"))).expanduser().resolve()

WORK_ROOT      = Path(os.environ.get("A7CII_WORK_DIR", str(REPO_ROOT / ".build_work"))).expanduser().resolve()
PY             = Path(os.environ.get("A7CII_PYTHON", sys.executable))


def work_dir(name: str) -> Path:
    d = WORK_ROOT / name
    d.mkdir(parents=True, exist_ok=True)
    return d


def host_exe(path: Path | str) -> Path:
    p = Path(path)
    if os.name == "nt":
        if p.suffix.lower() != ".exe":
            return p.with_suffix(p.suffix + ".exe") if p.suffix else p.with_suffix(".exe")
        return p
    if p.suffix.lower() == ".exe":
        return p.with_suffix("")
    return p


def find_file(name: str, extra_dirs: tuple[Path, ...] = ()) -> Path:
    for base in (*extra_dirs, SRC_DIR, TESTS_DIR, BUILDERS_DIR, HELPER_DIR, WORK_ROOT, SCRIPTS_DIR, LUTS_DIR):
        cand = base / name
        if cand.is_file():
            return cand
    # Also check one level down inside WORK_ROOT (e.g. build_og_menu_v1/og_menu_pool_ntsc.h)
    if WORK_ROOT.is_dir():
        for sub in sorted(WORK_ROOT.iterdir()):
            if sub.is_dir():
                cand = sub / name
                if cand.is_file():
                    return cand
    return SRC_DIR / name


def safe_copy2(src: Path | str, dst: Path | str) -> Path:
    """Copy src -> dst safely; no-op when src and dst resolve to the same file."""
    sp = Path(src)
    dp = Path(dst)
    try:
        if sp.exists() and dp.exists() and sp.resolve() == dp.resolve():
            return dp
    except OSError:
        pass
    dp.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(sp, dp)
    return dp


def ensure_sys_paths() -> None:
    for p in (TOOLS_DIR, BUILDERS_DIR, SCRIPTS_DIR, TESTS_DIR, CT6_DIR, HELPER_C2_DIR, HELPER_PP_DIR):
        s = str(p)
        if p.is_dir() and s not in sys.path:
            sys.path.insert(0, s)


def ensure_cp_stock880_lzss() -> Path:
    """Generate cp_stock880_lzss.h cleanly from local unpacked Ver. 2.01 cpapp-b.bin."""
    WORK_ROOT.mkdir(parents=True, exist_ok=True)
    out_h = WORK_ROOT / "cp_stock880_lzss.h"
    if out_h.is_file() and out_h.stat().st_size > 1000:
        return out_h
    cp = CPAPP.read_bytes()
    base = 0x00108000
    data = cp[0xD57C18 - base : 0xD57C18 - base + 3000] + cp[0xD587D0 - base : 0xD587D0 - base + 3000]
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            best_len, best_dist = 0, 0
            start = max(0, i - 4096)
            for d in range(1, i - start + 1):
                ml = 0
                while ml < 18 and i + ml < n and data[i - d + ml] == data[i + ml]:
                    ml += 1
                if ml > best_len:
                    best_len, best_dist = ml, d
                    if ml == 18:
                        break
            if best_len >= 3:
                flags |= 1 << bit
                code = ((best_dist - 1) << 4) | (best_len - 3)
                out.append(code & 0xFF)
                out.append((code >> 8) & 0xFF)
                i += best_len
            else:
                out.append(data[i])
                i += 1
        out[flag_pos] = flags
    blob = bytes(out)
    rows = [
        "    " + ", ".join(f"0x{b:02x}" for b in blob[k : k + 16]) + ","
        for k in range(0, len(blob), 16)
    ]
    out_h.write_text(
        f"/* Auto-generated LZSS of stock cpapp-b.bin 0xd57c18 (3000B) + 0xd587d0 (3000B) -> {len(blob)} bytes. */\n"
        "static const uint8_t cp_stock880_lzss[] = {\n" + "\n".join(rows) + "\n};\n",
        encoding="utf-8",
        newline="\n",
    )
    return out_h


def ensure_cp_split880_stub_bin() -> Path:
    """Compile freestanding ARMv7 Thumb-2 cp_split880_stub.bin @ 0x00c2f490 from clean-room C + local LZSS."""
    WORK_ROOT.mkdir(parents=True, exist_ok=True)
    bin_880 = WORK_ROOT / "cp_split880_stub.bin"
    if bin_880.is_file() and bin_880.stat().st_size > 1000:
        return bin_880
    ensure_cp_stock880_lzss()
    ld_880 = WORK_ROOT / "cp_split880_stub.ld"
    ld_880.write_text(
        "ENTRY(cp_split880_entry)\n"
        "SECTIONS {\n"
        "    . = 0x00c2f490;\n"
        "    .text : {\n"
        "        KEEP(*(.text.entry))\n"
        "        *(.text*)\n"
        "        *(.rodata*)\n"
        "    }\n"
        "    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM.*) }\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    obj_880 = WORK_ROOT / "cp_split880_stub.o"
    elf_880 = WORK_ROOT / "cp_split880_stub.elf"
    src_c = find_file("cp_split880_stub.c")
    subprocess.run(
        [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a7", "-mthumb",
            "-Os", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
            "-Wall", "-Wextra", "-Werror",
            f"-I{WORK_ROOT}", f"-I{SRC_DIR}",
            "-c", str(src_c), "-o", str(obj_880),
        ],
        check=True,
    )
    subprocess.run(
        [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a7", "-mthumb",
            "-nostdlib", f"-Wl,-T,{ld_880}", "-Wl,--gc-sections", "-Wl,--build-id=none",
            str(obj_880), "-o", str(elf_880),
        ],
        check=True,
    )
    subprocess.run(
        [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_880), str(bin_880)],
        check=True,
    )
    return bin_880


def skip_qemu() -> bool:
    val = os.environ.get("A7CII_SKIP_QEMU", "").strip().lower()
    if val in ("1", "true", "yes"):
        return True
    if val in ("0", "false", "no"):
        return False
    # All optional builder QEMU steps invoke WSL2 + MOD_ROOT/qemu-bench/layer1_qemu_harness.py
    # and qemu-bench/wsl-tools/qemu-aarch64-static, which do not ship in a clean GitHub clone.
    if os.name != "nt" or shutil.which("wsl") is None:
        return True
    qbench = MOD_ROOT / "qemu-bench"
    return not (
        (qbench / "layer1_qemu_harness.py").is_file()
        and (qbench / "wsl-tools" / "qemu-aarch64-static").is_file()
    )


def skip_host_tests() -> bool:
    return os.environ.get("A7CII_SKIP_HOST_TESTS", "").strip().lower() in ("1", "true", "yes")


def skip_builder_selftest() -> bool:
    return os.environ.get("A7CII_SKIP_BUILDER_SELFTEST", "").strip().lower() in ("1", "true", "yes")
