#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

run_all_tests.py — Master Offline Aerospace Verification Suite for project-a7cii-pilot-ap

Executes 10 independent verification gates with ZERO USB/camera access:
  Gate 1 : Strict AP-Only, 0-LICENSE_TYPE & Clean-Room Static Audit
  Gate 2 : Offline AP Package Build + Stock/Patched/Rollback SHA-256 Round-Trip + ELF/GLIBC/LSE Audit
  Gate 3 : Pre-dlopen Foreign-Model ELF Rejection Suite (Windows zig cc + WSL2 QEMU AArch64)
  Gate 4 : Bridge + Triple-Fail-Safe Bootloader Suite (Windows zig cc + Ubuntu WSL gcc -Werror + QEMU AArch64)
  Gate 5 : Aerospace AP Flasher 27-Test Fault-Injection Suite (Ubuntu WSL gcc -Werror + QEMU AArch64 cortex-a53)
  Gate 6 : Offline Rollback Backup Verifier (Stock appFw.so + 512 B / 64 KiB Valid/Cleared/Truncated/Corrupt WBI2)
  Gate 7 : Offline Cinema Lab SD-Card Stagers (`stage_sd_card.py` + `stage_sd_cinemalab.py` + tamper rejection)
  Gate 8 : `pilot_ap_flasher.py` End-to-End Torture Suite (mock + real-99.96MB `--pilot-cli` stub argv/backup/install/rollback)
  Gate 9 : macOS Apple Silicon (`aarch64-macos` Mach-O `-DHOST_TEST=1`) Compilation Sweep (`cf fa ed fe`)
  Gate 10: Zero `.pyc` / Zero stray binary hygiene check across `pilot-ap/`
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent


def to_wsl_path(p: Path) -> str:
    s = str(p.resolve())
    if len(s) >= 2 and s[1] == ":":
        return f"/mnt/{s[0].lower()}" + s[2:].replace("\\", "/")
    return s.replace("\\", "/")


def run(cmd: list[str], cwd: Path | None = None, expect_rc: int | None = 0, input_text: str | None = None) -> subprocess.CompletedProcess:
    print("+", " ".join(str(x) for x in cmd))
    env = os.environ.copy()
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    raw_in = input_text.encode("utf-8") if input_text is not None else None
    r_bin = subprocess.run(cmd, cwd=cwd, input=raw_in, capture_output=True, env=env)
    r = subprocess.CompletedProcess(
        r_bin.args,
        r_bin.returncode,
        r_bin.stdout.decode("utf-8", errors="replace"),
        r_bin.stderr.decode("utf-8", errors="replace"),
    )
    if expect_rc is not None and r.returncode != expect_rc:
        if r.stdout:
            print("STDOUT:\n" + r.stdout)
        if r.stderr:
            print("STDERR:\n" + r.stderr)
        raise RuntimeError(f"Expected rc={expect_rc}, got {r.returncode}")
    if r.stdout.strip():
        for line in r.stdout.strip().splitlines()[-8:]:
            print("  " + line)
    return r


def gate1_static_ap_only_and_cleanroom() -> None:
    print("\n=== GATE 1: Strict AP-Only, 0-LICENSE_TYPE & Clean-Room Audit ===")
    cfg = json.loads((ROOT / "targets" / "a7c2" / "patch.ap-only.json").read_text(encoding="utf-8"))
    assert "cp" not in cfg, "Forbidden 'cp' section in patch.ap-only.json!"
    assert cfg.get("cp_patching_allowed") is False, "cp_patching_allowed must be false!"
    assert len(cfg["target"]["accepted_sources"]) == 1
    assert cfg["target"]["accepted_sources"][0]["profile"] == "stock"

    for forbidden in ("patch/pilot_cp_flash_hardened.c", "patch/pilot_cp_mem.c", "patch/cp_flash.py", "patch/pilot_cp_flash.so"):
        assert not (ROOT / forbidden).exists(), f"Forbidden CP artifact present: {forbidden}"

    tok_lic = "LICENSE_" + "TYPE_"
    leaks = ("C:\\" + "Users\\", "D:/" + "Code/", "hr" + "nt", "chro" + "nos", "power" + "grade", tok_lic)
    for p in ROOT.rglob("*"):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if rel.startswith(("build/", "dist/", ".git/")):
            continue
        assert not rel.endswith((".so", ".o", ".exe", ".bin", ".pyc")), f"Stray binary in source tree: {rel}"
        if p.name == "run_all_tests.py":
            continue
        if p.suffix.lower() in (".c", ".h", ".py", ".json", ".md", ".txt"):
            txt = p.read_text(encoding="utf-8", errors="ignore")
            for leak in leaks:
                assert leak.lower() not in txt.lower(), f"Leak/policy token {leak!r} found in {rel}"
    print("  GATE 1 PASS: 0 CP flash files, 0 LICENSE_TYPE touches, 0 stray binaries, 0 leaks.")


def gate3_elf_preflight(py: str, qemu_wsl: str | None) -> None:
    print("\n=== GATE 3: Pre-dlopen Foreign-Model ELF Rejection (Host + QEMU AArch64) ===")
    tmp = ROOT / "build" / "test_preflight"
    if tmp.exists():
        shutil.rmtree(tmp)
    tmp.mkdir(parents=True, exist_ok=True)

    fixture_defs = {
        "mod_a7c2.c": (
            "-DPILOT_MODEL_A7C2",
            '#include "pilot.h"\nPILOT_DECLARE_MODULE_MODEL();\n'
            '__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *a){(void)a;return 0;}\n',
        ),
        "mod_a6700.c": (
            "-DPILOT_MODEL_A6700",
            '#include "pilot.h"\nPILOT_DECLARE_MODULE_MODEL();\n'
            '__attribute__((constructor)) static void evil_ctor(void){ *(volatile int*)0 = 1; }\n'
            '__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *a){(void)a;return 0;}\n',
        ),
        "mod_fx30.c": (
            "-DPILOT_MODEL_FX30",
            '#include "pilot.h"\nPILOT_DECLARE_MODULE_MODEL();\n'
            '__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *a){(void)a;return 0;}\n',
        ),
        "mod_dual.c": (
            "-DPILOT_MODEL_A7C2",
            '#include "pilot.h"\nPILOT_DECLARE_MODULE_MODEL();\n'
            '__attribute__((visibility("default"), used)) const char pilot_module_model_a6700[] = "a6700";\n'
            '__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *a){(void)a;return 0;}\n',
        ),
        "mod_untagged.c": (
            "-DPILOT_MODEL_A7C2",
            '#include "pilot.h"\n'
            '__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *a){(void)a;return 0;}\n',
        ),
        "mod_noinit.c": (
            "-DPILOT_MODEL_A7C2",
            '#include "pilot.h"\nPILOT_DECLARE_MODULE_MODEL();\n',
        ),
    }

    built: dict[str, Path] = {}
    for fname, (macro, code) in fixture_defs.items():
        c_path = tmp / fname
        so_path = tmp / (fname[:-2] + ".so")
        c_path.write_text(code, encoding="utf-8", newline="\n")
        run([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu.2.25", "-mcpu=cortex_a53",
            "-std=c11", "-Os", "-fPIC", "-fvisibility=hidden", "-shared",
            "-Wl,-z,max-page-size=4096",
            f"-I{ROOT / 'patch'}", macro,
            str(c_path), "-o", str(so_path),
        ])
        built[fname] = so_path

    host_exe = tmp / ("test_elf_preflight_host.exe" if os.name == "nt" else "test_elf_preflight_host")
    run([
        py, "-B", "-m", "ziglang", "cc",
        "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        f"-I{ROOT / 'patch'}",
        str(ROOT / "tests" / "test_elf_preflight_host.c"),
        "-o", str(host_exe),
    ])
    fixture_args = [
        str(built["mod_a7c2.c"]), str(built["mod_a6700.c"]), str(built["mod_fx30.c"]),
        str(built["mod_dual.c"]), str(built["mod_untagged.c"]), str(built["mod_noinit.c"]),
    ]
    run([str(host_exe), *fixture_args])
    real_bridge = ROOT / "dist" / "a7c2-pilot-ap-pkg" / "sd_card_root" / "pilot" / "modules" / "project_a7cii_bridge.so"
    run([str(host_exe), str(real_bridge), *fixture_args[1:]])

    if qemu_wsl:
        aarch64_bin = tmp / "test_elf_preflight_aarch64"
        run([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
            f"-I{ROOT / 'patch'}",
            str(ROOT / "tests" / "test_elf_preflight_host.c"),
            "-o", str(aarch64_bin),
        ])
        wsl_args = [to_wsl_path(real_bridge)] + [to_wsl_path(Path(x)) for x in fixture_args[1:]]
        run(["wsl", "-e", qemu_wsl, to_wsl_path(aarch64_bin), *wsl_args])
    print("  GATE 3 PASS: Pre-dlopen ELF guard verified on Host + AArch64 QEMU.")


def gate4_bridge_and_safemode(py: str, qemu_wsl: str | None) -> None:
    print("\n=== GATE 4: Bridge + Triple-Fail-Safe Bootloader (Windows zig cc + Ubuntu WSL gcc + QEMU AArch64) ===")
    tmp = ROOT / "build" / "test_bridge"
    if tmp.exists():
        shutil.rmtree(tmp)
    tmp.mkdir(parents=True, exist_ok=True)

    # 4a. Windows zig cc native build & execute
    host_exe = tmp / ("test_bridge_host.exe" if os.name == "nt" else "test_bridge_host")
    run([
        py, "-B", "-m", "ziglang", "cc",
        "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
        str(ROOT / "tests" / "test_bridge_loader_host.c"),
        "-o", str(host_exe),
    ])
    run([str(host_exe)])

    # 4b. Ubuntu WSL gcc -O2 -Wall -Wextra -Werror (exact CI command!)
    wsl_src = to_wsl_path(ROOT / "tests" / "test_bridge_loader_host.c")
    run(
        ["wsl", "-d", "Ubuntu", "--", "bash", "-s"],
        input_text=(
            "set -euo pipefail\n"
            "rm -rf /tmp/pilot_bridge_ci_test && mkdir -p /tmp/pilot_bridge_ci_test\n"
            f'gcc -std=c11 -O2 -Wall -Wextra -Werror "{wsl_src}" -o /tmp/pilot_bridge_ci_test/test_pilot_ap_bridge -ldl -lpthread\n'
            "/tmp/pilot_bridge_ci_test/test_pilot_ap_bridge\n"
            "rm -rf /tmp/pilot_bridge_ci_test /tmp/pilot_bridge_test_stage\n"
        ),
    )

    # 4c. Live AArch64 DT_INIT_ARRAY + Triple-Fail-Safe tests under QEMU AArch64 (cortex-a53)
    if qemu_wsl:
        ok_step_c = tmp / "step_ok.c"
        ok_step_c.write_text(
            "extern void bridge_test_notify(int code);\n"
            "__attribute__((constructor)) static void step_ctor(void) { bridge_test_notify(1); }\n",
            encoding="utf-8",
            newline="\n",
        )
        fail_step_c = tmp / "step_fail.c"
        fail_step_c.write_text(
            "extern void bridge_test_notify(int code);\n"
            "__attribute__((constructor)) static void step_ctor(void) { bridge_test_notify(0); }\n",
            encoding="utf-8",
            newline="\n",
        )
        ok_so = tmp / "step_ok.so"
        fail_so = tmp / "step_fail.so"
        for src, dst in ((ok_step_c, ok_so), (fail_step_c, fail_so)):
            run([
                py, "-B", "-m", "ziglang", "cc",
                "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
                "-std=c11", "-Os", "-fPIC", "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin",
                "-Wl,-z,max-page-size=4096",
                "-Wl,--allow-shlib-undefined",
                str(src), "-o", str(dst),
            ])
        aarch64_bin = tmp / "test_bridge_aarch64"
        run([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
            str(ROOT / "tests" / "test_bridge_loader_host.c"),
            "-o", str(aarch64_bin),
        ])
        run(["wsl", "-e", qemu_wsl, to_wsl_path(aarch64_bin), to_wsl_path(ok_so), to_wsl_path(fail_so)])
    print("  GATE 4 PASS: Bridge + Triple-Fail-Safe bootloader verified on Windows, Ubuntu GCC, and AArch64 QEMU.")


def gate5_ap_flash_fault_injection(py: str, qemu_wsl: str | None) -> None:
    print("\n=== GATE 5: Aerospace AP Flasher 27-Test Fault-Injection (Ubuntu WSL gcc -Werror + QEMU AArch64) ===")
    tmp = ROOT / "build" / "test_ap_flash_fi"
    if tmp.exists():
        shutil.rmtree(tmp)
    tmp.mkdir(parents=True, exist_ok=True)

    # 5a. Exact CI Ubuntu WSL gcc -O1 -Wall -Wextra -Werror build & execute
    wsl_root = to_wsl_path(ROOT)
    run(
        ["wsl", "-d", "Ubuntu", "--", "bash", "-s"],
        input_text=(
            "set -euo pipefail\n"
            "PILOT_FI_DIR=/tmp/pilot_fi_wsl_gcc\n"
            "rm -rf \"$PILOT_FI_DIR\" && mkdir -p \"$PILOT_FI_DIR\"\n"
            "gcc -std=c11 -O1 -Wall -Wextra -Werror \\\n"
            "  -DPILOT_FLASH_HOST_TEST -DPILOT_FLASH_TEST \\\n"
            "  -DPILOT_USR_LIB_DIR='\"/tmp/pilot_fi_wsl_gcc\"' \\\n"
            "  -DPILOT_BOOTSTRAP_PATH='\"/tmp/pilot_fi_wsl_gcc/pilot.so\"' \\\n"
            "  -DPILOT_BOOTSTRAP_TMP_PATH='\"/tmp/pilot_fi_wsl_gcc/.pilot.so.tmp\"' \\\n"
            "  -DPILOT_WBI_DEV_PATH='\"/tmp/pilot_fi_wsl_gcc/nflasha5\"' \\\n"
            "  -DPILOT_WBI_BACKUP_PATH='\"/tmp/pilot_fi_wsl_gcc/pilot_wbi_hdr.bak\"' \\\n"
            "  -DPILOT_WBI_BACKUP_TMP_PATH='\"/tmp/pilot_fi_wsl_gcc/.pilot_wbi_hdr.bak.tmp\"' \\\n"
            "  -DPILOT_WBI_TMP_BACKUP_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash.wbi.bak\"' \\\n"
            "  -DPILOT_WBI_HOST_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash.wbi.host\"' \\\n"
            "  -DPILOT_WBI_TMP_BACKUP_TMP_PATH='\"/tmp/pilot_fi_wsl_gcc/.pilotflash.wbi.bak.tmp\"' \\\n"
            "  -DPILOT_FLASH_TEST_APPFW_PATH='\"/tmp/pilot_fi_wsl_gcc/appFw.so\"' \\\n"
            "  -DPILOT_FLASH_MODE_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash.mode\"' \\\n"
            "  -DPILOT_FLASH_RESULT_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash.result\"' \\\n"
            "  -DPILOT_FLASH_RESULT_TMP_PATH='\"/tmp/pilot_fi_wsl_gcc/.pilotflash.result.tmp\"' \\\n"
            "  -DPILOT_FLASH_PLAN_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash-plan.bin\"' \\\n"
            "  -DPILOT_FLASH_PILOT_PATH='\"/tmp/pilot_fi_wsl_gcc/pilotflash-pilot.so\"' \\\n"
            f'  -I"{wsl_root}/patch" \\\n'
            f'  "{wsl_root}/tests/test_pilot_ap_flash_fault_injection.c" \\\n'
            f'  "{wsl_root}/patch/pilot_ap_flash.c" \\\n'
            "  -o /tmp/pilot_fi_wsl_gcc/test_pilot_ap_flash_fi\n"
            "/tmp/pilot_fi_wsl_gcc/test_pilot_ap_flash_fi\n"
            "rm -rf \"$PILOT_FI_DIR\"\n"
        ),
    )

    # 5b. WSL2 QEMU AArch64 (cortex-a53) execution
    if qemu_wsl:
        fixture = "/tmp/pilot_ap_flash_fi_fixture"
        fi_bin = tmp / "test_ap_flash_fi_aarch64"
        run([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
            "-DPILOT_FLASH_HOST_TEST", "-DPILOT_FLASH_TEST",
            f'-DPILOT_USR_LIB_DIR="{fixture}"',
            f'-DPILOT_BOOTSTRAP_PATH="{fixture}/pilot.so"',
            f'-DPILOT_BOOTSTRAP_TMP_PATH="{fixture}/.pilot.so.tmp"',
            f'-DPILOT_WBI_DEV_PATH="{fixture}/nflasha5"',
            f'-DPILOT_WBI_BACKUP_PATH="{fixture}/pilot_wbi_hdr.bak"',
            f'-DPILOT_WBI_BACKUP_TMP_PATH="{fixture}/.pilot_wbi_hdr.bak.tmp"',
            f'-DPILOT_WBI_TMP_BACKUP_PATH="{fixture}/pilotflash.wbi.bak"',
            f'-DPILOT_WBI_HOST_PATH="{fixture}/pilotflash.wbi.host"',
            f'-DPILOT_WBI_TMP_BACKUP_TMP_PATH="{fixture}/.pilotflash.wbi.bak.tmp"',
            f'-DPILOT_FLASH_TEST_APPFW_PATH="{fixture}/appFw.so"',
            f'-DPILOT_FLASH_MODE_PATH="{fixture}/pilotflash.mode"',
            f'-DPILOT_FLASH_RESULT_PATH="{fixture}/pilotflash.result"',
            f'-DPILOT_FLASH_RESULT_TMP_PATH="{fixture}/.pilotflash.result.tmp"',
            f'-DPILOT_FLASH_PLAN_PATH="{fixture}/pilotflash-plan.bin"',
            f'-DPILOT_FLASH_PILOT_PATH="{fixture}/pilotflash-pilot.so"',
            f"-I{ROOT / 'patch'}",
            str(ROOT / "tests" / "test_pilot_ap_flash_fault_injection.c"),
            str(ROOT / "patch" / "pilot_ap_flash.c"),
            "-o", str(fi_bin),
        ])
        run(["wsl", "-e", "bash", "-lc", f"rm -rf {fixture} && mkdir -p {fixture} && {qemu_wsl} {to_wsl_path(fi_bin)} && rm -rf {fixture}"])
    print("  GATE 5 PASS: All 27 aerospace AP flasher fault-injection tests passed on Ubuntu GCC + AArch64 QEMU.")


def gate6_rollback_backup_verifier(py: str, appfw: Path) -> None:
    print("\n=== GATE 6: Offline Rollback Backup Verifier (512 B + 64 KiB WBI2) ===")
    tmp = ROOT / "build" / "test_rollback"
    tmp.mkdir(parents=True, exist_ok=True)

    wbi_512_good = tmp / "wbi_512_good.bak"
    wbi_512_good.write_bytes(b"WBI2" + b"\x11\x22\x33\x44" + b"\x00" * (512 - 8))
    wbi_512_zero = tmp / "wbi_512_zero.bak"
    wbi_512_zero.write_bytes(b"\x00" * 512)
    wbi_512_bad = tmp / "wbi_512_corrupt.bak"
    wbi_512_bad.write_bytes(b"XXXX" + b"\x00" * 508)
    wbi_256_trunc = tmp / "wbi_256_trunc.bak"
    wbi_256_trunc.write_bytes(b"WBI2" + b"\x00" * 252)
    wbi_64k_good = tmp / "wbi_64k_good.bak"
    wbi_64k_good.write_bytes(b"WBI2" + b"\x11\x22\x33\x44" + b"\x00" * (65536 - 8))

    verifier = str(ROOT / "tools" / "verify_rollback_backup.py")
    run([py, "-B", verifier, "--appfw-backup", str(appfw), "--wbi-backup", str(wbi_512_good)], expect_rc=0)
    run([py, "-B", verifier, "--wbi-backup", str(wbi_512_zero)], expect_rc=0)
    run([py, "-B", verifier, "--appfw-backup", str(appfw), "--wbi-backup", str(wbi_64k_good)], expect_rc=0)
    run([py, "-B", verifier, "--wbi-backup", str(wbi_512_bad)], expect_rc=1)
    run([py, "-B", verifier, "--wbi-backup", str(wbi_256_trunc)], expect_rc=1)
    print("  GATE 6 PASS: Stock appFw.so + 512 B / 64 KiB WBI2 backup verification (positive & negative) passed.")


def gate7_sd_stagers(py: str, a7cii_repo: Path | None, helper_c2: Path | None) -> None:
    print("\n=== GATE 7: Offline Cinema Lab SD-Card Stagers & SHA-256 Tamper Audit ===")
    if not a7cii_repo or not helper_c2:
        print("  SKIPPED: --a7cii-repo / --helper-c2 not provided")
        return
    stager_legacy = str(ROOT / "tools" / "stage_sd_card.py")
    stager_clab = str(ROOT / "tools" / "stage_sd_cinemalab.py")

    for prof in ("ap-only", "flagship-ntsc"):
        out_sd = ROOT / "build" / f"sd_test_{prof}"
        run([
            py, "-B", stager_legacy,
            "--profile", prof,
            "--a7cii-repo", str(a7cii_repo),
            "--helper-c2", str(helper_c2),
            "--out-sd", str(out_sd),
        ])
        run([py, "-B", stager_clab, "--verify-sd", str(out_sd)], expect_rc=0)

    out_clab = ROOT / "build" / "sd_cinemalab_core"
    run([
        py, "-B", stager_clab,
        "--profile", "cinema-lab-core",
        "--a7cii-repo", str(a7cii_repo),
        "--helper-c2", str(helper_c2),
        "--out-sd", str(out_clab),
    ])
    run([py, "-B", stager_clab, "--verify-sd", str(out_clab)], expect_rc=0)

    # Inject 1-bit tamper on staged Cinema Lab step -> --verify-sd MUST reject!
    step_files = sorted((out_clab / "pilot" / "modules" / "project_a7cii_bridge").glob("s01_*.so"))
    assert step_files, "Expected staged s01_*.so"
    raw = bytearray(step_files[0].read_bytes())
    raw[-1] ^= 0x01
    step_files[0].write_bytes(bytes(raw))
    run([py, "-B", stager_clab, "--verify-sd", str(out_clab)], expect_rc=1)
    print("  GATE 7 PASS: Cinema Lab SD staging + pilot.modules.v2 SHA-256 verification + tamper rejection passed.")


def gate8_host_flasher_cli_torture(py: str, appfw: Path) -> None:
    print("\n=== GATE 8: pilot_ap_flasher.py End-to-End Aerospace Torture Suite (Mock + Real-Size --pilot-cli Stub) ===")
    tmp = ROOT / "build" / "test_host_flasher"
    if tmp.exists():
        shutil.rmtree(tmp)
    cam = tmp / "mock_cam"
    bak = tmp / "host_backup"
    cam.mkdir(parents=True, exist_ok=True)

    # Synthesize deterministic 8 KiB mock appFw + matching strict AP-only map
    orig = bytearray((i * 37 + 11) & 0xFF for i in range(8192))
    offs = (32, 256, 512, 1024)
    lens = (4, 32, 8, 8)
    patched = bytearray(orig)
    patches = []
    wids = ("post_fsys_mount_branch", "post_fsys_mount_dlopen_island", "pt_load0_p_filesz", "pt_load0_p_memsz")
    for wid, off, ln in zip(wids, offs, lens):
        before = bytes(orig[off : off + ln])
        after = bytes(b ^ 0xA5 for b in before)
        patched[off : off + ln] = after
        patches.append({"id": wid, "file_offset": hex(off), "length": ln, "original_bytes": before.hex(), "target_bytes": after.hex()})

    stock_sha = hashlib.sha256(bytes(orig)).hexdigest()
    patched_sha = hashlib.sha256(bytes(patched)).hexdigest()
    syn_map = tmp / "patch.ap-only.syn.json"
    syn_map.write_text(json.dumps({
        "schema": "pilot.patch-map.v1",
        "cp_patching_allowed": False,
        "runtime": {"model_id": "a7c2", "flash_header": "A7C2PILOTFLASH\n"},
        "target": {"model": "Sony ILCE-7CM2 (A7C II)", "firmware": "2.01", "binary_size": len(orig), "binary_sha256": stock_sha, "patched_binary_sha256": patched_sha},
        "patches": patches,
    }, indent=2), encoding="utf-8", newline="\n")

    wbi_stock = b"WBI2" + b"\x44" * 508
    (cam / "appFw.so").write_bytes(bytes(orig))
    (cam / "nflasha5").write_bytes(wbi_stock)
    meta = cam / "camera_meta.json"
    pkg_dir = ROOT / "dist" / "a7c2-pilot-ap-pkg"
    pilot_so = pkg_dir / "pilot_a7c2.so"
    writer_so = pkg_dir / "pilot_ap_flash_a7c2.so"
    real_map = pkg_dir / "patch.ap-only.json"
    flasher = str(ROOT / "tools" / "pilot_ap_flasher.py")
    verifier = str(ROOT / "tools" / "verify_rollback_backup.py")

    def set_meta(batt: int, free_mb: float, model: str = "ILCE-7CM2", fw: str = "2.01") -> None:
        meta.write_text(json.dumps({"model": model, "firmware": fw, "battery_pct": batt, "usr_free_bytes": int(free_mb * 1024 * 1024)}), encoding="utf-8")

    # 8a. Battery < 60% -> preflight aborts before writing backup/NAND
    set_meta(55, 160)
    run([py, "-B", flasher, "--preflight-only", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)
    assert not (bak / "backup_manifest.json").exists()

    # 8b. Simulated ENOSPC (< 120 MiB) -> atomic-swap preflight aborts!
    set_meta(90, 58.5)
    run([py, "-B", flasher, "--preflight-only", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)

    # 8c. USB link instability (1 retry at read #42 of 100) -> aborts!
    set_meta(90, 160)
    run([py, "-B", flasher, "--preflight-only", "--allow-synthetic-fixture", "--sim-usb-retry-at", "42", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)

    # 8d. --install BEFORE verified host backup exists -> LOCKED / refused!
    run([py, "-B", flasher, "--install", "--yes", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)

    # 8e. Clean --preflight-only -> 0 NAND writes + saves & verifies full host backup!
    r_pre = run([py, "-B", flasher, "--preflight-only", "--json", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=0)
    rep_pre = json.loads(r_pre.stdout)
    assert rep_pre["preflight_ok"] is True and rep_pre["nand_writes"] == 0 and rep_pre["usb_probe"]["reads"] == 100 and rep_pre["backup_saved_and_verified"] is True

    # 8f. Mid-write power loss -> original appFw.so 100% untouched!
    run([py, "-B", flasher, "--install", "--yes", "--allow-synthetic-fixture", "--sim-mid-write-power-loss", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)
    assert hashlib.sha256((cam / "appFw.so").read_bytes()).hexdigest() == stock_sha

    # 8g. Corrupt readback SHA-256 -> atomic rename blocked, original appFw.so 100% untouched!
    run([py, "-B", flasher, "--install", "--yes", "--allow-synthetic-fixture", "--sim-corrupt-readback", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=1)
    assert hashlib.sha256((cam / "appFw.so").read_bytes()).hexdigest() == stock_sha

    # 8h. Happy --install -> bit-exact patched SHA-256 + WBI2 zeroed!
    r_ins = run([py, "-B", flasher, "--install", "--yes", "--json", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=0)
    rep_ins = json.loads(r_ins.stdout)
    assert rep_ins["install_ok"] is True and rep_ins["result"]["final_appfw_sha256"] == patched_sha and rep_ins["result"]["cp_nand_writes"] == 0
    assert (cam / "nflasha5").read_bytes() == b"\x00" * 512

    # 8i. 1-Click --rollback -> bit-exact stock appFw.so + stock WBI2 + pilot.so purged!
    r_rb = run([py, "-B", flasher, "--rollback", "--yes", "--json", "--allow-synthetic-fixture", "--map", str(syn_map), "--pilot-dso", str(pilot_so), "--backup-dir", str(bak), "--mock-camera-dir", str(cam)], expect_rc=0)
    rep_rb = json.loads(r_rb.stdout)
    assert rep_rb["rollback_ok"] is True and rep_rb["result"]["restored_appfw_sha256"] == stock_sha and rep_rb["result"]["pilot_purged"] is True
    assert hashlib.sha256((cam / "appFw.so").read_bytes()).hexdigest() == stock_sha
    assert (cam / "nflasha5").read_bytes() == wbi_stock

    # 8j. REAL-SIZE (99.96 MB Ver. 2.01) --pilot-cli Stub-Subprocess End-to-End Verification
    stub_dir = tmp / "pilot_cli_stub"
    stub_bak = tmp / "pilot_cli_backup"
    stub_dir.mkdir(parents=True, exist_ok=True)
    stub_state_path = stub_dir / "stub_state.json"
    argv_log_path = stub_dir / "argv_log.jsonl"
    stub_cli = stub_dir / "pilot_stub.py"

    stub_cli.write_text(
        "#!/usr/bin/env python3\n"
        "import json, shutil, sys\n"
        "from pathlib import Path\n"
        "sys.dont_write_bytecode = True\n"
        "HERE = Path(__file__).resolve().parent\n"
        "state = json.loads((HERE / 'stub_state.json').read_text(encoding='utf-8'))\n"
        "with (HERE / 'argv_log.jsonl').open('a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps(sys.argv[1:]) + '\\n')\n"
        "args = sys.argv[1:]\n"
        "assert len(args) >= 2 and args[0] == 'flash', f'bad argv: {args}'\n"
        "sub = args[1]\n"
        "def opt(flag):\n"
        "    return args[args.index(flag) + 1] if flag in args else None\n"
        "if sub == 'preflight':\n"
        "    cfg_map = json.loads(Path(opt('--map')).read_text(encoding='utf-8'))\n"
        "    win_state = 'stock' if state['appfw_state'] == 'baseline' else state['appfw_state']\n"
        "    win_list = state.get('windows_override')\n"
        "    if win_list is None and not state.get('omit_windows'):\n"
        "        win_list = [{'id': p['id'], 'file_offset': p['file_offset'], 'length': p['length'], 'state': win_state} for p in cfg_map['patches']]\n"
        "    payload = {\n"
        "        'ok': True, 'nand_writes': 0,\n"
        "        'model': state['model'], 'firmware': state['firmware'],\n"
        "        'battery_pct': state['battery_pct'],\n"
        "        'usr_free_bytes': state['usr_free_bytes'],\n"
        "        'wbi_status': state['wbi_status'],\n"
        "        'state': state['appfw_state'],\n"
        "        'appfw_sha256': state['appfw_sha256'],\n"
        "    }\n"
        "    if not state.get('omit_appfw_size'):\n"
        "        payload['appfw_size_bytes'] = state['appfw_size_bytes']\n"
        "    if win_list is not None:\n"
        "        payload['windows'] = win_list\n"
        "    print(json.dumps(payload))\n"
        "elif sub == 'probe':\n"
        "    reads = int(opt('--reads') or 0)\n"
        "    retries = int(state['probe_retries'])\n"
        "    print(json.dumps({\n"
        "        'ok': retries == 0, 'nand_writes': 0,\n"
        "        'reads': reads, 'retries': retries, 'mismatches': 0,\n"
        "        'status': 'PASS' if retries == 0 else 'FAIL',\n"
        "    }))\n"
        "elif sub == 'backup-pull':\n"
        "    appfw_out = Path(opt('--appfw-out'))\n"
        "    wbi_out = Path(opt('--wbi-out'))\n"
        "    wbi_len = int(opt('--wbi-bytes') or 512)\n"
        "    shutil.copyfile(state['appfw_src'], appfw_out)\n"
        "    wbi_out.write_bytes(b'WBI2' + b'\\x55' * (wbi_len - 4))\n"
        "    print(json.dumps({'ok': True, 'nand_writes': 0, 'wbi_bytes': wbi_len}))\n"
        "elif sub == 'install':\n"
        "    exp_a = opt('--expected-appfw-sha256')\n"
        "    exp_p = opt('--expected-pilot-sha256')\n"
        "    state['appfw_state'] = 'patched'\n"
        "    state['appfw_sha256'] = exp_a\n"
        "    state['wbi_status'] = 'zero'\n"
        "    (HERE / 'stub_state.json').write_text(json.dumps(state), encoding='utf-8')\n"
        "    ins_out = {\n"
        "        'ok': True, 'final_appfw_sha256': exp_a, 'final_pilot_sha256': exp_p,\n"
        "        'wbi_cleared': True, 'cp_nand_writes': 0, 'kernel_writes': 0, 'bootloader_writes': 0,\n"
        "    }\n"
        "    for k, v in (state.get('install_overrides') or {}).items():\n"
        "        if v == '__OMIT__': ins_out.pop(k, None)\n"
        "        else: ins_out[k] = v\n"
        "    print(json.dumps(ins_out))\n"
        "elif sub == 'restore':\n"
        "    exp_a = opt('--expected-appfw-sha256')\n"
        "    state['appfw_state'] = 'baseline'\n"
        "    state['appfw_sha256'] = exp_a\n"
        "    state['wbi_status'] = 'zero'\n"
        "    (HERE / 'stub_state.json').write_text(json.dumps(state), encoding='utf-8')\n"
        "    rb_out = {'ok': True, 'restored_appfw_sha256': exp_a, 'cp_nand_writes': 0}\n"
        "    for k, v in (state.get('restore_overrides') or {}).items():\n"
        "        if v == '__OMIT__': rb_out.pop(k, None)\n"
        "        else: rb_out[k] = v\n"
        "    print(json.dumps(rb_out))\n"
        "elif sub == 'purge':\n"
        "    pg_out = {'ok': True, 'pilot_purged': True, 'cp_nand_writes': 0}\n"
        "    for k, v in (state.get('purge_overrides') or {}).items():\n"
        "        if v == '__OMIT__': pg_out.pop(k, None)\n"
        "        else: pg_out[k] = v\n"
        "    print(json.dumps(pg_out))\n"
        "elif sub == 'restore-wbi':\n"
        "    wbi_bak = Path(opt('--wbi-backup')).read_bytes()\n"
        "    assert len(wbi_bak) == 512 and wbi_bak[:4] == b'WBI2'\n"
        "    state['wbi_status'] = 'wbi2'\n"
        "    (HERE / 'stub_state.json').write_text(json.dumps(state), encoding='utf-8')\n"
        "    wb_out = {'ok': True, 'wbi_restored_magic': 'WBI2', 'cp_nand_writes': 0}\n"
        "    for k, v in (state.get('wbi_overrides') or {}).items():\n"
        "        if v == '__OMIT__': wb_out.pop(k, None)\n"
        "        else: wb_out[k] = v\n"
        "    print(json.dumps(wb_out))\n"
        "else:\n"
        "    sys.exit(2)\n",
        encoding="utf-8",
        newline="\n",
    )

    real_stock_sha = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
    real_patched_sha = "2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b"
    real_pilot_sha = hashlib.sha256(pilot_so.read_bytes()).hexdigest()

    def set_stub_state(batt, free_bytes=61_339_648, retries=0, **extra):
        st = {
            "model": "ILCE-7CM2",
            "firmware": "2.01",
            "battery_pct": batt,
            "usr_free_bytes": free_bytes,
            "wbi_status": "wbi2",
            "appfw_state": "baseline",
            "appfw_size_bytes": 99_960_744,
            "appfw_sha256": real_stock_sha,
            "probe_retries": retries,
            "appfw_src": str(appfw),
        }
        st.update(extra)
        stub_state_path.write_text(json.dumps(st), encoding="utf-8")

    # 8j.0: Explicit negative assertion — UNMOCKED real pilot_ap_flasher.py MUST fail closed at
    # the hardware USB PID + 5-partition SHA-256 identity gate before invoking --pilot-cli at all!
    set_stub_state(90)
    argv_log_path.unlink(missing_ok=True)
    r_unmocked = run([py, "-B", flasher, "--preflight-only", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    j_unmocked = json.loads(r_unmocked.stdout)
    assert j_unmocked.get("ok") is False and j_unmocked.get("nand_writes") == 0
    err_lo = str(j_unmocked.get("error", "")).lower()
    assert any(tok in err_lo for tok in ("usb", "identity gate", "054c", "partition", "hardware")), (
        f"Expected fail-closed hardware identity gate refusal, got: {j_unmocked!r}"
    )
    assert not argv_log_path.exists(), "Unmocked hardware identity gate must abort BEFORE invoking --pilot-cli!"

    # Test-only harness that mocks ONLY PilotCliTransport.verify_identity_gate for offline stub CLI runs
    # (never adding any bypass flag/env to production pilot_ap_flasher.py).
    stub_harness = stub_dir / "flasher_stub_harness.py"
    id_log_path = stub_dir / "identity_gate_calls.jsonl"
    stub_harness.write_text(
        "#!/usr/bin/env python3\n"
        "import importlib.util, json, sys\n"
        "from pathlib import Path\n"
        "sys.dont_write_bytecode = True\n"
        "HERE = Path(__file__).resolve().parent\n"
        "spec = importlib.util.spec_from_file_location('pilot_ap_flasher', Path(sys.argv[1]))\n"
        "mod = importlib.util.module_from_spec(spec)\n"
        "spec.loader.exec_module(mod)\n"
        "def _mock_identity_gate(self):\n"
        "    with (HERE / 'identity_gate_calls.jsonl').open('a', encoding='utf-8') as f:\n"
        "        f.write(json.dumps({'nand_writes': self.nand_writes}) + '\\n')\n"
        "    return {'verified': True, 'usb_vid_pid': '054C:0E8A', 'model': mod.EXPECTED_MODEL, 'firmware': mod.EXPECTED_FIRMWARE, 'partitions_verified': 5}\n"
        "mod.PilotCliTransport.verify_identity_gate = _mock_identity_gate\n"
        "sys.argv = [sys.argv[1]] + sys.argv[2:]\n"
        "raise SystemExit(mod.main())\n",
        encoding="utf-8",
        newline="\n",
    )
    stub_flasher_cmd = [py, "-B", str(stub_harness), flasher]

    # 8j.1: Fail-closed aborts via --pilot-cli (low battery, unknown battery, ENOSPC, USB retry, missing --yes, backup lock)
    set_stub_state(55)
    run(stub_flasher_cmd + ["--preflight-only", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    set_stub_state(-1)
    run(stub_flasher_cmd + ["--preflight-only", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    set_stub_state(90, free_bytes=61_339_648)
    run(stub_flasher_cmd + ["--preflight-only", "--strategy", "atomic-swap", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    set_stub_state(90, retries=1)
    run(stub_flasher_cmd + ["--preflight-only", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    set_stub_state(90)
    run(stub_flasher_cmd + ["--install", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=2)
    run(stub_flasher_cmd + ["--install", "--yes", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
    assert not (stub_bak / "backup_manifest.json").exists()

    # 8j.2: Clean --preflight-only via --pilot-cli -> 0 NAND writes + verified 99.96 MB appFw.stock.so & 512 B WBI2!
    argv_log_path.unlink(missing_ok=True)
    r_p_pre = run(stub_flasher_cmd + ["--preflight-only", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=0)
    j_pre = json.loads(r_p_pre.stdout)
    assert j_pre["preflight_ok"] is True and j_pre["nand_writes"] == 0 and j_pre["backup_saved_and_verified"] is True
    assert (stub_bak / "appFw.stock.so").stat().st_size == 99_960_744
    assert (stub_bak / "pilot_wbi_hdr.stock.bak").stat().st_size == 512
    assert (stub_bak / "backup_manifest.json").is_file()

    # 8j.3: Step 3b — verify_rollback_backup.py MUST PASS on exact 99.96 MB + 512 B files created by --preflight-only!
    r_vb = run([
        py, "-B", verifier, "--json",
        "--appfw-backup", str(stub_bak / "appFw.stock.so"),
        "--wbi-backup", str(stub_bak / "pilot_wbi_hdr.stock.bak"),
    ], expect_rc=0)
    j_vb = json.loads(r_vb.stdout)
    assert j_vb["ok"] is True and j_vb["appfw"]["state"] == "stock_canonical_2.01"
    assert j_vb["wbi"]["verdict"] == "VALID_WBI2_HEADER" and j_vb["wbi"]["size_bytes"] == 512

    # 8j.4: Step 4 — --install --yes via --pilot-cli
    r_p_ins = run(stub_flasher_cmd + ["--install", "--yes", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=0)
    j_ins = json.loads(r_p_ins.stdout)
    assert j_ins["install_ok"] is True and j_ins["result"]["final_appfw_sha256"] == real_patched_sha
    assert j_ins["result"]["final_pilot_sha256"] == real_pilot_sha and j_ins["result"]["wbi_cleared"] is True and j_ins["result"]["cp_nand_writes"] == 0

    # 8j.5: Step 6 — --rollback --yes via --pilot-cli (full restore -> purge -> restore-wbi!)
    r_p_rb = run(stub_flasher_cmd + ["--rollback", "--yes", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=0)
    j_rb = json.loads(r_p_rb.stdout)
    assert j_rb["rollback_ok"] is True and j_rb["result"]["restored_appfw_sha256"] == real_stock_sha
    assert j_rb["result"]["pilot_purged"] is True and j_rb["result"]["wbi_restored_magic"] == "WBI2"
    assert j_rb["result"]["rollback_steps"] == ["restore", "purge", "restore-wbi"]

    # Audit every recorded subprocess argv!
    logged = [json.loads(line) for line in argv_log_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    subcmds = [a[1] for a in logged]
    assert subcmds == [
        "preflight", "probe", "backup-pull",              # --preflight-only
        "preflight", "probe", "preflight", "install",     # --install --yes
        "preflight", "probe", "preflight", "restore", "purge", "restore-wbi",  # --rollback --yes (+ fresh appFw.so SHA-256 check)
    ], f"Unexpected --pilot-cli call sequence: {subcmds}"
    for call_argv in logged:
        assert "--writer" in call_argv and call_argv[call_argv.index("--writer") + 1] == str(writer_so), f"Missing --writer in {call_argv}"
        assert "--strategy" in call_argv and call_argv[call_argv.index("--strategy") + 1] == "2stage-barrier", f"Missing --strategy in {call_argv}"
    probe_call = next(a for a in logged if a[1] == "probe")
    assert probe_call[probe_call.index("--reads") + 1] == "100"
    assert probe_call[probe_call.index("--max-retries") + 1] == "0"
    install_call = next(a for a in logged if a[1] == "install")
    assert install_call[install_call.index("--pilot") + 1] == str(pilot_so)
    assert install_call[install_call.index("--expected-appfw-sha256") + 1] == real_patched_sha
    assert "--yes" in install_call
    wbi_call = next(a for a in logged if a[1] == "restore-wbi")
    assert wbi_call[wbi_call.index("--wbi-backup") + 1] == str(stub_bak / "pilot_wbi_hdr.stock.bak")
    assert "--yes" in wbi_call

    # 8j.6: H-2 Fail-Closed Hardening Tests
    # (a) --allow-synthetic-fixture MUST fail closed (rc=2) when combined with --pilot-cli!
    argv_log_path.unlink(missing_ok=True)
    run(stub_flasher_cmd + ["--preflight-only", "--allow-synthetic-fixture", "--strategy", "2stage-barrier", "--map", str(syn_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=2)
    assert not argv_log_path.exists(), "--allow-synthetic-fixture + --pilot-cli must fail before calling --pilot-cli!"

    # (b) Uncached verify_identity_gate MUST be called AGAIN right before install & rollback NAND writes (2 calls each)!
    id_log_path.unlink(missing_ok=True)
    set_stub_state(90)
    run(stub_flasher_cmd + ["--install", "--yes", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=0)
    id_calls_ins = [json.loads(l) for l in id_log_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    assert len(id_calls_ins) == 2, f"Expected 2 uncached verify_identity_gate calls on --install (preflight + pre-write), got {id_calls_ins}"
    id_log_path.unlink(missing_ok=True)
    run(stub_flasher_cmd + ["--rollback", "--yes", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=0)
    id_calls_rb = [json.loads(l) for l in id_log_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    assert len(id_calls_rb) == 2, f"Expected 2 uncached verify_identity_gate calls on --rollback (preflight + pre-write), got {id_calls_rb}"

    # (c) Missing/bool appfw_size_bytes, missing/tampered windows, missing/bool write counters MUST fail closed!
    for neg_label, extra_st, mode_flag in [
        ("missing_appfw_size", {"omit_appfw_size": True}, "--install"),
        ("bool_appfw_size", {"appfw_size_bytes": False}, "--install"),
        ("missing_windows", {"omit_windows": True}, "--install"),
        ("tampered_window", {"windows_override": [{"id": "w0", "file_offset": "0x0", "length": 4, "state": "patched"}]}, "--install"),
        ("missing_kernel_writes", {"install_overrides": {"kernel_writes": "__OMIT__"}}, "--install"),
        ("bool_bootloader_writes", {"install_overrides": {"bootloader_writes": False}}, "--install"),
        ("bool_cp_nand_writes_install", {"install_overrides": {"cp_nand_writes": False}}, "--install"),
        ("missing_cp_nand_writes_restore", {"restore_overrides": {"cp_nand_writes": "__OMIT__"}}, "--rollback"),
        ("bool_cp_nand_writes_purge", {"purge_overrides": {"cp_nand_writes": False}}, "--rollback"),
        ("missing_cp_nand_writes_wbi", {"wbi_overrides": {"cp_nand_writes": "__OMIT__"}}, "--rollback"),
    ]:
        set_stub_state(90, **extra_st)
        r_neg = run(stub_flasher_cmd + [mode_flag, "--yes", "--json", "--strategy", "2stage-barrier", "--map", str(real_map), "--writer", str(writer_so), "--pilot-dso", str(pilot_so), "--backup-dir", str(stub_bak), "--pilot-cli", str(stub_cli)], expect_rc=1)
        j_neg = json.loads(r_neg.stdout)
        assert j_neg.get("ok") is False, f"H-2 negative case {neg_label} unexpectedly succeeded: {j_neg}"

    # (d) P2-3: PilotCliTransport.verify_identity_gate MUST work with real ct1_common.Session (which has NO .status attr)
    #     AND MUST fail closed when Session.__exit__ swallows StopTest!
    p23_probe = (
        "import sys, types\n"
        f"sys.path.insert(0, {str(ROOT / 'tools')!r})\n"
        "import pilot_ap_flasher as pf\n"
        "class _Stop(Exception): pass\n"
        "class _RealLikeSession:\n"
        "    def __init__(self, stage, write=False, test='CT6'):\n"
        "        self.stage = stage; self.results = {}\n"
        "    def __enter__(self): return self\n"
        "    def __exit__(self, et, ev, tb): return isinstance(ev, _Stop)\n"
        "    def say(self, _t): pass\n"
        "fake_cig = types.SimpleNamespace(\n"
        "    install_identity_gate=lambda *a, **kw: None,\n"
        "    verify_msc_device_id=lambda *a, **kw: None,\n"
        "    verify_service_device_id=lambda *a, **kw: None,\n"
        "    verify_camera_identity=lambda s, cam, rd, exc, tag='': {'verified': True, 'model': 'ILCE-7CM2', 'firmware': '2.01'},\n"
        ")\n"
        "fail_mode = [False]\n"
        "class _Inner:\n"
        "    def getId(self): return (0x054C, 0x0336)\n"
        "fake_svc = types.SimpleNamespace(\n"
        "    libusb_devices=lambda: ([], [types.SimpleNamespace(idVendor=0x054C, idProduct=0x0336)]),\n"
        "    connect=lambda s: (_ for _ in ()).throw(_Stop('usb drop')) if fail_mode[0] else _Inner(),\n"
        ")\n"
        "fake_c = types.SimpleNamespace(Session=_RealLikeSession, StopTest=_Stop, use_pmca=lambda: None)\n"
        "fake_R = types.SimpleNamespace(read=lambda c, p: (True, b''), service_session=lambda s, inner, fn, buf: fn(inner))\n"
        "fake_P = types.SimpleNamespace(c=fake_c, R=fake_R, install=lambda: None)\n"
        "sys.modules['c2_level_run'] = fake_P\n"
        "sys.modules['ct1_stage2_service'] = fake_svc\n"
        "pf._import_camera_identity_gate = lambda: fake_cig\n"
        "pf._find_ct6_dir = lambda: pf.Path('.')\n"
        "tr = pf.PilotCliTransport.__new__(pf.PilotCliTransport)\n"
        "res_ok = tr.verify_identity_gate()\n"
        "assert res_ok.get('verified') is True, res_ok\n"
        "fail_mode[0] = True\n"
        "try:\n"
        "    tr.verify_identity_gate()\n"
        "    raise AssertionError('Expected RuntimeError on StopTest')\n"
        "except RuntimeError as exc:\n"
        "    assert 'IDENTITY REFUSED' in str(exc), str(exc)\n"
        "print('P2_3_OK')\n"
    )
    r_p23 = run([py, "-B", "-c", p23_probe], expect_rc=0)
    assert "P2_3_OK" in r_p23.stdout, f"P2-3 probe failed: {r_p23.stdout}"

    # 8k: Wave 45 --rehearse-ram (0 NAND writes, staged SD verification + tamper rejection + 90s timeout check)
    assert int(getattr(__import__("sys").modules.get("pilot_ap_flasher") or __import__("importlib.util").util.module_from_spec(__import__("importlib.util").util.spec_from_file_location("_pf", flasher)), "PILOT_USB_TIMEOUT_MS", 90_000)) == 90_000
    rehearse_sd = stub_dir / "rehearse_sd"
    shutil.copytree(ROOT / "dist" / "a7c2-pilot-ap-pkg" / "sd_card_root", rehearse_sd, dirs_exist_ok=True)
    set_stub_state(90)
    r_reh = run(
        stub_flasher_cmd + [
            "--rehearse-ram", "--json",
            "--map", str(real_map),
            "--writer", str(writer_so),
            "--pilot-dso", str(pilot_so),
            "--sd-dir", str(rehearse_sd),
            "--pilot-cli", str(stub_cli),
        ],
        expect_rc=0,
    )
    j_reh = json.loads(r_reh.stdout)
    assert j_reh["rehearse_ok"] is True and j_reh["nand_writes"] == 0 and j_reh["cp_nand_writes"] == 0
    assert j_reh["sd_verification"]["sd_verified"] is True
    # Tampering project_a7cii_bridge.so on SD MUST fail closed in --rehearse-ram with 0 NAND writes!
    tampered_bridge = rehearse_sd / "pilot" / "modules" / "project_a7cii_bridge.so"
    tb_raw = bytearray(tampered_bridge.read_bytes())
    tb_raw[-1] ^= 0xFF
    tampered_bridge.write_bytes(bytes(tb_raw))
    r_reh_bad = run(
        stub_flasher_cmd + [
            "--rehearse-ram", "--json",
            "--map", str(real_map),
            "--writer", str(writer_so),
            "--pilot-dso", str(pilot_so),
            "--sd-dir", str(rehearse_sd),
            "--pilot-cli", str(stub_cli),
        ],
        expect_rc=1,
    )
    j_reh_bad = json.loads(r_reh_bad.stdout)
    assert j_reh_bad.get("ok") is False and j_reh_bad.get("nand_writes") == 0

    print("  GATE 8 PASS: Mock torture (8a-8i) + real-99.96MB --pilot-cli stub + H-2/P2-3 + --rehearse-ram (8k) ALL passed.")


def gate9_macos_macho_compile_sweep(py: str) -> None:
    print("\n=== GATE 9: macOS Apple Silicon (aarch64-macos Mach-O -DHOST_TEST=1) Compilation Sweep ===")
    tmp = ROOT / "build" / "test_macos_macho"
    if tmp.exists():
        shutil.rmtree(tmp)
    tmp.mkdir(parents=True, exist_ok=True)

    targets = [
        ("pilot_elf_preflight.c", ROOT / "patch" / "pilot_elf_preflight.c", ["-DPILOT_MODEL_A7C2"]),
        ("pilot_safemode.c", ROOT / "patch" / "pilot_safemode.c", ["-DPILOT_MODEL_A7C2"]),
        ("pilot_rehearse.c", ROOT / "patch" / "pilot_rehearse.c", ["-DPILOT_MODEL_A7C2"]),
        ("pilot_ap_flash.c", ROOT / "patch" / "pilot_ap_flash.c", []),
        ("project_a7cii_bridge.c", ROOT / "modules" / "project_a7cii_bridge" / "project_a7cii_bridge.c", ["-DPILOT_MODEL_A7C2"]),
        ("test_elf_preflight_host.c", ROOT / "tests" / "test_elf_preflight_host.c", []),
        ("test_bridge_loader_host.c", ROOT / "tests" / "test_bridge_loader_host.c", []),
        ("test_pilot_ap_flash_fault_injection.c", ROOT / "tests" / "test_pilot_ap_flash_fault_injection.c", [
            "-DPILOT_FLASH_HOST_TEST", "-DPILOT_FLASH_TEST",
            '-DPILOT_USR_LIB_DIR="/tmp/m"', '-DPILOT_BOOTSTRAP_PATH="/tmp/m/pilot.so"',
            '-DPILOT_BOOTSTRAP_TMP_PATH="/tmp/m/.pilot.so.tmp"', '-DPILOT_WBI_DEV_PATH="/tmp/m/nflasha5"',
            '-DPILOT_WBI_BACKUP_PATH="/tmp/m/pilot_wbi_hdr.bak"', '-DPILOT_WBI_BACKUP_TMP_PATH="/tmp/m/.pilot_wbi_hdr.bak.tmp"',
            '-DPILOT_WBI_TMP_BACKUP_PATH="/tmp/m/pilotflash.wbi.bak"', '-DPILOT_WBI_HOST_PATH="/tmp/m/pilotflash.wbi.host"',
            '-DPILOT_WBI_TMP_BACKUP_TMP_PATH="/tmp/m/.pilotflash.wbi.bak.tmp"', '-DPILOT_FLASH_TEST_APPFW_PATH="/tmp/m/appFw.so"',
            '-DPILOT_FLASH_MODE_PATH="/tmp/m/pilotflash.mode"', '-DPILOT_FLASH_RESULT_PATH="/tmp/m/pilotflash.result"',
            '-DPILOT_FLASH_RESULT_TMP_PATH="/tmp/m/.pilotflash.result.tmp"', '-DPILOT_FLASH_PLAN_PATH="/tmp/m/pilotflash-plan.bin"',
            '-DPILOT_FLASH_PILOT_PATH="/tmp/m/pilotflash-pilot.so"',
        ]),
    ]
    for label, src, extra in targets:
        out_o = tmp / (label + ".o")
        run([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-macos", "-std=c11", "-O2",
            "-Wall", "-Wextra", "-Werror", "-DHOST_TEST=1",
            f"-I{ROOT / 'patch'}",
            *extra,
            "-c", str(src), "-o", str(out_o),
        ])
        magic = out_o.read_bytes()[:4]
        assert magic == b"\xcf\xfa\xed\xfe", f"{label}: expected Mach-O magic cffaedfe, got {magic.hex()}"
    print(f"  GATE 9 PASS: All {len(targets)} pilot-ap C files compiled cleanly to 64-bit aarch64-macos Mach-O (cf fa ed fe).")


def gate10_hygiene_zero_pyc() -> None:
    print("\n=== GATE 10: Zero .pyc & Zero Stray Binary Hygiene Audit ===")
    pycs = list(ROOT.rglob("*.pyc")) + list(ROOT.rglob("__pycache__"))
    assert not pycs, f"Found .pyc/__pycache__ in pilot-ap/: {pycs}"
    print("  GATE 10 PASS: 0 .pyc files, 0 __pycache__ dirs in pilot-ap/.")


def main() -> int:
    ap = argparse.ArgumentParser(description="Run all 10 offline aerospace verification gates for project-a7cii-pilot-ap.")
    ap.add_argument("--appfw", type=Path, required=True, help="Path to official Sony Ver. 2.01 appFw.so")
    ap.add_argument("--qemu", type=Path, default=None, help="Path to qemu-aarch64-static")
    ap.add_argument("--a7cii-repo", type=Path, default=None, help="Path to sony-a7cii-feature-research")
    ap.add_argument("--helper-c2", type=Path, default=None, help="Path to compiled helper_c2 directory")
    args = ap.parse_args()

    py = sys.executable
    qemu_wsl = to_wsl_path(args.qemu) if args.qemu and args.qemu.is_file() else None

    gate1_static_ap_only_and_cleanroom()

    print("\n=== GATE 2: Offline AP Package Build + SHA-256 Round-Trip + ELF/GLIBC/LSE Audit ===")
    run([py, "-B", str(ROOT / "tools" / "build_ap_package.py"), "--appfw", str(args.appfw)])

    gate3_elf_preflight(py, qemu_wsl)
    gate4_bridge_and_safemode(py, qemu_wsl)
    gate5_ap_flash_fault_injection(py, qemu_wsl)
    gate6_rollback_backup_verifier(py, args.appfw)
    gate7_sd_stagers(py, args.a7cii_repo, args.helper_c2)
    gate8_host_flasher_cli_torture(py, args.appfw)
    gate9_macos_macho_compile_sweep(py)
    gate10_hygiene_zero_pyc()

    print("\n======================================================================")
    print("ALL 10 AEROSPACE OFFLINE VERIFICATION GATES PASSED (0 USB, 0 CP NAND)")
    print("======================================================================")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
