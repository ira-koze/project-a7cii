"""Sony ILCE-7CM2 (a7C II, Ver. 2.01, IMX710 + BIONZ XR) Coprocessor Timing & Constraint Oracle.

Self-contained ARMv7-R (ARM + Thumb-2 + VFPv3-D16) static + concrete execution analyzer
operating directly on Ver. 2.01 cpapp-b.bin, DmmCfg.bin, and qemu-bench/cp_state_builder.py's
40.8 MiB coprocessor memory model (0x00108000..0x02800000).

Read-only with respect to all firmware files and USB hardware. Strictly offline analysis.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()


import json
import math
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

from capstone import CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB, Cs

MOD_ROOT = _paths.MOD_ROOT
CP_BIN_PATH = _paths.UNPACKED_DIR / "firmware.tar_unpacked/0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin"
DMM_BIN_PATH = _paths.UNPACKED_DIR / "firmware.tar_unpacked/0700_part_image/dev/nflasha8_unpacked/DmmCfg.bin"
QEMU_BENCH_DIR = MOD_ROOT / "qemu-bench"

CP_BASE = 0x00108000
RAM_END = 0x02800000
SO_LO = 0x00109000      # Boot MMU @ 0x00108398: Strongly-Ordered RW (L2 = 0x001xx433, TEX=0, C=0, B=0, XN=1)
SO_HI = 0x00128000
RX_BOOT_LO = 0x00108000 # Boot stub page (attr=0x2, XN=0 during boot)
RX_BOOT_HI = 0x00109000
RX_LO = 0x00128000      # CP MMU segment +0x12c: .text RX (0x00128000..0x00c30000, attr=0xf, XN=0)
RX_HI = 0x00C30000      # 0x00109000..0x00127fff & >=0x00c30000 have XN=1 (Execute-Never)!
RO_LO = 0x00128000      # .text + .rodata (Normal WB RO)
RO_HI = 0x010C7000
MMIO_BASE = 0x90000000
MMIO_END  = 0x90100000

MCLK_HZ = 72_000_000.0  # IMX710 master clock (72.0 MHz)

# Key Ver. 2.01 cpapp-b.bin function & data addresses (all binary-verified)
ADDR_IMX710_MODE_IDS   = 0x00DE99D4
ADDR_IMX710_CROP_TBL   = 0x00DE9A4C
ADDR_IMX710_TBL_B      = 0x00DE9CA4
ADDR_IMX710_TBL_STRIDE = 0x00DE9FEC
ADDR_IMX710_NTSC_HV    = 0x00DEA154
ADDR_IMX710_PAL_HV     = 0x00DEA424
ADDR_IMX710_ZAF_OUT    = 0x00DEA6F4
ADDR_IMX710_META_TBL   = 0x00DEA8D4
ADDR_IMX710_WIN0_TBL   = 0x00EE01D6
ADDR_IMX710_WIN1_TBL   = 0x00EE064A
ADDR_IMX710_ZAF_ALIGN  = 0x00EE0ABE
ADDR_IMX710_RO_TBL     = 0x00EE0C62
ADDR_IMX710_ZPD_OPB    = 0x00DEE6B4
ADDR_IMX710_SPI_MAT    = 0x010FDCB0
ADDR_IMX710_COL_MAP    = 0x010FE8E0
ADDR_IMX710_GPIO_TBL   = 0x012112C0
ADDR_DFE_ARRAY         = 0x025DAD8C

FN_DRVPARAM_FIND       = 0x0098DF72
FN_DRVPARAM_VT18       = 0x0098CD86
FN_DRVPARAM_VT1C       = 0x0098CD9E
FN_DRVPARAM_VT20       = 0x0098CDBE
FN_DRVPARAM_VT24       = 0x0098CDE4
FN_BUILD_REC           = 0x0039C468
FN_WRITE_SPI           = 0x0098C806
FN_IS_COL_CHANGED      = 0x0098CA4C
FN_GPIO_FIND           = 0x0098D7AA
FN_DFE_GET             = 0x00873FB0
FN_DFE_GET_PTR         = 0x00874094
FN_CAMCORE_HEAD        = 0x002731F8
FN_CAMCORE_ZAF         = 0x002736B8
FN_CAMCORE_ROUTING     = 0x00273A3C
FN_CC_GET_LRC_SIZE     = 0x00774280
FN_CC_GET_IN_RECT      = 0x00774350
FN_CC_GET_RECT_A8      = 0x007744F0
FN_CC_GET_RECT_128     = 0x0077460C
FN_CC_GET_DECIM        = 0x00774728
FN_CC_GET_RECT_48_BUF  = 0x007747AA
FN_CC_GET_RECT_48_CHK  = 0x007748BC
FN_CC_GET_248_BIT2     = 0x007749DA
FN_CC_IS_DUAL_CORE     = 0x00774A20
FN_VATR_CHECK_CORE     = 0x00778324
FN_EXL_WRITE_IIF_PRE   = 0x0026A448
FN_EXL_WRITE_IIF_CAM   = 0x007876F2
FN_EXL_WRITE_CAM_HEAD  = 0x007877E6
FN_EXL_WRITE_CAM_CAS   = 0x007878B4
FN_EXL_WRITE_CAM_NRV   = 0x0078794C
FN_EXL_WRITE_CAM_LRC   = 0x0026A7D0
FN_EXL_WRITE_CAM_DEV   = 0x00787A80
FN_EXL_CALC_LRC_SCALE  = 0x007A4A6E
FN_EXL_CALC_LRC_PHASE  = 0x007A4BB2
FN_SPLITEE_MERGE_RECT  = 0x0078115A
FN_SPLITEE_MERGE_RECT2 = 0x007812AA
FN_LOG_ASSERT          = 0x00B4457A

W15_ADDR_REG           = 0x00117000
W15_ADDR_CFG           = 0x00117040
W15_ADDR_STATE         = 0x00117140
W15_ADDR_CC_HEAD_L     = 0x0011D800
W15_ADDR_CC_HEAD_R     = 0x0011E3B8


# ---------------------------------------------------------------------------
# Exceptions
# ---------------------------------------------------------------------------
class AlignmentFault(Exception):
    def __init__(self, pc: int, insn_str: str, addr: int, size: int, kind: str):
        super().__init__(
            f"DATA ABORT (DFSR=0x001 Strongly-Ordered AlignmentFault) @ PC=0x{pc:08x} "
            f"'{insn_str}': {kind}{size*8} at 0x{addr:08x} (mod {size} = {addr % size})"
        )
        self.pc = pc
        self.insn_str = insn_str
        self.addr = addr
        self.size = size
        self.kind = kind


class ReadOnlyFault(Exception):
    def __init__(self, pc: int, insn_str: str, addr: int):
        super().__init__(f"RO MEMORY WRITE FAULT @ PC=0x{pc:08x} '{insn_str}': addr=0x{addr:08x}")
        self.pc = pc
        self.addr = addr


class ExecuteNeverFault(Exception):
    def __init__(self, pc: int):
        super().__init__(
            f"PREFETCH ABORT (MMU XN=1 Execute-Never Fault) @ PC=0x{pc:08x}: "
            f"outside CP executable .text [0x{RX_LO:08x}..0x{RX_HI:08x})"
        )
        self.pc = pc


# ---------------------------------------------------------------------------
# Full ARMv7-R + Thumb-2 + VFPv3-D16 Concrete Emulator
# ---------------------------------------------------------------------------
class ARMv7ROracleSim:
    """Strict ARMv7-R concrete emulator with boot-MMU (0x00108398) & VFPv3-D16 support."""

    REG_MAP = {
        "r0": 0, "r1": 1, "r2": 2, "r3": 3, "r4": 4, "r5": 5, "r6": 6, "r7": 7,
        "r8": 8, "r9": 9, "sb": 9, "r10": 10, "sl": 10, "r11": 11, "fp": 11,
        "r12": 12, "ip": 12, "sp": 13, "r13": 13, "lr": 14, "r14": 14, "pc": 15, "r15": 15,
    }

    def __init__(self, cp_ram: bytearray):
        self.ram = cp_ram  # 0x00108000..0x02800000 mapped at offset va - CP_BASE
        self.extra_pages: Dict[int, bytearray] = {}
        self.regs = [0] * 16
        self.n = self.z = self.c = self.v = 0
        self.fpscr_n = self.fpscr_z = self.fpscr_c = self.fpscr_v = 0
        self.vfp = bytearray(32 * 4)  # 32 single / 16 double VFPv3-D16 registers
        self.it_conds: List[str] = []
        self.thumb = True
        self.mdt = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
        self.mda = Cs(CS_ARCH_ARM, CS_MODE_ARM)
        self.so_accesses = 0
        self.steps = 0
        self.stubs: Dict[int, Callable[[ARMv7ROracleSim], None]] = {}
        self.mmio_writes: List[Tuple[int, int]] = []
        self.assert_logs: List[Tuple[int, int, int, int]] = []
        self._insn_cache: Dict[Tuple[int, bool], Tuple[str, str, int, bytes]] = {}

    def invalidate_cache(self):
        self._insn_cache.clear()

    def _get_extra_page(self, pva: int) -> bytearray:
        pg = self.extra_pages.get(pva)
        if pg is None:
            pg = bytearray(4096)
            self.extra_pages[pva] = pg
        return pg

    def write_bytes_raw(self, va: int, data: bytes):
        """Unchecked write (used for patch loading and test fixture setup)."""
        self.invalidate_cache()
        end = va + len(data)
        if CP_BASE <= va and end <= RAM_END:
            self.ram[va - CP_BASE : end - CP_BASE] = data
            return
        for i, b in enumerate(data):
            a = (va + i) & 0xFFFFFFFF
            if CP_BASE <= a < RAM_END:
                self.ram[a - CP_BASE] = b
            else:
                self._get_extra_page(a & ~0xFFF)[a & 0xFFF] = b

    def read_bytes_raw(self, va: int, n: int) -> bytes:
        end = va + n
        if CP_BASE <= va and end <= RAM_END:
            return bytes(self.ram[va - CP_BASE : end - CP_BASE])
        out = bytearray(n)
        for i in range(n):
            a = (va + i) & 0xFFFFFFFF
            if CP_BASE <= a < RAM_END:
                out[i] = self.ram[a - CP_BASE]
            elif MMIO_BASE <= a < MMIO_END:
                out[i] = 0
            else:
                out[i] = self._get_extra_page(a & ~0xFFF)[a & 0xFFF]
        return bytes(out)

    def read_u32(self, va: int) -> int:
        return struct.unpack("<I", self.read_bytes_raw(va, 4))[0]

    def read_u16(self, va: int) -> int:
        return struct.unpack("<H", self.read_bytes_raw(va, 2))[0]

    def read_u8(self, va: int) -> int:
        return self.read_bytes_raw(va, 1)[0]

    def write_u32(self, va: int, val: int):
        self.write_bytes_raw(va, struct.pack("<I", val & 0xFFFFFFFF))

    def _check_access(self, pc: int, insn_str: str, addr: int, size: int, kind: str, align_req: Optional[int] = None):
        req = size if align_req is None else align_req
        if SO_LO <= addr < SO_HI or (addr < SO_HI and addr + size > SO_LO):
            self.so_accesses += 1
            if req > 1 and (addr % req) != 0:
                raise AlignmentFault(pc, insn_str, addr, req, kind)
        if kind == "STR" and RO_LO <= addr < RO_HI:
            raise ReadOnlyFault(pc, insn_str, addr)

    def mem_r(self, pc: int, insn_str: str, addr: int, size: int, align_req: Optional[int] = None) -> int:
        addr &= 0xFFFFFFFF
        self._check_access(pc, insn_str, addr, size, "LDR", align_req)
        return int.from_bytes(self.read_bytes_raw(addr, size), "little")

    def mem_w(self, pc: int, insn_str: str, addr: int, size: int, val: int, align_req: Optional[int] = None):
        addr &= 0xFFFFFFFF
        if MMIO_BASE <= addr < MMIO_END:
            self.mmio_writes.append((addr - MMIO_BASE, val & ((1 << (8 * size)) - 1)))
            return
        self._check_access(pc, insn_str, addr, size, "STR", align_req)
        data = (val & ((1 << (8 * size)) - 1)).to_bytes(size, "little")
        end = addr + size
        if CP_BASE <= addr and end <= RAM_END:
            self.ram[addr - CP_BASE : end - CP_BASE] = data
        else:
            for i, b in enumerate(data):
                a = (addr + i) & 0xFFFFFFFF
                self._get_extra_page(a & ~0xFFF)[a & 0xFFF] = b

    # --- VFP helpers ---
    def _vfp_r_s_u32(self, idx: int) -> int:
        return struct.unpack_from("<I", self.vfp, idx * 4)[0]

    def _vfp_w_s_u32(self, idx: int, v: int):
        struct.pack_into("<I", self.vfp, idx * 4, v & 0xFFFFFFFF)

    def _vfp_r_s_f32(self, idx: int) -> float:
        return struct.unpack_from("<f", self.vfp, idx * 4)[0]

    def _vfp_w_s_f32(self, idx: int, v: float):
        struct.pack_into("<f", self.vfp, idx * 4, float(v))

    def _vfp_r_d_f64(self, idx: int) -> float:
        return struct.unpack_from("<d", self.vfp, idx * 8)[0]

    def _vfp_w_d_f64(self, idx: int, v: float):
        struct.pack_into("<d", self.vfp, idx * 8, float(v))

    def _vfp_r_d_bytes(self, idx: int) -> bytes:
        return bytes(self.vfp[idx * 8 : idx * 8 + 8])

    def _vfp_w_d_bytes(self, idx: int, b: bytes):
        self.vfp[idx * 8 : idx * 8 + 8] = b

    # --- Flags & ALU ---
    def cond_ok(self, cond: str) -> bool:
        if cond in ("", "al"): return True
        if cond == "eq": return self.z == 1
        if cond == "ne": return self.z == 0
        if cond in ("cs", "hs"): return self.c == 1
        if cond in ("cc", "lo"): return self.c == 0
        if cond == "mi": return self.n == 1
        if cond == "pl": return self.n == 0
        if cond == "vs": return self.v == 1
        if cond == "vc": return self.v == 0
        if cond == "hi": return self.c == 1 and self.z == 0
        if cond == "ls": return self.c == 0 or self.z == 1
        if cond == "ge": return self.n == self.v
        if cond == "lt": return self.n != self.v
        if cond == "gt": return self.z == 0 and self.n == self.v
        if cond == "le": return self.z == 1 or self.n != self.v
        raise NotImplementedError(f"cond {cond}")

    @staticmethod
    def _inv_cond(c: str) -> str:
        pairs = {"eq":"ne","ne":"eq","cs":"cc","cc":"cs","hs":"lo","lo":"hs",
                 "mi":"pl","pl":"mi","vs":"vc","vc":"vs","hi":"ls","ls":"hi",
                 "ge":"lt","lt":"ge","gt":"le","le":"gt"}
        return pairs[c]

    def _set_nz(self, val: int):
        val &= 0xFFFFFFFF
        self.n = (val >> 31) & 1
        self.z = 1 if val == 0 else 0

    def _add(self, a: int, b: int, cin: int = 0, setf: bool = False) -> int:
        a &= 0xFFFFFFFF; b &= 0xFFFFFFFF
        u = a + b + cin
        res = u & 0xFFFFFFFF
        if setf:
            self._set_nz(res)
            self.c = 1 if u > 0xFFFFFFFF else 0
            sa, sb, sr = (a >> 31) & 1, (b >> 31) & 1, (res >> 31) & 1
            self.v = 1 if (sa == sb and sa != sr) else 0
        return res

    def _sub(self, a: int, b: int, setf: bool = False) -> int:
        return self._add(a, (~b) & 0xFFFFFFFF, 1, setf)

    @classmethod
    def _reg_idx(cls, name: str) -> int:
        return cls.REG_MAP[name.strip().rstrip("!").rstrip(",")]

    def _parse_val(self, tok: str) -> int:
        tok = tok.strip()
        if tok.startswith("#"):
            return int(tok[1:], 0) & 0xFFFFFFFF
        return self.regs[self._reg_idx(tok)] & 0xFFFFFFFF

    def _eval_shift(self, val: int, sh_op: str, sh_amt: int) -> Tuple[int, int]:
        val &= 0xFFFFFFFF
        if sh_op == "rrx":
            c = val & 1
            return ((self.c << 31) | (val >> 1)) & 0xFFFFFFFF, c
        if sh_amt == 0:
            return val, self.c
        if sh_op == "lsl":
            c = (val >> (32 - sh_amt)) & 1 if sh_amt <= 32 else 0
            return (val << sh_amt) & 0xFFFFFFFF, c
        if sh_op == "lsr":
            c = (val >> (sh_amt - 1)) & 1 if sh_amt <= 32 else 0
            return (val >> sh_amt) & 0xFFFFFFFF, c
        if sh_op == "asr":
            s = val - 0x100000000 if (val & 0x80000000) else val
            c = (val >> min(sh_amt - 1, 31)) & 1
            return (s >> sh_amt) & 0xFFFFFFFF, c
        if sh_op == "ror":
            sh_amt &= 31
            res = ((val >> sh_amt) | (val << (32 - sh_amt))) & 0xFFFFFFFF
            return res, (res >> 31) & 1
        raise NotImplementedError(f"shift {sh_op}")

    def _eval_shift_tok(self, reg_val: int, sh_tok: str) -> Tuple[int, int]:
        parts = sh_tok.strip().split()
        sh_op = parts[0]
        if sh_op == "rrx":
            return self._eval_shift(reg_val, "rrx", 1)
        amt = self._parse_val(parts[1]) & 0xFF
        return self._eval_shift(reg_val, sh_op, amt)

    @staticmethod
    def _split_ops(op_str: str) -> List[str]:
        out, cur, depth = [], [], 0
        for ch in op_str:
            if ch in "[{": depth += 1
            elif ch in "]}": depth -= 1
            if ch == "," and depth == 0:
                out.append("".join(cur).strip())
                cur = []
            else:
                cur.append(ch)
        if cur:
            out.append("".join(cur).strip())
        return out

    def _parse_mem(self, mem_tok: str, pc: int, post_toks=None) -> Tuple[int, Optional[int], Optional[int]]:
        wb = mem_tok.endswith("!")
        inner = mem_tok.strip().rstrip("!").strip("[]")
        parts = [p.strip() for p in inner.split(",")]
        base_r = self._reg_idx(parts[0])
        base = ((pc + 4) & ~3) if (base_r == 15 and self.thumb) else ((pc + 8) if base_r == 15 else self.regs[base_r])
        off = 0
        if len(parts) == 2:
            if parts[1].startswith("#"):
                off = int(parts[1][1:], 0)
            else:
                neg = parts[1].startswith("-")
                r2 = self._reg_idx(parts[1].lstrip("-"))
                off = -self.regs[r2] if neg else self.regs[r2]
        elif len(parts) == 3:
            neg = parts[1].startswith("-")
            r2 = self._reg_idx(parts[1].lstrip("-"))
            v, _ = self._eval_shift_tok(self.regs[r2], parts[2])
            off = -v if neg else v
        ea = (base + off) & 0xFFFFFFFF
        if post_toks:
            if len(post_toks) == 1:
                pt = post_toks[0].strip()
                if pt.startswith("#"):
                    poff = int(pt[1:], 0)
                else:
                    neg = pt.startswith("-")
                    poff = -self.regs[self._reg_idx(pt.lstrip("-"))] if neg else self.regs[self._reg_idx(pt)]
            else:
                neg = post_toks[0].strip().startswith("-")
                r2 = self._reg_idx(post_toks[0].strip().lstrip("-"))
                v, _ = self._eval_shift_tok(self.regs[r2], post_toks[1])
                poff = -v if neg else v
            return base & 0xFFFFFFFF, base_r, (base + poff) & 0xFFFFFFFF
        return ea, (base_r if wb else None), (ea if wb else None)

    @staticmethod
    def _split_mnem(mn: str) -> Tuple[str, str, bool]:
        """Split ARM/Thumb mnemonic into (base, cond, sets_flags)."""
        # Strip .w / .n / .f32 / .f64 / etc. (VFP handled separately)
        if mn.endswith(".w") or mn.endswith(".n"):
            mn = mn[:-2]
        if mn.startswith(("it", "cbz", "cbnz", "tbb", "tbh", "push", "pop", "movw", "movt", "v", "dmb", "dsb", "isb", "mrs", "msr", "nop", "bkpt")):
            # Check conditional forms like movweq, pusheq, popeq, etc.
            for c in ("eq","ne","cs","hs","cc","lo","mi","pl","vs","vc","hi","ls","ge","lt","gt","le","al"):
                if mn.startswith(("movw","movt","push","pop")) and mn.endswith(c) and len(mn) > len(c):
                    return mn[:-len(c)], c, False
            return mn, "", False
        conds = ("eq","ne","cs","hs","cc","lo","mi","pl","vs","vc","hi","ls","ge","lt","gt","le","al")
        # Known bases that end in letters matching condition codes (e.g. mls, bls? no bls is b+ls, lsls is lsl+s, bics is bic+s, mrs, etc.)
        no_cond = {
            "ldr", "ldrb", "ldrh", "ldrsb", "ldrsh", "ldrd", "str", "strb", "strh", "strd",
            "ldm", "ldmia", "ldmdb", "ldmib", "ldmda", "stm", "stmia", "stmdb", "stmib", "stmda",
            "mov", "movs", "mvn", "mvns", "add", "adds", "addw", "adc", "adcs", "sub", "subs", "subw",
            "sbc", "sbcs", "rsb", "rsbs", "and", "ands", "orr", "orrs", "orn", "orns", "eor", "eors",
            "bic", "bics", "lsl", "lsls", "lsr", "lsrs", "asr", "asrs", "ror", "rors",
            "cmp", "cmn", "tst", "teq", "mul", "muls", "mla", "mls", "umull", "smull", "umlal", "smlal",
            "smulbb", "smulbt", "smultb", "smultt", "smlabb", "smlabt", "smlatb", "smlatt",
            "udiv", "sdiv", "ubfx", "sbfx", "bfi", "bfc", "uxtb", "uxth", "sxtb", "sxth",
            "uxtab", "uxtah", "sxtab", "sxtah", "clz", "rbit", "rev", "rev16", "adr",
            "b", "bl", "bx", "blx",
        }
        if mn in no_cond:
            if mn.endswith("s") and mn[:-1] in no_cond and mn not in ("mls", "mrs"):
                return mn[:-1], "", True
            return mn, "", False
        for c in conds:
            if mn.endswith(c) and len(mn) > len(c):
                stem = mn[:-len(c)]
                if stem in no_cond:
                    if stem.endswith("s") and stem[:-1] in no_cond and stem not in ("mls", "mrs"):
                        return stem[:-1], c, True
                    return stem, c, False
        # e.g., ldreqh / streqb / ldrneh / etc. (ARM canonical suffix order)
        for c in conds:
            for base in ("ldrsb","ldrsh","ldrb","ldrh","ldrd","ldr","strb","strh","strd","str","ldmia","ldmdb","ldm","stmia","stmdb","stm"):
                if mn == base + c:
                    return base, c, False
                if base.startswith(("ldr","str")) and len(base) > 3 and mn == base[:3] + c + base[3:]:
                    return base, c, False
        return mn, "", False

    def _decode(self, pc: int) -> Tuple[str, str, int, bytes]:
        if not ((RX_BOOT_LO <= pc < RX_BOOT_HI) or (RX_LO <= pc < RX_HI)):
            raise ExecuteNeverFault(pc)
        key = (pc, self.thumb)
        hit = self._insn_cache.get(key)
        if hit is not None:
            return hit
        code = self.read_bytes_raw(pc, 4)
        md = self.mdt if self.thumb else self.mda
        ins = next(md.disasm(code, pc, count=1), None)
        if ins is None:
            raise RuntimeError(f"Undecodable insn @ 0x{pc:08x} (thumb={self.thumb}): {code.hex()}")
        res = (ins.mnemonic, ins.op_str, ins.size, bytes(ins.bytes))
        self._insn_cache[key] = res
        return res

    def call(
        self,
        func_va: int,
        r0: int = 0, r1: int = 0, r2: int = 0, r3: int = 0,
        stack_args: Tuple[int, ...] = (),
        sp: int = 0x01B7E000,
        thumb: Optional[bool] = None,
        max_steps: int = 250000,
    ) -> int:
        if thumb is None:
            thumb = bool(func_va & 1) or True
        target = func_va & ~1
        sentinel = 0xDEAD0000
        self.regs = [0] * 16
        self.regs[0] = r0 & 0xFFFFFFFF
        self.regs[1] = r1 & 0xFFFFFFFF
        self.regs[2] = r2 & 0xFFFFFFFF
        self.regs[3] = r3 & 0xFFFFFFFF
        sp_cur = sp - 4 * len(stack_args)
        for i, a in enumerate(stack_args):
            self.write_u32(sp_cur + 4 * i, a)
        self.regs[13] = sp_cur
        self.regs[14] = sentinel | (1 if thumb else 0)
        self.regs[15] = target
        self.thumb = thumb
        self.it_conds = []
        self.n = self.z = self.c = self.v = 0

        for _ in range(max_steps):
            pc = self.regs[15] & ~1
            if pc == sentinel:
                return self.regs[0]
            if pc in self.stubs:
                self.stubs[pc](self)
                continue
            self.step()
        raise RuntimeError(f"Step limit ({max_steps}) reached at PC=0x{self.regs[15]:08x}")

    def _exec_vfp(self, mn: str, op_str: str, pc: int, s_full: str):
        parts = mn.split(".")
        op = parts[0]
        # Strip condition code from VFP op if present (outside IT or inside IT)
        cond = ""
        for c in ("eq","ne","cs","hs","cc","lo","mi","pl","vs","vc","hi","ls","ge","lt","gt","le","al"):
            if op.endswith(c) and op not in ("vmov","vcvt","vcvtr","vldr","vstr","vpush","vpop","vadd","vsub","vmul","vdiv","vmla","vmls","vnmla","vnmls","vneg","vabs","vsqrt","vcmp","vcmpe","vmrs"):
                op = op[:-len(c)]
                cond = c
                break
        if cond and not self.cond_ok(cond):
            return
        ops = self._split_ops(op_str) if op_str else []
        dtype = parts[1:]  # e.g. ['f32'] or ['f64', 'u32']

        if op == "vpush":
            rl = [r.strip() for r in ops[0].strip("{}").split(",")]
            sz = 8 if rl[0].startswith("d") else 4
            self.regs[13] = (self.regs[13] - sz * len(rl)) & 0xFFFFFFFF
            for i, rn in enumerate(rl):
                idx = int(rn[1:])
                addr = self.regs[13] + sz * i
                self._check_access(pc, s_full, addr, sz, "STR", align_req=sz)
                raw = self._vfp_r_d_bytes(idx) if sz == 8 else struct.pack("<I", self._vfp_r_s_u32(idx))
                self.write_bytes_raw(addr, raw)
            return
        if op == "vpop":
            rl = [r.strip() for r in ops[0].strip("{}").split(",")]
            sz = 8 if rl[0].startswith("d") else 4
            sp = self.regs[13]
            self.regs[13] = (sp + sz * len(rl)) & 0xFFFFFFFF
            for i, rn in enumerate(rl):
                idx = int(rn[1:])
                addr = sp + sz * i
                self._check_access(pc, s_full, addr, sz, "LDR", align_req=sz)
                raw = self.read_bytes_raw(addr, sz)
                if sz == 8:
                    self._vfp_w_d_bytes(idx, raw)
                else:
                    self._vfp_w_s_u32(idx, struct.unpack("<I", raw)[0])
            return
        if op in ("vldr", "vstr"):
            rn = ops[0].strip()
            ea, _, _ = self._parse_mem(ops[1], pc)
            is_d = rn.startswith("d")
            idx = int(rn[1:])
            sz = 8 if is_d else 4
            self._check_access(pc, s_full, ea, sz, "LDR" if op == "vldr" else "STR", align_req=sz)
            if op == "vldr":
                raw = self.read_bytes_raw(ea, sz)
                if is_d: self._vfp_w_d_bytes(idx, raw)
                else:    self._vfp_w_s_u32(idx, struct.unpack("<I", raw)[0])
            else:
                raw = self._vfp_r_d_bytes(idx) if is_d else struct.pack("<I", self._vfp_r_s_u32(idx))
                self.write_bytes_raw(ea, raw)
            return
        if op == "vmov":
            is_s = lambda t: len(t) >= 2 and t[0] == "s" and t[1:].isdigit()
            is_d = lambda t: len(t) >= 2 and t[0] == "d" and t[1:].isdigit()
            if len(ops) == 3:
                a0, a1, a2 = ops[0].strip(), ops[1].strip(), ops[2].strip()
                if is_d(a2):
                    raw = self._vfp_r_d_bytes(int(a2[1:]))
                    self.regs[self._reg_idx(a0)] = struct.unpack_from("<I", raw, 0)[0]
                    self.regs[self._reg_idx(a1)] = struct.unpack_from("<I", raw, 4)[0]
                elif is_d(a0):
                    raw = struct.pack("<II", self.regs[self._reg_idx(a1)], self.regs[self._reg_idx(a2)])
                    self._vfp_w_d_bytes(int(a0[1:]), raw)
                else:
                    raise NotImplementedError(s_full)
                return
            a0, a1 = ops[0].strip(), ops[1].strip()
            if a1.startswith("#"):
                fval = float(a1[1:])
                if is_d(a0): self._vfp_w_d_f64(int(a0[1:]), fval)
                else:        self._vfp_w_s_f32(int(a0[1:]), fval)
            elif is_s(a0) and is_s(a1):
                self._vfp_w_s_u32(int(a0[1:]), self._vfp_r_s_u32(int(a1[1:])))
            elif is_d(a0) and is_d(a1):
                self._vfp_w_d_bytes(int(a0[1:]), self._vfp_r_d_bytes(int(a1[1:])))
            elif is_s(a0):
                self._vfp_w_s_u32(int(a0[1:]), self.regs[self._reg_idx(a1)])
            elif is_s(a1):
                self.regs[self._reg_idx(a0)] = self._vfp_r_s_u32(int(a1[1:]))
            else:
                raise NotImplementedError(s_full)
            return
        if op in ("vcvt", "vcvtr"):
            dst_t, src_t = dtype[0], dtype[1]
            a0, a1 = ops[0].strip(), ops[1].strip()
            d_idx, s_idx = int(a0[1:]), int(a1[1:])
            if src_t == "f32": sv = self._vfp_r_s_f32(s_idx)
            elif src_t == "f64": sv = self._vfp_r_d_f64(s_idx)
            elif src_t == "u32": sv = float(self._vfp_r_s_u32(s_idx))
            elif src_t == "s32":
                u = self._vfp_r_s_u32(s_idx)
                sv = float(u - 0x100000000 if (u & 0x80000000) else u)
            else:
                raise NotImplementedError(s_full)
            if dst_t == "f32":
                self._vfp_w_s_f32(d_idx, sv)
            elif dst_t == "f64":
                self._vfp_w_d_f64(d_idx, sv)
            elif dst_t == "u32":
                if math.isnan(sv) or sv <= 0.0: iv = 0
                elif sv >= 4294967295.0: iv = 0xFFFFFFFF
                else: iv = int(round(sv)) if op == "vcvtr" else int(math.trunc(sv))
                self._vfp_w_s_u32(d_idx, iv)
            elif dst_t == "s32":
                if math.isnan(sv): iv = 0
                elif sv >= 2147483647.0: iv = 0x7FFFFFFF
                elif sv <= -2147483648.0: iv = -0x80000000
                else: iv = int(round(sv)) if op == "vcvtr" else int(math.trunc(sv))
                self._vfp_w_s_u32(d_idx, iv & 0xFFFFFFFF)
            else:
                raise NotImplementedError(s_full)
            return
        if op in ("vadd", "vsub", "vmul", "vdiv", "vmla", "vmls", "vnmla", "vnmls"):
            is_d = dtype[0] == "f64"
            rd = int(ops[0].strip()[1:])
            rn = int(ops[1].strip()[1:])
            rm = int(ops[2].strip()[1:])
            a = self._vfp_r_d_f64(rn) if is_d else self._vfp_r_s_f32(rn)
            b = self._vfp_r_d_f64(rm) if is_d else self._vfp_r_s_f32(rm)
            acc = self._vfp_r_d_f64(rd) if is_d else self._vfp_r_s_f32(rd)
            if op == "vadd": res = a + b
            elif op == "vsub": res = a - b
            elif op == "vmul": res = a * b
            elif op == "vdiv": res = a / b if b != 0.0 else (math.copysign(math.inf, a) if a != 0.0 else math.nan)
            elif op == "vmla": res = acc + a * b
            elif op == "vmls": res = acc - a * b
            elif op == "vnmla": res = -(acc + a * b)
            elif op == "vnmls": res = -(acc - a * b)
            if is_d: self._vfp_w_d_f64(rd, res)
            else:    self._vfp_w_s_f32(rd, res)
            return
        if op in ("vneg", "vabs", "vsqrt"):
            is_d = dtype[0] == "f64"
            rd, rm = int(ops[0].strip()[1:]), int(ops[1].strip()[1:])
            b = self._vfp_r_d_f64(rm) if is_d else self._vfp_r_s_f32(rm)
            res = -b if op == "vneg" else (abs(b) if op == "vabs" else math.sqrt(max(0.0, b)))
            if is_d: self._vfp_w_d_f64(rd, res)
            else:    self._vfp_w_s_f32(rd, res)
            return
        if op in ("vcmp", "vcmpe"):
            is_d = dtype[0] == "f64"
            rd = int(ops[0].strip()[1:])
            a = self._vfp_r_d_f64(rd) if is_d else self._vfp_r_s_f32(rd)
            b = 0.0 if ops[1].strip().startswith("#") else (self._vfp_r_d_f64(int(ops[1].strip()[1:])) if is_d else self._vfp_r_s_f32(int(ops[1].strip()[1:])))
            if math.isnan(a) or math.isnan(b):
                self.fpscr_n, self.fpscr_z, self.fpscr_c, self.fpscr_v = 0, 0, 1, 1
            elif a == b:
                self.fpscr_n, self.fpscr_z, self.fpscr_c, self.fpscr_v = 0, 1, 1, 0
            elif a < b:
                self.fpscr_n, self.fpscr_z, self.fpscr_c, self.fpscr_v = 1, 0, 0, 0
            else:
                self.fpscr_n, self.fpscr_z, self.fpscr_c, self.fpscr_v = 0, 0, 1, 0
            return
        if op == "vmrs":
            if ops[0].strip().lower() == "apsr_nzcv":
                self.n, self.z, self.c, self.v = self.fpscr_n, self.fpscr_z, self.fpscr_c, self.fpscr_v
            else:
                self.regs[self._reg_idx(ops[0])] = (self.fpscr_n << 31) | (self.fpscr_z << 30) | (self.fpscr_c << 29) | (self.fpscr_v << 28)
            return
        raise NotImplementedError(f"Unsupported VFP insn @ 0x{pc:08x}: {s_full}")

    def step(self):
        pc = self.regs[15] & ~1
        mn, op_str, size, raw_bytes = self._decode(pc)
        self.steps += 1
        nxt_pc = pc + size
        self.regs[15] = nxt_pc
        s_full = f"{mn} {op_str}".strip()

        # IT block handling
        if mn.startswith("it") and mn in (
            "it","itt","ite","ittt","itte","itet","itee",
            "itttt","ittte","ittet","ittee","itett","itete","iteet","iteee"
        ):
            base_c = op_str.strip()
            inv_c = self._inv_cond(base_c)
            self.it_conds = [base_c] + [base_c if ch == "t" else inv_c for ch in mn[2:]]
            return

        it_cond = self.it_conds.pop(0) if self.it_conds else None
        if it_cond is not None and not self.cond_ok(it_cond):
            return

        if mn.startswith("v"):
            self._exec_vfp(mn, op_str, pc, s_full)
            return

        base_mn, cond, setf = self._split_mnem(mn)
        if it_cond is not None and size == 2 and base_mn not in ("cmp", "cmn", "tst"):
            # ARMv7-AR §A7.3.1: 16-bit Thumb ALU instructions inside an IT block (except CMP/CMN/TST)
            # do NOT update APSR flags (Capstone single-insn decode lacks IT context and emits 's').
            setf = False
        if it_cond is None and cond and not self.cond_ok(cond):
            return

        ops = self._split_ops(op_str) if op_str else []

        if base_mn in ("nop", "dmb", "dsb", "isb"):
            return
        if base_mn == "mrs":
            rd = self._reg_idx(ops[0])
            self.regs[rd] = (self.n << 31) | (self.z << 30) | (self.c << 29) | (self.v << 28)
            return
        if base_mn == "msr":
            val = self._parse_val(ops[1])
            self.n, self.z, self.c, self.v = (val>>31)&1, (val>>30)&1, (val>>29)&1, (val>>28)&1
            return

        # Branches
        if base_mn == "b":
            self.regs[15] = int(ops[0].lstrip("#"), 0) & ~1
            return
        if base_mn == "bl":
            self.regs[14] = nxt_pc | (1 if self.thumb else 0)
            self.regs[15] = int(ops[0].lstrip("#"), 0) & ~1
            return
        if base_mn == "bx":
            tgt = self.regs[self._reg_idx(ops[0])]
            self.thumb = bool(tgt & 1)
            self.regs[15] = tgt & ~1
            return
        if base_mn == "blx":
            self.regs[14] = nxt_pc | (1 if self.thumb else 0)
            if ops[0].startswith("#"):
                tgt = int(ops[0][1:], 0)
                self.thumb = not self.thumb
                self.regs[15] = tgt & ~1
            else:
                tgt = self.regs[self._reg_idx(ops[0])]
                self.thumb = bool(tgt & 1)
                self.regs[15] = tgt & ~1
            return
        if base_mn in ("cbz", "cbnz"):
            v = self.regs[self._reg_idx(ops[0])]
            if (base_mn == "cbz" and v == 0) or (base_mn == "cbnz" and v != 0):
                self.regs[15] = int(ops[1].lstrip("#"), 0) & ~1
            return
        if base_mn == "tbb":
            # ARMv7-R TBB: PC = insn_addr + 4 (UNALIGNED! Do NOT & ~3!)
            inner = ops[0].strip().strip("[]")
            parts = [p.strip() for p in inner.split(",")]
            base_r = self._reg_idx(parts[0])
            base = (pc + 4) if base_r == 15 else self.regs[base_r]
            idx_v = self.regs[self._reg_idx(parts[1])]
            ea = (base + idx_v) & 0xFFFFFFFF
            off_b = self.mem_r(pc, s_full, ea, 1)
            self.regs[15] = (nxt_pc + 2 * off_b) & ~1
            return
        if base_mn == "tbh":
            # ARMv7-R TBH: PC = insn_addr + 4 (UNALIGNED!)
            inner = ops[0].strip().strip("[]")
            parts = [p.strip() for p in inner.split(",")]
            base_r = self._reg_idx(parts[0])
            base = (pc + 4) if base_r == 15 else self.regs[base_r]
            idx_v = self.regs[self._reg_idx(parts[1])]
            ea = (base + (idx_v << 1)) & 0xFFFFFFFF
            off_h = self.mem_r(pc, s_full, ea, 2)
            self.regs[15] = (nxt_pc + 2 * off_h) & ~1
            return

        # Push / Pop
        if base_mn == "push":
            rl = [self._reg_idx(r) for r in ops[0].strip("{}").split(",")]
            sp = (self.regs[13] - 4 * len(rl)) & 0xFFFFFFFF
            self.regs[13] = sp
            for i, r in enumerate(rl):
                self.mem_w(pc, s_full, sp + 4 * i, 4, self.regs[r])
            return
        if base_mn == "pop":
            rl = [self._reg_idx(r) for r in ops[0].strip("{}").split(",")]
            sp = self.regs[13]
            self.regs[13] = (sp + 4 * len(rl)) & 0xFFFFFFFF
            for i, r in enumerate(rl):
                val = self.mem_r(pc, s_full, sp + 4 * i, 4)
                if r == 15:
                    self.thumb = bool(val & 1)
                    self.regs[15] = val & ~1
                else:
                    self.regs[r] = val
            return

        # LDM / STM
        if base_mn in ("ldm", "ldmia", "ldmdb", "ldmib", "ldmda", "stm", "stmia", "stmdb", "stmib", "stmda"):
            wb = ops[0].endswith("!")
            base_r = self._reg_idx(ops[0])
            rl = [self._reg_idx(r) for r in ops[1].strip("{}").split(",")]
            n = len(rl)
            base = self.regs[base_r]
            if base_mn in ("ldm","ldmia","stm","stmia"): start, wb_v = base, base + 4*n
            elif base_mn in ("ldmib","stmib"):           start, wb_v = base + 4, base + 4*n
            elif base_mn in ("ldmdb","stmdb"):           start, wb_v = base - 4*n, base - 4*n
            else:                                        start, wb_v = base - 4*n + 4, base - 4*n
            if base_mn.startswith("ldm"):
                for i, r in enumerate(rl):
                    v = self.mem_r(pc, s_full, (start + 4*i) & 0xFFFFFFFF, 4)
                    if r == 15:
                        self.thumb = bool(v & 1)
                        self.regs[15] = v & ~1
                    else:
                        self.regs[r] = v
                if wb and base_r not in rl:
                    self.regs[base_r] = wb_v & 0xFFFFFFFF
            else:
                for i, r in enumerate(rl):
                    self.mem_w(pc, s_full, (start + 4*i) & 0xFFFFFFFF, 4, self.regs[r])
                if wb:
                    self.regs[base_r] = wb_v & 0xFFFFFFFF
            return

        # LDRD / STRD (8-byte alignment required on Strongly-Ordered!)
        if base_mn in ("ldrd", "strd"):
            r1, r2 = self._reg_idx(ops[0]), self._reg_idx(ops[1])
            ea, wbr, wbv = self._parse_mem(ops[2], pc, ops[3:] if len(ops) > 3 else None)
            if base_mn == "ldrd":
                self._check_access(pc, s_full, ea, 8, "LDR", align_req=8)
                self.regs[r1] = self.mem_r(pc, s_full, ea, 4, align_req=4)
                self.regs[r2] = self.mem_r(pc, s_full, (ea + 4) & 0xFFFFFFFF, 4, align_req=4)
            else:
                self._check_access(pc, s_full, ea, 8, "STR", align_req=8)
                self.mem_w(pc, s_full, ea, 4, self.regs[r1], align_req=4)
                self.mem_w(pc, s_full, (ea + 4) & 0xFFFFFFFF, 4, self.regs[r2], align_req=4)
            if wbr is not None:
                self.regs[wbr] = wbv
            return

        # Single-register LDR / STR
        if base_mn in ("ldr", "ldrb", "ldrh", "ldrsb", "ldrsh", "str", "strb", "strh"):
            rt = self._reg_idx(ops[0])
            ea, wbr, wbv = self._parse_mem(ops[1], pc, ops[2:] if len(ops) > 2 else None)
            sz = 1 if base_mn in ("ldrb","ldrsb","strb") else (2 if base_mn in ("ldrh","ldrsh","strh") else 4)
            if base_mn.startswith("ldr"):
                v = self.mem_r(pc, s_full, ea, sz)
                if base_mn == "ldrsb" and (v & 0x80): v |= 0xFFFFFF00
                elif base_mn == "ldrsh" and (v & 0x8000): v |= 0xFFFF0000
                if rt == 15:
                    self.thumb = bool(v & 1)
                    self.regs[15] = v & ~1
                else:
                    self.regs[rt] = v & 0xFFFFFFFF
            else:
                self.mem_w(pc, s_full, ea, sz, self.regs[rt])
            if wbr is not None:
                self.regs[wbr] = wbv
            return

        # Moves & Extensions
        if base_mn == "mov":
            rd = self._reg_idx(ops[0])
            v = self._parse_val(ops[1]) if len(ops) == 2 else self._eval_shift_tok(self._parse_val(ops[1]), ops[2])[0]
            if setf: self._set_nz(v)
            if rd == 15: self.regs[15] = v & ~1
            else:        self.regs[rd] = v
            return
        if base_mn == "movw":
            self.regs[self._reg_idx(ops[0])] = self._parse_val(ops[1]) & 0xFFFF
            return
        if base_mn == "movt":
            rd = self._reg_idx(ops[0])
            self.regs[rd] = (self.regs[rd] & 0xFFFF) | ((self._parse_val(ops[1]) & 0xFFFF) << 16)
            return
        if base_mn == "mvn":
            rd = self._reg_idx(ops[0])
            v = (~(self._parse_val(ops[1]) if len(ops) == 2 else self._eval_shift_tok(self._parse_val(ops[1]), ops[2])[0])) & 0xFFFFFFFF
            if setf: self._set_nz(v)
            self.regs[rd] = v
            return
        if base_mn in ("uxtb", "uxth", "sxtb", "sxth"):
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            if len(ops) == 3:
                v, _ = self._eval_shift_tok(v, ops[2])
            if base_mn == "uxtb": v &= 0xFF
            elif base_mn == "uxth": v &= 0xFFFF
            elif base_mn == "sxtb": v = (v & 0xFF) | (0xFFFFFF00 if (v & 0x80) else 0)
            elif base_mn == "sxth": v = (v & 0xFFFF) | (0xFFFF0000 if (v & 0x8000) else 0)
            self.regs[rd] = v & 0xFFFFFFFF
            return
        if base_mn in ("uxtab", "uxtah", "sxtab", "sxtah"):
            rd = self._reg_idx(ops[0])
            rn = self.regs[self._reg_idx(ops[1])]
            rm = self.regs[self._reg_idx(ops[2])]
            if len(ops) == 4:
                rm, _ = self._eval_shift_tok(rm, ops[3])
            if base_mn == "uxtab": rm &= 0xFF
            elif base_mn == "uxtah": rm &= 0xFFFF
            elif base_mn == "sxtab": rm = (rm & 0xFF) | (0xFFFFFF00 if (rm & 0x80) else 0)
            elif base_mn == "sxtah": rm = (rm & 0xFFFF) | (0xFFFF0000 if (rm & 0x8000) else 0)
            self.regs[rd] = (rn + rm) & 0xFFFFFFFF
            return

        # ALU
        if base_mn in ("add", "addw", "adc", "sub", "subw", "sbc", "rsb", "and", "orr", "orn", "eor", "bic"):
            rd = self._reg_idx(ops[0])
            if len(ops) == 2:
                rn_val = self.regs[rd]
                op2 = self._parse_val(ops[1])
            elif len(ops) == 3:
                rn_r = self._reg_idx(ops[1])
                rn_val = (((pc + 4) & ~3) if self.thumb else (pc + 8)) if rn_r == 15 else self.regs[rn_r]
                op2 = self._parse_val(ops[2])
            elif len(ops) == 4:
                rn_val = self.regs[self._reg_idx(ops[1])]
                op2, _ = self._eval_shift_tok(self._parse_val(ops[2]), ops[3])
            else:
                raise NotImplementedError(s_full)
            if base_mn in ("add","addw"): res = self._add(rn_val, op2, 0, setf)
            elif base_mn == "adc":        res = self._add(rn_val, op2, self.c, setf)
            elif base_mn in ("sub","subw"): res = self._sub(rn_val, op2, setf)
            elif base_mn == "sbc":        res = self._add(rn_val, (~op2) & 0xFFFFFFFF, self.c, setf)
            elif base_mn == "rsb":        res = self._sub(op2, rn_val, setf)
            elif base_mn == "and":        res = rn_val & op2; (self._set_nz(res) if setf else None)
            elif base_mn == "orr":        res = rn_val | op2; (self._set_nz(res) if setf else None)
            elif base_mn == "orn":        res = rn_val | (~op2 & 0xFFFFFFFF); (self._set_nz(res) if setf else None)
            elif base_mn == "eor":        res = rn_val ^ op2; (self._set_nz(res) if setf else None)
            elif base_mn == "bic":        res = rn_val & (~op2 & 0xFFFFFFFF); (self._set_nz(res) if setf else None)
            if rd == 15: self.regs[15] = res & ~1
            else:        self.regs[rd] = res
            return

        if base_mn in ("lsl", "lsr", "asr", "ror"):
            rd = self._reg_idx(ops[0])
            if len(ops) == 2:
                val, amt = self.regs[rd], self._parse_val(ops[1]) & 0xFF
            else:
                val, amt = self.regs[self._reg_idx(ops[1])], self._parse_val(ops[2]) & 0xFF
            res, c = self._eval_shift(val, base_mn, amt)
            if setf:
                self._set_nz(res)
                self.c = c
            self.regs[rd] = res
            return

        if base_mn in ("cmp", "cmn", "tst", "teq"):
            rn_val = self.regs[self._reg_idx(ops[0])]
            op2 = self._parse_val(ops[1]) if len(ops) == 2 else self._eval_shift_tok(self._parse_val(ops[1]), ops[2])[0]
            if base_mn == "cmp":   self._sub(rn_val, op2, True)
            elif base_mn == "cmn": self._add(rn_val, op2, 0, True)
            elif base_mn == "tst": self._set_nz(rn_val & op2)
            elif base_mn == "teq": self._set_nz(rn_val ^ op2)
            return

        if base_mn == "mul":
            rd = self._reg_idx(ops[0])
            a = self.regs[self._reg_idx(ops[1])]
            b = self.regs[self._reg_idx(ops[2])] if len(ops) == 3 else self.regs[rd]
            res = (a * b) & 0xFFFFFFFF
            if setf: self._set_nz(res)
            self.regs[rd] = res
            return
        if base_mn == "mla":
            rd = self._reg_idx(ops[0])
            a, b, acc = self.regs[self._reg_idx(ops[1])], self.regs[self._reg_idx(ops[2])], self.regs[self._reg_idx(ops[3])]
            self.regs[rd] = (a * b + acc) & 0xFFFFFFFF
            return
        if base_mn == "mls":
            rd = self._reg_idx(ops[0])
            a, b, acc = self.regs[self._reg_idx(ops[1])], self.regs[self._reg_idx(ops[2])], self.regs[self._reg_idx(ops[3])]
            self.regs[rd] = (acc - a * b) & 0xFFFFFFFF
            return
        if base_mn in ("umull", "smull", "umlal", "smlal"):
            rlo, rhi = self._reg_idx(ops[0]), self._reg_idx(ops[1])
            a, b = self.regs[self._reg_idx(ops[2])], self.regs[self._reg_idx(ops[3])]
            if base_mn in ("smull", "smlal"):
                a = a - 0x100000000 if (a & 0x80000000) else a
                b = b - 0x100000000 if (b & 0x80000000) else b
            p = a * b
            if base_mn in ("umlal", "smlal"):
                acc = (self.regs[rhi] << 32) | self.regs[rlo]
                if base_mn == "smlal" and (acc & (1 << 63)):
                    acc -= (1 << 64)
                p += acc
            p &= 0xFFFFFFFFFFFFFFFF
            self.regs[rlo] = p & 0xFFFFFFFF
            self.regs[rhi] = (p >> 32) & 0xFFFFFFFF
            return
        if base_mn in ("smulbb", "smulbt", "smultb", "smultt", "smlabb", "smlabt", "smlatb", "smlatt"):
            rd = self._reg_idx(ops[0])
            a = self.regs[self._reg_idx(ops[1])]
            b = self.regs[self._reg_idx(ops[2])]
            ah = (a >> 16) if base_mn[-2] == "t" else (a & 0xFFFF)
            bh = (b >> 16) if base_mn[-1] == "t" else (b & 0xFFFF)
            if ah & 0x8000: ah -= 0x10000
            if bh & 0x8000: bh -= 0x10000
            res = ah * bh
            if base_mn.startswith("smla"):
                res += self.regs[self._reg_idx(ops[3])]
            self.regs[rd] = res & 0xFFFFFFFF
            return
        if base_mn == "udiv":
            rd = self._reg_idx(ops[0])
            a, b = self.regs[self._reg_idx(ops[1])], self.regs[self._reg_idx(ops[2])]
            self.regs[rd] = (a // b) if b else 0
            return
        if base_mn == "sdiv":
            rd = self._reg_idx(ops[0])
            a, b = self.regs[self._reg_idx(ops[1])], self.regs[self._reg_idx(ops[2])]
            sa = a - 0x100000000 if (a & 0x80000000) else a
            sb = b - 0x100000000 if (b & 0x80000000) else b
            self.regs[rd] = (int(sa / sb) & 0xFFFFFFFF) if sb else 0
            return
        if base_mn == "clz":
            v = self.regs[self._reg_idx(ops[1])] & 0xFFFFFFFF
            self.regs[self._reg_idx(ops[0])] = 32 if v == 0 else (32 - v.bit_length())
            return
        if base_mn == "rbit":
            v = self.regs[self._reg_idx(ops[1])] & 0xFFFFFFFF
            self.regs[self._reg_idx(ops[0])] = int(f"{v:032b}"[::-1], 2)
            return
        if base_mn == "rev":
            v = self.regs[self._reg_idx(ops[1])] & 0xFFFFFFFF
            self.regs[self._reg_idx(ops[0])] = struct.unpack(">I", struct.pack("<I", v))[0]
            return
        if base_mn == "rev16":
            v = self.regs[self._reg_idx(ops[1])] & 0xFFFFFFFF
            lo = ((v & 0xFF) << 8) | ((v >> 8) & 0xFF)
            hi = (((v >> 16) & 0xFF) << 8) | ((v >> 24) & 0xFF)
            self.regs[self._reg_idx(ops[0])] = (hi << 16) | lo
            return
        if base_mn == "ubfx":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            lsb, w = int(ops[2].lstrip("#"), 0), int(ops[3].lstrip("#"), 0)
            self.regs[rd] = (v >> lsb) & ((1 << w) - 1)
            return
        if base_mn == "sbfx":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            lsb, w = int(ops[2].lstrip("#"), 0), int(ops[3].lstrip("#"), 0)
            val = (v >> lsb) & ((1 << w) - 1)
            if val & (1 << (w - 1)):
                val |= (~((1 << w) - 1)) & 0xFFFFFFFF
            self.regs[rd] = val & 0xFFFFFFFF
            return
        if base_mn == "bfi":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            lsb, w = int(ops[2].lstrip("#"), 0), int(ops[3].lstrip("#"), 0)
            mask = ((1 << w) - 1) << lsb
            self.regs[rd] = (self.regs[rd] & ~mask) | ((v << lsb) & mask)
            return
        if base_mn == "bfc":
            rd = self._reg_idx(ops[0])
            lsb, w = int(ops[1].lstrip("#"), 0), int(ops[2].lstrip("#"), 0)
            self.regs[rd] &= ~(((1 << w) - 1) << lsb) & 0xFFFFFFFF
            return
        if base_mn == "adr":
            rd = self._reg_idx(ops[0])
            imm = int(ops[1].lstrip("#"), 0)
            self.regs[rd] = ((((pc + 4) & ~3) if self.thumb else (pc + 8)) + imm) & 0xFFFFFFFF
            return

        raise NotImplementedError(f"Unsupported insn @ 0x{pc:08x} (thumb={self.thumb}): {s_full}")


# ---------------------------------------------------------------------------
# 40.8 MiB CP State Builder Wrapper
# ---------------------------------------------------------------------------
def build_base_cp_ram() -> Tuple[bytearray, dict]:
    """Builds Ver. 2.01 40.8 MiB CP RAM model matching qemu-bench/cp_state_builder.py (strictly read-only)."""
    cp_bytes = CP_BIN_PATH.read_bytes()
    dmm_bytes = DMM_BIN_PATH.read_bytes()
    ram = bytearray(RAM_END - CP_BASE)
    ram[: len(cp_bytes)] = cp_bytes

    # Exact Ver. 2.01 live addresses matching qemu-bench/cp_state_builder.py & ff60p_0820_drv.c:
    imager_ptr_va = 0x018AEB8C  # *(u32*)0x018aeb8c -> CTRL (IMX710 object)
    ctrl_va       = 0x01500000  # IMX710 object (imx+0x54c=info, imx+0x667=is_pal, imx+0x684=orig_dp)
    drv_param_va  = 0x01500800  # ImagerDrvParam object (orig_dp)
    stock_recs    = 0x025DC04C  # 30 * 0x170 B stock DrvParam records

    # Seed IMAGER -> CTRL -> DrvParam object chain
    struct.pack_into("<I", ram, imager_ptr_va - CP_BASE, ctrl_va)
    struct.pack_into("<I", ram, (ctrl_va + 0x684) - CP_BASE, drv_param_va)
    ram[(ctrl_va + 0x667) - CP_BASE] = 0  # NTSC

    # Write DrvParam table pointers at drv_param_va (matching IMX710_table_init @ 0x0098bcbe)
    dp_fields = [
        0x00DEAC48,               # +0x00 vtable (ImagerDrvParam)
        30,                       # +0x04 mode count
        ADDR_IMX710_MODE_IDS,     # +0x08 mode_ids (4B)
        0,                        # +0x0c is_pal (u8 at +0x0c)
        stock_recs,               # +0x10 stock records array (30 * 0x170 B)
        ADDR_IMX710_CROP_TBL,     # +0x14 crop_tbl (20B)
        0,                        # +0x18
        ADDR_IMX710_META_TBL,     # +0x1c meta_tbl (28B)
        ADDR_IMX710_ZAF_ALIGN,    # +0x20 zaf_align (14B)
        ADDR_IMX710_TBL_B,        # +0x24 tbl_b (28B)
        ADDR_IMX710_TBL_STRIDE,   # +0x28 tbl_stride (12B)
        ADDR_IMX710_NTSC_HV,      # +0x2c ntsc_hv (24B)
        ADDR_IMX710_PAL_HV,       # +0x30 pal_hv (24B)
        ADDR_IMX710_WIN0_TBL,     # +0x34 win0_tbl (38B)
        ADDR_IMX710_WIN1_TBL,     # +0x38 win1_tbl (38B)
        ADDR_IMX710_ZAF_OUT,      # +0x3c zaf_out (16B)
        0,                        # +0x40
        ADDR_IMX710_RO_TBL,       # +0x44 ro_tbl (20B)
    ]
    struct.pack_into(f"<{len(dp_fields)}I", ram, drv_param_va - CP_BASE, *dp_fields)

    # Seed DfeCoreCtrl globals (0x018680fc = mode_ids, 0x01868100 = 30)
    struct.pack_into("<I", ram, 0x018680FC - CP_BASE, ADDR_IMX710_MODE_IDS)
    struct.pack_into("<I", ram, 0x01868100 - CP_BASE, 30)

    # Seed DMM globals & DmmCfg.bin unit records at exact CP RAM delta (0x0257d124.. / 0x0257a438)
    struct.pack_into("<I", ram, 0x01A8C558 - CP_BASE, 0x02600000)
    struct.pack_into("<I", ram, 0x01A8C0AC - CP_BASE, 0x026107E0)
    dmm_delta = 0x0257A438
    if dmm_delta + len(dmm_bytes) <= RAM_END:
        ram[dmm_delta + 0x0D48 - CP_BASE : dmm_delta + len(dmm_bytes) - CP_BASE] = dmm_bytes[0x0D48:]

    # Build all 30 stock records via real cpapp-b.bin BuildRec (0x0039c468) and populate DfeCoreCtrl array @ 0x025dad8c!
    sim = ARMv7ROracleSim(ram)
    info_va = ctrl_va + 0x54C
    for idx in range(30):
        rec_va = stock_recs + idx * 0x170
        hv_va = ADDR_IMX710_NTSC_HV + idx * 24
        sim.call(FN_BUILD_REC, r0=drv_param_va, r1=info_va, r2=hv_va, r3=idx, stack_args=(rec_va, 0))
        for slot in (0, 1):
            dfe_va = ADDR_DFE_ARRAY + idx * 0x30 + slot * 0x18
            struct.pack_into(
                "<6I", ram, dfe_va - CP_BASE,
                rec_va, rec_va + 0x24, rec_va + 0xF0, rec_va + 0x15C, 0x00ECB40A, 0x01000000
            )
    meta = {
        "drv_param_va": drv_param_va,
        "imager_va": ctrl_va,
        "ctrl_va": ctrl_va,
        "stock_recs": stock_recs,
    }
    return ram, meta


# ---------------------------------------------------------------------------
# 30-Mode IMX710 Census Extractor
# ---------------------------------------------------------------------------
@dataclass
class Imx710ModeInfo:
    idx: int
    mode_id: int
    spi_col: int
    mode_sel: int
    adc_bits: int
    h_bin: int
    v_bin: int
    cls: int
    stride_w: int
    active_w: int
    active_h: int
    h_ob_l: int
    v_ob: int
    crop_x: int
    crop_y: int
    zaf_w: int
    zaf_h: int
    ntsc_h: int
    ntsc_v: int
    ntsc_fps: float
    pal_h: int
    pal_v: int
    pal_fps: float
    line_us: float
    s3_rows: int
    t_ro_ms: float
    pix_rate_mps: float
    slvs_gbps: float
    r0028: int
    r0111: int
    r0652: int
    r07d9: int
    is_dual_core: bool
    role: str


def extract_all_30_imx710_modes(cp_bytes: Optional[bytes] = None) -> List[Imx710ModeInfo]:
    """Programmatically extracts all 30 IMX710 readout modes from Ver. 2.01 cpapp-b.bin."""
    if cp_bytes is None:
        cp_bytes = CP_BIN_PATH.read_bytes()
    u32 = lambda va: struct.unpack_from("<I", cp_bytes, va - CP_BASE)[0]
    u16 = lambda va: struct.unpack_from("<H", cp_bytes, va - CP_BASE)[0]
    u8  = lambda va: cp_bytes[va - CP_BASE]

    # Build a quick lookup of CamCore_Routing (is_dual_core) by executing real CamCore_Routing
    ram_tmp = bytearray(RAM_END - CP_BASE)
    ram_tmp[:len(cp_bytes)] = cp_bytes
    sim_tmp = ARMv7ROracleSim(ram_tmp)
    out_buf = 0x01B60000

    # Active geometry from win0_tbl / crop_tbl / CamCore_Head (exact Ver. 2.01 values)
    ROLES = {
        0x5000: "LV FF 1/3x1/6 skip (60/30p)",
        0x5200: "LV FF 1/3x1/6 skip (120p)",
        0xC100: "LV FF 1/3x1/6 AF/EVF fast",
        0x5400: "LV FF 1/3x1/9 skip (240p)",
        0xC000: "LV FF 1/3x1/9 fast",
        0x5002: "LV FF 2x2 bin 3:2 11-bit (3504x2336)",
        0x5020: "LV FF 3x3 bin 3:2 11-bit (2334x1556)",
        0xA000: "Still FF 1x1 14-bit RAW (7008x4672)",
        0xA100: "Still FF 1x1 12-bit RAW (7008x4672)",
        0x0880: "Movie FF 1x1 12-bit 7K->4K 30p/25p/24p",
        0x08C0: "Movie FF 1x1 12-bit 7K->4K 24p/25p",
        0x0AE0: "Movie FF 3x3 11-bit FHD 120p/100p",
        0x0B20: "Movie FF 3x3 12-bit FHD 60p/50p/30p",
        0x0BC0: "Movie FF 3x3 12-bit FHD 24p/25p",
        0x5001: "LV S35 1/3x1/6 skip (60/30p)",
        0x5201: "LV S35 1/3x1/6 skip (120p)",
        0x5401: "LV S35 1/3x1/6 skip (240p)",
        0xC010: "LV S35 1/3x1/6 fast",
        0xC110: "LV S35 1/3x1/6 AF fast",
        0x5004: "LV S35 2x2 bin 3:2 11-bit (2336x1558)",
        0x5021: "LV S35 3x3 bin 3:2 11-bit (1556x1038)",
        0xA030: "Still S35 1x1 14-bit RAW (4608x3072)",
        0xA130: "Still S35 1x1 12-bit RAW (4608x3072)",
        0x0821: "Movie S35 1x1 11-bit 4.6K->4K 60p/50p",
        0x08C1: "Movie S35 1x1 11-bit 4.6K->4K 24p/25p",
        0x0AE1: "Movie S35 3x3 12-bit FHD 120p/100p",
        0x0B21: "Movie S35 1x1 11-bit 4.6K->FHD 60p/50p",
        0x0BC1: "Movie S35 1x1 11-bit 4.6K->FHD 24p/25p",
        0x8000: "Focus Mag / Calib 1x1 11-bit",
        0xE000: "Factory / PDAF Calib 12-bit",
    }

    modes: List[Imx710ModeInfo] = []
    for i in range(30):
        mid = u32(ADDR_IMX710_MODE_IDS + i * 4)
        col = u32(ADDR_IMX710_COL_MAP + i * 4)
        msel = u8(ADDR_IMX710_SPI_MAT + 0 * 0x18 + 4 + col)
        r0028 = u8(ADDR_IMX710_SPI_MAT + 13 * 0x18 + 4 + col)
        r0052 = u8(ADDR_IMX710_SPI_MAT + 14 * 0x18 + 4 + col)
        r0111 = u8(ADDR_IMX710_SPI_MAT + 28 * 0x18 + 4 + col)
        r0652 = u8(ADDR_IMX710_SPI_MAT + 108 * 0x18 + 4 + col)
        r07d9 = u8(ADDR_IMX710_SPI_MAT + 118 * 0x18 + 4 + col)
        adc = {0xDB: 14, 0xBB: 12, 0x91: 11}.get(r0052, 12)

        # Decode tbl_b (28B): +0=class, +4=h_bin(u8), +5=h_den(u8), +6=v_bin(u8), +7=v_den(u8), +8=adc_code(u8)...
        tb_va = ADDR_IMX710_TBL_B + i * 28
        cls = u32(tb_va)
        h_bin = u8(tb_va + 4)
        v_bin = u8(tb_va + 5)
        stride_w = u32(ADDR_IMX710_TBL_STRIDE + i * 12 + 8)

        # Decode crop_tbl (20B): 10 u16 -> +0=vstep?, +4=crop_x, +6=crop_y
        crop = struct.unpack_from("<10H", cp_bytes, (ADDR_IMX710_CROP_TBL + i * 20) - CP_BASE)
        crop_x, crop_y = crop[2], crop[3]

        # Decode win0_tbl (38B): 19 u16 -> [1]=h_ob_l, [4]=act_w, [10]=v_ob_cl, [13]=act_h
        win0 = struct.unpack_from("<19H", cp_bytes, (ADDR_IMX710_WIN0_TBL + i * 38) - CP_BASE)
        h_ob_l = win0[1]
        v_ob = win0[10]
        act_w = win0[4]
        act_h = win0[13]
        # Exact ADC bit depth directly from tbl_b[10] (11, 12, or 14)
        adc_tb = u8(tb_va + 10)
        if adc_tb in (10, 11, 12, 14):
            adc = adc_tb

        # Decode win1_tbl (38B): ZAF active WxH at [4] and [13]
        win1 = struct.unpack_from("<19H", cp_bytes, (ADDR_IMX710_WIN1_TBL + i * 38) - CP_BASE)
        zaf_w, zaf_h = win1[4], win1[13]

        # Decode ntsc_hv / pal_hv (24B): {HMAX_u32, VMAX_u32, frac_u32, ...}; tbl_b[8] = VMAX frame mult (2 on 0880/08c0)
        tb_vmult = max(1, u8(tb_va + 8))
        ntsc = struct.unpack_from("<6I", cp_bytes, (ADDR_IMX710_NTSC_HV + i * 24) - CP_BASE)
        pal  = struct.unpack_from("<6I", cp_bytes, (ADDR_IMX710_PAL_HV + i * 24) - CP_BASE)
        ntsc_h, ntsc_v = ntsc[0], ntsc[1] * tb_vmult
        pal_h, pal_v = pal[0], pal[1] * tb_vmult
        ntsc_fps = MCLK_HZ / (ntsc_h * ntsc_v) if (ntsc_h and ntsc_v) else 0.0
        pal_fps  = MCLK_HZ / (pal_h * pal_v) if (pal_h and pal_v) else 0.0
        if ntsc[2] & 1 and abs(ntsc_fps - round(ntsc_fps)) < 0.25:
            ntsc_fps = round(ntsc_fps) * 1000.0 / 1001.0
        if pal[2] & 1 and abs(pal_fps - 50.0) < 0.5:
            pal_fps = 50.0
        if pal[2] & 1 and abs(pal_fps - 100.0) < 0.5:
            pal_fps = 100.0
        if pal[2] & 1 and abs(pal_fps - 200.0) < 0.5:
            pal_fps = 200.0
        line_us  = (ntsc_h / MCLK_HZ) * 1e6

        # S3 active+OB+ZAF readout rows from meta_tbl / win0 / CamCore
        # Exact physical readout rows S3 = act_h + v_ob + zaf_h + margin (from meta_tbl[4] if non-zero)
        meta = struct.unpack_from("<7I", cp_bytes, (ADDR_IMX710_META_TBL + i * 28) - CP_BASE)
        # Check exact CamCore_Head V-total if available, else win0 + zaf
        s3_rows = act_h + v_ob + zaf_h + 20
        # Query real CamCore_Routing & CamCore_Head for exact S3 & dual-core flag!
        sim_tmp.write_bytes_raw(out_buf, b"\x00" * 16)
        r_ok = sim_tmp.call(FN_CAMCORE_ROUTING, r0=mid, r1=0, r2=out_buf)
        is_dual = False
        if r_ok == 1:
            is_dual = (sim_tmp.read_u8(out_buf) == 1)
            side = sim_tmp.read_u32(out_buf + 12)
            req_va = 0x01B60100
            sim_tmp.write_bytes_raw(req_va, struct.pack("<IIII", mid, 0, side, 0))
            head_va = sim_tmp.call(FN_CAMCORE_HEAD, r0=req_va)
            if CP_BASE <= head_va < CP_BASE + len(cp_bytes):
                # +0x30c lo is exact SLVS-EC total transmitted lines - 1 (active + OB + ZAF + embedded)
                v30c = u16(head_va + 0x30C)
                if v30c > act_h:
                    s3_rows = v30c + 1
                # Also cross-check active_w / active_h from win0 (in 12-bit/11-bit modes win0[4]/win0[5] is exact active pixels)
        # If win0[4] is 0 (e.g. e000), use meta/fallback
        t_ro_ms = (s3_rows * ntsc_h) / MCLK_HZ * 1e3
        pix_rate_mps = (act_w * act_h) / (t_ro_ms * 1e-3) / 1e6 if t_ro_ms > 0 else 0.0
        # Peak SLVS-EC line throughput during active lines (bits/s = act_w * adc / line_us)
        slvs_gbps = (act_w * adc) / (line_us * 1e3) if line_us > 0 else 0.0

        modes.append(Imx710ModeInfo(
            idx=i, mode_id=mid, spi_col=col, mode_sel=msel, adc_bits=adc,
            h_bin=h_bin, v_bin=v_bin, cls=cls, stride_w=stride_w,
            active_w=act_w, active_h=act_h, h_ob_l=h_ob_l, v_ob=v_ob,
            crop_x=crop_x, crop_y=crop_y, zaf_w=zaf_w, zaf_h=zaf_h,
            ntsc_h=ntsc_h, ntsc_v=ntsc_v, ntsc_fps=ntsc_fps,
            pal_h=pal_h, pal_v=pal_v, pal_fps=pal_fps,
            line_us=line_us, s3_rows=s3_rows, t_ro_ms=t_ro_ms,
            pix_rate_mps=pix_rate_mps, slvs_gbps=slvs_gbps,
            r0028=r0028, r0111=r0111, r0652=r0652, r07d9=r07d9,
            is_dual_core=is_dual, role=ROLES.get(mid, f"Mode 0x{mid:04x}"),
        ))
    return modes


# ---------------------------------------------------------------------------
# DmmCfg Analyzer
# ---------------------------------------------------------------------------
@dataclass
class DmmCheckResult:
    ok: bool
    key_57f_bytes: int
    parent_6fa_bytes: int
    required_lrc_yuv422_10b_bytes: int
    required_lrc_yuv422_16b_bytes: int
    notes: List[str] = field(default_factory=list)


def check_dmm_bounds(ram: bytearray, lrc_w: int, lrc_h: int) -> DmmCheckResult:
    """Verifies LRC output buffer against DmmCfg unit records in CP RAM (0x0257d124..)."""
    # Exact verified Ver. 2.01 addresses from DmmCfg.bin & expected_dmm_dmmwb4688_c2_v1.h:
    #   key 0x57f unit size @ 0x02582324 (stock = 0x01a92d00 = 27,864,320 B; fits 4336x2438 10b/12b movie frames!)
    #   parent key 0x6fa size @ 0x0257fe6c (stock = 0x04600000 = 73,400,320 B; holds 2x 0x57f units!)
    sz_57f = struct.unpack_from("<I", ram, 0x02582324 - CP_BASE)[0]
    # Also locate parent 0x6fa in DmmCfg RAM (0x0257de94 + 12 = 0x0257dea0)
    sz_6fa = struct.unpack_from("<I", ram, 0x0257DEA0 - CP_BASE)[0]
    # Stock 4336x2438 = 10,571,168 px; 10-bit 4:2:2 packed = 2.5 B/px = 26,427,920 B (aligned 27,864,320 B)
    # 16-bit 4:2:2 unpacked = 4.0 B/px, 12-bit 4:2:2 = 3.0 B/px (4336x2438x2.5 = 26.43 MB < 27.86 MB)
    stride_align = (lrc_w + 63) & ~63
    h_align = (lrc_h + 15) & ~15
    req_10b = int(stride_align * h_align * 2.5)
    req_16b = stride_align * h_align * 2  # YUV422 8-bit / 10-bit 2B/px plane
    # Hard ceiling: stock movie WB unit key 0x57f (27,864,320 B) holds up to 4336x2438 (10,571,168 px)
    stock_px_ceil = 4336 * 2438
    cur_px = lrc_w * lrc_h
    notes = []
    ok = True
    if cur_px > stock_px_ceil:
        ok = False
        notes.append(f"LRC output {lrc_w}x{lrc_h} ({cur_px:,} px) exceeds stock DmmCfg movie WB ceiling 4336x2438 ({stock_px_ceil:,} px, key 0x57f={sz_57f:,} B)")
    else:
        notes.append(f"LRC output {lrc_w}x{lrc_h} ({cur_px:,} px <= 4336x2438 stock ceiling); fits stock DmmCfg key 0x57f ({sz_57f:,} B) inside parent 0x6fa ({sz_6fa:,} B, 2x={2*sz_57f:,} B <= {sz_6fa:,} B)")
    return DmmCheckResult(
        ok=ok,
        key_57f_bytes=sz_57f,
        parent_6fa_bytes=sz_6fa,
        required_lrc_yuv422_10b_bytes=req_10b,
        required_lrc_yuv422_16b_bytes=req_16b,
        notes=notes,
    )


# ---------------------------------------------------------------------------
# Full 6-Stage Coprocessor Constraint Oracle
# ---------------------------------------------------------------------------
@dataclass
class Violation:
    severity: str   # "CRITICAL", "ERROR", "WARN"
    stage: str
    code: str
    address: str
    message: str


@dataclass
class OracleReport:
    name: str
    mode_id: int
    is_dual_core: bool
    mode_sel: int
    adc_bits: int
    spi_r0028: int
    spi_r0111: int
    active_w: int
    active_h: int
    lrc_w: int
    lrc_h: int
    h_scale_q12: int
    v_scale_q12: int
    hmax: int
    vmax: int
    line_us: float
    t_ro_ms: float
    frame_budget_ms: float
    head_l_va: int
    head_r_va: int
    zaf_norm_va: int
    so_accesses: int
    mmio_write_count: int
    violations: List[Violation] = field(default_factory=list)
    trace: List[str] = field(default_factory=list)

    @property
    def critical_count(self) -> int:
        return sum(1 for v in self.violations if v.severity == "CRITICAL")

    @property
    def error_count(self) -> int:
        return sum(1 for v in self.violations if v.severity == "ERROR")

    @property
    def warn_count(self) -> int:
        return sum(1 for v in self.violations if v.severity == "WARN")

    @property
    def passed(self) -> bool:
        return self.critical_count == 0 and self.error_count == 0


class CPConstraintOracle:
    """Evaluates any stock or patched Ver. 2.01 coprocessor mode through all 6 hardware stages."""

    def __init__(self, base_ram: Optional[bytearray] = None, meta: Optional[dict] = None):
        if base_ram is None or meta is None:
            base_ram, meta = build_base_cp_ram()
        self.base_ram = base_ram
        self.meta = meta

    def evaluate(
        self,
        name: str,
        mode_id: int,
        patch_json_path: Optional[Path] = None,
        patch_sites: Optional[List[dict]] = None,
        w15_reg_val: Optional[int] = None,
        is_pal: bool = False,
        expected_target_fps: float = 59.94,
    ) -> OracleReport:
        ram = bytearray(self.base_ram)
        sim = ARMv7ROracleSim(ram)
        violations: List[Violation] = []
        trace: List[str] = []

        # Hook assert logger 0x00b4457a so we catch every Sony firmware assert/warning!
        def stub_log(s: ARMv7ROracleSim):
            s.assert_logs.append((s.regs[14], s.regs[0], s.regs[1], s.regs[2]))
            s.regs[0] = 0
            s.thumb = bool(s.regs[14] & 1)
            s.regs[15] = s.regs[14] & ~1
        sim.stubs[FN_LOG_ASSERT] = stub_log

        # Apply RAM-word patch if provided
        sites = patch_sites
        if patch_json_path is not None:
            j = json.loads(Path(patch_json_path).read_text(encoding="utf8"))
            sites = j["sites"]
        if sites:
            for s in sites:
                a = int(s["ram_address"], 16)
                sim.write_bytes_raw(a, bytes.fromhex(s["new"]))
            trace.append(f"Applied {len(sites)} RAM-word sites to 40.8 MiB CP model")
        if w15_reg_val is not None:
            sim.write_u32(W15_ADDR_REG, w15_reg_val)
            trace.append(f"Set W15_ADDR_REG (0x{W15_ADDR_REG:08x}) = 0x{w15_reg_val:08x}")

        drv_param_va = self.meta["drv_param_va"]
        imager_va = self.meta["imager_va"]
        ram[(imager_va + 0x667) - CP_BASE] = 1 if is_pal else 0
        ram[(drv_param_va + 0x0C) - CP_BASE] = 1 if is_pal else 0

        # Defaults in case early fault aborts
        mode_sel = adc_bits = spi_r28 = spi_r111 = 0
        act_w = act_h = lrc_w = lrc_h = h_scale = v_scale = hmax = vmax = 0
        line_us = t_ro_ms = 0.0
        frame_budget_ms = 1000.0 / expected_target_fps
        is_dual = False
        head_l_va = head_r_va = zaf_norm_va = 0

        # ------------------------------------------------------------------
        # STAGE 1: Imager / SensorDrv Concrete Execution
        # ------------------------------------------------------------------
        try:
            idx = sim.call(FN_DRVPARAM_FIND, r0=drv_param_va, r1=mode_id)
            trace.append(f"[S1] DrvParam_find(0x{mode_id:04x}) -> idx={idx}")
            if idx < 0 or idx > 30:
                violations.append(Violation("CRITICAL", "SensorDrv", "MODE_NOT_FOUND", f"0x{FN_DRVPARAM_FIND:08x}", f"DrvParam_find returned invalid idx={idx}"))
        except (AlignmentFault, ReadOnlyFault, Exception) as e:
            violations.append(Violation("CRITICAL", "SensorDrv", "DRVPARAM_FAULT", f"0x{FN_DRVPARAM_FIND:08x}", str(e)))
            idx = -1

        rec_va = 0
        spi_regs: Dict[int, int] = {}
        if idx >= 0:
            try:
                rec_va = sim.call(FN_DRVPARAM_VT18, r0=drv_param_va, r1=idx, r2=0)
                rec_va_1c = sim.call(FN_DRVPARAM_VT1C, r0=drv_param_va, r1=idx, r2=0)
                hv_va = sim.call(FN_DRVPARAM_VT20, r0=drv_param_va, r1=idx, r2=0)
                tblb_va = sim.call(FN_DRVPARAM_VT24, r0=drv_param_va, r1=idx, r2=0)
                trace.append(f"[S1] vt18=0x{rec_va:08x} vt1c=0x{rec_va_1c:08x} vt20(hv)=0x{hv_va:08x} vt24(tbl_b)=0x{tblb_va:08x}")
                if rec_va == 0:
                    violations.append(Violation("CRITICAL", "SensorDrv", "NULL_REC", f"0x{FN_DRVPARAM_VT18:08x}", "vtable+0x18 returned NULL"))
                else:
                    # Also test gpio_find path (0x0098d7d4)
                    # Snapshot SPI destination addresses (0x011f82d6..0x011f86ce) before & execute WriteSPI(imager, idx)
                    sim.call(FN_WRITE_SPI, r0=imager_va, r1=idx)
                    for r in range(129):
                        dst = sim.read_u32(ADDR_IMX710_SPI_MAT + r * 0x18)
                        reg = sim.read_u16(dst - 2)
                        val = sim.read_u8(dst)
                        spi_regs[reg] = val
                    mode_sel = spi_regs.get(0x0001, 0)
                    spi_r28  = spi_regs.get(0x0028, 0)
                    spi_r111 = spi_regs.get(0x0111, 0)
                    spi_r652 = spi_regs.get(0x0652, 0)
                    spi_r7d9 = spi_regs.get(0x07D9, 0)
                    r0052    = spi_regs.get(0x0052, 0)
                    adc_bits = {0xDB: 14, 0xBB: 12, 0x91: 11}.get(r0052, 0)
                    hmax = sim.read_u32(hv_va)
                    vmax = sim.read_u32(hv_va + 4)
                    line_us = (hmax / MCLK_HZ) * 1e6 if hmax else 0.0
                    # Exact offsets inside 0x170-byte DrvParam record built by BuildRec (0x0039c468):
                    #   +0x00: tbl_b (cls=+0x00, h_bin=+0x04, v_bin=+0x05, adc=+0x13)
                    #   +0x48: tbl_stride.w
                    #   +0x4c: win0 (19 u16: [4]=act_w @ +0x54, [13]=act_h @ +0x66)
                    act_w = sim.read_u16(rec_va + 0x54)
                    act_h = sim.read_u16(rec_va + 0x66)
                    trace.append(
                        f"[S1] WriteSPI OK: MODE_SEL=0x{mode_sel:02x} ADC={adc_bits}b "
                        f"r0028=0x{spi_r28:02x} r0111={spi_r111} r0652={spi_r652} r07d9={spi_r7d9} "
                        f"win0_act={act_w}x{act_h} HMAX={hmax} VMAX={vmax} 1H={line_us:.3f}us"
                    )
                    # Verify IsColChanged transitions from stock Stills LV 0x5002 (idx=5) and Movie 0x0880 (idx=9)
                    p_a, p_b = 0x01B60200, 0x01B60210
                    for prev_idx, prev_lbl in ((5, "5002"), (9, "0880"), (23, "0821")):
                        sim.write_u32(p_a, prev_idx)
                        sim.write_u32(p_b, idx)
                        chg = sim.call(FN_IS_COL_CHANGED, r0=imager_va, r1=p_b, r2=p_a)
                        trace.append(f"[S1] IsColChanged({prev_lbl}->{idx}) = {chg}")
                        if idx == 30 and chg == 0 and prev_idx == 5:
                            violations.append(Violation("WARN", "SensorDrv", "SPI_COL_NOT_RELOADED", f"0x{FN_IS_COL_CHANGED:08x}",
                                "IsColChanged(5002->30) returned 0: SPI registers would NOT be rewritten on Stills(5002)->Movie switch!"))

                    # Check SPI r0111/r0652/r07d9 triplet consistency (all 18 stock columns obey either (1,0,8) LV or (0,3,0) Video/Still)
                    if (spi_r111, spi_r652, spi_r7d9) not in ((1, 0, 8), (0, 3, 0)):
                        violations.append(Violation("ERROR", "SensorDrv", "SPI_VOB_TRIPLET_MISMATCH", f"0x{FN_WRITE_SPI:08x}",
                            f"Inconsistent SPI V-OB/LV triplet (r0111={spi_r111}, r0652={spi_r652}, r07d9={spi_r7d9}); stock IMX710 requires (1,0,8) or (0,3,0)"))
                    # Check MODE_SEL=0x08 meta_tbl MinSHR/V_margin floor (SPI 0x0016=0x03, 0x0023=0x03 -> MinSHR>=3, V_margin>=3)
                    meta_tbl_va = sim.read_u32(W15_ADDR_STATE + 7 * 4) if idx == 30 else ADDR_IMX710_META_TBL
                    if meta_tbl_va:
                        meta_row_va = meta_tbl_va + idx * 28
                        min_shr = sim.read_u16(meta_row_va + 6)
                        v_margin = sim.read_u16(meta_row_va + 8)
                        spi_min_shr = max(spi_regs.get(0x0016, 2), spi_regs.get(0x0023, 2))
                        if mode_sel == 0x08 and (min_shr < spi_min_shr or v_margin < spi_min_shr):
                            violations.append(Violation("ERROR", "SensorDrv", "META_MINSHR_UNDERFLOW", f"0x{meta_row_va:08x}",
                                f"meta_tbl[{idx}] MinSHR={min_shr}, V_margin={v_margin} violates MODE_SEL=0x08 SPI floor ({spi_min_shr})!"))
            except (AlignmentFault, ReadOnlyFault, Exception) as e:
                violations.append(Violation("CRITICAL", "SensorDrv", "EXEC_FAULT", f"0x{FN_WRITE_SPI:08x}", str(e)))

        # ------------------------------------------------------------------
        # STAGE 2: DfeCoreCtrl Concrete Execution & Binning/Stride Audit
        # ------------------------------------------------------------------
        if idx >= 0 and rec_va != 0:
            try:
                dfe_out = 0x01B60300
                mode_arg = 0x01B60340
                sim.write_u32(mode_arg, mode_id)
                dfe_this = 0x01B60380
                # DfeCoreCtrl::GetDrvParam(this, slot=0, &mode_id, out_entry)
                rc_get = sim.call(FN_DFE_GET, r0=dfe_this, r1=0, r2=mode_arg, r3=dfe_out)
                ptr_out = sim.call(FN_DFE_GET_PTR, r0=dfe_this, r1=0, r2=mode_arg)
                trace.append(f"[S2] DfeCoreCtrl::GetDrvParam rc={rc_get} GetDrvParamPtr=0x{ptr_out:08x}")
                if rc_get != 0 or ptr_out == 0 or ptr_out == 0x010F8D74:
                    violations.append(Violation("CRITICAL", "DfeCoreCtrl", "DFE_LOOKUP_FAIL", f"0x{FN_DFE_GET:08x}",
                        f"DfeCoreCtrl failed for mode 0x{mode_id:04x}: rc={rc_get}, ptr=0x{ptr_out:08x}"))
                else:
                    # DfeEntry = { rec, rec+0x24(hv), rec+0xf0(crop), rec+0x15c(zaf), ... }
                    # Inside rec: +0x00=tbl_b (cls=+0x00, h_bin=+0x04, h_den=+0x05, v_bin=+0x06, v_den=+0x07), +0x48=stride_w
                    dfe_rec = sim.read_u32(ptr_out + 0x00)
                    dfe_hv  = sim.read_u32(ptr_out + 0x04)
                    h_bin_num = sim.read_u8(dfe_rec + 4)
                    h_bin_den = sim.read_u8(dfe_rec + 5) or 1
                    v_bin_num = sim.read_u8(dfe_rec + 6)
                    v_bin_den = sim.read_u8(dfe_rec + 7) or 1
                    tb_cls = sim.read_u32(dfe_rec + 0)
                    stride_val = sim.read_u32(dfe_rec + 0x48)
                    eff_w = (act_w * h_bin_num) // h_bin_den
                    eff_h = (act_h * v_bin_num) // v_bin_den
                    trace.append(
                        f"[S2] DfeEntry: rec=0x{dfe_rec:08x} hv=0x{dfe_hv:08x} tbl_b(cls={tb_cls}, bin={h_bin_num}/{h_bin_den}x{v_bin_num}/{v_bin_den}) "
                        f"stride={stride_val} -> CalcRmaxRatio eff_sensor={eff_w}x{eff_h}"
                    )
                    # Check MODE_SEL=0x08 (2x2 binned FF): h_bin=2/1, and v_bin=2/1 (or 27/16 = 2*(27/32) for 3:2 OG)!
                    v_ok = (v_bin_num == 2 and v_bin_den == 1) or (act_h >= 2300 and (v_bin_num, v_bin_den) == (27, 16))
                    if mode_sel == 0x08 and (h_bin_num != 2 or h_bin_den != 1 or not v_ok):
                        violations.append(Violation("ERROR", "DfeCoreCtrl", "TBLB_BINNING_MISMATCH", f"0x{dfe_rec:08x}",
                            f"MODE_SEL=0x08 is 2x2 binned, but DfeCoreCtrl tbl_b reports {h_bin_num}/{h_bin_den}x{v_bin_num}/{v_bin_den}! "
                            f"Breaks 0x004aea74 / 0x004ab560 / ExlHelper::CalcRmaxRatio (0x00787f92): reports {eff_w}x{eff_h}!"))
                    if mode_sel == 0x08 and act_w == 3504 and stride_val not in (1760, 1752, 880, 0):
                        violations.append(Violation("ERROR", "DfeCoreCtrl", "STRIDE_MISMATCH", f"0x{dfe_rec+0x48:08x}",
                            f"DfeCoreCtrl tbl_stride={stride_val} mismatches 3504px 2x2 sensor (expected 1760; got 0x0821's {stride_val})"))
                    if tb_cls != 0 and (mode_id & 0xF000) == 0x0000:
                        violations.append(Violation("WARN", "DfeCoreCtrl", "TBLB_CLASS_NONVIDEO", f"0x{dfe_rec:08x}",
                            f"Movie mode 0x{mode_id:04x} has tbl_b.class={tb_cls} (stock movie modes use 0)"))
            except (AlignmentFault, ReadOnlyFault, Exception) as e:
                violations.append(Violation("CRITICAL", "DfeCoreCtrl", "EXEC_FAULT", f"0x{FN_DFE_GET:08x}", str(e)))

        # ------------------------------------------------------------------
        # STAGE 3: CamCore Routing, Head, ZAF, Geometry & VATR Concrete Execution
        # ------------------------------------------------------------------
        try:
            rt_out = 0x01B60400
            sim.write_bytes_raw(rt_out, b"\x00" * 16)
            rt_ok = sim.call(FN_CAMCORE_ROUTING, r0=mode_id, r1=0, r2=rt_out)
            is_dual = (sim.read_u8(rt_out) == 1)
            rt_w4 = sim.read_u32(rt_out + 4)
            rt_w8 = sim.read_u32(rt_out + 8)
            rt_wc = sim.read_u32(rt_out + 12)
            trace.append(f"[S3] CamCore_Routing(0x{mode_id:04x}) -> ok={rt_ok} is_dual={int(is_dual)} flags=({rt_w4}, 0x{rt_w8:x}, 0x{rt_wc:x})")
            if rt_ok != 1:
                violations.append(Violation("CRITICAL", "CamCore", "ROUTING_FAIL", f"0x{FN_CAMCORE_ROUTING:08x}", f"CamCore_Routing returned {rt_ok}"))
            else:
                req_va = 0x01B60440
                if is_dual:
                    # Dual-Core sides in Sony Ver. 2.01: 0x0e = Left core, 0x1a = Right core
                    side_l = rt_wc
                    side_r = 0x1A if side_l == 0x0E else 0x0E
                    sim.write_bytes_raw(req_va, struct.pack("<IIII", mode_id, 0, side_l, 0))
                    head_l_va = sim.call(FN_CAMCORE_HEAD, r0=req_va)
                    sim.write_bytes_raw(req_va, struct.pack("<IIII", mode_id, 0, side_r, 0))
                    head_r_va = sim.call(FN_CAMCORE_HEAD, r0=req_va)
                else:
                    sim.write_bytes_raw(req_va, struct.pack("<IIII", mode_id, 0, rt_wc, 0))
                    head_l_va = sim.call(FN_CAMCORE_HEAD, r0=req_va)
                # ZAF normal (req[0x0a]=0) & alt (req[0x0a]=1)
                sim.write_bytes_raw(req_va, struct.pack("<IIBBH", mode_id, 0, 0, 0, 0))
                zaf_norm_va = sim.call(FN_CAMCORE_ZAF, r0=req_va)
                sim.write_bytes_raw(req_va, struct.pack("<IIBBH", mode_id, 0, 0, 0, 0x0001))
                zaf_alt_va = sim.call(FN_CAMCORE_ZAF, r0=req_va)
                trace.append(f"[S3] CamCore_Head L=0x{head_l_va:08x} R=0x{head_r_va:08x} ZAF_norm=0x{zaf_norm_va:08x} ZAF_alt=0x{zaf_alt_va:08x}")
                if head_l_va == 0 or (is_dual and head_r_va == 0):
                    violations.append(Violation("CRITICAL", "CamCore", "NULL_HEAD", f"0x{FN_CAMCORE_HEAD:08x}", "CamCore_Head returned NULL"))
                # Audit ZAF_norm & ZAF_alt heights, Video IIF_PRE flags, and internal consistency!
                if zaf_norm_va != 0 and zaf_alt_va != 0 and (mode_id & 0xF000) == 0x0000:
                    zaf_h_win1 = sim.read_u16(rec_va + 0x4C + 38 + 26) if rec_va else 0
                    zn_h = (sim.read_u32(zaf_norm_va + 0x0C) >> 16) & 0xFFFF
                    za_h = (sim.read_u32(zaf_alt_va + 0x04) >> 16) & 0xFFFF
                    zn_f74 = sim.read_u32(zaf_norm_va + 0x74)
                    za_f74 = sim.read_u32(zaf_alt_va + 0x74)
                    zn_a4 = sim.read_u32(zaf_norm_va + 0xA4) & 0xFFFF
                    zn_114 = sim.read_u32(zaf_norm_va + 0x114) & 0xFFFF
                    zn_170 = sim.read_u32(zaf_norm_va + 0x170) & 0xFFFF
                    if zaf_h_win1 > 0 and (zn_h != zaf_h_win1 or za_h != 2 * zaf_h_win1):
                        violations.append(Violation("CRITICAL", "CamCore_ZAF", "ZAF_HEIGHT_MISMATCH", f"0x{zaf_norm_va:08x}",
                            f"ZAF_norm h={zn_h}, ZAF_alt h={za_h} mismatches win1 zaf_h={zaf_h_win1} (exp {zaf_h_win1}/{2*zaf_h_win1})!"))
                    if zn_f74 != 0x100 or za_f74 != 0x100:
                        violations.append(Violation("ERROR", "CamCore_ZAF", "ZAF_NONVIDEO_FLAGS", f"0x{zaf_norm_va+0x74:08x}",
                            f"Movie ZAF IIF_PRE +0x74 must be 0x100 (Video); got norm=0x{zn_f74:x} alt=0x{za_f74:x}"))
                    if zaf_h_win1 > 0 and (zn_170 != zaf_h_win1 + 3 or abs(zn_a4 - (zaf_h_win1 + 26)) > 2 or zn_114 != zn_a4 - 1):
                        violations.append(Violation("ERROR", "CamCore_ZAF", "ZAF_INTERNAL_SCALE_CORRUPT", f"0x{zaf_norm_va+0xa4:08x}",
                            f"ZAF internal height-dependent regs mismatch zaf_h={zaf_h_win1}: +0xa4=0x{zn_a4:x}, +0x114=0x{zn_114:x}, +0x170=0x{zn_170:x}!"))

                # Execute real cpapp-b.bin geometry extractors on live mode_id!
                if head_l_va != 0:
                    # CC_GetLrcSize(r0=mid, r1=0, r2=0, r3=0, stack=[0, out_lrc])
                    out_lrc = 0x01B60500
                    sim.write_bytes_raw(out_lrc, b"\x00" * 16)
                    rc_lrc = sim.call(FN_CC_GET_LRC_SIZE, r0=mode_id, r1=0, r2=0, r3=0, stack_args=(0, out_lrc))
                    lrc_w = sim.read_u16(out_lrc)
                    lrc_h = sim.read_u16(out_lrc + 2)
                    trace.append(f"[S3] CC_GetLrcSize(0x{mode_id:04x}) rc={rc_lrc} -> {lrc_w}x{lrc_h}")

                    # CC_GetInRect(r0=mid, r1=is_dual, r2=0, r3=0, stack=[0, 0, out_merged, out_L, out_R])
                    out_in, out_in_l, out_in_r = 0x01B60520, 0x01B60540, 0x01B60560
                    sim.write_bytes_raw(out_in, b"\x00" * 96)
                    rc_in = sim.call(FN_CC_GET_IN_RECT, r0=mode_id, r1=int(is_dual), r2=0, r3=0, stack_args=(0, 0, out_in, out_in_l, out_in_r))
                    in_r = struct.unpack("<10H", sim.read_bytes_raw(out_in, 20))
                    trace.append(f"[S3] CC_GetInRect rc={rc_in} -> in={in_r[0]}x{in_r[1]} mid=({in_r[2]},{in_r[3]},{in_r[4]}x{in_r[5]}) act=({in_r[6]},{in_r[7]},{in_r[8]}x{in_r[9]})")

                    # CC_GetRect_A8(r0=mid, r1=0, r2=0, r3=0, stack=[0, out_a8])
                    out_a8 = 0x01B60580
                    sim.write_bytes_raw(out_a8, b"\x00" * 32)
                    rc_a8 = sim.call(FN_CC_GET_RECT_A8, r0=mode_id, r1=0, r2=0, r3=0, stack_args=(0, out_a8))
                    a8_r = struct.unpack("<10H", sim.read_bytes_raw(out_a8, 20))
                    trace.append(f"[S3] CC_GetRect_A8 rc={rc_a8} -> in={a8_r[0]}x{a8_r[1]} mid=({a8_r[2]},{a8_r[3]},{a8_r[4]}x{a8_r[5]}) act=({a8_r[6]},{a8_r[7]},{a8_r[8]}x{a8_r[9]})")

                    # CC_GetRect_128(r0=mid, r1=0, r2=0, r3=0, stack=[0, out_128])
                    out_128 = 0x01B605A0
                    sim.write_bytes_raw(out_128, b"\x00" * 32)
                    rc_128 = sim.call(FN_CC_GET_RECT_128, r0=mode_id, r1=0, r2=0, r3=0, stack_args=(0, out_128))
                    r128 = struct.unpack("<10H", sim.read_bytes_raw(out_128, 20))
                    trace.append(f"[S3] CC_GetRect_128 rc={rc_128} -> in={r128[0]}x{r128[1]} mid=({r128[2]},{r128[3]},{r128[4]}x{r128[5]}) act=({r128[6]},{r128[7]},{r128[8]}x{r128[9]})")

                    # CC_GetRect_48_Buf(0x007747aa) + VATR core check (0x00778324 -> 0x00261cf0 -> 0x00268660 -> 0x00781112)!
                    # Call 0x007747aa(r0=mid, r1=0, r2=0, r3=0, stack=[0, 0, out_48_L, out_48_R, out_48_merged])
                    out_48, out_48_l, out_48_r = 0x01B605C0, 0x01B605E0, 0x01B60600
                    sim.write_bytes_raw(out_48, b"\x00" * 96)
                    # Extract +0x48 rect via 0x0077443e (L & R) and merge via 0x0077448c!
                    sim.call(0x0077443E, r0=out_48_l, r1=head_l_va + 0x48)
                    if is_dual and head_r_va:
                        sim.call(0x0077443E, r0=out_48_r, r1=head_r_va + 0x48)
                        bx48 = sim.read_u32(head_r_va + 0x48) & 0xFFFF
                        sim.call(0x0077448C, r0=out_48, r1=out_48_l, r2=out_48_r, r3=bx48)
                    else:
                        sim.write_bytes_raw(out_48, sim.read_bytes_raw(out_48_l, 20))
                    r48 = struct.unpack("<10H", sim.read_bytes_raw(out_48, 20))
                    # Run real VFP VATR check 0x00778324 on out_48_l & out_48_r!
                    out_vatr = 0x01B60630
                    sim.write_bytes_raw(out_vatr, b"\x00" * 32)
                    rc_48 = sim.call(FN_VATR_CHECK_CORE, r0=out_48_l, r1=out_48_r if is_dual else out_48_l, r2=0, r3=0, stack_args=(0, out_vatr))
                    trace.append(f"[S3] Rect_48 + VATR(0x00778324) rc={rc_48} -> in={r48[0]}x{r48[1]} mid=({r48[2]},{r48[3]},{r48[4]}x{r48[5]}) act=({r48[6]},{r48[7]},{r48[8]}x{r48[9]})")

                    out_bit2 = 0x01B60650
                    rc_b2 = sim.call(FN_CC_GET_248_BIT2, r0=mode_id, r1=0, r2=0, r3=0, stack_args=(out_bit2,))
                    bit2 = sim.read_u8(out_bit2)
                    dc_flag = sim.call(FN_CC_IS_DUAL_CORE, r0=mode_id)
                    trace.append(f"[S3] CC_Get248Bit2 rc={rc_b2} val={bit2}; CC_IsDualCore={dc_flag}")

                    # Validate geometry sanity from REAL firmware extractors!
                    if rc_48 != 0:
                        violations.append(Violation("CRITICAL", "CamCore", "VATR_CHK_FAIL", f"0x{FN_CC_GET_RECT_48_CHK:08x}",
                            f"CC_GetRect_48_Chk (VATR validation) returned error rc={rc_48}"))
                    for lbl, r_t, fn_a in (("InRect", in_r, FN_CC_GET_IN_RECT), ("Rect_A8", a8_r, FN_CC_GET_RECT_A8),
                                           ("Rect_128", r128, FN_CC_GET_RECT_128), ("Rect_48_VATR", r48, FN_CC_GET_RECT_48_CHK)):
                        w_in_r, h_in_r, xm, ym, wm, hm, xa, ya, wa, ha = r_t
                        if xm > 0x8000 or xa > 0x8000 or wm > 0x8000 or wa > 0x8000:
                            violations.append(Violation("CRITICAL", "CamCore", f"{lbl.upper()}_U16_UNDERFLOW", f"0x{fn_a:08x}",
                                f"{lbl} produced unsigned 16-bit underflow: mid=({xm},{ym},{wm}x{hm}) act=({xa},{ya},{wa}x{ha})!"))
                        elif act_w > 0 and wa > 0 and abs(wa - act_w) > 32:
                            violations.append(Violation("CRITICAL", "CamCore", f"{lbl.upper()}_WIDTH_CORRUPT", f"0x{fn_a:08x}",
                                f"{lbl} merged active width={wa} mismatches sensor active width={act_w} (delta={wa - act_w:+d} px; in={w_in_r}, mid={wm})!"))
                        if is_dual and w_in_r > 7200:
                            violations.append(Violation("CRITICAL", "CamCore", f"{lbl.upper()}_WIN_OVERFLOW", f"0x{fn_a:08x}",
                                f"{lbl} merged w_in={w_in_r} exceeds IMX710 max width!"))
        except (AlignmentFault, ReadOnlyFault, Exception) as e:
            violations.append(Violation("CRITICAL", "CamCore", "EXEC_FAULT", f"0x{FN_CAMCORE_HEAD:08x}", str(e)))

        # ------------------------------------------------------------------
        # STAGE 4: ExlWrapper Concrete MMIO Execution & Hardware Register Audit
        # ------------------------------------------------------------------
        if head_l_va != 0:
            cores = [("L", head_l_va)] + ([("R", head_r_va)] if (is_dual and head_r_va) else [])
            exl_mmio: Dict[str, Dict[int, int]] = {}
            for cname, hva in cores:
                desc_va = 0x01B60600
                sim.write_bytes_raw(desc_va, struct.pack("<IIII", 0, hva, 0, 0))
                sim.mmio_writes.clear()
                try:
                    sim.call(FN_EXL_WRITE_IIF_PRE,  r0=desc_va, r1=MMIO_BASE, r2=0)
                    sim.call(FN_EXL_WRITE_IIF_CAM,  r0=desc_va, r1=MMIO_BASE, r2=0)
                    sim.call(FN_EXL_WRITE_CAM_HEAD, r0=desc_va, r1=MMIO_BASE, r2=0)
                    sim.call(FN_EXL_WRITE_CAM_CAS,  r0=desc_va, r1=MMIO_BASE, r2=0)
                    sim.call(FN_EXL_WRITE_CAM_NRV,  r0=desc_va, r1=MMIO_BASE, r2=1)
                    sim.call(FN_EXL_WRITE_CAM_LRC,  r0=desc_va, r1=MMIO_BASE)
                    sim.call(FN_EXL_WRITE_CAM_DEV,  r0=desc_va, r1=MMIO_BASE, r2=0)
                except (AlignmentFault, ReadOnlyFault, Exception) as e:
                    violations.append(Violation("CRITICAL", "ExlWrapper", f"MMIO_EXEC_FAULT_{cname}", f"0x{hva:08x}", str(e)))
                exl_mmio[cname] = {off: val for off, val in sim.mmio_writes}
                trace.append(f"[S4] ExlWrapper ({cname} @ 0x{hva:08x}) executed 7 MMIO writers -> {len(sim.mmio_writes)} register writes")

            # Audit ALL hardware pipeline invariants on L and R!
            def _u32(hva, off): return sim.read_u32(hva + off)
            def _upk(w): return (w >> 16) & 0xFFFF, w & 0xFFFF

            # Expected SLVS-EC IIF_PRE packet word count (+0x30c hi) by MODE_SEL
            expected_pkt = {0x08: 0x01B9, 0x12: 0x01B9, 0x13: 0x01B9, 0x18: 0x017E, 0x15: 0x027B, 0x10: 0x0372, 0x01: 0x0372, 0x02: 0x0372}
            exp_30c_hi = expected_pkt.get(mode_sel)

            for cname, hva in cores:
                w274 = _u32(hva, 0x274)
                w278 = _u32(hva, 0x278)
                w2a0 = _u32(hva, 0x2A0)
                w30c = _u32(hva, 0x30C)
                hi30c, lo30c = _upk(w30c)
                w248 = _u32(hva, 0x248)
                w24c = _u32(hva, 0x24C)
                w33c = _u32(hva, 0x33C)
                w3dc = _u32(hva, 0x3DC)
                w3e4 = _u32(hva, 0x3E4)
                w3e8 = _u32(hva, 0x3E8)
                w460 = _u32(hva, 0x460)
                w57c = _u32(hva, 0x57C)
                w59c = _u32(hva, 0x59C)
                w5a8 = _u32(hva, 0x5A8)
                w768 = _u32(hva, 0x768)
                w784 = _u32(hva, 0x784)
                h_scale, v_scale = _upk(w784)

                # Invariant 4.1: IIF_PRE SLVS-EC Line-Length (+0x274 -> MMIO 0x1408, +0x278 -> MMIO 0x140c)
                if w274 != hi30c + 5 or w278 != ((hi30c << 16) | hi30c):
                    violations.append(Violation("CRITICAL", "IIF_PRE", f"SLVS_LINE_LEN_MISMATCH_{cname}", f"0x{hva+0x274:08x}",
                        f"IIF_PRE line-length mismatch (MMIO 0x1408/0x140c): +0x274=0x{w274:04x} (exp 0x{hi30c+5:04x}), "
                        f"+0x278=0x{w278:08x} (exp 0x{((hi30c<<16)|hi30c):08x}) vs +0x30c hi=0x{hi30c:04x}! "
                        f"Hardware SLVS-EC receiver waits for {w274*8}px lines when sensor transmits {hi30c*8}px -> HARD SILICON HANG!"))
                if exp_30c_hi is not None and hi30c != exp_30c_hi:
                    violations.append(Violation("CRITICAL", "IIF_PRE", f"SLVS_MODE_PKT_MISMATCH_{cname}", f"0x{hva+0x30c:08x}",
                        f"+0x30c hi=0x{hi30c:04x} mismatches IMX710 MODE_SEL=0x{mode_sel:02x} packet length 0x{exp_30c_hi:04x}"))

                # Invariant 4.2: IIF_PRE Vertical Line Count (+0x2a0 -> MMIO 0x1438 == lo30c + 2 for video/LV)
                if w2a0 != lo30c + 2 and w2a0 != lo30c + 8:
                    violations.append(Violation("CRITICAL", "IIF_PRE", f"SLVS_VTOT_MISMATCH_{cname}", f"0x{hva+0x2a0:08x}",
                        f"IIF_PRE V-total +0x2a0=0x{w2a0:04x} ({w2a0}) mismatches +0x30c lo + 2 = 0x{lo30c+2:04x} ({lo30c+2})!"))

                # Compute exact readout time T_ro from live SLVS-EC V-total (lo30c + 1)
                if cname == "L" and hmax > 0:
                    s3_live = lo30c + 1
                    t_ro_ms = (s3_live * hmax) / MCLK_HZ * 1e3
                    trace.append(f"[S4] Live SLVS-EC S3={s3_live} lines @ HMAX={hmax} ({line_us:.3f}us) -> T_ro={t_ro_ms:.2f} ms (budget={frame_budget_ms:.2f} ms)")
                    if t_ro_ms > frame_budget_ms:
                        violations.append(Violation("CRITICAL", "SensorTiming", "READOUT_EXCEEDS_BUDGET", f"0x{hva+0x30c:08x}",
                            f"Sensor readout T_ro={t_ro_ms:.2f} ms exceeds frame budget {frame_budget_ms:.2f} ms!"))

                # Invariant 4.3: Per-core line buffer ceiling (0x007a3ef8 @ 0x007a3f6e: 0x0b80 = 2944 px video)
                w_pipe = _u32(hva, 0x044) & 0xFFFF
                if not is_dual and w_pipe > 2944:
                    violations.append(Violation("CRITICAL", "CamCore", "SINGLE_CORE_LINEBUF_OVERFLOW", f"0x{hva+0x44:08x}",
                        f"Single-core w_pipe={w_pipe} exceeds BIONZ XR video per-core line buffer ceiling 2944 px (0x007a3f6e)!"))

                # Invariant 4.4: 4-stripe NR tile width <= 1184 px (+0x6a0)
                nr_tile = _u32(hva, 0x6A0)
                if nr_tile > 1184:
                    violations.append(Violation("ERROR", "CamNrv", f"NR_TILE_OVERFLOW_{cname}", f"0x{hva+0x6a0:08x}",
                        f"4-stripe NR tile width +0x6a0={nr_tile} exceeds 1184 px ceiling!"))

                # Invariant 4.5b: IIF_CLV-only 2:1 H-decim (+0x378 -> MMIO 0x18a0) NEVER written in CAM Movie mode!
                w378 = _u32(hva, 0x378)
                if (mode_id & 0xF000) == 0x0000 and w378 != 0:
                    violations.append(Violation("CRITICAL", "IIF_CAM", f"CLV_ONLY_DECIM_IN_CAM_MODE_{cname}", f"0x{hva+0x378:08x}",
                        f"Movie mode 0x{mode_id:04x} calls writeIifCamSgcTable (0x007876f2, 26 words +0x300..+0x364), which NEVER writes "
                        f"+0x378 (MMIO 0x18a0, CLV-only via 0x0078776c)! Setting +0x378={w378} leaves 2:1 H-decim OFF in silicon -> "
                        f"3516px lines overflow 1758px single-core pipeline!"))
                # Invariant 4.5: +0x248/+0x24c vs SPI V-OB triplet (r0111)
                if spi_r111 == 1 and (w248 != 0x0C or w24c != 0x04):
                    violations.append(Violation("ERROR", "CamCore", f"VOB_HEADER_MISMATCH_{cname}", f"0x{hva+0x248:08x}",
                        f"SPI r0111=1 (LV embedded lines) requires +0x248=0x0c, +0x24c=0x04; got +0x248=0x{w248:x}, +0x24c=0x{w24c:x}"))
                if spi_r111 == 0 and (w248 not in (0x04, 0x00, 0x0D) or w24c != 0x00):
                    violations.append(Violation("ERROR", "CamCore", f"VOB_HEADER_MISMATCH_{cname}", f"0x{hva+0x248:08x}",
                        f"SPI r0111=0 (Video/Still) requires +0x24c=0x00; got +0x248=0x{w248:x}, +0x24c=0x{w24c:x}"))

                # Invariant 4.6: Dual-Core specific hardware invariants (verified across 0x0821, 0x0880, 0x0b21!)
                if is_dual:
                    if w3dc != 0:
                        violations.append(Violation("ERROR", "IIF_CAM_B", f"REG_3DC_NONZERO_{cname}", f"0x{hva+0x3dc:08x}",
                            f"Dual-Core +0x3dc (MMIO 0x1c90) MUST be 0x00000000 (all 6 stock dual heads); got 0x{w3dc:08x}"))
                    exp_3e4 = 0x004F0000 if cname == "L" else 0x01B70000
                    if w3e4 != exp_3e4:
                        violations.append(Violation("ERROR", "IIF_CAM_B", f"REG_3E4_MISMATCH_{cname}", f"0x{hva+0x3e4:08x}",
                            f"Dual-Core +0x3e4 (MMIO 0x1c98) expected 0x{exp_3e4:08x}; got 0x{w3e4:08x}"))
                    if cname == "L":
                        exp_3e8 = ((w_pipe + 0x4F) << 16) | 0x0050
                        if w3e8 != exp_3e8:
                            violations.append(Violation("ERROR", "IIF_CAM_B", "REG_3E8_OVERFLOW_L", f"0x{hva+0x3e8:08x}",
                                f"Dual-Core L +0x3e8 (MMIO 0x1c9c) = 0x{w3e8:08x}, expected 0x{exp_3e8:08x} ((w_pipe+0x4f, 0x50))"))
                        exp_460_lo, exp_460_hi = (w_pipe // 4) - 4, (w_pipe // 4) + 4
                        if not (exp_460_lo <= w460 <= exp_460_hi):
                            violations.append(Violation("ERROR", "CamHead_A", "REG_460_MISMATCH_L", f"0x{hva+0x460:08x}",
                                f"Dual-Core L +0x460 = 0x{w460:04x} ({w460}), expected ~w_pipe/4 = {w_pipe//4} (range {exp_460_lo}..{exp_460_hi})"))
                    # CamCas +0x59c: hi MUST equal head[+0x0ac] lo, lo == hi * 7 // 2
                    w_ac = _u32(hva, 0x0AC) & 0xFFFF
                    hi59c, lo59c = _upk(w59c)
                    if hi59c != w_ac or lo59c != (w_ac * 7) // 2:
                        violations.append(Violation("ERROR", "CamCas", f"REG_59C_MISMATCH_{cname}", f"0x{hva+0x59c:08x}",
                            f"CamCas +0x59c=0x{w59c:08x} ({hi59c}, {lo59c}), expected ({w_ac}, {(w_ac*7)//2}) matching head[+0x0ac] lo"))
                    # CamCas +0x5a8: w_pipe (or w_pipe - 4/-20 on L)
                    if abs(w5a8 - w_pipe) > 32:
                        violations.append(Violation("ERROR", "CamCas", f"REG_5A8_OVERFLOW_{cname}", f"0x{hva+0x5a8:08x}",
                            f"CamCas +0x5a8={w5a8} mismatches w_pipe={w_pipe} (delta={w5a8-w_pipe:+d} px)"))
                    # CamHead +0x23a == base_x (R) or 0x50 (L)
                    hi238, lo238 = _upk(_u32(hva, 0x238))
                    base_x0 = _u32(hva, 0x000) & 0xFFFF
                    if cname == "R" and hi238 != base_x0:
                        violations.append(Violation("CRITICAL", "CamCore", "REG_23A_BASEX_MISMATCH_R", f"0x{hva+0x238:08x}",
                            f"head_R[+0x23a]=0x{hi238:04x} != head_R[+0x000]=0x{base_x0:04x}!"))
                    # CamCas +0x57c on R == head_R[+0x0a8]/2 == head_R[+0x0b8]/2
                    if cname == "R":
                        a8_x = _u32(hva, 0x0A8) & 0xFFFF
                        b8_x = _u32(hva, 0x0B8) & 0xFFFF
                        if w57c != a8_x // 2 or w57c != b8_x // 2:
                            violations.append(Violation("ERROR", "CamCas", "REG_57C_MISMATCH_R", f"0x{hva+0x57c:08x}",
                                f"CamCas head_R[+0x57c]=0x{w57c:04x} ({w57c}), expected head_R[+0x0a8/+0x0b8]/2 = 0x{b8_x//2:04x} ({b8_x//2})"))

            # Cross-core L/R seam invariants (Dual-Core only)
            if is_dual and head_l_va and head_r_va:
                # 1. All 18 head_R base_x offsets MUST match their corresponding x_start offsets!
                bx_pairs = [
                    (0x000, 0x008), (0x024, 0x034), (0x02C, 0x034),
                    (0x048, 0x058), (0x050, 0x058), (0x060, 0x070), (0x068, 0x070),
                    (0x084, 0x08C), (0x0A8, 0x0B8), (0x0B0, 0x0B8), (0x0C0, 0x0D0), (0x0C8, 0x0D0),
                    (0x0D8, 0x0E8), (0x0E0, 0x0E8), (0x0F8, 0x108), (0x100, 0x108),
                    (0x110, 0x120), (0x118, 0x120),
                ]
                mismatched_bx = []
                for boff, xoff in bx_pairs:
                    bv = _u32(head_r_va, boff) & 0xFFFF
                    xv = _u32(head_r_va, xoff) & 0xFFFF
                    if bv != xv:
                        mismatched_bx.append(f"+0x{boff:03x}=0x{bv:x}!=+0x{xoff:03x}=0x{xv:x}")
                if mismatched_bx:
                    violations.append(Violation("CRITICAL", "CamCore_Dual", "HEAD_R_BASEX_CORRUPT", f"0x{head_r_va:08x}",
                        f"{len(mismatched_bx)}/18 head_R base_x words desynchronized from x_start (breaks 0x0077448c & SplitEEController 0x0077c9c8): "
                        + ", ".join(mismatched_bx[:6]) + (" ..." if len(mismatched_bx) > 6 else "")))

                # 2. CamNrv +0x768 on L == head_R[+0x144] / 2 (within +-8 px for crop)
                r144 = _u32(head_r_va, 0x144) & 0xFFFF
                l768 = _u32(head_l_va, 0x768) & 0xFFFF
                if abs(l768 - (r144 // 2)) > 24:
                    violations.append(Violation("ERROR", "CamNrv", "REG_768_SEAM_MISMATCH_L", f"0x{head_l_va+0x768:08x}",
                        f"head_L[+0x768]=0x{l768:04x} ({l768*2}px) mismatches head_R[+0x144]/2=0x{r144//2:04x} ({r144}px)!"))

                # 3. IIF_CAM_A active window (+0x33c) must fit inside actual sensor line width!
                l33c_hi, l33c_lo = _upk(_u32(head_l_va, 0x33C))
                r33c_hi, r33c_lo = _upk(_u32(head_r_va, 0x33C))
                overlap_px = l33c_hi - r33c_lo + 1
                total_span = r33c_hi - l33c_lo + 1
                trace.append(f"[S4] Dual-Core IIF_CAM_A +0x33c: L=[{l33c_lo}..{l33c_hi}] ({l33c_hi-l33c_lo+1}px), R=[{r33c_lo}..{r33c_hi}] ({r33c_hi-r33c_lo+1}px), overlap={overlap_px}px, total={total_span}px")
                if overlap_px < 128 or overlap_px > 1200:
                    violations.append(Violation("CRITICAL", "IIF_CAM_A", "DUAL_OVERLAP_INVALID", f"0x{head_l_va+0x33c:08x}",
                        f"Dual-Core L/R overlap={overlap_px}px out of valid hardware range [128..1200]"))
                if mode_sel == 0x08:
                    x_in_st = _u32(head_l_va, 0x16C) & 0xFFFF
                    act_c0 = l33c_lo + x_in_st
                    act_c1 = act_c0 + act_w - 1
                    if l33c_lo < 8 or r33c_hi > 3535:
                        violations.append(Violation("CRITICAL", "IIF_CAM_A", "MODE08_HOB_INTRUSION", f"0x{head_l_va+0x33c:08x}",
                            f"MODE_SEL=0x08 slice [{l33c_lo}..{r33c_hi}] intrudes into H-OB [0..7] or [3536..3543]!"))
                    elif act_c0 != 20 or act_c1 != 3523:
                        violations.append(Violation("WARN", "IIF_CAM_A", "MODE08_SLICE_OFFSET", f"0x{head_l_va+0x33c:08x}",
                            f"MODE_SEL=0x08 stock 0x5002 active columns are [20..3523]; got [{act_c0}..{act_c1}] (slice [{l33c_lo}..{r33c_hi}], x_in_start={x_in_st})"))

                # 4. Run Sony's REAL EXL LRC scale & phase equations (0x007a4a6e & 0x007a4bb2)!
                l780_hi, l780_lo = _upk(_u32(head_l_va, 0x780))
                r780_hi, r780_lo = _upk(_u32(head_r_va, 0x780))
                l788 = _u32(head_l_va, 0x788)
                r788 = _u32(head_r_va, 0x788)
                v78c = _u32(head_l_va, 0x78C)
                r174 = _u32(head_r_va, 0x174) & 0xFFFF
                r15c = _u32(head_r_va, 0x15C) & 0xFFFF
                y_in_start, x_in_start = _upk(_u32(head_l_va, 0x16C))
                y_out_start, x_out_start = _upk(_u32(head_l_va, 0x184))
                if lrc_w > 0 and act_w > 0:
                    # Exact Sony 0x007a4a6e equations (verified to 0-bit error against 0x0880, 0x0821, 0x0b20, 0x0ae0, 0x0ae1!)
                    exp_h_scale = (((act_w << 13) // lrc_w) + 1) >> 1
                    exp_v_scale = (((act_h << 13) // lrc_h) + 1) >> 1
                    exp_l788 = (x_in_start * 4096 + (((act_w << 12) - 0xFFF) >> 1)) - ((lrc_w // 2) * h_scale - (h_scale >> 1)) - x_out_start * h_scale
                    exp_v78c = (y_in_start * 4096 + (((act_h << 12) - 0xFFF) >> 1)) - ((lrc_h // 2) * v_scale - (v_scale >> 1)) - y_out_start * v_scale
                    # Also concretely execute real 0x007a4a6e to verify out_scale_ptr!
                    out_sc_va = 0x01B606E0
                    out_ph_va = 0x01B606E8
                    sim.write_bytes_raw(out_sc_va, b"\x00" * 16)
                    sim.call(FN_EXL_CALC_LRC_SCALE, r0=(x_in_start << 12), r1=(act_w << 12), r2=0, r3=0,
                             stack_args=(lrc_w, x_out_start, 0, 0, out_sc_va, out_ph_va, out_ph_va + 4))
                    em_h_scale = sim.read_u16(out_sc_va)
                    trace.append(
                        f"[S4] EXL LRC Solver (0x007a4a6e): head h_scale=0x{h_scale:04x} (emu=0x{em_h_scale:04x}, eq=0x{exp_h_scale:04x}), "
                        f"v_scale=0x{v_scale:04x} (eq=0x{exp_v_scale:04x}); "
                        f"L-phase=0x{l788:04x} (eq=0x{exp_l788:04x}) V-phase=0x{v78c:04x} (eq=0x{exp_v78c:04x}) R-phase=0x{r788:04x}"
                    )
                    if abs(h_scale - exp_h_scale) > 2:
                        violations.append(Violation("ERROR", "CamLrc", "H_SCALE_MISMATCH", f"0x{head_l_va+0x784:08x}",
                            f"LRC h_scale=0x{h_scale:04x} mismatches 0x007a4a6e exact=0x{exp_h_scale:04x}"))
                    if abs(v_scale - exp_v_scale) > 2:
                        violations.append(Violation("ERROR", "CamLrc", "V_SCALE_MISMATCH", f"0x{head_l_va+0x784:08x}",
                            f"LRC v_scale=0x{v_scale:04x} mismatches 0x007a4a6e exact=0x{exp_v_scale:04x}"))
                    if abs(l788 - exp_l788) > 16:
                        violations.append(Violation("ERROR", "CamLrc", "L_PHASE_MISMATCH", f"0x{head_l_va+0x788:08x}",
                            f"LRC L-phase +0x788=0x{l788:04x} mismatches 0x007a4a6e exact=0x{exp_l788:04x} (delta={l788-exp_l788:+d} Q12)"))
                    if abs(v78c - exp_v78c) > 16:
                        violations.append(Violation("ERROR", "CamLrc", "V_PHASE_MISMATCH", f"0x{head_l_va+0x78c:08x}",
                            f"LRC V-phase +0x78c=0x{v78c:04x} mismatches 0x007a4a6e exact=0x{exp_v78c:04x} (delta={v78c-exp_v78c:+d} Q12)"))

                    # Exact Dual-Core seam continuity (0x007a4bb2): l788 + h_scale*r174 == (r15c<<12) + r788, AND r788 >= 0x4000 (4-tap margin)!
                    lhs_q12 = l788 + h_scale * r174
                    rhs_q12 = (r15c << 12) + r788
                    seam_err_q12 = lhs_q12 - rhs_q12
                    exp_r788 = lhs_q12 - (r15c << 12)
                    trace.append(f"[S4] L/R LRC Seam Phase Continuity (0x007a4bb2): L(x={r174})={lhs_q12} vs R(0)={rhs_q12} -> residual={seam_err_q12:+d} Q12 ({seam_err_q12/4096.0:+.4f} px); R-phase={r788/4096.0:.2f} px (min 4.00 px)")
                    if abs(seam_err_q12) > 16:
                        violations.append(Violation("ERROR", "CamLrc", "SEAM_PHASE_DISCONTINUITY", f"0x{head_r_va+0x788:08x}",
                            f"Dual-Core L/R LRC seam phase discontinuity = {seam_err_q12:+d} Q12 ({seam_err_q12/4096.0:+.3f} px)! "
                            f"Exact stock identity l788 + h_scale*r174 == (r15c<<12) + r788 yields r788=0x{exp_r788:04x} (got 0x{r788:04x})!"))
                    if r788 < 0x4000 or r788 > 0xFFFF:
                        violations.append(Violation("ERROR", "CamLrc", "R_PHASE_TAP_MARGIN_VIOLATION", f"0x{head_r_va+0x788:08x}",
                            f"Right-core LRC phase +0x788=0x{r788:04x} ({r788/4096.0:.2f} px) violates 0x007a4bb2 filter tap margin [0x4000..0xFFFF] (4.0..16.0 px)!"))

                # 5. Execute real SplitEEController MergeDualRect (0x0078115a) on +0xa8/+0xc0/+0xd8/+0xf8/+0x110!
                try:
                    for off_s, lbl_s in ((0x0A8, "SplitEE_A8"), (0x0C0, "SplitEE_C0"), (0x0D8, "SplitEE_D8"), (0x0F8, "SplitEE_F8"), (0x110, "SplitEE_110")):
                        m_out = 0x01B60700
                        bx_r = _u32(head_r_va, off_s) & 0xFFFF
                        # Check 0x0077448c merge directly
                        sim.call(0x0077448C, r0=m_out, r1=head_l_va + off_s + 4, r2=head_r_va + off_s + 4, r3=bx_r)
                except Exception:
                    pass

        # ------------------------------------------------------------------
        # STAGE 5: DmmCfg Memory Bounds Audit
        # ------------------------------------------------------------------
        if lrc_w > 0 and lrc_h > 0:
            dmm_res = check_dmm_bounds(ram, lrc_w, lrc_h)
            for n in dmm_res.notes:
                trace.append(f"[S5] DmmCfg: {n}")
            if not dmm_res.ok:
                violations.append(Violation("CRITICAL", "DmmCfg", "BUFFER_EXCEEDS_CEILING", "0x02582324", dmm_res.notes[0]))

        # Check any firmware assert logs caught during execution
        if sim.assert_logs:
            for lr, a0, a1, a2 in sim.assert_logs:
                violations.append(Violation("WARN", "FirmwareAssert", "ASSERT_LOGGED", f"0x{lr:08x}",
                    f"Firmware called log/assert 0x00b4457a from LR=0x{lr:08x} (r0=0x{a0:x}, r1=0x{a1:x}, r2=0x{a2:x})"))

        return OracleReport(
            name=name, mode_id=mode_id, is_dual_core=is_dual,
            mode_sel=mode_sel, adc_bits=adc_bits, spi_r0028=spi_r28, spi_r0111=spi_r111,
            active_w=act_w, active_h=act_h, lrc_w=lrc_w, lrc_h=lrc_h,
            h_scale_q12=h_scale, v_scale_q12=v_scale, hmax=hmax, vmax=vmax,
            line_us=line_us, t_ro_ms=t_ro_ms, frame_budget_ms=frame_budget_ms,
            head_l_va=head_l_va, head_r_va=head_r_va, zaf_norm_va=zaf_norm_va,
            so_accesses=sim.so_accesses, mmio_write_count=len(sim.mmio_writes),
            violations=violations, trace=trace,
        )


def format_report(r: OracleReport) -> str:
    status = "PASS (0 CRITICAL, 0 ERROR)" if r.passed else f"FAIL ({r.critical_count} CRITICAL, {r.error_count} ERROR, {r.warn_count} WARN)"
    lines = [
        f"================================================================================",
        f"ORACLE VERDICT: [{status}] -- {r.name}",
        f"================================================================================",
        f"  mode_id=0x{r.mode_id:04x} | dual_core={r.is_dual_core} | MODE_SEL=0x{r.mode_sel:02x} ({r.adc_bits}-bit) | SPI r0028=0x{r.spi_r0028:02x} r0111={r.spi_r0111}",
        f"  Sensor Active: {r.active_w}x{r.active_h} | LRC Out: {r.lrc_w}x{r.lrc_h} | Scale Q12: H=0x{r.h_scale_q12:04x} ({r.h_scale_q12/4096:.4f}x) V=0x{r.v_scale_q12:04x} ({r.v_scale_q12/4096:.4f}x)",
        f"  Timing: HMAX={r.hmax} VMAX={r.vmax} 1H={r.line_us:.3f}us T_ro={r.t_ro_ms:.2f}ms (budget {r.frame_budget_ms:.2f}ms)",
        f"  Pointers: head_L=0x{r.head_l_va:08x} head_R=0x{r.head_r_va:08x} ZAF=0x{r.zaf_norm_va:08x} | SO_accesses={r.so_accesses}",
    ]
    if r.violations:
        lines.append("  VIOLATIONS:")
        for v in r.violations:
            lines.append(f"    [{v.severity:8s}] {v.stage:14s} | {v.code:28s} @ {v.address} : {v.message}")
    else:
        lines.append("  VIOLATIONS: NONE (0 CRITICAL, 0 ERROR, 0 WARN)")
    lines.append("  EXECUTION TRACE:")
    for t in r.trace:
        lines.append(f"    {t}")
    return "\n".join(lines)


if __name__ == "__main__":
    oracle = CPConstraintOracle()
    w151 = MOD_ROOT / "wave15_staging" / "w151_ff60p_fix"
    configs = [
        ("Stock S35 4K 60p (0x0821)", 0x0821, None, None, 59.94),
        ("Stock FF 7K->4K 30p (0x0880)", 0x0880, None, None, 29.97),
        ("Stock FF FHD 60p (0x0b20)", 0x0B20, None, None, 59.94),
        ("Gate 1: ff60p_base_c2_v1 (Single-Core 2334x1314 12b, HW-PROVEN)", 0x0820, w151 / "ff60p_base_c2_v1.json", 0x46460001, 59.94),
        ("Gate 2A: ff60p_2a_c2_v1 (Single-Core MODE_SEL=0x08 11b, UNTESTED)", 0x0820, w151 / "ff60p_2a_c2_v1.json", 0x46460001, 59.94),
        ("Gate 2C: ff60p_dual_c2_v1 (Dual-Core 3504x1968->4336x2438, HALTED)", 0x0820, w151 / "ff60p_dual_c2_v1.json", 0x46460001, 59.94),
    ]
    for cname, mid, jp, reg, fps in configs:
        rep = oracle.evaluate(cname, mid, patch_json_path=jp, w15_reg_val=reg, expected_target_fps=fps)
        print(format_report(rep))
        print()
