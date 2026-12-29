#!/usr/bin/env python3
r"""
test_uvc_guard.py — Assemble, Capstone-Audit, and ARMv7-R Emulate the Exact 12-Byte Thumb-2
                    USB-C Webcam (UVC) Guard (`*(u32*)(0x0165a894)` written by cpapp-b.bin
                    PID 0x414f @ 0x00358a20) covering PAL OG + FF 60p!

Clean-room CI safe: skips cleanly via unittest.skipUnless when local unpacked_201 firmware
kit or ARMv7-R oracle modules are absent. Never writes UVC_GUARD_PROOF.md into the repo
unless `--write-proof <path>` is explicitly passed.
"""
from __future__ import annotations

import argparse
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

STAGE_DIR = Path(__file__).resolve().parent
BUILD_ROOT = STAGE_DIR.parent
SRC_ASM = BUILD_ROOT / "src" / "w15_syncrc_stubs_uvc.S"


def _locate_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT", "").strip()
    if env_root:
        return Path(env_root).expanduser().resolve()
    for cand in (STAGE_DIR, *STAGE_DIR.parents, Path.cwd().resolve()):
        if (cand / "unpacked_201").is_dir() or (cand / "wave19_cp_oracle").is_dir():
            return cand.resolve()
    return BUILD_ROOT.parent


MOD_ROOT = _locate_mod_root()
PY = Path(sys.executable)
UNPACKED_ROOT = (
    Path(os.environ["A7CII_UNPACKED_DIR"]).expanduser().resolve()
    if os.environ.get("A7CII_UNPACKED_DIR", "").strip()
    else (MOD_ROOT / "unpacked_201")
)
CPAPP_PATH = UNPACKED_ROOT / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
CP_BASE = 0x00108000

# Real cpapp-b.bin cave & return addresses (Wave 15.1 Ver. 2.01)
RC4K_VA = 0x00C2F300
ASPECT_VA = 0x00C2F400
CP_RET_RC4K = 0x00C2F500  # sentinel return address for emulation
CP_RET_ASPECT = 0x00C2F510
UVC_FLAG_ADDR = 0x0165A894  # [0x0165a720 + 0x174], written by PID 0x414f @ 0x00358a20!
OG_MODE_REG = 0x00115780
FF60P_REG = 0x00117000

_HAS_CAPSTONE = importlib.util.find_spec("capstone") is not None
_HAS_ZIGLANG = importlib.util.find_spec("ziglang") is not None
_HAS_ORACLE = (MOD_ROOT / "wave19_cp_oracle" / "cp_oracle.py").is_file() and (
    MOD_ROOT / "wave19_cp_oracle" / "gate2e_0821" / "verify_gate2e_0821.py"
).is_file()
_HAS_LOCAL_KIT = CPAPP_PATH.is_file() and SRC_ASM.is_file() and _HAS_CAPSTONE and _HAS_ZIGLANG and _HAS_ORACLE


def run(cmd: list[str]) -> str:
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise AssertionError(f"Command failed (rc={r.returncode}): {cmd}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout


def assemble_variant(target_fr: int) -> tuple[bytes, bytes]:
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        obj = td / "stubs.o"
        elf = td / "stubs.elf"
        b_rc = td / "rc4k.bin"
        b_as = td / "aspect.bin"
        lds = td / "link.ld"
        lds.write_text(
            f"cp_ret_rc4k   = 0x{CP_RET_RC4K | 1:x};\n"
            f"cp_ret_aspect = 0x{CP_RET_ASPECT | 1:x};\n"
            "SECTIONS {\n"
            f"  .text.rc4k_w15 0x{RC4K_VA:x} : {{ *(.text.rc4k_w15) }}\n"
            f"  .text.aspect_w15 0x{ASPECT_VA:x} : {{ *(.text.aspect_w15) }}\n"
            "  /DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) }\n"
            "}\n",
            encoding="ascii",
        )
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "arm-freestanding-eabi", "-mcpu=cortex_r5", "-mthumb",
            f"-DW15_TARGET_FR={target_fr}",
            "-c", str(SRC_ASM), "-o", str(obj),
        ])
        run([str(PY), "-B", "-m", "ziglang", "ld.lld", "-T", str(lds), str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", "-j", ".text.rc4k_w15", str(elf), str(b_rc)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", "-j", ".text.aspect_w15", str(elf), str(b_as)])
        return b_rc.read_bytes(), b_as.read_bytes()


def audit_thumb2(code: bytes, base_va: int, name: str):
    import capstone as C

    md_thumb = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    insns = list(md_thumb.disasm(code, base_va))
    tot = sum(i.size for i in insns)
    assert tot == len(code), f"{name}: undecoded bytes {tot} != {len(code)}"
    # Verify ZERO non-stack ldrd/strd (Cortex-R5 alignment safety rule)
    for i in insns:
        if i.mnemonic.startswith(("ldrd", "strd")) and "sp" not in i.op_str:
            raise AssertionError(f"{name}: forbidden non-stack {i.mnemonic} {i.op_str} @ 0x{i.address:x}")
    # Locate the exact 12-byte UVC guard sequence: movw r1, #0xa894; movt r1, #0x165; ldr r0, [r1]; cbnz r0, ...
    guard_idx = None
    for idx in range(len(insns) - 3):
        a, b, c, d = insns[idx : idx + 4]
        if (
            a.mnemonic == "movw" and "r1, #0xa894" in a.op_str
            and b.mnemonic == "movt" and "r1, #0x165" in b.op_str
            and c.mnemonic == "ldr" and c.op_str == "r0, [r1]"
            and d.mnemonic == "cbnz" and d.op_str.startswith("r0, ")
        ):
            guard_bytes = a.size + b.size + c.size + d.size
            assert guard_bytes == 12, f"{name}: UVC guard is {guard_bytes} B, expected EXACT 12 B!"
            guard_idx = idx
            break
    assert guard_idx is not None, f"{name}: 12-byte UVC guard not found!"
    return insns, guard_idx


def emulate_suite(rc_code: bytes, as_code: bytes, target_fr: int, cpapp_bytes: bytes):
    """Execute REAL assembled ARMv7-R Thumb-2 bytes via ARMv7RStrictITSim (strict boot-MMU & IT semantics)."""
    for p in (MOD_ROOT / "wave19_cp_oracle", MOD_ROOT / "wave19_cp_oracle" / "gate2e_0821"):
        if str(p) not in sys.path:
            sys.path.insert(0, str(p))
    import cp_oracle as co  # type: ignore
    import verify_gate2e_0821 as v1  # type: ignore

    base_ram = bytearray(co.RAM_END - co.CP_BASE)
    base_ram[: len(cpapp_bytes)] = cpapp_bytes

    def run_rc4k(fr: int, og_reg: int, ff60_reg: int, uvc_flag: int, rec_mode_bits: int = 0) -> tuple[int, int]:
        ram = bytearray(base_ram)
        sim = v1.ARMv7RStrictITSim(ram)
        sim.write_bytes_raw(RC4K_VA, rc_code)
        sim.write_u32(OG_MODE_REG, og_reg)
        sim.write_u32(FF60P_REG, ff60_reg)
        sim.write_u32(UVC_FLAG_ADDR, uvc_flag)

        r6_base = 0x02621000
        r8_base = 0x02622000
        sub_obj = 0x02623000
        sim.write_u32(r6_base + 0x88, fr)
        sim.write_u32(r8_base + 0x0C, sub_obj)
        sim.write_u32(sub_obj + 0xB98, rec_mode_bits)

        sim.regs[6] = r6_base
        sim.regs[8] = r8_base
        sim.regs[13] = 0x0262F000
        sim.regs[15] = RC4K_VA
        sim.thumb = True

        for _ in range(500):
            if (sim.regs[15] & ~1) == CP_RET_RC4K:
                break
            sim.step()
        assert (sim.regs[15] & ~1) == CP_RET_RC4K, f"rc4k_w15 did not reach sentinel, pc=0x{sim.regs[15]:08x}"
        r0 = sim.regs[0]
        return (r0 & 0xFFFF, (r0 >> 16) & 0xFFFF)

    def run_aspect(
        fr: int, og_reg: int, ff60_reg: int, uvc_flag: int,
        is_apsc: int = 0, w_in: int = 16, h_in: int = 9,
    ) -> tuple[int, int]:
        ram = bytearray(base_ram)
        sim = v1.ARMv7RStrictITSim(ram)
        sim.write_bytes_raw(ASPECT_VA, as_code)
        sim.write_u32(OG_MODE_REG, og_reg)
        sim.write_u32(FF60P_REG, ff60_reg)
        sim.write_u32(UVC_FLAG_ADDR, uvc_flag)

        fp_base = 0x02621000
        r8_base = 0x02622000
        sub_obj = 0x02623000
        sp_base = 0x0262E000

        sim.write_bytes_raw(fp_base + 0x04, struct.pack("<B", is_apsc))
        sim.write_u32(fp_base + 0x88, fr)
        sim.write_u32(fp_base + 0x94, 3)  # 4K
        sim.write_u32(fp_base + 0x9C, 0)  # 16:9 Movie
        sim.write_u32(r8_base + 0x0C, sub_obj)
        sim.write_u32(sub_obj + 0xB98, 0)  # Normal movie
        sim.write_u32(sp_base + 0x1C, r8_base)
        sim.write_bytes_raw(sp_base + 0xC8, struct.pack("<HH", w_in, h_in))

        sim.regs[11] = fp_base
        sim.regs[10] = 0x12345678
        sim.regs[13] = sp_base
        sim.regs[15] = ASPECT_VA
        sim.thumb = True

        for _ in range(500):
            if (sim.regs[15] & ~1) == CP_RET_ASPECT:
                break
            sim.step()
        assert (sim.regs[15] & ~1) == CP_RET_ASPECT, f"aspect_w15 did not reach sentinel, pc=0x{sim.regs[15]:08x}"
        w_out, h_out = struct.unpack("<HH", sim.read_bytes_raw(sp_base + 0xC8, 4))
        assert sim.regs[2] == 0x12345678
        return (w_out, h_out)

    results = []
    cases = [
        ("PAL 25p OG 4K 3:2 (UVC OFF)", 2, 0x4F470001, 0, 0, (3840, 2560) if target_fr == 2 else (3840, 2160), (16, 9)),
        ("PAL 25p OG 6.9K 2.4:1 (UVC OFF)", 2, 0x4F470003, 0, 0, (6912, 2880) if target_fr == 2 else (3840, 2160), (128, 45) if target_fr == 2 else (16, 9)),
        ("PAL UVC 30p (Fr=2, UVC ON -> STOCK!)", 2, 0x4F470001, 0, 1, (3840, 2160), (16, 9)),
        ("PAL UVC 30p 2.4:1 (UVC ON -> STOCK!)", 2, 0x4F470003, 0, 1, (3840, 2160), (16, 9)),
        ("FF 60p Mode C 3:2 (UVC OFF)", 0, 0x4F470001, 0x46460002, 0, (3840, 2560), (16, 9)),
        ("FF 60p Mode C 2.4:1 (UVC OFF)", 0, 0x4F470001, 0x46460003, 0, (3840, 1600), (12, 5)),
        ("UVC 60p Mode C 3:2 (UVC ON -> STOCK!)", 0, 0x4F470001, 0x46460002, 1, (3840, 2160), (16, 9)),
        ("UVC 60p Mode C 2.4:1 (UVC ON -> STOCK!)", 0, 0x4F470001, 0x46460003, 1, (3840, 2160), (16, 9)),
        ("NTSC 24p OG 4K 3:2 (UVC OFF)", 3, 0x4F470001, 0, 0, (3840, 2560) if target_fr == 3 else (3840, 2160), (16, 9)),
        ("NTSC 24p OG (UVC ON -> STOCK!)", 3, 0x4F470001, 0, 1, (3840, 2160), (16, 9)),
    ]
    for name, fr, og, ff60, uvc, exp_rc, exp_asp in cases:
        got_rc = run_rc4k(fr, og, ff60, uvc)
        got_asp = run_aspect(fr, og, ff60, uvc)
        assert got_rc == exp_rc, f"[FR={target_fr}] {name}: rc4k got {got_rc}, want {exp_rc}"
        assert got_asp == exp_asp, f"[FR={target_fr}] {name}: aspect got {got_asp}, want {exp_asp}"
        results.append((name, fr, hex(og), hex(ff60), uvc, got_rc, got_asp))
    return results


def run_uvc_guard_verification(*, write_proof: Path | None = None) -> dict:
    import capstone as C

    md_thumb = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    cpapp = CPAPP_PATH.read_bytes()
    pid_insns = list(md_thumb.disasm(cpapp[0x00358A20 - CP_BASE : 0x00358A60 - CP_BASE], 0x00358A20))
    pid_lines = [f"0x{i.address:08x}: {i.bytes.hex():8s}  {i.mnemonic:8s} {i.op_str}" for i in pid_insns]
    assert any("0x174" in line for line in pid_lines), (
        "0x174 offset not found in PID 0x414f disassembly:\n" + "\n".join(pid_lines)
    )

    pal_rc, pal_as = assemble_variant(2)
    ntsc_rc, ntsc_as = assemble_variant(3)

    pal_rc_ins, pal_rc_gi = audit_thumb2(pal_rc, RC4K_VA, "PAL rc4k_w15")
    pal_as_ins, pal_as_gi = audit_thumb2(pal_as, ASPECT_VA, "PAL aspect_w15")
    audit_thumb2(ntsc_rc, RC4K_VA, "NTSC rc4k_w15")
    audit_thumb2(ntsc_as, ASPECT_VA, "NTSC aspect_w15")

    pal_res = emulate_suite(pal_rc, pal_as, target_fr=2, cpapp_bytes=cpapp)
    ntsc_res = emulate_suite(ntsc_rc, ntsc_as, target_fr=3, cpapp_bytes=cpapp)

    total_checks = (len(pal_res) + len(ntsc_res)) * 2
    if write_proof is not None:
        rc_guard_ins = pal_rc_ins[pal_rc_gi : pal_rc_gi + 4]
        as_guard_ins = pal_as_ins[pal_as_gi : pal_as_gi + 4]
        rc_guard_hex = b"".join(i.bytes for i in rc_guard_ins).hex()
        as_guard_hex = b"".join(i.bytes for i in as_guard_ins).hex()
        md_lines = [
            "# Wave 24 Proof: 12-Byte Thumb-2 USB-C Webcam (UVC) Guard for PAL Open Gate & FF 60p",
            "",
            "## 1. Root Cause & Verified Firmware Address (`cpapp-b.bin`, Ver. 2.01)",
            "",
            "- **Live UVC Active Flag:** `*(u32 *)(0x0165a894)` (`[0x0165a720 + 0x174]`), written by Sony `cpapp-b.bin` **PID `0x414f` (`0x00358a20`)**.",
            "",
            "### Disassembly Proof of `cpapp-b.bin` PID `0x414f` (`0x00358a20`)",
            "```arm",
            *pid_lines[:14],
            "```",
            "",
            "## 2. Exact 12-Byte Thumb-2 Guard Machine Code & Capstone Audit",
            f"- **`rc4k_w15` Guard Bytes (12 B exact):** `{rc_guard_hex}` (total stub: `{len(pal_rc)} B` PAL / `{len(ntsc_rc)} B` NTSC)",
            f"- **`aspect_w15` Guard Bytes (12 B exact):** `{as_guard_hex}` (total stub: `{len(pal_as)} B` PAL / `{len(ntsc_as)} B` NTSC)",
            "",
            f"## 3. Concrete ARMv7-R Thumb-2 Emulation Matrix (`ARMv7RStrictITSim`, `{total_checks}/{total_checks} PASS`)",
            "",
        ]
        write_proof.write_text("\n".join(md_lines) + "\n", encoding="utf-8", newline="\n")

    return {
        "pal_rc_bytes": len(pal_rc),
        "pal_as_bytes": len(pal_as),
        "ntsc_rc_bytes": len(ntsc_rc),
        "ntsc_as_bytes": len(ntsc_as),
        "total_checks": total_checks,
    }


class TestUVCGuard(unittest.TestCase):
    def test_uvc_guard_asm_source_present(self) -> None:
        self.assertTrue(SRC_ASM.is_file(), f"Missing UVC guard assembly source: {SRC_ASM}")

    @unittest.skipUnless(
        _HAS_LOCAL_KIT,
        "Local unpacked_201 cpapp-b.bin, wave19_cp_oracle, capstone, or ziglang not present (CI clean-room mode)",
    )
    def test_uvc_12byte_thumb2_guard_and_emulation(self) -> None:
        res = run_uvc_guard_verification(write_proof=None)
        self.assertEqual(res["total_checks"], 40)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("--write-proof", type=Path, default=None)
    known, rest = ap.parse_known_args(argv)
    if known.write_proof is not None:
        if not _HAS_LOCAL_KIT:
            raise SystemExit("Local firmware kit / oracle / ziglang / capstone required for --write-proof.")
        res = run_uvc_guard_verification(write_proof=known.write_proof)
        print(
            f"UVC 12-byte Thumb-2 guard verified ({res['total_checks']}/{res['total_checks']} PASS) "
            f"-> wrote {known.write_proof}"
        )
        return 0
    unittest.main(argv=[sys.argv[0], *rest], verbosity=2)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
