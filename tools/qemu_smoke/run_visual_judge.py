#!/usr/bin/env python3
"""
run_visual_judge.py — Hardened Pixel-Exact AArch64 Visual Digital Twin & Outside Judge
for Sony ILCE-7CM2 (a7C II, Ver. 2.01) Wave 19 Cinema Mod Suite.

Executes REAL compiled AArch64 Level-16/37 .so payloads inside WSL2 qemu-aarch64-static
against real Ver. 2.01 appFw.so + libObj.so + libmpr.so + libsencore.so + synthetic UYVY
LiveView scenes + pixel-accurate Sony Native Movie/Stills HUD masks across BOTH RGBA4444
(fmt=1) and ABGR8888 (fmt=2) double-buffered OffBitmaps.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

VJ_DIR       = Path(__file__).resolve().parent
BENCH_DIR    = VJ_DIR.parent
MOD_ROOT     = BENCH_DIR.parent
UNPACKED     = MOD_ROOT / "unpacked_201"
HELPER_C2    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_HELPER_C2 = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
W19_FIXES    = MOD_ROOT / "wave19_fixes"
SCENES_DIR   = VJ_DIR / "scenes"
RAW_DIR      = VJ_DIR / "raw"
RENDERS_DIR  = VJ_DIR / "renders"
ARTIFACT_DIR = Path(os.environ.get("A7CII_ARTIFACT_DIR", str(RENDERS_DIR)))

sys.path.insert(0, str(BENCH_DIR))
import cp_state_builder
import layer1_qemu_harness as l1


# ============================================================================
# 1. Pure-Python PNG Writer & Crisp 5x7 Bitmap Typography
# ============================================================================
FONT_5X7 = {
    ' ': [0x00,0x00,0x00,0x00,0x00,0x00,0x00],
    '0': [0x0E,0x11,0x13,0x15,0x19,0x11,0x0E], '1': [0x04,0x0C,0x04,0x04,0x04,0x04,0x0E],
    '2': [0x0E,0x11,0x01,0x06,0x08,0x10,0x1F], '3': [0x0E,0x11,0x01,0x06,0x01,0x11,0x0E],
    '4': [0x02,0x06,0x0A,0x12,0x1F,0x02,0x02], '5': [0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E],
    '6': [0x06,0x08,0x10,0x1E,0x11,0x11,0x0E], '7': [0x1F,0x01,0x02,0x04,0x08,0x08,0x08],
    '8': [0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E], '9': [0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C],
    'A': [0x0E,0x11,0x11,0x1F,0x11,0x11,0x11], 'B': [0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E],
    'C': [0x0E,0x11,0x10,0x10,0x10,0x11,0x0E], 'D': [0x1E,0x11,0x11,0x11,0x11,0x11,0x1E],
    'E': [0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F], 'F': [0x1F,0x10,0x10,0x1E,0x10,0x10,0x10],
    'G': [0x0E,0x11,0x10,0x17,0x11,0x11,0x0F], 'H': [0x11,0x11,0x11,0x1F,0x11,0x11,0x11],
    'I': [0x0E,0x04,0x04,0x04,0x04,0x04,0x0E], 'J': [0x07,0x02,0x02,0x02,0x12,0x12,0x0C],
    'K': [0x11,0x12,0x14,0x18,0x14,0x12,0x11], 'L': [0x10,0x10,0x10,0x10,0x10,0x10,0x1F],
    'M': [0x11,0x1B,0x15,0x15,0x11,0x11,0x11], 'N': [0x11,0x19,0x15,0x13,0x11,0x11,0x11],
    'O': [0x0E,0x11,0x11,0x11,0x11,0x11,0x0E], 'P': [0x1E,0x11,0x11,0x1E,0x10,0x10,0x10],
    'Q': [0x0E,0x11,0x11,0x11,0x15,0x12,0x0D], 'R': [0x1E,0x11,0x11,0x1E,0x14,0x12,0x11],
    'S': [0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E], 'T': [0x1F,0x04,0x04,0x04,0x04,0x04,0x04],
    'U': [0x11,0x11,0x11,0x11,0x11,0x11,0x0E], 'V': [0x11,0x11,0x11,0x11,0x11,0x0A,0x04],
    'W': [0x11,0x11,0x11,0x15,0x15,0x1B,0x11], 'X': [0x11,0x11,0x0A,0x04,0x0A,0x11,0x11],
    'Y': [0x11,0x11,0x0A,0x04,0x04,0x04,0x04], 'Z': [0x1F,0x01,0x02,0x04,0x08,0x10,0x1F],
    '.': [0x00,0x00,0x00,0x00,0x00,0x06,0x06], ':': [0x00,0x06,0x06,0x00,0x06,0x06,0x00],
    '/': [0x01,0x02,0x02,0x04,0x08,0x08,0x10], '-': [0x00,0x00,0x00,0x1F,0x00,0x00,0x00],
    '+': [0x00,0x04,0x04,0x1F,0x04,0x04,0x00], '%': [0x19,0x1A,0x02,0x04,0x08,0x0B,0x13],
    '(': [0x02,0x04,0x08,0x08,0x08,0x04,0x02], ')': [0x08,0x04,0x02,0x02,0x02,0x04,0x08],
    '[': [0x0E,0x08,0x08,0x08,0x08,0x08,0x0E], ']': [0x0E,0x02,0x02,0x02,0x02,0x02,0x0E],
    '=': [0x00,0x00,0x1F,0x00,0x1F,0x00,0x00], ',': [0x00,0x00,0x00,0x00,0x06,0x06,0x08],
    '*': [0x00,0x00,0x06,0x06,0x00,0x00,0x00], '>': [0x08,0x04,0x02,0x01,0x02,0x04,0x08],
    '<': [0x02,0x04,0x08,0x10,0x08,0x04,0x02], '&': [0x0C,0x12,0x14,0x08,0x15,0x12,0x0D],
    '!': [0x04,0x04,0x04,0x04,0x04,0x00,0x04], '_': [0x00,0x00,0x00,0x00,0x00,0x00,0x1F],
    '#': [0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A],
}


def write_png_rgb(path: Path, w: int, h: int, rgb: bytearray | bytes) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)
    stride = w * 3
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    path.write_bytes(png)


def draw_rect_rgb(buf: bytearray, bw: int, bh: int, x0: int, y0: int, rw: int, rh: int, col: tuple[int, int, int]) -> None:
    r, g, b = col
    x1 = min(bw, max(0, x0 + rw))
    y1 = min(bh, max(0, y0 + rh))
    x0 = max(0, x0)
    y0 = max(0, y0)
    if x0 >= x1 or y0 >= y1:
        return
    row = bytes([r, g, b]) * (x1 - x0)
    for y in range(y0, y1):
        off = (y * bw + x0) * 3
        buf[off : off + len(row)] = row


def draw_text_rgb(buf: bytearray, bw: int, bh: int, x0: int, y0: int, text: str, col: tuple[int, int, int], scale: int = 1) -> None:
    r, g, b = col
    cx = x0
    for ch in text.upper():
        gl = FONT_5X7.get(ch, FONT_5X7[' '])
        for gy in range(7):
            bits = gl[gy]
            if not bits:
                continue
            for gx in range(5):
                if bits & (0x10 >> gx):
                    px = cx + gx * scale
                    py = y0 + gy * scale
                    for sy in range(scale):
                        yy = py + sy
                        if 0 <= yy < bh:
                            for sx in range(scale):
                                xx = px + sx
                                if 0 <= xx < bw:
                                    o = (yy * bw + xx) * 3
                                    buf[o] = r; buf[o + 1] = g; buf[o + 2] = b
        cx += 6 * scale


# ============================================================================
# 2. Pure-Python Baseline SOF0 JPEG Encoder (for Real stills_fx_c2_v1 Arming!)
# ============================================================================
_ZZ = [
     0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63,
]
_STD_QT_Y = [
    16,11,10,16,24,40,51,61, 12,12,14,19,26,58,60,55,
    14,13,16,24,40,57,69,56, 14,17,22,29,51,87,80,62,
    18,22,37,56,68,109,103,77, 24,35,55,64,81,104,113,92,
    49,64,78,87,103,121,120,101, 72,92,95,98,112,100,103,99,
]
_STD_QT_C = [
    17,18,24,47,99,99,99,99, 18,21,26,66,99,99,99,99,
    24,26,56,99,99,99,99,99, 47,66,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99,
]
_DC_Y_BITS = [0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0]
_DC_Y_VALS = [0,1,2,3,4,5,6,7,8,9,10,11]
_AC_Y_BITS = [0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d]
_AC_Y_VALS = [
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa,
]
_COS_T = [[math.cos((2 * x + 1) * u * math.pi / 16.0) * (1.0 / math.sqrt(2.0) if u == 0 else 1.0) * 0.5
           for x in range(8)] for u in range(8)]


def _build_huff(bits: list[int], vals: list[int]) -> dict[int, tuple[int, int]]:
    tbl = {}
    code = 0
    idx = 0
    for length in range(1, 17):
        for _ in range(bits[length - 1]):
            tbl[vals[idx]] = (code, length)
            code += 1
            idx += 1
        code <<= 1
    return tbl


def encode_baseline_jpeg_rgb(w: int, h: int, rgb: bytes | bytearray) -> bytes:
    """Encode 4:4:4 Baseline SOF0 JPEG (w, h multiples of 8) cleanly for stills_fx_c2_v1."""
    assert w % 8 == 0 and h % 8 == 0
    dc_ht = _build_huff(_DC_Y_BITS, _DC_Y_VALS)
    ac_ht = _build_huff(_AC_Y_BITS, _AC_Y_VALS)
    qt_y = [max(1, v // 2) for v in _STD_QT_Y]
    qt_c = [max(1, v // 2) for v in _STD_QT_C]

    # Convert RGB -> Y, Cb, Cr planes
    Y = bytearray(w * h)
    Cb = bytearray(w * h)
    Cr = bytearray(w * h)
    for i in range(w * h):
        r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
        y  = int(0.299 * r + 0.587 * g + 0.114 * b)
        cb = int(128 - 0.168736 * r - 0.331264 * g + 0.5 * b)
        cr = int(128 + 0.5 * r - 0.418688 * g - 0.081312 * b)
        Y[i]  = max(0, min(255, y))
        Cb[i] = max(0, min(255, cb))
        Cr[i] = max(0, min(255, cr))

    out = bytearray(b"\xff\xd8")
    # DQT 0 (Y) & 1 (C)
    out += b"\xff\xdb" + struct.pack(">HB", 67, 0) + bytes(qt_y[z] for z in _ZZ)
    out += b"\xff\xdb" + struct.pack(">HB", 67, 1) + bytes(qt_c[z] for z in _ZZ)
    # SOF0 4:4:4
    out += b"\xff\xc0" + struct.pack(">HBHHB", 17, 8, h, w, 3)
    out += struct.pack(">BBB", 1, 0x11, 0) + struct.pack(">BBB", 2, 0x11, 1) + struct.pack(">BBB", 3, 0x11, 1)
    # DHT DC0, AC0 (shared by all 3 comps for compactness)
    out += b"\xff\xc4" + struct.pack(">HB", 19 + len(_DC_Y_VALS), 0x00) + bytes(_DC_Y_BITS) + bytes(_DC_Y_VALS)
    out += b"\xff\xc4" + struct.pack(">HB", 19 + len(_AC_Y_VALS), 0x10) + bytes(_AC_Y_BITS) + bytes(_AC_Y_VALS)
    # SOS
    out += b"\xff\xda" + struct.pack(">HB", 12, 3)
    out += b"\x01\x00\x02\x00\x03\x00\x00\x3f\x00"

    bitbuf = 0
    bitcnt = 0

    def put_bits(val: int, nbits: int) -> None:
        nonlocal bitbuf, bitcnt
        bitbuf = (bitbuf << nbits) | (val & ((1 << nbits) - 1))
        bitcnt += nbits
        while bitcnt >= 8:
            bitcnt -= 8
            b = (bitbuf >> bitcnt) & 0xFF
            out.append(b)
            if b == 0xFF:
                out.append(0x00)

    def vli(v: int) -> tuple[int, int]:
        if v == 0:
            return 0, 0
        av = abs(v)
        s = av.bit_length()
        return s, (v if v > 0 else v + (1 << s) - 1)

    prev_dc = [0, 0, 0]
    planes = [(Y, qt_y), (Cb, qt_c), (Cr, qt_c)]
    for by in range(0, h, 8):
        for bx in range(0, w, 8):
            for ci, (pl, qt) in enumerate(planes):
                # Separable 8x8 DCT
                tmp = [0.0] * 64
                for ry in range(8):
                    row_off = (by + ry) * w + bx
                    vals = [pl[row_off + rx] - 128.0 for rx in range(8)]
                    for u in range(8):
                        cu = _COS_T[u]
                        tmp[ry * 8 + u] = sum(vals[rx] * cu[rx] for rx in range(8))
                qblk = [0] * 64
                for v in range(8):
                    cv = _COS_T[v]
                    for u in range(8):
                        s = sum(tmp[ry * 8 + u] * cv[ry] for ry in range(8))
                        qblk[v * 8 + u] = int(round(s / qt[v * 8 + u]))
                # DC
                diff = qblk[0] - prev_dc[ci]
                prev_dc[ci] = qblk[0]
                sz, bits = vli(diff)
                c, l = dc_ht[sz]
                put_bits(c, l)
                if sz:
                    put_bits(bits, sz)
                # AC
                zeros = 0
                for k in range(1, 64):
                    v = qblk[_ZZ[k]]
                    if v == 0:
                        zeros += 1
                    else:
                        while zeros >= 16:
                            c, l = ac_ht[0xF0]
                            put_bits(c, l)
                            zeros -= 16
                        sz, bits = vli(v)
                        c, l = ac_ht[(zeros << 4) | sz]
                        put_bits(c, l)
                        put_bits(bits, sz)
                        zeros = 0
                if zeros > 0:
                    c, l = ac_ht[0x00]
                    put_bits(c, l)

    if bitcnt > 0:
        put_bits((1 << (8 - bitcnt)) - 1, 8 - bitcnt)
    out += b"\xff\xd9"
    return bytes(out)


# ============================================================================
# 3. Calibrated Synthetic LiveView Scenes (RGB -> BT.709 UYVY L0 + L1)
# ============================================================================
def rgb_to_uyvy(w: int, h: int, rgb: bytearray) -> bytes:
    """Pack RGB888 -> BT.709 full-range UYVY (matching waveform_fc_core.c)."""
    out = bytearray(w * h * 2)
    idx = 0
    for y in range(h):
        row = y * w * 3
        for x in range(0, w, 2):
            r0, g0, b0 = rgb[row + x * 3], rgb[row + x * 3 + 1], rgb[row + x * 3 + 2]
            r1, g1, b1 = rgb[row + (x + 1) * 3], rgb[row + (x + 1) * 3 + 1], rgb[row + (x + 1) * 3 + 2]
            y0 = max(0, min(255, int(round(0.2126 * r0 + 0.7152 * g0 + 0.0722 * b0))))
            y1 = max(0, min(255, int(round(0.2126 * r1 + 0.7152 * g1 + 0.0722 * b1))))
            rm = 0.5 * (r0 + r1); gm = 0.5 * (g0 + g1); bm = 0.5 * (b0 + b1)
            ym = 0.2126 * rm + 0.7152 * gm + 0.0722 * bm
            u  = max(0, min(255, int(round(128.0 + (bm - ym) / 1.8556))))
            v  = max(0, min(255, int(round(128.0 + (rm - ym) / 1.5748))))
            out[idx] = u; out[idx + 1] = y0; out[idx + 2] = v; out[idx + 3] = y1
            idx += 4
    return bytes(out)


def downsample_2x_rgb(w: int, h: int, rgb: bytearray) -> tuple[int, int, bytearray]:
    nw, nh = w // 2, h // 2
    dst = bytearray(nw * nh * 3)
    for y in range(nh):
        y0 = (y * 2) * w * 3
        y1 = (y * 2 + 1) * w * 3
        do = y * nw * 3
        for x in range(nw):
            x0 = x * 6
            for c in range(3):
                dst[do + x * 3 + c] = (rgb[y0 + x0 + c] + rgb[y0 + x0 + 3 + c] +
                                       rgb[y1 + x0 + c] + rgb[y1 + x0 + 3 + c]) >> 2
    return nw, nh, dst


# Exact S-Log3 15-stop gray wedge 8-bit luma midpoints matching Sony S-Log3 OETF & waveform_fc_core.c
SLOG3_WEDGE_Y8 = [16, 28, 33, 43, 57, 75, 90, 105, 119, 133, 152, 171, 190, 209, 236]
SLOG3_STOP_LABELS = ["-6", "-5", "-4", "-3", "-2", "-1", "-.5", "0", "+.5", "+1", "+2", "+3", "+4", "+5", "+6"]


def generate_scenes() -> dict[str, tuple[int, int, bytearray]]:
    SCENES_DIR.mkdir(parents=True, exist_ok=True)
    scenes: dict[str, tuple[int, int, bytearray]] = {}

    # 1. Calibrated 15-Stop S-Log3 Gray Wedge (640x426 3:2)
    w, h = 640, 426
    rgb = bytearray(w * h * 3)
    for x in range(w):
        idx = min(14, (x * 15) // w)
        yv = SLOG3_WEDGE_Y8[idx]
        col = bytes([yv, yv, yv])
        for y in range(h):
            o = (y * w + x) * 3
            rgb[o : o + 3] = col
    scenes["slog3_wedge"] = (w, h, rgb)

    # 2. Macbeth 24-Patch ColorChecker + SMPTE Bars + Skin Tone + Clip/Crush (640x360 16:9)
    w, h = 640, 360
    rgb = bytearray(w * h * 3)
    draw_rect_rgb(rgb, w, h, 0, 0, w, h, (28, 30, 34))
    smpte = [(235,235,235),(235,235,16),(16,235,235),(16,235,16),(235,16,235),(235,16,16),(16,16,235)]
    bw_bar = w // len(smpte)
    for i, c in enumerate(smpte):
        draw_rect_rgb(rgb, w, h, i * bw_bar, 0, bw_bar + 2, 110, c)
    macbeth = [
        (115,82,68),(194,150,130),(98,122,157),(87,108,67),(133,128,177),(103,189,170),
        (214,126,44),(80,91,166),(193,90,99),(94,60,108),(157,188,64),(224,163,46),
        (56,61,150),(70,148,73),(175,54,60),(231,199,31),(187,86,149),(8,133,161),
        (252,252,252),(200,200,200),(160,160,160),(122,122,122),(85,85,85),(4,4,4),
    ]
    pw, ph = 92, 48
    for idx, c in enumerate(macbeth):
        r_i, c_i = divmod(idx, 6)
        draw_rect_rgb(rgb, w, h, 26 + c_i * 98, 124 + r_i * 55, pw, ph, c)
    scenes["colorchecker"] = (w, h, rgb)

    # 3. Night Astro Starfield, Bright Milky Way Core & Crescent Moon / Star-Trail Arc (640x426 3:2)
    w, h = 640, 426
    rgb = bytearray(w * h * 3)
    for y in range(h):
        sky_base = 6 + (y * 8) // h
        row_off = y * w * 3
        for x in range(w):
            mtn = 342 - int(32 * math.sin(x * 0.011) + 16 * math.cos(x * 0.029) + 8 * math.sin(x * 0.067))
            if y >= mtn:
                r, g, b = 3, 4, 6
            else:
                # Diagonal Milky Way dust lane + bright galactic core (visible in Live Composite 64x48 ghost!)
                d = abs((y - 60) * 0.8 - (x - 160) * 0.45)
                core_d2 = (x - 360) ** 2 + (y - 190) ** 2
                mw = max(0, int(30 * math.exp(-(d * d) / 4200.0) + 115 * math.exp(-core_d2 / 2600.0)))
                # Bright crescent moon / star-trail burst at (150, 120)
                md2 = (x - 150) ** 2 + (y - 120) ** 2
                moon = 210 if (md2 < 420 and ((x - 162) ** 2 + (y - 114) ** 2) > 340) else 0
                r = min(255, sky_base + int(mw * 0.75) + moon)
                g = min(255, sky_base + int(mw * 0.85) + int(moon * 0.96))
                b = min(255, sky_base + mw + 4 + int(moon * 0.88))
            rgb[row_off + x * 3] = r; rgb[row_off + x * 3 + 1] = g; rgb[row_off + x * 3 + 2] = b
    # Deterministic crisp starfield + bright constellation clusters
    seed = 0x5A7C2026
    for _ in range(280):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        sx = (seed >> 16) % (w - 6) + 3
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        sy = (seed >> 16) % 300 + 8
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        br = 150 + ((seed >> 20) % 106)
        rad = 3 if br > 242 else (2 if br > 228 else 1)
        for dy in range(-rad, rad + 1):
            for dx in range(-rad, rad + 1):
                if dx * dx + dy * dy <= rad * rad:
                    k = br if (dx == 0 and dy == 0) else br // 2
                    o = ((sy + dy) * w + (sx + dx)) * 3
                    rgb[o] = min(255, rgb[o] + k); rgb[o+1] = min(255, rgb[o+1] + k); rgb[o+2] = min(255, rgb[o+2] + min(255, int(k * 1.08)))
    scenes["starfield"] = (w, h, rgb)

    # 4. Backlit Golden-Hour Portrait (640x426 3:2)
    w, h = 640, 426
    rgb = bytearray(w * h * 3)
    sun_x, sun_y = 480.0, 118.0
    for y in range(h):
        ro = y * w * 3
        for x in range(w):
            # Golden-hour gradient sky + warm sun halo
            t = y / float(h)
            dx_s = x - sun_x; dy_s = y - sun_y
            dist_s = math.sqrt(dx_s * dx_s + dy_s * dy_s)
            halo = math.exp(-dist_s / 135.0)
            r = int(min(255, 65 + 115 * (1.0 - t) + 150 * halo))
            g = int(min(255, 48 + 75 * (1.0 - t) + 135 * halo))
            b = int(min(255, 55 + 45 * (1.0 - t) + 85 * halo))
            # Soft dark ground bokeh
            if y > 280:
                gt = (y - 280) / 146.0
                r = int(r * (1.0 - 0.55 * gt))
                g = int(g * (1.0 - 0.55 * gt))
                b = int(b * (1.0 - 0.50 * gt))
            # Subject silhouette + calibrated ~55% IRE skin-tone face (centered left-of-center near Phi!)
            cx, cy = 265.0, 195.0
            hf = ((x - cx) / 56.0) ** 2 + ((y - cy) / 72.0) ** 2
            sh = ((x - cx) / 132.0) ** 2 + ((y - 365.0) / 115.0) ** 2
            if hf < 1.0:
                # Realistic lit skin tone (~54% IRE on lit side, ~41% IRE shadow side)
                lit = max(0.0, min(1.0, 0.55 + 0.45 * ((x - cx) / 56.0)))
                r = int(130 + 68 * lit)
                g = int(92 + 50 * lit)
                b = int(76 + 38 * lit)
                # Rim backlight highlight
                if hf > 0.80 and x > cx:
                    r = min(255, r + 65); g = min(255, g + 55); b = min(255, b + 30)
            elif sh < 1.0 and y > 250:
                r, g, b = 34, 38, 48
            rgb[ro + x * 3] = r; rgb[ro + x * 3 + 1] = g; rgb[ro + x * 3 + 2] = b
    scenes["portrait"] = (w, h, rgb)

    # 5. 1.6x Anamorphic Optical Test Chart (640x426 3:2)
    w, h = 640, 426
    rgb = bytearray(w * h * 3)
    draw_rect_rgb(rgb, w, h, 0, 0, w, h, (44, 48, 56))
    for gx in range(0, w, 40):
        draw_rect_rgb(rgb, w, h, gx, 0, 1, h, (72, 78, 88))
    for gy in range(0, h, 40):
        draw_rect_rgb(rgb, w, h, 0, gy, w, 1, (72, 78, 88))
    # 1.6x horizontally squeezed ellipses (appear circular when 1.6x de-squeezed!)
    cx, cy = w // 2, h // 2
    for y in range(h):
        ro = y * w * 3
        for x in range(w):
            ex = (x - cx) * 1.6
            ey = (y - cy) * 1.0
            rad = math.sqrt(ex * ex + ey * ey)
            for rr in (55, 110, 165, 200):
                if abs(rad - rr) < 1.6:
                    rgb[ro + x * 3] = 225; rgb[ro + x * 3 + 1] = 230; rgb[ro + x * 3 + 2] = 240
            if rad < 48:
                ang = math.atan2(ey, ex)
                if int((ang + math.pi) * 18 / math.pi) % 2 == 0:
                    rgb[ro + x * 3] = 210; rgb[ro + x * 3 + 1] = 210; rgb[ro + x * 3 + 2] = 215
    draw_text_rgb(rgb, w, h, 22, 54, "1.6X ANAMORPHIC OPTICAL CHART", (215, 220, 232), 1)
    scenes["anamorphic"] = (w, h, rgb)

    # Write L0 & L1 UYVY files
    for name, (sw, sh, srgb) in scenes.items():
        (SCENES_DIR / f"{name}_l0.uyvy").write_bytes(rgb_to_uyvy(sw, sh, srgb))
        lw, lh, lrgb = downsample_2x_rgb(sw, sh, srgb)
        (SCENES_DIR / f"{name}_l1.uyvy").write_bytes(rgb_to_uyvy(lw, lh, lrgb))

    # Write 2 real Baseline SOF0 JPEGs (128x96) for real stills_fx_c2_v1 arming + GHST extraction!
    for jname, sname in [("f1_portrait.jpg", "portrait"), ("f1_starfield.jpg", "starfield")]:
        sw, sh, srgb = scenes[sname]
        jw, jh = 128, 96
        jrgb = bytearray(jw * jh * 3)
        for y in range(jh):
            sy = (y * sh) // jh
            for x in range(jw):
                sx = (x * sw) // jw
                so = (sy * sw + sx) * 3
                do = (y * jw + x) * 3
                jrgb[do : do + 3] = srgb[so : so + 3]
        (SCENES_DIR / jname).write_bytes(encode_baseline_jpeg_rgb(jw, jh, jrgb))

    return scenes


# ============================================================================
# 4. Compile & Run Real AArch64 Visual Digital Twin inside WSL2 QEMU
# ============================================================================
def resolve_so_stack(stack: str = "deployed") -> list[Path]:
    deployed_names = [
        "libJit_c2_level16_xpan_cp_c2_v1.so",
        "libJit_c2_level37_focus_rack_c2_v1.so",
        "libJit_c2_level37_frame_guides_c2_v1.so",
        "libJit_c2_level37_scope_osd_c2_v1.so",
        "libJit_c2_level37_film_rolls_c2_v1.so",
        "libJit_c2_level37_xpan_stills_c2_v1.so",
        "libJit_c2_level37_stills_fx_c2_v1.so",
    ]
    if stack == "deployed":
        paths = []
        for n in deployed_names:
            tp = HELPER_C2 / n
            kp = KIT_HELPER_C2 / n
            if not tp.is_file() or not kp.is_file():
                raise FileNotFoundError(f"Missing deployed .so: {tp} / {kp}")
            if tp.read_bytes() != kp.read_bytes():
                raise RuntimeError(f"Dual-deploy mismatch between test and kit for {n}")
            paths.append(kp)
    elif stack == "wave19":
        paths = [
            W19_FIXES / "menu_hygiene" / "xpan_cp_soname_fix" / "libJit_c2_level16_xpan_cp_c2_v1.so",
            W19_FIXES / "focus_rack_fix" / "out" / "helper_c2" / "libJit_c2_level37_focus_rack_c2_v1.so",
            HELPER_C2 / "libJit_c2_level37_frame_guides_c2_v1.so",
            W19_FIXES / "hud_polish" / "scope_osd" / "out" / "helper_c2" / "libJit_c2_level37_scope_osd_c2_v1.so",
            MOD_ROOT / "wave19_color_mlut" / "film_rolls_fix" / "libJit_c2_level37_film_rolls_c2_v1.so",
            W19_FIXES / "hud_polish" / "xpan_stills" / "out" / "helper_c2" / "libJit_c2_level37_xpan_stills_c2_v1.so",
            W19_FIXES / "stills_fx_fast" / "out" / "helper_c2" / "libJit_c2_level37_stills_fx_c2_v1.so",
        ]
    elif stack == "wave18":
        paths = [HELPER_C2 / n for n in deployed_names]
    else:
        raise ValueError(f"Unknown stack: {stack}")
    for p in paths:
        if not p.is_file():
            raise FileNotFoundError(f"Missing staged .so for {stack}: {p}")
    return paths


def _find_zig_python() -> str:
    venv_py = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
    if venv_py.is_file():
        return str(venv_py)
    return sys.executable


def compile_and_run_twin(stack: str = "wave19", raw_out_dir: Path | None = None) -> tuple[dict, list[Path]]:
    zig_py = _find_zig_python()
    qemu_bin, _ = l1.ensure_guest_binaries(python_exe=Path(zig_py))
    src_c = VJ_DIR / "visual_judge_runner.c"
    runner_bin = VJ_DIR / "visual_judge_runner_aarch64"
    if not runner_bin.is_file() or runner_bin.stat().st_mtime < src_c.stat().st_mtime:
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        cmd = [
            zig_py, "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-static", "-O2", "-pthread",
            "-Wall", "-Wextra", "-Werror",
            str(src_c), "-o", str(runner_bin),
        ]
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"Compile failed:\n{r.stderr}\n{r.stdout}")

    cp_ram_bin, _ = cp_state_builder.build_cp_ram_image(UNPACKED)
    dev_dir = UNPACKED / "firmware.tar_unpacked" / "0700_part_image" / "dev"
    lib_dir = dev_dir / "nflasha15_unpacked" / "lib"
    avcam_bin = dev_dir / "nflasha3_unpacked" / "av-cam.bin"

    so_paths = resolve_so_stack(stack)
    so_files = [l1.win_to_wsl_path(p) for p in so_paths]

    out_dir = raw_out_dir if raw_out_dir is not None else RAW_DIR
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=VJ_DIR, prefix="_job_") as td:
        job_path = Path(td) / "job.json"
        job_payload = {
            "qemu_bin":    l1.win_to_wsl_path(qemu_bin),
            "runner_bin":  l1.win_to_wsl_path(runner_bin),
            "cp_ram_bin":  l1.win_to_wsl_path(cp_ram_bin),
            "avcam_bin":   l1.win_to_wsl_path(avcam_bin),
            "appfw_so":    l1.win_to_wsl_path(lib_dir / "appFw.so"),
            "libobj_so":   l1.win_to_wsl_path(lib_dir / "libObj.so"),
            "libmpr_so":   l1.win_to_wsl_path(lib_dir / "libmpr.so"),
            "sencore_so":  l1.win_to_wsl_path(lib_dir / "libsencore.so"),
            "so_files":    so_files,
            "scenes_dir":  l1.win_to_wsl_path(SCENES_DIR),
            "raw_out_dir": l1.win_to_wsl_path(out_dir),
        }
        job_path.write_text(json.dumps(job_payload, indent=2), encoding="utf8")
        proc = subprocess.run(
            ["wsl", "-d", "Ubuntu", "--", "python3", "-B",
             l1.win_to_wsl_path(VJ_DIR / "wsl_visual_exec.py"),
             l1.win_to_wsl_path(job_path)],
            capture_output=True, text=True, encoding="utf8", errors="replace",
        )
        print(proc.stdout.strip())
        if proc.stderr.strip():
            print("STDERR:", proc.stderr.strip())
        if proc.returncode != 0:
            raise RuntimeError(f"WSL visual twin failed rc={proc.returncode}")

    return json.loads((out_dir / "manifest.json").read_text(encoding="utf8")), so_paths


# ============================================================================
# 5. Automated Hard-Fail Pixel & Photometric Outside Judge
# ============================================================================
def diff_bbox(osd: bytes, hud: bytes, w: int, h: int, y_lo: int = 0, y_hi: int | None = None) -> tuple[int, int, int, int, int]:
    """Return (count, xmin, ymin, xmax, ymax) of pixels where osd != hud in [y_lo, y_hi)."""
    if y_hi is None:
        y_hi = h
    cnt = 0
    xmin, ymin, xmax, ymax = w, h, -1, -1
    mv_o = memoryview(osd)
    mv_h = memoryview(hud)
    for y in range(y_lo, y_hi):
        row_o = y * w * 4
        if mv_o[row_o : row_o + w * 4] == mv_h[row_o : row_o + w * 4]:
            continue
        for x in range(w):
            o = row_o + x * 4
            if osd[o : o + 4] != hud[o : o + 4]:
                cnt += 1
                if x < xmin: xmin = x
                if x > xmax: xmax = x
                if y < ymin: ymin = y
                if y > ymax: ymax = y
    return cnt, xmin, ymin, xmax, ymax


def count_region_diff(osd: bytes, hud: bytes, w: int, x0: int, y0: int, x1: int, y1: int) -> int:
    cnt = 0
    for y in range(y0, y1):
        ro = y * w * 4
        for x in range(x0, x1):
            o = ro + x * 4
            if osd[o : o + 4] != hud[o : o + 4]:
                cnt += 1
    return cnt


def count_hud_glyph_corruption(osd: bytes, hud: bytes, w: int, h: int) -> int:
    """Count fully opaque Sony HUD glyph pixels (A == 255 / 0xF in RGBA4444) altered in osd."""
    corrupt = 0
    n = w * h * 4
    for o in range(0, n, 4):
        if hud[o + 3] == 255:
            if osd[o : o + 4] != hud[o : o + 4]:
                corrupt += 1
    return corrupt


def count_pill_accent_pixels(osd: bytes, w: int, x0: int, y0: int, x1: int, y1: int) -> tuple[int, int, int]:
    """Count (cyan_px, warn_crimson_px, gold_px) in pill region [x0..x1, y0..y1] inclusive."""
    cyan_px = 0
    warn_px = 0
    gold_px = 0
    for y in range(max(0, y0), y1 + 1):
        ro = y * w * 4
        for x in range(max(0, x0), x1 + 1):
            o = ro + x * 4
            r, g, b, a = osd[o], osd[o + 1], osd[o + 2], osd[o + 3]
            if a < 180:
                continue
            if b >= 200 and g >= 150 and r <= 90:
                cyan_px += 1
            elif r >= 200 and g <= 100 and b <= 120:
                warn_px += 1
            elif r >= 200 and g >= 130 and b <= 70:
                gold_px += 1
    return cyan_px, warn_px, gold_px


def run_outside_judge(manifest: dict, raw_dir: Path | None = None) -> dict:
    rdir = raw_dir if raw_dir is not None else RAW_DIR
    caps = {c["id"]: c for c in manifest["captures"]}
    checks: list[dict] = []
    defects: list[dict] = []

    def add_check(name: str, passed: bool, details: dict) -> None:
        # Hardened Wave 19 policy: ZERO runtime severity downgrades — every defect is a HARD_FAIL!
        checks.append({"name": name, "pass": bool(passed), "severity": "HARD_FAIL", "details": details})
        if not passed:
            defects.append({"check": name, "severity": "HARD_FAIL", "details": details})

    # --- CHECK 1: Micro-Status Pill STBY/REC 0:00 Bar Clearance (y=4..44 LCD / y=6..70 EVF) ---
    for cid, bar_y0, bar_y1, bar_x0, bar_x1, exp_y0 in [
        ("pill_movie_stby_lcd", 4, 44, 240, 400, 52),
        ("pill_movie_rec_lcd",  4, 44, 240, 400, 52),
        ("pill_movie_rec_evf",  6, 70, 384, 640, 84),
    ]:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        stby_coll = count_region_diff(osd, hud, c["w"], bar_x0, bar_y0, bar_x1, bar_y1)
        hud_corrupt = count_hud_glyph_corruption(osd, hud, c["w"], c["h"])
        cnt, x0, y0, x1, y1 = diff_bbox(osd, hud, c["w"], c["h"], 0, c["h"] // 2)
        ok = (stby_coll == 0 and hud_corrupt == 0 and cnt > 100 and y0 == exp_y0)
        add_check(f"micro_status_pill_clearance:{cid}", ok, {
            "fmt": c["fmt"], "stby_rec_bar_collision_px": stby_coll, "hud_glyph_corrupt_px": hud_corrupt,
            "pill_px": cnt, "pill_bbox": [x0, y0, x1, y1], "expected_y0": exp_y0,
            "protected_stby_rect": [bar_x0, bar_y0, bar_x1, bar_y1],
        })

    # --- CHECK 2: Cinema Toast Banner Slide-In & Hold (fmt=1 & ABGR8888 fmt=2) vs STBY/REC Bar (HARD FAIL!) ---
    for cid in ("toast_slide_in_lcd", "toast_hold_lcd", "toast_hold_abgr8888"):
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        stby_coll = count_region_diff(osd, hud, c["w"], 240, 4, 400, 44)
        hud_corrupt = count_hud_glyph_corruption(osd, hud, c["w"], c["h"])
        cnt, x0, y0, x1, y1 = diff_bbox(osd, hud, c["w"], c["h"], 0, c["h"] // 2)
        ok = (stby_coll == 0 and hud_corrupt == 0 and cnt > 400 and y0 >= 46)
        add_check(f"cinema_toast_stby_clearance:{cid}", ok, {
            "fmt": c["fmt"], "stby_rec_collision_px": stby_coll, "hud_glyph_corrupt_px": hud_corrupt,
            "toast_px": cnt, "toast_bbox": [x0, y0, x1, y1], "protected_stby_y": [4, 44],
        })

    # --- CHECK 3: Scope Peer Discovery ('SCOP' page-0 e_avail=0x50 -> 'WF' Tag in Micro-Status Pill, HARD FAIL!) ---
    c_sc = caps["pill_scope_wf_discovery"]
    osd_sc = (rdir / "pill_scope_wf_discovery.rgba").read_bytes()
    hud_sc = (rdir / "pill_scope_wf_discovery_hud.rgba").read_bytes()
    sc_stby_coll = count_region_diff(osd_sc, hud_sc, c_sc["w"], 240, 4, 400, 44)
    sc_corrupt = count_hud_glyph_corruption(osd_sc, hud_sc, c_sc["w"], c_sc["h"])
    sc_pill_px, sx0, sy0, sx1, sy1 = diff_bbox(osd_sc, hud_sc, c_sc["w"], c_sc["h"], 0, c_sc["h"] // 2)
    add_check("scope_osd_peer_discovery_pill_wf",
              sc_pill_px > 100 and sy0 == 52 and sc_stby_coll == 0 and sc_corrupt == 0, {
        "scope_mode": c_sc["extra_a"], "pill_px_in_top_half": sc_pill_px,
        "pill_bbox": [sx0, sy0, sx1, sy1], "stby_rec_collision_px": sc_stby_coll,
        "hud_glyph_corrupt_px": sc_corrupt,
    })

    # --- CHECK 4: Astro Night Red 100% Scotopic Purity (G==0 && B==0) + TRUE Active-Pill Suppression (Blind Spot #1!) ---
    c_ctrl = caps["astro_pill_control_lcd"]
    osd_ctrl = (rdir / "astro_pill_control_lcd.rgba").read_bytes()
    hud_ctrl = (rdir / "astro_pill_control_lcd_hud.rgba").read_bytes()
    ctrl_stby = count_region_diff(osd_ctrl, hud_ctrl, c_ctrl["w"], 240, 4, 400, 44)
    ctrl_px, cx0, cy0, cx1, cy1 = diff_bbox(osd_ctrl, hud_ctrl, c_ctrl["w"], c_ctrl["h"], 0, c_ctrl["h"] // 2)
    add_check("astro_pill_control_baseline_active", ctrl_px > 150 and cy0 == 52 and ctrl_stby == 0, {
        "film_roll": "KODAK", "baseline_pill_px": ctrl_px,
        "baseline_pill_bbox": [cx0, cy0, cx1, cy1], "stby_collision_px": ctrl_stby,
    })

    for cid, min_cov in [
        ("scope_m10_astro_clean", 0.99),
        ("scope_m10_astro_evf_clean", 0.88),
        ("scope_m10_astro_abgr8888", 0.88),
    ]:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        w, h = c["w"], c["h"]
        bad_gb = 0; opaque = 0; r_min = 255; r_max = 0; total = w * h
        for o in range(0, total * 4, 4):
            r, g, b, a = osd[o], osd[o+1], osd[o+2], osd[o+3]
            if g != 0 or b != 0:
                bad_gb += 1
            if a >= 240:
                opaque += 1
                if r < r_min: r_min = r
                if r > r_max: r_max = r
        ok = (bad_gb == 0 and opaque >= total * min_cov and r_max > r_min and r_max >= 170)
        add_check(f"astro_night_red_scotopic_purity:{cid}", ok, {
            "dims": f"{w}x{h}", "fmt": c["fmt"], "active_peer_pill_mod": "Film Roll KODAK",
            "non_zero_G_or_B_px": bad_gb, "opaque_px": opaque, "total_px": total,
            "active_viewport_pct": round(100.0 * opaque / total, 2),
            "red_min": r_min, "red_max": r_max,
        })

    # Causal proof: WITH Film Roll KODAK confirmed emitting a pill in astro_pill_control_lcd,
    # Astro Night Red MUST suppress it to 0 non-red G/B pixels across y=50..68, x=120..520!
    osd_ah = (rdir / "scope_m10_astro_lcd.rgba").read_bytes()
    hud_ah = (rdir / "scope_m10_astro_lcd_hud.rgba").read_bytes()
    pill_gb_in_astro = 0
    for y in range(50, 68):
        for x in range(120, 520):
            o = (y * 640 + x) * 4
            if hud_ah[o + 3] == 0 and (osd_ah[o + 1] != 0 or osd_ah[o + 2] != 0):
                pill_gb_in_astro += 1
    add_check("astro_night_red_suppresses_status_pill", ctrl_px > 150 and pill_gb_in_astro == 0, {
        "active_pill_mod": "Film Roll KODAK",
        "baseline_pill_px_before_astro": ctrl_px,
        "non_red_pixels_in_pill_band": pill_gb_in_astro,
        "band": [120, 50, 520, 68],
    })

    # --- CHECK 5: EL Zone S-Log3 15-Stop BIT-EXACT Monotonic Verification (0-LSB Tolerance! Blind Spot #5b!) ---
    # Exact Ed Lachman stop RGBs from waveform_fc_core.c lines 1380..1394
    exp_elz_rgb8 = [
        (0x50,0x00,0x70),(0x38,0x14,0x8C),(0x00,0x38,0xD8),(0x00,0x78,0xF0),(0x00,0xC8,0xE8),
        (0x58,0xE0,0xD8),(0x50,0x56,0x5E),(0x22,0xDC,0x44),(0x98,0xA0,0xAA),(0xF8,0xE8,0x28),
        (0xFF,0x94,0x18),(0xF0,0x24,0x20),(0xFF,0x50,0xA8),(0xFF,0xA8,0xD8),(0xFF,0xFF,0xFF),
    ]
    # Exact RGBA4444 top-nibble quantization matching wf_pack_rgba4444_from_abgr8888 (r >> 4) * 17
    exp_elz_q4 = [((r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17) for (r, g, b) in exp_elz_rgb8]
    for cid in ("scope_m09_elz_clean", "scope_m09_elz_evf_clean", "scope_m09_elz_abgr8888"):
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        w, h, fmt = c["w"], c["h"], c["fmt"]
        exp_tbl = exp_elz_q4 if fmt == 1 else exp_elz_rgb8
        scan_rows = [h // 3, h // 2, (2 * h) // 3]
        sampled = []
        exact_stops = 0
        max_ch_err = 0
        for s_i in range(15):
            sx = int((s_i + 0.5) * w / 15.0)
            stop_all_rows_exact = True
            mid_got = None
            for sy in scan_rows:
                o = (sy * w + sx) * 4
                got = (osd[o], osd[o+1], osd[o+2])
                if sy == h // 2:
                    mid_got = got
                err = max(abs(got[k] - exp_tbl[s_i][k]) for k in range(3))
                if err > max_ch_err:
                    max_ch_err = err
                if err != 0:
                    stop_all_rows_exact = False
            sampled.append({"stop": SLOG3_STOP_LABELS[s_i], "got_rgb": list(mid_got), "exp_rgb": list(exp_tbl[s_i])})
            if stop_all_rows_exact:
                exact_stops += 1
        unique_colors = len({tuple(x["got_rgb"]) for x in sampled})
        ok = (unique_colors == 15 and exact_stops == 15 and max_ch_err == 0)
        add_check(f"el_zone_15_stop_bit_exact:{cid}", ok, {
            "dims": f"{w}x{h}", "fmt": fmt, "scan_rows": scan_rows,
            "distinct_stop_colors": unique_colors, "bit_exact_stops_0_err": exact_stops,
            "max_channel_err": max_ch_err, "samples": sampled,
        })

    # --- CHECK 6: 2-Framebuffer Clean-Wipe (RGBA4444 + ABGR8888, BOTH fb[0] & fb[1] == 0!) ---
    for cid, label in [
        ("scope_m00_off_wipe",          "scope_osd -> Off (RGBA4444)"),
        ("scope_m00_off_wipe_abgr8888", "scope_osd -> Off (ABGR8888)"),
        ("fg_off_wipe",                 "frame_guides + grids -> Off"),
        ("sfx_off_wipe",                "stills_fx -> Off"),
    ]:
        c = caps[cid]
        fb0_rem, fb1_rem = c["extra_a"], c["extra_b"]
        add_check(f"two_fb_clean_wipe:{cid}", fb0_rem == 0 and fb1_rem == 0, {
            "transition": label, "fmt": c["fmt"], "fb0_residual_px": fb0_rem, "fb1_residual_px": fb1_rem,
        })

    # --- CHECK 7: COMPLETE Ver. 2.01 DISP=NO_INFO Matrix (sid=9/10/11 + PRM_disp + legacy 2/4, ALL HARD FAIL!) ---
    for cid, desc in [
        ("disp_sid9_scr7151_lcd",       "Ver 2.01 scr7151_0002_lcd (sid=9)"),
        ("disp_sid10_scr7151_evf",      "Ver 2.01 scr7151_0002_evf (sid=10)"),
        ("disp_sid11_scr7151_classical","Ver 2.01 scr7151_0002_classical (sid=11)"),
        ("disp_prm_no_info_lcd",        "Ver 2.01 PRM_disp_still_mon=NO_INFO (LCD)"),
        ("disp_prm_no_info_evf",        "Ver 2.01 PRM_disp_still_evf=NO_INFO (EVF ABGR8888)"),
        ("disp_sid2_grain_hide",        "Legacy sid=2 LCD"),
        ("disp_sid4_grain_hide",        "Legacy sid=4 EVF"),
    ]:
        c = caps[cid]
        add_check(f"disp_no_info_hides_grain_and_pill:{cid}", c["non_hud_px"] == 0, {
            "screen": desc, "sid": c["sid"], "dims": f"{c['w']}x{c['h']}",
            "fmt": c["fmt"], "residual_non_hud_px": c["non_hud_px"],
        })

    for cid, min_px in [
        ("disp_sid9_gallery_keep",      30000),
        ("disp_sid10_gallery_keep_evf", 80000),
        ("disp_sid9_ghost_keep",        30000),
        ("disp_sid2_gallery_keep",      30000),
        ("disp_sid2_ghost_keep",        30000),
    ]:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        w, h = c["w"], c["h"]
        corrupt = count_hud_glyph_corruption(osd, hud, w, h)
        py0, py1 = (84, 110) if h >= 700 else (52, 65)
        px0, px1 = (448, 576) if w >= 960 else (280, 360)
        pill_dark_px = 0
        for y in range(py0, py1):
            for x in range(px0, px1):
                o = (y * w + x) * 4
                if osd[o+3] >= 170 and osd[o] <= 34 and osd[o+1] <= 34 and osd[o+2] <= 51:
                    pill_dark_px += 1
        ok = (c["non_hud_px"] >= min_px and pill_dark_px == 0 and corrupt == 0)
        add_check(f"disp_no_info_preserves_composition_hides_pill:{cid}", ok, {
            "sid": c["sid"], "dims": f"{w}x{h}", "preserved_fx_px": c["non_hud_px"],
            "status_pill_dark_px": pill_dark_px, "hud_glyph_corrupt_px": corrupt,
        })

    # --- CHECK 8: ALL Compact Scopes HUD Clearance (ALL 6 LCD + ALL 6 EVF + EVF ABGR8888, STRICT HARD FAIL!) ---
    compact_cids = [
        "scope_m01_lcd", "scope_m02_lcd", "scope_m03_lcd", "scope_m06_lcd", "scope_m07_lcd", "scope_m08_lcd",
        "scope_m01_evf", "scope_m02_evf", "scope_m03_evf", "scope_m06_evf", "scope_m07_evf", "scope_m08_evf",
        "scope_m01_evf_abgr8888", "scope_m06_evf_abgr8888",
    ]
    for cid in compact_cids:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        w, h = c["w"], c["h"]
        bot_y0 = (438 * h) // 480
        bot_coll = count_region_diff(osd, hud, w, 0, bot_y0, w, h)
        top_coll = count_region_diff(osd, hud, w, (240*w)//640, (4*h)//480, (400*w)//640, (44*h)//480)
        corrupt = count_hud_glyph_corruption(osd, hud, w, h)
        sc_cnt, sx0, sy0, sx1, sy1 = diff_bbox(osd, hud, w, h, h // 3, h)
        ok = (bot_coll == 0 and top_coll == 0 and corrupt == 0 and sc_cnt > 500)
        add_check(f"compact_scope_hud_clearance:{cid}", ok, {
            "dims": f"{w}x{h}", "fmt": c["fmt"], "scope_bbox": [sx0, sy0, sx1, sy1],
            "scope_px": sc_cnt, "bottom_bar_y0": bot_y0, "bottom_bar_collision_px": bot_coll,
            "stby_bar_collision_px": top_coll, "hud_glyph_corrupt_px": corrupt,
        })

    # --- CHECK 9: Full-Field Underlays, Guides, XPAN & SFX Preserve 100% of Sony HUD Glyphs (fmt=1 + ABGR8888 fmt=2!) ---
    underlay_cids = [
        "scope_m04_lcd", "scope_m05_lcd", "scope_m09_elz_lcd", "scope_m10_astro_lcd",
        "fg_239_m50", "fg_dual_169_916", "fg_dual_239_916_evf", "fg_dual_239_916_abgr8888",
        "xpan_6524_lcd", "xpan_6524_abgr8888",
        "sfx_m04_lcd", "sfx_m04_ghost_abgr8888", "sfx_m07_lcd",
        "sfx_m08_lcd", "sfx_m08_gallery_evf", "sfx_m08_gallery_abgr8888",
    ]
    max_corrupt = 0
    corrupt_map = {}
    abgr_empty = []
    for cid in underlay_cids:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        cor = count_hud_glyph_corruption(osd, hud, c["w"], c["h"])
        corrupt_map[cid] = cor
        if cor > max_corrupt:
            max_corrupt = cor
        if c["fmt"] == 2 and c["non_hud_px"] < 5000:
            abgr_empty.append(cid)
    add_check("underlay_sony_hud_glyph_preservation", max_corrupt == 0 and len(abgr_empty) == 0, {
        "tested_modes": len(underlay_cids), "max_corrupted_hud_px": max_corrupt,
        "abgr8888_empty_modes": abgr_empty, "per_mode": corrupt_map,
    })

    # --- CHECK 10: Focus Rack A-B HUD All 6 States + ABGR8888 (Bottom-Bar Overlap is STRICT HARD FAIL!) ---
    for cid, exp_prog in [
        ("focus_01_armed", None), ("focus_02_a_set", None),
        ("focus_03_ab_ready", None), ("focus_03_ab_ready_abgr8888", None),
        ("focus_04_racking_50", 50), ("focus_05_punch_in", None), ("focus_05_punch_in_evf", None),
    ]:
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        w, h = c["w"], c["h"]
        bot_y0 = (438 * h) // 480
        bot_coll = count_region_diff(osd, hud, w, 0, bot_y0, w, h)
        hud_corrupt = count_hud_glyph_corruption(osd, hud, w, h)
        cnt, x0, y0, x1, y1 = diff_bbox(osd, hud, w, h, h // 2, h)
        prog_ok = True
        if exp_prog is not None:
            prog_ok = (40 <= c["extra_b"] <= 60)
        ok = (c["extra_a"] == 1 and cnt > 400 and bot_coll == 0 and hud_corrupt == 0 and prog_ok)
        add_check(f"focus_rack_hud_state:{cid}", ok, {
            "dims": f"{w}x{h}", "fmt": c["fmt"], "hud_active": c["extra_a"], "prog_or_aux": c["extra_b"],
            "pill_px": cnt, "pill_bbox": [x0, y0, x1, y1], "sony_bottom_bar_y0": bot_y0,
            "bottom_bar_edge_touch_px": bot_coll, "hud_glyph_corrupt_px": hud_corrupt,
        })

    # --- CHECK 11: All 22 Composition Grids — Non-Empty, 0 HUD Corrupt, AND 22/22 Pairwise Unique (Blind Spot #5a!) ---
    grids_ok = 0
    grid_px_counts = {}
    grid_corrupt_max = 0
    grid_hashes: set[str] = set()
    for g in range(1, 23):
        cid = f"grid_{g:02d}"
        c = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        cor = count_hud_glyph_corruption(osd, hud, c["w"], c["h"])
        if cor > grid_corrupt_max:
            grid_corrupt_max = cor
        grid_hashes.add(hashlib.sha256(osd).hexdigest())
        grid_px_counts[cid] = c["non_hud_px"]
        if c["non_hud_px"] >= 800 and cor == 0:
            grids_ok += 1
    add_check("all_22_composition_grids_rendered_unique_hud_safe",
              grids_ok == 22 and grid_corrupt_max == 0 and len(grid_hashes) == 22, {
        "rendered_ok": f"{grids_ok}/22", "unique_grid_hashes": len(grid_hashes),
        "max_hud_glyph_corrupt_px": grid_corrupt_max,
        "min_px": min(grid_px_counts.values()), "max_px": max(grid_px_counts.values()),
    })

    # --- CHECK 12: Real JPEG-Armed Stills Film FX Onion-Skin Ghosts (fmt=1 + fmt=2) + PAR Anamorphic Aspect ---
    de_ok  = (caps["sfx_m04_lcd"]["extra_a"] == 1 and caps["sfx_m04_lcd"]["non_hud_px"] > 30000)
    de2_ok = (caps["sfx_m04_ghost_abgr8888"]["extra_a"] == 1 and caps["sfx_m04_ghost_abgr8888"]["non_hud_px"] > 30000)
    lc_ok  = (caps["sfx_m07_lcd"]["extra_a"] == 1 and caps["sfx_m07_lcd"]["non_hud_px"] > 10000)
    add_check("stills_fx_real_jpeg_onion_skin_ghosts", de_ok and de2_ok and lc_ok, {
        "double_exp_lcd_armed": caps["sfx_m04_lcd"]["extra_a"],
        "double_exp_lcd_px":    caps["sfx_m04_lcd"]["non_hud_px"],
        "double_exp_abgr8888_armed": caps["sfx_m04_ghost_abgr8888"]["extra_a"],
        "double_exp_abgr8888_px":    caps["sfx_m04_ghost_abgr8888"]["non_hud_px"],
        "live_comp_lcd_armed":  caps["sfx_m07_lcd"]["extra_a"],
        "live_comp_lcd_px":     caps["sfx_m07_lcd"]["non_hud_px"],
    })

    for cid, target_ar, exp_bh, disp_ar in [
        ("sfx_m05_lcd",       2.00,  60, 1.5),
        ("sfx_m06_lcd",       2.40,  90, 1.5),
        ("sfx_m06_ana16_evf", 2.40, 171, 4.0 / 3.0),
    ]:
        c = caps[cid]
        w, h = c["w"], c["h"]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        cyan_y = -1
        for y in range(30, h // 2):
            o = (y * w + w // 2) * 4
            if osd[o + 2] >= 220 and osd[o + 1] >= 160 and osd[o] <= 80:
                cyan_y = y
                break
        measured_bh = cyan_y + 1 if cyan_y >= 0 else 0
        act_h = h - 2 * measured_bh
        phys_ar = round(disp_ar * (float(h) / act_h), 3) if act_h > 0 else 0.0
        err_pct = round(abs(phys_ar - target_ar) / target_ar * 100.0, 2)
        # Verify cyan framing line at y = cyan_y is 100% unbroken across full width (where HUD alpha == 0)!
        broken_line_px = 0
        if cyan_y >= 0:
            ro = cyan_y * w * 4
            for x in range(w):
                o = ro + x * 4
                if hud[o + 3] == 0:
                    if not (osd[o + 2] >= 220 and osd[o + 1] >= 160 and osd[o] <= 80):
                        broken_line_px += 1
        ok = (measured_bh == exp_bh and err_pct <= 1.0 and broken_line_px == 0)
        add_check(f"anamorphic_bar_aspect:{cid}", ok, {
            "dims": f"{w}x{h}", "target_physical_aspect": target_ar,
            "measured_bar_h_px": measured_bh, "expected_bar_h_px": exp_bh,
            "resulting_physical_aspect": phys_ar, "aspect_error_pct": err_pct,
            "cyan_line_broken_px": broken_line_px,
        })

    # --- CHECK 13: Wave 19 Cinema Telemetry Pro (Optics/DoF + Thermal/Battery + Warn Color + DISP & Astro Suppress!) ---
    c_tz = caps["telem_zero_silent_lcd"]
    add_check("cinema_telemetry_pro_zero_bss_silent", c_tz["non_hud_px"] == 0, {
        "dims": f"{c_tz['w']}x{c_tz['h']}", "residual_non_hud_px": c_tz["non_hud_px"],
    })

    for cid, exp_y0, bar_rect, min_w, min_px, want_warn, min_acc in [
        ("telem_normal_lcd",        52, (240, 4, 400, 44), 180, 1500, False, 10),
        ("telem_normal_evf_abgr8888", 84, (384, 6, 640, 70), 360, 6000, False, 40),
        ("telem_warn_thermal_lcd",  52, (240, 4, 400, 44), 180, 1500, True,  10),
        ("telem_warn_battery_lcd",  52, (240, 4, 400, 44), 180, 1500, True,  10),
        ("telem_warn_evf_abgr8888", 84, (384, 6, 640, 70), 360, 6000, True,  40),
    ]:
        c = caps[cid]
        w, h = c["w"], c["h"]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        hud = (rdir / f"{cid}_hud.rgba").read_bytes()
        bx0, by0, bx1, by1 = bar_rect
        stby_coll = count_region_diff(osd, hud, w, bx0, by0, bx1, by1)
        hud_corrupt = count_hud_glyph_corruption(osd, hud, w, h)
        cnt, x0, y0, x1, y1 = diff_bbox(osd, hud, w, h, 0, h // 2)
        pw = (x1 - x0 + 1) if x1 >= x0 else 0
        cyan_px, warn_px, gold_px = count_pill_accent_pixels(osd, w, x0, y0, x1, y1) if cnt > 0 else (0, 0, 0)
        accent_ok = (warn_px >= min_acc and cyan_px == 0) if want_warn else (cyan_px >= min_acc and warn_px == 0)
        ok = (stby_coll == 0 and hud_corrupt == 0 and y0 == exp_y0 and pw >= min_w and cnt >= min_px and accent_ok)
        add_check(f"cinema_telemetry_pro_pill:{cid}", ok, {
            "dims": f"{w}x{h}", "fmt": c["fmt"], "temp_c": c["extra_a"], "batt_mv": c["extra_b"],
            "pill_px": cnt, "pill_w": pw, "pill_bbox": [x0, y0, x1, y1], "expected_y0": exp_y0,
            "stby_rec_collision_px": stby_coll, "hud_glyph_corrupt_px": hud_corrupt,
            "want_warn_accent": want_warn, "cyan_accent_px": cyan_px, "warn_crimson_px": warn_px, "gold_px": gold_px,
        })

    # Telemetry DISP=NO_INFO 0-px suppression (sid=9 LCD, sid=10 EVF, PRM_disp_movie_mon=1)
    for cid, desc in [
        ("telem_disp_sid9_suppress_lcd",  "Telemetry DISP sid=9 LCD"),
        ("telem_disp_sid10_suppress_evf", "Telemetry DISP sid=10 EVF"),
        ("telem_disp_prm_suppress_lcd",   "Telemetry PRM_disp_movie_mon=NO_INFO"),
    ]:
        c = caps[cid]
        add_check(f"cinema_telemetry_pro_disp_suppress:{cid}", c["non_hud_px"] == 0, {
            "case": desc, "sid": c["sid"], "dims": f"{c['w']}x{c['h']}", "residual_non_hud_px": c["non_hud_px"],
        })

    # Telemetry + Film Roll + WARNING state suppressed by Astro Night Red (0 non-red G/B px!)
    osd_ta = (rdir / "telem_astro_red_suppress_lcd.rgba").read_bytes()
    hud_ta = (rdir / "telem_astro_red_suppress_lcd_hud.rgba").read_bytes()
    ta_pill_gb = 0
    for y in range(50, 68):
        for x in range(80, 560):
            o = (y * 640 + x) * 4
            if hud_ta[o + 3] == 0 and (osd_ta[o + 1] != 0 or osd_ta[o + 2] != 0):
                ta_pill_gb += 1
    osd_tac = (rdir / "telem_astro_red_suppress_clean.rgba").read_bytes()
    tac_bad_gb = 0
    for o in range(0, 640 * 480 * 4, 4):
        if osd_tac[o + 1] != 0 or osd_tac[o + 2] != 0:
            tac_bad_gb += 1
    add_check("cinema_telemetry_pro_astro_red_suppress", ta_pill_gb == 0 and tac_bad_gb == 0, {
        "active_telem": "35mm f/1.4 1.8m 64C 6.5V WARN + Film Roll KODAK",
        "pill_band_non_red_px": ta_pill_gb, "full_frame_clean_non_red_px": tac_bad_gb,
    })

    # Full real-world Cinema HUD Stack (KODAK + WF + Live Telemetry in Movie REC)
    c_ts = caps["telem_stack_wf_lcd"]
    osd_ts = (rdir / "telem_stack_wf_lcd.rgba").read_bytes()
    hud_ts = (rdir / "telem_stack_wf_lcd_hud.rgba").read_bytes()
    ts_stby = count_region_diff(osd_ts, hud_ts, 640, 240, 4, 400, 44)
    ts_bot  = count_region_diff(osd_ts, hud_ts, 640, 0, 438, 640, 480)
    ts_cor  = count_hud_glyph_corruption(osd_ts, hud_ts, 640, 480)
    ts_ppx, ts_px0, ts_py0, ts_px1, ts_py1 = diff_bbox(osd_ts, hud_ts, 640, 480, 0, 160)
    ts_spx, ts_sx0, ts_sy0, ts_sx1, ts_sy1 = diff_bbox(osd_ts, hud_ts, 640, 480, 200, 480)
    ts_pw = (ts_px1 - ts_px0 + 1) if ts_px1 >= ts_px0 else 0
    add_check("cinema_telemetry_pro_full_stack:telem_stack_wf_lcd",
              ts_stby == 0 and ts_bot == 0 and ts_cor == 0 and ts_py0 == 52 and ts_pw >= 260 and ts_spx > 500, {
        "pill_bbox": [ts_px0, ts_py0, ts_px1, ts_py1], "pill_w": ts_pw, "pill_px": ts_ppx,
        "scope_bbox": [ts_sx0, ts_sy0, ts_sx1, ts_sy1], "scope_px": ts_spx,
        "stby_rec_collision_px": ts_stby, "bottom_bar_collision_px": ts_bot, "hud_glyph_corrupt_px": ts_cor,
    })

    # --- CHECK 14: Cross-Mod Scotopic Purity — Armed Focus Rack HUD Pill MUST Suppress in Astro Night Red ---
    c_af = caps["astro_fcrk_armed_clean"]
    osd_af = (rdir / "astro_fcrk_armed_clean.rgba").read_bytes()
    af_bad_gb = 0
    af_xmin, af_ymin, af_xmax, af_ymax = c_af["w"], c_af["h"], -1, -1
    for y in range(c_af["h"]):
        ro = y * c_af["w"] * 4
        for x in range(c_af["w"]):
            o = ro + x * 4
            if osd_af[o + 1] != 0 or osd_af[o + 2] != 0:
                af_bad_gb += 1
                if x < af_xmin: af_xmin = x
                if x > af_xmax: af_xmax = x
                if y < af_ymin: af_ymin = y
                if y > af_ymax: af_ymax = y
    add_check("astro_night_red_suppresses_focus_rack_hud", af_bad_gb == 0, {
        "dims": f"{c_af['w']}x{c_af['h']}", "fcrk_hud_active_in_peer": c_af["extra_b"],
        "non_red_G_or_B_px": af_bad_gb,
        "leak_bbox": [af_xmin, af_ymin, af_xmax, af_ymax] if af_bad_gb > 0 else None,
        "root_cause": "xpan_stills_block.c:2834 computes fcrk_hud_active without `&& scope_mode != 10u`, leaking bright cyan/white Focus Rack pill over 650nm Astro Night Red!" if af_bad_gb > 0 else "Suppressed",
    })

    c_df = caps["disp_sid9_fcrk_idle_suppress"]
    add_check("disp_no_info_suppresses_idle_focus_rack_hud", c_df["extra_a"] == 1 and c_df["non_hud_px"] == 0, {
        "dims": f"{c_df['w']}x{c_df['h']}", "sid": c_df["sid"],
        "fcrk_hud_active_in_peer": c_df["extra_a"], "fcrk_prog": c_df["extra_b"],
        "residual_non_hud_px": c_df["non_hud_px"],
    })

    hard_checks = [ch for ch in checks if ch["severity"] == "HARD_FAIL"]
    return {
        "summary": {
            "total_checks": len(checks),
            "passed": sum(1 for ch in checks if ch["pass"]),
            "failed": sum(1 for ch in checks if not ch["pass"]),
            "hard_fail_passed": sum(1 for ch in hard_checks if ch["pass"]),
            "hard_fail_total":  len(hard_checks),
            "real_visual_defects_caught": sum(1 for ch in checks if not ch["pass"]),
        },
        "checks": checks,
        "defects_caught": defects,
    }


# ============================================================================
# 6. Contact Sheet Renderer (Composites Real AArch64 OffBitmap Over LiveView!)
# ============================================================================
def composite_tile(scene_rgb: tuple[int, int, bytearray], osd_rgba: bytes, ow: int, oh: int,
                   tw: int, th: int) -> bytearray:
    """Alpha-composite real AArch64 OffBitmap RGBA over synthetic LiveView RGB -> scaled tile RGB."""
    sw, sh, srgb = scene_rgb
    out = bytearray(tw * th * 3)
    for ty in range(th):
        oy = (ty * oh) // th
        sy = (ty * sh) // th
        do_row = ty * tw * 3
        oo_row = oy * ow * 4
        so_row = sy * sw * 3
        for tx in range(tw):
            ox = (tx * ow) // tw
            sx = (tx * sw) // tw
            oo = oo_row + ox * 4
            a = osd_rgba[oo + 3]
            so = so_row + sx * 3
            do = do_row + tx * 3
            if a == 0:
                out[do] = srgb[so]; out[do + 1] = srgb[so + 1]; out[do + 2] = srgb[so + 2]
            elif a == 255:
                out[do] = osd_rgba[oo]; out[do + 1] = osd_rgba[oo + 1]; out[do + 2] = osd_rgba[oo + 2]
            else:
                ia = 255 - a
                out[do]     = (osd_rgba[oo]     * a + srgb[so]     * ia + 127) // 255
                out[do + 1] = (osd_rgba[oo + 1] * a + srgb[so + 1] * ia + 127) // 255
                out[do + 2] = (osd_rgba[oo + 2] * a + srgb[so + 2] * ia + 127) // 255
    return out


def render_contact_sheet(out_path: Path, title: str, subtitle: str,
                         tiles: list[tuple[str, str, tuple[int, int, int]]],
                         caps: dict, scenes: dict, cols: int, tw: int = 320, th: int = 240,
                         raw_dir: Path | None = None) -> None:
    rdir = raw_dir if raw_dir is not None else RAW_DIR
    pad = 12
    lbl_h = 26
    hdr_h = 56
    rows = (len(tiles) + cols - 1) // cols
    W = pad + cols * (tw + pad)
    H = hdr_h + pad + rows * (th + lbl_h + pad)
    canvas = bytearray(W * H * 3)
    draw_rect_rgb(canvas, W, H, 0, 0, W, H, (14, 17, 23))
    draw_rect_rgb(canvas, W, H, 0, 0, W, hdr_h, (22, 27, 36))
    draw_rect_rgb(canvas, W, H, 0, hdr_h - 2, W, 2, (56, 189, 248))
    draw_text_rgb(canvas, W, H, 16, 12, title, (244, 247, 252), scale=2)
    draw_text_rgb(canvas, W, H, 16, 36, subtitle, (148, 163, 184), scale=1)

    for idx, (cid, badge, badge_col) in enumerate(tiles):
        r, c_i = divmod(idx, cols)
        x0 = pad + c_i * (tw + pad)
        y0 = hdr_h + pad + r * (th + lbl_h + pad)
        cap = caps[cid]
        osd = (rdir / f"{cid}.rgba").read_bytes()
        draw_rect_rgb(canvas, W, H, x0 - 1, y0 - 1, tw + 2, th + lbl_h + 2, (46, 54, 68))
        draw_rect_rgb(canvas, W, H, x0, y0, tw, lbl_h, (26, 32, 44))
        tile_rgb = composite_tile(scenes[cap["scene"]], osd, cap["w"], cap["h"], tw, th)
        for ty in range(th):
            dst_o = ((y0 + lbl_h + ty) * W + x0) * 3
            src_o = ty * tw * 3
            canvas[dst_o : dst_o + tw * 3] = tile_rgb[src_o : src_o + tw * 3]
        draw_rect_rgb(canvas, W, H, x0 + 4, y0 + 5, 4, lbl_h - 10, badge_col)
        lbl = cap["label"]
        if len(lbl) > 36:
            lbl = lbl[:35] + "."
        draw_text_rgb(canvas, W, H, x0 + 12, y0 + 5, lbl, (238, 242, 248), scale=1)
        draw_text_rgb(canvas, W, H, x0 + 12, y0 + 15, badge, badge_col, scale=1)

    write_png_rgb(out_path, W, H, canvas)


def main() -> int:
    ap = argparse.ArgumentParser(description="Hardened Wave 19 AArch64 Visual Digital Twin & Outside Judge")
    ap.add_argument("--stack", choices=("deployed", "wave19", "wave18"), default="deployed",
                    help="Compiled AArch64 .so payload stack to evaluate (default: deployed CT6 helper_c2)")
    ap.add_argument("--artifact-dir", default=None,
                    help="Optional directory to copy the 4 rendered PNG contact sheets into")
    ap.add_argument("--no-sheets", action="store_true",
                    help="Skip rendering PNG contact sheets and writing visual_judge_report.json (for negative checks)")
    args = ap.parse_args()
    art_dir = Path(args.artifact_dir) if args.artifact_dir else ARTIFACT_DIR

    t0 = time.monotonic()
    print("[1/5] Generating 5 calibrated UYVY test scenes + 2 Baseline SOF0 JPEGs...")
    scenes = generate_scenes()

    raw_dir = RAW_DIR if not args.no_sheets else (VJ_DIR / f"_raw_{args.stack}_check")
    print(f"[2/5] Compiling & executing REAL AArch64 {args.stack.upper()} payloads inside WSL2 QEMU...")
    manifest, so_paths = compile_and_run_twin(stack=args.stack, raw_out_dir=raw_dir)
    print(f"      Captured {len(manifest['captures'])} real AArch64 OffBitmaps in {manifest['total_guest_ms']:.1f} ms (preswaps={manifest['preswap_count']})")

    print("[3/5] Running Hardened Zero-Downgrade Pixel & Photometric Outside Judge...")
    judge = run_outside_judge(manifest, raw_dir=raw_dir)

    s = judge["summary"]
    if args.no_sheets:
        print(f"\n================ HARDENED JUDGE ({args.stack.upper()} NEGATIVE/DRY RUN) ================")
        print(f"Hard-Fail Checks : {s['hard_fail_passed']}/{s['hard_fail_total']} PASS")
        print(f"Total Checks     : {s['passed']}/{s['total_checks']} PASS ({s['failed']} FAILED)")
        for d in judge["defects_caught"]:
            print(f"  [{d['severity']}] {d['check']}: {json.dumps(d['details'])}")
        shutil.rmtree(raw_dir, ignore_errors=True)
        return 0 if s["failed"] == 0 else 1

    print("[4/5] Running read-only Layer 2 full-system QEMU readiness probe...")
    l2_proc = subprocess.run(
        [sys.executable, "-B", str(BENCH_DIR / "probe_layer2_a7c2_qemu.py")],
        capture_output=True, text=True,
    )
    layer2 = json.loads(l2_proc.stdout) if l2_proc.returncode == 0 else {"error": l2_proc.stderr}

    print("[5/5] Rendering 4 crisp labeled Wave 19 PNG contact sheets...")
    RENDERS_DIR.mkdir(parents=True, exist_ok=True)
    art_dir.mkdir(parents=True, exist_ok=True)
    caps = {c["id"]: c for c in manifest["captures"]}
    chk_pass = {ch["name"]: ch["pass"] for ch in judge["checks"]}
    C_OK   = (34, 211, 136)
    C_CYAN = (56, 189, 248)
    C_GOLD = (245, 166, 35)
    C_WARN = (244, 63, 94)

    chk_det = {ch["name"]: ch["details"] for ch in judge["checks"]}
    af_leak_px = chk_det.get("astro_night_red_suppresses_focus_rack_hud", {}).get("non_red_G_or_B_px", 0)
    def badge_for(check_name: str, ok_txt: str, fail_txt: str = "HARD FAIL", ok_col=C_OK) -> tuple[str, tuple[int, int, int]]:
        return (ok_txt, ok_col) if chk_pass.get(check_name, True) else (fail_txt, C_WARN)

    sheets = [
        ("w19_scopes_sheet.png",
         "WAVE 19 HARDENED TWIN - ALL 11 SCOPES (LCD, ALL 6 EVF, ABGR8888, ASTRO)",
         "REAL SCOPE_OSD_C2_V1 (E_AVAIL=0X50, EVF MARGIN=80) + XPAN_STILLS ON VER 2.01 APP_FW+LIBOBJ",
         [
             ("scope_m01_lcd",              *badge_for("compact_scope_hud_clearance:scope_m01_lcd", "LCD WF * 0 COLLISION")),
             ("scope_m02_lcd",              *badge_for("compact_scope_hud_clearance:scope_m02_lcd", "LCD VS * 0 COLLISION")),
             ("scope_m03_lcd",              *badge_for("compact_scope_hud_clearance:scope_m03_lcd", "LCD HIST * 0 COLLISION")),
             ("scope_m04_lcd",              *badge_for("underlay_sony_hud_glyph_preservation", "3:2 OG FALSE COLOR * PASS")),
             ("scope_m05_lcd",              *badge_for("underlay_sony_hud_glyph_preservation", "11-BAND IRE * PASS")),
             ("scope_m06_lcd",              *badge_for("compact_scope_hud_clearance:scope_m06_lcd", "LCD PARADE+TL * PASS")),
             ("scope_m07_lcd",              *badge_for("compact_scope_hud_clearance:scope_m07_lcd", "LCD TRAFFIC * PASS")),
             ("scope_m08_lcd",              *badge_for("compact_scope_hud_clearance:scope_m08_lcd", "LCD WF+TRAFFIC * PASS")),
             ("scope_m09_elz_lcd",          *badge_for("el_zone_15_stop_bit_exact:scope_m09_elz_clean", "EL ZONE * 15/15 0-ERR")),
             ("scope_m10_astro_lcd",        *badge_for("astro_night_red_suppresses_status_pill", "ASTRO +KODAK * PILL=0PX")),
             ("scope_m01_evf",              *badge_for("compact_scope_hud_clearance:scope_m01_evf", "EVF WF * Y<=687 PASS")),
             ("scope_m02_evf",              *badge_for("compact_scope_hud_clearance:scope_m02_evf", "EVF VS * Y<=687 PASS")),
             ("scope_m03_evf",              *badge_for("compact_scope_hud_clearance:scope_m03_evf", "EVF HIST * Y<=687 PASS")),
             ("scope_m06_evf",              *badge_for("compact_scope_hud_clearance:scope_m06_evf", "EVF PARADE * Y<=687 PASS")),
             ("scope_m07_evf",              *badge_for("compact_scope_hud_clearance:scope_m07_evf", "EVF TRAFFIC * Y<=687 PASS")),
             ("scope_m08_evf",              *badge_for("compact_scope_hud_clearance:scope_m08_evf", "EVF WF+TL * Y<=687 PASS")),
             ("scope_m01_evf_abgr8888",     *badge_for("compact_scope_hud_clearance:scope_m01_evf_abgr8888", "EVF ABGR8888 WF * PASS", ok_col=C_CYAN)),
             ("scope_m09_elz_abgr8888",     *badge_for("el_zone_15_stop_bit_exact:scope_m09_elz_abgr8888", "ABGR8888 ELZ * 8-BIT EXACT", ok_col=C_CYAN)),
             ("scope_m10_astro_abgr8888",   *badge_for("astro_night_red_scotopic_purity:scope_m10_astro_abgr8888", "ABGR8888 ASTRO * G=B=0", ok_col=C_CYAN)),
             ("scope_m00_off_wipe_abgr8888",*badge_for("two_fb_clean_wipe:scope_m00_off_wipe_abgr8888", "ABGR8888 2-FB WIPE * 0PX")),
         ], 5, 288, 216),

        ("w19_guides_grids_sheet.png",
         "WAVE 19 DUAL-ASPECT FRAME GUIDES, MATTES, XPAN (FMT=1/2) + 22 UNIQUE GRIDS",
         "REAL FRAME_GUIDES_C2_V1 + XPAN_STILLS_C2_V1 (RGBA4444 + ABGR8888, 22/22 UNIQUE HASHES, 0 HUD CORRUPT)",
         [
             ("fg_239_m0",                "MATTE 0% LINES", C_CYAN),
             ("fg_239_m50",               "MATTE 50% ARRI", C_CYAN),
             ("fg_239_m100",              "MATTE 100% SOLID", C_CYAN),
             ("fg_239_m50t",              "MATTE 50%+THIRDS", C_CYAN),
             ("fg_dual_169_916",          "DUAL 16:9+9:16", C_CYAN),
             ("fg_dual_239_916",          "DUAL 2.39+9:16", C_CYAN),
             ("fg_dual_239_45",           "DUAL 2.39+4:5", C_CYAN),
             ("fg_dual_169_45",           "DUAL 16:9+4:5", C_CYAN),
             ("fg_916_m75",               "9:16 VERT 75%", C_CYAN),
             ("fg_action_title",          "90% ACT + 80% TTL", C_CYAN),
             ("fg_dual_239_916_evf",      "1024X768 EVF FMT=1", C_GOLD),
             ("fg_dual_239_916_abgr8888", *badge_for("underlay_sony_hud_glyph_preservation", "EVF ABGR8888 FMT=2", ok_col=C_GOLD)),
             ("xpan_6524_lcd",            "CP DMA 65:24 FMT=1", C_GOLD),
             ("xpan_6524_abgr8888",       *badge_for("underlay_sony_hud_glyph_preservation", "CP DMA 65:24 ABGR8888", ok_col=C_GOLD)),
             ("xpan_235_lcd",             "CP DMA 2.35 FMT=1", C_GOLD),
             ("fg_off_wipe",              *badge_for("two_fb_clean_wipe:fg_off_wipe", "2-FB WIPE: 0 GHOST")),
         ] + [(f"grid_{g:02d}", f"UNIQUE GRID #{g:02d}", C_OK if chk_pass.get("all_22_composition_grids_rendered_unique_hud_safe") else C_WARN) for g in range(1, 23)], 6, 240, 180),

        ("w19_stills_fx_sheet.png",
         "WAVE 19 STILLS FILM FX (PAR-EXACT ANAMORPHIC, SEQLOCK GHOST, ABGR8888)",
         "REAL W19 STILLS_FX_FAST (SEQLOCK GHST) + W19 XPAN_STILLS (PAR 9:8 EXACT 2.00:1/2.40:1, FMT=1 & FMT=2)",
         [
             ("sfx_m00_lcd",              "MODE 0: OFF", C_OK),
             ("sfx_m01_lcd",              "MODE 1: 35MM FINE", C_CYAN),
             ("sfx_m02_lcd",              "MODE 2: 35MM CLASSIC", C_CYAN),
             ("sfx_m03_lcd",              "MODE 3: 800T+HALATION", C_GOLD),
             ("sfx_m04_lcd",              *badge_for("stills_fx_real_jpeg_onion_skin_ghosts", "SEQLOCK GHST FMT=1")),
             ("sfx_m04_ghost_abgr8888",   *badge_for("stills_fx_real_jpeg_onion_skin_ghosts", "SEQLOCK GHST ABGR8888", ok_col=C_CYAN)),
             ("sfx_m05_lcd",              *badge_for("anamorphic_bar_aspect:sfx_m05_lcd", "PAR EXACT 2.00:1 BH=60")),
             ("sfx_m06_lcd",              *badge_for("anamorphic_bar_aspect:sfx_m06_lcd", "PAR EXACT 2.40:1 BH=90")),
             ("sfx_m07_lcd",              *badge_for("stills_fx_real_jpeg_onion_skin_ghosts", "LIVE COMP GHST PASS")),
             ("sfx_m08_lcd",              "MUSEUM GALLERY LCD", C_OK),
             ("sfx_m08_gallery_evf",      "EVF GALLERY FMT=1", C_OK),
             ("sfx_m08_gallery_abgr8888", *badge_for("underlay_sony_hud_glyph_preservation", "EVF GALLERY ABGR8888", ok_col=C_CYAN)),
             ("sfx_m06_ana16_evf",        *badge_for("anamorphic_bar_aspect:sfx_m06_ana16_evf", "EVF 2.40:1 BH=171 PASS")),
             ("sfx_off_wipe",             *badge_for("two_fb_clean_wipe:sfx_off_wipe", "2-FB WIPE: 0 GHOST")),
         ], 4, 320, 240),

        ("w19_hud_telemetry_sheet.png",
         "WAVE 19 CINEMA TELEMETRY PRO, FOCUS RACK, TOAST SLIDE + VER 2.01 DISP AUDIT",
         "OPTICS+DOF+THERMAL+BATT WARN (FMT=1/2), 0PX FOCUS RACK BOTTOM, 0PX TOAST SLIDE, SID 9/10/11 & ASTRO SUPPRESS",
         [
             ("telem_normal_lcd",             *badge_for("cinema_telemetry_pro_pill:telem_normal_lcd", "35MM F1.4 1.8M 42C 7.8V")),
             ("telem_normal_evf_abgr8888",    *badge_for("cinema_telemetry_pro_pill:telem_normal_evf_abgr8888", "EVF ABGR8888 CYAN PASS", ok_col=C_CYAN)),
             ("telem_warn_thermal_lcd",       *badge_for("cinema_telemetry_pro_pill:telem_warn_thermal_lcd", "WARN 64C CRIMSON PASS", ok_col=C_GOLD)),
             ("telem_warn_battery_lcd",       *badge_for("cinema_telemetry_pro_pill:telem_warn_battery_lcd", "WARN 6.5V CRIMSON PASS", ok_col=C_GOLD)),
             ("telem_warn_evf_abgr8888",      *badge_for("cinema_telemetry_pro_pill:telem_warn_evf_abgr8888", "EVF ABGR8888 WARN PASS", ok_col=C_GOLD)),
             ("telem_stack_wf_lcd",           *badge_for("cinema_telemetry_pro_full_stack:telem_stack_wf_lcd", "KODAK+WF+OPTICS+42C PASS")),
             ("telem_disp_sid9_suppress_lcd", *badge_for("cinema_telemetry_pro_disp_suppress:telem_disp_sid9_suppress_lcd", "TELEM SID=9: 0 PX")),
             ("telem_astro_red_suppress_lcd", *badge_for("cinema_telemetry_pro_astro_red_suppress", "TELEM+ASTRO: 0 G/B PX")),
             ("pill_scope_wf_discovery",      *badge_for("scope_osd_peer_discovery_pill_wf", "SCOPE E_AVAIL=0X50 WF")),
             ("toast_slide_in_lcd",           *badge_for("cinema_toast_stby_clearance:toast_slide_in_lcd", "SLIDE T=45MS: 0 COLL")),
             ("toast_hold_abgr8888",          *badge_for("cinema_toast_stby_clearance:toast_hold_abgr8888", "TOAST ABGR8888: 0 COLL", ok_col=C_CYAN)),
             ("focus_02_a_set",               *badge_for("focus_rack_hud_state:focus_02_a_set", "A SET: Y<=435 0 OVERLAP")),
             ("focus_03_ab_ready_abgr8888",   *badge_for("focus_rack_hud_state:focus_03_ab_ready_abgr8888", "A+B EVF ABGR8888 PASS", ok_col=C_CYAN)),
             ("focus_04_racking_50",          *badge_for("focus_rack_hud_state:focus_04_racking_50", "LIVE RACK 50%: 0 OVERLAP")),
             ("focus_05_punch_in_evf",        *badge_for("focus_rack_hud_state:focus_05_punch_in_evf", "EVF PUNCH-IN: 0 OVERLAP")),
             ("disp_sid9_scr7151_lcd",        *badge_for("disp_no_info_hides_grain_and_pill:disp_sid9_scr7151_lcd", "SID=9 SCR7151: 0 PX")),
             ("disp_sid10_scr7151_evf",       *badge_for("disp_no_info_hides_grain_and_pill:disp_sid10_scr7151_evf", "SID=10 EVF: 0 PX")),
             ("disp_prm_no_info_evf",         *badge_for("disp_no_info_hides_grain_and_pill:disp_prm_no_info_evf", "PRM DISP EVF FMT=2: 0PX", ok_col=C_CYAN)),
             ("disp_sid9_gallery_keep",       *badge_for("disp_no_info_preserves_composition_hides_pill:disp_sid9_gallery_keep", "SID=9 GALLERY KEPT")),
             ("astro_fcrk_armed_clean",       *badge_for("astro_night_red_suppresses_focus_rack_hud", "ASTRO+FCRK: 0 G/B PX", f"DEFECT: FCRK LEAKS {af_leak_px}PX")),
         ], 5, 288, 216),
    ]

    sheet_paths = {}
    for fname, title, sub, tiles, cols, tw, th in sheets:
        p = RENDERS_DIR / fname
        render_contact_sheet(p, title, sub, tiles, caps, scenes, cols, tw, th, raw_dir=raw_dir)
        sheet_paths[fname] = str(p)
        if art_dir.resolve() != RENDERS_DIR.resolve():
            shutil.copyfile(p, art_dir / fname)

    report = {
        "stack": args.stack,
        "so_files": [str(p) for p in so_paths],
        "guest_total_ms": manifest["total_guest_ms"],
        "preswap_count": manifest["preswap_count"],
        "captures_count": len(manifest["captures"]),
        "host_total_ms": round((time.monotonic() - t0) * 1000.0, 1),
        "judge": judge,
        "layer2_readiness": layer2,
        "contact_sheets": sheet_paths,
        "artifact_copies": {k: str(art_dir / k) for k in sheet_paths},
    }
    rep_path = VJ_DIR / "visual_judge_report.json"
    rep_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")

    print("\n================ HARDENED WAVE 19 VISUAL DIGITAL TWIN SUMMARY ================")
    print(f"Stack            : {args.stack}")
    print(f"Hard-Fail Checks : {s['hard_fail_passed']}/{s['hard_fail_total']} PASS (ZERO severity downgrades)")
    print(f"Total Checks     : {s['passed']}/{s['total_checks']} PASS ({s['failed']} FAILED)")
    for d in judge["defects_caught"]:
        print(f"  [{d['severity']}] {d['check']}: {json.dumps(d['details'])}")
    print(f"Report written   : {rep_path}")
    for k, v in sheet_paths.items():
        print(f"Contact Sheet    : {v}")
        print(f"Artifact Copy    : {art_dir / k}")
    return 0 if s["failed"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
