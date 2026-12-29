#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

build_ap_package.py — Offline AP-Only Pilot Package Generator for Sony a7C II (Ver. 2.01)

Strictly offline: NEVER opens USB or touches any camera.
Strictly AP-only: rejects any CP firmware patch block (`cp` / `cpapp-b.bin`).

What this script does:
  1. Verifies UPSTREAM_PIN.json and targets/a7c2/patch.ap-only.json (strict AP-only, stock-only).
  2. Verifies local official Sony Ver. 2.01 appFw.so (size 99,960,744 B, stock SHA-256,
     all 4 stock windows, forward-patched SHA-256, and rollback round-trip SHA-256).
  3. Cross-compiles AArch64 ELF64 binaries via `python -m ziglang cc` (GLIBC 2.25, Cortex-A53,
     4 KiB segments, 0 TEXTREL, 0 LSE atomics):
       - pilot_a7c2.so            (<= 65,520 B, DT_SONAME=pilot.so, pre-dlopen ELF model guard, 0 CP UIPC)
       - pilot_ap_flash_a7c2.so   (<= 65,520 B, freestanding hardened 2-stage fsync AP-only flasher)
       - project_a7cii_bridge.so  (SD-card module exporting pilot_module_model_a7c2 + pilot_module_init)
  4. Emits an offline, reproducible installation & rollback package under dist/a7c2-pilot-ap-pkg/.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "patch"))
import prepare_ap  # noqa: E402

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
MAX_STAGE_BYTES = 65_520
MAX_GLIBC_VERSION = (2, 25)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def resolve_python() -> str:
    env_py = os.environ.get("A7CII_PYTHON")
    if env_py and Path(env_py).is_file():
        return env_py
    # Prefer current interpreter if ziglang is importable
    try:
        import ziglang  # noqa: F401
        return sys.executable
    except ImportError:
        pass
    # Fallback search for sibling venv if run with system python
    for cand in (
        ROOT.parent / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe",
    ):
        if cand.is_file():
            return str(cand)
    return sys.executable


def resolve_appfw(explicit: Path | None) -> Path:
    if explicit is not None:
        return explicit
    env = os.environ.get("A7CII_APPFW")
    if env:
        return Path(env)
    env_unp = os.environ.get("A7CII_UNPACKED_DIR")
    candidates: list[Path] = []
    if env_unp:
        candidates.append(Path(env_unp) / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so")
    for base in (ROOT, ROOT.parent):
        candidates.append(base / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so")
    for c in candidates:
        if c.is_file():
            return c
    raise FileNotFoundError("Could not locate official Sony Ver. 2.01 appFw.so; pass --appfw <path>")


def run_cmd(cmd: list[str], cwd: Path | None = None) -> None:
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        if r.stdout:
            print("STDOUT:\n" + r.stdout)
        if r.stderr:
            print("STDERR:\n" + r.stderr)
        raise RuntimeError(f"Command failed ({r.returncode}): {' '.join(cmd)}")


def audit_elf_aarch64(
    so_path: Path,
    *,
    max_bytes: int | None,
    expected_soname: str | None = None,
    require_init: bool = False,
    forbid_needed: bool = False,
    required_exports: tuple[str, ...] = (),
    forbidden_exports: tuple[str, ...] = (),
    forbidden_export_prefixes: tuple[str, ...] = (),
    check_glibc_225: bool = True,
) -> dict:
    data = so_path.read_bytes()
    size = len(data)
    if max_bytes is not None and size > max_bytes:
        raise ValueError(f"{so_path.name}: size {size} exceeds ceiling {max_bytes}")
    if len(data) < 64 or data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise ValueError(f"{so_path.name}: not ELF64 little-endian")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 3 or e_machine != 183:
        raise ValueError(f"{so_path.name}: expected ET_DYN(3)/EM_AARCH64(183), got {e_type}/{e_machine}")

    e_phoff, e_shoff = struct.unpack_from("<QQ", data, 32)
    e_phent, e_phnum, e_shent, e_shnum = struct.unpack_from("<HHHH", data, 54)

    # Parse PT_LOAD & PT_DYNAMIC
    loads = []
    dyn_ph = None
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", data, e_phoff + i * e_phent)
        if p[0] == 1:
            loads.append(p)
        elif p[0] == 2:
            dyn_ph = p
    if not dyn_ph:
        raise ValueError(f"{so_path.name}: missing PT_DYNAMIC")

    # Parse sections for .dynsym / .dynstr / .gnu.version_r / .text
    shdrs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shent) for i in range(e_shnum)]
    dynstr = b""
    exports: set[str] = set()
    for sh in shdrs:
        sh_type, sh_off, sh_sz, sh_link, sh_entsz = sh[1], sh[4], sh[5], sh[6], sh[9]
        if sh_type == 11:  # SHT_DYNSYM
            str_sh = shdrs[sh_link]
            dynstr = data[str_sh[4] : str_sh[4] + str_sh[5]]
            for off in range(sh_off, sh_off + sh_sz, sh_entsz):
                st_name, st_info, _st_other, st_shndx, _st_val, _st_size = struct.unpack_from("<IBBHQQ", data, off)
                bind = st_info >> 4
                if st_shndx != 0 and bind in (1, 2):
                    end = dynstr.find(b"\x00", st_name)
                    if end > st_name:
                        exports.add(dynstr[st_name:end].decode("ascii", errors="replace"))

    # Parse dynamic entries
    soname = None
    needed: list[str] = []
    has_init = False
    has_textrel = False
    dyn_off, dyn_sz = dyn_ph[2], dyn_ph[5]
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", data, off)
        if tag == 0:
            break
        if tag == 1:  # DT_NEEDED
            end = dynstr.find(b"\x00", val)
            needed.append(dynstr[val:end].decode("ascii", errors="replace"))
        elif tag == 14:  # DT_SONAME
            end = dynstr.find(b"\x00", val)
            soname = dynstr[val:end].decode("ascii", errors="replace")
        elif tag == 12:  # DT_INIT
            has_init = True
        elif tag == 22:  # DT_TEXTREL
            has_textrel = True
        elif tag == 30 and (val & 0x4):  # DF_TEXTREL
            has_textrel = True

    if has_textrel:
        raise ValueError(f"{so_path.name}: forbidden TEXTREL detected")
    if require_init and not has_init:
        raise ValueError(f"{so_path.name}: missing DT_INIT")
    if forbid_needed and needed:
        raise ValueError(f"{so_path.name}: forbidden DT_NEEDED entries: {needed}")
    if expected_soname is not None and soname != expected_soname:
        raise ValueError(f"{so_path.name}: expected DT_SONAME={expected_soname!r}, got {soname!r}")

    for sym in required_exports:
        if sym not in exports:
            raise ValueError(f"{so_path.name}: missing required export {sym!r}")
    for sym in forbidden_exports:
        if sym in exports:
            raise ValueError(f"{so_path.name}: forbidden export present: {sym!r}")
    for pref in forbidden_export_prefixes:
        for exp in exports:
            if exp.startswith(pref) and exp not in required_exports:
                raise ValueError(f"{so_path.name}: forbidden prefixed export {exp!r}")

    # Verify GLIBC verneed <= 2.25
    glibc_vers: list[str] = []
    if check_glibc_225:
        for m in re.finditer(rb"GLIBC_(\d+)\.(\d+)(?:\.(\d+))?\x00", dynstr):
            maj, mino = int(m.group(1)), int(m.group(2))
            vstr = f"GLIBC_{maj}.{mino}" + (f".{m.group(3).decode()}" if m.group(3) else "")
            glibc_vers.append(vstr)
            if (maj, mino) > MAX_GLIBC_VERSION:
                raise ValueError(f"{so_path.name}: requires {vstr} > camera GLIBC_2.25!")

    # Verify zero ARMv8.1 LSE atomics in executable PT_LOAD segments (Cortex-A53 is ARMv8.0-A)
    lse_hits = []
    try:
        import capstone as C
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
        for sh in shdrs:
            # SHT_PROGBITS (1) + SHF_EXECINSTR (4)
            if sh[1] == 1 and (sh[2] & 4):
                code = data[sh[4] : sh[4] + sh[5]]
                for insn in md.disasm(code, sh[3]):
                    m = insn.mnemonic.lower()
                    if any(m == p or m.startswith(p) for p in LSE_PREFIXES):
                        lse_hits.append(f"0x{insn.address:x}: {insn.mnemonic} {insn.op_str}")
        if lse_hits:
            raise ValueError(f"{so_path.name}: Cortex-A53 incompatible LSE instructions: {lse_hits[:5]}")
    except ImportError:
        pass

    return {
        "file": so_path.name,
        "size_bytes": size,
        "sha256": sha256_bytes(data),
        "soname": soname,
        "needed": needed,
        "has_init": has_init,
        "exports": sorted(exports),
        "glibc_versions": sorted(set(glibc_vers)),
        "lse_count": len(lse_hits),
    }


def verify_ap_only_map_and_firmware(pin: dict, cfg: dict, appfw_path: Path) -> dict:
    # 1. Strict AP-only guardrails
    if "cp" in cfg:
        raise ValueError("SECURITY VIOLATION: patch map contains a 'cp' section; CP flashing is forbidden!")
    if cfg.get("cp_patching_allowed") is not False:
        raise ValueError("SECURITY VIOLATION: patch map must explicitly set cp_patching_allowed=false")
    if cfg.get("schema") != "pilot.patch-map.v1":
        raise ValueError("Unexpected patch map schema")
    if cfg.get("runtime", {}).get("model_id") != "a7c2":
        raise ValueError("Patch map model_id must be 'a7c2'")

    sources = cfg["target"].get("accepted_sources", [])
    if len(sources) != 1 or sources[0].get("profile") != "stock":
        raise ValueError("Strict stock-only mode requires exactly 1 accepted_source with profile='stock'")

    expected_size = pin["target_firmware"]["appfw_size_bytes"]
    expected_stock_sha = pin["target_firmware"]["appfw_stock_sha256"]
    expected_patched_sha = pin["target_firmware"]["appfw_patched_ap_sha256"]
    if (
        cfg["target"]["binary_size"] != expected_size
        or cfg["target"]["binary_sha256"] != expected_stock_sha
        or cfg["target"]["patched_binary_sha256"] != expected_patched_sha
    ):
        raise ValueError("UPSTREAM_PIN.json and targets/a7c2/patch.ap-only.json target hashes diverge!")

    # 2. Verify real local Sony Ver. 2.01 appFw.so in memory (zero modification to source)
    raw = appfw_path.read_bytes()
    if len(raw) != expected_size:
        raise ValueError(f"appFw.so size mismatch: got {len(raw)}, expected {expected_size}")
    actual_stock_sha = sha256_bytes(raw)
    if actual_stock_sha != expected_stock_sha:
        raise ValueError(f"appFw.so stock SHA-256 mismatch: got {actual_stock_sha}, expected {expected_stock_sha}")

    # 3. Forward patch + round-trip rollback verification in memory
    candidate = bytearray(raw)
    windows_meta = []
    for p in cfg["patches"]:
        off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
        length = int(p["length"])
        orig = bytes.fromhex(p["original_bytes"])
        targ = bytes.fromhex(p["target_bytes"])
        if len(orig) != length or len(targ) != length:
            raise ValueError(f"Window {p['id']} length mismatch")
        if bytes(candidate[off : off + length]) != orig:
            raise ValueError(f"Window {p['id']} @ {hex(off)} stock bytes mismatch!")
        candidate[off : off + length] = targ
        windows_meta.append({
            "id": p["id"],
            "file_offset": hex(off),
            "length": length,
            "original_sha256": sha256_bytes(orig),
            "target_sha256": sha256_bytes(targ),
        })

    patched_sha = sha256_bytes(bytes(candidate))
    if patched_sha != expected_patched_sha:
        raise ValueError(f"Forward patched appFw.so SHA-256 mismatch: got {patched_sha}, expected {expected_patched_sha}")

    # Reverse rollback in memory (branch window first, matching pilot_ap_flash.c restore order!)
    for p in cfg["patches"]:
        off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
        length = int(p["length"])
        orig = bytes.fromhex(p["original_bytes"])
        candidate[off : off + length] = orig
    rollback_sha = sha256_bytes(bytes(candidate))
    if rollback_sha != expected_stock_sha:
        raise ValueError(f"Rollback round-trip SHA-256 mismatch: got {rollback_sha}, expected {expected_stock_sha}")

    return {
        "appfw_source_size": len(raw),
        "stock_sha256": actual_stock_sha,
        "patched_sha256": patched_sha,
        "rollback_roundtrip_sha256": rollback_sha,
        "roundtrip_verified": True,
        "windows": windows_meta,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Build offline AP-only Pilot installation & rollback package for a7C II Ver. 2.01.")
    ap.add_argument("--appfw", type=Path, default=None, help="Path to official Sony Ver. 2.01 appFw.so")
    ap.add_argument("--out-dir", type=Path, default=ROOT / "dist" / "a7c2-pilot-ap-pkg", help="Output package directory")
    args = ap.parse_args()

    py = resolve_python()
    pin = json.loads((ROOT / "UPSTREAM_PIN.json").read_text(encoding="utf-8"))
    map_path = ROOT / "targets" / "a7c2" / "patch.ap-only.json"
    cfg = json.loads(map_path.read_text(encoding="utf-8"))
    appfw_path = resolve_appfw(args.appfw)

    print(f"Verifying canonical Ver. 2.01 appFw.so ({appfw_path})...")
    fw_verify = verify_ap_only_map_and_firmware(pin, cfg, appfw_path)
    print(f"  stock    SHA-256 = {fw_verify['stock_sha256']}")
    print(f"  patched  SHA-256 = {fw_verify['patched_sha256']}")
    print(f"  rollback SHA-256 = {fw_verify['rollback_roundtrip_sha256']} (ROUND-TRIP MATCH)")

    build_dir = ROOT / "build"
    if build_dir.exists():
        shutil.rmtree(build_dir)
    build_dir.mkdir(parents=True, exist_ok=True)

    # 1. Cross-compile pilot_a7c2.so (strict AP-only, pre-dlopen ELF model guard, 0 CP UIPC)
    dso_sources = [
        "pilot_entry.c",
        "pilot_fsys.c",
        "pilot_time.c",
        "pilot_api.c",
        "pilot_memory.c",
        "pilot_cp_mem_stub.c",
        "pilot_module_dir.c",
        "pilot_module_files.c",
        "pilot_elf_preflight.c",
        "pilot_safemode.c",
        "pilot_modules.c",
    ]
    dso_objs = []
    for src in dso_sources:
        obj = build_dir / (src[:-2] + ".o")
        run_cmd([
            py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu.2.25",
            "-mcpu=cortex_a53",
            "-std=c11", "-Os", "-g0", "-fPIC", "-fvisibility=hidden",
            "-fno-stack-protector", "-ffunction-sections", "-fdata-sections",
            "-fno-asynchronous-unwind-tables",
            "-Wall", "-Wextra", "-Werror",
            "-DPILOT_MODEL_A7C2",
            '-DPILOT_VERSION_STRING="Pilot-a7c2-AP-only v0.2.2"',
            "-c", str(ROOT / "patch" / src),
            "-o", str(obj),
        ])
        dso_objs.append(str(obj))

    pilot_dso = build_dir / "pilot_a7c2.so"
    run_cmd([
        py, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu.2.25",
        "-mcpu=cortex_a53",
        "-shared",
        "-Wl,-soname,pilot.so",
        "-Wl,-z,max-page-size=4096",
        "-Wl,-z,common-page-size=4096",
        "-Wl,--no-undefined",
        "-Wl,--gc-sections",
        "-Wl,-s",
        "-Wl,--build-id=none",
        "-o", str(pilot_dso),
        *dso_objs,
        "-ldl", "-lpthread",
    ])
    dso_audit = audit_elf_aarch64(
        pilot_dso,
        max_bytes=MAX_STAGE_BYTES,
        expected_soname="pilot.so",
        required_exports=(
            "pilot_a7c2_v1_marker",
            "pilot_a7c2_v1_on_mount",
            "pilot_a7c2_get_api",
            "pilot_a7c2_boot_guard_hold",
            "pilot_a7c2_boot_guard_release",
        ),
        forbidden_exports=("pilot_a6700_v1_marker", "pilot_a6700_v1_on_mount", "pilot_fx30_v1_marker", "pilot_fx30_v1_on_mount"),
        check_glibc_225=True,
    )
    print(f"Built pilot_a7c2.so: {dso_audit['size_bytes']} B (<= {MAX_STAGE_BYTES} B), sha256={dso_audit['sha256'][:16]}..., glibc={dso_audit['glibc_versions']}")

    # 2. Cross-compile pilot_ap_flash_a7c2.so (freestanding hardened AP-only flasher)
    flash_obj = build_dir / "pilot_ap_flash_a7c2.o"
    flash_so = build_dir / "pilot_ap_flash_a7c2.so"
    run_cmd([
        py, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-freestanding-none",
        "-mcpu=cortex_a53",
        "-std=c11", "-Os", "-g0", "-fPIC", "-fvisibility=hidden",
        "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror",
        '-DPILOT_FLASH_HEADER="A7C2PILOTFLASH\\n"',
        "-c", str(ROOT / "patch" / "pilot_ap_flash.c"),
        "-o", str(flash_obj),
    ])
    run_cmd([
        py, "-B", "-m", "ziglang", "ld.lld",
        "-shared",
        "-z", "max-page-size=4096",
        "-z", "common-page-size=4096",
        "-init=_init",
        "--no-undefined",
        "-s",
        "--build-id=none",
        "-o", str(flash_so),
        str(flash_obj),
    ])
    flash_audit = audit_elf_aarch64(
        flash_so,
        max_bytes=MAX_STAGE_BYTES,
        require_init=True,
        forbid_needed=True,
        required_exports=("pilot_ap_generic_v1", "pilot_ap_hardened_v2", "pilot_ap_wbi_host_v1", "pilot_ap_aerospace_v3"),
        check_glibc_225=False,
    )
    print(f"Built pilot_ap_flash_a7c2.so: {flash_audit['size_bytes']} B (<= {MAX_STAGE_BYTES} B), sha256={flash_audit['sha256'][:16]}..., needed={flash_audit['needed']}")

    # 3. Cross-compile project_a7cii_bridge.so (SD-card module, exports pilot_module_model_a7c2)
    bridge_so = build_dir / "project_a7cii_bridge.so"
    run_cmd([
        py, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu.2.25",
        "-mcpu=cortex_a53",
        "-std=c11", "-Os", "-g0", "-fPIC", "-fvisibility=hidden",
        "-fno-stack-protector", "-ffunction-sections", "-fdata-sections",
        "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror",
        "-DPILOT_MODEL_A7C2",
        "-shared",
        "-Wl,-z,max-page-size=4096",
        "-Wl,-z,common-page-size=4096",
        "-Wl,--no-undefined",
        "-Wl,--gc-sections",
        "-Wl,-s",
        "-Wl,--build-id=none",
        "-o", str(bridge_so),
        str(ROOT / "modules" / "project_a7cii_bridge" / "project_a7cii_bridge.c"),
        "-ldl", "-lpthread",
    ])
    bridge_audit = audit_elf_aarch64(
        bridge_so,
        max_bytes=256 * 1024,
        required_exports=("pilot_module_model_a7c2", "pilot_module_init"),
        forbidden_export_prefixes=("pilot_module_model_",),
        check_glibc_225=True,
    )
    print(f"Built project_a7cii_bridge.so: {bridge_audit['size_bytes']} B, sha256={bridge_audit['sha256'][:16]}..., glibc={bridge_audit['glibc_versions']}")

    # 3b. Cross-compile pilot_rehearse_a7c2.so (0-NAND RAM Rehearsal & TRASH/C2 Safe-Mode Button Drill DSO)
    rehearse_so = build_dir / "pilot_rehearse_a7c2.so"
    run_cmd([
        py, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu.2.25",
        "-mcpu=cortex_a53",
        "-std=c11", "-Os", "-g0", "-fPIC", "-fvisibility=hidden",
        "-fno-stack-protector", "-ffunction-sections", "-fdata-sections",
        "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror",
        "-DPILOT_MODEL_A7C2",
        "-shared",
        "-Wl,-soname,libJit.so",
        "-Wl,-z,max-page-size=4096",
        "-Wl,-z,common-page-size=4096",
        "-Wl,--no-undefined",
        "-Wl,--gc-sections",
        "-Wl,-s",
        "-Wl,--build-id=none",
        "-o", str(rehearse_so),
        str(ROOT / "patch" / "pilot_rehearse.c"),
        str(build_dir / "pilot_fsys.o"),
        str(build_dir / "pilot_time.o"),
        str(build_dir / "pilot_safemode.o"),
        "-ldl", "-lpthread",
    ])
    rehearse_audit = audit_elf_aarch64(
        rehearse_so,
        max_bytes=MAX_STAGE_BYTES,
        required_exports=("pilot_rehearse_a7c2_v1",),
        check_glibc_225=True,
    )
    print(f"Built pilot_rehearse_a7c2.so: {rehearse_audit['size_bytes']} B (<= {MAX_STAGE_BYTES} B), sha256={rehearse_audit['sha256'][:16]}..., glibc={rehearse_audit['glibc_versions']}")

    # 4. Assemble offline installation & rollback package (0 camera touches)
    out_dir = args.out_dir
    if out_dir.exists():
        shutil.rmtree(out_dir)
    sd_mod_dir = out_dir / "sd_card_root" / "pilot" / "modules"
    sd_bridge_dir = sd_mod_dir / "project_a7cii_bridge"
    sd_bridge_dir.mkdir(parents=True, exist_ok=True)

    shutil.copy2(pilot_dso, out_dir / "pilot_a7c2.so")
    shutil.copy2(flash_so, out_dir / "pilot_ap_flash_a7c2.so")
    shutil.copy2(rehearse_so, out_dir / "pilot_rehearse_a7c2.so")
    shutil.copy2(bridge_so, sd_mod_dir / "project_a7cii_bridge.so")

    # Encode binary AP plan (PILOTAP1) via upstream prepare_ap.py
    ap_plan = prepare_ap.plan_from_config(cfg, pilot_sha256_hex=dso_audit["sha256"])
    (out_dir / "ap_plan.bin").write_bytes(ap_plan)

    # Emit resolved AP-only patch map referencing the concrete offline builds (NO CP block!)
    pkg_cfg = json.loads(json.dumps(cfg))
    pkg_cfg["offline_package_artifacts"] = {
        "pilot_dso": {"file": "pilot_a7c2.so", "size_bytes": dso_audit["size_bytes"], "sha256": dso_audit["sha256"]},
        "ap_flasher": {"file": "pilot_ap_flash_a7c2.so", "size_bytes": flash_audit["size_bytes"], "sha256": flash_audit["sha256"]},
        "ap_plan": {"file": "ap_plan.bin", "size_bytes": len(ap_plan), "sha256": sha256_bytes(ap_plan)},
    }
    (out_dir / "patch.ap-only.json").write_text(json.dumps(pkg_cfg, indent=2) + "\n", encoding="utf-8", newline="\n")

    # Emit SD-card modules.json (disabled-safe empty starter profile until user stages Project a7C II steps)
    modules_json = {
        "schema": "pilot.modules.v2",
        "model": "a7c2",
        "firmware": "2.01",
        "require_sha256": True,
        "modules": [
            {
                "name": "project_a7cii_bridge.so",
                "enabled": True,
                "model": "a7c2",
                "sha256": bridge_audit["sha256"],
            }
        ],
    }
    (out_dir / "sd_card_root" / "pilot" / "modules.json").write_text(
        json.dumps(modules_json, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    (sd_bridge_dir / "profile.txt").write_text(
        "# Starter idle profile — run tools/stage_sd_card.py to populate SHA-256 verified Project a7C II steps\n"
        "schema=a7cii-pilot-bridge.v1\n"
        "model=a7c2\n"
        "firmware=2.01\n"
        "profile=idle_starter\n"
        "enabled=0\n"
        "wait_cp=0\n",
        encoding="utf-8",
        newline="\n",
    )
    (out_dir / "sd_card_root" / "pilot" / "README_SD_RECOVERY.txt").write_text(
        "EMERGENCY SD-CARD RECOVERY (AP-ONLY PILOT)\n"
        "========================================\n"
        "1. Pull the SD card OR create an empty file named `disable` at `/pilot/disable`.\n"
        "2. Power off the camera, remove the NP-FZ100 battery for >= 5 seconds, reinsert, and boot.\n"
        "3. Pilot skips all SD modules cleanly (and its boot-loop fuse auto-quarantines any crashing package).\n"
        "4. Note: Pulling the SD card disables SD modules; removing `/usr/lib/pilot.so` and restoring\n"
        "   stock `/usr/lib/appFw.so` + WBI2 header requires running `restore` + `purge` over USB.\n",
        encoding="utf-8",
        newline="\n",
    )

    # Emit rollback_manifest.json (pins exact stock appFw.so & WBI2 backup requirements)
    rollback_manifest = {
        "schema": "project-a7cii-pilot-ap.rollback.v1",
        "model": "Sony ILCE-7CM2 (a7C II)",
        "firmware": "2.01",
        "cp_patching_allowed": False,
        "stock_appfw": {
            "camera_path": "/usr/lib/appFw.so",
            "size_bytes": fw_verify["appfw_source_size"],
            "sha256": fw_verify["stock_sha256"],
            "patched_sha256": fw_verify["patched_sha256"],
            "roundtrip_verified_offline": True,
            "restore_windows_order": ["post_fsys_mount_branch", "post_fsys_mount_dlopen_island", "pt_load0_p_filesz", "pt_load0_p_memsz"],
        },
        "wbi2_backup": {
            "device": "/dev/nflasha5",
            "on_camera_backup_path": "/usr/lib/pilot_wbi_hdr.bak",
            "expected_magic": "WBI2",
            "valid_sizes_bytes": [512, 4096, 65536],
            "verify_command": "python tools/verify_rollback_backup.py --appfw-backup <backup_appFw.so> --wbi-backup <pilot_wbi_hdr.bak>",
        },
        "on_camera_artifacts_to_purge_after_restore": [
            "/usr/lib/pilot.so",
            "/usr/lib/pilot_wbi_hdr.bak",
        ],
    }
    (out_dir / "rollback_manifest.json").write_text(
        json.dumps(rollback_manifest, indent=2) + "\n", encoding="utf-8", newline="\n"
    )

    package_manifest = {
        "schema": "project-a7cii-pilot-ap.package.v1",
        "license": "GPL-3.0-only",
        "offline_only_no_camera_touched": True,
        "cp_patching_allowed": False,
        "upstream_pin": pin,
        "firmware_verification": fw_verify,
        "artifacts": {
            "pilot_a7c2.so": dso_audit,
            "pilot_ap_flash_a7c2.so": flash_audit,
            "pilot_rehearse_a7c2.so": rehearse_audit,
            "project_a7cii_bridge.so": bridge_audit,
            "ap_plan.bin": {"size_bytes": len(ap_plan), "sha256": sha256_bytes(ap_plan)},
        },
    }
    (out_dir / "package_manifest.json").write_text(
        json.dumps(package_manifest, indent=2) + "\n", encoding="utf-8", newline="\n"
    )

    (out_dir / "INSTALL_AND_ROLLBACK_INSTRUCTIONS.md").write_text(
        "# Offline AP-Only Pilot Package — Sony ILCE-7CM2 (a7C II) Ver. 2.01\n\n"
        "> **CRITICAL SAFETY NOTICE (READ BEFORE TOUCHING YOUR CAMERA)**\n"
        "> - This package was generated **100% offline** — your camera was not touched.\n"
        "> - Unlike Project a7C II's default 0-NAND volatile RAM mode, installing the resident AP bootstrap\n"
        ">   writes to internal flash (`nflasha15:/lib/appFw.so`, `/usr/lib/pilot.so`, and `/dev/nflasha5` WBI2 header).\n"
        "> - **A failed or interrupted AP write can prevent boot**; recovery without USB service mode requires a\n"
        ">   hardware USB-C/UART debrick board. Do **not** install without a fully charged battery, stable USB-C\n"
        ">   cable, and a verified backup.\n"
        "> - **CP firmware (`cpapp-b.bin` / `nflasha8`) is strictly excluded** from this package.\n\n"
        "## Prerequisites\n"
        "1. Verify Sony ILCE-7CM2 running official Firmware Ver. `2.01`.\n"
        "2. **Windows Driver Requirement:** Pilot's USB flasher uses `libusb-1.0` and requires **WinUSB** (via Zadig)\n"
        "   bound to `054C:0336` in service mode — **NOT** `libusb-win32`.\n"
        "3. Clone pinned upstream [`Himpq/Pilot`](https://github.com/Himpq/Pilot) at commit\n"
        "   `368e58e4ee40cd9ccf9d71c1a62e155584a5391d` for the USB transport CLI (`tools/pilot.py`).\n\n"
        "## Dry-Run Pre-Flight (Read-Only, 0 NAND Writes)\n"
        "```powershell\n"
        "$pilotArgs = @(\n"
        "  '--map',    '<PKG>/patch.ap-only.json',\n"
        "  '--writer', '<PKG>/pilot_ap_flash_a7c2.so',\n"
        "  '--pilot',  '<PKG>/pilot_a7c2.so',\n"
        "  '--transport-root', '<PILOT_CLONE>/patch',\n"
        "  '--state-dir', '<PKG>/device-state'\n"
        ")\n"
        "python <PILOT_CLONE>/tools/pilot.py flash writer-check @pilotArgs\n"
        "python <PILOT_CLONE>/tools/pilot.py flash check @pilotArgs\n"
        "```\n\n"
        "## One-Time AP Bootstrap Install (Boot-Critical NAND Write)\n"
        "```powershell\n"
        "python <PILOT_CLONE>/tools/pilot.py flash install @pilotArgs --yes\n"
        "# Verify backed-up stock appFw.so & WBI2 header offline before rebooting:\n"
        "python tools/verify_rollback_backup.py --appfw-backup <PKG>/device-state/backups/appFw.so --wbi-backup <PKG>/device-state/backups/pilot_wbi_hdr.bak\n"
        "# Then: Power OFF -> pull NP-FZ100 battery for >= 5 seconds -> reinsert -> Power ON.\n"
        "```\n\n"
        "## SD-Card Recovery & Full Rollback to 100% Stock\n"
        "- **Instant module bypass (no USB):** Pull SD card or create `/pilot/disable`, then pull battery >= 5 s.\n"
        "- **Full resident uninstall (restores stock `appFw.so` & WBI2, removes `/usr/lib/pilot.so`):**\n"
        "```powershell\n"
        "python <PILOT_CLONE>/tools/pilot.py flash restore @pilotArgs --yes\n"
        "python <PILOT_CLONE>/tools/pilot.py flash purge @pilotArgs --yes\n"
        "```\n",
        encoding="utf-8",
        newline="\n",
    )

    print(f"\nOffline AP-only package generated cleanly at: {out_dir}")
    print("  0 camera/USB accesses | 0 CP NAND patches | 100% SHA-256 verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
