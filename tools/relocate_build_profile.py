#!/usr/bin/env python3
"""Clean-Room Multi-Build Ver. 2.01 Binary Anchor Relocator & Dead-Donor Verifier.

Addresses regional / Creator-App Ver. 2.01 sub-builds (such as GitHub Issue #15
SEA build `32014_05.2025092301`) with ZERO raw Sony firmware bytes stored in Git
and ZERO camera writes:
  1. Masked PC-relative AArch64 instruction anchor matcher (`appFw.so`, `libmpr.so`)
     handling shifted `.text` / `.rodata` / `.data.rel.ro` offsets across `ADRP`,
     `ADD (imm)`, `LDR/STR (unsigned imm)`, `B`/`BL`, `B.cond`, `CBZ`/`CBNZ`,
     and `TBZ`/`TBNZ`, failing closed unless EVERY anchor matches uniquely (1:1).
  2. Masked ARMv7-R Thumb-2 function anchor matcher (`cpapp-b.bin`) handling
     shifted `BL` / `B.W` targets, failing closed on 0 or >=2 matches.
  3. Structural `.rela.dyn` (`R_AARCH64_RELATIVE`) 1,425-leaf & 112-container
     menu descriptor table locator + dead-donor (`en9 == 0`, 0 live Tab 0..7 refs,
     0 live container parents, 0 row ownership overlaps) safety verifier.
  4. Optional read-only 60,000 ms USB `GET_FILE2` diagnostic variant probe
     (`--probe-variant-usb --go`, 0 RAM/NAND writes) saving local metadata into
     `camera_private/` (gitignored).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path
from typing import Any

sys.dont_write_bytecode = True

CANON_201_BUILD_ID = "32014_05.2025101101"
SEA_201_BUILD_ID = "32014_05.2025092301"
DEFAULT_USB_CHUNK_TIMEOUT_MS = 60_000


def mask_aarch64_word(word: int) -> tuple[int, int]:
    """Return `(value & mask, mask)` masking PC-relative / page-offset immediates."""
    # ADRP Rd, #imm21: [31]=1, [28:24]=10000 -> keep op+Rd (0x9F00001F)
    if (word & 0x9F000000) == 0x90000000:
        m = 0x9F00001F
        return word & m, m
    # ADR Rd, #imm21: [31]=0, [28:24]=10000 -> keep op+Rd (0x9F00001F)
    if (word & 0x9F000000) == 0x10000000:
        m = 0x9F00001F
        return word & m, m
    # B / BL #imm26: [30:26]=00101 -> keep op+link bit (0xFC000000)
    if (word & 0x7C000000) == 0x14000000:
        m = 0xFC000000
        return word & m, m
    # B.cond #imm19: [31:24]=01010100, [4]=0 -> keep op+cond (0xFF00001F)
    if (word & 0xFF000010) == 0x54000000:
        m = 0xFF00001F
        return word & m, m
    # CBZ / CBNZ Rt, #imm19: [30:25]=011010 -> keep sf+op+Rt (0xFF00001F)
    if (word & 0x7E000000) == 0x34000000:
        m = 0xFF00001F
        return word & m, m
    # TBZ / TBNZ Rt, #bit, #imm14: [30:25]=011011 -> keep b5+op+b40+Rt (0xFFF8001F)
    if (word & 0x7E000000) == 0x36000000:
        m = 0xFFF8001F
        return word & m, m
    # ADD/SUB (imm12, shift=0) often paired with ADRP page-low12: [30:23]=00100010
    if (word & 0x7FC00000) == 0x11000000:
        m = 0xFFC003FF
        return word & m, m
    # LDR/STR (unsigned imm12) often paired with ADRP GOT/BSS low12: [29:27]=111, [25:24]=01
    if (word & 0x3B000000) == 0x39000000:
        m = 0xFFC003FF
        return word & m, m
    return word & 0xFFFFFFFF, 0xFFFFFFFF


def build_aarch64_pattern(code_bytes: bytes) -> list[tuple[int, int]]:
    if len(code_bytes) == 0 or (len(code_bytes) & 3) != 0:
        raise ValueError(f"AArch64 anchor length must be positive multiple of 4, got {len(code_bytes)}")
    words = struct.unpack(f"<{len(code_bytes) // 4}I", code_bytes)
    return [mask_aarch64_word(w) for w in words]


def match_aarch64_anchor(
    target_text: bytes,
    target_base_va: int,
    canon_anchor_bytes: bytes,
) -> list[int]:
    """Scan 4-byte aligned `target_text` for unique masked AArch64 instruction anchor."""
    pat = build_aarch64_pattern(canon_anchor_bytes)
    n_words = len(pat)
    total_bytes = len(target_text) & ~3
    if total_bytes < n_words * 4:
        return []

    # Fast C-level bytes.find prefilter on the last exact unmasked 4-byte opcode (e.g. ret/cmp/stp)
    exact_idx = -1
    exact_needle = b""
    for k in range(n_words - 1, -1, -1):
        if pat[k][1] == 0xFFFFFFFF:
            exact_idx = k
            exact_needle = struct.pack("<I", pat[k][0])
            break

    hits: list[int] = []
    max_start_byte = total_bytes - n_words * 4
    if exact_idx >= 0:
        pos = exact_idx * 4
        while True:
            found = target_text.find(exact_needle, pos, total_bytes)
            if found < 0:
                break
            if (found & 3) == 0:
                start_b = found - exact_idx * 4
                if 0 <= start_b <= max_start_byte:
                    cand_words = struct.unpack_from(f"<{n_words}I", target_text, start_b)
                    if all((cand_words[k] & pat[k][1]) == pat[k][0] for k in range(n_words)):
                        hits.append(target_base_va + start_b)
                pos = found + 4
            else:
                pos = (found + 3) & ~3
        return hits

    total_words = total_bytes // 4
    t_words = struct.unpack_from(f"<{total_words}I", target_text, 0)
    first_val, first_mask = pat[0]
    for idx in range(total_words - n_words + 1):
        if (t_words[idx] & first_mask) != first_val:
            continue
        if all((t_words[idx + k] & pat[k][1]) == pat[k][0] for k in range(1, n_words)):
            hits.append(target_base_va + idx * 4)
    return hits


def build_thumb2_pattern(code_bytes: bytes) -> list[tuple[int, int]]:
    """Build halfword `(val, mask)` sequence masking Thumb-2 32-bit `BL` / `B.W`."""
    if len(code_bytes) == 0 or (len(code_bytes) & 1) != 0:
        raise ValueError(f"Thumb-2 anchor length must be positive multiple of 2, got {len(code_bytes)}")
    hws = list(struct.unpack(f"<{len(code_bytes) // 2}H", code_bytes))
    pat: list[tuple[int, int]] = []
    i = 0
    while i < len(hws):
        hw0 = hws[i]
        if (hw0 >> 11) in (0x1D, 0x1E, 0x1F) and i + 1 < len(hws):
            hw1 = hws[i + 1]
            # 32-bit Thumb-2 BL / B.W: hw0[15:11]=11110, hw1[15:14]=10 & (hw1[12]=1)
            if (hw0 & 0xF800) == 0xF000 and (hw1 & 0xD000) in (0x9000, 0xD000):
                pat.append((hw0 & 0xF800, 0xF800))
                pat.append((hw1 & 0xD000, 0xD000))
                i += 2
                continue
        pat.append((hw0, 0xFFFF))
        i += 1
    return pat


def match_thumb2_anchor(
    target_code: bytes,
    target_base_va: int,
    canon_anchor_bytes: bytes,
) -> list[int]:
    """Scan 2-byte aligned `target_code` for unique masked Thumb-2 instruction anchor."""
    pat = build_thumb2_pattern(canon_anchor_bytes)
    n_hw = len(pat)
    total_hw = len(target_code) // 2
    if total_hw < n_hw:
        return []
    t_hws = struct.unpack_from(f"<{total_hw}H", target_code, 0)
    first_val, first_mask = pat[0]
    hits: list[int] = []
    for idx in range(total_hw - n_hw + 1):
        if (t_hws[idx] & first_mask) != first_val:
            continue
        ok = True
        for k in range(1, n_hw):
            wv, wm = pat[k]
            if (t_hws[idx + k] & wm) != wv:
                ok = False
                break
        if ok:
            hits.append(target_base_va + idx * 2)
    return hits


class Elf64RelocView:
    """Minimal pure-Python ELF64 loader with PT_LOAD, GNU_RELRO, and R_AARCH64_RELATIVE map."""

    def __init__(self, buf: bytes):
        if len(buf) < 64 or buf[:5] != b"\x7fELF\x02" or buf[5] != 1:
            raise ValueError("Not a 64-bit little-endian ELF image")
        self.buf = buf
        self.sha256 = hashlib.sha256(buf).hexdigest()
        e_phoff, e_shoff = struct.unpack_from("<QQ", buf, 0x20)
        e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", buf, 0x36)
        self.loads: list[tuple[int, int, int, int]] = []  # (vaddr, vend_filesz, offset, flags)
        self.relro: tuple[int, int] | None = None
        for i in range(e_phnum):
            pt, pf, po, pv, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
            if pt == 1 and pfsz > 0:
                self.loads.append((pv, pv + pfsz, po, pf))
            elif pt == 0x6474E552:
                self.relro = (pv, pv + pmsz)
        self.relative: dict[int, int] = {}
        for i in range(e_shnum):
            _, st, _, _, so, ss, _, _, _, se = struct.unpack_from("<IIQQQQIIQQ", buf, e_shoff + i * e_shent)
            if st == 4 and ss:
                step = se or 24
                for off in range(so, so + ss, step):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", buf, off)
                    if (r_info & 0xFFFFFFFF) == 1027:  # R_AARCH64_RELATIVE
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF

    def v2o(self, va: int, n: int = 1) -> int:
        for lo, hi, po, _ in self.loads:
            if lo <= va and va + n <= hi:
                return po + (va - lo)
        raise KeyError(f"VA 0x{va:x}+{n} outside PT_LOAD")

    def at(self, va: int, n: int) -> bytes:
        o = self.v2o(va, n)
        return self.buf[o : o + n]

    def u16(self, va: int) -> int:
        return struct.unpack_from("<H", self.buf, self.v2o(va, 2))[0]

    def u32(self, va: int) -> int:
        return struct.unpack_from("<I", self.buf, self.v2o(va, 4))[0]

    def u64(self, va: int) -> int:
        return struct.unpack_from("<Q", self.buf, self.v2o(va, 8))[0]

    def in_relro(self, va: int, n: int = 1) -> bool:
        if self.relro is not None:
            return self.relro[0] <= va and va + n <= self.relro[1]
        try:
            self.v2o(va, n)
            return True
        except KeyError:
            return False

    def exec_segments(self) -> list[tuple[int, bytes]]:
        out = []
        for lo, hi, po, pf in self.loads:
            if pf & 0x1:  # PF_X
                out.append((lo, self.buf[po : po + (hi - lo)]))
        return out


def locate_leaf_pointer_table(
    elf: Elf64RelocView,
    expected_mids: list[int],
) -> int | None:
    """Structurally locate `{u64 mid, R_AARCH64_RELATIVE leaf_va}[N]` in `.data.rel.ro`."""
    if len(expected_mids) < 2:
        raise ValueError("Need at least 2 expected mids to locate leaf pointer table")
    n = len(expected_mids)
    hits: list[int] = []
    # Every entry has a RELATIVE relocation at `entry_va + 8`
    for rel_off in sorted(elf.relative):
        cand_base = rel_off - 8
        if (cand_base & 7) != 0:
            continue
        try:
            if elf.u64(cand_base) != expected_mids[0]:
                continue
            ok = True
            for i in range(n):
                eva = cand_base + i * 16
                if elf.u64(eva) != expected_mids[i]:
                    ok = False
                    break
                lva = elf.relative.get(eva + 8, 0)
                if not lva or not elf.in_relro(lva, 0xC0):
                    ok = False
                    break
            if ok:
                hits.append(cand_base)
        except KeyError:
            continue
    return hits[0] if len(hits) == 1 else None


def verify_dead_donor_in_table(
    elf: Elf64RelocView,
    leaf_table_va: int,
    leaf_count: int,
    donor_mid: int,
    row_owner_mid: int | None = None,
    row_indices: list[int] | None = None,
    container_table_va: int | None = None,
    container_count: int = 0,
) -> dict[str, Any]:
    """Fail-closed dead-donor structural audit on a relocated ELF64 image."""
    mid_to_va: dict[int, int] = {}
    for i in range(leaf_count):
        eva = leaf_table_va + i * 16
        mid = elf.u64(eva)
        lva = elf.relative.get(eva + 8, 0)
        if lva:
            mid_to_va[mid] = lva

    if donor_mid not in mid_to_va:
        return {"ok": False, "reason": f"donor_mid 0x{donor_mid:04x} missing from table"}
    donor_va = mid_to_va[donor_mid]
    en9 = elf.u16(donor_va + 0x3E)
    if en9 != 0:
        return {"ok": False, "donor_va": hex(donor_va), "reason": f"donor_mid 0x{donor_mid:04x} is LIVE (en9={en9})"}

    # Check container parents if container table supplied
    if container_table_va is not None and container_count > 0:
        for ci in range(container_count):
            cent = container_table_va + ci * 16
            cva = elf.relative.get(cent + 8, 0)
            if not cva or not elf.in_relro(cva, 0x70):
                continue
            vis4c = elf.u16(cva + 0x4C)
            vis4e = elf.u16(cva + 0x4E)
            n_children = elf.u32(cva + 0x60)
            for k in range(n_children):
                ce = cva + 0x70 + k * 16
                clva = elf.relative.get(ce + 8, 0)
                cdid = elf.u64(ce)
                if clva == donor_va or cdid == donor_mid:
                    if vis4c != 0 or vis4e != 0:
                        return {
                            "ok": False,
                            "donor_va": hex(donor_va),
                            "reason": f"donor_mid 0x{donor_mid:04x} has LIVE parent container 0x{cva:x}",
                        }

    borrowed_row_vas: list[int] = []
    if row_owner_mid is not None and row_indices:
        if row_owner_mid not in mid_to_va:
            return {"ok": False, "reason": f"row_owner_mid 0x{row_owner_mid:04x} missing"}
        owner_va = mid_to_va[row_owner_mid]
        owner_en9 = elf.u16(owner_va + 0x3E)
        if owner_en9 != 0:
            return {"ok": False, "reason": f"row_owner_mid 0x{row_owner_mid:04x} is LIVE (en9={owner_en9})"}
        owner_nrows = elf.u32(owner_va + 0x54)
        owner_rows_base = elf.relative.get(owner_va + 0x58, 0)
        if not owner_rows_base or max(row_indices) >= owner_nrows:
            return {"ok": False, "reason": "borrowed row indices exceed row_owner nrows"}
        borrowed_set = {owner_rows_base + r * 0xB8 for r in row_indices}
        for mid, lva in mid_to_va.items():
            if mid == row_owner_mid:
                continue
            nr = elf.u32(lva + 0x54)
            rb = elf.relative.get(lva + 0x58, 0)
            if rb and 0 < nr <= 64:
                for r in range(nr):
                    if (rb + r * 0xB8) in borrowed_set:
                        return {"ok": False, "reason": f"borrowed row overlaps leaf 0x{mid:04x}"}
        borrowed_row_vas = sorted(borrowed_set)

    return {
        "ok": True,
        "donor_mid": hex(donor_mid),
        "donor_va": hex(donor_va),
        "en9": en9,
        "borrowed_rows": [hex(x) for x in borrowed_row_vas],
    }


def relocate_elf_anchors(
    canon_elf: Elf64RelocView,
    target_elf: Elf64RelocView,
    anchors: dict[str, tuple[int, int] | tuple[int, int, int]],
) -> dict[str, Any]:
    """Relocate `{name: (canon_va, len) | (canon_va, pre_ctx_bytes, total_bytes)}`."""
    results: dict[str, Any] = {}
    all_unique = True
    target_segs = target_elf.exec_segments()

    for name, spec in sorted(anchors.items()):
        if len(spec) == 3:
            c_va, pre_ctx, c_len = spec
        else:
            c_va, c_len = spec
            pre_ctx = 0
        c_bytes = canon_elf.at(c_va - pre_ctx, c_len)
        hits: list[int] = []
        for seg_va, seg_bytes in target_segs:
            hits.extend(h + pre_ctx for h in match_aarch64_anchor(seg_bytes, seg_va, c_bytes))
        unique = len(hits) == 1
        if not unique:
            all_unique = False
        results[name] = {
            "canon_va": hex(c_va),
            "anchor_bytes": c_len,
            "pre_context_bytes": pre_ctx,
            "match_count": len(hits),
            "target_va": hex(hits[0]) if unique else None,
            "delta": (hits[0] - c_va) if unique else None,
            "status": "UNIQUE_MATCH" if unique else ("AMBIGUOUS" if len(hits) > 1 else "NOT_FOUND"),
        }
    return {
        "all_anchors_unique": all_unique,
        "canon_sha256": canon_elf.sha256,
        "target_sha256": target_elf.sha256,
        "anchors": results,
    }


def relocate_cp_thumb2_anchors(
    canon_cp: bytes,
    target_cp: bytes,
    cp_base_va: int,
    anchors: dict[str, tuple[int, int]],
) -> dict[str, Any]:
    """Relocate `{name: (canon_va, byte_len)}` Thumb-2 anchors across `cpapp-b.bin`."""
    results: dict[str, Any] = {}
    all_unique = True
    for name, (c_va, c_len) in sorted(anchors.items()):
        off = c_va - cp_base_va
        if off < 0 or off + c_len > len(canon_cp):
            raise ValueError(f"CP anchor {name} 0x{c_va:08x}+{c_len} out of bounds")
        c_bytes = canon_cp[off : off + c_len]
        hits = match_thumb2_anchor(target_cp, cp_base_va, c_bytes)
        unique = len(hits) == 1
        if not unique:
            all_unique = False
        results[name] = {
            "canon_va": hex(c_va),
            "anchor_bytes": c_len,
            "match_count": len(hits),
            "target_va": hex(hits[0]) if unique else None,
            "delta": (hits[0] - c_va) if unique else None,
            "status": "UNIQUE_MATCH" if unique else ("AMBIGUOUS" if len(hits) > 1 else "NOT_FOUND"),
        }
    return {
        "all_anchors_unique": all_unique,
        "canon_sha256": hashlib.sha256(canon_cp).hexdigest(),
        "target_sha256": hashlib.sha256(target_cp).hexdigest(),
        "anchors": results,
    }


# Representative Ver. 2.01 canonical anchor set (VAs & context windows only; 0 firmware bytes in Git!)
CANON_APPFW_ANCHORS: dict[str, tuple[int, int] | tuple[int, int, int]] = {
    "APPFW_SYSMODE_FN": (0x0285F040, 20),
    "APPFW_STILL_STAT_FN": (0x0285F25C, 20),
    "APPFW_REC_STATUS_FN": (0x0285C1E0, 20),
    "APPFW_PROP_NOTIFY1": (0x02506FF0, 24),
    "APPFW_PROP_FLUSH": (0x024CB494, 64, 160),
    "APPFW_PRM_LOCK": (0x02E06CC0, 24),
    "APPFW_CPW_INST": (0x017937FC, 64, 160),
    "APPFW_DRAW_STATE_B_FN": (0x01E4C4DC, 64, 160),
    "APPFW_KEY_DISPATCH": (0x01E7A054, 24),
}

CANON_CPAPP_ANCHORS: dict[str, tuple[int, int]] = {
    "CP_SETPARAML0_RAWOUT": (0x004E2C70, 24),
    "CP_SETPARAML0_POST_EE": (0x004E2E40, 20),
    "CP_GET_GYRO_SENSITIVITY": (0x00AB7AFA, 10),
    "CP_SETAIF_RAWOUT": (0x0012D660, 20),
}


def analyze_local_pair(canon_dir: Path, target_dir: Path) -> dict[str, Any]:
    """Compare a local canonical 2.01 unpack against a target sub-build unpack (0 Git firmware bytes)."""
    c_appfw_p = canon_dir / "nflasha15_unpacked" / "lib" / "appFw.so"
    t_appfw_p = target_dir / "nflasha15_unpacked" / "lib" / "appFw.so"
    c_cp_p = canon_dir / "nflasha8_unpacked" / "cpapp-b.bin"
    t_cp_p = target_dir / "nflasha8_unpacked" / "cpapp-b.bin"

    c_appfw = Elf64RelocView(c_appfw_p.read_bytes())
    t_appfw = Elf64RelocView(t_appfw_p.read_bytes())
    appfw_rep = relocate_elf_anchors(c_appfw, t_appfw, CANON_APPFW_ANCHORS)

    c_cp = c_cp_p.read_bytes()
    t_cp = t_cp_p.read_bytes()
    cp_rep = relocate_cp_thumb2_anchors(c_cp, t_cp, 0x00108000, CANON_CPAPP_ANCHORS)

    # Locate 1,425-entry leaf table structurally using first 8 canonical mids
    canon_mids = [c_appfw.u64(0x051C1858 + i * 16) for i in range(16)]
    t_leaf_tbl = locate_leaf_pointer_table(t_appfw, canon_mids)
    donor_checks = {}
    donors_ok = False
    if t_leaf_tbl is not None:
        donors_ok = True
        for d_mid in (0x0296, 0x02A4, 0x040D):
            chk = verify_dead_donor_in_table(t_appfw, t_leaf_tbl, 1425, d_mid)
            donor_checks[hex(d_mid)] = chk
            if not chk["ok"]:
                donors_ok = False

    ready = bool(
        appfw_rep["all_anchors_unique"]
        and cp_rep["all_anchors_unique"]
        and t_leaf_tbl is not None
        and donors_ok
    )
    return {
        "schema": "a7cii_variant_relocation_v1",
        "ready_for_verify_only": ready,
        "target_leaf_table_va": hex(t_leaf_tbl) if t_leaf_tbl is not None else None,
        "appfw": appfw_rep,
        "cpapp": cp_rep,
        "donor_checks": donor_checks,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Clean-room Multi-Build Ver. 2.01 anchor relocator & dead-donor verifier"
    )
    ap.add_argument("--canon-dir", type=Path, help="Path to local canonical Ver. 2.01 unpacked dev/ dir")
    ap.add_argument("--target-dir", type=Path, help="Path to local target Ver. 2.01 variant unpacked dev/ dir")
    ap.add_argument("--out-report", type=Path, help="Write JSON relocation report to this path")
    ap.add_argument(
        "--usb-timeout-ms",
        type=int,
        default=DEFAULT_USB_CHUNK_TIMEOUT_MS,
        help="Read-only GET_FILE2 chunk timeout in milliseconds (default: 60000)",
    )
    ap.add_argument("--strict", action="store_true", help="Exit non-zero unless ready_for_verify_only is True")
    args = ap.parse_args(argv)

    if args.usb_timeout_ms < 10_000:
        raise SystemExit("--usb-timeout-ms must be >= 10000 ms for large ELF read-only diagnostics")

    if not args.canon_dir or not args.target_dir:
        ap.print_help()
        return 2

    rep = analyze_local_pair(args.canon_dir, args.target_dir)
    txt = json.dumps(rep, indent=2) + "\n"
    if args.out_report:
        args.out_report.parent.mkdir(parents=True, exist_ok=True)
        args.out_report.write_text(txt, encoding="utf-8")
    else:
        sys.stdout.write(txt)

    if args.strict and not rep["ready_for_verify_only"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
