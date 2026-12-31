#!/usr/bin/env python3
"""Clean-Room Builder for Wave 46/49 `rs_gyro_rtmd_cp_c2_v1` (ILCE-7CM2 Ver. 2.01):
Always-ON Open Gate RTMD Vertical Geometry Fix + Minimal-Crop 1.04x / 1.06x
In-Camera Hardware 8-Strip Gyro RS-Skew Warper + Hardware Video Horizon Lock
(+-10d / +-15d 11x11 DST Roll Warp + 1 kHz 6-Axis IMU Fusion, Levels 16/17, cpapp-b.bin).

Strictly volatile RAM-only:
  - 0 B .data / 0 B .bss / 0 B .rodata / 0 B .got in CP Thumb-2 cave
  - 0 BKID mirror RAM writes (0x01a6b884 / 0x01a0870c read-only!)
  - 0 NVRAM / 0 NAND / 0 overclock / 0 appFw.so / 0 live USB
  - Disjoint RX Cave: 0x00606f00..0x006071bf inside dead SOLID interactive UART
    shell `ssdbg` (0x00606edc..0x006071bf incl. private literal pool; 0 callers, 1 UART cmd-table ref;
    0x00606edc patched to ARM32 `mov r0, #0; bx lr` safety stub) -> 0 collisions
    with Flagship (`og_multi_cp_w15`, `ff60p_2f_8lane`, `evffill`, `xpan_cp`,
    `wake_heal`, `anamorphic_ibis`) AND Lab (`low_rs_cp_c2_v1`)!
  - Disjoint RW Mailbox: RS_GYRO_CTRL_REG = 0x00115980 (own 64B cache line in
    SOLID BOOT RW RAM; L16 initializes 0x00000000 -> 0x52534730 'RSG0').
  - Issue #19 CI Gate: `-ffreestanding -fno-builtin`, `DT_SONAME=libJit.so`,
    `<= 65,520 B`, `0` ARMv8.1 LSE, `0` unexpected undef dynsyms.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import capstone

sys.dont_write_bytecode = True

DESIGN = "rs_gyro_rtmd_cp_c2_v1"
CP_BASE = 0x00108000
EXP_SHA_CPAPP = "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"

# Dead SOLID interactive UART shell command `ssdbg` (0x00606edc..0x00607153)
SSDBG_ENTRY_VA = 0x00606EDC
SSDBG_GUARD_VA = 0x00606EE4
DRV_RX_BASE    = 0x00606F00
DRV_RX_LIMIT   = 0x006071C0  # 704 B budget, strictly inside dead ssdbg (< 0x006071c0 next fn)

# Own 64-byte cache line in SOLID "BOOT" Write-Back Cacheable RW RAM
RS_GYRO_CTRL_REG = 0x00115980
RS_GYRO_OFF      = 0x52534730  # 'RSG0' (L16 default)
RS_GYRO_104      = 0x52534731  # 'RSG1' (1.04x RS-Only Gyro Warper)
RS_GYRO_106      = 0x52534732  # 'RSG2' (1.06x RS-Only Gyro Warper)
RS_GYRO_HL10     = 0x52534733  # 'RSG3' (HW Horizon Lock +-10d, 1.32x crop)
RS_GYRO_HL15     = 0x52534734  # 'RSG4' (HW Horizon Lock +-15d, 1.46x crop)

# Verified Ver. 2.01 stock hook bytes
HOOK_STOCK = {
    "rtmd_og":    (0x0013DFF6, bytes.fromhex("6043b0fbf3f9")),          # muls r0,r4,r0; udiv sb,r0,r3
    "eis_crop_1": (0x0013EA86, bytes.fromhex("f9f1f9df")),              # bl #0xb38a7c
    "eis_zoom":   (0x0013EB0C, bytes.fromhex("5043000bcbf86c00")),      # muls r0,r2,r0; lsrs r0,#12; str.w r0,[fp,#0x6c]
    "eis_crop_2": (0x0013F312, bytes.fromhex("f9f1b3db")),              # bl #0xb38a7c
    "eis_crop_3": (0x0013FC02, bytes.fromhex("f8f13bdf")),              # bl #0xb38a7c
    "strip0_1":   (0x00AA28AA, bytes.fromhex("fff7e8f9")),              # bl #0xaa1c7e (GetFrameShift1)
    "strip0_2":   (0x00AA2A1A, bytes.fromhex("fff730f9")),              # bl #0xaa1c7e (GetFrameShift2)
    "roll_warp":  (0x00A9CD0A, bytes.fromhex("02f07ffd")),              # bl #0xa9f80c (Apply2DRollWarpTo11x11Mesh)
    "margin_flr": (0x00B397B6, bytes.fromhex("b6f8446006fb03f5")),      # ldrh.w r6,[r6,#0x44]; mul r5,r6,r3
}
SSDBG_ENTRY_STOCK_8B = bytes.fromhex("f04b2de908d04de2")  # ARM32: push {r4-r8,sb,fp,lr}; sub sp,sp,#8
SSDBG_STUB_8B        = bytes.fromhex("0000a0e31eff2fe1")  # ARM32: mov r0, #0; bx lr

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
ALLOWED_L16_UNDEF = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}

PY        = _paths.PY
CPAPP     = _paths.CPAPP
LIBSC_P   = _paths.LIBSENCORE
WORK_DIR  = _paths.work_dir("build_rs_gyro_rtmd_v1")
OUT_SO    = WORK_DIR / "out_so"
SRC_C     = _paths.SRC_DIR / "rs_gyro_rtmd_drv.c"

mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
mda = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def enc_t32(hw1: int, hw2: int) -> bytes:
    return struct.pack("<HH", hw1, hw2)


def enc_t16(hw: int) -> bytes:
    return struct.pack("<H", hw)


def enc_b_w_t4(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0, f"b.w out of range: 0x{pc:x}->0x{target:x}"
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(
        0xF000 | (S << 10) | ((diff >> 12) & 0x3FF),
        0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF),
    )


def enc_bl_t1(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0, f"bl out of range: 0x{pc:x}->0x{target:x}"
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(
        0xF000 | (S << 10) | ((diff >> 12) & 0x3FF),
        0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF),
    )


def parse_elf32_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
    assert elf_bytes[:4] == b"\x7fELF" and elf_bytes[4] == 1, "Not ELF32"
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2E)
    shstr_off = struct.unpack_from("<I", elf_bytes, e_shoff + e_shstr * e_shent + 16)[0]
    syms: dict[str, int] = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf_bytes, sh)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden non-empty ELF32 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val = struct.unpack_from("<II", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    missing = names - set(syms)
    assert not missing, f"Missing ELF32 symbols: {missing}"
    return syms


def compile_thumb_driver(cp: bytes) -> tuple[bytes, dict[str, int]]:
    tramp_syms = {
        "tramp_rtmd_og_fix",
        "tramp_eis_crop_ratio",
        "tramp_eis_zoom_q12",
        "tramp_stblz_margin_floor",
        "tramp_centered_strip0",
        "tramp_horizon_roll_warp",
    }
    ld_p  = WORK_DIR / "_tmp_rs_gyro.ld"
    obj_p = WORK_DIR / "_tmp_rs_gyro.o"
    elf_p = WORK_DIR / "_tmp_rs_gyro.elf"
    bin_p = WORK_DIR / "_tmp_rs_gyro.bin"

    ld_p.write_text(f"""ENTRY(tramp_rtmd_og_fix)
sym_rtmd_og_cont         = 0x0013dffd;
sym_eis_zoom_cont        = 0x0013eb15;
sym_margin_cont          = 0x00b397bf;
sym_stock_eis_crop_ratio = 0x00b38a7d;
sym_get_strip0_pos       = 0x00aa1c7f;
sym_get_9strip_pos       = 0x00aa1d63;
sym_apply_roll_warp      = 0x00a9f80d;
sym_apply_roll_loop      = 0x00a9f92b;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.rs_read_mode_r4))
        KEEP(*(.text.tramp_rtmd_og_fix))
        KEEP(*(.text.tramp_eis_crop_ratio))
        KEEP(*(.text.tramp_eis_zoom_q12))
        KEEP(*(.text.tramp_stblz_margin_floor))
        KEEP(*(.text.tramp_centered_strip0))
        KEEP(*(.text.tramp_horizon_roll_warp))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf-8", newline="\n")

    cc_thumb = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
        "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector",
        "-fno-builtin", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-fno-jump-tables", "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
    ]
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    try:
        for cmd in (
            cc_thumb + ["-c", str(SRC_C), "-o", str(obj_p)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi",
             "-mcpu=cortex_r5", "-nostdlib", f"-Wl,-T,{ld_p}", "-Wl,--gc-sections",
             "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb build failed:\nCMD: {cmd}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")

        syms = parse_elf32_syms(elf_p.read_bytes(), tramp_syms)
        code = bin_p.read_bytes()
        padded = code + (b"\x00\xbf" if (len(code) & 2) else b"")
        assert (len(padded) & 3) == 0
        assert DRV_RX_BASE + len(padded) <= DRV_RX_LIMIT, (
            f"RX cave overflow: {len(padded)} B > {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )

        # Full Capstone Thumb-2 instruction audit
        insns = list(mdt.disasm(padded, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(padded), "Thumb-2 disassembly gap in compiled cave!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Unsafe non-stack ldrd/strd in Thumb-2 driver: {bad_64}"
        # Zero BKID writes: verify no 0x01a6b884 or 0x01a0870c immediate appears in cave
        for bad_imm in ("#0xb884", "#0x870c"):
            bad_hits = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if bad_imm in i.op_str]
            assert not bad_hits, f"Forbidden BKID mirror reference in cave: {bad_hits}"

        print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(padded):08x} "
              f"({len(padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(padded)} B)")
        for k in sorted(syms):
            print(f"    sym {k:26s} = 0x{syms[k]:08x}")
        return padded, syms
    finally:
        for p in (ld_p, obj_p, elf_p, bin_p):
            p.unlink(missing_ok=True)


def rd(cp: bytes, va: int, n: int) -> bytes:
    off = va - CP_BASE
    assert 0 <= off and off + n <= len(cp)
    return cp[off : off + n]


def diff_span(cp: bytes, va0: int, new_bytes: bytes) -> list[tuple[int, bytes, bytes]]:
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(cp, a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = bytes(orig[off:off+4]), bytes(mod[off:off+4])
        if ow != nw:
            out.append((a0 + off, ow, nw))
    return out


def audit_so_aarch64(so_path: Path) -> str:
    buf = so_path.read_bytes()
    sha = hashlib.sha256(buf).hexdigest()
    assert len(buf) <= 65520, f"{so_path.name} exceeds 65,520 B: {len(buf)} B"
    assert buf[:4] == b"\x7fELF" and buf[4] == 2 and buf[5] == 1, "Not ELF64 LE"
    e_type, e_machine = struct.unpack_from("<HH", buf, 0x10)
    assert e_type == 3 and e_machine == 183, f"Unexpected ELF64 type={e_type} mach={e_machine}"
    e_phoff = struct.unpack_from("<Q", buf, 0x20)[0]
    e_shoff = struct.unpack_from("<Q", buf, 0x28)[0]
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", buf, 0x36)

    # Check DT_SONAME and undefined dynsyms from PT_DYNAMIC
    dyn_off = dyn_sz = 0
    loads = []
    for i in range(e_phnum):
        p_type, p_flags, p_off, p_vaddr, _, p_filesz, _, _ = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
        if p_type == 1:
            loads.append((p_flags, p_off, p_vaddr, p_filesz))
        elif p_type == 2:
            dyn_off, dyn_sz = p_off, p_filesz

    def v2o(va: int) -> int:
        for _, po, pv, pf in loads:
            if pv <= va < pv + pf:
                return po + (va - pv)
        raise KeyError(hex(va))

    dt: dict[int, int] = {}
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", buf, off)
        if tag == 0:
            break
        dt.setdefault(tag, val)
    strtab = v2o(dt[5])
    soname_off = strtab + dt[14]
    soname = buf[soname_off : buf.index(b"\x00", soname_off)].decode("ascii")
    assert soname == "libJit.so", f"Unexpected DT_SONAME={soname!r}"

    # Check SHN_UNDEF dynsyms via SHT_DYNSYM if present, else DT_SYMTAB + DT_HASH/DT_GNU_HASH
    undefs: set[str] = set()
    if e_shoff and e_shnum:
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_ent = struct.unpack_from("<IIQQQQIIQQ", buf, sh)
            if sh_type == 11:  # SHT_DYNSYM
                st_off = struct.unpack_from("<Q", buf, e_shoff + sh_link * e_shent + 24)[0]
                for o in range(sh_off, sh_off + sh_sz, sh_ent):
                    sn, _, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", buf, o)
                    if sn and shndx == 0:
                        nm = buf[st_off + sn : buf.index(b"\x00", st_off + sn)].decode("ascii", "ignore")
                        undefs.add(nm)
    assert undefs <= ALLOWED_L16_UNDEF, f"Unexpected undef dynsyms in {so_path.name}: {undefs - ALLOWED_L16_UNDEF}"

    # Disassemble executable PT_LOAD[0] and verify 0 ARMv8.1 LSE instructions
    lse_hits = []
    for p_flags, p_off, p_vaddr, p_filesz in loads:
        if p_flags & 1:  # PF_X
            for ins in md64.disasm(buf[p_off : p_off + p_filesz], p_vaddr):
                if ins.mnemonic.startswith(LSE_PREFIXES):
                    lse_hits.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
    assert not lse_hits, f"Forbidden ARMv8.1 LSE insns in {so_path.name}: {lse_hits[:5]}"
    return sha


def audit_peer_cp_collisions(our_words: list[tuple[int, bytes, bytes]], our_guards: list[tuple[int, bytes]]) -> int:
    """Assert 0 write-write and 0 cross-module guard clashes against ALL peer expected_words_*.h headers."""
    our_write = {va + k for va, _, _ in our_words for k in range(4)}
    our_guard = {ga + k for ga, gb in our_guards for k in range(len(gb))}
    scan_dirs = []
    for d in (
        _paths.HELPER_DIR,
        _paths.MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
        _paths.MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
    ):
        if d.is_dir() and d.resolve() not in {x.resolve() for x in scan_dirs}:
            scan_dirs.append(d)

    seen_names: set[str] = set()
    scanned = 0
    for d in scan_dirs:
        for h in sorted(d.glob("expected_words_*.h")):
            if h.name == f"expected_words_{DESIGN}.h" or h.name in seen_names:
                continue
            seen_names.add(h.name)
            txt = h.read_text(encoding="utf-8", errors="ignore")
            peer_write: set[int] = set()
            peer_guard: set[int] = set()
            wm = re.search(r"static\s+const\s+struct\s+ram_word\s+ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if wm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", wm.group(1)):
                    va = int(m.group(1), 0)
                    peer_write.update(range(va, va + 4))
            gm = re.search(r"static\s+const\s+struct\s+ram_guard\s+ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if gm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,", gm.group(1)):
                    ga, gl = int(m.group(1), 0), int(m.group(2), 0)
                    peer_guard.update(range(ga, ga + gl))
            ww = our_write & peer_write
            wg = (our_write & peer_guard) | (our_guard & peer_write)
            assert not ww, f"CP write-write collision with {h.name}: {[hex(x) for x in sorted(ww)[:8]]}"
            assert not wg, f"CP guard clash with {h.name}: {[hex(x) for x in sorted(wg)[:8]]}"
            scanned += 1
    print(f"  [COLLISION] PASS (0 write/guard collisions across {scanned} peer CP expected_words_*.h headers)")
    return scanned


def deploy_targets() -> list[tuple[Path, Path, Path]]:
    """Return list of (helper_dir, helper_c2_dir, designs_dir) destinations.
    Respects _paths.py env overrides when set; otherwise dual-deploys to BOTH sibling kits."""
    has_override = any(os.environ.get(k) for k in ("A7CII_HELPER_DIR", "A7CII_OUT_C2", "A7CII_DESIGNS_DIR", "A7CII_UPSTREAM_DIR"))
    if has_override:
        return [(_paths.HELPER_DIR, _paths.HELPER_C2_DIR, _paths.DESIGNS_DIR)]
    targets: list[tuple[Path, Path, Path]] = []
    seen: set[Path] = set()
    for kit_name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1"):
        root = _paths.MOD_ROOT / kit_name
        ct6 = root / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        if ct6.is_dir():
            hlp = (ct6 / "helper").resolve()
            if hlp not in seen:
                seen.add(hlp)
                targets.append((hlp, (ct6 / "helper_c2").resolve(), (root / "windows" / "tools" / "modding" / "designs").resolve()))
    if not targets:
        targets.append((_paths.HELPER_DIR, _paths.HELPER_C2_DIR, _paths.DESIGNS_DIR))
    return targets


def main() -> None:
    print(f"=== Clean-Room Builder: {DESIGN} (Wave 46/49 OG RTMD Fix + RS-Only Gyro + HW Horizon Lock +-10d/+-15d) ===")
    cp = CPAPP.read_bytes()
    cp_sha = hashlib.sha256(cp).hexdigest()
    assert cp_sha == EXP_SHA_CPAPP, f"cpapp-b.bin SHA mismatch: {cp_sha} != {EXP_SHA_CPAPP}"
    assert rd(cp, SSDBG_ENTRY_VA, 8) == SSDBG_ENTRY_STOCK_8B, "ssdbg entry stock mismatch!"
    assert all(b == 0 for b in rd(cp, RS_GYRO_CTRL_REG, 64)), "RS_GYRO_CTRL_REG 64B cache line is not zero in stock cpapp-b.bin!"

    drv_padded, syms = compile_thumb_driver(cp)

    # Verify ARM32 ssdbg safety stub disassembles cleanly
    stub_ins = list(mda.disasm(SSDBG_STUB_8B, SSDBG_ENTRY_VA))
    assert [(i.mnemonic, i.op_str) for i in stub_ins] == [("mov", "r0, #0"), ("bx", "lr")]

    # Build exact hook patches and verify EVERY single branch target via Capstone!
    hook_patches = [
        ("rtmd_og",    0x0013DFF6, enc_b_w_t4(0x0013DFF6, syms["tramp_rtmd_og_fix"]) + enc_t16(0xBF00), syms["tramp_rtmd_og_fix"], "b.w"),
        ("eis_crop_1", 0x0013EA86, enc_bl_t1(0x0013EA86, syms["tramp_eis_crop_ratio"]),                 syms["tramp_eis_crop_ratio"], "bl"),
        ("eis_zoom",   0x0013EB0C, enc_b_w_t4(0x0013EB0C, syms["tramp_eis_zoom_q12"]) + enc_t16(0xBF00) * 2, syms["tramp_eis_zoom_q12"], "b.w"),
        ("eis_crop_2", 0x0013F312, enc_bl_t1(0x0013F312, syms["tramp_eis_crop_ratio"]),                 syms["tramp_eis_crop_ratio"], "bl"),
        ("eis_crop_3", 0x0013FC02, enc_bl_t1(0x0013FC02, syms["tramp_eis_crop_ratio"]),                 syms["tramp_eis_crop_ratio"], "bl"),
        ("strip0_1",   0x00AA28AA, enc_bl_t1(0x00AA28AA, syms["tramp_centered_strip0"]),                syms["tramp_centered_strip0"], "bl"),
        ("strip0_2",   0x00AA2A1A, enc_bl_t1(0x00AA2A1A, syms["tramp_centered_strip0"]),                syms["tramp_centered_strip0"], "bl"),
        ("roll_warp",  0x00A9CD0A, enc_bl_t1(0x00A9CD0A, syms["tramp_horizon_roll_warp"]),              syms["tramp_horizon_roll_warp"], "bl"),
        ("margin_flr", 0x00B397B6, enc_b_w_t4(0x00B397B6, syms["tramp_stblz_margin_floor"]) + enc_t16(0xBF00) * 2, syms["tramp_stblz_margin_floor"], "b.w"),
    ]
    print("  [HOOKS] Capstone verification:")
    for name, va, new_b, exp_tgt, exp_mnem in hook_patches:
        exp_va, exp_stock = HOOK_STOCK[name]
        assert va == exp_va and len(new_b) == len(exp_stock)
        got_stock = rd(cp, va, len(exp_stock))
        assert got_stock == exp_stock, f"Stock mismatch at {name} 0x{va:08x}: {got_stock.hex()} != {exp_stock.hex()}"
        insns = list(mdt.disasm(new_b, va))
        assert insns and insns[0].mnemonic == exp_mnem and insns[0].op_str == f"#0x{exp_tgt:x}", (
            f"Hook {name} decode mismatch: {insns[0].mnemonic} {insns[0].op_str} != {exp_mnem} #0x{exp_tgt:x}"
        )
        print(f"    {name:10s} @ 0x{va:08x} ({len(new_b)}B): {insns[0].mnemonic} {insns[0].op_str}  [OK]")

    # STRICT ORDERING for safe apply (L16 forward) and safe Put-Back (L17 reverse):
    #   1. ssdbg ARM32 entry safety stub (0x00606edc..0x00606ee3)
    #   2. Thumb-2 cave payload (0x00606f00..0x00606f00+len(drv_padded))
    #   3. RW mailbox init (0x00115980: 0x00000000 -> 'RSG0' 0x52534730)
    #   4. Branch hooks (STRICTLY LAST!)
    word_map: dict[int, tuple[bytes, bytes]] = {}
    word_order: list[int] = []

    def add_words(wlist: list[tuple[int, bytes, bytes]]) -> None:
        for wva, wob, wnb in wlist:
            if wva in word_map:
                pob, pnb = word_map[wva]
                assert pob == wob
                merged = bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb))
                word_map[wva] = (pob, merged)
            else:
                word_map[wva] = (wob, wnb)
                word_order.append(wva)

    add_words(diff_span(cp, SSDBG_ENTRY_VA, SSDBG_STUB_8B))
    add_words(diff_span(cp, DRV_RX_BASE, drv_padded))
    add_words([(RS_GYRO_CTRL_REG, b"\x00\x00\x00\x00", struct.pack("<I", RS_GYRO_OFF))])
    n_pre_hook = len(word_order)
    for _, va, new_b, _, _ in hook_patches:
        add_words(diff_span(cp, va, new_b))

    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]
    n_hook_words = len(final_words) - n_pre_hook
    print(f"  [WORDS] {len(final_words)} total ({n_pre_hook} cave/stub/mailbox + {n_hook_words} branch-hook words)")

    # 16-byte Ver. 2.01 guards around every site + cave + mailbox
    guards = [
        (SSDBG_GUARD_VA, rd(cp, SSDBG_GUARD_VA, 16)),
        (0x006071C0,     rd(cp, 0x006071C0, 16)),
        (0x0013DFE0,     rd(cp, 0x0013DFE0, 16)),
        (0x0013EA70,     rd(cp, 0x0013EA70, 16)),
        (0x0013EAF8,     rd(cp, 0x0013EAF8, 16)),
        (0x0013F300,     rd(cp, 0x0013F300, 16)),
        (0x0013FBF0,     rd(cp, 0x0013FBF0, 16)),
        (0x00A9CD14,     rd(cp, 0x00A9CD14, 16)),
        (0x00A9F92A,     rd(cp, 0x00A9F92A, 16)),
        (0x00AA2894,     rd(cp, 0x00AA2894, 16)),
        (0x00AA2A04,     rd(cp, 0x00AA2A04, 16)),
        (0x00B397A0,     rd(cp, 0x00B397A0, 16)),
        (0x00115970,     b"\x00" * 16),
        (0x00115990,     b"\x00" * 16),
    ]
    for ga, gb in guards:
        assert rd(cp, ga, len(gb)) == gb, f"Guard stock mismatch at 0x{ga:08x}"
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps word 0x{va:08x}"

    audit_peer_cp_collisions(final_words, guards)

    # Emit canonical expected_words_rs_gyro_rtmd_cp_c2_v1.h and design JSON
    hx = lambda b: ", ".join(f"0x{x:02x}" for x in b)
    hdr_lines = [
        f"/* Generated by tools/builders/build_rs_gyro_rtmd_v1.py: {DESIGN}. Strictly volatile RAM-only (0 BKID, 0 NVRAM). */",
        f'#define WORDS_DESIGN "{DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in final_words:
        hdr_lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    hdr_lines += [
        "};",
        "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
        "static const struct ram_guard ram_guards[] = {",
    ]
    for ga, gb in guards:
        hdr_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {hx(gb)} }} }},")
    hdr_lines.append("};")

    hdr_path = WORK_DIR / f"expected_words_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf-8", newline="\n")

    doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "title": "Wave 46/49 Always-ON Open Gate RTMD Fix + Minimal-Crop 1.04x/1.06x RS-Only Gyro Warper + In-Camera Hardware Video Horizon Lock (+-10d/+-15d 11x11 DST Roll Warp)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 BKID writes, 0 NVRAM, 0 NAND, 0 appFw.so)",
        "generated_by": "tools/builders/build_rs_gyro_rtmd_v1.py",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT-DRV_RX_BASE} B inside dead SOLID UART shell ssdbg)",
        "ssdbg_safety_stub": f"0x{SSDBG_ENTRY_VA:08x}..0x{SSDBG_ENTRY_VA+8:08x} (ARM32 mov r0,#0; bx lr)",
        "control_mailbox": {
            "address": f"0x{RS_GYRO_CTRL_REG:08x}",
            "cache_line": "0x00115980..0x001159bf (SOLID BOOT Write-Back Cacheable RW; post-DMA sen_control_cache_cp(1, 0x00115980, 64))",
            "sentinel_mask": "0xffffff00",
            "sentinel_value": "0x52534700",
            "off_default": f"0x{RS_GYRO_OFF:08x} ('RSG0')",
            "mode_104x": f"0x{RS_GYRO_104:08x} ('RSG1', Q16=63015, Q12=0x10a4, 3.85% total crop)",
            "mode_106x": f"0x{RS_GYRO_106:08x} ('RSG2', Q16=61826, Q12=0x10f6, 5.66% total crop)",
            "mode_hlock_10d": f"0x{RS_GYRO_HL10:08x} ('RSG3', Q16=49648, Q12=0x151f, 1.32x crop, +-10.5d 16:9 / +-12.5d 3:2 HW roll lock)",
            "mode_hlock_15d": f"0x{RS_GYRO_HL15:08x} ('RSG4', Q16=44888, Q12=0x175c, 1.46x crop, +-15.5d 16:9 / +-18.5d 3:2 HW roll lock)",
            "hlock_iir_state": "0x00115984 (CP-internal Q8 centideg gravity IIR filter, same 64B cache line)",
        },
        "symbols": {k: f"0x{v:08x}" for k, v in sorted(syms.items())},
        "sites": [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    json_path = WORK_DIR / f"{DESIGN}.json"
    json_path.write_text(json.dumps(doc, indent=1) + "\n", encoding="utf-8", newline="\n")

    # Compile L16 & L17 AArch64 shared libraries with Issue #19 freestanding flags
    OUT_SO.mkdir(parents=True, exist_ok=True)
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    built_so: dict[int, tuple[Path, int, str]] = {}
    for lv in (16, 17):
        out_so = OUT_SO / f"libJit_c2_level{lv}_{DESIGN}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}",
            f'-DWORDS_H="{hdr_path.as_posix()}"',
            "readcheck.c", str(LIBSC_P), "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=_paths.HELPER_DIR, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        sha = audit_so_aarch64(out_so)
        sz = out_so.stat().st_size
        built_so[lv] = (out_so, sz, sha)
        print(f"  [L{lv} SO] {out_so.name}: {sz:5d} B (free {65520 - sz:5d} B) SHA256={sha}")

    # Dual-kit deployment + SHA-256 parity assertion
    targets = deploy_targets()
    hdr_sha = hashlib.sha256(hdr_path.read_bytes()).hexdigest()
    json_sha = hashlib.sha256(json_path.read_bytes()).hexdigest()
    for hlp_dir, c2_dir, des_dir in targets:
        dst_h = _paths.safe_copy2(hdr_path, hlp_dir / hdr_path.name)
        dst_j = _paths.safe_copy2(json_path, des_dir / json_path.name)
        assert hashlib.sha256(dst_h.read_bytes()).hexdigest() == hdr_sha
        assert hashlib.sha256(dst_j.read_bytes()).hexdigest() == json_sha
        for lv, (src_so, _, exp_sha) in built_so.items():
            dst_so = _paths.safe_copy2(src_so, c2_dir / src_so.name)
            assert hashlib.sha256(dst_so.read_bytes()).hexdigest() == exp_sha
        print(f"  [DEPLOY] -> {hlp_dir.parent}")

    print(f"  [PARITY] PASS ({len(targets)} kit tree(s) byte-identical; hdr SHA256={hdr_sha}, json SHA256={json_sha})")


if __name__ == "__main__":
    main()
