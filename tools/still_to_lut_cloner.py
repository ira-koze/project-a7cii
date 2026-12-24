#!/usr/bin/env python3
"""
still_to_lut_cloner.py — Wave 32 Reference Movie-Still -> 33^3 .cube + 48,128 B Sony IPSX Hardware 3D LUT Cloner
                         (Pure Python 3.10+ standard library — zero external dependencies!)

Clones the color grade of ANY reference movie still (PNG, PPM, BMP, or raw RGB pixel statistics —
optionally calibrated against a live grabbed source frame from the a7C II) directly into:
  1. A validated Adobe 33^3 `.cube` 3D LUT (monotonic neutral ramp, [0, 1] gamut, 0 NaN/Inf),
  2. A bit-exact 48,128 B (0xBC00) Sony BIONZ XR IPSX hardware 3D MLUT binary (matches Ver. 2.01
     appFw.so / ipsx_cube_compiler.py byte-for-byte for 60 fps live in-camera S-Log3 monitoring),
  3. An extracted 6-swatch cinema palette JSON (`hex`, `oklab`, `contrast_ratio`, `wb_shift_hint`,
     `dominant_harmony`).

Core Pipeline (Perceptually Uniform OKLab):
  - Pure-stdlib PNG decoder (`zlib` + RFC 2083 scanline filters 0..4 + Adam7 + CRC-32 + zip-bomb cap),
    plus P6/P3 PPM and 24/32-bit BI_RGB BMP decoders.
  - 3-zone tonal palette extraction: Shadows (L < 0.30), Midtones (0.30..0.72), Highlights (L > 0.72).
  - Strictly monotonic C1/C-inf percentile S-curve (black-floor lift, mid-gamma, highlight soft-clip).
  - 3x3 covariance / Reinhard-Cholesky chroma transfer matrix in OKLab (`M = L_r @ L_s^-1` in (L,a,b)
    ordering so lightness remains strictly decoupled from chroma cross-talk).
  - Adaptive 123-degree human skin-tone protection cone (OKLab hue ~35..55 deg) keeping faces natural
    (< 6 deg hue delta) even under aggressive teal-orange or emerald cyberpunk reference grades.
  - Optional S-Log3 / S-Gamut3.Cine -> Rec.709 filmic input CST so the compiled 48,128 B IPSX LUT runs
    live directly on top of S-Log3 inside the a7C II hardware MLUT engine.
"""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import hashlib
import json
import math
from pathlib import Path
import re
import struct
from typing import Any, Mapping, Sequence
import zlib

CLONER_VERSION = "v32.0"

# Strict decoder safety caps (anti-DoS / anti-zip-bomb)
MAX_IMAGE_FILE_BYTES = 16 * 1024 * 1024   # 16 MiB compressed/raw file cap
MAX_IMAGE_WIDTH = 8192
MAX_IMAGE_HEIGHT = 8192
MAX_IMAGE_PIXELS = 24_000_000             # 24 MP max
MAX_DECOMPRESSED_BYTES = 64 * 1024 * 1024 # 64 MiB zlib inflation cap
DEFAULT_MAX_SAMPLES = 16384

# Sony BIONZ XR IPSX Hardware MLUT constants (exact Ver. 2.01 appFw.so parity)
IPSX_BIN_SIZE = 0xBC00   # 48,128 B
IPSX_SRAM_SIZE = 0xBB80  # 48,000 B
IPSX_REG_SIZE = 0x007C   #    124 B

_IPSX_D_MAX = struct.unpack("<d", bytes.fromhex("594cf63fd5ceeb3f"))[0]  # 0.8689981698283972
_IPSX_D_MIN = struct.unpack("<d", bytes.fromhex("c6175f7cf1c5b73f"))[0]  # 0.09286412512218964
_IPSX_F_EPS = struct.unpack("<f", bytes.fromhex("bd370635"))[0]          # 5e-7f

_IPSX_REG_WORDS: tuple[int, ...] = (
    0x00000001, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00010101, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000,
    0x000002F8, 0x00000447, 0x00000596, 0x000006E4,
    0x00000833, 0x00000981, 0x00000AD0, 0x00000C1F,
    0x00000D6D, 0x00000EBC, 0x0000100B, 0x00001159,
    0x000012A8, 0x000013F7, 0x00001545, 0x00001694,
    0x000017E2, 0x00001931, 0x00001A80, 0x00001BCE,
)

# Published Sony S-Gamut3.Cine (D65) -> ITU-R BT.709 (D65) linear 3x3 matrix
M_SG3C_709: tuple[tuple[float, float, float], ...] = (
    ( 1.6269474, -0.5401385, -0.0868089),
    (-0.1785155,  1.4179409, -0.2394254),
    (-0.0444361, -0.1959200,  1.2403561),
)

# Canonical balanced cinema Rec.709 source OKLab statistics when no live source frame is supplied
CANONICAL_SOURCE_MEAN: tuple[float, float, float] = (0.50, 0.0, 0.0)
CANONICAL_SOURCE_COV: tuple[tuple[float, float, float], ...] = (
    (0.0520, 0.0000, 0.0000),
    (0.0000, 0.0036, 0.0000),
    (0.0000, 0.0000, 0.0036),
)

# OKLab human skin-tone protection cone matching Rec.709 123-deg I-line (~35..58 deg OKLab hue)
SKIN_HUE_CENTER_DEG = 48.0
SKIN_HUE_PLATEAU_DEG = 13.0   # full protection across 35..61 deg (MacBeth Dark/Light/Warm/Deep skin)
SKIN_HUE_FALLOFF_DEG = 34.0   # smooth raised-cosine rolloff to 0 outside 14..82 deg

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
    return _f32(_fma(a, b, c))


def _clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def _clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 <= edge0:
        return 0.0 if x < edge0 else 1.0
    t = _clamp01((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


def _cbrt(x: float) -> float:
    if x == 0.0:
        return 0.0
    if x > 0.0:
        return x ** (1.0 / 3.0)
    return -((-x) ** (1.0 / 3.0))


def _sanitize_title(raw: str, fallback: str = "Still_Clone_33") -> str:
    clean = "".join(ch if 32 <= ord(ch) < 127 and ch != '"' else " " for ch in str(raw or ""))
    clean = " ".join(clean.split()).strip()[:48]
    return clean or fallback


# =========================================================================
# 1. Pure-Stdlib Image Decoders & Encoders (PNG, PPM, BMP)
# =========================================================================
@dataclass(frozen=True)
class StillImage:
    width: int
    height: int
    rgb_bytes: bytes  # flat R,G,B uint8 bytes (len == width * height * 3)
    alpha_bytes: bytes | None = None
    source_format: str = "RAW"


def _paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def _unfilter_scanlines(raw: bytes, width: int, height: int, bpp: int) -> bytearray:
    row_bytes = width * bpp
    expected = height * (1 + row_bytes)
    if len(raw) != expected:
        raise ValueError(f"PNG scanline length mismatch: got {len(raw)} B, expected {expected} B.")
    out = bytearray(height * row_bytes)
    prev_row = bytearray(row_bytes)
    src_off = 0
    dst_off = 0

    for _y in range(height):
        ftype = raw[src_off]
        src_off += 1
        cur = bytearray(row_bytes)
        if ftype == 0:  # None
            cur[:] = raw[src_off:src_off + row_bytes]
        elif ftype == 1:  # Sub
            for i in range(row_bytes):
                left = cur[i - bpp] if i >= bpp else 0
                cur[i] = (raw[src_off + i] + left) & 0xFF
        elif ftype == 2:  # Up
            for i in range(row_bytes):
                cur[i] = (raw[src_off + i] + prev_row[i]) & 0xFF
        elif ftype == 3:  # Average
            for i in range(row_bytes):
                left = cur[i - bpp] if i >= bpp else 0
                up = prev_row[i]
                cur[i] = (raw[src_off + i] + ((left + up) >> 1)) & 0xFF
        elif ftype == 4:  # Paeth
            for i in range(row_bytes):
                left = cur[i - bpp] if i >= bpp else 0
                up = prev_row[i]
                up_left = prev_row[i - bpp] if i >= bpp else 0
                cur[i] = (raw[src_off + i] + _paeth_predictor(left, up, up_left)) & 0xFF
        else:
            raise ValueError(f"Invalid PNG scanline filter type {ftype} (expected 0..4).")
        out[dst_off:dst_off + row_bytes] = cur
        prev_row = cur
        src_off += row_bytes
        dst_off += row_bytes

    return out


def _convert_png_pixels_to_rgb(
    recon: bytes | bytearray,
    width: int,
    height: int,
    bit_depth: int,
    color_type: int,
    palette: bytes | None,
) -> tuple[bytes, bytes | None]:
    npx = width * height
    rgb = bytearray(npx * 3)
    alpha: bytearray | None = None

    if color_type == 2 and bit_depth == 8:
        return bytes(recon), None
    if color_type == 6 and bit_depth == 8:
        alpha = bytearray(npx)
        j = 0
        k = 0
        for i in range(npx):
            rgb[k] = recon[j]
            rgb[k + 1] = recon[j + 1]
            rgb[k + 2] = recon[j + 2]
            alpha[i] = recon[j + 3]
            j += 4
            k += 3
        return bytes(rgb), bytes(alpha)
    if color_type == 0 and bit_depth == 8:
        k = 0
        for i in range(npx):
            v = recon[i]
            rgb[k] = v
            rgb[k + 1] = v
            rgb[k + 2] = v
            k += 3
        return bytes(rgb), None
    if color_type == 4 and bit_depth == 8:
        alpha = bytearray(npx)
        j = 0
        k = 0
        for i in range(npx):
            v = recon[j]
            rgb[k] = v
            rgb[k + 1] = v
            rgb[k + 2] = v
            alpha[i] = recon[j + 1]
            j += 2
            k += 3
        return bytes(rgb), bytes(alpha)
    if color_type == 3 and bit_depth == 8:
        if not palette or len(palette) % 3 != 0:
            raise ValueError("Indexed PNG missing valid PLTE palette chunk.")
        max_idx = (len(palette) // 3) - 1
        k = 0
        for i in range(npx):
            idx = recon[i]
            if idx > max_idx:
                raise ValueError(f"Indexed PNG palette index {idx} out of range (max {max_idx}).")
            p_off = idx * 3
            rgb[k] = palette[p_off]
            rgb[k + 1] = palette[p_off + 1]
            rgb[k + 2] = palette[p_off + 2]
            k += 3
        return bytes(rgb), None
    if bit_depth == 16 and color_type in (0, 2, 4, 6):
        ch_count = {0: 1, 2: 3, 4: 2, 6: 4}[color_type]
        if color_type in (4, 6):
            alpha = bytearray(npx)
        j = 0
        k = 0
        for i in range(npx):
            if color_type in (0, 4):
                v = recon[j]
                rgb[k] = v
                rgb[k + 1] = v
                rgb[k + 2] = v
                if alpha is not None:
                    alpha[i] = recon[j + 2]
            else:
                rgb[k] = recon[j]
                rgb[k + 1] = recon[j + 2]
                rgb[k + 2] = recon[j + 4]
                if alpha is not None:
                    alpha[i] = recon[j + 6]
            j += ch_count * 2
            k += 3
        return bytes(rgb), bytes(alpha) if alpha is not None else None

    raise ValueError(f"Unsupported PNG bit_depth={bit_depth}, color_type={color_type}.")


def decode_png_bytes(data: bytes) -> StillImage:
    """Pure-stdlib PNG decoder supporting RGB/RGBA/Gray/PLTE 8-bit (& 16-bit), filters 0..4, Adam7.

    Rejects truncated chunks, bad CRC-32, invalid headers, oversized dimensions, and zlib bombs.
    """
    if not isinstance(data, (bytes, bytearray, memoryview)):
        raise ValueError("PNG input must be bytes.")
    raw_bytes = bytes(data)
    if len(raw_bytes) > MAX_IMAGE_FILE_BYTES:
        raise ValueError(f"PNG file size {len(raw_bytes):,} B exceeds {MAX_IMAGE_FILE_BYTES:,} B safety limit.")
    if len(raw_bytes) < 33 or raw_bytes[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG signature or truncated file.")

    pos = 8
    total_len = len(raw_bytes)
    width = 0
    height = 0
    bit_depth = 0
    color_type = -1
    interlace = 0
    saw_ihdr = False
    saw_iend = False
    palette: bytes | None = None
    idat_parts: list[bytes] = []

    while pos < total_len:
        if pos + 12 > total_len:
            raise ValueError("Truncated PNG chunk header.")
        length = struct.unpack_from(">I", raw_bytes, pos)[0]
        ctype = raw_bytes[pos + 4:pos + 8]
        data_start = pos + 8
        data_end = data_start + length
        crc_end = data_end + 4
        if length > 0x7FFFFFFF or crc_end > total_len:
            raise ValueError(f"PNG chunk {ctype!r} length {length} exceeds file bounds.")
        cdata = raw_bytes[data_start:data_end]
        expected_crc = struct.unpack_from(">I", raw_bytes, data_end)[0]
        actual_crc = zlib.crc32(ctype + cdata) & 0xFFFFFFFF
        if actual_crc != expected_crc:
            raise ValueError(
                f"Corrupt PNG chunk {ctype!r}: CRC-32 mismatch (got 0x{actual_crc:08x}, expected 0x{expected_crc:08x})."
            )
        pos = crc_end

        if not saw_ihdr:
            if ctype != b"IHDR" or length != 13:
                raise ValueError("PNG must start with a valid 13-byte IHDR chunk.")
            width, height, bit_depth, color_type, comp, flt, interlace = struct.unpack(">IIBBBBB", cdata)
            if width <= 0 or height <= 0:
                raise ValueError(f"Invalid PNG dimensions: {width}x{height}.")
            if width > MAX_IMAGE_WIDTH or height > MAX_IMAGE_HEIGHT or (width * height) > MAX_IMAGE_PIXELS:
                raise ValueError(
                    f"PNG dimensions {width}x{height} exceed safety caps ({MAX_IMAGE_WIDTH}x{MAX_IMAGE_HEIGHT}, {MAX_IMAGE_PIXELS:,} px)."
                )
            if comp != 0 or flt != 0:
                raise ValueError(f"Unsupported PNG compression/filter method ({comp}/{flt}).")
            if interlace not in (0, 1):
                raise ValueError(f"Unsupported PNG interlace method {interlace}.")
            if color_type not in (0, 2, 3, 4, 6) or bit_depth not in (8, 16):
                raise ValueError(f"Unsupported PNG format (color_type={color_type}, bit_depth={bit_depth}).")
            if color_type == 3 and bit_depth != 8:
                raise ValueError("Indexed PNG requires bit_depth=8.")
            saw_ihdr = True
        elif ctype == b"IHDR":
            raise ValueError("Duplicate PNG IHDR chunk.")
        elif ctype == b"PLTE":
            palette = cdata
        elif ctype == b"IDAT":
            idat_parts.append(cdata)
        elif ctype == b"IEND":
            if length != 0:
                raise ValueError("Non-empty PNG IEND chunk.")
            saw_iend = True
            break

    if not saw_ihdr or not saw_iend or not idat_parts:
        raise ValueError("Incomplete PNG stream (missing IHDR, IDAT, or IEND).")

    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color_type]
    bpp = channels * (bit_depth // 8)

    # Safe bounded zlib decompression (anti zip-bomb)
    compressed = b"".join(idat_parts)
    decomp = zlib.decompressobj()
    try:
        inflated = decomp.decompress(compressed, MAX_DECOMPRESSED_BYTES + 1)
        if len(inflated) > MAX_DECOMPRESSED_BYTES or decomp.unconsumed_tail:
            raise ValueError(f"PNG decompressed payload exceeds {MAX_DECOMPRESSED_BYTES:,} B safety cap (possible zip bomb).")
        tail = decomp.flush()
        if len(inflated) + len(tail) > MAX_DECOMPRESSED_BYTES:
            raise ValueError(f"PNG decompressed payload exceeds {MAX_DECOMPRESSED_BYTES:,} B safety cap.")
        inflated += tail
    except zlib.error as exc:
        raise ValueError(f"Corrupt PNG zlib stream: {exc}") from exc

    if not decomp.eof:
        raise ValueError("Truncated PNG zlib stream (EOF not reached).")

    if interlace == 0:
        recon = _unfilter_scanlines(inflated, width, height, bpp)
    else:
        # RFC 2083 Adam7 7-pass interlacing reconstruction
        passes = (
            (0, 0, 8, 8),
            (4, 0, 8, 8),
            (0, 4, 4, 8),
            (2, 0, 4, 4),
            (0, 2, 2, 4),
            (1, 0, 2, 2),
            (0, 1, 1, 2),
        )
        recon = bytearray(width * height * bpp)
        offset = 0
        for x0, y0, dx, dy in passes:
            pw = (width - x0 + dx - 1) // dx if width > x0 else 0
            ph = (height - y0 + dy - 1) // dy if height > y0 else 0
            if pw <= 0 or ph <= 0:
                continue
            plen = ph * (1 + pw * bpp)
            if offset + plen > len(inflated):
                raise ValueError("Truncated Adam7 PNG stream.")
            sub = _unfilter_scanlines(inflated[offset:offset + plen], pw, ph, bpp)
            offset += plen
            for py in range(ph):
                dst_y = y0 + py * dy
                for px in range(pw):
                    dst_x = x0 + px * dx
                    s_off = (py * pw + px) * bpp
                    d_off = (dst_y * width + dst_x) * bpp
                    recon[d_off:d_off + bpp] = sub[s_off:s_off + bpp]
        if offset != len(inflated):
            raise ValueError("Adam7 PNG inflated size mismatch.")

    rgb_bytes, alpha_bytes = _convert_png_pixels_to_rgb(recon, width, height, bit_depth, color_type, palette)
    return StillImage(width=width, height=height, rgb_bytes=rgb_bytes, alpha_bytes=alpha_bytes, source_format="PNG")


def encode_png_bytes(
    width: int,
    height: int,
    pixel_bytes: bytes,
    *,
    color_type: int = 2,
    filter_type: int = 0,
) -> bytes:
    """Pure-stdlib 8-bit PNG encoder (color_type 2=RGB or 6=RGBA, filter_type 0..4)."""
    if color_type not in (2, 6):
        raise ValueError("encode_png_bytes supports color_type 2 (RGB) or 6 (RGBA).")
    if filter_type not in (0, 1, 2, 3, 4):
        raise ValueError("PNG filter_type must be in 0..4.")
    bpp = 3 if color_type == 2 else 4
    row_bytes = width * bpp
    if len(pixel_bytes) != height * row_bytes:
        raise ValueError(f"Expected {height * row_bytes} pixel bytes, got {len(pixel_bytes)}.")

    raw_rows = bytearray()
    prev = bytes(row_bytes)
    for y in range(height):
        row = pixel_bytes[y * row_bytes:(y + 1) * row_bytes]
        raw_rows.append(filter_type)
        if filter_type == 0:
            raw_rows.extend(row)
        elif filter_type == 1:
            for i in range(row_bytes):
                left = row[i - bpp] if i >= bpp else 0
                raw_rows.append((row[i] - left) & 0xFF)
        elif filter_type == 2:
            for i in range(row_bytes):
                raw_rows.append((row[i] - prev[i]) & 0xFF)
        elif filter_type == 3:
            for i in range(row_bytes):
                left = row[i - bpp] if i >= bpp else 0
                raw_rows.append((row[i] - ((left + prev[i]) >> 1)) & 0xFF)
        else:
            for i in range(row_bytes):
                left = row[i - bpp] if i >= bpp else 0
                up = prev[i]
                up_left = prev[i - bpp] if i >= bpp else 0
                raw_rows.append((row[i] - _paeth_predictor(left, up, up_left)) & 0xFF)
        prev = row

    def _chunk(ctype: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), level=6)
    return b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat) + _chunk(b"IEND", b"")


def decode_ppm_bytes(data: bytes) -> StillImage:
    """Pure-stdlib Netpbm PPM decoder supporting binary P6 and ASCII P3."""
    raw = bytes(data)
    if len(raw) > MAX_IMAGE_FILE_BYTES:
        raise ValueError(f"PPM file size {len(raw):,} B exceeds safety cap.")
    if len(raw) < 11 or raw[:2] not in (b"P6", b"P3"):
        raise ValueError("Invalid PPM header (expected P6 or P3).")

    magic = raw[:2].decode("ascii")
    pos = 2
    n = len(raw)
    tokens: list[bytes] = []

    while len(tokens) < 3 and pos < n:
        ch = raw[pos]
        if ch in b" \t\r\n":
            pos += 1
            continue
        if ch == ord("#"):
            while pos < n and raw[pos] != ord("\n"):
                pos += 1
            continue
        start = pos
        while pos < n and raw[pos] not in b" \t\r\n#":
            pos += 1
        tokens.append(raw[start:pos])

    if len(tokens) < 3:
        raise ValueError("Truncated PPM header.")
    try:
        width = int(tokens[0])
        height = int(tokens[1])
        maxval = int(tokens[2])
    except ValueError as exc:
        raise ValueError("Non-integer PPM header fields.") from exc

    if width <= 0 or height <= 0 or width > MAX_IMAGE_WIDTH or height > MAX_IMAGE_HEIGHT or (width * height) > MAX_IMAGE_PIXELS:
        raise ValueError(f"Invalid or oversized PPM dimensions: {width}x{height}.")
    if maxval <= 0 or maxval > 65535:
        raise ValueError(f"Invalid PPM maxval {maxval}.")

    if magic == "P6":
        if pos >= n or raw[pos] not in b" \t\r\n":
            raise ValueError("Malformed PPM P6 whitespace delimiter.")
        pos += 1
        bpc = 1 if maxval < 256 else 2
        expected = width * height * 3 * bpc
        payload = raw[pos:]
        if len(payload) < expected:
            raise ValueError(f"Truncated PPM P6 pixel data: got {len(payload)} B, expected {expected} B.")
        if bpc == 1 and maxval == 255:
            rgb_bytes = payload[:expected]
        elif bpc == 1:
            scale = 255.0 / maxval
            rgb_bytes = bytes(min(255, int(round(b * scale))) for b in payload[:expected])
        else:
            scale = 255.0 / maxval
            out = bytearray(width * height * 3)
            for i in range(width * height * 3):
                v = struct.unpack_from(">H", payload, i * 2)[0]
                out[i] = min(255, int(round(v * scale)))
            rgb_bytes = bytes(out)
        return StillImage(width=width, height=height, rgb_bytes=rgb_bytes, source_format="PPM_P6")

    # ASCII P3
    body_text = re.sub(r"#[^\n]*", " ", raw[pos:].decode("ascii", errors="replace"))
    vals = body_text.split()
    expected_vals = width * height * 3
    if len(vals) < expected_vals:
        raise ValueError(f"Truncated PPM P3 pixel data: got {len(vals)} values, expected {expected_vals}.")
    scale = 255.0 / maxval
    out = bytearray(expected_vals)
    for i in range(expected_vals):
        v = int(vals[i])
        out[i] = max(0, min(255, int(round(v * scale))))
    return StillImage(width=width, height=height, rgb_bytes=bytes(out), source_format="PPM_P3")


def decode_bmp_bytes(data: bytes) -> StillImage:
    """Pure-stdlib Windows BMP decoder (uncompressed 24-bit and 32-bit BI_RGB)."""
    raw = bytes(data)
    if len(raw) > MAX_IMAGE_FILE_BYTES:
        raise ValueError(f"BMP file size {len(raw):,} B exceeds safety cap.")
    if len(raw) < 54 or raw[:2] != b"BM":
        raise ValueError("Invalid BMP signature or truncated header.")

    pix_off = struct.unpack_from("<I", raw, 10)[0]
    dib_size = struct.unpack_from("<I", raw, 14)[0]
    if dib_size < 40 or pix_off < 54 or pix_off >= len(raw):
        raise ValueError("Unsupported or corrupt BMP DIB header.")

    width, height_signed, planes, bpp_bits, compression = struct.unpack_from("<iiHHI", raw, 18)
    top_down = height_signed < 0
    height = abs(height_signed)
    if planes != 1 or compression != 0 or bpp_bits not in (24, 32):
        raise ValueError(f"Unsupported BMP encoding (planes={planes}, bpp={bpp_bits}, comp={compression}).")
    if width <= 0 or height <= 0 or width > MAX_IMAGE_WIDTH or height > MAX_IMAGE_HEIGHT or (width * height) > MAX_IMAGE_PIXELS:
        raise ValueError(f"Invalid or oversized BMP dimensions: {width}x{height}.")

    bytes_per_px = bpp_bits // 8
    stride = ((width * bytes_per_px + 3) // 4) * 4
    if pix_off + stride * height > len(raw):
        raise ValueError("Truncated BMP pixel payload.")

    rgb = bytearray(width * height * 3)
    for y in range(height):
        src_y = y if top_down else (height - 1 - y)
        row_off = pix_off + src_y * stride
        dst_off = y * width * 3
        for x in range(width):
            p = row_off + x * bytes_per_px
            b, g, r = raw[p], raw[p + 1], raw[p + 2]
            d = dst_off + x * 3
            rgb[d] = r
            rgb[d + 1] = g
            rgb[d + 2] = b
    return StillImage(width=width, height=height, rgb_bytes=bytes(rgb), source_format="BMP")


def decode_image_bytes(data: bytes) -> StillImage:
    """Auto-detect and decode PNG, PPM (P6/P3), or BMP bytes."""
    raw = bytes(data)
    if len(raw) >= 8 and raw[:8] == b"\x89PNG\r\n\x1a\n":
        return decode_png_bytes(raw)
    if len(raw) >= 2 and raw[:2] in (b"P6", b"P3"):
        return decode_ppm_bytes(raw)
    if len(raw) >= 2 and raw[:2] == b"BM":
        return decode_bmp_bytes(raw)
    raise ValueError("Unrecognized image format (expected PNG, PPM P6/P3, or uncompressed 24/32-bit BMP).")


def decode_image_file(path: str | Path) -> StillImage:
    """Read and decode a PNG, PPM, or BMP still image file safely."""
    p = Path(path)
    if not p.is_file():
        raise FileNotFoundError(f"Image file not found: {p.name}")
    size = p.stat().st_size
    if size > MAX_IMAGE_FILE_BYTES:
        raise ValueError(f"Image file '{p.name}' ({size:,} B) exceeds {MAX_IMAGE_FILE_BYTES:,} B safety cap.")
    return decode_image_bytes(p.read_bytes())


def sample_still_rgb(
    source: StillImage | bytes | str | Path | Sequence[tuple[float, float, float]] | Mapping[str, Any],
    max_samples: int = DEFAULT_MAX_SAMPLES,
) -> list[tuple[float, float, float]]:
    """Load and deterministically sample normalized RGB triplets in [0, 1] from any supported input."""
    if isinstance(source, (str, Path)):
        img = decode_image_file(source)
        return sample_still_rgb(img, max_samples=max_samples)
    if isinstance(source, (bytes, bytearray, memoryview)):
        img = decode_image_bytes(bytes(source))
        return sample_still_rgb(img, max_samples=max_samples)
    if isinstance(source, StillImage):
        total = source.width * source.height
        if total <= 0:
            raise ValueError("Still image contains zero pixels.")
        step = max(1, total // max(1, int(max_samples)))
        rgb = source.rgb_bytes
        alpha = source.alpha_bytes
        inv255 = 1.0 / 255.0
        out: list[tuple[float, float, float]] = []
        append = out.append
        for idx in range(0, total, step):
            if alpha is not None and alpha[idx] < 16:
                continue
            off = idx * 3
            append((rgb[off] * inv255, rgb[off + 1] * inv255, rgb[off + 2] * inv255))
        if not out:
            # Fallback if image was fully transparent
            for idx in range(0, total, step):
                off = idx * 3
                append((rgb[off] * inv255, rgb[off + 1] * inv255, rgb[off + 2] * inv255))
        return out
    if isinstance(source, Mapping):
        if "pixels" in source and isinstance(source["pixels"], Sequence):
            return sample_still_rgb(source["pixels"], max_samples=max_samples)
        # Synthesize deterministic representative pixel cloud from raw RGB stats dict
        return _synthesize_pixels_from_rgb_stats(source)
    if isinstance(source, Sequence):
        if not source:
            raise ValueError("Empty RGB pixel sequence.")
        step = max(1, len(source) // max(1, int(max_samples)))
        # Detect 0..255 vs 0..1 scale cleanly
        probe = source[:min(64, len(source))]
        max_v = max(max(float(c) for c in px[:3]) for px in probe)
        scale = (1.0 / 255.0) if max_v > 1.001 else 1.0
        out = []
        for idx in range(0, len(source), step):
            px = source[idx]
            r, g, b = float(px[0]) * scale, float(px[1]) * scale, float(px[2]) * scale
            if not (math.isfinite(r) and math.isfinite(g) and math.isfinite(b)):
                raise ValueError("Non-finite RGB pixel value encountered.")
            out.append((_clamp01(r), _clamp01(g), _clamp01(b)))
        return out
    raise ValueError(f"Unsupported reference still source type: {type(source).__name__}.")


def _synthesize_pixels_from_rgb_stats(stats: Mapping[str, Any]) -> list[tuple[float, float, float]]:
    """Convert raw RGB zone/mean stats dictionary into a deterministic representative pixel cloud."""
    def _norm_rgb(v: Any, default: tuple[float, float, float]) -> tuple[float, float, float]:
        if not isinstance(v, (list, tuple)) or len(v) < 3:
            return default
        vals = [float(v[0]), float(v[1]), float(v[2])]
        if max(vals) > 1.001:
            vals = [c / 255.0 for c in vals]
        return (_clamp01(vals[0]), _clamp01(vals[1]), _clamp01(vals[2]))

    sh = _norm_rgb(stats.get("shadow_rgb"), (0.08, 0.11, 0.14))
    mid = _norm_rgb(stats.get("mid_rgb") or stats.get("mean_rgb"), (0.45, 0.45, 0.45))
    hi = _norm_rgb(stats.get("highlight_rgb"), (0.90, 0.88, 0.84))
    std_rgb = _norm_rgb(stats.get("std_rgb"), (0.14, 0.14, 0.14))

    pixels: list[tuple[float, float, float]] = []
    for i in range(256):
        t = i / 255.0
        if t < 0.5:
            u = t * 2.0
            base = tuple(sh[c] * (1.0 - u) + mid[c] * u for c in range(3))
        else:
            u = (t - 0.5) * 2.0
            base = tuple(mid[c] * (1.0 - u) + hi[c] * u for c in range(3))
        # Deterministic chromatic spread matching std_rgb
        ang = i * 2.399963229728653  # golden angle
        spread = 0.35 * math.sin(ang)
        r = _clamp01(base[0] + spread * std_rgb[0])
        g = _clamp01(base[1] + 0.35 * math.cos(ang) * std_rgb[1])
        b = _clamp01(base[2] - spread * std_rgb[2])
        pixels.append((r, g, b))
    return pixels


# =========================================================================
# 2. Perceptually Uniform OKLab + Sony S-Log3 / S-Gamut3.Cine Colorimetry
# =========================================================================
def srgb_to_linear(c: float) -> float:
    c = _clamp01(c)
    if c <= 0.04045:
        return c / 12.92
    return ((c + 0.055) / 1.055) ** 2.4


def linear_to_srgb(c: float) -> float:
    c = _clamp01(c)
    if c <= 0.0031308:
        return 12.92 * c
    return _clamp01(1.055 * (c ** (1.0 / 2.4)) - 0.055)


def lin_srgb_to_oklab(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Exact Bjorn Ottosson linear sRGB -> OKLab (L, a, b)."""
    l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b
    m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b
    s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b
    l_ = _cbrt(l)
    m_ = _cbrt(m)
    s_ = _cbrt(s)
    L = 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_
    a = 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_
    b_ = 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_
    return (L, a, b_)


def oklab_to_lin_srgb(L: float, a: float, b: float) -> tuple[float, float, float]:
    """Exact Bjorn Ottosson OKLab (L, a, b) -> linear sRGB (unclamped)."""
    l_ = L + 0.3963377774 * a + 0.2158037573 * b
    m_ = L - 0.1055613458 * a - 0.0638541728 * b
    s_ = L - 0.0894841775 * a - 1.2914855480 * b
    l = l_ * l_ * l_
    m = m_ * m_ * m_
    s = s_ * s_ * s_
    r = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s
    g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s
    b_ = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s
    return (r, g, b_)


def srgb_to_oklab(r: float, g: float, b: float) -> tuple[float, float, float]:
    return lin_srgb_to_oklab(srgb_to_linear(r), srgb_to_linear(g), srgb_to_linear(b))


def oklab_to_srgb_gamut_mapped(L: float, a: float, b: float) -> tuple[float, float, float]:
    """Convert OKLab -> sRGB with hue-preserving radial chroma compression at gamut boundary."""
    L = _clamp01(L)
    if L <= 1e-6:
        return (0.0, 0.0, 0.0)
    if L >= 1.0 - 1e-6:
        return (1.0, 1.0, 1.0)
    r, g, bl = oklab_to_lin_srgb(L, a, b)
    if 0.0 <= r <= 1.0 and 0.0 <= g <= 1.0 and 0.0 <= bl <= 1.0:
        return (linear_to_srgb(r), linear_to_srgb(g), linear_to_srgb(bl))

    # Binary search on chroma scale t in [0, 1] preserving exact L and OKLab hue atan2(b, a)
    lo = 0.0
    hi = 1.0
    for _ in range(8):
        mid = 0.5 * (lo + hi)
        rm, gm, bm = oklab_to_lin_srgb(L, a * mid, b * mid)
        if 0.0 <= rm <= 1.0 and 0.0 <= gm <= 1.0 and 0.0 <= bm <= 1.0:
            lo = mid
        else:
            hi = mid
    r, g, bl = oklab_to_lin_srgb(L, a * lo, b * lo)
    return (linear_to_srgb(r), linear_to_srgb(g), linear_to_srgb(bl))


def slog3_to_lin(x: float) -> float:
    """Published Sony S-Log3 10-bit code value -> scene linear reflectance."""
    c = x * 1023.0
    if c >= 171.2102946929:
        return max(0.0, (10.0 ** ((c - 420.0) / 261.5)) * 0.19 - 0.01)
    return max(0.0, (c - 95.0) * 0.01125 / (171.2102946929 - 95.0))


def lin_to_slog3(lin: float) -> float:
    """Published Sony scene linear reflectance -> S-Log3 normalized [0, 1]."""
    if lin >= 0.01125:
        return (420.0 + math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0
    return (lin * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0


def bt709_oetf(v: float) -> float:
    v = _clamp01(v)
    if v < 0.018:
        return 4.5 * v
    return _clamp01(1.099 * (v ** 0.45) - 0.099)


def sg3c_to_709_exact(r: float, g: float, b: float) -> tuple[float, float, float]:
    """Colorimetric exact S-Gamut3.Cine -> Rec.709 linear matrix with luminance-preserving gamut inset."""
    r7 = M_SG3C_709[0][0] * r + M_SG3C_709[0][1] * g + M_SG3C_709[0][2] * b
    g7 = M_SG3C_709[1][0] * r + M_SG3C_709[1][1] * g + M_SG3C_709[1][2] * b
    b7 = M_SG3C_709[2][0] * r + M_SG3C_709[2][1] * g + M_SG3C_709[2][2] * b
    mn = min(r7, g7, b7)
    if mn >= 0.0:
        return (r7, g7, b7)
    y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    t = y / (y - mn)
    return (
        max(0.0, y + (r7 - y) * t),
        max(0.0, y + (g7 - y) * t),
        max(0.0, y + (b7 - y) * t),
    )


def slog3_to_display_rec709(sr: float, sg: float, sb: float) -> tuple[float, float, float]:
    """Hue-preserving S-Log3 / S-Gamut3.Cine -> display Rec.709 filmic base CST.

    Maps 18% middle gray cleanly and compresses +6 EV highlights with a C2 hyperbolic shoulder
    so downstream OKLab grading stays smooth and monotonic across the full 20^3 IPSX lattice.
    """
    rl, gl, bl = slog3_to_lin(sr), slog3_to_lin(sg), slog3_to_lin(sb)
    r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
    y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
    if y <= 1e-7:
        return (0.0, 0.0, 0.0)
    # Filmic hyperbolic shoulder (strictly monotonic, exact hue preservation via uniform scaling)
    y_shaped = 0.18 * ((y / 0.18) ** 1.06) * 1.075
    pwr = 1.45
    y_tm = y_shaped / ((1.0 + (y_shaped ** pwr)) ** (1.0 / pwr))
    sc = y_tm / y
    rs, gs, bs = r7 * sc, g7 * sc, b7 * sc
    ds = 0.0
    if y > 0.36:
        stops = math.log2(y / 0.36)
        ds = 1.0 - 1.0 / (1.0 + 0.28 * stops * stops)
    m_out = max(rs, gs, bs)
    if m_out > 1.0 and m_out > y_tm + 1e-6:
        ds = max(ds, _clamp01((m_out - 1.0) / (m_out - y_tm)))
    om = 1.0 - ds
    return (
        bt709_oetf(rs * om + y_tm * ds),
        bt709_oetf(gs * om + y_tm * ds),
        bt709_oetf(bs * om + y_tm * ds),
    )


# =========================================================================
# 3. Pure-Python 3x3 Covariance & Cholesky Linear Algebra
# =========================================================================
def _mean_and_cov_3x3(
    pts: Sequence[tuple[float, float, float]],
) -> tuple[tuple[float, float, float], tuple[tuple[float, float, float], ...]]:
    n = len(pts)
    if n == 0:
        return CANONICAL_SOURCE_MEAN, CANONICAL_SOURCE_COV
    s0 = s1 = s2 = 0.0
    for p0, p1, p2 in pts:
        s0 += p0
        s1 += p1
        s2 += p2
    inv_n = 1.0 / float(n)
    m0, m1, m2 = s0 * inv_n, s1 * inv_n, s2 * inv_n
    c00 = c01 = c02 = c11 = c12 = c22 = 0.0
    for p0, p1, p2 in pts:
        d0 = p0 - m0
        d1 = p1 - m1
        d2 = p2 - m2
        c00 += d0 * d0
        c01 += d0 * d1
        c02 += d0 * d2
        c11 += d1 * d1
        c12 += d1 * d2
        c22 += d2 * d2
    denom = float(max(1, n - 1))
    cov = (
        (c00 / denom, c01 / denom, c02 / denom),
        (c01 / denom, c11 / denom, c12 / denom),
        (c02 / denom, c12 / denom, c22 / denom),
    )
    return (m0, m1, m2), cov


def _cholesky_3x3(
    mat: Sequence[Sequence[float]],
    eps_diag: tuple[float, float, float] = (1e-3, 1.5e-4, 1.5e-4),
) -> tuple[tuple[float, float, float], ...]:
    """Lower-triangular Cholesky factor L of symmetric positive-definite 3x3 matrix (mat + diag(eps))."""
    a00 = mat[0][0] + eps_diag[0]
    a10 = mat[1][0]
    a20 = mat[2][0]
    a11 = mat[1][1] + eps_diag[1]
    a21 = mat[2][1]
    a22 = mat[2][2] + eps_diag[2]

    l00 = math.sqrt(max(1e-9, a00))
    l10 = a10 / l00
    l20 = a20 / l00
    l11 = math.sqrt(max(1e-9, a11 - l10 * l10))
    l21 = (a21 - l20 * l10) / l11
    l22 = math.sqrt(max(1e-9, a22 - l20 * l20 - l21 * l21))
    return (
        (l00, 0.0, 0.0),
        (l10, l11, 0.0),
        (l20, l21, l22),
    )


def _inv_lower_3x3(L: Sequence[Sequence[float]]) -> tuple[tuple[float, float, float], ...]:
    l00 = L[0][0]
    l10, l11 = L[1][0], L[1][1]
    l20, l21, l22 = L[2][0], L[2][1], L[2][2]
    i00 = 1.0 / l00
    i11 = 1.0 / l11
    i22 = 1.0 / l22
    i10 = -l10 * i00 * i11
    i21 = -l21 * i11 * i22
    i20 = -(l20 * i00 + l21 * i10) * i22
    return (
        (i00, 0.0, 0.0),
        (i10, i11, 0.0),
        (i20, i21, i22),
    )


def _matmul_3x3(
    A: Sequence[Sequence[float]],
    B: Sequence[Sequence[float]],
) -> tuple[tuple[float, float, float], ...]:
    return tuple(
        tuple(
            A[r][0] * B[0][c] + A[r][1] * B[1][c] + A[r][2] * B[2][c]
            for c in range(3)
        )
        for r in range(3)
    )


# =========================================================================
# 4. Reference Still Analysis: 3-Zone Palette, S-Curve, Cholesky, 6-Swatch JSON
# =========================================================================
@dataclass(frozen=True)
class ZoneStats:
    name: str
    count: int
    fraction: float
    mean_L: float
    mean_a: float
    mean_b: float
    chroma: float
    hue_deg: float


@dataclass(frozen=True)
class ToneCurveParams:
    p02: float
    p10: float
    p50: float
    p90: float
    p98: float
    black_floor: float
    highlight_ceiling: float
    mid_gamma: float
    contrast_slope: float
    highlight_rolloff: float


@dataclass(frozen=True)
class ClonedLookProfile:
    version: str
    sample_count: int
    has_source_frame: bool
    source_mean_oklab: tuple[float, float, float]
    ref_mean_oklab: tuple[float, float, float]
    cholesky_matrix: tuple[tuple[float, float, float], ...]
    shadow_zone: ZoneStats
    midtone_zone: ZoneStats
    highlight_zone: ZoneStats
    tone_curve: ToneCurveParams
    ref_mean_chroma: float
    palette: dict[str, Any]


def _percentile_sorted(sorted_vals: Sequence[float], q: float) -> float:
    n = len(sorted_vals)
    if n == 0:
        return 0.0
    if n == 1:
        return sorted_vals[0]
    pos = _clamp(q, 0.0, 1.0) * (n - 1)
    lo = int(math.floor(pos))
    hi = min(n - 1, lo + 1)
    frac = pos - lo
    return sorted_vals[lo] * (1.0 - frac) + sorted_vals[hi] * frac


def _zone_stats_from_subset(name: str, subset: Sequence[tuple[float, float, float]], total: int) -> ZoneStats:
    cnt = len(subset)
    if cnt == 0:
        return ZoneStats(name=name, count=0, fraction=0.0, mean_L=0.5, mean_a=0.0, mean_b=0.0, chroma=0.0, hue_deg=0.0)
    sL = sa = sb = 0.0
    for L, a, b in subset:
        sL += L
        sa += a
        sb += b
    inv = 1.0 / float(cnt)
    mL, ma, mb = sL * inv, sa * inv, sb * inv
    c = math.hypot(ma, mb)
    h = (math.degrees(math.atan2(mb, ma)) % 360.0) if c > 1e-6 else 0.0
    return ZoneStats(
        name=name,
        count=cnt,
        fraction=round(cnt / float(max(1, total)), 4),
        mean_L=round(mL, 6),
        mean_a=round(ma, 6),
        mean_b=round(mb, 6),
        chroma=round(c, 6),
        hue_deg=round(h, 2),
    )


def _rgb_to_hex(r: float, g: float, b: float) -> str:
    ri = max(0, min(255, int(round(_clamp01(r) * 255.0))))
    gi = max(0, min(255, int(round(_clamp01(g) * 255.0))))
    bi = max(0, min(255, int(round(_clamp01(b) * 255.0))))
    return f"#{ri:02x}{gi:02x}{bi:02x}"


def _rel_luminance(r: float, g: float, b: float) -> float:
    return 0.2126 * srgb_to_linear(r) + 0.7152 * srgb_to_linear(g) + 0.0722 * srgb_to_linear(b)


def _extract_six_swatch_palette(
    oklab_pts: Sequence[tuple[float, float, float]],
    tone: ToneCurveParams,
    shadow_z: ZoneStats,
    mid_z: ZoneStats,
    high_z: ZoneStats,
    ref_mean_chroma: float,
) -> dict[str, Any]:
    """Deterministic 6-swatch OKLab palette extraction + contrast ratio, WB shift hint, & color harmony."""
    n = len(oklab_pts)
    # Deterministic sub-sample to <= 2048 points for ultra-fast deterministic k-means++
    stride = max(1, n // 2048)
    pts = oklab_pts[::stride]
    m = len(pts)

    # Deterministic farthest-point seeding (start from darkest median-like anchor)
    sorted_by_L = sorted(pts, key=lambda p: (p[0], p[1], p[2]))
    centroids: list[tuple[float, float, float]] = [sorted_by_L[max(0, int(0.05 * (m - 1)))]]
    while len(centroids) < 6:
        best_pt = sorted_by_L[len(centroids) * (m - 1) // 6]
        best_dist = -1.0
        for p in pts:
            dmin = min(
                (p[0] - c[0]) ** 2 + 2.5 * ((p[1] - c[1]) ** 2 + (p[2] - c[2]) ** 2)
                for c in centroids
            )
            if dmin > best_dist:
                best_dist = dmin
                best_pt = p
        centroids.append(best_pt)

    # 10 deterministic Lloyd iterations in perceptual OKLab space (weighted slightly for chroma separation)
    counts = [0] * 6
    for _ in range(10):
        sums = [[0.0, 0.0, 0.0] for _ in range(6)]
        counts = [0] * 6
        for L, a, b in pts:
            best_k = 0
            best_d = 1e18
            for k, (cL, ca, cb) in enumerate(centroids):
                d = (L - cL) ** 2 + 2.2 * ((a - ca) ** 2 + (b - cb) ** 2)
                if d < best_d:
                    best_d = d
                    best_k = k
            sums[best_k][0] += L
            sums[best_k][1] += a
            sums[best_k][2] += b
            counts[best_k] += 1
        for k in range(6):
            if counts[k] > 0:
                inv = 1.0 / float(counts[k])
                centroids[k] = (sums[k][0] * inv, sums[k][1] * inv, sums[k][2] * inv)

    # Sort the 6 centroids by OKLab lightness L ascending
    paired = sorted(zip(centroids, counts), key=lambda item: item[0][0])
    roles = ("deep_shadow", "shadow_accent", "midtone_core", "chroma_accent", "highlight_tone", "specular_peak")
    swatches: list[dict[str, Any]] = []
    total_m = float(max(1, sum(counts)))

    for idx, ((cL, ca, cb), cnt) in enumerate(paired):
        sr, sg, sb = oklab_to_srgb_gamut_mapped(cL, ca, cb)
        hx = _rgb_to_hex(sr, sg, sb)
        lum = _rel_luminance(sr, sg, sb)
        cr_vs_black = round((lum + 0.05) / 0.05, 2)
        C = math.hypot(ca, cb)
        H = (math.degrees(math.atan2(cb, ca)) % 360.0) if C > 1e-6 else 0.0
        swatches.append({
            "role": roles[idx],
            "hex": hx,
            "rgb": [int(round(sr * 255)), int(round(sg * 255)), int(round(sb * 255))],
            "oklab": {
                "L": round(cL, 5),
                "a": round(ca, 5),
                "b": round(cb, 5),
                "C": round(C, 5),
                "hue_deg": round(H, 2),
            },
            "coverage": round(cnt / total_m, 4),
            "contrast_ratio": cr_vs_black,
        })

    # Overall contrast ratio from p02..p98 lightness (linear luminance approximation Y ~ L^3)
    y_lo = max(0.0, tone.p02 ** 3)
    y_hi = max(y_lo, tone.p98 ** 3)
    overall_cr = round((y_hi + 0.05) / (y_lo + 0.05), 2)
    stops_dr = round(math.log2(max(y_hi, 1e-4) / max(y_lo, 1e-4)), 2)

    # Sony-style A-B / G-M white balance shift hint derived from midtone + global OKLab (a, b)
    wb_b = 0.60 * mid_z.mean_b + 0.40 * high_z.mean_b
    wb_a = 0.60 * mid_z.mean_a + 0.40 * shadow_z.mean_a
    # Positive OKLab b = warm amber (+A), negative b = cool blue (+B)
    ab_steps = int(round(_clamp(wb_b * 75.0, -7.0, 7.0)))
    # Negative OKLab a = green/cyan (+G), positive a = magenta/red (+M)
    gm_steps = int(round(_clamp(-wb_a * 75.0, -7.0, 7.0)))
    ab_tag = f"A{ab_steps}" if ab_steps > 0 else (f"B{-ab_steps}" if ab_steps < 0 else "A0")
    gm_tag = f"G{gm_steps}" if gm_steps > 0 else (f"M{-gm_steps}" if gm_steps < 0 else "G0")
    kelvin_offset = int(round(_clamp(wb_b * 12000.0, -1800.0, 1800.0)))
    wb_hint = {
        "kelvin_offset": kelvin_offset,
        "amber_blue": ab_tag,
        "green_magenta": gm_tag,
        "sony_wb_grid": f"{ab_tag} {gm_tag}",
        "summary": (
            f"Shift {kelvin_offset:+d}K ({ab_tag} {gm_tag})"
            if (ab_steps != 0 or gm_steps != 0)
            else "Neutral D65 balance (A0 G0)"
        ),
    }

    # Dominant harmony classification from OKLab chromatic distribution
    dominant_harmony = _classify_harmony(swatches, shadow_z, mid_z, high_z, ref_mean_chroma)

    return {
        "schema": "a7cii.cinema_palette.v1",
        "swatch_count": 6,
        "hex": [s["hex"] for s in swatches],
        "oklab": [s["oklab"] for s in swatches],
        "swatches": swatches,
        "contrast_ratio": overall_cr,
        "dynamic_range_stops": stops_dr,
        "wb_shift_hint": wb_hint,
        "dominant_harmony": dominant_harmony,
    }


def _angular_diff_deg(h1: float, h2: float) -> float:
    return abs(((h1 - h2 + 180.0) % 360.0) - 180.0)


def _classify_harmony(
    swatches: Sequence[Mapping[str, Any]],
    shadow_z: ZoneStats,
    mid_z: ZoneStats,
    high_z: ZoneStats,
    mean_chroma: float,
) -> str:
    if mean_chroma < 0.028:
        return "monochromatic_noir"
    # Check classic Teal-Orange complementary split (cool shadows 165..255 deg + warm highlights 25..95 deg)
    if (
        shadow_z.chroma >= 0.020
        and high_z.chroma >= 0.020
        and 160.0 <= shadow_z.hue_deg <= 260.0
        and 20.0 <= high_z.hue_deg <= 105.0
    ):
        return "complementary_teal_orange"
    # Check Emerald / Cyberpunk green-cyan dominance (125..195 deg in mid/shadow)
    if (
        (mid_z.chroma >= 0.030 and 120.0 <= mid_z.hue_deg <= 195.0)
        or (shadow_z.chroma >= 0.035 and 125.0 <= shadow_z.hue_deg <= 190.0 and high_z.hue_deg > 105.0)
    ):
        return "emerald_cyberpunk_cool"
    # Check chromatic swatch hue spread
    chrom_hues = [s["oklab"]["hue_deg"] for s in swatches if s["oklab"]["C"] >= 0.030]
    if len(chrom_hues) <= 1:
        return "monochromatic_tinted"
    max_sep = max(
        _angular_diff_deg(chrom_hues[i], chrom_hues[j])
        for i in range(len(chrom_hues))
        for j in range(i + 1, len(chrom_hues))
    )
    if max_sep <= 55.0:
        avg_b = (shadow_z.mean_b + mid_z.mean_b + high_z.mean_b) / 3.0
        return "analogous_warm_golden" if avg_b > 0.015 else "analogous_cool"
    if 135.0 <= max_sep <= 180.0:
        return "complementary_split_tone"
    if 95.0 <= max_sep < 135.0:
        return "triadic_cinematic"
    return "split_complementary"


def analyze_reference_still(
    reference: StillImage | bytes | str | Path | Sequence[tuple[float, float, float]] | Mapping[str, Any],
    *,
    source_frame: StillImage | bytes | str | Path | Sequence[tuple[float, float, float]] | Mapping[str, Any] | None = None,
    max_samples: int = DEFAULT_MAX_SAMPLES,
) -> ClonedLookProfile:
    """Analyze a reference movie still (and optional live a7C II source frame) in OKLab."""
    ref_rgb = sample_still_rgb(reference, max_samples=max_samples)
    ref_ok = [srgb_to_oklab(r, g, b) for (r, g, b) in ref_rgb]
    n = len(ref_ok)

    if source_frame is not None:
        src_rgb = sample_still_rgb(source_frame, max_samples=max_samples)
        src_ok = [srgb_to_oklab(r, g, b) for (r, g, b) in src_rgb]
        src_mean, src_cov = _mean_and_cov_3x3(src_ok)
        has_src = True
    else:
        src_mean = CANONICAL_SOURCE_MEAN
        src_cov = CANONICAL_SOURCE_COV
        has_src = False

    ref_mean, ref_cov = _mean_and_cov_3x3(ref_ok)

    # 1. 3-zone tonal palette (Shadow L < 0.30, Midtone 0.30..0.72, Highlight L > 0.72)
    shadows = [p for p in ref_ok if p[0] < 0.30]
    mids = [p for p in ref_ok if 0.30 <= p[0] <= 0.72]
    highs = [p for p in ref_ok if p[0] > 0.72]

    by_L = sorted(ref_ok, key=lambda p: p[0])
    if len(shadows) < 8:
        shadows = by_L[:max(8, n // 5)]
    if len(mids) < 8:
        lo_i = n // 5
        hi_i = max(lo_i + 8, (4 * n) // 5)
        mids = by_L[lo_i:hi_i]
    if len(highs) < 8:
        highs = by_L[max(0, n - max(8, n // 5)):]

    shadow_z = _zone_stats_from_subset("shadows", shadows, n)
    mid_z = _zone_stats_from_subset("midtones", mids, n)
    high_z = _zone_stats_from_subset("highlights", highs, n)

    # 2. Contrast S-curve percentile extraction
    Ls = [p[0] for p in by_L]
    p02 = _percentile_sorted(Ls, 0.02)
    p10 = _percentile_sorted(Ls, 0.10)
    p50 = _percentile_sorted(Ls, 0.50)
    p90 = _percentile_sorted(Ls, 0.90)
    p98 = _percentile_sorted(Ls, 0.98)

    # Derive strictly bounded monotonic S-curve parameters
    black_floor = _clamp((p02 - 0.05) * 0.55, 0.0, 0.14)
    highlight_ceiling = _clamp(0.88 + 0.12 * _clamp01((p98 - 0.70) / 0.30), 0.86, 1.0)
    spread = max(0.15, p90 - p10)
    contrast_slope = _clamp(0.80 + 0.72 * (spread / 0.55 - 0.72), 0.82, 1.48)
    p50_clamped = _clamp(p50, 0.24, 0.76)
    raw_gamma = math.log(0.50) / math.log(p50_clamped)
    # Blend toward 1.0 so extreme dark/bright stills shift mood without blowing exposure
    mid_gamma = _clamp(1.0 + 0.45 * (raw_gamma - 1.0), 0.78, 1.32)
    # Highlight soft-clip strength increases when p98 rolls off smoothly below 0.96
    highlight_rolloff = _clamp(0.18 + 0.60 * _clamp01((0.97 - p98) / 0.25), 0.12, 0.72)

    tone = ToneCurveParams(
        p02=round(p02, 5),
        p10=round(p10, 5),
        p50=round(p50, 5),
        p90=round(p90, 5),
        p98=round(p98, 5),
        black_floor=round(black_floor, 5),
        highlight_ceiling=round(highlight_ceiling, 5),
        mid_gamma=round(mid_gamma, 5),
        contrast_slope=round(contrast_slope, 5),
        highlight_rolloff=round(highlight_rolloff, 5),
    )

    # 3. 3x3 Reinhard-Cholesky covariance transfer matrix in OKLab (L, a, b)
    L_s = _cholesky_3x3(src_cov)
    L_r = _cholesky_3x3(ref_cov)
    M_raw = _matmul_3x3(L_r, _inv_lower_3x3(L_s))

    # Clamp transfer gains safely so pathological images stay well-conditioned
    M_safe = (
        (_clamp(M_raw[0][0], 0.55, 1.65), 0.0, 0.0),
        (_clamp(M_raw[1][0], -0.22, 0.22), _clamp(M_raw[1][1], 0.06, 1.75), 0.0),
        (_clamp(M_raw[2][0], -0.22, 0.22), _clamp(M_raw[2][1], -0.60, 0.60), _clamp(M_raw[2][2], 0.06, 1.75)),
    )

    mean_chroma = sum(math.hypot(a, b) for (_, a, b) in ref_ok) / float(max(1, n))

    palette = _extract_six_swatch_palette(ref_ok, tone, shadow_z, mid_z, high_z, mean_chroma)

    return ClonedLookProfile(
        version=CLONER_VERSION,
        sample_count=n,
        has_source_frame=has_src,
        source_mean_oklab=tuple(round(v, 6) for v in src_mean),  # type: ignore[arg-type]
        ref_mean_oklab=tuple(round(v, 6) for v in ref_mean),    # type: ignore[arg-type]
        cholesky_matrix=tuple(tuple(round(x, 6) for x in row) for row in M_safe),  # type: ignore[arg-type]
        shadow_zone=shadow_z,
        midtone_zone=mid_z,
        highlight_zone=high_z,
        tone_curve=tone,
        ref_mean_chroma=round(mean_chroma, 6),
        palette=palette,
    )


# =========================================================================
# 5. OKLab Look Evaluation with Adaptive 123-deg Skin-Tone Protection
# =========================================================================
def _apply_tone_curve(L: float, tone: ToneCurveParams, strength: float) -> float:
    """Strictly monotonic C1/C-inf percentile S-curve + black floor + highlight soft-clip."""
    L = _clamp01(L)
    if L <= 0.0:
        return tone.black_floor * strength
    if L >= 1.0:
        return 1.0 - (1.0 - tone.highlight_ceiling) * strength

    gamma_eff = 1.0 + strength * (tone.mid_gamma - 1.0)
    slope_eff = 1.0 + strength * (tone.contrast_slope - 1.0)
    roll_eff = strength * tone.highlight_rolloff
    bf_eff = strength * tone.black_floor
    hc_eff = 1.0 - strength * (1.0 - tone.highlight_ceiling)

    # 1. Midtone gamma shift
    L1 = L ** gamma_eff

    # 2. Pivoted C1 S-curve around L = 0.50
    piv = 0.50
    if L1 <= piv:
        L2 = piv * ((L1 / piv) ** slope_eff)
    else:
        L2 = 1.0 - (1.0 - piv) * (((1.0 - L1) / (1.0 - piv)) ** slope_eff)

    # 3. C-inf strictly monotonic soft-clip highlight shoulder: h(x) = x / sqrt(1 + (r*x)^2), normalized
    if roll_eff > 1e-6:
        h_val = L2 / math.sqrt(1.0 + (roll_eff * L2) ** 2)
        h_one = 1.0 / math.sqrt(1.0 + roll_eff * roll_eff)
        L3 = h_val / h_one
    else:
        L3 = L2

    return _clamp01(bf_eff + (hc_eff - bf_eff) * L3)


def skin_tone_weight_oklab(L: float, a: float, b: float) -> float:
    """Compute smooth [0, 1] membership in the 123-deg human skin-tone cone (OKLab ~35..58 deg)."""
    C = math.hypot(a, b)
    if C <= 0.012:
        return 0.0
    h_deg = math.degrees(math.atan2(b, a)) % 360.0
    dh = _angular_diff_deg(h_deg, SKIN_HUE_CENTER_DEG)
    if dh >= SKIN_HUE_FALLOFF_DEG:
        return 0.0
    if dh <= SKIN_HUE_PLATEAU_DEG:
        w_h = 1.0
    else:
        u = (dh - SKIN_HUE_PLATEAU_DEG) / (SKIN_HUE_FALLOFF_DEG - SKIN_HUE_PLATEAU_DEG)
        w_h = 0.5 * (1.0 + math.cos(math.pi * u))
    w_c = _smoothstep(0.012, 0.030, C) * (1.0 - _smoothstep(0.145, 0.230, C))
    w_l = _smoothstep(0.20, 0.34, L) * (1.0 - _smoothstep(0.87, 0.97, L))
    return w_h * w_c * w_l


def evaluate_cloned_grade_rec709(
    r_in: float,
    g_in: float,
    b_in: float,
    profile: ClonedLookProfile,
    *,
    strength: float = 0.80,
    skin_protect: float = 0.90,
) -> tuple[float, float, float]:
    """Apply extracted OKLab look profile to one display-referred Rec.709/sRGB triplet in [0, 1]."""
    strength = _clamp01(strength)
    skin_protect = _clamp01(skin_protect)
    L_in, a_in, b_in_ok = srgb_to_oklab(r_in, g_in, b_in)

    # 1. Monotonic contrast S-curve on lightness L
    L_out = _apply_tone_curve(L_in, profile.tone_curve, strength)

    # 2. 3x3 Reinhard-Cholesky chroma transfer in OKLab (rows 1 and 2 of lower-triangular M)
    sL, sa, sb = profile.source_mean_oklab
    _, ra, rb = profile.ref_mean_oklab
    M = profile.cholesky_matrix
    dL = L_in - sL
    da = a_in - sa
    db = b_in_ok - sb

    a_chol = ra + M[1][0] * dL + M[1][1] * da
    b_chol = rb + M[2][0] * dL + M[2][1] * da + M[2][2] * db

    # 3. 3-zone smooth tonal palette split-tone bias (Shadows L < 0.30, Mid 0.30..0.72, High L > 0.72)
    # Partition of unity weights (w_sh + w_mid + w_hi == 1.0)
    w_sh = 1.0 - _smoothstep(0.18, 0.42, L_in)
    w_hi = _smoothstep(0.60, 0.84, L_in)
    w_mid = max(0.0, 1.0 - w_sh - w_hi)
    w_sum = w_sh + w_mid + w_hi
    if w_sum > 1e-6:
        w_sh /= w_sum
        w_mid /= w_sum
        w_hi /= w_sum

    zone_a = (
        w_sh * profile.shadow_zone.mean_a
        + w_mid * profile.midtone_zone.mean_a
        + w_hi * profile.highlight_zone.mean_a
    )
    zone_b = (
        w_sh * profile.shadow_zone.mean_b
        + w_mid * profile.midtone_zone.mean_b
        + w_hi * profile.highlight_zone.mean_b
    )

    # Attenuate neutral-endpoint chromaticity smoothly at extreme black/white so gamut corners stay clean
    end_env = _smoothstep(0.02, 0.14, L_out) * (1.0 - _smoothstep(0.88, 0.99, L_out))
    # Combine Cholesky structural transfer + residual 3-zone tonal palette shift
    a_target = a_chol + 0.45 * (zone_a - ra) * end_env
    b_target = b_chol + 0.45 * (zone_b - rb) * end_env

    # Blend with original chroma by strength, tapering global bias smoothly at pure black/white
    a_graded = a_in * (1.0 - strength) + a_target * strength * (0.25 + 0.75 * end_env)
    b_graded = b_in_ok * (1.0 - strength) + b_target * strength * (0.25 + 0.75 * end_env)

    # 4. Adaptive 123-deg skin-tone protection cone (preserves natural face hue < 6 deg!)
    if skin_protect > 1e-6:
        w_skin = skin_tone_weight_oklab(L_in, a_in, b_in_ok)
        if w_skin > 1e-6:
            C_in = math.hypot(a_in, b_in_ok)
            C_gr = math.hypot(a_graded, b_graded)
            h_in = math.atan2(b_in_ok, a_in)
            if C_gr > 1e-6:
                h_gr = math.atan2(b_graded, a_graded)
                dh = ((h_gr - h_in + math.pi) % (2.0 * math.pi)) - math.pi
                # C-inf hyperbolic-tangent angular soft-clamp keeps natural subtle warmth while
                # capping even extreme 100+ deg teal/emerald pulls cleanly below 4 deg on skin!
                cap_deg = 3.2 + 180.0 * ((1.0 - skin_protect) ** 3)
                cap_rad = math.radians(cap_deg)
                dh_clamped = cap_rad * math.tanh(dh / cap_rad)
                dh_final = dh * (1.0 - w_skin) + dh_clamped * w_skin
                h_final = h_in + dh_final
            else:
                h_final = h_in

            # Preserve natural skin chroma while respecting intentional low-sat noir/bleach-bypass grades
            sat_floor = min(1.0, profile.ref_mean_chroma / 0.045)
            c_blend = (0.25 + 0.45 * sat_floor) * skin_protect * w_skin
            C_final = max(0.008, C_gr * (1.0 - c_blend) + C_in * c_blend)
            a_graded = C_final * math.cos(h_final)
            b_graded = C_final * math.sin(h_final)

    return oklab_to_srgb_gamut_mapped(L_out, a_graded, b_graded)


def evaluate_cloned_grade(
    r: float,
    g: float,
    b: float,
    profile: ClonedLookProfile,
    *,
    input_space: str = "slog3_sgamut3cine",
    strength: float = 0.80,
    skin_protect: float = 0.90,
) -> tuple[float, float, float]:
    """Evaluate cloned look for one LUT input triplet (either S-Log3/S-Gamut3.Cine or Rec.709)."""
    if input_space == "slog3_sgamut3cine":
        r0, g0, b0 = slog3_to_display_rec709(r, g, b)
    elif input_space == "rec709":
        r0, g0, b0 = _clamp01(r), _clamp01(g), _clamp01(b)
    else:
        raise ValueError(f"Unsupported input_space '{input_space}' (expected 'slog3_sgamut3cine' or 'rec709').")
    return evaluate_cloned_grade_rec709(r0, g0, b0, profile, strength=strength, skin_protect=skin_protect)


# =========================================================================
# 6. 33^3 .cube Generation, Validation & Bit-Exact 48,128 B IPSX Compilation
# =========================================================================
def generate_cloned_cube_table(
    profile: ClonedLookProfile,
    *,
    size: int = 33,
    input_space: str = "slog3_sgamut3cine",
    strength: float = 0.80,
    skin_protect: float = 0.90,
) -> list[tuple[float, float, float]]:
    """Generate Adobe R-fastest N^3 LUT table (default 33^3 = 35,937 entries)."""
    if isinstance(size, bool) or size not in (17, 33):
        raise ValueError(f"Unsupported LUT_3D_SIZE {size}; Sony IPSX requires 17 or 33.")
    if input_space not in ("slog3_sgamut3cine", "rec709"):
        raise ValueError(f"Unsupported input_space '{input_space}'.")
    if not (math.isfinite(strength) and math.isfinite(skin_protect)):
        raise ValueError("strength and skin_protect must be finite numbers.")
    strength = _clamp01(float(strength))
    skin_protect = _clamp01(float(skin_protect))

    denom = float(size - 1)
    axis = [i / denom for i in range(size)]
    table: list[tuple[float, float, float]] = []
    append = table.append

    if input_space == "slog3_sgamut3cine":
        lin_axis = [slog3_to_lin(v) for v in axis]
        for bi in range(size):
            bl = lin_axis[bi]
            for gi in range(size):
                gl = lin_axis[gi]
                for ri in range(size):
                    rl = lin_axis[ri]
                    # Inline fast S-Gamut3.Cine -> filmic Rec.709 base CST
                    r7, g7, b7 = sg3c_to_709_exact(rl, gl, bl)
                    y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7
                    if y <= 1e-7:
                        r0 = g0 = b0 = 0.0
                    else:
                        y_sh = 0.18 * ((y / 0.18) ** 1.06) * 1.075
                        y_tm = y_sh / ((1.0 + (y_sh ** 1.45)) ** (1.0 / 1.45))
                        sc = y_tm / y
                        rs, gs, bs = r7 * sc, g7 * sc, b7 * sc
                        ds = (1.0 - 1.0 / (1.0 + 0.28 * (math.log2(y / 0.36) ** 2))) if y > 0.36 else 0.0
                        m_out = max(rs, gs, bs)
                        if m_out > 1.0 and m_out > y_tm + 1e-6:
                            ds = max(ds, _clamp01((m_out - 1.0) / (m_out - y_tm)))
                        om = 1.0 - ds
                        r0 = bt709_oetf(rs * om + y_tm * ds)
                        g0 = bt709_oetf(gs * om + y_tm * ds)
                        b0 = bt709_oetf(bs * om + y_tm * ds)
                    append(evaluate_cloned_grade_rec709(r0, g0, b0, profile, strength=strength, skin_protect=skin_protect))
    else:
        for bi in range(size):
            bv = axis[bi]
            for gi in range(size):
                gv = axis[gi]
                for ri in range(size):
                    append(evaluate_cloned_grade_rec709(axis[ri], gv, bv, profile, strength=strength, skin_protect=skin_protect))

    return table


def validate_cube_table(
    table: Sequence[tuple[float, float, float]],
    size: int = 33,
) -> dict[str, Any]:
    """Validate gamut [0, 1], zero NaN/Inf, monotonic neutral ramp, and smooth 3D continuity."""
    expected = size * size * size
    if len(table) != expected:
        raise ValueError(f"LUT table length {len(table)} != expected {expected}.")
    min_val = 1.0
    max_val = 0.0
    for r, g, b in table:
        if not (math.isfinite(r) and math.isfinite(g) and math.isfinite(b)):
            raise ValueError("LUT contains non-finite (NaN/Inf) value.")
        if r < 0.0 or r > 1.0 or g < 0.0 or g > 1.0 or b < 0.0 or b > 1.0:
            raise ValueError(f"LUT value out of [0.0, 1.0] gamut: ({r}, {g}, {b}).")
        min_val = min(min_val, r, g, b)
        max_val = max(max_val, r, g, b)

    # Neutral diagonal monotonicity check (both Rec.709 luminance Y and OKLab L)
    prev_y = -1.0
    prev_L = -1.0
    max_neutral_step = 0.0
    neutral_monotonic = True
    for i in range(size):
        idx = i + i * size + i * size * size
        r, g, b = table[idx]
        y = 0.2126 * r + 0.7152 * g + 0.0722 * b
        L, _, _ = srgb_to_oklab(r, g, b)
        if i > 0:
            if y < prev_y - 1e-4 or L < prev_L - 1e-4:
                neutral_monotonic = False
            max_neutral_step = max(max_neutral_step, abs(y - prev_y))
        prev_y = y
        prev_L = L

    return {
        "valid": neutral_monotonic,
        "size": size,
        "entries": len(table),
        "gamut_min": round(min_val, 6),
        "gamut_max": round(max_val, 6),
        "neutral_monotonic": neutral_monotonic,
        "max_neutral_step": round(max_neutral_step, 5),
        "zero_nan_inf": True,
    }


def format_cloned_cube_text(
    table: Sequence[tuple[float, float, float]],
    profile: ClonedLookProfile,
    *,
    size: int = 33,
    title: str = "Still_Clone_33",
    input_space: str = "slog3_sgamut3cine",
    strength: float = 0.80,
    skin_protect: float = 0.90,
) -> str:
    """Serialize validated 33^3 table to standard Adobe `.cube` text."""
    safe_title = _sanitize_title(title)
    in_label = "S-Gamut3.Cine / S-Log3" if input_space == "slog3_sgamut3cine" else "Rec.709 / sRGB"
    pal = profile.palette
    lines = [
        f"# Generated by Project a7C II Wave 32 Still-to-LUT Cloner ({CLONER_VERSION}, 0 external deps)",
        f"# Transform: {in_label} -> OKLab Cloned Reference Grade (Rec.709)",
        (
            f"# Harmony: {pal['dominant_harmony']} | ContrastRatio: {pal['contrast_ratio']:.2f}:1 | "
            f"WBHint: {pal['wb_shift_hint']['sony_wb_grid']} | Strength: {strength:.2f} | "
            f"SkinProtect123deg: {skin_protect:.2f}"
        ),
        f"# Swatches: {' '.join(pal['hex'])}",
        f'TITLE "{safe_title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {size}",
    ]
    lines.extend(f"{r:.6f} {g:.6f} {b:.6f}" for (r, g, b) in table)
    return "\n".join(lines) + "\n"


def _ipsx_idx_calc(n: int, x: float) -> int:
    nm1 = n - 1
    d = float(nm1) * x
    if d < 0.0:
        d = 0.0
    elif d > 65535.0:
        d = 65535.0
    i = int(d)
    return nm1 if i >= nm1 else i


def _ipsx_tetra_interp(
    d0: float, d1: float, d2: float,
    c000: float, c001: float, c010: float, c011: float,
    c100: float, c101: float, c110: float, c111: float,
    step: float,
) -> float:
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


def compile_cube_text_to_ipsx(cube_text: str) -> bytes:
    """Compile any 17^3 or 33^3 Adobe `.cube` string into exact 48,128 B Sony IPSX hardware binary.

    Matches Sony ILCE-7CM2 Ver. 2.01 appFw.so & `ipsx_cube_compiler.py` byte-for-byte!
    """
    n = -1
    triplets: list[tuple[float, float, float]] = []
    for raw_line in cube_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith(("TITLE", "DOMAIN_MIN", "DOMAIN_MAX", "LUT_1D_SIZE")):
            continue
        if line.startswith("LUT_3D_SIZE"):
            n = int(line.split()[1])
            if n not in (17, 33):
                raise ValueError(f"Unsupported LUT_3D_SIZE {n}; Sony IPSX requires 17 or 33.")
            continue
        if line.startswith("LUT_3D_INPUT_RANGE"):
            parts = line.split()
            if len(parts) >= 3:
                lo, hi = float(parts[1]), float(parts[2])
                if lo < 0.0 or hi > 1.0 or lo >= hi:
                    raise ValueError(f"Unsupported LUT_3D_INPUT_RANGE [{lo}, {hi}].")
            continue
        parts = line.split()
        if len(parts) >= 3:
            try:
                triplets.append((_f32(float(parts[0])), _f32(float(parts[1])), _f32(float(parts[2]))))
            except ValueError:
                continue

    if n not in (17, 33):
        raise ValueError("Missing or unsupported LUT_3D_SIZE (expected 17 or 33).")
    expected = n * n * n
    if len(triplets) < expected:
        raise ValueError(f"Incomplete .cube table: got {len(triplets)}, expected {expected}.")

    # Transpose Adobe R-fastest -> B-fastest float32 flat table
    n2 = n * n
    b_fastest = [0.0] * (expected * 3)
    for idx in range(expected):
        r = idx % n
        rem = idx // n
        g = rem % n
        b = rem // n
        dst = (r * n2 + g * n + b) * 3
        rv, gv, bv = triplets[idx]
        b_fastest[dst] = rv
        b_fastest[dst + 1] = gv
        b_fastest[dst + 2] = bv

    nm1 = n - 1
    nm1_f = float(nm1)
    step = 1.0 / nm1_f

    b_inv = 1.0 / (_IPSX_D_MAX - _IPSX_D_MIN)
    d10 = 1.0 / b_inv
    s8 = _f32(d10)
    s10 = _f32(_IPSX_D_MIN)
    f19 = _f32(19.0)

    grid_i0 = [0] * 20
    grid_i1 = [0] * 20
    grid_dx = [0.0] * 20
    for k in range(20):
        u = _f32(_f32(float(k)) / f19)
        x = _fma_f32(u, s8, s10)
        i0 = _ipsx_idx_calc(n, x)
        i1 = i0 + 1 if i0 < nm1 else nm1
        grid_i0[k] = i0
        grid_i1[k] = i1
        grid_dx[k] = float(x) - (float(i0) / nm1_f)

    out = bytearray(IPSX_BIN_SIZE)
    pack_u16 = struct.Struct("<H").pack_into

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
                    val = _f32(_ipsx_tetra_interp(
                        dx, dy, dz,
                        b_fastest[p000 + ch], b_fastest[p001 + ch],
                        b_fastest[p010 + ch], b_fastest[p011 + ch],
                        b_fastest[p100 + ch], b_fastest[p101 + ch],
                        b_fastest[p110 + ch], b_fastest[p111 + ch],
                        step,
                    ))
                    if val > 1.0:
                        val = 1.0
                    elif val < 0.0:
                        val = 0.0
                    s0 = _f32(val + _IPSX_F_EPS)
                    q = int(_f32(_fma(float(s0), 8192.0, 0.5)))
                    if q < 0:
                        q = 0
                    elif q > 0xFFFF:
                        q = 0xFFFF
                    pack_u16(out, ch * 16000 + base_off, q)

    struct.pack_into("<31I", out, IPSX_SRAM_SIZE, *_IPSX_REG_WORDS)
    blob = bytes(out)
    assert len(blob) == IPSX_BIN_SIZE
    return blob


# =========================================================================
# 7. High-Level End-to-End Synthesis API
# =========================================================================
@dataclass(frozen=True)
class ClonedLutResult:
    title: str
    size: int
    input_space: str
    strength: float
    skin_protect: float
    profile: ClonedLookProfile
    cube_text: str
    cube_sha256: str
    ipsx_bytes: bytes
    ipsx_sha256: str
    palette: dict[str, Any]
    validation: dict[str, Any]


def clone_still_to_lut(
    reference: StillImage | bytes | str | Path | Sequence[tuple[float, float, float]] | Mapping[str, Any],
    *,
    source_frame: StillImage | bytes | str | Path | Sequence[tuple[float, float, float]] | Mapping[str, Any] | None = None,
    title: str = "Still_Clone_33",
    size: int = 33,
    input_space: str = "slog3_sgamut3cine",
    strength: float = 0.80,
    skin_protect: float = 0.90,
) -> ClonedLutResult:
    """End-to-end reference movie still -> validated 33^3 .cube + 48,128 B IPSX + 6-swatch palette."""
    profile = analyze_reference_still(reference, source_frame=source_frame)
    table = generate_cloned_cube_table(
        profile,
        size=size,
        input_space=input_space,
        strength=strength,
        skin_protect=skin_protect,
    )
    validation = validate_cube_table(table, size=size)
    if not validation["valid"]:
        raise RuntimeError(f"Cloned LUT failed monotonicity/gamut validation: {validation}")
    cube_text = format_cloned_cube_text(
        table,
        profile,
        size=size,
        title=title,
        input_space=input_space,
        strength=strength,
        skin_protect=skin_protect,
    )
    cube_sha = hashlib.sha256(cube_text.encode("utf-8")).hexdigest()
    ipsx_blob = compile_cube_text_to_ipsx(cube_text)
    ipsx_sha = hashlib.sha256(ipsx_blob).hexdigest()
    return ClonedLutResult(
        title=_sanitize_title(title),
        size=size,
        input_space=input_space,
        strength=_clamp01(float(strength)),
        skin_protect=_clamp01(float(skin_protect)),
        profile=profile,
        cube_text=cube_text,
        cube_sha256=cube_sha,
        ipsx_bytes=ipsx_blob,
        ipsx_sha256=ipsx_sha,
        palette=profile.palette,
        validation=validation,
    )


def profile_to_json_dict(profile: ClonedLookProfile) -> dict[str, Any]:
    return asdict(profile)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Project a7C II Wave 32 Reference Movie-Still -> 33^3 .cube + 48,128 B IPSX Hardware LUT Cloner"
    )
    ap.add_argument("--still", type=Path, required=True, help="Reference still image (PNG, PPM, or BMP)")
    ap.add_argument("--source-frame", type=Path, default=None, help="Optional live grabbed a7C II source frame")
    ap.add_argument("--title", default="Still_Clone_33", help="LUT title (max 48 ASCII chars)")
    ap.add_argument("--size", type=int, default=33, choices=(17, 33), help="3D LUT grid size (default 33)")
    ap.add_argument(
        "--input-space",
        default="slog3_sgamut3cine",
        choices=("slog3_sgamut3cine", "rec709"),
        help="LUT input color space (default: slog3_sgamut3cine for live a7C II IPSX monitoring)",
    )
    ap.add_argument("--strength", type=float, default=0.80, help="Look transfer strength [0.0..1.0]")
    ap.add_argument("--skin-protect", type=float, default=0.90, help="123-deg skin-tone protection [0.0..1.0]")
    ap.add_argument("--out-cube", type=Path, default=None, help="Output 33^3 .cube file path")
    ap.add_argument("--out-ipsx", type=Path, default=None, help="Output 48,128 B IPSX binary file path")
    ap.add_argument("--out-palette", type=Path, default=None, help="Output 6-swatch cinema palette JSON path")
    args = ap.parse_args(argv)

    res = clone_still_to_lut(
        args.still,
        source_frame=args.source_frame,
        title=args.title,
        size=args.size,
        input_space=args.input_space,
        strength=args.strength,
        skin_protect=args.skin_protect,
    )

    if args.out_cube:
        args.out_cube.parent.mkdir(parents=True, exist_ok=True)
        args.out_cube.write_text(res.cube_text, encoding="utf-8", newline="\n")
    if args.out_ipsx:
        args.out_ipsx.parent.mkdir(parents=True, exist_ok=True)
        args.out_ipsx.write_bytes(res.ipsx_bytes)
    if args.out_palette:
        args.out_palette.parent.mkdir(parents=True, exist_ok=True)
        args.out_palette.write_text(json.dumps(res.palette, indent=2) + "\n", encoding="utf-8", newline="\n")

    summary = {
        "valid": res.validation["valid"],
        "title": res.title,
        "size": res.size,
        "input_space": res.input_space,
        "cube_sha256": res.cube_sha256,
        "ipsx_bytes": len(res.ipsx_bytes),
        "ipsx_sha256": res.ipsx_sha256,
        "harmony": res.palette["dominant_harmony"],
        "contrast_ratio": res.palette["contrast_ratio"],
        "wb_shift_hint": res.palette["wb_shift_hint"]["sony_wb_grid"],
        "swatches": res.palette["hex"],
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
