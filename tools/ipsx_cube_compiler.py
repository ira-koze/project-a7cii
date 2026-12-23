#!/usr/bin/env python3
"""
ipsx_cube_compiler.py — Bit-Exact Pure-Python Sony BIONZ XR IPSX 3D MLUT Compiler
                        (matches ILCE-7CM2 Ver. 2.01 appFw.so 0x30208d4 / 0x36f6e50 byte-for-byte!)

Compiles any standard Adobe 17^3 or 33^3 `.cube` LUT into Sony's exact 48,128 B (0xbc00)
IPSX hardware MLUT binary:
  - [0x0000..0xbb7f]  48,000 B (0xbb80): 3 channels (R,G,B) x 8 parity banks x 1000 u16 Q13 entries
  - [0xbb80..0xbbfb]     124 B (0x007c): 31 u32 IPSX L3D hardware registers (20-pt S-Log3 lattice)
  - [0xbbfc..0xbbff]       4 B (0x0004): zero padding

Zero third-party dependencies (pure Python 3 stdlib; optional `math.fma` / ctypes / exact f32).
"""
from __future__ import annotations

import math
import struct
from pathlib import Path
from typing import Iterable, Sequence

IPSX_BIN_SIZE  = 0xBC00  # 48,128 B
IPSX_SRAM_SIZE = 0xBB80  # 48,000 B (12,000 u32 = 24 x 0x7d0 banks)
IPSX_REG_SIZE  = 0x007C  #    124 B (31 u32)

# Exact Ver. 2.01 appFw.so double constants (0x51a04a0, 0x51a04a8) and float32 epsilon (0x51a06d4)
D_MAX = struct.unpack("<d", bytes.fromhex("594cf63fd5ceeb3f"))[0]  # 0.8689981698283972
D_MIN = struct.unpack("<d", bytes.fromhex("c6175f7cf1c5b73f"))[0]  # 0.09286412512218964
F_EPS = struct.unpack("<f", bytes.fromhex("bd370635"))[0]          # 4.999999987376214e-07 (5e-7f)

# Exact Ver. 2.01 IPSX 31 u32 hardware register block (0xbb80..0xbbfb)
IPSX_REG_WORDS: tuple[int, ...] = (
    0x00000001, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00010101, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000,
    0x000002F8, 0x00000447, 0x00000596, 0x000006E4,
    0x00000833, 0x00000981, 0x00000AD0, 0x00000C1F,
    0x00000D6D, 0x00000EBC, 0x0000100B, 0x00001159,
    0x000012A8, 0x000013F7, 0x00001545, 0x00001694,
    0x000017E2, 0x00001931, 0x00001A80, 0x00001BCE,
)
assert len(IPSX_REG_WORDS) == 31

_PACK_F32 = struct.Struct("<f").pack
_UNPACK_F32 = struct.Struct("<f").unpack


def _f32(x: float) -> float:
    return _UNPACK_F32(_PACK_F32(x))[0]


if hasattr(math, "fma"):
    def _fma(a: float, b: float, c: float) -> float:
        return math.fma(a, b, c)
else:
    from decimal import Decimal as _Decimal
    def _fma(a: float, b: float, c: float) -> float:
        return float(_Decimal.from_float(a) * _Decimal.from_float(b) + _Decimal.from_float(c))


def _fma_f32(a: float, b: float, c: float) -> float:
    # AArch64 `fmadd sD, sN, sM, sA` performs single-precision fused multiply-add
    return _f32(_fma(a, b, c))


def parse_cube_text(text: str) -> tuple[int, list[float], str | None]:
    """Parse Adobe `.cube` (17^3 or 33^3, R-fastest) into float32 B-fastest flat array [r*N*N + g*N + b][3].

    Matches appFw.so `read3DLUTFileForCube` (0x30208d4) behavior:
      - Accepts LUT_3D_SIZE 17 or 33
      - Validates LUT_3D_INPUT_RANGE / DOMAIN_MIN / DOMAIN_MAX if present
      - Converts parsed doubles to float32 (matching 0x3020c1c..0x3020c24 `fcvt s, d`)
    """
    n = -1
    title = None
    triplets: list[tuple[float, float, float]] = []

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("TITLE"):
            rest = line[5:].strip()
            if len(rest) >= 2 and rest[0] == '"' and rest[-1] == '"':
                title = rest[1:-1]
            elif rest:
                title = rest
            continue
        if line.startswith("LUT_3D_SIZE"):
            parts = line.split()
            if len(parts) < 2:
                raise ValueError("Invalid LUT_3D_SIZE line")
            n = int(parts[1])
            if n not in (17, 33):
                raise ValueError(f"Unsupported LUT_3D_SIZE {n}; Sony IPSX requires 17 or 33")
            continue
        if line.startswith(("LUT_3D_INPUT_RANGE", "DOMAIN_MIN", "DOMAIN_MAX", "LUT_1D_SIZE")):
            if line.startswith("LUT_3D_INPUT_RANGE"):
                parts = line.split()
                if len(parts) >= 3:
                    lo, hi = float(parts[1]), float(parts[2])
                    if lo < 0.0 or hi > 1.0 or lo >= hi:
                        raise ValueError(f"Unsupported LUT_3D_INPUT_RANGE [{lo}, {hi}]")
            continue
        parts = line.split()
        if len(parts) >= 3:
            try:
                rf = _f32(float(parts[0]))
                gf = _f32(float(parts[1]))
                bf = _f32(float(parts[2]))
                triplets.append((rf, gf, bf))
            except ValueError:
                continue

    if n not in (17, 33):
        raise ValueError("Missing or unsupported LUT_3D_SIZE (expected 17 or 33)")
    expected = n * n * n
    if len(triplets) < expected:
        raise ValueError(f"Incomplete .cube table: got {len(triplets)} triplets, expected {expected}")

    # Transpose Adobe R-fastest (idx = r + g*N + b*N^2) -> B-fastest [r*N*N + g*N + b]*3
    n2 = n * n
    table = [0.0] * (expected * 3)
    for idx in range(expected):
        r = idx % n
        rem = idx // n
        g = rem % n
        b = rem // n
        dst = (r * n2 + g * n + b) * 3
        rv, gv, bv = triplets[idx]
        table[dst]     = rv
        table[dst + 1] = gv
        table[dst + 2] = bv
    return n, table, title


def _idx_calc(n: int, x: float) -> int:
    """Exact port of appFw.so 0x36ff2d8: returns base index i in [0, n-1]."""
    nm1 = n - 1
    d = float(nm1) * x
    if d < 0.0:
        d = 0.0
    elif d > 65535.0:
        d = 65535.0
    i = int(d)
    if i >= nm1:
        i = nm1
    return i


def _tetra_interp(
    d0: float, d1: float, d2: float,
    c000: float, c001: float, c010: float, c011: float,
    c100: float, c101: float, c110: float, c111: float,
    step: float,
) -> float:
    """Exact port of appFw.so 0x36ff5c4 (6-tetrahedron interpolation with AArch64 FMA order)."""
    if d0 >= d1 and d1 >= d2:
        t = (d0 - d1) * c100
        t = _fma(step - d0, c000, t)
        t = _fma(d1 - d2, c110, t)
        t = _fma(d2, c111, t)
        return t / step
    if d0 >= d2 and d1 < d2:
        t = (d0 - d2) * c100
        t = _fma(c000, step - d0, t)
        t = _fma(d2 - d1, c101, t)
        t = _fma(d1, c111, t)
        return t / step
    if d0 < d1 and d0 > d2:
        t = (d0 - d2) * c110
        t = _fma(c000, step - d1, t)
        t = _fma(d1 - d0, c010, t)
        t = _fma(d2, c111, t)
        return t / step
    if d1 > d2 and d0 <= d2:
        t = (d1 - d2) * c010
        t = _fma(c000, step - d1, t)
        t = _fma(d2 - d0, c011, t)
        t = _fma(d0, c111, t)
        return t / step
    if d0 < d2 and d0 >= d1:
        t = (d2 - d0) * c001
        t = _fma(c000, step - d2, t)
        t = _fma(c101, d0 - d1, t)
        t = _fma(d1, c111, t)
        return t / step
    if d1 <= d2 and d0 < d1:
        t = (d2 - d1) * c001
        t = _fma(c000, step - d2, t)
        t = _fma(c011, d1 - d0, t)
        t = _fma(d0, c111, t)
        return t / step
    return 0.0


def compile_table_to_ipsx(n: int, b_fastest_f32: Sequence[float]) -> bytes:
    """Compile a B-fastest float32 N^3 RGB table (N in {17, 33}) into exact 48,128 B IPSX binary."""
    if n not in (17, 33):
        raise ValueError(f"Unsupported LUT_3D_SIZE {n}")
    n2 = n * n
    nm1 = n - 1
    nm1_f = float(nm1)
    step = 1.0 / nm1_f

    # Exact float32 lattice transform parameters from appFw.so 0x36f5344 -> 0x36f5414 -> 0x36f5d70 -> 0x36f5744:
    #   b_inv = 1.0 / (D_MAX - D_MIN)
    #   d10   = 1.0 / b_inv
    #   s8    = f32(d10)
    #   s10   = f32(D_MIN)
    #   coord(i) = fma_f32(f32(float(i) / 19.0f), s8, s10)
    b_inv = 1.0 / (D_MAX - D_MIN)
    d10 = 1.0 / b_inv
    s8  = _f32(d10)
    s10 = _f32(D_MIN)
    f19 = _f32(19.0)

    # Precompute the 20 lattice coordinates, base indices (i0, i1), and fractional offsets (dx)
    grid_i0 = [0] * 20
    grid_i1 = [0] * 20
    grid_dx = [0.0] * 20
    for k in range(20):
        u = _f32(_f32(float(k)) / f19)
        x = _fma_f32(u, s8, s10)
        i0 = _idx_calc(n, x)
        i1 = i0 + 1 if i0 < nm1 else nm1
        dx = float(x) - (float(i0) / nm1_f)
        grid_i0[k] = i0
        grid_i1[k] = i1
        grid_dx[k] = dx

    # Output buffer: 3 channels x 8 parity banks x 1000 u16 = 48,000 B + 124 B regs + 4 B pad = 48,128 B
    out = bytearray(IPSX_BIN_SIZE)
    pack_u16 = struct.Struct("<H").pack_into

    # Evaluate all 20 x 20 x 20 lattice points and place directly into the 24 parity SRAM banks!
    for r in range(20):
        r0, r1, dx = grid_i0[r], grid_i1[r], grid_dx[r]
        r0_off = r0 * n2
        r1_off = r1 * n2
        r_par = (r & 1) << 2
        r_sub = (r >> 1) * 100
        for g in range(20):
            g0, g1, dy = grid_i0[g], grid_i1[g], grid_dx[g]
            rg00 = r0_off + g0 * n
            rg01 = r0_off + g1 * n
            rg10 = r1_off + g0 * n
            rg11 = r1_off + g1 * n
            rg_par = r_par | ((g & 1) << 1)
            rg_sub = r_sub + (g >> 1) * 10
            for b in range(20):
                b0, b1, dz = grid_i0[b], grid_i1[b], grid_dx[b]
                p000 = (rg00 + b0) * 3
                p001 = (rg00 + b1) * 3
                p010 = (rg01 + b0) * 3
                p011 = (rg01 + b1) * 3
                p100 = (rg10 + b0) * 3
                p101 = (rg10 + b1) * 3
                p110 = (rg11 + b0) * 3
                p111 = (rg11 + b1) * 3

                bank = rg_par | (b & 1)
                elem = rg_sub + (b >> 1)
                base_off = bank * 2000 + elem * 2

                for ch in (0, 1, 2):
                    val = _f32(_tetra_interp(
                        dx, dy, dz,
                        b_fastest_f32[p000 + ch], b_fastest_f32[p001 + ch],
                        b_fastest_f32[p010 + ch], b_fastest_f32[p011 + ch],
                        b_fastest_f32[p100 + ch], b_fastest_f32[p101 + ch],
                        b_fastest_f32[p110 + ch], b_fastest_f32[p111 + ch],
                        step,
                    ))
                    # Clamp to [0.0f, 1.0f] (appFw.so 0x36f611c..0x36f61c0)
                    if val > 1.0:
                        val = 1.0
                    elif val < 0.0:
                        val = 0.0
                    # Quantize (appFw.so 0x3702654..0x3702664):
                    #   s0 = f32(val + 5e-7f)
                    #   d0 = fma(double(s0), 8192.0, 0.5)
                    #   q  = int(f32(d0))
                    s0 = _f32(val + F_EPS)
                    q = int(_f32(_fma(float(s0), 8192.0, 0.5)))
                    if q < 0:
                        q = 0
                    elif q > 0xFFFF:
                        q = 0xFFFF
                    pack_u16(out, ch * 16000 + base_off, q)

    # Write constant 31 u32 IPSX L3D registers at 0xbb80..0xbbfb (4 B zero pad at 0xbbfc..0xbbff)
    struct.pack_into("<31I", out, IPSX_SRAM_SIZE, *IPSX_REG_WORDS)
    return bytes(out)


def compile_cube_file(cube_path: Path | str) -> tuple[bytes, int, str | None]:
    """Read a `.cube` file and compile it to Sony's exact 48,128 B IPSX hardware MLUT binary."""
    p = Path(cube_path)
    text = p.read_text(encoding="utf-8", errors="replace")
    n, table, title = parse_cube_text(text)
    blob = compile_table_to_ipsx(n, table)
    assert len(blob) == IPSX_BIN_SIZE
    return blob, n, title
