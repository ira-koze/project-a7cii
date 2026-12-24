#!/usr/bin/env python3
"""
prep_storyboard_ref.py — Wave 32 Breakthrough #2 Offline Storyboard / Movie-Frame
                         Converter for Sony ILCE-7CM2 (a7C II) `.CLGR` Reference Ghost.

Pure Python 3.10+ standard library ONLY (0 Pillow, 0 numpy, 0 third-party deps!).
Decodes ANY standard 8-bit PNG (RGB, RGBA, Gray, GrayA, Palette/PLTE, all 5 scanline
filters) or binary PPM (P6) / PGM (P5), center-crops or letterboxes to 16:9, and packs
a CRC32-protected `<= 120 KiB` `.CLGR` binary ready to copy to:
    /mnt/sd/PRIVATE/CINEMALAB/REF_01.CLG .. REF_04.CLG

Supported `.CLGR` formats (all <= 115,232 B <= 122,880 B = 120 KiB):
  - rgba4444 : 320x180 12-bit color RGBA4444 (115,232 B) — Onion / Split / Sobel
  - luma8    : 320x180 8-bit grayscale       ( 57,632 B) — Onion / Split / Sobel
  - edge4    : 640x360 4-bit Sobel edge map  (115,232 B) — Full-res 640x360 Cyan Contour
  - luma4    : 640x360 4-bit grayscale       (115,232 B) — Full-res 640x360 Luma
"""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import struct
import sys
import zlib

sys.dont_write_bytecode = True

CLGR_MAGIC = 0x52474C43  # 'CLGR'
CLGR_VERSION = 1
CLGR_HDR_BYTES = 32
CLGR_MAX_FILE_BYTES = 122880  # 120 KiB hard budget
MAX_INPUT_BYTES = 32 * 1024 * 1024
MAX_INPUT_DIM = 8192

FMT_SPECS: dict[str, tuple[int, int, int, int]] = {
    "rgba4444": (0, 320, 180, 320 * 180 * 2),
    "luma8":    (1, 320, 180, 320 * 180),
    "edge4":    (2, 640, 360, 640 * 360 // 2),
    "luma4":    (3, 640, 360, 640 * 360 // 2),
}
FMT_ID_TO_NAME = {v[0]: k for k, v in FMT_SPECS.items()}


# =========================================================================
# 1. Pure-Stdlib PNG (8-bit RGB/RGBA/Gray/GrayA/PLTE) & PPM/PGM Decoder
# =========================================================================
def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_png_bytes(data: bytes) -> tuple[int, int, bytes]:
    """Decode an 8-bit non-interlaced PNG to (width, height, rgb8_bytes)."""
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG signature")
    if len(data) > MAX_INPUT_BYTES:
        raise ValueError("PNG exceeds 32 MiB safety limit")

    pos = 8
    width = height = bit_depth = color_type = interlace = -1
    palette: list[tuple[int, int, int]] = []
    idat = bytearray()
    saw_iend = False

    while pos + 12 <= len(data):
        clen, ctype = struct.unpack_from(">I4s", data, pos)
        pos += 8
        if pos + clen + 4 > len(data):
            raise ValueError(f"Truncated PNG chunk {ctype!r}")
        cdata = data[pos : pos + clen]
        crc_file, = struct.unpack_from(">I", data, pos + clen)
        pos += clen + 4
        if (zlib.crc32(ctype + cdata) & 0xFFFFFFFF) != crc_file:
            raise ValueError(f"Corrupt PNG CRC in chunk {ctype!r}")

        if ctype == b"IHDR":
            if clen != 13:
                raise ValueError("Malformed IHDR")
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", cdata)
            if width <= 0 or height <= 0 or width > MAX_INPUT_DIM or height > MAX_INPUT_DIM:
                raise ValueError(f"Unsupported PNG dimensions {width}x{height}")
            if bit_depth != 8:
                raise ValueError(f"Only 8-bit PNG supported (got {bit_depth}-bit)")
            if comp != 0 or filt != 0 or interlace != 0:
                raise ValueError("Unsupported PNG compression/filter/interlace mode")
            if color_type not in (0, 2, 3, 4, 6):
                raise ValueError(f"Unsupported PNG color type {color_type}")
        elif ctype == b"PLTE":
            if clen % 3 != 0:
                raise ValueError("Malformed PLTE chunk")
            palette = [(cdata[i], cdata[i + 1], cdata[i + 2]) for i in range(0, clen, 3)]
        elif ctype == b"IDAT":
            idat.extend(cdata)
        elif ctype == b"IEND":
            saw_iend = True
            break

    if not saw_iend or width <= 0 or height <= 0:
        raise ValueError("Incomplete PNG (missing IHDR or IEND)")

    bpp_map = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
    bpp = bpp_map[color_type]
    stride = width * bpp
    expected_raw = height * (1 + stride)

    try:
        raw = zlib.decompress(bytes(idat))
    except zlib.error as exc:
        raise ValueError(f"Corrupt PNG IDAT zlib stream: {exc}") from exc
    if len(raw) != expected_raw:
        raise ValueError(f"PNG raw size mismatch: {len(raw)} vs {expected_raw}")

    # Reconstruct scanline filters (0=None, 1=Sub, 2=Up, 3=Avg, 4=Paeth)
    recon = bytearray(height * stride)
    prev_row = bytes(stride)
    for y in range(height):
        src_off = y * (1 + stride)
        ftype = raw[src_off]
        row = bytearray(raw[src_off + 1 : src_off + 1 + stride])
        if ftype == 0:
            pass
        elif ftype == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:
            for i in range(stride):
                row[i] = (row[i] + prev_row[i]) & 0xFF
        elif ftype == 3:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev_row[i]
                row[i] = (row[i] + ((a + b) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev_row[i]
                c = prev_row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + _paeth(a, b, c)) & 0xFF
        else:
            raise ValueError(f"Invalid PNG filter type {ftype}")
        recon[y * stride : (y + 1) * stride] = row
        prev_row = bytes(row)

    # Convert to canonical 8-bit RGB
    if color_type == 2:
        return width, height, bytes(recon)

    rgb = bytearray(width * height * 3)
    if color_type == 6:
        for i in range(width * height):
            si, di = i * 4, i * 3
            rgb[di], rgb[di + 1], rgb[di + 2] = recon[si], recon[si + 1], recon[si + 2]
    elif color_type == 0:
        for i in range(width * height):
            v = recon[i]
            di = i * 3
            rgb[di] = rgb[di + 1] = rgb[di + 2] = v
    elif color_type == 4:
        for i in range(width * height):
            v = recon[i * 2]
            di = i * 3
            rgb[di] = rgb[di + 1] = rgb[di + 2] = v
    elif color_type == 3:
        if not palette:
            raise ValueError("Indexed PNG missing PLTE palette")
        for i in range(width * height):
            idx = recon[i]
            if idx >= len(palette):
                raise ValueError(f"Palette index out of range: {idx}")
            di = i * 3
            rgb[di], rgb[di + 1], rgb[di + 2] = palette[idx]
    return width, height, bytes(rgb)


def decode_pnm_bytes(data: bytes) -> tuple[int, int, bytes]:
    """Decode binary PPM (P6) or PGM (P5) to (width, height, rgb8_bytes)."""
    if len(data) < 11 or data[:2] not in (b"P6", b"P5"):
        raise ValueError("Invalid PNM magic (expected P6 or P5)")
    magic = data[:2]
    pos = 2
    tokens: list[bytes] = []
    n = len(data)
    while len(tokens) < 3 and pos < n:
        b = data[pos : pos + 1]
        if b in b" \t\r\n":
            pos += 1
        elif b == b"#":
            nl = data.find(b"\n", pos)
            pos = n if nl < 0 else nl + 1
        else:
            start = pos
            while pos < n and data[pos : pos + 1] not in b" \t\r\n#":
                pos += 1
            tokens.append(data[start:pos])
    if len(tokens) != 3 or pos >= n:
        raise ValueError("Malformed PNM header")
    # Single whitespace byte separates maxval from raster payload
    pos += 1
    w, h, maxv = int(tokens[0]), int(tokens[1]), int(tokens[2])
    if w <= 0 or h <= 0 or w > MAX_INPUT_DIM or h > MAX_INPUT_DIM or maxv != 255:
        raise ValueError(f"Unsupported PNM params {w}x{h} maxval={maxv}")
    pay = data[pos:]
    if magic == b"P6":
        if len(pay) < w * h * 3:
            raise ValueError("Truncated P6 PPM payload")
        return w, h, pay[: w * h * 3]
    if len(pay) < w * h:
        raise ValueError("Truncated P5 PGM payload")
    rgb = bytearray(w * h * 3)
    for i in range(w * h):
        v = pay[i]
        rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = v
    return w, h, bytes(rgb)


def decode_image_file(path: Path) -> tuple[int, int, bytes]:
    raw = path.read_bytes()
    if len(raw) > MAX_INPUT_BYTES:
        raise ValueError(f"Input exceeds {MAX_INPUT_BYTES:,} byte safety limit")
    if raw.startswith(b"\x89PNG\r\n\x1a\n"):
        return decode_png_bytes(raw)
    if raw[:2] in (b"P6", b"P5"):
        return decode_pnm_bytes(raw)
    raise ValueError("Unsupported image format (use 8-bit PNG or binary PPM/PGM)")


# =========================================================================
# 2. 16:9 Center-Crop / Resize & Pure-Integer Sobel + '.CLGR' Packer
# =========================================================================
def resize_rgb_16_9(src_w: int, src_h: int, src_rgb: bytes, dst_w: int, dst_h: int) -> bytes:
    """Center-crop source to 16:9 aspect and bilinear-resample to (dst_w, dst_h) RGB8."""
    target_ratio = dst_w / float(dst_h)
    src_ratio = src_w / float(src_h)
    if src_ratio > target_ratio:
        crop_h = src_h
        crop_w = max(1, int(round(src_h * target_ratio)))
    else:
        crop_w = src_w
        crop_h = max(1, int(round(src_w / target_ratio)))
    x_off = (src_w - crop_w) // 2
    y_off = (src_h - crop_h) // 2

    out = bytearray(dst_w * dst_h * 3)
    for dy in range(dst_h):
        fy = y_off + ((dy + 0.5) * crop_h / dst_h) - 0.5
        y0 = max(0, min(src_h - 1, int(fy)))
        y1 = min(src_h - 1, y0 + 1)
        wy = max(0.0, min(1.0, fy - y0))
        iy0 = y0 * src_w * 3
        iy1 = y1 * src_w * 3
        for dx in range(dst_w):
            fx = x_off + ((dx + 0.5) * crop_w / dst_w) - 0.5
            x0 = max(0, min(src_w - 1, int(fx)))
            x1 = min(src_w - 1, x0 + 1)
            wx = max(0.0, min(1.0, fx - x0))

            p00 = iy0 + x0 * 3
            p10 = iy0 + x1 * 3
            p01 = iy1 + x0 * 3
            p11 = iy1 + x1 * 3
            oi = (dy * dst_w + dx) * 3
            for ch in range(3):
                top = src_rgb[p00 + ch] * (1.0 - wx) + src_rgb[p10 + ch] * wx
                bot = src_rgb[p01 + ch] * (1.0 - wx) + src_rgb[p11 + ch] * wx
                val = int(round(top * (1.0 - wy) + bot * wy))
                out[oi + ch] = 0 if val < 0 else (255 if val > 255 else val)
    return bytes(out)


def rgb_to_luma8(w: int, h: int, rgb: bytes) -> bytes:
    luma = bytearray(w * h)
    for i in range(w * h):
        r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
        luma[i] = (54 * r + 183 * g + 19 * b + 128) >> 8
    return bytes(luma)


def compute_sobel_edge4(w: int, h: int, luma: bytes, gain: int = 1) -> bytes:
    """Pure-integer 3x3 Sobel gradient + non-max thinning -> packed 4-bit edge map."""
    mag = [0] * (w * h)
    gx_arr = [0] * (w * h)
    gy_arr = [0] * (w * h)
    for y in range(1, h - 1):
        row_m1 = (y - 1) * w
        row_0 = y * w
        row_p1 = (y + 1) * w
        for x in range(1, w - 1):
            p00 = luma[row_m1 + x - 1]
            p01 = luma[row_m1 + x]
            p02 = luma[row_m1 + x + 1]
            p10 = luma[row_0 + x - 1]
            p12 = luma[row_0 + x + 1]
            p20 = luma[row_p1 + x - 1]
            p21 = luma[row_p1 + x]
            p22 = luma[row_p1 + x + 1]
            gx = -p00 + p02 - (p10 << 1) + (p12 << 1) - p20 + p22
            gy = -p00 - (p01 << 1) - p02 + p20 + (p21 << 1) + p22
            idx = row_0 + x
            gx_arr[idx] = abs(gx)
            gy_arr[idx] = abs(gy)
            mag[idx] = gx_arr[idx] + gy_arr[idx]

    # Mild directional non-maximum suppression keeps contours crisp 1-2 px hairlines
    out = bytearray((w * h) // 2)
    for y in range(1, h - 1):
        row_0 = y * w
        for x in range(1, w - 1):
            idx = row_0 + x
            m = mag[idx]
            if m == 0:
                continue
            if gx_arr[idx] >= gy_arr[idx]:
                if m < mag[idx - 1] or m < mag[idx + 1]:
                    continue
            else:
                if m < mag[idx - w] or m < mag[idx + w]:
                    continue
            v4 = min(15, (m * gain) >> 5)
            bi = idx >> 1
            if (idx & 1) == 0:
                out[bi] |= v4 & 0xF
            else:
                out[bi] |= (v4 & 0xF) << 4
    return bytes(out)


def sanitize_title(raw: str) -> bytes:
    clean = re.sub(r"[^A-Za-z0-9 _-]+", "", raw.upper())[:7]
    return clean.encode("ascii").ljust(8, b"\x00")


def pack_clgr_from_rgb(
    src_w: int,
    src_h: int,
    src_rgb: bytes,
    fmt_name: str = "edge4",
    title: str = "REF_01",
    sobel_gain: int = 1,
) -> bytes:
    """Convert any RGB8 image buffer into a CRC32-verified <= 120 KiB `.CLGR` binary."""
    if fmt_name not in FMT_SPECS:
        raise ValueError(f"Unknown format {fmt_name!r}; expected one of {tuple(FMT_SPECS)}")
    fmt_id, w, h, exp_bytes = FMT_SPECS[fmt_name]
    resized = resize_rgb_16_9(src_w, src_h, src_rgb, w, h)

    if fmt_name == "rgba4444":
        pay = bytearray(exp_bytes)
        for i in range(w * h):
            r4 = resized[i * 3] >> 4
            g4 = resized[i * 3 + 1] >> 4
            b4 = resized[i * 3 + 2] >> 4
            px = (r4 << 12) | (g4 << 8) | (b4 << 4) | 0xF
            struct.pack_into("<H", pay, i * 2, px)
        payload = bytes(pay)
    elif fmt_name == "luma8":
        payload = rgb_to_luma8(w, h, resized)
    elif fmt_name == "edge4":
        luma = rgb_to_luma8(w, h, resized)
        payload = compute_sobel_edge4(w, h, luma, gain=sobel_gain)
    else:  # luma4
        luma = rgb_to_luma8(w, h, resized)
        pay = bytearray(exp_bytes)
        for i in range(0, w * h, 2):
            lo = luma[i] >> 4
            hi = luma[i + 1] >> 4
            pay[i >> 1] = lo | (hi << 4)
        payload = bytes(pay)

    assert len(payload) == exp_bytes
    pay_crc = zlib.crc32(payload) & 0xFFFFFFFF
    title8 = sanitize_title(title)

    # Header CRC covers bytes [0x00..0x13] + [0x18..0x1F]
    hdr_prefix = struct.pack("<IHHHHI I", CLGR_MAGIC, CLGR_VERSION, fmt_id, w, h, len(payload), pay_crc)
    hdr_crc = zlib.crc32(hdr_prefix + title8) & 0xFFFFFFFF
    header = hdr_prefix + struct.pack("<I", hdr_crc) + title8
    blob = header + payload
    assert len(header) == CLGR_HDR_BYTES
    assert len(blob) <= CLGR_MAX_FILE_BYTES
    return blob


def inspect_clgr_bytes(blob: bytes) -> dict:
    """Validate and inspect a `.CLGR` binary, returning parsed metadata."""
    if len(blob) < CLGR_HDR_BYTES:
        raise ValueError("CLGR truncated (< 32 B)")
    if len(blob) > CLGR_MAX_FILE_BYTES:
        raise ValueError(f"CLGR oversized ({len(blob)} > {CLGR_MAX_FILE_BYTES})")
    magic, ver, fmt_id, w, h, pbytes, pcrc, hcrc = struct.unpack_from("<IHHHHIII", blob, 0)
    title_raw = blob[24:32]
    if magic != CLGR_MAGIC:
        raise ValueError(f"Bad CLGR magic 0x{magic:08x}")
    if ver != CLGR_VERSION:
        raise ValueError(f"Bad CLGR version {ver}")
    if fmt_id not in FMT_ID_TO_NAME:
        raise ValueError(f"Unknown CLGR format id {fmt_id}")
    calc_hcrc = zlib.crc32(blob[:20] + blob[24:32]) & 0xFFFFFFFF
    if calc_hcrc != hcrc:
        raise ValueError(f"Header CRC mismatch (0x{calc_hcrc:08x} != 0x{hcrc:08x})")
    payload = blob[CLGR_HDR_BYTES:]
    if len(payload) != pbytes:
        raise ValueError(f"Payload length mismatch ({len(payload)} != {pbytes})")
    calc_pcrc = zlib.crc32(payload) & 0xFFFFFFFF
    if calc_pcrc != pcrc:
        raise ValueError(f"Payload CRC mismatch (0x{calc_pcrc:08x} != 0x{pcrc:08x})")
    return {
        "format": FMT_ID_TO_NAME[fmt_id],
        "format_id": fmt_id,
        "width": w,
        "height": h,
        "payload_bytes": pbytes,
        "file_bytes": len(blob),
        "payload_crc32": f"0x{pcrc:08x}",
        "header_crc32": f"0x{hcrc:08x}",
        "title": title_raw.split(b"\x00", 1)[0].decode("ascii", "ignore"),
    }


def _safe_out_path(raw: str) -> Path:
    if "\x00" in raw or ".." in re.split(r"[\\/]+", raw):
        raise ValueError("Path traversal ('..') or NUL byte rejected")
    return Path(raw)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Convert PNG/PPM/PGM storyboard or movie still to a <= 120 KiB Sony a7C II .CLGR ghost file."
    )
    ap.add_argument("input", help="Input PNG/PPM/PGM image (or .CLG file with --inspect)")
    ap.add_argument("-o", "--output", help="Output .CLG file path (or directory when --slot is given)")
    ap.add_argument("--slot", type=int, choices=(1, 2, 3, 4), help="Auto-name REF_01.CLG..REF_04.CLG")
    ap.add_argument("--format", choices=tuple(FMT_SPECS), default="edge4", help="Target .CLGR payload format")
    ap.add_argument("--title", default="", help="7-char ASCII title tag stored in header (0 PII)")
    ap.add_argument("--sobel-gain", type=int, default=1, help="Edge contour boost for edge4 format (1..4)")
    ap.add_argument("--inspect", action="store_true", help="Inspect & CRC-verify an existing .CLG file")
    args = ap.parse_args(argv)

    in_path = _safe_out_path(args.input)
    if args.inspect:
        meta = inspect_clgr_bytes(in_path.read_bytes())
        print(f"OK {in_path.name}: {meta}")
        return 0

    w, h, rgb = decode_image_file(in_path)
    tag = args.title or (f"REF_0{args.slot}" if args.slot else in_path.stem[:7])
    blob = pack_clgr_from_rgb(w, h, rgb, fmt_name=args.format, title=tag, sobel_gain=max(1, min(4, args.sobel_gain)))
    meta = inspect_clgr_bytes(blob)

    if args.output:
        out_p = _safe_out_path(args.output)
        if args.slot and (out_p.is_dir() or not out_p.suffix):
            out_p.mkdir(parents=True, exist_ok=True)
            out_p = out_p / f"REF_0{args.slot}.CLG"
    else:
        fname = f"REF_0{args.slot}.CLG" if args.slot else f"{in_path.stem}.CLG"
        out_p = in_path.with_name(fname)

    out_p.parent.mkdir(parents=True, exist_ok=True)
    out_p.write_bytes(blob)
    print(f"Wrote {out_p.name} ({meta['file_bytes']:,} B, {meta['format']} {meta['width']}x{meta['height']}, "
          f"CRC={meta['payload_crc32']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
