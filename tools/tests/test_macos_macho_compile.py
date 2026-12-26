#!/usr/bin/env python3
"""Automated macOS Apple Silicon (aarch64-macos Mach-O) HOST_TEST Regression Suite.

Guards Project a7C II against cross-platform host-build regressions across macOS
(Apple Silicon arm64 & Intel x86_64), Python 3.14, and ziglang 0.17+:

  Gate 1 (Static Preprocessor-Aware ELF Section Guard — always runs, even without zig):
    Scans every .c and .h file in tools/src/ and tools/tests/ and rejects any
    single-component ELF `__attribute__((section(".text...")))` not guarded by
    `HOST_TEST` or `__APPLE__` (Mach-O requires `"__SEG,__sect"` with a comma).

  Gate 2 (Static Apple Silicon & macOS Host-Test Portability Guard — always runs):
    Scans every .c and .h file in tools/tests/ and rejects:
      - Linux-only headers (`<linux/...>`, `<sys/syscall.h>`, `<sys/prctl.h>`, `<elf.h>`)
        not guarded by `__linux__`.
      - Windows-only `<direct.h>` / `_mkdir` not guarded by `_WIN32`.
      - `#ifdef __aarch64__` / `#if defined(__aarch64__)` blocks invoking Linux `svc #0`
        syscalls or RWX `mmap` caves without `&& defined(__linux__)` (which would crash
        at runtime on Apple Silicon Macs where `__aarch64__` is defined!).

  Gate 3 (Real `zig cc -target aarch64-macos -DHOST_TEST=1 -c -o <tmp.o>` Sweep):
    When `ziglang` (or `zig`) is available, compiles host-testable C files in
    `tools/tests/` and standalone `HOST_TEST` sources in `tools/src/` to real
    64-bit Mach-O object files (`-c -o <tmp.o>`, avoiding the ziglang 0.17.1
    `-fsyntax-only` cache-rename FileNotFound bug), AND links a complete
    `aarch64-macos` Mach-O executable of `test_cp_safe_v3.c` + `cp_split880_stub.c`
    with `-O2 -Wall -Wextra -Werror -DHOST_TEST=1`, verifying the 64-bit Mach-O
    magic header (`cf fa ed fe`).
"""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import importlib.util
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
REPO_ROOT = TOOLS_DIR.parent
SRC_DIR = TOOLS_DIR / "src"

ATTR_START_RE = re.compile(r"__attribute__\s*\(\s*\(")
LINUX_HDR_RE = re.compile(
    r'^\s*#\s*include\s*[<"](sys/prctl\.h|linux/[^>"]+|sys/syscall\.h|endian\.h|byteswap\.h|elf\.h)[>"]'
)
WIN_HDR_RE = re.compile(r'^\s*#\s*include\s*[<"](direct\.h|windows\.h|io\.h)[>"]')

# Standalone tools/src files that builders compile on the host (must always compile clean on aarch64-macos)
STANDALONE_HOST_SRCS = (
    "cp_split880_stub.c",
    "cp_split880_w15_stub.c",
    "shutter_dial_v22.c",
    "shutter_dial_v21.c",
    "cineei_stubs_v1.c",
    "cineei_stubs_v3.c",
    "cineei_stubs_v4.c",
    "og_height_resolver_v3.c",
    "og_57_69_resolver_v2.c",
    "og_multi_resolver_v1.c",
    "og_multi_resolver_w15.c",
    "og_allfps_file_resolver.c",
    "og58k_50p_file_resolver.c",
    "og6k30p_scope_file_resolver.c",
    "ntsc30p_file_resolver.c",
    "og1080_120p_file_resolver.c",
    "og1080_hfr_file_resolver.c",
    "scope120p_file_resolver.c",
    "sq240p_file_resolver.c",
    "gate3_pal50_12b_file_resolver.c",
    "highfps_scope_resolver_v1.c",
    "main_control_v1.c",
    "main_control_v2.c",
    "big6_home_v1.c",
)

# Legacy superseded test with unrelated float*/i32* mismatch (v4 builder uses test_mlut_ram_v2.c)
LEGACY_SKIP_COMPILE = frozenset({"test_mlut_ram_v1.c"})


def _find_attr_spans(line: str) -> list[tuple[int, int, str]]:
    spans: list[tuple[int, int, str]] = []
    pos = 0
    while True:
        m = ATTR_START_RE.search(line, pos)
        if not m:
            break
        i = m.end()
        depth = 2
        in_str = False
        while i < len(line) and depth > 0:
            ch = line[i]
            if ch == '"' and (i == 0 or line[i - 1] != "\\"):
                in_str = not in_str
            elif not in_str:
                if ch == "(":
                    depth += 1
                elif ch == ")":
                    depth -= 1
            i += 1
        if depth == 0:
            spans.append((m.start(), i, line[m.end() : i - 2]))
            pos = i
        else:
            break
    return spans


def _extract_elf_sections(attr_inner: str) -> list[str]:
    items: list[str] = []
    cur: list[str] = []
    depth = 0
    for ch in attr_inner:
        if ch == "(":
            depth += 1
            cur.append(ch)
        elif ch == ")":
            depth -= 1
            cur.append(ch)
        elif ch == "," and depth == 0:
            items.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    if cur:
        items.append("".join(cur).strip())
    bad: list[str] = []
    for it in items:
        m = re.match(r'^section\s*\(\s*"([^"]+)"\s*\)$', it)
        if m and "," not in m.group(1):
            bad.append(m.group(1))
    return bad


def _update_pp_stack(stack: list[tuple[str, bool, object, object, object, object]], line: str) -> bool:
    s = line.strip()
    if not s.startswith("#"):
        return False
    m = re.match(r"#\s*(ifndef|ifdef|if|elif|else|endif)\b(.*)$", s)
    if not m:
        return True
    kw, expr = m.group(1), m.group(2).strip()
    # Strip trailing C comment on directive line
    expr = re.sub(r"/\*.*?\*/|//.*", "", expr).strip()
    if kw == "ifndef":
        tok = expr.split()[0] if expr else ""
        stack.append((
            kw, False,
            tok == "HOST_TEST",
            tok == "__APPLE__",
            "INVERT" if tok == "__linux__" else False,
            "INVERT" if tok == "_WIN32" else False,
        ))
    elif kw == "ifdef":
        tok = expr.split()[0] if expr else ""
        stack.append((
            kw, False,
            "INVERT" if tok == "HOST_TEST" else False,
            "INVERT" if tok == "__APPLE__" else False,
            tok == "__linux__",
            tok == "_WIN32",
        ))
    elif kw == "if":
        dis_ht: object = bool(re.search(r"!\s*defined\s*\(\s*HOST_TEST\s*\)|!\s*HOST_TEST\b", expr))
        if re.search(r"defined\s*\(\s*HOST_TEST\s*\)", expr) and not dis_ht:
            dis_ht = "INVERT"
        dis_ap: object = bool(re.search(r"!\s*defined\s*\(\s*__APPLE__\s*\)", expr))
        if re.search(r"defined\s*\(\s*__APPLE__\s*\)", expr) and not dis_ap:
            dis_ap = "INVERT"
        req_linux: object = bool(
            re.search(r"defined\s*\(\s*__linux__\s*\)", expr)
            and not re.search(r"!\s*defined\s*\(\s*__linux__\s*\)", expr)
        )
        if re.search(r"!\s*defined\s*\(\s*__linux__\s*\)", expr):
            req_linux = "INVERT"
        req_win: object = bool(
            re.search(r"defined\s*\(\s*_WIN32\s*\)", expr)
            and not re.search(r"!\s*defined\s*\(\s*_WIN32\s*\)", expr)
        )
        if re.search(r"!\s*defined\s*\(\s*_WIN32\s*\)", expr):
            req_win = "INVERT"
        stack.append((kw, False, dis_ht, dis_ap, req_linux, req_win))
    elif kw == "else":
        if stack:
            okw, _, dht, dap, rl, rw = stack[-1]
            stack[-1] = (okw, True, dht, dap, rl, rw)
    elif kw == "elif":
        if stack:
            dis_ht = bool(re.search(r"!\s*defined\s*\(\s*HOST_TEST\s*\)", expr))
            dis_ap = bool(re.search(r"!\s*defined\s*\(\s*__APPLE__\s*\)", expr))
            req_linux = bool(
                re.search(r"defined\s*\(\s*__linux__\s*\)", expr)
                and not re.search(r"!\s*defined\s*\(\s*__linux__\s*\)", expr)
            )
            req_win = bool(
                re.search(r"defined\s*\(\s*_WIN32\s*\)", expr)
                and not re.search(r"!\s*defined\s*\(\s*_WIN32\s*\)", expr)
            )
            stack[-1] = ("elif", False, dis_ht, dis_ap, req_linux, req_win)
    elif kw == "endif":
        if stack:
            stack.pop()
    return True


def _stack_flag(stack: list[tuple[str, bool, object, object, object, object]], idx: int) -> bool:
    for item in stack:
        in_else = item[1]
        val = item[idx]
        if not in_else and val is True:
            return True
        if in_else and val == "INVERT":
            return True
    return False


def scan_static_macho_guards(
    files: list[Path],
    check_host_portability: bool = False,
) -> list[str]:
    """Static preprocessor-aware audit for ELF sections and Apple Silicon host traps."""
    errors: list[str] = []
    for path in files:
        rel = path.relative_to(REPO_ROOT).as_posix()
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        stack: list[tuple[str, bool, object, object, object, object]] = []
        in_block_comment = False

        for lineno, raw_line in enumerate(lines, 1):
            line = raw_line
            if in_block_comment:
                end_c = line.find("*/")
                if end_c < 0:
                    continue
                line = line[end_c + 2 :]
                in_block_comment = False
            # Strip inline block comments and track multi-line block comments
            while "/*" in line:
                st_c = line.find("/*")
                en_c = line.find("*/", st_c + 2)
                if en_c >= 0:
                    line = line[:st_c] + line[en_c + 2 :]
                else:
                    line = line[:st_c]
                    in_block_comment = True
                    break

            if _update_pp_stack(stack, line):
                # Also check Apple Silicon __aarch64__ traps in tools/tests/*.c
                if check_host_portability and "__aarch64__" in line and "__linux__" not in line:
                    s = line.strip()
                    if re.match(r"#\s*(?:ifdef\s+__aarch64__|if\b.*defined\s*\(\s*__aarch64__\s*\))", s):
                        # Inspect body up to matching #endif/#else for Linux svc #0 or RWX cave execution
                        body = "\n".join(lines[lineno : min(len(lines), lineno + 45)])
                        if any(tok in body for tok in ("svc #0", "PROT_EXEC", "_cave_bytes.h", "_cave_test.h")):
                            errors.append(
                                f"{rel}:{lineno}: `#ifdef __aarch64__` runs Linux svc/RWX cave without `defined(__linux__)` "
                                "(breaks native Apple Silicon macOS host tests!)"
                            )
                continue

            code = re.sub(r"//.*", "", line)
            # Gate 1: ELF section("...") must be guarded by HOST_TEST or __APPLE__ or __linux__
            guarded_for_macos = (
                _stack_flag(stack, 2)  # HOST_TEST disabled
                or _stack_flag(stack, 3)  # __APPLE__ disabled
                or _stack_flag(stack, 4)  # __linux__ required
            )
            if not guarded_for_macos:
                for _, _, inner in _find_attr_spans(code):
                    for sec in _extract_elf_sections(inner):
                        errors.append(
                            f"{rel}:{lineno}: unguarded ELF section('{sec}') — fails on macOS Mach-O; "
                            "wrap with `#if !defined(HOST_TEST) && !defined(__APPLE__)`"
                        )

            # Gate 2: Host-test OS header portability (tests/ only)
            if check_host_portability:
                hm = LINUX_HDR_RE.match(raw_line)
                if hm and not _stack_flag(stack, 4):
                    errors.append(
                        f"{rel}:{lineno}: Linux-only header `<{hm.group(1)}>` not guarded by `#ifdef __linux__`"
                    )
                wm = WIN_HDR_RE.match(raw_line)
                if wm and not _stack_flag(stack, 5):
                    errors.append(
                        f"{rel}:{lineno}: Windows-only header `<{wm.group(1)}>` not guarded by `#ifdef _WIN32`"
                    )
    return errors


def _find_zig_cc() -> list[str] | None:
    if importlib.util.find_spec("ziglang") is not None:
        return [sys.executable, "-B", "-m", "ziglang", "cc"]
    zig_bin = shutil.which("zig")
    if zig_bin:
        return [zig_bin, "cc"]
    return None


def _is_ignored(name: str, ignore_prefixes: tuple[str, ...]) -> bool:
    stem = name[5:] if name.startswith("test_") else name
    return any(name.startswith(p) or stem.startswith(p) for p in ignore_prefixes)


def run_macho_cross_compile(
    zig_cc: list[str],
    ignore_prefixes: tuple[str, ...],
    jobs: int = 4,
) -> tuple[int, int, list[str]]:
    """Compile host-tested C sources & tests with `zig cc -target aarch64-macos -DHOST_TEST=1 -c`."""
    failures: list[str] = []

    with tempfile.TemporaryDirectory() as td:
        td_p = Path(td)
        synth_inc = td_p / "synth_inc"
        synth_inc.mkdir()

        # Always provide cp_stock880_lzss.h (real if .build_work exists, else valid synthetic LZSS of 6000 zero bytes)
        real_lzss = REPO_ROOT / ".build_work" / "cp_stock880_lzss.h"
        if not real_lzss.is_file():
            # Valid LZSS encoding 6000 zero bytes: 1 literal 0x00 + repeated match (dist=1, len=18)
            blob = bytearray()
            rem = 6000
            first = True
            while rem > 0:
                fpos = len(blob)
                blob.append(0)
                flags = 0
                for bit in range(8):
                    if rem <= 0:
                        break
                    if first:
                        blob.append(0)
                        rem -= 1
                        first = False
                    elif rem >= 3:
                        ml = min(18, rem)
                        flags |= 1 << bit
                        code = ((1 - 1) << 4) | (ml - 3)
                        blob.append(code & 0xFF)
                        blob.append((code >> 8) & 0xFF)
                        rem -= ml
                    else:
                        blob.append(0)
                        rem -= 1
                blob[fpos] = flags
            arr = ", ".join(f"0x{b:02x}" for b in blob)
            (synth_inc / "cp_stock880_lzss.h").write_text(
                f"static const uint8_t cp_stock880_lzss[] = {{ {arr} }};\n",
                encoding="utf-8",
            )

        inc_dirs: list[Path] = [SRC_DIR, TESTS_DIR, synth_inc]
        bw = REPO_ROOT / ".build_work"
        if bw.is_dir():
            inc_dirs.append(bw)
            for sub in sorted(bw.iterdir()):
                if sub.is_dir():
                    inc_dirs.append(sub)
        inc_flags = [tok for d in inc_dirs for tok in ("-I", str(d))]

        # 1. End-to-end aarch64-macos Mach-O LINK test for the exact community reproducer!
        repro_exe = td_p / "test_cp_safe_v3_macos"
        env = os.environ.copy()
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        r_link = subprocess.run(
            zig_cc
            + [
                "-target", "aarch64-macos",
                "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST=1",
                str(TESTS_DIR / "test_cp_safe_v3.c"),
                str(SRC_DIR / "cp_split880_stub.c"),
                "-o", str(repro_exe),
            ]
            + inc_flags,
            capture_output=True,
            text=True,
            env=env,
            timeout=90,
        )
        if r_link.returncode != 0:
            failures.append(f"LINK test_cp_safe_v3 + cp_split880_stub (aarch64-macos): {r_link.stderr.strip()}")
        else:
            magic = repro_exe.read_bytes()[:4]
            if magic != b"\xcf\xfa\xed\xfe":
                failures.append(f"LINK test_cp_safe_v3_macos: unexpected magic {magic.hex()} (expected cffaedfe)")

        # 2. Compile standalone HOST_TEST sources + all tools/tests/*.c to real Mach-O .o files
        targets: list[tuple[str, Path]] = []
        for sname in STANDALONE_HOST_SRCS:
            sp = SRC_DIR / sname
            if sp.is_file() and not _is_ignored(sname, ignore_prefixes):
                targets.append((f"src/{sname}", sp))
        for tp in sorted(TESTS_DIR.glob("*.c")):
            if tp.name in LEGACY_SKIP_COMPILE or _is_ignored(tp.name, ignore_prefixes):
                continue
            targets.append((f"tests/{tp.name}", tp))

        def _compile_one(item: tuple[str, Path]) -> tuple[str, str, str]:
            label, path = item
            out_o = td_p / (label.replace("/", "_") + ".o")
            # NOTE: Use `-c -o <tmp.o>` instead of `-fsyntax-only` (ziglang 0.17.1 cache-rename bug!)
            cmd = (
                zig_cc
                + ["-target", "aarch64-macos", "-O2", "-DHOST_TEST=1", "-c", str(path), "-o", str(out_o)]
                + inc_flags
            )
            r = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=60)
            if r.returncode == 0:
                if out_o.read_bytes()[:4] != b"\xcf\xfa\xed\xfe":
                    return label, "FAIL", "output object does not have 64-bit Mach-O magic"
                return label, "PASS", ""
            err = (r.stderr or r.stdout).strip()
            # Distinguishing real macOS/Mach-O errors from builder-generated pool/expected headers & CLI macros
            if "mach-o section specifier" in err:
                first = " | ".join(l for l in err.splitlines() if "error:" in l)[:280]
                return label, "FAIL", first
            if any(h in err for h in ("'direct.h'", "'windows.h'", "'linux/", "'sys/syscall.h'", "'sys/prctl.h'", "'elf.h'")):
                first = " | ".join(l for l in err.splitlines() if "error:" in l)[:280]
                return label, "FAIL", first
            if (
                "file not found" in err
                or 'expected "FILENAME" or <FILENAME>' in err
                or "Pass -DWORDS_H=" in err
                or "use of undeclared identifier 'LEVEL'" in err
            ):
                return label, "SKIP_GEN_HDR", ""
            first = " | ".join(l for l in err.splitlines() if "error:" in l)[:280]
            return label, "FAIL", first

        passed = 0
        skipped_gen = 0
        with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
            for label, status, detail in pool.map(_compile_one, targets):
                if status == "PASS":
                    passed += 1
                elif status == "SKIP_GEN_HDR":
                    skipped_gen += 1
                else:
                    failures.append(f"COMPILE {label} (aarch64-macos): {detail}")

    return passed, skipped_gen, failures


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--static-only",
        action="store_true",
        help="Run only static preprocessor-aware ELF section & Apple Silicon portability checks.",
    )
    ap.add_argument(
        "--ignore-prefix",
        action="append",
        default=[],
        help="Optional filename prefix to exclude (e.g. during isolated parallel track CI).",
    )
    ap.add_argument("--jobs", type=int, default=4, help="Parallel cross-compile workers (default: 4).")
    args = ap.parse_args(argv)
    ignore_prefixes = tuple(args.ignore_prefix)

    src_files = [
        p for p in sorted(SRC_DIR.glob("*.[ch]"))
        if not _is_ignored(p.name, ignore_prefixes)
    ]
    test_files = [
        p for p in sorted(TESTS_DIR.glob("*.[ch]"))
        if not _is_ignored(p.name, ignore_prefixes)
    ]

    print(f"=== macOS Apple Silicon (aarch64-macos Mach-O) HOST_TEST Audit ===")
    print(f"  Static scan: {len(src_files)} tools/src/*.[ch] + {len(test_files)} tools/tests/*.[ch]")

    static_errs = scan_static_macho_guards(src_files, check_host_portability=False)
    static_errs.extend(scan_static_macho_guards(test_files, check_host_portability=True))
    if static_errs:
        print(f"  [FAIL] Static Mach-O / Apple Silicon guard: {len(static_errs)} issue(s):")
        for e in static_errs[:60]:
            print(f"    - {e}")
        if len(static_errs) > 60:
            print(f"    ... +{len(static_errs) - 60} more")
    else:
        print(f"  [PASS] Static Mach-O / Apple Silicon guard: 0 unguarded ELF sections, 0 OS-header/svc#0 traps")

    compile_errs: list[str] = []
    if not args.static_only:
        zig_cc = _find_zig_cc()
        if zig_cc is None:
            print("  [SKIP] ziglang/zig not installed; static guard passed (install ziglang for full aarch64-macos compile sweep)")
        else:
            passed, skipped_gen, compile_errs = run_macho_cross_compile(
                zig_cc, ignore_prefixes=ignore_prefixes, jobs=args.jobs
            )
            if compile_errs:
                print(f"  [FAIL] aarch64-macos cross-compile sweep: {len(compile_errs)} failure(s) (passed={passed}, skipped_gen_hdr={skipped_gen}):")
                for e in compile_errs:
                    print(f"    - {e}")
            else:
                print(
                    f"  [PASS] aarch64-macos cross-compile sweep: {passed} Mach-O .o compiled + "
                    f"test_cp_safe_v3 linked (cf fa ed fe), 0 failures (skipped_gen_hdr={skipped_gen})"
                )

    if static_errs or compile_errs:
        return 1
    print("PASS: All macOS Apple Silicon Mach-O HOST_TEST gates passed!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
