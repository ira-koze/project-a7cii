#!/usr/bin/env python3
"""
build_scope_probe_v1.py — Build, Host-Test, Capstone-Audit, and Deploy
                          `libJit_c2_level31_scope_probe_c2_v1.so`
                          (100% Read-Only Live Hardware Telemetry Probe for Sony a7C II Ver. 2.01)

Verifies:
  1. Host C tests (`test_scope_probe_v1.c` -O2 -Wall -Wextra -Werror)
  2. CT6 Level 31 exact header/footer contract (`readcheck 1 level 31`, `done.start(1) == bytes`)
  3. End-to-end `parse_scope_probe.py` decoding & GO verdict on Scenario 1 output
  4. Cross-compile freestanding AArch64 `.so` (`-Wl,-soname,libJit.so -Wl,-z,max-page-size=4096 -s`, <= 65,520 B)
  5. ELF + Capstone AArch64 static safety audit:
     - `.init_array` present (8 B = 1 constructor)
     - ONLY {_Z9dmm_allocjPj, _Z8dmm_freej, sen_dma_transfer} imported
     - EXACTLY 1 `sen_dma_transfer` call, strictly with `w0 == 0` (ZERO direction-1 writes!)
     - ZERO `pwrite64` (68) or `mprotect` (226) syscalls
     - ALL `mmap` (222) syscalls strictly `PROT_READ` (1), never `PROT_WRITE`
  6. Copies byte-identical `.so` to BOTH `helper_c2/` directories and prints SHA-256 pin.
"""

import hashlib
import json
import re
import shutil
import struct
import subprocess
import tempfile
import os
import sys
from pathlib import Path
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

MOD = Path(os.environ.get("A7CII_MOD_ROOT", ".")).resolve()
PY  = Path(os.environ.get("A7CII_PYTHON", sys.executable))
HELPER_TEST = MOD / "a7cii-open-gate-test"   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_KIT  = MOD / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
SO_NAME     = "libJit_c2_level31_scope_probe_c2_v1.so"
OLD_L15_SO  = "libJit_c2_level15_scope_probe_c2_v1.so"
MAX_SO_SIZE = 65520

ALLOWED_IMPORTS  = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}
ALLOWED_SYSCALLS = {56, 57, 63, 64, 67, 101, 175, 215, 222}


def run(cmd, **kw):
    r = subprocess.run(cmd, cwd=str(MOD), capture_output=True, text=True, **kw)
    if r.stdout:
        print(r.stdout.rstrip())
    if r.stderr:
        print("STDERR:", r.stderr.rstrip())
    if r.returncode != 0:
        raise SystemExit(f"Command failed (rc={r.returncode}): {cmd}")
    return r


def audit_so_readonly(so_path: Path):
    data = so_path.read_bytes()
    assert len(data) <= MAX_SO_SIZE, f"{so_path.name} too large: {len(data)} > {MAX_SO_SIZE}"
    assert data[:4] == b"\x7fELF" and data[4] == 2 and struct.unpack_from("<H", data, 18)[0] == 183, "Not AArch64 ELF"

    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    secs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    shstr_off = secs[e_shstrndx][4]

    def sec_name(s):
        p = shstr_off + s[0]
        return data[p:data.index(b"\x00", p)].decode("ascii", "ignore")

    sec_by_name = {sec_name(s): s for s in secs}

    # 1. Verify .init_array exists with 1 constructor
    assert ".init_array" in sec_by_name, "Missing .init_array constructor section!"
    init_sz = sec_by_name[".init_array"][5]
    assert init_sz == 8, f"Expected 1 constructor (8 B) in .init_array, got {init_sz} B"

    # 2. Verify SONAME == libJit.so
    dyn = sec_by_name[".dynamic"]
    dynstr = sec_by_name[".dynstr"]
    soname = None
    for i in range(dyn[5] // 16):
        tag, val = struct.unpack_from("<qQ", data, dyn[4] + i * 16)
        if tag == 14:  # DT_SONAME
            p = dynstr[4] + val
            soname = data[p:data.index(b"\x00", p)].decode("ascii", "ignore")
    assert soname == "libJit.so", f"Unexpected DT_SONAME={soname!r}"

    # 3. Verify dynamic imports
    dynsym = sec_by_name[".dynsym"]
    imports = {}
    for i in range(1, dynsym[5] // 24):
        st_name, st_info, st_other, st_shndx, st_val, st_sz = struct.unpack_from("<IBBHQQ", data, dynsym[4] + i * 24)
        if st_shndx == 0:
            p = dynstr[4] + st_name
            nm = data[p:data.index(b"\x00", p)].decode("ascii", "ignore")
            if nm:
                imports[i] = nm
    imp_set = set(imports.values())
    assert imp_set == ALLOWED_IMPORTS, f"Unexpected imports: {imp_set} (expected {ALLOWED_IMPORTS})"

    # 4. Resolve .plt stubs via .rela.plt
    plt_targets = {}
    if ".rela.plt" in sec_by_name and ".plt" in sec_by_name:
        rplt = sec_by_name[".rela.plt"]
        plt_s = sec_by_name[".plt"]
        got_sym = {}
        for i in range(rplt[5] // 24):
            r_off, r_info, r_add = struct.unpack_from("<QQq", data, rplt[4] + i * 24)
            sym_idx = r_info >> 32
            if sym_idx in imports:
                got_sym[r_off] = imports[sym_idx]
        md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
        plt_ins = list(md.disasm(data[plt_s[4]:plt_s[4] + plt_s[5]], plt_s[3]))
        for idx in range(len(plt_ins) - 1):
            if plt_ins[idx].mnemonic == "adrp" and plt_ins[idx + 1].mnemonic == "ldr":
                try:
                    page = int(plt_ins[idx].op_str.split("#")[1], 16)
                    op2 = plt_ins[idx + 1].op_str
                    off = int(op2.split("#")[1].split("]")[0], 16) if "#" in op2 else 0
                    slot = page + off
                    if slot in got_sym:
                        plt_targets[plt_ins[idx].address] = got_sym[slot]
                except Exception:
                    pass

    # 5. Disassemble .text and verify EVERY sen_dma_transfer call and EVERY svc #0
    text_s = sec_by_name[".text"]
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    insns = list(md.disasm(data[text_s[4]:text_s[4] + text_s[5]], text_s[3]))

    dma_calls = []
    svc_sites = []
    mmap_prots = []
    for i, ins in enumerate(insns):
        if ins.mnemonic in ("bl", "b") and ins.op_str.startswith("#0x"):
            tgt = int(ins.op_str[1:], 16)
            if plt_targets.get(tgt) == "sen_dma_transfer":
                window = insns[max(0, i - 12):i]
                w0_zero = False
                for prev in reversed(window):
                    if prev.op_str.startswith("w0,") or prev.op_str.startswith("x0,"):
                        if prev.mnemonic == "mov" and prev.op_str in ("w0, #0", "w0, wzr", "x0, #0", "x0, xzr"):
                            w0_zero = True
                        break
                dma_calls.append((ins.address, w0_zero))
        if ins.mnemonic == "svc":
            window = insns[max(0, i - 18):i]
            nr = None
            for prev in reversed(window):
                if prev.mnemonic == "mov" and (prev.op_str.startswith("w8, #") or prev.op_str.startswith("x8, #")):
                    nr = int(prev.op_str.split("#")[1], 0)
                    break
            svc_sites.append((ins.address, nr))
            if nr == 222:  # mmap: x2 is prot!
                prot = None
                for prev in reversed(window):
                    if prev.mnemonic == "mov" and (prev.op_str.startswith("w2, #") or prev.op_str.startswith("x2, #")):
                        prot = int(prev.op_str.split("#")[1], 0)
                        break
                mmap_prots.append((ins.address, prot))

    bss_sz = sec_by_name[".bss"][5] if ".bss" in sec_by_name else 0
    print(f"\n=== Capstone Read-Only Audit ({so_path.name}, {len(data)} B) ===")
    print(f"  DT_SONAME       : {soname}")
    print(f"  .init_array     : {init_sz} B (1 constructor)")
    print(f"  .bss            : {bss_sz} B (streaming maps reader, <= 256 B)")
    print(f"  Imports         : {sorted(imp_set)}")
    print(f"  PLT targets     : { {hex(k): v for k, v in plt_targets.items()} }")
    print(f"  sen_dma calls   : {[(hex(a), 'dir=0 VERIFIED' if z else 'NON-ZERO!') for a, z in dma_calls]}")
    print(f"  mmap prot args  : {[(hex(a), f'PROT_READ({p})' if p == 1 else f'BAD({p})') for a, p in mmap_prots]}")
    print(f"  svc #0 unique   : {sorted({nr for _, nr in svc_sites})} (total {len(svc_sites)} sites)")

    assert bss_sz <= 256, f".bss unexpectedly large ({bss_sz} B)!"
    assert len(plt_targets) == 3, f"Expected exactly 3 PLT entries (no internal self-PLT), got {plt_targets}"
    assert len(dma_calls) == 1, f"Expected exactly 1 sen_dma_transfer call, found {len(dma_calls)}"
    assert dma_calls[0][1] is True, "sen_dma_transfer call does not prove w0 == 0!"
    assert len(mmap_prots) >= 1 and all(p == 1 for _, p in mmap_prots), f"Non-PROT_READ mmap found: {mmap_prots}"
    for addr, nr in svc_sites:
        assert nr is not None and nr in ALLOWED_SYSCALLS, f"Disallowed/unknown syscall nr={nr} at 0x{addr:x}"

    print("  READ-ONLY AUDIT : PASS (1 dir=0 DMA site, 0 dir=1 writes, 0 pwrite64, 0 mprotect, 100% PROT_READ mmap)")


def main():
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        host_exe = _paths.host_exe(td / "test_scope_probe_v1.exe")
        scen1_txt = td / "scen1_readcheck_result.txt"

        # 1. Host C tests (-O2 -Wall -Wextra -Werror)
        print("=== Step 1: Host C Tests (-O2 -Wall -Wextra -Werror) ===")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             "scope_probe_c2_v1.c", "test_scope_probe_v1.c", "-o", str(host_exe)])
        run([str(host_exe), str(scen1_txt)])

        # 2. Verify exact CT6 Level 31 check_result() regex contract + parse_scope_probe.py
        print("\n=== Step 2: CT6 Level 31 Header/Footer + parse_scope_probe.py Verification ===")
        raw = scen1_txt.read_bytes()
        head = re.match(rb"readcheck 1 level 31\neuid (\d+)\n", raw)
        done = re.search(rb"== done, bytes written before this line: (\d+)\n\Z", raw)
        assert head is not None and int(head.group(1)) == 0, "CT6 Level 31 header mismatch!"
        assert done is not None and int(done.group(1)) == done.start(1), (
            f"CT6 Level 31 footer byte-count mismatch: {done.group(1) if done else None} vs {done.start(1) if done else None}"
        )
        assert len(re.findall(rb"^!! ", raw, re.M)) == 0, "Unexpected '!! ' problem line!"
        print(f"  CT6 Level 31 contract : PASS (header_ok=True, complete=True, offset={done.start(1)} B, problems=0)")

        r = run([str(PY), "-B", "parse_scope_probe.py", str(scen1_txt), "--json"])
        parsed = json.loads(r.stdout)
        assert parsed["probe_complete"] is True
        assert parsed["verdict"]["waveform_osd_ready"] is True, parsed["verdict"]
        assert parsed["verdict"]["mlut_false_color_ready"] is True, parsed["verdict"]
        assert parsed["libObj"]["preswap_verified"] is True
        assert parsed["libObj"]["offbitmap"]["format_id"] == 1
        assert parsed["vph"]["luma_sample64"]["bytes"] == 64
        print("  parse_scope_probe.py  : PASS (GO/GO verified)")

        # 3. Cross-compile freestanding AArch64 .so (4KB page alignment, stripped, soname=libJit.so)
        print("\n=== Step 3: Cross-Compile Freestanding AArch64 .so ===")
        out_tmp = td / SO_NAME
        run([
            str(PY), "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-fvisibility=hidden", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-builtin", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,-z,now", "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
            "scope_probe_c2_v1.c", "-o", str(out_tmp),
        ])

        # 4. Capstone read-only static audit
        audit_so_readonly(out_tmp)

        # 5. Deploy identically to BOTH helper_c2/ dirs (and remove any stale L15 copy)
        data = out_tmp.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        for dst_dir in (HELPER_TEST, HELPER_KIT):
            old = dst_dir / OLD_L15_SO
            if old.exists():
                old.unlink()
            dst = dst_dir / SO_NAME
            shutil.copyfile(out_tmp, dst)
            assert hashlib.sha256(dst.read_bytes()).hexdigest() == sha

        print(f"\n=== BUILT & DEPLOYED ===")
        print(f"  File   : {SO_NAME}")
        print(f"  Size   : {len(data)} B (<= {MAX_SO_SIZE} B, headroom {MAX_SO_SIZE - len(data)} B)")
        print(f"  SHA256 : {sha}")
        print(f"  Copies : {HELPER_TEST / SO_NAME}")
        print(f"           {HELPER_KIT  / SO_NAME}")


if __name__ == "__main__":
    main()
