#!/usr/bin/env python3
"""Pure-Stdlib Host .MLV v2.0 -> CinemaDNG 1.4 Sequence Converter & Validator
for Wave 34 Path A (Sony ILCE-7CM2 Continuous 24p Internal Bayer RAW Video).

Features (zero third-party dependencies):
  - Decodes Magic Lantern Video (.MLV v2.0) blocks: MLVI, RAWI, VIDF, WAVI, INFO, RTCI, EXPO, LENS.
  - Supports ALL 3 Wave 34 pixel encodings:
      1. 12-bit packed Bayer (Sony encType=0x07, 2 pixels -> 3 bytes LE, 16-px pitch aligned)
      2. 16-bit uncompressed Bayer (Sony encType=0x00, little-endian u16)
      3. Lossless JPEG-92 (LJ92, ITU-T T.81 SOF3 12-bit 2-component Bayer, videoClass & 0x20)
  - Writes DaVinci Resolve-ready CinemaDNG 1.4 sequences with 31 strictly ascending DNG 1.4 tags:
      IMX710 ColorMatrix1 (StdA) & ColorMatrix2 (D65), SMPTE 12M TimeCodes (51043),
      FrameRate (51044), ReelName (51081), BlackLevel, WhiteLevel, CFA RGGB + JSON sidecar.
  - Built-in strict CinemaDNG 1.4 validator (`--validate`).
  - Hardened path/input security: rejects UNC/device prefixes (`\\`, `//`), control bytes,
    `..` traversal, symlink escape (both source and existing destination subtree), and malformed MLV.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import stat
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.dont_write_bytecode = True

MLV_CLASS_RAW_UNCOMP = 0x01
MLV_CLASS_FLAG_LJ92  = 0x20
MAX_DIM              = 16384
MAX_PIXELS           = 36_000_000          # 36 MP hard pixel cap (prevents 16384x16384 OOM)
MAX_FRAMES           = 200000
MAX_BLOCK_BYTES      = 128 * 1024 * 1024   # 128 MiB per block ceiling
MAX_MLV_BYTES        = 512 * 1024 * 1024   # 512 MiB whole-file safety cap

# Sony ILCE-7CM2 (IMX710 33MP BSI) DNG 1.4 Dual-Illuminant Color Matrices (x10000 SRATIONAL)
IMX710_CM1_STDA = (
    7562, -1984, -718,
    -4115, 11920, 2410,
    -640, 1528, 5940,
)
IMX710_CM2_D65 = (
    8120, -2485, -834,
    -4390, 12360, 2240,
    -842, 1764, 6420,
)
IMX710_AS_SHOT_NEUTRAL = ((5120, 10000), (10000, 10000), (6250, 10000))

# Exact 31 CinemaDNG 1.4 tags emitted in strictly ascending tag-ID order
REQUIRED_DNG_TAGS = (
    254,    # NewSubfileType
    256,    # ImageWidth
    257,    # ImageLength
    258,    # BitsPerSample
    259,    # Compression
    262,    # PhotometricInterpretation (32803 = CFA)
    271,    # Make
    272,    # Model
    273,    # StripOffsets
    274,    # Orientation
    277,    # SamplesPerPixel
    278,    # RowsPerStrip
    279,    # StripByteCounts
    305,    # Software
    306,    # DateTime
    33421,  # CFARepeatPatternDim
    33422,  # CFAPattern
    50706,  # DNGVersion (1.4.0.0)
    50707,  # DNGBackwardVersion (1.4.0.0)
    50708,  # UniqueCameraModel
    50714,  # BlackLevel
    50717,  # WhiteLevel
    50721,  # ColorMatrix1 (StdA)
    50722,  # ColorMatrix2 (D65)
    50728,  # AsShotNeutral
    50730,  # BaselineExposure
    50778,  # CalibrationIlluminant1 (17 = StdA)
    50779,  # CalibrationIlluminant2 (21 = D65)
    51043,  # TimeCodes (SMPTE 12M BCD, 8 bytes)
    51044,  # FrameRate (SRATIONAL)
    51081,  # ReelName (ASCII)
)
assert len(REQUIRED_DNG_TAGS) == 31 and list(REQUIRED_DNG_TAGS) == sorted(set(REQUIRED_DNG_TAGS))

_REEL_RE = re.compile(r"^[A-Za-z0-9_-]{1,32}$")


# =========================================================================
# 1. Hardened Path & Security Guards
# =========================================================================
def _reject_unsafe_raw_path(raw: str, label: str) -> str:
    if not isinstance(raw, str) or not raw.strip():
        raise ValueError(f"{label}: empty path")
    if "\x00" in raw or any(ord(ch) < 0x20 for ch in raw):
        raise ValueError(f"{label}: forbidden control character in path")
    stripped = raw.strip()
    # Reject Windows UNC shares (\\host\share, //host/share) and Windows device prefixes (\\?\, \\.\) BEFORE any OS call!
    if stripped.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError(f"{label}: UNC or Windows device path rejected")
    parts = re.split(r"[\\/]+", stripped)
    if ".." in parts:
        raise ValueError(f"{label}: path traversal '..' rejected")
    return stripped


_DARWIN_SYSTEM_LINKS = frozenset({"/var", "/tmp", "/etc"})


def _is_symlink_or_junction(path: Path) -> bool:
    try:
        if path.is_symlink():
            return True
        is_junc = getattr(os.path, "isjunction", None)
        if callable(is_junc) and is_junc(path):
            return True
        st = path.lstat()
        attrs = getattr(st, "st_file_attributes", 0)
        if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            return True
    except OSError:
        pass
    return False


def _check_no_symlink_ancestors(p: Path, label: str) -> None:
    cur = p
    checked = set()
    while True:
        s = str(cur)
        if s in checked:
            break
        checked.add(s)
        skip_sys = sys.platform == "darwin" and s in _DARWIN_SYSTEM_LINKS
        if not skip_sys and _is_symlink_or_junction(cur):
            raise ValueError(f"{label}: symlink rejected ({cur.name})")
        if cur.parent == cur:
            break
        cur = cur.parent


def resolve_safe_input_file(raw: str | os.PathLike[str], base_dir: Path | None = None) -> Path:
    s = _reject_unsafe_raw_path(os.fspath(raw), "input_mlv")
    p = Path(s)
    if base_dir is not None:
        base_res = base_dir.resolve()
        cand = (base_res / p) if not p.is_absolute() else p
        _check_no_symlink_ancestors(cand, "input_mlv")
        res = cand.resolve()
        try:
            res.relative_to(base_res)
        except ValueError as exc:
            raise ValueError("input_mlv: escapes base_dir boundary") from exc
    else:
        _check_no_symlink_ancestors(p, "input_mlv")
        res = p.resolve()
    if not res.is_file():
        raise FileNotFoundError(f"input_mlv not found: {res.name}")
    return res


def resolve_safe_output_dir(raw: str | os.PathLike[str], base_dir: Path | None = None) -> Path:
    s = _reject_unsafe_raw_path(os.fspath(raw), "output_dir")
    p = Path(s)
    if base_dir is not None:
        base_res = base_dir.resolve()
        cand = (base_res / p) if not p.is_absolute() else p
        _check_no_symlink_ancestors(cand, "output_dir")
        res = cand.resolve()
        try:
            res.relative_to(base_res)
        except ValueError as exc:
            raise ValueError("output_dir: escapes base_dir boundary") from exc
    else:
        _check_no_symlink_ancestors(p, "output_dir")
        res = p.resolve()
    if res.exists():
        if not res.is_dir():
            raise ValueError("output_dir: exists and is not a directory")
        # Guard existing destination subtree against write-through symlink escape!
        for root, dirs, files in os.walk(res, followlinks=False):
            rp = Path(root)
            for nm in dirs + files:
                if (rp / nm).is_symlink():
                    raise ValueError(f"output_dir: symlink found inside existing destination ({nm})")
    return res


def sanitize_reel_name(reel: str) -> str:
    if not isinstance(reel, str) or not _REEL_RE.match(reel):
        raise ValueError(f"Invalid reel name (must match [A-Za-z0-9_-]{{1,32}}): {reel!r}")
    return reel


# =========================================================================
# 2. Pixel Decoders: 12-bit Packed, 16-bit Uncompressed & ITU-T T.81 LJ92
# =========================================================================
def unpack_12bit_frame(raw: bytes, width: int, height: int, pitch: int) -> bytes:
    """Unpack Sony encType=0x07 12-bit packed Bayer (2 px -> 3 B LE, 16-px aligned pitch) into u16 LE."""
    if width <= 0 or height <= 0 or (width & 1) != 0 or width * height > MAX_PIXELS:
        raise ValueError(f"Invalid 12-bit Bayer geometry: {width}x{height}")
    min_row = ((width + 1) // 2) * 3
    if pitch < min_row:
        raise ValueError(f"12-bit pitch {pitch} < min row bytes {min_row}")
    if len(raw) < pitch * height:
        raise ValueError(f"12-bit payload truncated: {len(raw)} < {pitch * height}")
    out = bytearray(width * height * 2)
    out_off = 0
    pairs = width // 2
    for y in range(height):
        row_off = y * pitch
        for j in range(pairs):
            b0 = raw[row_off + j * 3]
            b1 = raw[row_off + j * 3 + 1]
            b2 = raw[row_off + j * 3 + 2]
            p0 = b0 | ((b1 & 0x0F) << 8)
            p1 = (b1 >> 4) | (b2 << 4)
            out[out_off]     = p0 & 0xFF
            out[out_off + 1] = p0 >> 8
            out[out_off + 2] = p1 & 0xFF
            out[out_off + 3] = p1 >> 8
            out_off += 4
    return bytes(out)


def unpack_16bit_frame(raw: bytes, width: int, height: int, pitch: int) -> bytes:
    """Extract 16-bit little-endian Bayer rows respecting pitch."""
    if width <= 0 or height <= 0 or width * height > MAX_PIXELS:
        raise ValueError(f"Invalid 16-bit Bayer geometry: {width}x{height}")
    row_bytes = width * 2
    if pitch < row_bytes:
        raise ValueError(f"16-bit pitch {pitch} < row bytes {row_bytes}")
    if len(raw) < pitch * height:
        raise ValueError(f"16-bit payload truncated: {len(raw)} < {pitch * height}")
    if pitch == row_bytes and len(raw) == row_bytes * height:
        return raw
    out = bytearray(row_bytes * height)
    for y in range(height):
        src_o = y * pitch
        dst_o = y * row_bytes
        out[dst_o : dst_o + row_bytes] = raw[src_o : src_o + row_bytes]
    return bytes(out)


def decode_lj92(data: bytes) -> tuple[int, int, int, bytes]:
    """Pure-Python ITU-T T.81 SOF3 12-bit 2-component Bayer Lossless JPEG-92 decoder.

    Returns (width, height, precision_bits, u16_le_bayer_bytes).
    Bit-exact inverse of rawv_lj92_encode_neon() / rawv_lj92_encode_scalar().
    """
    n = len(data)
    if n < 64 or data[0] != 0xFF or data[1] != 0xD8:
        raise ValueError("LJ92: missing SOI (FF D8)")
    pos = 2
    prec = height = comp_w = ncomp = 0
    hbits: list[int] = []
    hvals: list[int] = []
    have_sof = have_dht = have_sos = False

    while pos + 2 <= n:
        if data[pos] != 0xFF:
            raise ValueError(f"LJ92: expected 0xFF marker at {pos}")
        while pos < n and data[pos] == 0xFF:
            pos += 1
        if pos >= n:
            raise ValueError("LJ92: truncated marker")
        marker = data[pos]
        pos += 1
        if marker == 0xD9:
            break
        if pos + 2 > n:
            raise ValueError("LJ92: truncated segment length")
        seg_len = (data[pos] << 8) | data[pos + 1]
        if seg_len < 2 or pos + seg_len > n:
            raise ValueError(f"LJ92: invalid segment length {seg_len} at {pos}")
        seg = data[pos + 2 : pos + seg_len]
        pos += seg_len
        if marker == 0xC3:  # SOF3
            if len(seg) < 6:
                raise ValueError("LJ92: truncated SOF3")
            prec = seg[0]
            height = (seg[1] << 8) | seg[2]
            comp_w = (seg[3] << 8) | seg[4]
            ncomp = seg[5]
            have_sof = True
        elif marker == 0xC4:  # DHT
            if len(seg) < 17:
                raise ValueError("LJ92: truncated DHT")
            hbits = list(seg[1:17])
            nvals = sum(hbits)
            if nvals > 32 or 17 + nvals > len(seg):
                raise ValueError("LJ92: invalid DHT table count")
            hvals = list(seg[17 : 17 + nvals])
            have_dht = True
        elif marker == 0xDA:  # SOS
            have_sos = True
            break

    if not (have_sof and have_dht and have_sos):
        raise ValueError("LJ92: missing required SOF3/DHT/SOS segment")
    if prec < 8 or prec > 16 or ncomp != 2:
        raise ValueError(f"LJ92: unsupported precision={prec} ncomp={ncomp}")
    width = comp_w * 2
    if width == 0 or height == 0 or width > MAX_DIM or height > MAX_DIM or width * height > MAX_PIXELS:
        raise ValueError(f"LJ92: invalid geometry {width}x{height} (max {MAX_PIXELS} pixels)")

    # Build fast canonical Huffman lookup map: (length, code) -> ssss
    lut: dict[tuple[int, int], int] = {}
    max_len = 0
    code = 0
    idx = 0
    for length in range(1, 17):
        cnt = hbits[length - 1]
        if cnt:
            max_len = length
        for _ in range(cnt):
            lut[(length, code)] = hvals[idx]
            code += 1
            idx += 1
        code <<= 1

    # Unstuff entropy-coded bitstream (FF 00 -> FF; stop at EOI FF D9 or non-zero marker)
    unstuffed = bytearray()
    i = pos
    while i < n:
        b = data[i]
        i += 1
        if b == 0xFF:
            if i < n and data[i] == 0x00:
                unstuffed.append(0xFF)
                i += 1
            else:
                break
        else:
            unstuffed.append(b)

    acc = 0
    nbits = 0
    u_pos = 0
    u_len = len(unstuffed)

    def get_bits(k: int) -> int:
        nonlocal acc, nbits, u_pos
        while nbits < k:
            if u_pos >= u_len:
                raise ValueError("LJ92: unexpected end of entropy stream")
            acc = (acc << 8) | unstuffed[u_pos]
            u_pos += 1
            nbits += 8
        nbits -= k
        return (acc >> nbits) & ((1 << k) - 1)

    max_val = (1 << prec) - 1
    half_seed = 1 << (prec - 1)
    pixels = [0] * (width * height)

    for y in range(height):
        row_base = y * width
        if y == 0:
            p0, p1 = half_seed, half_seed
        else:
            p0 = pixels[(y - 1) * width]
            p1 = pixels[(y - 1) * width + 1]
        for j in range(comp_w):
            # Decode component 0 then component 1 (matches SOF3 2-comp Bayer interleaving)
            for c in (0, 1):
                cur = 0
                ssss = -1
                for length in range(1, max_len + 1):
                    cur = (cur << 1) | get_bits(1)
                    sym = lut.get((length, cur))
                    if sym is not None:
                        ssss = sym
                        break
                if ssss < 0 or ssss > prec:
                    raise ValueError(f"LJ92: invalid Huffman symbol ssss={ssss}")
                if ssss == 0:
                    diff = 0
                else:
                    bits = get_bits(ssss)
                    half = 1 << (ssss - 1)
                    diff = bits - ((1 << ssss) - 1) if bits < half else bits
                if c == 0:
                    px = p0 + diff
                    if px < 0 or px > max_val:
                        raise ValueError(f"LJ92: pixel out of range {px}")
                    pixels[row_base + j * 2] = px
                    p0 = px
                else:
                    px = p1 + diff
                    if px < 0 or px > max_val:
                        raise ValueError(f"LJ92: pixel out of range {px}")
                    pixels[row_base + j * 2 + 1] = px
                    p1 = px

    return width, height, prec, struct.pack(f"<{len(pixels)}H", *pixels)


# =========================================================================
# 3. MLV v2.0 Parser
# =========================================================================
@dataclass
class MlvFrame:
    frame_number: int
    timestamp_us: int
    payload: bytes


@dataclass
class MlvClip:
    guid: int = 0
    video_class: int = MLV_CLASS_RAW_UNCOMP
    audio_class: int = 0
    fps_num: int = 24000
    fps_den: int = 1001
    width: int = 0
    height: int = 0
    pitch: int = 0
    bpp: int = 12
    black_level: int = 512
    white_level: int = 4095
    cfa_pattern: int = 0x02010100  # RGGB
    color_matrix_d65: tuple[int, ...] = IMX710_CM2_D65
    info_strings: list[str] = field(default_factory=list)
    rtci: tuple[int, int, int, int, int, int] = (2026, 1, 1, 0, 0, 0)  # Y, M, D, h, m, s
    iso: int = 800
    shutter_us: int = 20833
    focal_mm: int = 0
    aperture_x100: int = 0
    lens_name: str = ""
    audio_rate: int = 0
    audio_bits: int = 0
    audio_ch: int = 0
    frames: list[MlvFrame] = field(default_factory=list)

    @property
    def is_lj92(self) -> bool:
        return bool(self.video_class & MLV_CLASS_FLAG_LJ92)


def parse_mlv(path: Path) -> MlvClip:
    st = path.stat()
    if st.st_size > MAX_MLV_BYTES:
        raise ValueError(f"MLV exceeds max file size ({MAX_MLV_BYTES} bytes): {path.name}")
    with path.open("rb") as fh:
        buf = fh.read(MAX_MLV_BYTES + 1)
    if len(buf) > MAX_MLV_BYTES:
        raise ValueError(f"MLV exceeds max file size ({MAX_MLV_BYTES} bytes): {path.name}")
    n = len(buf)
    if n < 52 or buf[:4] != b"MLVI":
        raise ValueError(f"Not a valid MLV v2.0 file (missing MLVI header): {path.name}")
    clip = MlvClip()
    pos = 0
    have_mlvi = False
    have_rawi = False

    while pos + 8 <= n:
        tag = buf[pos : pos + 4]
        blk_sz, = struct.unpack_from("<I", buf, pos + 4)
        if blk_sz < 16 or blk_sz > MAX_BLOCK_BYTES or pos + blk_sz > n:
            raise ValueError(f"MLV corrupt block {tag!r} at offset {pos}: size={blk_sz}, file_size={n}")
        blk = buf[pos : pos + blk_sz]
        pos += blk_sz

        if tag == b"MLVI":
            if blk_sz < 52:
                raise ValueError("MLVI block too small")
            ver = blk[8:12]
            if ver != b"v2.0":
                raise ValueError(f"Unsupported MLV version: {ver!r}")
            clip.guid, = struct.unpack_from("<Q", blk, 16)
            clip.video_class, clip.audio_class = struct.unpack_from("<HH", blk, 32)
            clip.fps_num, clip.fps_den = struct.unpack_from("<II", blk, 44)
            if clip.fps_den == 0 or clip.fps_num == 0:
                clip.fps_num, clip.fps_den = 24000, 1001
            have_mlvi = True
        elif tag == b"RAWI":
            if blk_sz < 164:
                raise ValueError("RAWI block too small")
            w16, h16 = struct.unpack_from("<HH", blk, 16)
            w32, h32, pitch, _fsize, bpp, black, white = struct.unpack_from("<7I", blk, 24)
            clip.width = w32 or w16
            clip.height = h32 or h16
            clip.pitch = pitch
            clip.bpp = bpp
            clip.black_level = black
            clip.white_level = white
            clip.cfa_pattern, = struct.unpack_from("<I", blk, 76)
            if (
                clip.width == 0
                or clip.height == 0
                or clip.width > MAX_DIM
                or clip.height > MAX_DIM
                or clip.width * clip.height > MAX_PIXELS
            ):
                raise ValueError(f"RAWI invalid geometry {clip.width}x{clip.height}")
            if (clip.width & 1) != 0 or (clip.height & 1) != 0:
                raise ValueError(f"RAWI non-even Bayer geometry {clip.width}x{clip.height}")
            cm = []
            for i in range(9):
                num, den = struct.unpack_from("<ii", blk, 84 + i * 8)
                cm.append(num if den == 10000 else int(round((num * 10000) / den)) if den else IMX710_CM2_D65[i])
            if any(cm):
                clip.color_matrix_d65 = tuple(cm)
            have_rawi = True
        elif tag == b"VIDF":
            if blk_sz < 32:
                raise ValueError("VIDF block too small")
            if len(clip.frames) >= MAX_FRAMES:
                raise ValueError(f"MLV exceeds max frames {MAX_FRAMES}")
            ts_us, = struct.unpack_from("<Q", blk, 8)
            frame_num, = struct.unpack_from("<I", blk, 16)
            frame_space, = struct.unpack_from("<H", blk, 26)
            pay_off = 32 + frame_space
            if pay_off > blk_sz:
                raise ValueError(f"VIDF invalid frameSpace {frame_space}")
            clip.frames.append(MlvFrame(frame_num, ts_us, blk[pay_off:]))
        elif tag == b"WAVI" and blk_sz >= 32:
            _fmt, ch, rate, _br, _ba, bits = struct.unpack_from("<HHIIHH", blk, 16)
            clip.audio_ch, clip.audio_rate, clip.audio_bits = ch, rate, bits
        elif tag == b"INFO" and blk_sz > 16:
            s = blk[16:].split(b"\x00", 1)[0].decode("utf-8", "replace").strip()
            if s:
                clip.info_strings.append(s)
        elif tag == b"RTCI" and blk_sz >= 28:
            sec, mn, hr, mday, mon0, yr1900 = struct.unpack_from("<6H", blk, 16)
            clip.rtci = (
                1900 + yr1900 if yr1900 < 500 else yr1900,
                max(1, min(12, mon0 + 1)),
                max(1, min(31, mday or 1)),
                hr % 24, mn % 60, sec % 60,
            )
        elif tag == b"EXPO" and blk_sz >= 40:
            clip.iso, = struct.unpack_from("<I", blk, 20)
            clip.shutter_us, = struct.unpack_from("<Q", blk, 32)
        elif tag == b"LENS" and blk_sz >= 72:
            clip.focal_mm, = struct.unpack_from("<H", blk, 16)
            clip.aperture_x100, = struct.unpack_from("<H", blk, 20)
            clip.lens_name = blk[40:72].split(b"\x00", 1)[0].decode("ascii", "replace").strip()

    if not have_mlvi or not have_rawi:
        raise ValueError("MLV missing required MLVI or RAWI header block")
    return clip


# =========================================================================
# 4. CinemaDNG 1.4 31-Tag Writer & Strict Validator
# =========================================================================
def _bcd(val: int) -> int:
    return (((val // 10) % 10) << 4) | (val % 10)


def encode_smpte_timecode(hour: int, minute: int, second: int, frame: int,
                          fps_int: int = 24, drop_frame: bool = False) -> bytes:
    """Encode 8-byte SMPTE 12M TimeCodes tag (TIFF/EP 51043 / 0xC763)."""
    total_frames = ((hour * 3600 + minute * 60 + second) * fps_int) + frame
    f = total_frames % fps_int
    tot_s = total_frames // fps_int
    s = tot_s % 60
    tot_m = tot_s // 60
    m = tot_m % 60
    h = (tot_m // 60) % 24
    b0 = _bcd(f) | (0x40 if drop_frame else 0x00)
    b1 = _bcd(s)
    b2 = _bcd(m)
    b3 = _bcd(h)
    return bytes([b0, b1, b2, b3, 0, 0, 0, 0])


def _cfa_bytes(cfa_u32: int) -> bytes:
    return bytes([
        cfa_u32 & 0xFF,
        (cfa_u32 >> 8) & 0xFF,
        (cfa_u32 >> 16) & 0xFF,
        (cfa_u32 >> 24) & 0xFF,
    ])


def build_cinemadng_bytes(
    pixels_u16_le: bytes,
    width: int,
    height: int,
    black_level: int = 512,
    white_level: int = 4095,
    cfa_pattern: int = 0x02010100,
    cm1_stda: tuple[int, ...] = IMX710_CM1_STDA,
    cm2_d65: tuple[int, ...] = IMX710_CM2_D65,
    fps_num: int = 24000,
    fps_den: int = 1001,
    timecode_bytes: bytes | None = None,
    reel_name: str = "A001R001",
    datetime_str: str = "2026:12:24 00:00:00",
    software_str: str = "ILCE-7CM2 Wave 34 Path A MLV->CinemaDNG 1.4",
) -> bytes:
    """Build a complete DaVinci Resolve-ready CinemaDNG 1.4 file with 31 strictly sorted IFD0 tags."""
    expected_bytes = width * height * 2
    if len(pixels_u16_le) != expected_bytes:
        raise ValueError(f"Pixel buffer size {len(pixels_u16_le)} != {expected_bytes}")
    sanitize_reel_name(reel_name)
    tc = timecode_bytes if timecode_bytes is not None else encode_smpte_timecode(0, 0, 0, 0)
    if len(tc) != 8:
        raise ValueError("SMPTE TimeCodes must be exactly 8 bytes")

    # TIFF field types: 1=BYTE, 2=ASCII, 3=SHORT, 4=LONG, 5=RATIONAL, 10=SRATIONAL
    def asc(s: str) -> bytes:
        return s.encode("ascii", "replace") + b"\x00"

    def srats(vals: tuple[int, ...], den: int = 10000) -> bytes:
        return b"".join(struct.pack("<ii", int(v), int(den)) for v in vals)

    def rats(pairs: tuple[tuple[int, int], ...]) -> bytes:
        return b"".join(struct.pack("<II", int(n), int(d)) for n, d in pairs)

    # 31 IFD0 tags (StripOffsets patched once exact header/value layout is known)
    raw_entries: list[tuple[int, int, int, bytes]] = [
        (254,   4, 1,  struct.pack("<I", 0)),                         # NewSubfileType = full-res
        (256,   4, 1,  struct.pack("<I", width)),                     # ImageWidth
        (257,   4, 1,  struct.pack("<I", height)),                    # ImageLength
        (258,   3, 1,  struct.pack("<H", 16)),                        # BitsPerSample = 16
        (259,   3, 1,  struct.pack("<H", 1)),                         # Compression = Uncompressed
        (262,   3, 1,  struct.pack("<H", 32803)),                     # PhotometricInterpretation = CFA
        (271,   2, 5,  asc("SONY")),                                  # Make
        (272,   2, 10, asc("ILCE-7CM2")),                             # Model
        (273,   4, 1,  struct.pack("<I", 0)),                         # StripOffsets (patched below)
        (274,   3, 1,  struct.pack("<H", 1)),                         # Orientation = TopLeft
        (277,   3, 1,  struct.pack("<H", 1)),                         # SamplesPerPixel = 1
        (278,   4, 1,  struct.pack("<I", height)),                    # RowsPerStrip = height
        (279,   4, 1,  struct.pack("<I", expected_bytes)),            # StripByteCounts
        (305,   2, len(asc(software_str)), asc(software_str)),        # Software
        (306,   2, len(asc(datetime_str)), asc(datetime_str)),        # DateTime
        (33421, 3, 2,  struct.pack("<HH", 2, 2)),                     # CFARepeatPatternDim = 2x2
        (33422, 1, 4,  _cfa_bytes(cfa_pattern)),                      # CFAPattern = RGGB
        (50706, 1, 4,  bytes([1, 4, 0, 0])),                          # DNGVersion = 1.4.0.0
        (50707, 1, 4,  bytes([1, 4, 0, 0])),                          # DNGBackwardVersion = 1.4.0.0
        (50708, 2, 15, asc("Sony ILCE-7CM2")),                        # UniqueCameraModel
        (50714, 4, 1,  struct.pack("<I", black_level)),               # BlackLevel
        (50717, 4, 1,  struct.pack("<I", white_level)),               # WhiteLevel
        (50721, 10, 9, srats(cm1_stda, 10000)),                       # ColorMatrix1 (StdA)
        (50722, 10, 9, srats(cm2_d65, 10000)),                        # ColorMatrix2 (D65)
        (50728, 5, 3,  rats(IMX710_AS_SHOT_NEUTRAL)),                 # AsShotNeutral
        (50730, 10, 1, struct.pack("<ii", 0, 100)),                   # BaselineExposure = 0.0 EV
        (50778, 3, 1,  struct.pack("<H", 17)),                        # CalibrationIlluminant1 = StdA
        (50779, 3, 1,  struct.pack("<H", 21)),                        # CalibrationIlluminant2 = D65
        (51043, 1, 8,  tc),                                           # TimeCodes (SMPTE 12M BCD)
        (51044, 10, 1, struct.pack("<ii", int(fps_num), int(fps_den))),  # FrameRate
        (51081, 2, len(asc(reel_name)), asc(reel_name)),              # ReelName
    ]
    assert len(raw_entries) == 31
    assert [t[0] for t in raw_entries] == list(REQUIRED_DNG_TAGS)

    ifd_off = 8
    ifd_size = 2 + len(raw_entries) * 12 + 4
    val_cursor = ifd_off + ifd_size
    if val_cursor & 3:
        val_cursor += 4 - (val_cursor & 3)

    # First pass: compute out-of-line value area size so StripOffsets is exact
    ext_blob = bytearray()
    val_offsets: dict[int, int] = {}
    for tag, _ft, _cnt, payload in raw_entries:
        if len(payload) > 4:
            if len(ext_blob) & 3:
                ext_blob.extend(b"\x00" * (4 - (len(ext_blob) & 3)))
            val_offsets[tag] = val_cursor + len(ext_blob)
            ext_blob.extend(payload)

    strip_off = val_cursor + len(ext_blob)
    if strip_off & 15:
        pad_strip = 16 - (strip_off & 15)
        ext_blob.extend(b"\x00" * pad_strip)
        strip_off += pad_strip

    out = bytearray()
    out.extend(struct.pack("<2sHI", b"II", 42, ifd_off))
    out.extend(struct.pack("<H", len(raw_entries)))
    for tag, ftype, cnt, payload in raw_entries:
        if tag == 273:
            payload = struct.pack("<I", strip_off)
        if len(payload) <= 4:
            val_field = payload + b"\x00" * (4 - len(payload))
            out.extend(struct.pack("<HHI", tag, ftype, cnt))
            out.extend(val_field)
        else:
            out.extend(struct.pack("<HHII", tag, ftype, cnt, val_offsets[tag]))
    out.extend(struct.pack("<I", 0))  # next IFD = 0
    if len(out) < val_cursor:
        out.extend(b"\x00" * (val_cursor - len(out)))
    out.extend(ext_blob)
    assert len(out) == strip_off
    out.extend(pixels_u16_le)
    return bytes(out)


def validate_cinemadng_file(path: Path) -> dict:
    """Strictly validate a CinemaDNG 1.4 file (TIFF header, sorted 31 tags, DNG 1.4 invariants, strip bounds)."""
    buf = path.read_bytes()
    n = len(buf)
    if n < 64 or buf[:2] != b"II":
        raise ValueError(f"{path.name}: not little-endian TIFF")
    magic, ifd_off = struct.unpack_from("<HI", buf, 2)
    if magic != 42 or ifd_off + 2 > n:
        raise ValueError(f"{path.name}: invalid TIFF magic/IFD offset")
    count, = struct.unpack_from("<H", buf, ifd_off)
    if ifd_off + 2 + count * 12 + 4 > n:
        raise ValueError(f"{path.name}: truncated IFD0")

    type_sizes = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 7: 1, 10: 8}
    tags_seen: list[int] = []
    tags_map: dict[int, tuple[int, int, bytes]] = {}
    for i in range(count):
        e_off = ifd_off + 2 + i * 12
        tag, ftype, cnt = struct.unpack_from("<HHI", buf, e_off)
        ts = type_sizes.get(ftype)
        if ts is None:
            raise ValueError(f"{path.name}: unsupported TIFF type {ftype} on tag {tag}")
        tot = cnt * ts
        if tot <= 4:
            val_bytes = buf[e_off + 8 : e_off + 8 + tot]
        else:
            voff, = struct.unpack_from("<I", buf, e_off + 8)
            if voff + tot > n:
                raise ValueError(f"{path.name}: tag {tag} value out of bounds")
            val_bytes = buf[voff : voff + tot]
        if tags_seen and tag <= tags_seen[-1]:
            raise ValueError(f"{path.name}: IFD0 tags NOT strictly ascending ({tags_seen[-1]} -> {tag})")
        tags_seen.append(tag)
        tags_map[tag] = (ftype, cnt, val_bytes)

    missing = [t for t in REQUIRED_DNG_TAGS if t not in tags_map]
    if missing:
        raise ValueError(f"{path.name}: missing required CinemaDNG 1.4 tags: {missing}")

    def _unpack_tag(tid: int, allowed_types: tuple[int, ...], expected_len: int, fmt: str) -> tuple:
        ft, _cnt, raw_b = tags_map[tid]
        if ft not in allowed_types or len(raw_b) != expected_len:
            raise ValueError(f"{path.name}: tag {tid} invalid TIFF type {ft} or length {len(raw_b)} != {expected_len}")
        return struct.unpack(fmt, raw_b)

    def _unpack_int_scalar(tid: int) -> int:
        ft, cnt, raw_b = tags_map[tid]
        if cnt != 1:
            raise ValueError(f"{path.name}: tag {tid} expected count=1, got {cnt}")
        if ft == 4 and len(raw_b) == 4:
            return int(struct.unpack("<I", raw_b)[0])
        if ft == 3 and len(raw_b) == 2:
            return int(struct.unpack("<H", raw_b)[0])
        raise ValueError(f"{path.name}: tag {tid} expected SHORT/LONG scalar, got type={ft} len={len(raw_b)}")

    w = _unpack_int_scalar(256)
    h = _unpack_int_scalar(257)
    if w == 0 or h == 0 or w > MAX_DIM or h > MAX_DIM or w * h > MAX_PIXELS:
        raise ValueError(f"{path.name}: invalid DNG geometry {w}x{h}")
    bps, = _unpack_tag(258, (3,), 2, "<H")
    comp, = _unpack_tag(259, (3,), 2, "<H")
    photo, = _unpack_tag(262, (3,), 2, "<H")
    soff = _unpack_int_scalar(273)
    sbc = _unpack_int_scalar(279)
    if tags_map[50706][0] != 1 or len(tags_map[50706][2]) != 4:
        raise ValueError(f"{path.name}: invalid DNGVersion tag type/length")
    dng_ver = tuple(tags_map[50706][2])
    cfa_dim = _unpack_tag(33421, (3,), 4, "<HH")
    if tags_map[33422][0] != 1 or len(tags_map[33422][2]) != 4:
        raise ValueError(f"{path.name}: invalid CFAPattern tag type/length")
    cfa_pat = tuple(tags_map[33422][2])
    fps_n, fps_d = _unpack_tag(51044, (10,), 8, "<ii")
    if tags_map[51081][0] != 2 or not tags_map[51081][2]:
        raise ValueError(f"{path.name}: invalid ReelName tag type/length")
    try:
        reel = tags_map[51081][2].rstrip(b"\x00").decode("ascii")
    except UnicodeDecodeError as exc:
        raise ValueError(f"{path.name}: ReelName not valid ASCII") from exc
    if tags_map[51043][0] != 1 or len(tags_map[51043][2]) != 8:
        raise ValueError(f"{path.name}: invalid TimeCodes tag type/length")
    tc = tags_map[51043][2]

    if dng_ver != (1, 4, 0, 0):
        raise ValueError(f"{path.name}: DNGVersion {dng_ver} != (1,4,0,0)")
    if bps != 16 or comp != 1 or photo != 32803:
        raise ValueError(f"{path.name}: invalid CFA/encoding bps={bps} comp={comp} photo={photo}")
    if cfa_dim != (2, 2) or cfa_pat != (0, 1, 1, 2):
        raise ValueError(f"{path.name}: invalid CFA pattern {cfa_dim} {cfa_pat}")
    if sbc != w * h * 2 or soff + sbc > n:
        raise ValueError(f"{path.name}: strip bounds invalid soff={soff} sbc={sbc} size={n}")
    if fps_n <= 0 or fps_d <= 0:
        raise ValueError(f"{path.name}: invalid FrameRate {fps_n}/{fps_d}")
    if len(tc) != 8:
        raise ValueError(f"{path.name}: invalid TimeCodes length {len(tc)}")

    return {
        "file": path.name,
        "tag_count": count,
        "width": w,
        "height": h,
        "dng_version": "1.4.0.0",
        "fps": [fps_n, fps_d],
        "reel": reel,
        "timecode_hex": tc.hex(),
        "strip_offset": soff,
        "strip_bytes": sbc,
    }


def convert_mlv_to_cinemadng(
    input_mlv: str | os.PathLike[str],
    output_dir: str | os.PathLike[str],
    reel_name: str | None = None,
    base_dir: Path | None = None,
    validate: bool = True,
) -> dict:
    """Convert an .MLV v2.0 clip to a CinemaDNG 1.4 sequence + JSON sidecar."""
    in_path = resolve_safe_input_file(input_mlv, base_dir=base_dir)
    out_path = resolve_safe_output_dir(output_dir, base_dir=base_dir)
    reel = sanitize_reel_name(reel_name or re.sub(r"[^A-Za-z0-9_-]", "_", in_path.stem)[:32] or "RAWV0001")

    clip = parse_mlv(in_path)
    if not clip.frames:
        raise ValueError(f"MLV clip contains 0 VIDF video frames: {in_path.name}")

    out_path.mkdir(parents=True, exist_ok=True)
    y, mo, d, hr, mn, sc = clip.rtci
    dt_str = f"{y:04d}:{mo:02d}:{d:02d} {hr:02d}:{mn:02d}:{sc:02d}"
    fps_int = max(1, int(round(clip.fps_num / clip.fps_den)))
    drop_frame = (clip.fps_num == 30000 and clip.fps_den == 1001)

    encoding_label = "lj92" if clip.is_lj92 else f"{clip.bpp}bit_uncompressed"
    frame_records = []

    for idx, fr in enumerate(clip.frames):
        if clip.is_lj92:
            dw, dh, _prec, px_bytes = decode_lj92(fr.payload)
            if dw != clip.width or dh != clip.height:
                raise ValueError(f"Frame {idx} LJ92 dims {dw}x{dh} != RAWI {clip.width}x{clip.height}")
        elif clip.bpp == 12:
            px_bytes = unpack_12bit_frame(fr.payload, clip.width, clip.height, clip.pitch)
        elif clip.bpp == 16:
            px_bytes = unpack_16bit_frame(fr.payload, clip.width, clip.height, clip.pitch)
        else:
            raise ValueError(f"Unsupported RAWI bpp={clip.bpp}")

        tc_bytes = encode_smpte_timecode(hr, mn, sc, idx, fps_int=fps_int, drop_frame=drop_frame)
        dng_bytes = build_cinemadng_bytes(
            pixels_u16_le=px_bytes,
            width=clip.width,
            height=clip.height,
            black_level=clip.black_level,
            white_level=clip.white_level,
            cfa_pattern=clip.cfa_pattern,
            cm1_stda=IMX710_CM1_STDA,
            cm2_d65=clip.color_matrix_d65,
            fps_num=clip.fps_num,
            fps_den=clip.fps_den,
            timecode_bytes=tc_bytes,
            reel_name=reel,
            datetime_str=dt_str,
        )
        fname = f"{reel}_{idx:06d}.dng"
        dst_file = out_path / fname
        if dst_file.is_symlink():
            raise ValueError(f"Refusing to overwrite symlink: {fname}")
        dst_file.write_bytes(dng_bytes)
        if validate:
            validate_cinemadng_file(dst_file)
        frame_records.append({
            "index": idx,
            "frame_number": fr.frame_number,
            "file": fname,
            "bytes": len(dng_bytes),
            "sha256": hashlib.sha256(dng_bytes).hexdigest(),
            "timecode_hex": tc_bytes.hex(),
        })

    sidecar = {
        "schema": "wave34-cinemadng-1.4-sidecar-v1",
        "camera": "Sony ILCE-7CM2",
        "sensor": "IMX710",
        "reel": reel,
        "source_mlv": in_path.name,
        "guid_hex": f"0x{clip.guid:016x}",
        "encoding": encoding_label,
        "width": clip.width,
        "height": clip.height,
        "bpp": clip.bpp,
        "black_level": clip.black_level,
        "white_level": clip.white_level,
        "fps_num": clip.fps_num,
        "fps_den": clip.fps_den,
        "datetime": dt_str,
        "iso": clip.iso,
        "shutter_us": clip.shutter_us,
        "focal_mm": clip.focal_mm,
        "aperture_x100": clip.aperture_x100,
        "lens": clip.lens_name,
        "info": clip.info_strings,
        "audio": {"rate": clip.audio_rate, "bits": clip.audio_bits, "channels": clip.audio_ch},
        "dng_tag_count": len(REQUIRED_DNG_TAGS),
        "frame_count": len(frame_records),
        "frames": frame_records,
    }
    sidecar_path = out_path / f"{reel}_sidecar.json"
    if sidecar_path.is_symlink():
        raise ValueError(f"Refusing to overwrite symlink: {sidecar_path.name}")
    sidecar_path.write_text(json.dumps(sidecar, indent=2) + "\n", encoding="utf-8")
    return sidecar


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Wave 34 Path A: .MLV v2.0 -> CinemaDNG 1.4 Converter & Validator")
    ap.add_argument("input", help="Input .MLV file (or .DNG file/directory when using --validate)")
    ap.add_argument("-o", "--output", help="Output directory for CinemaDNG 1.4 sequence + JSON sidecar")
    ap.add_argument("--reel", help="ReelName (^[A-Za-z0-9_-]{1,32}$)")
    ap.add_argument("--validate", action="store_true", help="Validate existing CinemaDNG 1.4 file or directory")
    args = ap.parse_args(argv)

    if args.validate:
        p = Path(_reject_unsafe_raw_path(args.input, "validate_target"))
        _check_no_symlink_ancestors(p, "validate_target")
        p = p.resolve()
        if p.is_file():
            rep = validate_cinemadng_file(p)
            print(json.dumps(rep, indent=2))
            return 0
        if p.is_dir():
            dngs = []
            for d in sorted(p.glob("*.dng")):
                if _is_symlink_or_junction(d):
                    continue
                try:
                    rd = d.resolve(strict=True)
                except OSError:
                    continue
                if not rd.is_relative_to(p) or not rd.is_file():
                    continue
                dngs.append(rd)
            if not dngs:
                raise FileNotFoundError("No .dng files found in directory")
            reps = [validate_cinemadng_file(d) for d in dngs]
            print(json.dumps({"validated_frames": len(reps), "first": reps[0], "last": reps[-1]}, indent=2))
            return 0
        raise FileNotFoundError(f"Validation target not found: {p.name}")

    if not args.output:
        ap.error("--output is required when converting .MLV -> CinemaDNG 1.4")
    res = convert_mlv_to_cinemadng(args.input, args.output, reel_name=args.reel, validate=True)
    print(f"Converted {res['frame_count']} frames ({res['width']}x{res['height']} {res['encoding']}) -> reel {res['reel']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
