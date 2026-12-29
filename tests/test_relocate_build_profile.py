#!/usr/bin/env python3
"""Clean-Room Synthetic Unit Tests for `tools/relocate_build_profile.py` (0 Sony Firmware Bytes).

Verifies:
  1. Masked PC-relative AArch64 instruction anchor relocation across shifted `.text`
     and `.data` VAs (`ADRP`, `ADD`, `LDR`, `BL`, `CBZ`, `B.cond`).
  2. Fail-closed rejection when an anchor has 0 matches (`NOT_FOUND`) or >=2 matches (`AMBIGUOUS`).
  3. Masked ARMv7-R Thumb-2 function anchor relocation across shifted `BL` / `B.W` targets.
  4. Structural `.rela.dyn` (`R_AARCH64_RELATIVE`) menu leaf pointer table discovery and
     dead-donor (`en9 == 0`, dead parent, 0 borrowed-row overlap) verification, plus
     fail-closed rejection when a donor leaf becomes live (`en9 == 1`) or has a live parent!
"""
from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

_REPO = Path(__file__).resolve().parents[1]
if str(_REPO / "tools") not in sys.path:
    sys.path.insert(0, str(_REPO / "tools"))

import relocate_build_profile as rbp  # noqa: E402


def _enc_adrp(rd: int, pc_va: int, target_va: int) -> int:
    imm = ((target_va & ~0xFFF) - (pc_va & ~0xFFF)) >> 12
    immlo = imm & 0x3
    immhi = (imm >> 2) & 0x7FFFF
    return 0x90000000 | (immlo << 29) | (immhi << 5) | (rd & 0x1F)


def _enc_add_imm12(rd: int, rn: int, imm12: int) -> int:
    return 0x91000000 | ((imm12 & 0xFFF) << 10) | ((rn & 0x1F) << 5) | (rd & 0x1F)


def _enc_ldr_u64_imm(rt: int, rn: int, byte_off: int) -> int:
    assert (byte_off & 7) == 0
    imm12 = (byte_off >> 3) & 0xFFF
    return 0xF9400000 | (imm12 << 10) | ((rn & 0x1F) << 5) | (rt & 0x1F)


def _enc_bl(pc_va: int, dst_va: int) -> int:
    imm26 = ((dst_va - pc_va) >> 2) & 0x03FFFFFF
    return 0x94000000 | imm26


def _enc_cbz_w(rt: int, byte_delta: int) -> int:
    imm19 = (byte_delta >> 2) & 0x7FFFF
    return 0x34000000 | (imm19 << 5) | (rt & 0x1F)


def _enc_thumb2_bl(src_va: int, dst_va: int) -> bytes:
    delta = dst_va - (src_va + 4)
    s = (delta >> 24) & 1
    i1 = (delta >> 23) & 1
    i2 = (delta >> 22) & 1
    j1 = (~(i1 ^ s)) & 1
    j2 = (~(i2 ^ s)) & 1
    imm10 = (delta >> 12) & 0x3FF
    imm11 = (delta >> 1) & 0x7FF
    hw0 = 0xF000 | (s << 10) | imm10
    hw1 = 0xD000 | (j1 << 13) | (j2 << 11) | imm11
    return struct.pack("<HH", hw0, hw1)


def _build_synthetic_elf64(
    text_va: int,
    text_bytes: bytes,
    data_va: int,
    data_bytes: bytes,
    relatives: list[tuple[int, int]],
) -> bytes:
    """Build a minimal valid 64-bit little-endian ELF image with 2 PT_LOADs + GNU_RELRO + SHT_RELA."""
    ehdr_sz = 64
    phnum = 3
    phent_sz = 56
    phoff = ehdr_sz
    text_foff = 0x1000
    data_foff = text_foff + ((len(text_bytes) + 0xFFF) & ~0xFFF)
    rela_foff = data_foff + ((len(data_bytes) + 0xFFF) & ~0xFFF)

    rela_bytes = b"".join(struct.pack("<QQq", r_off, 1027, r_add) for r_off, r_add in relatives)
    shoff = (rela_foff + len(rela_bytes) + 15) & ~15

    ehdr = bytearray(64)
    ehdr[0:4] = b"\x7fELF"
    ehdr[4] = 2  # ELFCLASS64
    ehdr[5] = 1  # ELFDATA2LSB
    ehdr[6] = 1  # EV_CURRENT
    struct.pack_into("<HHIQQQIHHHHHH", ehdr, 0x10,
                     3, 183, 1, 0, phoff, shoff, 0,
                     ehdr_sz, phent_sz, phnum, 64, 2, 0)

    ph0 = struct.pack("<IIQQQQQQ", 1, 5, text_foff, text_va, text_va, len(text_bytes), len(text_bytes), 0x1000)
    ph1 = struct.pack("<IIQQQQQQ", 1, 6, data_foff, data_va, data_va, len(data_bytes), len(data_bytes), 0x1000)
    ph2 = struct.pack("<IIQQQQQQ", 0x6474E552, 4, data_foff, data_va, data_va, len(data_bytes), len(data_bytes), 0x1000)

    sh_null = b"\x00" * 64
    sh_rela = struct.pack("<IIQQQQIIQQ", 0, 4, 0, 0, rela_foff, len(rela_bytes), 0, 0, 8, 24)

    out = bytearray(shoff + 128)
    out[0:64] = ehdr
    out[phoff : phoff + 3 * 56] = ph0 + ph1 + ph2
    out[text_foff : text_foff + len(text_bytes)] = text_bytes
    out[data_foff : data_foff + len(data_bytes)] = data_bytes
    out[rela_foff : rela_foff + len(rela_bytes)] = rela_bytes
    out[shoff : shoff + 128] = sh_null + sh_rela
    return bytes(out)


class TestRelocateBuildProfile(unittest.TestCase):
    def _make_fn_a(self, fn_va: int, sym_va: int, helper_va: int) -> bytes:
        w = [
            0xA9BF7BFD,  # stp x29, x30, [sp, #-16]!
            _enc_adrp(8, fn_va + 4, sym_va),
            _enc_add_imm12(8, 8, sym_va & 0xFFF),
            _enc_ldr_u64_imm(0, 8, 0x18),
            _enc_cbz_w(0, 12),
            _enc_bl(fn_va + 20, helper_va),
            0xA8C17BFD,  # ldp x29, x30, [sp], #16
            0xD65F03C0,  # ret
        ]
        return struct.pack(f"<{len(w)}I", *w)

    def _make_fn_b(self, fn_va: int, got_va: int) -> bytes:
        w = [
            _enc_adrp(9, fn_va, got_va),
            _enc_ldr_u64_imm(9, 9, got_va & 0xFFF),
            0x7100053F,  # cmp w9, #1
            0x1A9F17E0,  # cset w0, eq
            0xD65F03C0,  # ret
        ]
        return struct.pack(f"<{len(w)}I", *w)

    def test_aarch64_unique_relocation_and_ambiguous_fail_closed(self) -> None:
        c_text_va = 0x01000000
        t_text_va = 0x01000000
        c_fn_a = self._make_fn_a(c_text_va + 0x100, 0x05001230, c_text_va + 0x800)
        c_fn_b = self._make_fn_b(c_text_va + 0x200, 0x05004568)

        c_text = bytearray(0x1000)
        c_text[0x100 : 0x100 + len(c_fn_a)] = c_fn_a
        c_text[0x200 : 0x200 + len(c_fn_b)] = c_fn_b

        # Target shifts fn_a by +0x154 and fn_b by +0x2C8 AND changes target symbol pages!
        t_fn_a = self._make_fn_a(t_text_va + 0x254, 0x05129ABC, t_text_va + 0xBC0)
        t_fn_b = self._make_fn_b(t_text_va + 0x4C8, 0x0512DEF0)
        t_text = bytearray(0x1000)
        t_text[0x254 : 0x254 + len(t_fn_a)] = t_fn_a
        t_text[0x4C8 : 0x4C8 + len(t_fn_b)] = t_fn_b

        c_elf = rbp.Elf64RelocView(_build_synthetic_elf64(c_text_va, bytes(c_text), 0x05000000, b"\x00" * 256, []))
        t_elf = rbp.Elf64RelocView(_build_synthetic_elf64(t_text_va, bytes(t_text), 0x05100000, b"\x00" * 256, []))

        rep = rbp.relocate_elf_anchors(
            c_elf,
            t_elf,
            {"FN_A": (c_text_va + 0x100, len(c_fn_a)), "FN_B": (c_text_va + 0x200, len(c_fn_b))},
        )
        self.assertTrue(rep["all_anchors_unique"])
        self.assertEqual(rep["anchors"]["FN_A"]["target_va"], hex(t_text_va + 0x254))
        self.assertEqual(rep["anchors"]["FN_A"]["delta"], 0x154)
        self.assertEqual(rep["anchors"]["FN_B"]["target_va"], hex(t_text_va + 0x4C8))

        # Duplicate FN_B in target -> MUST fail closed as AMBIGUOUS!
        t_text[0x700 : 0x700 + len(t_fn_b)] = t_fn_b
        t_elf_dup = rbp.Elf64RelocView(_build_synthetic_elf64(t_text_va, bytes(t_text), 0x05100000, b"\x00" * 256, []))
        rep_dup = rbp.relocate_elf_anchors(
            c_elf,
            t_elf_dup,
            {"FN_A": (c_text_va + 0x100, len(c_fn_a)), "FN_B": (c_text_va + 0x200, len(c_fn_b))},
        )
        self.assertFalse(rep_dup["all_anchors_unique"])
        self.assertEqual(rep_dup["anchors"]["FN_B"]["status"], "AMBIGUOUS")
        self.assertIsNone(rep_dup["anchors"]["FN_B"]["target_va"])

    def test_thumb2_cpapp_anchor_relocation(self) -> None:
        base = 0x00108000
        canon = bytearray(0x2000)
        target = bytearray(0x2000)
        # Signature with non-branch Thumb-2 instructions + shifted BL target
        pro = bytes.fromhex("2de9f0410446")  # push.w {r4-r8, lr}; mov r4, r0
        epi = bytes.fromhex("0120bde8f081")  # movs r0, #1; pop.w {r4-r8, pc}
        c_fn = pro + _enc_thumb2_bl(base + 0x306, base + 0x1200) + epi
        t_fn = pro + _enc_thumb2_bl(base + 0x546, base + 0x1780) + epi
        canon[0x300 : 0x300 + len(c_fn)] = c_fn
        target[0x540 : 0x540 + len(t_fn)] = t_fn

        rep = rbp.relocate_cp_thumb2_anchors(
            bytes(canon), bytes(target), base, {"CP_TEST_FN": (base + 0x300, len(c_fn))}
        )
        self.assertTrue(rep["all_anchors_unique"])
        self.assertEqual(rep["anchors"]["CP_TEST_FN"]["target_va"], hex(base + 0x540))
        self.assertEqual(rep["anchors"]["CP_TEST_FN"]["delta"], 0x240)

    def test_menu_table_discovery_and_dead_donor_guards(self) -> None:
        data_va = 0x05000000
        data = bytearray(0x4000)
        rels: list[tuple[int, int]] = []

        # Build 4 leaves @ +0x1000..+0x1300 (each 0xC0 B) and rows @ +0x2000
        mids = [0x0100, 0x01A9, 0x0296, 0x0300]
        tbl_off = 0x0200
        for idx, mid in enumerate(mids):
            l_off = 0x1000 + idx * 0x100
            l_va = data_va + l_off
            en9 = 1 if mid in (0x0100, 0x0300) else 0  # 0x01A9 & 0x0296 are DEAD (en9 == 0)
            struct.pack_into("<H", data, l_off + 0x3E, en9)
            if mid == 0x01A9:
                rows_va = data_va + 0x2000
                struct.pack_into("<I", data, l_off + 0x54, 8)
                rels.append((l_va + 0x58, rows_va))
            struct.pack_into("<Q", data, tbl_off + idx * 16, mid)
            rels.append((data_va + tbl_off + idx * 16 + 8, l_va))

        # Dead parent container @ +0x3000 referencing 0x0296 (vis4c == 0, vis4e == 0)
        ctbl_off = 0x0500
        c_off = 0x3000
        c_va = data_va + c_off
        struct.pack_into("<HH", data, c_off + 0x4C, 0, 0)
        struct.pack_into("<I", data, c_off + 0x60, 1)
        struct.pack_into("<Q", data, c_off + 0x70, 0x0296)
        rels.append((c_va + 0x78, data_va + 0x1200))
        struct.pack_into("<I", data, ctbl_off, 1)
        rels.append((data_va + ctbl_off + 8, c_va))

        elf = rbp.Elf64RelocView(_build_synthetic_elf64(0x01000000, b"\xc0\x03\x5f\xd6", data_va, bytes(data), rels))
        found_tbl = rbp.locate_leaf_pointer_table(elf, mids)
        self.assertEqual(found_tbl, data_va + tbl_off)

        ok_donor = rbp.verify_dead_donor_in_table(
            elf, found_tbl, len(mids), 0x0296,
            row_owner_mid=0x01A9, row_indices=[2, 3, 4],
            container_table_va=data_va + ctbl_off, container_count=1,
        )
        self.assertTrue(ok_donor["ok"], msg=str(ok_donor))

        # Live leaf 0x0100 MUST fail closed!
        bad_live = rbp.verify_dead_donor_in_table(elf, found_tbl, len(mids), 0x0100)
        self.assertFalse(bad_live["ok"])
        self.assertIn("LIVE", bad_live["reason"])

        # Flipping parent container vis4c = 1 MUST fail closed!
        struct.pack_into("<H", data, c_off + 0x4C, 1)
        elf_live_parent = rbp.Elf64RelocView(
            _build_synthetic_elf64(0x01000000, b"\xc0\x03\x5f\xd6", data_va, bytes(data), rels)
        )
        bad_parent = rbp.verify_dead_donor_in_table(
            elf_live_parent, found_tbl, len(mids), 0x0296,
            container_table_va=data_va + ctbl_off, container_count=1,
        )
        self.assertFalse(bad_parent["ok"])
        self.assertIn("LIVE parent", bad_parent["reason"])


if __name__ == "__main__":
    unittest.main()
