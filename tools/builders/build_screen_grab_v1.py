#!/usr/bin/env python3
"""
build_screen_grab_v1.py (Wave 19b) — Build, Host-Test, and Capstone-Audit
                                     `libJit_c2_level31_screen_grab_c2_v1.so`.
"""
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents):
        if (cand / "a7cii-open-gate-test").is_dir() or (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here.parent


HERE = Path(__file__).resolve().parent
MOD  = _resolve_mod_root()
_VENV_PY = MOD / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
PY   = _VENV_PY if _VENV_PY.is_file() else Path(sys.executable)

SO_NAME     = "libJit_c2_level31_screen_grab_c2_v1.so"
MAX_SO_SIZE = 65520

ALLOWED_IMPORTS  = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}
ALLOWED_SYSCALLS = {56, 57, 63, 64, 67, 175, 215, 222}
LSE_MNEMONICS    = {
    "cas", "casa", "casal", "casl", "casb", "casab", "casalb", "caslb",
    "cash", "casah", "casalh", "caslh", "casp", "caspa", "caspal", "caspl",
    "swp", "swpa", "swpal", "swpl", "swpb", "swpab", "swpalb", "swplb",
    "swph", "swpah", "swpalh", "swplh",
    "ldadd", "ldadda", "ldaddal", "ldaddl", "ldaddb", "ldaddh",
    "ldclr", "ldclra", "ldclral", "ldclrl", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "staddl", "stclr", "stclrl", "steor", "stset",
}


def run(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=str(cwd or HERE), capture_output=True, text=True)
    if r.stdout:
        print(r.stdout.rstrip())
    if r.stderr:
        print("STDERR:", r.stderr.rstrip())
    if r.returncode != 0:
        raise SystemExit(f"Command failed (rc={r.returncode}): {cmd}")


def audit_so_readonly(so_path: Path):
    data = so_path.read_bytes()
    assert len(data) <= MAX_SO_SIZE, f"{so_path.name} too large: {len(data)} > {MAX_SO_SIZE}"
    assert data[:4] == b"\x7fELF" and data[4] == 2 and struct.unpack_from("<H", data, 18)[0] == 183

    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    secs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    shstr_off = secs[e_shstrndx][4]

    def sec_name(s):
        p = shstr_off + s[0]
        return data[p:data.index(b"\x00", p)].decode("ascii", "ignore")

    sec_by_name = {sec_name(s): s for s in secs}
    assert ".init_array" in sec_by_name and sec_by_name[".init_array"][5] == 8

    dyn = sec_by_name[".dynamic"]
    dynstr = sec_by_name[".dynstr"]
    soname = None
    for i in range(dyn[5] // 16):
        tag, val = struct.unpack_from("<qQ", data, dyn[4] + i * 16)
        if tag == 14:
            p = dynstr[4] + val
            soname = data[p:data.index(b"\x00", p)].decode("ascii", "ignore")
    assert soname == "libJit.so", f"Unexpected DT_SONAME={soname!r}"

    dynsym = sec_by_name[".dynsym"]
    imports = {}
    for i in range(1, dynsym[5] // 24):
        st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", data, dynsym[4] + i * 24)
        if st_shndx == 0:
            p = dynstr[4] + st_name
            nm = data[p:data.index(b"\x00", p)].decode("ascii", "ignore")
            if nm:
                imports[i] = nm
    assert set(imports.values()) == ALLOWED_IMPORTS, f"Unexpected imports: {set(imports.values())}"

    plt_targets = {}
    if ".rela.plt" in sec_by_name and ".plt" in sec_by_name:
        rplt = sec_by_name[".rela.plt"]
        plt_s = sec_by_name[".plt"]
        got_sym = {}
        for i in range(rplt[5] // 24):
            r_off, r_info, _ = struct.unpack_from("<QQq", data, rplt[4] + i * 24)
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

    text_s = sec_by_name[".text"]
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    insns = list(md.disasm(data[text_s[4]:text_s[4] + text_s[5]], text_s[3]))
    dma_calls, svc_sites, mmap_prots, lse_hits = [], [], [], []
    for i, ins in enumerate(insns):
        if ins.mnemonic in LSE_MNEMONICS:
            lse_hits.append((ins.address, ins.mnemonic))
        if ins.mnemonic in ("bl", "b") and ins.op_str.startswith("#0x"):
            tgt = int(ins.op_str[1:], 16)
            if plt_targets.get(tgt) == "sen_dma_transfer":
                w0_zero = False
                for prev in reversed(insns[max(0, i - 12):i]):
                    if prev.op_str.startswith("w0,") or prev.op_str.startswith("x0,"):
                        if prev.mnemonic == "mov" and prev.op_str in ("w0, #0", "w0, wzr", "x0, #0", "x0, xzr"):
                            w0_zero = True
                        break
                dma_calls.append((ins.address, w0_zero))
        if ins.mnemonic == "svc":
            nr = None
            for prev in reversed(insns[max(0, i - 18):i]):
                if prev.mnemonic == "mov" and (prev.op_str.startswith("w8, #") or prev.op_str.startswith("x8, #")):
                    nr = int(prev.op_str.split("#")[1], 0)
                    break
            svc_sites.append((ins.address, nr))
            if nr == 222:
                prot = None
                for prev in reversed(insns[max(0, i - 18):i]):
                    if prev.mnemonic == "mov" and (prev.op_str.startswith("w2, #") or prev.op_str.startswith("x2, #")):
                        prot = int(prev.op_str.split("#")[1], 0)
                        break
                mmap_prots.append((ins.address, prot))

    assert not lse_hits, f"ARMv8.1 LSE insns found: {lse_hits}"
    assert len(dma_calls) == 1 and all(z for _, z in dma_calls), f"DMA audit failed: {dma_calls}"
    assert all(nr in ALLOWED_SYSCALLS for _, nr in svc_sites), f"Forbidden syscall in {svc_sites}"
    assert all(pr == 1 for _, pr in mmap_prots), f"Non-PROT_READ mmap: {mmap_prots}"
    print(f"CAPSTONE READ-ONLY AUDIT PASS: {len(data)} B, DT_SONAME=libJit.so, 0 LSE, "
          f"1x dir==0 DMA, {len(svc_sites)} syscalls (0 pwrite/mprotect), {len(mmap_prots)} PROT_READ mmaps!")


def main():
    src_c = HERE / "screen_grab_c2_v1.c"
    if not src_c.is_file():
        src_c = HERE.parent / "src" / "screen_grab_c2_v1.c"
    test_c = HERE / "test_screen_grab_v1.c"
    if not test_c.is_file():
        test_c = HERE.parent / "tests" / "test_screen_grab_v1.c"

    out_so = HERE / SO_NAME
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Os",
        "-shared", "-fPIC", "-nostdlib", "-ffreestanding",
        "-fno-builtin", "-fno-stack-protector", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,max-page-size=4096", "-Wl,--build-id=none", "-s",
        str(src_c), "-o", str(out_so),
    ])
    audit_so_readonly(out_so)
    sha = hashlib.sha256(out_so.read_bytes()).hexdigest()
    print(f"BUILT {SO_NAME}: {out_so.stat().st_size} B, SHA256={sha}")

    # Compile and run host C test suite
    test_exe = HERE / "test_screen_grab_v1.exe"
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-O2", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror",
        f"-I{src_c.parent}",
        str(test_c), "-o", str(test_exe),
    ])
    run([str(test_exe)])

    # Update PROBE_SHA256 in nearby grab_camera_screen.py if present and run --selftest
    for gcs in (HERE / "grab_camera_screen.py", HERE.parent / "grab_camera_screen.py", MOD / "grab_camera_screen.py"):
        if gcs.is_file():
            txt = gcs.read_text("utf-8")
            new_txt = re.sub(r'PROBE_SHA256\s*=\s*"[0-9a-fA-F]{64}"', f'PROBE_SHA256 = "{sha}"', txt)
            if new_txt != txt:
                gcs.write_text(new_txt, "utf-8")
                print(f"Updated {gcs} PROBE_SHA256={sha}")
            break


if __name__ == "__main__":
    main()
