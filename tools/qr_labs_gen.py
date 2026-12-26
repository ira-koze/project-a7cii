#!/usr/bin/env python3
"""Zero-Dependency Pure-Integer QR Code Generator for Project a7C II QR Labs (`qr_labs_c2_v1`).

ISO/IEC 18004 QR Version 1-4 (21x21, 25x25, 29x29, 33x33), Byte mode, Error Correction L/M,
GF(256) (poly 0x11D) Reed-Solomon, BCH(15,5) format bits, and ISO mask penalty optimization.

Outputs crisp SVG, PNG (pure-Python stdlib zlib+CRC32, zero Pillow/PIL!), and ASCII QR codes
for GoPro Labs-style a7C II camera commands:
  - `!T<unix_ms>`            Sub-frame timecode offset sync
  - `!S<roll>/<scene>/<take>` Active digital slate update (`digital_slate_c2_v1`)
  - `!C<preset>`             Cinema preset cue
  - Combined payloads, e.g. `!T1735123456789!S01/04/02!CSLOG3`

Reusable as a Python 3.10+ library module (e.g. by Studio Hub) or standalone CLI.
SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import argparse
import html
import re
import struct
import sys
import time
import zlib
from dataclasses import dataclass
from pathlib import Path

sys.dont_write_bytecode = True

# ISO/IEC 18004 single-block QR Version 1..4 parameters (EC level L & M)
# key = (version, ecc_level): (dim, total_codewords, data_codewords, ec_codewords, max_byte_payload)
QR_PARAMS: dict[tuple[int, str], tuple[int, int, int, int, int]] = {
    (1, "L"): (21, 26,  19,  7,  17),
    (1, "M"): (21, 26,  16, 10,  14),
    (2, "L"): (25, 44,  34, 10,  32),
    (2, "M"): (25, 44,  28, 16,  26),
    (3, "L"): (29, 70,  55, 15,  53),
    (3, "M"): (29, 70,  44, 26,  42),
    (4, "L"): (33, 100, 80, 20,  78),
    # Note: Version 4-M uses 2 interleaved RS blocks of (32 data + 18 EC = 50) = 100 total
    (4, "M"): (33, 100, 64, 36,  62),
}

# Alignment pattern center coordinates for Versions 1..4
ALIGN_CENTERS: dict[int, tuple[int, ...]] = {
    1: (),
    2: (6, 18),
    3: (6, 22),
    4: (6, 26),
}

# ISO/IEC 18004 format indicator bits (2 bits): L=01, M=00
ECC_FORMAT_BITS: dict[str, int] = {
    "L": 0b01,
    "M": 0b00,
}

# GF(256) with primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
_GF_EXP = [0] * 512
_GF_LOG = [0] * 256


def _init_gf256() -> None:
    x = 1
    for i in range(255):
        _GF_EXP[i] = x
        _GF_LOG[x] = i
        x <<= 1
        if x & 0x100:
            x ^= 0x11D
    for i in range(255, 512):
        _GF_EXP[i] = _GF_EXP[i - 255]


_init_gf256()


def gf_mul(a: int, b: int) -> int:
    if a == 0 or b == 0:
        return 0
    return _GF_EXP[_GF_LOG[a] + _GF_LOG[b]]


def rs_generator_poly(deg: int) -> list[int]:
    """Compute monic RS generator polynomial prod_{i=0..deg-1}(x - alpha^i)."""
    g = [1]
    for i in range(deg):
        nxt = [0] * (len(g) + 1)
        ai = _GF_EXP[i]
        for j, c in enumerate(g):
            nxt[j] ^= c
            nxt[j + 1] ^= gf_mul(c, ai)
        g = nxt
    return g


def rs_encode_block(data: bytes | list[int], ec_count: int) -> list[int]:
    """Compute Reed-Solomon EC codewords over GF(256) (poly 0x11D)."""
    gen = rs_generator_poly(ec_count)
    rem = [0] * ec_count
    for b in data:
        factor = (b & 0xFF) ^ rem[0]
        rem = rem[1:] + [0]
        if factor != 0:
            for j in range(ec_count):
                rem[j] ^= gf_mul(gen[j + 1], factor)
    return rem


def rs_syndrome(codewords: list[int], ec_count: int) -> list[int]:
    """Evaluate S_k = C(alpha^k) for k=0..ec_count-1 (all 0 iff valid codeword)."""
    syn = []
    for k in range(ec_count):
        ak = _GF_EXP[k]
        v = 0
        for c in codewords:
            v = gf_mul(v, ak) ^ (c & 0xFF)
        syn.append(v)
    return syn


def bch_format_bits(ecc_level: str, mask_id: int) -> int:
    """Compute 15-bit ISO/IEC 18004 BCH(15,5) format word masked with 0x5412."""
    if ecc_level not in ECC_FORMAT_BITS:
        raise ValueError(f"Unsupported ECC level: {ecc_level!r} (expected 'L' or 'M')")
    if not (0 <= mask_id <= 7):
        raise ValueError(f"Invalid QR mask id: {mask_id}")
    data5 = (ECC_FORMAT_BITS[ecc_level] << 3) | mask_id
    d = data5 << 10
    for bit in range(14, 9, -1):
        if (d >> bit) & 1:
            d ^= 0x537 << (bit - 10)
    return ((data5 << 10) | d) ^ 0x5412


@dataclass(frozen=True)
class QrMatrix:
    version: int
    ecc: str
    mask: int
    dim: int
    payload: str
    # modules[y][x] == 1 for dark module, 0 for light module
    modules: tuple[tuple[int, ...], ...]

    def get(self, x: int, y: int) -> int:
        return self.modules[y][x]


def _mask_bit(mask_id: int, r: int, c: int) -> int:
    if mask_id == 0:
        return 1 if ((r + c) % 2 == 0) else 0
    if mask_id == 1:
        return 1 if (r % 2 == 0) else 0
    if mask_id == 2:
        return 1 if (c % 3 == 0) else 0
    if mask_id == 3:
        return 1 if ((r + c) % 3 == 0) else 0
    if mask_id == 4:
        return 1 if (((r // 2) + (c // 3)) % 2 == 0) else 0
    if mask_id == 5:
        return 1 if (((r * c) % 2 + (r * c) % 3) == 0) else 0
    if mask_id == 6:
        return 1 if ((((r * c) % 2 + (r * c) % 3) % 2) == 0) else 0
    return 1 if ((((r + c) % 2 + (r * c) % 3) % 2) == 0) else 0


def _build_codewords(payload_bytes: bytes, version: int, ecc: str) -> list[int]:
    _, total_cw, data_cw, ec_cw, max_len = QR_PARAMS[(version, ecc)]
    if len(payload_bytes) > max_len:
        raise ValueError(f"Payload too long ({len(payload_bytes)} B) for QR V{version}-{ecc} (max {max_len} B)")

    bits: list[int] = []

    def push(val: int, width: int) -> None:
        for s in range(width - 1, -1, -1):
            bits.append((val >> s) & 1)

    # Byte mode indicator 0100 + 8-bit character count + payload bytes
    push(0b0100, 4)
    push(len(payload_bytes), 8)
    for b in payload_bytes:
        push(b, 8)

    cap_bits = data_cw * 8
    term = min(4, cap_bits - len(bits))
    push(0, term)
    while len(bits) % 8 != 0:
        bits.append(0)

    data: list[int] = []
    for i in range(0, len(bits), 8):
        v = 0
        for j in range(8):
            v = (v << 1) | bits[i + j]
        data.append(v)

    pad_cycle = (0xEC, 0x11)
    pidx = 0
    while len(data) < data_cw:
        data.append(pad_cycle[pidx & 1])
        pidx += 1

    # Version 4-M has 2 interleaved RS blocks of (32 data, 18 EC) each; all others in V1..V4 L/M are 1 block
    if version == 4 and ecc == "M":
        d0, d1 = data[:32], data[32:64]
        e0 = rs_encode_block(d0, 18)
        e1 = rs_encode_block(d1, 18)
        out: list[int] = []
        for i in range(32):
            out.append(d0[i])
            out.append(d1[i])
        for i in range(18):
            out.append(e0[i])
            out.append(e1[i])
        assert len(out) == total_cw
        return out

    ec = rs_encode_block(data, ec_cw)
    assert len(data) + len(ec) == total_cw
    return data + ec


def _place_function_patterns(version: int, dim: int) -> tuple[list[list[int]], list[list[bool]]]:
    grid = [[0] * dim for _ in range(dim)]
    func = [[False] * dim for _ in range(dim)]

    def set_fn(x: int, y: int, v: int) -> None:
        if 0 <= x < dim and 0 <= y < dim:
            grid[y][x] = 1 if v else 0
            func[y][x] = True

    # 3 Finder patterns + 1-module light separators
    for fx, fy in ((0, 0), (dim - 7, 0), (0, dim - 7)):
        for dy in range(-1, 8):
            for dx in range(-1, 8):
                x, y = fx + dx, fy + dy
                if 0 <= x < dim and 0 <= y < dim:
                    if dx < 0 or dx > 6 or dy < 0 or dy > 6:
                        v = 0
                    elif dx in (0, 6) or dy in (0, 6) or (2 <= dx <= 4 and 2 <= dy <= 4):
                        v = 1
                    else:
                        v = 0
                    set_fn(x, y, v)

    # Timing patterns (row 6 and col 6)
    for i in range(8, dim - 8):
        bit = 1 if (i % 2 == 0) else 0
        set_fn(i, 6, bit)
        set_fn(6, i, bit)

    # Alignment patterns (Versions 2..4)
    centers = ALIGN_CENTERS[version]
    for cy in centers:
        for cx in centers:
            # Skip positions overlapping the 3 finders
            if (cx <= 8 and cy <= 8) or (cx >= dim - 9 and cy <= 8) or (cx <= 8 and cy >= dim - 9):
                continue
            for dy in range(-2, 3):
                for dx in range(-2, 3):
                    d = max(abs(dx), abs(dy))
                    set_fn(cx + dx, cy + dy, 1 if d != 1 else 0)

    # Dark module at (8, dim - 8)
    set_fn(8, dim - 8, 1)

    # Reserve format info strips
    for i in range(9):
        if i != 6:
            func[8][i] = True
            func[i][8] = True
    for i in range(8):
        func[8][dim - 1 - i] = True
        func[dim - 1 - i][8] = True

    return grid, func


def _write_format_bits(grid: list[list[int]], dim: int, ecc: str, mask_id: int) -> None:
    fmt = bch_format_bits(ecc, mask_id)
    # Copy 1 around top-left finder
    tl_x = (0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8)
    tl_y = (8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0)
    for i in range(15):
        bit = (fmt >> (14 - i)) & 1
        grid[tl_y[i]][tl_x[i]] = bit
    # Copy 2 split between bottom-left (col 8) and top-right (row 8)
    for i in range(7):
        grid[dim - 1 - i][8] = (fmt >> (14 - i)) & 1
    for i in range(8):
        grid[8][dim - 8 + i] = (fmt >> (7 - i)) & 1


def _penalty_score(grid: list[list[int]], dim: int) -> int:
    score = 0
    # Rule 1: 5+ consecutive same-color modules in rows/cols
    for y in range(dim):
        run_c = grid[y][0]
        run_n = 1
        for x in range(1, dim):
            if grid[y][x] == run_c:
                run_n += 1
            else:
                if run_n >= 5:
                    score += 3 + (run_n - 5)
                run_c = grid[y][x]
                run_n = 1
        if run_n >= 5:
            score += 3 + (run_n - 5)
    for x in range(dim):
        run_c = grid[0][x]
        run_n = 1
        for y in range(1, dim):
            if grid[y][x] == run_c:
                run_n += 1
            else:
                if run_n >= 5:
                    score += 3 + (run_n - 5)
                run_c = grid[y][x]
                run_n = 1
        if run_n >= 5:
            score += 3 + (run_n - 5)

    # Rule 2: 2x2 same-color blocks
    for y in range(dim - 1):
        row0, row1 = grid[y], grid[y + 1]
        for x in range(dim - 1):
            c = row0[x]
            if row0[x + 1] == c and row1[x] == c and row1[x + 1] == c:
                score += 3

    # Rule 3: finder-like 1:1:3:1:1 + 4 light quiet modules
    p1 = (1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0)
    p2 = (0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1)
    for y in range(dim):
        row = grid[y]
        for x in range(dim - 10):
            seg = tuple(row[x : x + 11])
            if seg == p1 or seg == p2:
                score += 40
    for x in range(dim):
        for y in range(dim - 10):
            seg = tuple(grid[y + k][x] for k in range(11))
            if seg == p1 or seg == p2:
                score += 40

    # Rule 4: dark/light balance
    dark = sum(sum(r) for r in grid)
    total = dim * dim
    k = abs(dark * 20 - total * 10) // total
    score += k * 10
    return score


def encode_qr(text: str, ecc: str = "L", min_version: int = 1, max_version: int = 4, mask: int | None = None) -> QrMatrix:
    """Encode UTF-8 text into an ISO/IEC 18004 Version 1..4 QR matrix."""
    ecc = ecc.upper()
    if ecc not in ("L", "M"):
        raise ValueError(f"Unsupported ECC level {ecc!r}; use 'L' or 'M'")
    if not (1 <= min_version <= max_version <= 4):
        raise ValueError("Supported versions are 1..4")
    payload_bytes = text.encode("utf-8")

    chosen_ver = None
    for v in range(min_version, max_version + 1):
        if len(payload_bytes) <= QR_PARAMS[(v, ecc)][4]:
            chosen_ver = v
            break
    if chosen_ver is None:
        max_cap = QR_PARAMS[(max_version, ecc)][4]
        raise ValueError(f"Payload ({len(payload_bytes)} B) exceeds QR V{max_version}-{ecc} capacity ({max_cap} B)")

    dim = QR_PARAMS[(chosen_ver, ecc)][0]
    codewords = _build_codewords(payload_bytes, chosen_ver, ecc)
    base_grid, func = _place_function_patterns(chosen_ver, dim)

    # Zig-zag upward/downward placement of codewords MSB-first
    bit_idx = 0
    total_bits = len(codewords) * 8
    up = True
    x = dim - 1
    while x > 0:
        if x == 6:
            x -= 1
        y_range = range(dim - 1, -1, -1) if up else range(dim)
        for y in y_range:
            for dx in (0, -1):
                cx = x + dx
                if not func[y][cx]:
                    b = 0
                    if bit_idx < total_bits:
                        b = (codewords[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1
                        bit_idx += 1
                    base_grid[y][cx] = b
        up = not up
        x -= 2

    candidates = [mask] if mask is not None else list(range(8))
    best_mask = candidates[0]
    best_grid: list[list[int]] | None = None
    best_score = 1 << 30
    for m_id in candidates:
        g = [row[:] for row in base_grid]
        for y in range(dim):
            for x in range(dim):
                if not func[y][x] and _mask_bit(m_id, y, x):
                    g[y][x] ^= 1
        _write_format_bits(g, dim, ecc, m_id)
        sc = _penalty_score(g, dim)
        if best_grid is None or sc < best_score:
            best_score = sc
            best_mask = m_id
            best_grid = g

    assert best_grid is not None
    return QrMatrix(
        version=chosen_ver,
        ecc=ecc,
        mask=best_mask,
        dim=dim,
        payload=text,
        modules=tuple(tuple(r) for r in best_grid),
    )


def build_command_payload(
    *,
    tc_ms: int | str | None = None,
    slate: str | None = None,
    preset: str | None = None,
    raw_text: str | None = None,
) -> str:
    """Compose a compact Project a7C II QR Labs command string."""
    if raw_text is not None:
        if not raw_text:
            raise ValueError("raw_text must be non-empty")
        return raw_text

    parts: list[str] = []
    if tc_ms is not None:
        if isinstance(tc_ms, str) and tc_ms.lower() == "now":
            ms = int(time.time() * 1000)
        else:
            ms = int(tc_ms)
        if ms < 0:
            raise ValueError("tc_ms must be non-negative")
        parts.append(f"!T{ms}")

    if slate is not None:
        m = re.fullmatch(
            r"\s*([A-Za-z]\d{1,3}|[A-Za-z]|\d{1,2})\s*/\s*(\d{1,3})([A-Za-z]?)\s*/\s*(\d{1,3})([A-Za-z]?)\s*",
            slate,
        )
        if not m:
            raise ValueError(
                f"Invalid slate format {slate!r}; expected R/S/T (e.g. 01/04/02, A/04/02, or A001/1A/01)"
            )
        r_tok, s_num, s_suf, t_num, t_suf = m.group(1), int(m.group(2)), m.group(3).upper(), int(m.group(4)), m.group(5).upper()
        if r_tok.isalpha():
            r_num = ord(r_tok.upper()) - ord("A") + 1
            r_fmt = f"{r_num:02d}"
        elif r_tok[0].isalpha():
            r_num = int(r_tok[1:])
            r_fmt = r_tok.upper()
        else:
            r_num = int(r_tok)
            r_fmt = f"{r_num:02d}"
        if not (1 <= r_num <= 99 and 1 <= s_num <= 999 and 1 <= t_num <= 999):
            raise ValueError("Slate values out of range (roll 1..99, scene 1..999, take 1..999)")
        s_fmt = f"{s_num}{s_suf}" if s_suf else f"{s_num:02d}"
        t_fmt = f"{t_num:02d}{t_suf}" if t_suf else f"{t_num:02d}"
        parts.append(f"!S{r_fmt}/{s_fmt}/{t_fmt}")

    if preset is not None:
        p = preset.strip()
        if not re.fullmatch(r"[A-Za-z0-9._-]{1,15}", p):
            raise ValueError(f"Invalid preset name {preset!r} (1..15 ASCII alnum/._-)")
        parts.append(f"!C{p}")

    if not parts:
        raise ValueError("Specify at least one of --tc, --slate, --preset, or --text")
    return "".join(parts)


def render_ascii(qr: QrMatrix, quiet: int = 2, unicode_blocks: bool = False) -> str:
    """Render QR matrix to terminal ASCII (or Unicode half/full blocks)."""
    dark = "\u2588\u2588" if unicode_blocks else "##"
    light = "  " if unicode_blocks else "  "
    w = qr.dim + 2 * quiet
    lines: list[str] = []
    for y in range(w):
        row_chars: list[str] = []
        my = y - quiet
        for x in range(w):
            mx = x - quiet
            on = (0 <= mx < qr.dim and 0 <= my < qr.dim and qr.modules[my][mx] == 1)
            row_chars.append(dark if on else light)
        lines.append("".join(row_chars))
    return "\n".join(lines)


def render_svg(
    qr: QrMatrix,
    scale: int = 8,
    quiet: int = 4,
    fg: str = "#000000",
    bg: str = "#ffffff",
    caption: str | None = None,
) -> str:
    """Render crisp standalone SVG QR code with XML-escaped metadata and optional caption."""
    if scale < 1 or quiet < 0:
        raise ValueError("Invalid SVG scale or quiet zone")
    total_mods = qr.dim + 2 * quiet
    px_w = total_mods * scale
    cap_h = (scale * 3) if caption else 0
    px_h = px_w + cap_h

    fg_esc = html.escape(fg, quote=True)
    bg_esc = html.escape(bg, quote=True)
    title_esc = html.escape(qr.payload, quote=False)

    # Combine horizontal runs into compact SVG path commands
    cmds: list[str] = []
    for y in range(qr.dim):
        x = 0
        row = qr.modules[y]
        while x < qr.dim:
            if row[x]:
                x0 = x
                while x < qr.dim and row[x]:
                    x += 1
                cmds.append(f"M{(x0 + quiet) * scale},{(y + quiet) * scale}h{(x - x0) * scale}v{scale}h-{(x - x0) * scale}z")
            else:
                x += 1

    parts = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {px_w} {px_h}" width="{px_w}" height="{px_h}" shape-rendering="crispEdges">',
        f"<title>{title_esc}</title>",
        f'<rect width="{px_w}" height="{px_h}" fill="{bg_esc}"/>',
        f'<path d="{"".join(cmds)}" fill="{fg_esc}"/>',
    ]
    if caption:
        cap_esc = html.escape(caption, quote=False)
        font_px = max(10, int(scale * 1.4))
        parts.append(
            f'<text x="{px_w // 2}" y="{px_w + int(cap_h * 0.68)}" '
            f'text-anchor="middle" font-family="monospace" font-size="{font_px}" fill="{fg_esc}">{cap_esc}</text>'
        )
    parts.append("</svg>\n")
    return "\n".join(parts)


def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def render_png(qr: QrMatrix, scale: int = 8, quiet: int = 4) -> bytes:
    """Render crisp 8-bit grayscale PNG bytes using Python stdlib zlib+CRC32 (zero PIL!)."""
    if scale < 1 or quiet < 0:
        raise ValueError("Invalid PNG scale or quiet zone")
    total_mods = qr.dim + 2 * quiet
    px = total_mods * scale

    white_row = b"\x00" + (b"\xff" * px)
    raw = bytearray()
    for _ in range(quiet * scale):
        raw += white_row

    q_pad = b"\xff" * (quiet * scale)
    dark_mod = b"\x00" * scale
    light_mod = b"\xff" * scale
    for y in range(qr.dim):
        line = bytearray(b"\x00")
        line += q_pad
        for m in qr.modules[y]:
            line += dark_mod if m else light_mod
        line += q_pad
        row_bytes = bytes(line)
        for _ in range(scale):
            raw += row_bytes

    for _ in range(quiet * scale):
        raw += white_row

    # Grayscale (color type 0), 8-bit depth, no interlace
    ihdr = struct.pack(">IIBBBBB", px, px, 8, 0, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=9)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Project a7C II QR Labs zero-dependency ISO/IEC 18004 V1-V4 QR code generator",
    )
    ap.add_argument("--tc", help="Unix epoch milliseconds (or 'now') -> !T<ms>")
    ap.add_argument("--slate", help="Slate Roll/Scene/Take (e.g. 01/04/02 or A/04/02) -> !S<R>/<S>/<T>")
    ap.add_argument("--preset", help="Preset tag (1..15 ASCII alnum/._-) -> !C<tag>")
    ap.add_argument("--text", help="Raw text payload (overrides --tc/--slate/--preset)")
    ap.add_argument("--ecc", default="L", choices=("L", "M"), help="Error correction level (default: L)")
    ap.add_argument("--format", default="ascii", choices=("ascii", "unicode", "svg", "png"), help="Output format")
    ap.add_argument("--scale", type=int, default=8, help="Pixels per module for SVG/PNG (default: 8)")
    ap.add_argument("--quiet", type=int, default=4, help="Quiet zone in modules (default: 4)")
    ap.add_argument("--caption", help="Optional caption text below SVG QR")
    ap.add_argument("--out", help="Output file path (required for --format png; stdout otherwise)")
    args = ap.parse_args(argv)

    payload = build_command_payload(tc_ms=args.tc, slate=args.slate, preset=args.preset, raw_text=args.text)
    qr = encode_qr(payload, ecc=args.ecc)

    if args.format == "png":
        if not args.out:
            ap.error("--out is required for --format png")
        Path(args.out).write_bytes(render_png(qr, scale=args.scale, quiet=args.quiet))
    elif args.format == "svg":
        svg = render_svg(qr, scale=args.scale, quiet=args.quiet, caption=args.caption)
        if args.out:
            Path(args.out).write_text(svg, encoding="utf-8", newline="\n")
        else:
            sys.stdout.write(svg)
    else:
        txt = render_ascii(qr, quiet=min(args.quiet, 4), unicode_blocks=(args.format == "unicode"))
        if args.out:
            Path(args.out).write_text(txt + "\n", encoding="utf-8", newline="\n")
        else:
            sys.stdout.write(f"# Payload: {payload} (QR V{qr.version}-{qr.ecc} {qr.dim}x{qr.dim} mask={qr.mask})\n")
            sys.stdout.write(txt + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
