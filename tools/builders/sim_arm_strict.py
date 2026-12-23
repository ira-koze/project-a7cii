"""Strict ARMv7-R Thumb-2 / ARM instruction-level simulator with Strongly-Ordered MMU enforcement.

Models the exact live Ver. 2.01 cpapp-b.bin MMU attributes decoded from boot setup @ 0x00108398:
  - 0x00109000..0x00127fff: Strongly-Ordered (L2 = 0x001xx433, TEX=000, C=0, B=0, XN=1)
      -> ANY unaligned access (16-bit addr&1!=0, 32-bit addr&3!=0, 64-bit LDRD/STRD addr&7!=0)
         raises AlignmentFault (Data Abort, DFSR=0x001) regardless of SCTLR.A!
  - 0x00128000..0x00c2ffff: Normal WB RO+X (.text) — writes trapped!
  - 0x00c30000..0x010c6fff: Normal WB RO (.rodata) — writes trapped!
  - 0x010c7000..0x01208fff: Normal WB RW (.data)
  - 0x0120a000..0x01b85fff: Normal WB RW (.bss)
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB, CS_MODE_ARM

BASE = 0x00108000
SO_LO = 0x00109000
SO_HI = 0x00128000


class AlignmentFault(Exception):
    def __init__(self, pc, insn_str, addr, size, kind):
        super().__init__(
            f"DATA ABORT (DFSR=0x001 Strongly-Ordered AlignmentFault) @ PC=0x{pc:08x} "
            f"'{insn_str}': {kind}{size*8} at 0x{addr:08x} (mod {size} = {addr % size})"
        )
        self.pc = pc
        self.insn_str = insn_str
        self.addr = addr
        self.size = size
        self.kind = kind


class StrictARMv7Sim:
    def __init__(self, cp_image: bytes, extra_ram_size: int = 0x02800000):
        # Sparse page-backed memory (4KB pages) initialized lazily from cp_image
        self.cp = cp_image
        self.pages = {}
        self.regs = [0] * 16
        self.n = self.z = self.c = self.v = 0
        self.it_conds = []  # pending IT block conditions
        self.mdt = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
        self.mda = Cs(CS_ARCH_ARM, CS_MODE_ARM)
        self.thumb = True
        self.so_accesses = 0
        self.steps = 0
        self.stubs = {}  # va -> fn(sim)

    def _get_page(self, page_va: int) -> bytearray:
        pg = self.pages.get(page_va)
        if pg is None:
            pg = bytearray(4096)
            if BASE <= page_va < BASE + len(self.cp):
                off = page_va - BASE
                n = min(4096, len(self.cp) - off)
                pg[:n] = self.cp[off : off + n]
            self.pages[page_va] = pg
        return pg

    def write_bytes(self, va: int, data: bytes):
        for i, b in enumerate(data):
            a = va + i
            self._get_page(a & ~0xFFF)[a & 0xFFF] = b

    def read_bytes(self, va: int, n: int) -> bytes:
        out = bytearray(n)
        for i in range(n):
            a = va + i
            out[i] = self._get_page(a & ~0xFFF)[a & 0xFFF]
        return bytes(out)

    def _check_align(self, pc: int, insn_str: str, addr: int, size: int, kind: str, align_req: int = None):
        req = size if align_req is None else align_req
        if SO_LO <= addr < SO_HI or (addr < SO_HI and addr + size > SO_LO):
            self.so_accesses += 1
            if (addr % req) != 0:
                raise AlignmentFault(pc, insn_str, addr, req, kind)
        # Also forbid writes to RO .text/.rodata at runtime
        if kind == "STR" and 0x00128000 <= addr < 0x010c7000:
            raise RuntimeError(f"RO MEMORY WRITE FAULT @ PC=0x{pc:08x} '{insn_str}': addr=0x{addr:08x}")

    def mem_r(self, pc: int, insn_str: str, addr: int, size: int, align_req: int = None) -> int:
        addr &= 0xFFFFFFFF
        self._check_align(pc, insn_str, addr, size, "LDR", align_req)
        b = self.read_bytes(addr, size)
        return int.from_bytes(b, "little")

    def mem_w(self, pc: int, insn_str: str, addr: int, size: int, val: int, align_req: int = None):
        addr &= 0xFFFFFFFF
        self._check_align(pc, insn_str, addr, size, "STR", align_req)
        self.write_bytes(addr, (val & ((1 << (8 * size)) - 1)).to_bytes(size, "little"))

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

    @staticmethod
    def _reg_idx(name: str) -> int:
        name = name.strip().rstrip("!").rstrip(",")
        m = {
            "r0": 0, "r1": 1, "r2": 2, "r3": 3, "r4": 4, "r5": 5, "r6": 6, "r7": 7,
            "r8": 8, "r9": 9, "sb": 9, "r10": 10, "sl": 10, "r11": 11, "fp": 11,
            "r12": 12, "ip": 12, "sp": 13, "r13": 13, "lr": 14, "r14": 14, "pc": 15, "r15": 15,
        }
        return m[name]

    def _parse_val(self, tok: str) -> int:
        tok = tok.strip()
        if tok.startswith("#"):
            return int(tok[1:], 0) & 0xFFFFFFFF
        return self.regs[self._reg_idx(tok)] & 0xFFFFFFFF

    def _eval_shift(self, val: int, sh_op: str, sh_amt: int):
        val &= 0xFFFFFFFF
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

    def _split_ops(self, op_str: str) -> list:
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

    def _parse_mem(self, mem_tok: str, pc: int, ins_size: int, post_toks=None):
        """Returns (ea, wb_reg_or_None, wb_val_or_None)."""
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
            r2 = self._reg_idx(parts[1])
            sh = parts[2].split()
            v, _ = self._eval_shift(self.regs[r2], sh[0], int(sh[1].lstrip("#"), 0))
            off = v
        ea = (base + off) & 0xFFFFFFFF
        if post_toks:
            p = post_toks[0].strip()
            p_off = int(p[1:], 0) if p.startswith("#") else self.regs[self._reg_idx(p)]
            return base, base_r, (base + p_off) & 0xFFFFFFFF
        if wb:
            return ea, base_r, ea
        return ea, None, None

    def call(self, entry_va: int, r0=0, r1=0, r2=0, r3=0, stack_args=(), sp=0x01b70000, max_steps=200000):
        sentinel_lr = 0xDEADBEEF
        self.regs = [0] * 16
        self.regs[0], self.regs[1], self.regs[2], self.regs[3] = r0 & 0xFFFFFFFF, r1 & 0xFFFFFFFF, r2 & 0xFFFFFFFF, r3 & 0xFFFFFFFF
        self.regs[13] = sp - 4 * len(stack_args)
        for i, v in enumerate(stack_args):
            self.write_bytes(self.regs[13] + 4 * i, struct.pack("<I", v & 0xFFFFFFFF))
        self.regs[14] = sentinel_lr
        self.thumb = True
        self.regs[15] = entry_va & ~1
        self.it_conds = []

        for _ in range(max_steps):
            pc = self.regs[15]
            if pc == (sentinel_lr & ~1):
                return self.regs[0]
            if pc in self.stubs:
                self.stubs[pc](self)
                continue
            self.steps += 1
            md = self.mdt if self.thumb else self.mda
            raw = self.read_bytes(pc, 4)
            ins = next(md.disasm(raw, pc), None)
            if ins is None:
                raise RuntimeError(f"Decode failure @ 0x{pc:08x} (thumb={self.thumb}): {raw.hex()}")
            self._exec(ins)
        raise RuntimeError(f"Step limit exceeded @ PC=0x{self.regs[15]:08x}")

    def _exec(self, ins):
        pc = ins.address
        nxt_pc = pc + ins.size
        self.regs[15] = nxt_pc
        mn = ins.mnemonic
        op = ins.op_str
        s_full = f"{mn} {op}".strip()

        # Handle IT instruction
        if mn.startswith("it"):
            base_c = op.strip()
            inv = {"eq":"ne","ne":"eq","cs":"cc","cc":"cs","hs":"lo","lo":"hs","mi":"pl","pl":"mi",
                   "vs":"vc","vc":"vs","hi":"ls","ls":"hi","ge":"lt","lt":"ge","gt":"le","le":"gt"}
            self.it_conds = [base_c if ch == "t" else inv[base_c] for ch in ("t" + mn[2:])]
            return

        in_it = False
        if self.it_conds:
            in_it = True
            c = self.it_conds.pop(0)
            if not self.cond_ok(c):
                return

        # Strip .w / .n and condition suffix for non-branch instructions
        base_mn = mn.split(".")[0]
        cond = ""
        COND_LIST = ("eq","ne","cs","cc","hs","lo","mi","pl","vs","vc","hi","ls","ge","lt","gt","le")
        # For branches, handle explicitly
        if base_mn == "b":
            self.regs[15] = int(op.lstrip("#"), 0) & ~1
            return
        if len(base_mn) == 3 and base_mn[0] == "b" and base_mn[1:] in COND_LIST:
            if self.cond_ok(base_mn[1:]):
                self.regs[15] = int(op.lstrip("#"), 0) & ~1
            return
        if base_mn in ("bl", "blx"):
            self.regs[14] = (nxt_pc | 1) if self.thumb else nxt_pc
            if op.startswith("#"):
                tgt = int(op.lstrip("#"), 0)
                if base_mn == "blx":
                    self.thumb = not self.thumb
                self.regs[15] = tgt & ~1
            else:
                tgt = self.regs[self._reg_idx(op)]
                self.thumb = bool(tgt & 1)
                self.regs[15] = tgt & ~1
            return
        if base_mn == "bx" or (len(base_mn) == 4 and base_mn.startswith("bx") and base_mn[2:] in COND_LIST):
            if len(base_mn) == 4 and not self.cond_ok(base_mn[2:]):
                return
            tgt = self.regs[self._reg_idx(op)]
            self.thumb = bool(tgt & 1)
            self.regs[15] = tgt & ~1
            return
        if base_mn in ("cbz", "cbnz"):
            ops = self._split_ops(op)
            v = self.regs[self._reg_idx(ops[0])]
            if (base_mn == "cbz" and v == 0) or (base_mn == "cbnz" and v != 0):
                self.regs[15] = int(ops[1].lstrip("#"), 0) & ~1
            return
        if base_mn in ("nop", "dmb", "dsb", "isb"):
            return

        # Strip trailing condition suffix if inside IT or ARM mode
        base_no_cond_set = (
            "adds","subs","adcs","sbcs","ands","orrs","eors","bics","movs","mvns","lsls","lsrs","asrs","rors",
            "muls","rsbs","uxth","uxtb","sxth","sxtb","uxtab","cmp","cmn","tst","teq",
            "ldrsb","ldrsh","strh","ldrh","strb","ldrb","strd","ldrd","push","pop",
            "clz","udiv","sdiv","mls","mla","mul","ubfx","sbfx","bfi","bfc","movw","movt","addw","subw",
            "ldm","stm","ldmia","stmia","ldmfd","stmea","vldr","vstr","vmov","vmls"
        )
        if len(base_mn) > 2 and base_mn[-2:] in COND_LIST and base_mn not in base_no_cond_set:
            cond = base_mn[-2:]
            base_mn = base_mn[:-2]
            if not in_it and not self.cond_ok(cond):
                return

        setf = False
        if base_mn.endswith("s") and base_mn not in ("mls", "uxts", "sxt", "cmp", "cmn", "tst", "teq"):
            if base_mn[:-1] in ("add","sub","adc","sbc","rsb","and","orr","eor","bic","mov","mvn","lsl","lsr","asr","ror","mul"):
                setf = True
                base_mn = base_mn[:-1]

        ops = self._split_ops(op)

        if base_mn == "push":
            rl = [self._reg_idx(r) for r in ops[0].strip("{}").split(",")]
            self.regs[13] = (self.regs[13] - 4 * len(rl)) & 0xFFFFFFFF
            for i, r in enumerate(rl):
                self.mem_w(pc, s_full, self.regs[13] + 4 * i, 4, self.regs[r])
            return
        if base_mn == "pop":
            rl = [self._reg_idx(r) for r in ops[0].strip("{}").split(",")]
            sp = self.regs[13]
            self.regs[13] = (sp + 4 * len(rl)) & 0xFFFFFFFF
            for i, r in enumerate(rl):
                v = self.mem_r(pc, s_full, sp + 4 * i, 4)
                if r == 15:
                    self.thumb = bool(v & 1)
                    self.regs[15] = v & ~1
                else:
                    self.regs[r] = v
            return
        if base_mn in ("ldm", "ldmia", "ldmfd", "stm", "stmia", "stmea"):
            base_tok = ops[0]
            wb = base_tok.endswith("!")
            br = self._reg_idx(base_tok)
            rl = [self._reg_idx(r) for r in ops[1].strip("{}").split(",")]
            addr = self.regs[br]
            for i, r in enumerate(rl):
                if base_mn.startswith("ldm"):
                    v = self.mem_r(pc, s_full, addr + 4 * i, 4)
                    if r == 15:
                        self.thumb = bool(v & 1)
                        self.regs[15] = v & ~1
                    else:
                        self.regs[r] = v
                else:
                    self.mem_w(pc, s_full, addr + 4 * i, 4, self.regs[r])
            if wb:
                self.regs[br] = (addr + 4 * len(rl)) & 0xFFFFFFFF
            return
        if base_mn == "ldrd":
            r1, r2 = self._reg_idx(ops[0]), self._reg_idx(ops[1])
            ea, wbr, wbv = self._parse_mem(ops[2], pc, ins.size, ops[3:] if len(ops) > 3 else None)
            # Enforce STRICT 8-byte alignment in Strongly-Ordered RAM!
            self._check_align(pc, s_full, ea, 8, "LDRD", align_req=8)
            self.regs[r1] = self.mem_r(pc, s_full, ea, 4)
            self.regs[r2] = self.mem_r(pc, s_full, ea + 4, 4)
            if wbr is not None: self.regs[wbr] = wbv
            return
        if base_mn == "strd":
            r1, r2 = self._reg_idx(ops[0]), self._reg_idx(ops[1])
            ea, wbr, wbv = self._parse_mem(ops[2], pc, ins.size, ops[3:] if len(ops) > 3 else None)
            self._check_align(pc, s_full, ea, 8, "STRD", align_req=8)
            self.mem_w(pc, s_full, ea, 4, self.regs[r1])
            self.mem_w(pc, s_full, ea + 4, 4, self.regs[r2])
            if wbr is not None: self.regs[wbr] = wbv
            return
        if base_mn in ("ldr", "ldrh", "ldrb", "ldrsh", "ldrsb"):
            rd = self._reg_idx(ops[0])
            ea, wbr, wbv = self._parse_mem(ops[1], pc, ins.size, ops[2:] if len(ops) > 2 else None)
            sz = 1 if base_mn in ("ldrb", "ldrsb") else (2 if base_mn in ("ldrh", "ldrsh") else 4)
            v = self.mem_r(pc, s_full, ea, sz)
            if base_mn == "ldrsb" and (v & 0x80): v |= 0xFFFFFF00
            if base_mn == "ldrsh" and (v & 0x8000): v |= 0xFFFF0000
            if wbr is not None: self.regs[wbr] = wbv
            if rd == 15:
                self.thumb = bool(v & 1)
                self.regs[15] = v & ~1
            else:
                self.regs[rd] = v
            return
        if base_mn in ("str", "strh", "strb"):
            rd = self._reg_idx(ops[0])
            ea, wbr, wbv = self._parse_mem(ops[1], pc, ins.size, ops[2:] if len(ops) > 2 else None)
            sz = 1 if base_mn == "strb" else (2 if base_mn == "strh" else 4)
            self.mem_w(pc, s_full, ea, sz, self.regs[rd])
            if wbr is not None: self.regs[wbr] = wbv
            return
        if base_mn in ("mov", "movw"):
            rd = self._reg_idx(ops[0])
            v = self._parse_val(ops[1])
            if setf: self._set_nz(v)
            self.regs[rd] = v
            return
        if base_mn == "movt":
            rd = self._reg_idx(ops[0])
            imm = int(ops[1].lstrip("#"), 0) & 0xFFFF
            self.regs[rd] = (self.regs[rd] & 0xFFFF) | (imm << 16)
            return
        if base_mn == "mvn":
            rd = self._reg_idx(ops[0])
            v = (~self._parse_val(ops[1])) & 0xFFFFFFFF
            if setf: self._set_nz(v)
            self.regs[rd] = v
            return
        if base_mn in ("uxtb", "uxth", "sxtb", "sxth"):
            rd = self._reg_idx(ops[0])
            v = self._parse_val(ops[1])
            if base_mn == "uxtb": v &= 0xFF
            elif base_mn == "uxth": v &= 0xFFFF
            elif base_mn == "sxtb": v = (v & 0xFF) | (0xFFFFFF00 if (v & 0x80) else 0)
            elif base_mn == "sxth": v = (v & 0xFFFF) | (0xFFFF0000 if (v & 0x8000) else 0)
            self.regs[rd] = v
            return
        if base_mn in ("uxtab", "uxtah"):
            rd = self._reg_idx(ops[0])
            rn = self.regs[self._reg_idx(ops[1])]
            rm = self.regs[self._reg_idx(ops[2])] & (0xFF if base_mn == "uxtab" else 0xFFFF)
            self.regs[rd] = (rn + rm) & 0xFFFFFFFF
            return
        if base_mn == "tbb":
            # tbb [rn, rm] -> pc = (pc + 4) + 2 * mem[rn + rm]
            ea, _, _ = self._parse_mem(ops[0], pc, ins.size)
            off_b = self.mem_r(pc, s_full, ea, 1)
            self.regs[15] = (nxt_pc + 2 * off_b) & ~1
            return
        if base_mn == "vpush":
            rl = [r.strip() for r in ops[0].strip("{}").split(",")]
            sz = 8 if rl[0].startswith("d") else 4
            self.regs[13] = (self.regs[13] - sz * len(rl)) & 0xFFFFFFFF
            for i, rn in enumerate(rl):
                val = getattr(self, f"_vfp_{rn}", b"\x00" * sz)
                self._check_align(pc, s_full, self.regs[13] + sz * i, sz, "STR", align_req=sz)
                self.write_bytes(self.regs[13] + sz * i, val)
            return
        if base_mn == "vpop":
            rl = [r.strip() for r in ops[0].strip("{}").split(",")]
            sz = 8 if rl[0].startswith("d") else 4
            sp = self.regs[13]
            self.regs[13] = (sp + sz * len(rl)) & 0xFFFFFFFF
            for i, rn in enumerate(rl):
                self._check_align(pc, s_full, sp + sz * i, sz, "LDR", align_req=sz)
                setattr(self, f"_vfp_{rn}", self.read_bytes(sp + sz * i, sz))
            return
        if base_mn in ("vldr", "vstr", "vcvt", "vmla", "vmls", "vmov", "vmul", "vadd", "vsub", "vdiv"):
            # Track VFP memory accesses for strict alignment checking in Strongly-Ordered RAM!
            if base_mn in ("vldr", "vstr"):
                ea, _, _ = self._parse_mem(ops[1], pc, ins.size)
                is_d = ops[0].strip().startswith("d")
                sz = 8 if is_d else 4
                self._check_align(pc, s_full, ea, sz, "LDR" if base_mn == "vldr" else "STR", align_req=sz)
                if base_mn == "vldr":
                    val = self.read_bytes(ea, sz)
                    setattr(self, f"_vfp_{ops[0].strip()}", val)
                else:
                    val = getattr(self, f"_vfp_{ops[0].strip()}", b"\x00" * sz)
                    self.write_bytes(ea, val)
            elif base_mn == "vmov" and len(ops) == 3 and ops[2].strip().startswith("d"):
                raw8 = getattr(self, f"_vfp_{ops[2].strip()}", b"\x00" * 8)
                self.regs[self._reg_idx(ops[0])] = struct.unpack_from("<I", raw8, 0)[0]
                self.regs[self._reg_idx(ops[1])] = struct.unpack_from("<I", raw8, 4)[0]
            elif base_mn == "vmov" and len(ops) == 2 and ops[1].strip().startswith("s") and not ops[0].strip().startswith(("s", "d")):
                raw4 = getattr(self, f"_vfp_{ops[1].strip()}", b"\x00" * 4)
                self.regs[self._reg_idx(ops[0])] = struct.unpack_from("<I", raw4, 0)[0]
            return
        if base_mn in ("add", "addw", "adc", "sub", "subw", "sbc", "rsb", "and", "orr", "eor", "bic"):
            rd = self._reg_idx(ops[0])
            if len(ops) == 2:
                rn_val = self.regs[rd]
                op2 = self._parse_val(ops[1])
            elif len(ops) == 3:
                rn_val = self.regs[self._reg_idx(ops[1])]
                op2 = self._parse_val(ops[2])
            elif len(ops) == 4:
                rn_val = self.regs[self._reg_idx(ops[1])]
                sh = ops[3].split()
                op2, _ = self._eval_shift(self._parse_val(ops[2]), sh[0], int(sh[1].lstrip("#"), 0))
            else:
                raise NotImplementedError(s_full)
            if base_mn in ("add", "addw"): res = self._add(rn_val, op2, 0, setf)
            elif base_mn == "adc": res = self._add(rn_val, op2, self.c, setf)
            elif base_mn in ("sub", "subw"): res = self._sub(rn_val, op2, setf)
            elif base_mn == "sbc": res = self._add(rn_val, (~op2) & 0xFFFFFFFF, self.c, setf)
            elif base_mn == "rsb": res = self._sub(op2, rn_val, setf)
            elif base_mn == "and": res = rn_val & op2; (self._set_nz(res) if setf else None)
            elif base_mn == "orr": res = rn_val | op2; (self._set_nz(res) if setf else None)
            elif base_mn == "eor": res = rn_val ^ op2; (self._set_nz(res) if setf else None)
            elif base_mn == "bic": res = rn_val & (~op2 & 0xFFFFFFFF); (self._set_nz(res) if setf else None)
            self.regs[rd] = res
            return
        if base_mn == "clz":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])] & 0xFFFFFFFF
            self.regs[rd] = 32 if v == 0 else (32 - v.bit_length())
            return
        if base_mn in ("umull", "smull"):
            rlo, rhi = self._reg_idx(ops[0]), self._reg_idx(ops[1])
            a, b = self.regs[self._reg_idx(ops[2])], self.regs[self._reg_idx(ops[3])]
            if base_mn == "smull":
                a = a - 0x100000000 if (a & 0x80000000) else a
                b = b - 0x100000000 if (b & 0x80000000) else b
            p = (a * b) & 0xFFFFFFFFFFFFFFFF
            self.regs[rlo] = p & 0xFFFFFFFF
            self.regs[rhi] = (p >> 32) & 0xFFFFFFFF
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
            if len(ops) == 2:
                op2 = self._parse_val(ops[1])
            else:
                sh = ops[2].split()
                op2, _ = self._eval_shift(self._parse_val(ops[1]), sh[0], int(sh[1].lstrip("#"), 0))
            if base_mn == "cmp": self._sub(rn_val, op2, True)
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
        if base_mn == "udiv":
            rd = self._reg_idx(ops[0])
            a, b = self.regs[self._reg_idx(ops[1])], self.regs[self._reg_idx(ops[2])]
            self.regs[rd] = (a // b) if b else 0
            return
        if base_mn == "ubfx":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            lsb, w = int(ops[2].lstrip("#"), 0), int(ops[3].lstrip("#"), 0)
            self.regs[rd] = (v >> lsb) & ((1 << w) - 1)
            return
        if base_mn == "bfi":
            rd = self._reg_idx(ops[0])
            v = self.regs[self._reg_idx(ops[1])]
            lsb, w = int(ops[2].lstrip("#"), 0), int(ops[3].lstrip("#"), 0)
            mask = ((1 << w) - 1) << lsb
            self.regs[rd] = (self.regs[rd] & ~mask) | ((v << lsb) & mask)
            return
        if base_mn == "adr":
            rd = self._reg_idx(ops[0])
            imm = int(ops[1].lstrip("#"), 0)
            self.regs[rd] = (((pc + 4) & ~3) + imm) & 0xFFFFFFFF
            return
        raise NotImplementedError(f"Unsupported insn @ 0x{pc:08x} (thumb={self.thumb}): {s_full}")


if __name__ == "__main__":
    import json
    from pathlib import Path
    MOD = _paths.MOD_ROOT
    cp = (_paths.UNPACKED_DIR / "firmware.tar_unpacked/0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin").read_bytes()
    old_j = json.loads((MOD / "wave15_staging/highfps_ff60p/ff60p_lab_c2_v1.json").read_text(encoding="utf8"))

    sim = StrictARMv7Sim(cp)
    for s in old_j["sites"]:
        sim.write_bytes(int(s["ram_address"], 16), bytes.fromhex(s["new"]))

    # Simulate CamCore_Head(0x0820, side=3) on OLD Wave 15 ff60p_lab_c2_v1!
    req_va = 0x01b6f000
    sim.write_bytes(req_va, struct.pack("<IIII", 0x0820, 0, 3, 0))
    print("Simulating OLD Wave 15 ff60p_lab_c2_v1 CamCore_Head(0x0820)...")
    try:
        r = sim.call(0x002731f8, r0=req_va)
        print(f"  UNEXPECTED PASS: r0=0x{r:08x}")
    except AlignmentFault as e:
        print(f"  [REPRODUCED EXACT LIVE-SILICON CRASH!] {e}")
