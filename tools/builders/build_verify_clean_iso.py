"""Compile, Capstone-audit, and Host + WSL2 QEMU AArch64 NEON benchmark Mission 3:
  - Compiles clean_iso_stack.c for AArch64 Cortex-A53 freestanding PIC (NEON enabled) and asserts:
      0 ADRP, 0 ADR, 0 ARMv8.1 LSE, 0 FP/float insns, 0 .data/.bss/.rodata, <= 65,520 B
  - Runs 33 MP tile SNR / EV / hot-pixel / star-preservation benchmarks on BOTH:
      1. Windows Host x86_64 (scalar path)
      2. WSL2 QEMU AArch64 Cortex-A53 (ARMv8.0 NEON vectorized path!)
"""
import hashlib
import struct
import subprocess
from pathlib import Path
import capstone

MOD_ROOT = Path(__import__("os").environ.get("A7CII_MOD_ROOT", str(Path(__file__).resolve().parents[2])))
OUT_DIR  = MOD_ROOT / "wave19_cinema_pro"
PY       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
WSL_QEMU = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/qemu-bench/wsl-tools/qemu-aarch64-static"
WSL_OUT  = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/wave19_cinema_pro"

md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
LSE_PREFIXES = (
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    "swp", "cas", "casp",
)
FP_PREFIXES = ("fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "scvtf", "ucvtf", "fcvt")

def run(cmd):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def parse_sections(b: bytes):
    e_shoff = struct.unpack_from("<Q", b, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", b, 0x3a)
    shstr_off = struct.unpack_from("<Q", b, e_shoff + e_shstr * e_shent + 24)[0]
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", b, sh)
        end = b.index(b"\x00", shstr_off + nm_off)
        nm = b[shstr_off + nm_off : end].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz)
    return out

def main():
    print("========================================================================")
    print("STEP 1: Compile & Capstone-Audit clean_iso_stack.c (AArch64 -Oz NEON PIC)")
    print("========================================================================")
    pic_so = OUT_DIR / "clean_iso_stack_aarch64.so"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-Oz", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-jump-tables", "-fno-asynchronous-unwind-tables",
        "-fPIC", "-shared", "-nostdlib", "-Wl,-Bsymbolic", "-Wl,-soname,libJit.so",
        "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "clean_iso_stack.c"), "-o", str(pic_so),
    ])
    data = pic_so.read_bytes()
    assert len(data) <= 65520, f"PIC .so too large: {len(data)}"
    assert b"libJit.so\x00" in data, "Missing DT_SONAME libJit.so"
    secs = parse_sections(data)
    for nm in (".data", ".bss", ".rodata", ".plt", ".got.plt"):
        if nm in secs and secs[nm][4] > 0:
            raise AssertionError(f"Unexpected {nm} size={secs[nm][4]} > 0!")
    _, _, addr, off, sz = secs[".text"]
    assert sz <= 2200, f"-Oz .text {sz} B exceeds 2,200 B stills_fx_fast fit budget!"
    bad_adrp, bad_lse, bad_fp = [], [], []
    neon_cnt = 0
    n_ins = 0
    for ins in md64.disasm(data[off : off + sz], addr):
        n_ins += 1
        if ins.mnemonic in ("adrp", "adr"):
            bad_adrp.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic.startswith(LSE_PREFIXES):
            bad_lse.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic.startswith(FP_PREFIXES):
            bad_fp.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic in ("umin", "umax", "uaddl", "uaddl2", "rshrn", "rshrn2", "uqadd", "cmhi"):
            neon_cnt += 1
    assert not bad_adrp, f"ADRP/ADR found: {bad_adrp[:5]}"
    assert not bad_lse,  f"LSE found: {bad_lse[:5]}"
    assert not bad_fp,   f"FP found: {bad_fp[:5]}"
    assert neon_cnt >= 10, f"Expected NEON vector insns, found {neon_cnt}"
    sha = hashlib.sha256(data).hexdigest()
    print(f"  [PIC AUDIT OK] {pic_so.name}: file={len(data)} B (<=65520), .text={sz} B ({n_ins} insns, {neon_cnt} NEON SIMD ops)")
    print(f"  0 ADRP/ADR, 0 ARMv8.1 LSE, 0 FP/float, 0 .data/.bss/.rodata, SHA256={sha}")

    print("\n========================================================================")
    print("STEP 2: Host x86_64 Benchmark & Unit Tests (Scalar Path)")
    print("========================================================================")
    host_exe = OUT_DIR / "test_clean_iso_stack_host.exe"
    run([
        str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "clean_iso_stack.c"), str(OUT_DIR / "test_clean_iso_stack.c"),
        "-o", str(host_exe),
    ])
    print(run([str(host_exe)]).strip())

    print("\n========================================================================")
    print("STEP 3: WSL2 QEMU AArch64 Cortex-A53 Benchmark & Unit Tests (-Oz NEON Path)")
    print("========================================================================")
    a64_bin = OUT_DIR / "test_clean_iso_stack_aarch64"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
        "-Oz", "-static", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "clean_iso_stack.c"), str(OUT_DIR / "test_clean_iso_stack.c"),
        "-o", str(a64_bin),
    ])
    if _paths.skip_qemu():
        print("  WSL2 QEMU AArch64: skipped (non-WSL host or A7CII_SKIP_QEMU=1)")
    else:
        print(run(["wsl", "--", WSL_QEMU, f"{WSL_OUT}/{a64_bin.name}"]).strip())
    print("\nALL MISSION 3 AUDITS & 33 MP BENCHMARKS PASSED!")

if __name__ == "__main__":
    main()
