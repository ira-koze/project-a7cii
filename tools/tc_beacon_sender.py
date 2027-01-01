#!/usr/bin/env python3
"""Studio Timecode Beacon & SMPTE 12M LTC .WAV Generator (`tc_beacon_sender.py`)

Companion host utility for Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync
(`tc_jamsync_c2_v1`, Sony ILCE-7CM2 / a7C II, Ver. 2.01).

Pure Python 3 standard library (zero third-party dependencies):
  1. Wi-Fi / LAN Multi-Camera UDP Timecode Beacon (`TCJ1`, UDP :9042):
     - Exact 32-byte big-endian wire format matching `tools/src/tc_jamsync_core.h`
     - IEEE 802.3 CRC-32, monotonic sequence counter, latency compensation
       (0..500 ms), DF/NDF & Free-Run/Rec-Run flags, and strict LAN-only IPv4
       destination validation (RFC1918, link-local 169.254/16, loopback 127/8,
       and LAN broadcast).
  2. Standard 48 kHz 16-bit SMPTE 12M Bi-Phase Mark `.WAV` LTC Generator:
     - Generates broadcast-grade 23.976 / 24 / 25 / 29.97 NDF / 29.97 DF / 30 fps
       LTC audio files with exact rational timing, `0xBFFC` sync word, SMPTE/EBU
       bi-phase polarity correction bit, and ~42 us anti-ringing edge shaping.
     - Play directly from any phone, laptop, or audio interface into the a7C II
       3.5 mm mic jack for 2-second Jam-and-Unplug!

Examples:
  # Broadcast live Time-of-Day at 23.976 fps to a single camera on studio Wi-Fi:
  python3 -B tools/tc_beacon_sender.py --target 192.168.1.50 --fps 23.976 --tod

  # Jam three cameras simultaneously from 14:22:08:00 at 29.97 DF with 12 ms Wi-Fi comp:
  python3 -B tools/tc_beacon_sender.py --target 192.168.1.50 --target 192.168.1.51 \
      --target 192.168.1.52 --fps 29.97df --start-tc 14:22:08;00 --latency-ms 12 --beep

  # Export a 15-second 23.976 fps SMPTE 12M LTC .WAV file for 3.5 mm jack jam-sync:
  python3 -B tools/tc_beacon_sender.py --export-ltc-wav ltc_23976.wav \
      --fps 23.976 --start-tc 14:22:08:11 --duration 15 --level-db -9
"""
from __future__ import annotations

import argparse
import hmac
import ipaddress
import math
import socket
import struct
import sys
import time
import wave
import zlib
from dataclasses import dataclass
from typing import Dict, List, Optional, Sequence, Tuple

sys.dont_write_bytecode = True

# =============================================================================
# Wire & SMPTE 12M Protocol Constants (byte-exact match to tc_jamsync_core.h)
# =============================================================================

TCJ_UDP_PORT = 9042
TCJ_PKT_BYTES = 32
TCJ_SYNC_PKT_BYTES = 36
TCJ_PKT_MAGIC = b"TCJ1"
TCJ_PKT_VERSION = 1
TCJ_PKT_MAX_LATENCY_MS = 500

# Wave 54: Backwards-compatible TCJ1 command byte (byte 7; legacy beacons use 0)
TCJ_CMD_TC_BEACON = 0
TCJ_CMD_SYNC_REC_START = 1
TCJ_CMD_SYNC_REC_STOP = 2
TCJ_DEFAULT_SYNC_PIN = 7201
TCJ_SYNC_PIN_MIN = 1
TCJ_SYNC_PIN_MAX = 99_999_999

TCJ_PKT_F_DROP_FRAME = 1 << 0
TCJ_PKT_F_FREE_RUN = 1 << 1
TCJ_PKT_F_FORCE_JAM = 1 << 2
TCJ_PKT_F_TONE_BEEP = 1 << 3

TCJ_FPS_23976 = 0
TCJ_FPS_24 = 1
TCJ_FPS_25 = 2
TCJ_FPS_2997_NDF = 3
TCJ_FPS_2997_DF = 4
TCJ_FPS_30 = 5
TCJ_FPS_COUNT = 6

LTC_SYNC_WORD = 0xBFFC
LTC_SAMPLE_RATE_DEFAULT = 48000


@dataclass(frozen=True)
class FpsSpec:
    code: int
    name: str
    num: int
    den: int
    nominal: int
    is_df: bool


FPS_SPECS: Dict[int, FpsSpec] = {
    TCJ_FPS_23976: FpsSpec(TCJ_FPS_23976, "23.976", 24000, 1001, 24, False),
    TCJ_FPS_24: FpsSpec(TCJ_FPS_24, "24", 24, 1, 24, False),
    TCJ_FPS_25: FpsSpec(TCJ_FPS_25, "25", 25, 1, 25, False),
    TCJ_FPS_2997_NDF: FpsSpec(TCJ_FPS_2997_NDF, "29.97ndf", 30000, 1001, 30, False),
    TCJ_FPS_2997_DF: FpsSpec(TCJ_FPS_2997_DF, "29.97df", 30000, 1001, 30, True),
    TCJ_FPS_30: FpsSpec(TCJ_FPS_30, "30", 30, 1, 30, False),
}

FPS_ALIASES: Dict[str, int] = {
    "23.976": TCJ_FPS_23976,
    "23.98": TCJ_FPS_23976,
    "23976": TCJ_FPS_23976,
    "24": TCJ_FPS_24,
    "24.0": TCJ_FPS_24,
    "24.00": TCJ_FPS_24,
    "25": TCJ_FPS_25,
    "25.0": TCJ_FPS_25,
    "25.00": TCJ_FPS_25,
    "29.97": TCJ_FPS_2997_NDF,
    "29.97ndf": TCJ_FPS_2997_NDF,
    "29.97-ndf": TCJ_FPS_2997_NDF,
    "2997ndf": TCJ_FPS_2997_NDF,
    "29.97df": TCJ_FPS_2997_DF,
    "29.97-df": TCJ_FPS_2997_DF,
    "2997df": TCJ_FPS_2997_DF,
    "30": TCJ_FPS_30,
    "30.0": TCJ_FPS_30,
    "30.00": TCJ_FPS_30,
}


@dataclass(frozen=True)
class Timecode:
    hh: int
    mm: int
    ss: int
    ff: int
    fps_code: int
    drop_frame: bool = False

    def formatted(self) -> str:
        sep = ";" if (self.drop_frame or self.fps_code == TCJ_FPS_2997_DF) else ":"
        return f"{self.hh:02d}:{self.mm:02d}:{self.ss:02d}{sep}{self.ff:02d}"


# =============================================================================
# Exact Pure-Integer SMPTE 12M Timecode Arithmetic
# =============================================================================

def parse_fps(value: str) -> int:
    key = value.strip().lower().replace(" ", "")
    if key not in FPS_ALIASES:
        raise ValueError(
            f"Unsupported fps '{value}'. Choose from: "
            "23.976, 24, 25, 29.97ndf, 29.97df, 30"
        )
    return FPS_ALIASES[key]


def tc_is_valid(tc: Timecode) -> bool:
    if tc.fps_code not in FPS_SPECS:
        return False
    spec = FPS_SPECS[tc.fps_code]
    if not (0 <= tc.hh <= 23 and 0 <= tc.mm <= 59 and 0 <= tc.ss <= 59):
        return False
    if not (0 <= tc.ff < spec.nominal):
        return False
    is_df = tc.drop_frame or spec.is_df
    if is_df and spec.nominal != 30:
        return False
    if is_df and tc.ss == 0 and (tc.mm % 10) != 0 and tc.ff < 2:
        return False
    return True


def tc_day_frames(fps_code: int, drop_frame: Optional[bool] = None) -> int:
    spec = FPS_SPECS[fps_code]
    is_df = spec.is_df if drop_frame is None else (drop_frame or spec.is_df)
    if is_df:
        # 24h * 60m = 1440m; 1440 - 144 = 1296 non-10th minutes drop 2 frames each
        return 24 * 60 * 60 * 30 - 2 * 1296  # 2,589,408
    return 24 * 3600 * spec.nominal


def tc_to_frames(tc: Timecode) -> int:
    if not tc_is_valid(tc):
        raise ValueError(f"Invalid SMPTE timecode: {tc}")
    spec = FPS_SPECS[tc.fps_code]
    is_df = tc.drop_frame or spec.is_df
    total_min = tc.hh * 60 + tc.mm
    if is_df:
        dropped = 2 * (total_min - (total_min // 10))
        return ((total_min * 60 + tc.ss) * 30 + tc.ff) - dropped
    return (total_min * 60 + tc.ss) * spec.nominal + tc.ff


def frames_to_tc(total_frames: int, fps_code: int, drop_frame: Optional[bool] = None) -> Timecode:
    spec = FPS_SPECS[fps_code]
    is_df = spec.is_df if drop_frame is None else (drop_frame or spec.is_df)
    day = tc_day_frames(fps_code, is_df)
    f = total_frames % day
    if is_df:
        # 10-minute block = 17982 frames; 1st min = 1800, mins 1..9 = 1798 each
        d10 = f // 17982
        rem = f % 17982
        extra_min = 0
        if rem >= 1800:
            extra_min = 1 + (rem - 1800) // 1798
        total_min = d10 * 10 + extra_min
        dropped = 2 * (total_min - (total_min // 10))
        adj = f + dropped
        ff = adj % 30
        s_all = adj // 30
        ss = s_all % 60
        m_all = s_all // 60
        mm = m_all % 60
        hh = (m_all // 60) % 24
        return Timecode(hh, mm, ss, ff, fps_code, True)

    nom = spec.nominal
    ff = f % nom
    s_all = f // nom
    ss = s_all % 60
    m_all = s_all // 60
    mm = m_all % 60
    hh = (m_all // 60) % 24
    return Timecode(hh, mm, ss, ff, fps_code, False)


def tc_increment(tc: Timecode) -> Timecode:
    return frames_to_tc(tc_to_frames(tc) + 1, tc.fps_code, tc.drop_frame)


def tc_add_frames(tc: Timecode, delta: int) -> Timecode:
    return frames_to_tc(tc_to_frames(tc) + delta, tc.fps_code, tc.drop_frame)


def parse_tc(text: str, fps_code: int) -> Timecode:
    s = text.strip()
    is_df_sep = ";" in s
    parts = s.replace(";", ":").split(":")
    if len(parts) != 4:
        raise ValueError(f"Expected HH:MM:SS:FF or HH:MM:SS;FF, got '{text}'")
    hh, mm, ss, ff = (int(p) for p in parts)
    spec = FPS_SPECS[fps_code]
    drop_frame = spec.is_df or is_df_sep
    if drop_frame and fps_code == TCJ_FPS_2997_NDF:
        fps_code = TCJ_FPS_2997_DF
    tc = Timecode(hh, mm, ss, ff, fps_code, drop_frame)
    if not tc_is_valid(tc):
        raise ValueError(f"Out-of-range or skipped DF timecode '{text}' for {spec.name}")
    return tc


def tc_from_tod(
    fps_code: int,
    epoch_ns: Optional[int] = None,
    use_utc: bool = False,
) -> Tuple[Timecode, int, int]:
    """Compute Free-Run Time-of-Day Timecode + subframe_us + tx_epoch_s."""
    if epoch_ns is None:
        epoch_ns = time.time_ns()
    epoch_s = epoch_ns // 1_000_000_000
    sub_ns = epoch_ns % 1_000_000_000
    tm = time.gmtime(epoch_s) if use_utc else time.localtime(epoch_s)
    spec = FPS_SPECS[fps_code]

    sec_of_day = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec
    if spec.is_df:
        # Exact elapsed frames since midnight at 30000/1001 fps
        day_ns = sec_of_day * 1_000_000_000 + sub_ns
        num_prod = day_ns * spec.num
        den_prod = 1_000_000_000 * spec.den
        total_frames = num_prod // den_prod
        rem = num_prod % den_prod
        subframe_us = (rem * 1_000_000) // (spec.num * 1_000_000_000)
        tc = frames_to_tc(total_frames, fps_code, True)
        return tc, int(subframe_us), int(epoch_s)

    # NDF / integer rates: map sub-second directly to 0..nominal-1 frames
    ff = (sub_ns * spec.nominal) // 1_000_000_000
    if ff >= spec.nominal:
        ff = spec.nominal - 1
    frame_start_ns = (ff * 1_000_000_000) // spec.nominal
    subframe_us = (sub_ns - frame_start_ns) // 1000
    tc = Timecode(tm.tm_hour, tm.tm_min, tm.tm_sec, int(ff), fps_code, False)
    return tc, int(subframe_us), int(epoch_s)


# =============================================================================
# 32-Byte `TCJ1` UDP Timecode Beacon Codec & LAN Security Filter
# =============================================================================

_TCJ1_HDR_STRUCT = struct.Struct("!4sBBBBIBBBBIHHI")
_TCJ1_FULL_STRUCT = struct.Struct("!4sBBBBIBBBBIHHII")
_TCJ1_SYNC_FULL_STRUCT = struct.Struct("!4sBBBBIBBBBIHHIII")
assert _TCJ1_HDR_STRUCT.size == 28
assert _TCJ1_FULL_STRUCT.size == TCJ_PKT_BYTES
assert _TCJ1_SYNC_FULL_STRUCT.size == TCJ_SYNC_PKT_BYTES


def parse_sync_pin(pin: int | str) -> int:
    """Validate and normalize a studio Multi-Cam Sync REC session PIN (1..99999999)."""
    if isinstance(pin, bool):
        raise ValueError("PIN must be a positive numeric integer or digit string")
    if isinstance(pin, int):
        val = pin
    elif isinstance(pin, str):
        s = pin.strip()
        if not s or not s.isascii() or not s.isdigit() or len(s) > 8:
            raise ValueError(f"Invalid session PIN {pin!r}: expected 1..8 ASCII digits")
        val = int(s, 10)
    else:
        raise ValueError(f"Invalid session PIN type: {type(pin).__name__}")
    if not (TCJ_SYNC_PIN_MIN <= val <= TCJ_SYNC_PIN_MAX):
        raise ValueError(
            f"Session PIN must be in {TCJ_SYNC_PIN_MIN}..{TCJ_SYNC_PIN_MAX}, got {val}"
        )
    return val


def _rotl32(x: int, r: int) -> int:
    x &= 0xFFFFFFFF
    return ((x << r) | (x >> (32 - r))) & 0xFFFFFFFF


def _arx_mix(s: List[int]) -> None:
    s[0] = (s[0] + s[1]) & 0xFFFFFFFF
    s[3] = _rotl32(s[3] ^ s[0], 16)
    s[2] = (s[2] + s[3]) & 0xFFFFFFFF
    s[1] = _rotl32(s[1] ^ s[2], 12)
    s[0] = (s[0] + s[1]) & 0xFFFFFFFF
    s[3] = _rotl32(s[3] ^ s[0], 8)
    s[2] = (s[2] + s[3]) & 0xFFFFFFFF
    s[1] = _rotl32(s[1] ^ s[2], 7)


def compute_pin_tag(pin: int | str, hdr28: bytes) -> int:
    """Compute deterministic 32-bit keyed ARX session PIN tag over hdr[0..27].
    Byte-for-byte identical to tcj_compute_pin_tag() in tools/src/tc_jamsync_core.h."""
    if len(hdr28) != 28:
        raise ValueError(f"hdr28 must be exactly 28 bytes, got {len(hdr28)}")
    pin_u32 = parse_sync_pin(pin)
    s = [
        (0x54434A31 ^ pin_u32) & 0xFFFFFFFF,
        (0x9E3779B9 + ((pin_u32 * 0x85EBCA6B) & 0xFFFFFFFF)) & 0xFFFFFFFF,
        (0x243F6A88 ^ _rotl32(pin_u32, 13)) & 0xFFFFFFFF,
        (0xB7E15162 + (pin_u32 ^ 0xC2B2AE35)) & 0xFFFFFFFF,
    ]
    for off in range(0, 28, 4):
        w = struct.unpack_from("!I", hdr28, off)[0]
        s[0] = (s[0] ^ w) & 0xFFFFFFFF
        _arx_mix(s)
        _arx_mix(s)
    s[2] = (s[2] ^ 0xA5A55A5A ^ pin_u32) & 0xFFFFFFFF
    for _ in range(4):
        _arx_mix(s)
    return (s[0] ^ s[1] ^ s[2] ^ s[3]) & 0xFFFFFFFF


def is_lan_ipv4(ip_str: str) -> bool:
    """Allow ONLY RFC1918, RFC3927 link-local, loopback, or 255.255.255.255 broadcast."""
    try:
        addr = ipaddress.IPv4Address(ip_str.strip())
    except ipaddress.AddressValueError:
        return False
    o0, o1 = addr.packed[0], addr.packed[1]
    if o0 == 10:
        return True
    if o0 == 172 and 16 <= o1 <= 31:
        return True
    if o0 == 192 and o1 == 168:
        return True
    if o0 == 169 and o1 == 254:
        return True
    if o0 == 127:
        return True
    if str(addr) == "255.255.255.255":
        return True
    return False


def is_broadcast_ipv4(ip_str: str) -> bool:
    addr = ipaddress.IPv4Address(ip_str.strip())
    return str(addr) == "255.255.255.255" or addr.packed[3] == 255


def encode_tcj1(
    tc: Timecode,
    seq: int,
    *,
    subframe_us: int = 0,
    latency_comp_ms: int = 0,
    sender_id: int = 0x5443,
    tx_epoch_s: int = 0,
    free_run: bool = True,
    force_jam: bool = False,
    tone_beep: bool = True,
    reserved: int = 0,
) -> bytes:
    if not tc_is_valid(tc):
        raise ValueError(f"Invalid timecode for TCJ1 encode: {tc}")
    if not (0 <= subframe_us < 1_000_000):
        raise ValueError(f"subframe_us out of range: {subframe_us}")
    if not (0 <= latency_comp_ms <= TCJ_PKT_MAX_LATENCY_MS):
        raise ValueError(
            f"latency_comp_ms must be 0..{TCJ_PKT_MAX_LATENCY_MS}, got {latency_comp_ms}"
        )

    is_df = tc.drop_frame or (tc.fps_code == TCJ_FPS_2997_DF)
    flags = 0
    if is_df:
        flags |= TCJ_PKT_F_DROP_FRAME
    if free_run:
        flags |= TCJ_PKT_F_FREE_RUN
    if force_jam:
        flags |= TCJ_PKT_F_FORCE_JAM
    if tone_beep:
        flags |= TCJ_PKT_F_TONE_BEEP

    hdr = _TCJ1_HDR_STRUCT.pack(
        TCJ_PKT_MAGIC,
        TCJ_PKT_VERSION,
        flags & 0xFF,
        tc.fps_code & 0xFF,
        reserved & 0xFF,
        seq & 0xFFFFFFFF,
        tc.hh & 0xFF,
        tc.mm & 0xFF,
        tc.ss & 0xFF,
        tc.ff & 0xFF,
        subframe_us & 0xFFFFFFFF,
        latency_comp_ms & 0xFFFF,
        sender_id & 0xFFFF,
        tx_epoch_s & 0xFFFFFFFF,
    )
    crc = zlib.crc32(hdr) & 0xFFFFFFFF
    return hdr + struct.pack("!I", crc)


def encode_sync_rec(
    action: str,
    pin: int | str,
    seq: int,
    *,
    tc: Optional[Timecode] = None,
    fps_code: int = TCJ_FPS_23976,
    subframe_us: int = 0,
    latency_comp_ms: int = 0,
    sender_id: int = 0x5443,
    tx_epoch_s: Optional[int] = None,
    free_run: bool = True,
    tone_beep: bool = True,
    use_utc: bool = False,
) -> bytes:
    """Encode a 36-byte authenticated TCJ1 Multi-Cam Sync REC command packet."""
    act = action.strip().lower()
    if act == "start":
        cmd = TCJ_CMD_SYNC_REC_START
    elif act == "stop":
        cmd = TCJ_CMD_SYNC_REC_STOP
    else:
        raise ValueError(f"Invalid sync REC action {action!r}: expected 'start' or 'stop'")
    if not isinstance(seq, int) or isinstance(seq, bool) or not (1 <= seq <= 0xFFFFFFFF):
        raise ValueError(f"seq must be a positive 32-bit integer (1..0xFFFFFFFF), got {seq!r}")

    if tc is None:
        use_tc, tod_sub_us, tod_epoch_s = tc_from_tod(fps_code, use_utc=use_utc)
        if subframe_us == 0:
            subframe_us = tod_sub_us
        if tx_epoch_s is None:
            tx_epoch_s = tod_epoch_s
    else:
        use_tc = tc
        if tx_epoch_s is None:
            tx_epoch_s = int(time.time())

    if not tc_is_valid(use_tc):
        raise ValueError(f"Invalid timecode for TCJ1 sync REC encode: {use_tc}")
    if not (0 <= subframe_us < 1_000_000):
        raise ValueError(f"subframe_us out of range: {subframe_us}")
    if not (0 <= latency_comp_ms <= TCJ_PKT_MAX_LATENCY_MS):
        raise ValueError(
            f"latency_comp_ms must be 0..{TCJ_PKT_MAX_LATENCY_MS}, got {latency_comp_ms}"
        )

    is_df = use_tc.drop_frame or (use_tc.fps_code == TCJ_FPS_2997_DF)
    flags = TCJ_PKT_F_FORCE_JAM
    if is_df:
        flags |= TCJ_PKT_F_DROP_FRAME
    if free_run:
        flags |= TCJ_PKT_F_FREE_RUN
    if tone_beep:
        flags |= TCJ_PKT_F_TONE_BEEP

    hdr = _TCJ1_HDR_STRUCT.pack(
        TCJ_PKT_MAGIC,
        TCJ_PKT_VERSION,
        flags & 0xFF,
        use_tc.fps_code & 0xFF,
        cmd & 0xFF,
        seq & 0xFFFFFFFF,
        use_tc.hh & 0xFF,
        use_tc.mm & 0xFF,
        use_tc.ss & 0xFF,
        use_tc.ff & 0xFF,
        subframe_us & 0xFFFFFFFF,
        latency_comp_ms & 0xFFFF,
        sender_id & 0xFFFF,
        tx_epoch_s & 0xFFFFFFFF,
    )
    pin_tag = compute_pin_tag(pin, hdr)
    body = hdr + struct.pack("!I", pin_tag)
    crc = zlib.crc32(body) & 0xFFFFFFFF
    return body + struct.pack("!I", crc)


def decode_tcj1(pkt: bytes, *, pin: Optional[int | str] = None) -> Dict[str, object]:
    """Decode either a 32-byte TCJ1 TC beacon (cmd=0) or 36-byte Sync REC packet (cmd=1|2)."""
    pin_tag: Optional[int] = None
    pin_valid: Optional[bool] = None
    if len(pkt) == TCJ_PKT_BYTES:
        (
            magic,
            version,
            flags,
            fps_code,
            cmd,
            seq,
            hh,
            mm,
            ss,
            ff,
            subframe_us,
            latency_comp_ms,
            sender_id,
            tx_epoch_s,
            got_crc,
        ) = _TCJ1_FULL_STRUCT.unpack(pkt)
        if cmd != TCJ_CMD_TC_BEACON:
            raise ValueError(f"32-byte TCJ1 packet must have cmd=0, got {cmd}")
        exp_crc = zlib.crc32(pkt[:28]) & 0xFFFFFFFF
    elif len(pkt) == TCJ_SYNC_PKT_BYTES:
        (
            magic,
            version,
            flags,
            fps_code,
            cmd,
            seq,
            hh,
            mm,
            ss,
            ff,
            subframe_us,
            latency_comp_ms,
            sender_id,
            tx_epoch_s,
            pin_tag,
            got_crc,
        ) = _TCJ1_SYNC_FULL_STRUCT.unpack(pkt)
        if cmd not in (TCJ_CMD_SYNC_REC_START, TCJ_CMD_SYNC_REC_STOP):
            raise ValueError(f"36-byte TCJ1 Sync REC packet has invalid cmd={cmd}")
        if seq == 0:
            raise ValueError("Sync REC packet requires strictly positive seq (>= 1)")
        exp_crc = zlib.crc32(pkt[:32]) & 0xFFFFFFFF
    else:
        raise ValueError(
            f"Invalid TCJ1 packet length: {len(pkt)} (expected {TCJ_PKT_BYTES} or {TCJ_SYNC_PKT_BYTES})"
        )

    if magic != TCJ_PKT_MAGIC:
        raise ValueError(f"Invalid TCJ1 magic: {magic!r}")
    if version != TCJ_PKT_VERSION:
        raise ValueError(f"Unsupported TCJ1 version: {version}")
    if got_crc != exp_crc:
        raise ValueError(f"CRC-32 mismatch: got 0x{got_crc:08X}, expected 0x{exp_crc:08X}")
    if fps_code not in FPS_SPECS:
        raise ValueError(f"Invalid fps_code: {fps_code}")
    is_df = bool(flags & TCJ_PKT_F_DROP_FRAME) or (fps_code == TCJ_FPS_2997_DF)
    tc = Timecode(hh, mm, ss, ff, fps_code, is_df)
    if not tc_is_valid(tc):
        raise ValueError(f"Invalid timecode in TCJ1 packet: {tc}")
    if subframe_us >= 1_000_000 or latency_comp_ms > TCJ_PKT_MAX_LATENCY_MS:
        raise ValueError(
            f"Invalid timing fields: subframe_us={subframe_us}, latency_comp_ms={latency_comp_ms}"
        )

    if pin_tag is not None and pin is not None:
        exp_tag = compute_pin_tag(pin, pkt[:28])
        pin_valid = hmac.compare_digest(
            struct.pack("!I", pin_tag),
            struct.pack("!I", exp_tag),
        )
        if not pin_valid:
            raise ValueError("Invalid session PIN tag in TCJ1 Sync REC packet")

    action_name = (
        "start" if cmd == TCJ_CMD_SYNC_REC_START else ("stop" if cmd == TCJ_CMD_SYNC_REC_STOP else "beacon")
    )
    return {
        "version": version,
        "flags": flags,
        "fps_code": fps_code,
        "reserved": cmd,
        "cmd": cmd,
        "action": action_name,
        "seq": seq,
        "tc": tc,
        "subframe_us": subframe_us,
        "latency_comp_ms": latency_comp_ms,
        "sender_id": sender_id,
        "tx_epoch_s": tx_epoch_s,
        "pin_tag": pin_tag,
        "pin_valid": pin_valid,
        "crc32": got_crc,
    }


def apply_latency_comp(tc: Timecode, subframe_us: int, latency_comp_ms: int) -> Tuple[Timecode, int]:
    """Exact pure-integer latency compensation matching tcj_pkt_apply_latency_comp()."""
    spec = FPS_SPECS[tc.fps_code]
    total_us = subframe_us + latency_comp_ms * 1000
    denom = 1_000_000 * spec.den
    adv = (total_us * spec.num + (denom // 2)) // denom
    return tc_add_frames(tc, adv), int(adv)


# =============================================================================
# Standard 48 kHz SMPTE 12M Bi-Phase Mark LTC Generator & Reference Decoder
# =============================================================================

def build_ltc_80bits(tc: Timecode) -> List[int]:
    """Build standard 80-bit SMPTE 12M-1 LTC frame (LSB-first bit order 0..79)."""
    if not tc_is_valid(tc):
        raise ValueError(f"Invalid timecode for LTC encoding: {tc}")
    bits = [0] * 80
    fu, ft = tc.ff % 10, tc.ff // 10
    su, st = tc.ss % 10, tc.ss // 10
    mu, mt = tc.mm % 10, tc.mm // 10
    hu, ht = tc.hh % 10, tc.hh // 10

    # BCD nibbles (LSB first per SMPTE ST 12-1)
    for b in range(4):
        bits[0 + b] = (fu >> b) & 1
        bits[16 + b] = (su >> b) & 1
        bits[32 + b] = (mu >> b) & 1
        bits[48 + b] = (hu >> b) & 1
    for b in range(2):
        bits[8 + b] = (ft >> b) & 1
        bits[56 + b] = (ht >> b) & 1
    for b in range(3):
        bits[24 + b] = (st >> b) & 1
        bits[40 + b] = (mt >> b) & 1

    # Bit 10: Drop-Frame flag (29.97 DF only)
    bits[10] = 1 if (tc.drop_frame or tc.fps_code == TCJ_FPS_2997_DF) else 0

    # Bits 64..79: Sync word 0xBFFC = 0011 1111 1111 1101 (LSB first)
    for b in range(16):
        bits[64 + b] = (LTC_SYNC_WORD >> b) & 1

    # Bi-phase mark polarity correction bit (even parity of '1' bits across 80-bit frame):
    # EBU 25 fps uses bit 59; SMPTE 23.976/24/29.97/30 fps uses bit 27.
    pol_bit = 59 if tc.fps_code == TCJ_FPS_25 else 27
    bits[pol_bit] = 0
    if (sum(bits) & 1) != 0:
        bits[pol_bit] = 1
    return bits


def synthesize_ltc_samples(
    start_tc: Timecode,
    num_frames: int,
    *,
    sample_rate: int = LTC_SAMPLE_RATE_DEFAULT,
    level_db: float = -9.0,
    invert: bool = False,
    lead_silence_ms: int = 50,
    tail_silence_ms: int = 50,
) -> Tuple[List[int], Timecode]:
    """Synthesize mono 16-bit SMPTE 12M Bi-Phase Mark PCM samples with exact rational timing."""
    if num_frames <= 0:
        raise ValueError("num_frames must be positive")
    if sample_rate < 22050:
        raise ValueError("sample_rate must be >= 22050 Hz")

    spec = FPS_SPECS[start_tc.fps_code]
    amp = int(round(32767.0 * (10.0 ** (level_db / 20.0))))
    amp = max(256, min(32000, amp))

    lead_n = (sample_rate * lead_silence_ms) // 1000
    tail_n = (sample_rate * tail_silence_ms) // 1000

    # Exact total active samples using rational arithmetic:
    # active_samples = round(num_frames * sample_rate * den / num)
    total_bits = num_frames * 80
    total_active = (num_frames * sample_rate * spec.den + (spec.num // 2)) // spec.num

    # Build bit stream for all frames
    all_bits: List[int] = []
    cur_tc = start_tc
    for idx in range(num_frames):
        all_bits.extend(build_ltc_80bits(cur_tc))
        if idx + 1 < num_frames:
            cur_tc = tc_increment(cur_tc)
    end_tc = cur_tc

    # Generate raw bi-phase mark polarity sequence with exact rational half-bit boundaries.
    # For bit index k (0..total_bits-1):
    #   start sample = floor(k * sample_rate * den / (80 * num))
    #   mid sample   = floor((2*k + 1) * sample_rate * den / (160 * num))
    raw_pol = [0] * total_active
    pol = -amp if invert else amp
    den_full = 80 * spec.num
    den_half = 160 * spec.num
    sr_den = sample_rate * spec.den

    for k, bit in enumerate(all_bits):
        s0 = (k * sr_den) // den_full
        s1 = ((k + 1) * sr_den) // den_full
        if s0 >= total_active:
            break
        if s1 > total_active:
            s1 = total_active

        # Every bit cell starts with a mandatory clock transition
        pol = -pol
        if bit == 1:
            sm = ((2 * k + 1) * sr_den) // den_half
            if sm < s0:
                sm = s0
            if sm > s1:
                sm = s1
            for i in range(s0, sm):
                raw_pol[i] = pol
            # Data '1' adds a mid-cell transition
            pol = -pol
            for i in range(sm, s1):
                raw_pol[i] = pol
        else:
            for i in range(s0, s1):
                raw_pol[i] = pol

    # Apply gentle 2-sample linear slew shaping (~42 us rise time @ 48 kHz)
    # to prevent DAC ringing on phone/laptop 3.5 mm outputs while preserving exact zero crossings.
    shaped = [0] * total_active
    prev = 0
    for i, target in enumerate(raw_pol):
        shaped[i] = (prev + target * 3) // 4
        prev = shaped[i]

    pcm = ([0] * lead_n) + shaped + ([0] * tail_n)
    return pcm, end_tc


def write_ltc_wav(
    out_path: str,
    start_tc: Timecode,
    *,
    duration_s: float = 10.0,
    sample_rate: int = LTC_SAMPLE_RATE_DEFAULT,
    level_db: float = -9.0,
    stereo_mode: str = "mono",
    invert: bool = False,
) -> Dict[str, object]:
    """Write a standard 48 kHz 16-bit PCM SMPTE 12M LTC .WAV file."""
    spec = FPS_SPECS[start_tc.fps_code]
    num_frames = max(1, int(math.ceil(duration_s * spec.num / spec.den)))
    mono, end_tc = synthesize_ltc_samples(
        start_tc,
        num_frames,
        sample_rate=sample_rate,
        level_db=level_db,
        invert=invert,
    )

    if stereo_mode == "mono":
        nch = 1
        data = struct.pack(f"<{len(mono)}h", *mono)
    elif stereo_mode == "stereo-both":
        nch = 2
        interleaved: List[int] = []
        for s in mono:
            interleaved.append(s)
            interleaved.append(s)
        data = struct.pack(f"<{len(interleaved)}h", *interleaved)
    elif stereo_mode == "stereo-left":
        nch = 2
        interleaved = []
        for s in mono:
            interleaved.append(s)
            interleaved.append(0)
        data = struct.pack(f"<{len(interleaved)}h", *interleaved)
    elif stereo_mode == "stereo-right":
        nch = 2
        interleaved = []
        for s in mono:
            interleaved.append(0)
            interleaved.append(s)
        data = struct.pack(f"<{len(interleaved)}h", *interleaved)
    else:
        raise ValueError(f"Unknown stereo_mode: {stereo_mode}")

    with wave.open(out_path, "wb") as wf:
        wf.setnchannels(nch)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(data)

    return {
        "path": out_path,
        "fps": spec.name,
        "start_tc": start_tc.formatted(),
        "end_tc": end_tc.formatted(),
        "num_frames": num_frames,
        "sample_rate": sample_rate,
        "channels": nch,
        "stereo_mode": stereo_mode,
        "duration_actual_s": round(len(mono) / float(sample_rate), 3),
    }


def decode_ltc_pcm_ref(
    samples: Sequence[int],
    sample_rate: int = LTC_SAMPLE_RATE_DEFAULT,
) -> List[Timecode]:
    """Pure-Python reference SMPTE 12M Bi-Phase Mark decoder for verifying .WAV output."""
    if not samples:
        return []
    init_bp = (sample_rate / (25.0 * 80.0)) * 256.0
    min_bp = (sample_rate / (40.0 * 80.0)) * 256.0
    max_bp = (sample_rate / (18.75 * 80.0)) * 256.0

    dc_q8 = 0
    env_q8 = 0
    prev_x = 0
    sign = 1
    cand_zero_q8 = 0
    has_cand = False
    has_edge = False
    last_edge_q8 = 0
    bp_q8 = int(round(init_bp))
    half_pending = False
    first_half_dt = 0

    shift_lo64 = 0
    shift_hi16 = 0
    has_prev_sync = False
    last_sync_q8 = 0
    bits_since_sync = 0
    span_sum_q8 = 0
    span_cnt = 0

    decoded: List[Timecode] = []

    def infer_fps(avg_frame_q8: int, df_bit: int) -> int:
        # Scale thresholds for any sample_rate relative to 48 kHz
        q48 = (avg_frame_q8 * 48000) // sample_rate
        if q48 >= 512256:  # > 2001.0 * 256
            return TCJ_FPS_23976
        if q48 >= 501760:  # > 1960.0 * 256
            return TCJ_FPS_24
        if q48 >= 450560:  # > 1760.0 * 256
            return TCJ_FPS_25
        if df_bit:
            return TCJ_FPS_2997_DF
        if q48 >= 409805:  # > 1600.8 * 256
            return TCJ_FPS_2997_NDF
        return TCJ_FPS_30

    for idx, raw in enumerate(samples):
        dc_q8 += ((raw << 8) - dc_q8) >> 7
        x = raw - (dc_q8 >> 8)
        ax = -x if x < 0 else x
        ax_q8 = ax << 8
        if ax_q8 > env_q8:
            env_q8 += (ax_q8 - env_q8) >> 3
        else:
            env_q8 -= env_q8 >> 9
        thresh = max(96, env_q8 >> 11)

        if idx > 0 and ((prev_x < 0 and x >= 0) or (prev_x > 0 and x <= 0)):
            denom = abs(x - prev_x)
            frac = ((abs(prev_x) * 256 + (denom >> 1)) // denom) if denom > 0 else 0
            frac = min(255, frac)
            cand_zero_q8 = ((idx - 1) << 8) + frac
            has_cand = True

        edge = False
        if sign > 0 and x <= -thresh:
            sign = -1
            edge = True
        elif sign < 0 and x >= thresh:
            sign = 1
            edge = True

        if edge:
            now_q8 = idx << 8
            edge_q8 = cand_zero_q8 if (has_cand and 0 <= now_q8 - cand_zero_q8 <= (10 << 8)) else now_q8
            has_cand = False
            if has_edge and edge_q8 > last_edge_q8:
                dt = edge_q8 - last_edge_q8
                min_half = bp_q8 >> 2
                split = (bp_q8 * 3) >> 2
                max_full = (bp_q8 * 3) >> 1
                if dt < min_half or dt > max_full:
                    half_pending = False
                    has_prev_sync = False
                    bits_since_sync = 0
                else:
                    bit_val: Optional[int] = None
                    if dt < split:
                        if not half_pending:
                            half_pending = True
                            first_half_dt = dt
                        else:
                            full_dt = first_half_dt + dt
                            half_pending = False
                            if min_bp <= full_dt <= max_bp:
                                bp_q8 = int(max(min_bp, min(max_bp, bp_q8 + ((full_dt - bp_q8) >> 3))))
                            bit_val = 1
                    else:
                        half_pending = False
                        if min_bp <= dt <= max_bp:
                            bp_q8 = int(max(min_bp, min(max_bp, bp_q8 + ((dt - bp_q8) >> 3))))
                        bit_val = 0

                    if bit_val is not None:
                        lsb_hi = shift_hi16 & 1
                        shift_lo64 = (shift_lo64 >> 1) | (lsb_hi << 63)
                        shift_hi16 = (shift_hi16 >> 1) | ((bit_val & 1) << 15)
                        bits_since_sync += 1

                        if shift_hi16 == LTC_SYNC_WORD:
                            w = shift_lo64
                            fu = (w >> 0) & 0xF
                            ft = (w >> 8) & 0x3
                            df_bit = (w >> 10) & 0x1
                            su = (w >> 16) & 0xF
                            st = (w >> 24) & 0x7
                            mu = (w >> 32) & 0xF
                            mt = (w >> 40) & 0x7
                            hu = (w >> 48) & 0xF
                            ht = (w >> 56) & 0x3

                            if fu <= 9 and su <= 9 and mu <= 9 and hu <= 9:
                                ff = ft * 10 + fu
                                ss = st * 10 + su
                                mm = mt * 10 + mu
                                hh = ht * 10 + hu
                                if has_prev_sync and bits_since_sync == 80 and edge_q8 > last_sync_q8:
                                    span_sum_q8 += edge_q8 - last_sync_q8
                                    span_cnt += 1
                                avg_fq8 = (span_sum_q8 // span_cnt) if span_cnt > 0 else (bp_q8 * 80)
                                fps_code = infer_fps(avg_fq8, df_bit)
                                tc = Timecode(hh, mm, ss, ff, fps_code, fps_code == TCJ_FPS_2997_DF)
                                if tc_is_valid(tc):
                                    decoded.append(tc)
                            has_prev_sync = True
                            last_sync_q8 = edge_q8
                            bits_since_sync = 0
            last_edge_q8 = edge_q8
            has_edge = True
        prev_x = x

    return decoded


# =============================================================================
# Multi-Camera LAN UDP :9042 Beacon Runner
# =============================================================================

def run_udp_beacon(
    targets: Sequence[str],
    *,
    port: int = TCJ_UDP_PORT,
    fps_code: int = TCJ_FPS_23976,
    use_tod: bool = True,
    use_utc: bool = False,
    start_tc: Optional[Timecode] = None,
    rate_hz: float = 2.0,
    count: int = 0,
    latency_comp_ms: int = 0,
    sender_id: int = 0x5443,
    free_run: bool = True,
    force_jam: bool = False,
    tone_beep: bool = True,
    quiet: bool = False,
) -> int:
    if not targets:
        raise ValueError("At least one LAN --target IPv4 address is required")
    if not (1 <= port <= 65535):
        raise ValueError(f"Invalid UDP port: {port}")
    if rate_hz <= 0.0 or rate_hz > 60.0:
        raise ValueError("rate_hz must be in (0, 60]")

    validated_targets: List[str] = []
    need_bcast = False
    for ip in targets:
        if not is_lan_ipv4(ip):
            raise ValueError(
                f"Refusing non-LAN destination '{ip}'. Only RFC1918, link-local "
                "(169.254/16), loopback (127/8), or LAN broadcast are permitted."
            )
        validated_targets.append(ip.strip())
        if is_broadcast_ipv4(ip):
            need_bcast = True

    spec = FPS_SPECS[fps_code]
    period_s = 1.0 / rate_hz

    base_tc = start_tc if start_tc is not None else Timecode(1, 0, 0, 0, fps_code, spec.is_df)
    base_frames = tc_to_frames(base_tc)
    t0_mono_ns = time.monotonic_ns()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        if need_bcast:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)

        sent_pkts = 0
        seq = 1
        while count == 0 or sent_pkts < count:
            loop_t0 = time.monotonic()
            if use_tod and start_tc is None:
                tc, sub_us, epoch_s = tc_from_tod(fps_code, use_utc=use_utc)
            else:
                elapsed_ns = time.monotonic_ns() - t0_mono_ns
                num_prod = elapsed_ns * spec.num
                den_prod = 1_000_000_000 * spec.den
                adv_frames = num_prod // den_prod
                rem = num_prod % den_prod
                sub_us = int((rem * 1_000_000) // (spec.num * 1_000_000_000))
                tc = frames_to_tc(base_frames + adv_frames, fps_code, spec.is_df)
                epoch_s = int(time.time())

            pkt = encode_tcj1(
                tc,
                seq,
                subframe_us=sub_us,
                latency_comp_ms=latency_comp_ms,
                sender_id=sender_id,
                tx_epoch_s=epoch_s,
                free_run=free_run,
                force_jam=force_jam,
                tone_beep=tone_beep,
            )
            for dst in validated_targets:
                sock.sendto(pkt, (dst, port))

            sent_pkts += 1
            if not quiet:
                print(
                    f"[TCJ1 seq={seq:06d}] {tc.formatted()} ({spec.name}) "
                    f"sub={sub_us:06d}us comp=+{latency_comp_ms}ms -> {', '.join(validated_targets)}:{port}",
                    flush=True,
                )
            seq = (seq + 1) & 0xFFFFFFFF
            if seq == 0:
                seq = 1

            if count != 0 and sent_pkts >= count:
                break
            sleep_s = period_s - (time.monotonic() - loop_t0)
            if sleep_s > 0.0:
                time.sleep(sleep_s)
    except KeyboardInterrupt:
        pass
    finally:
        sock.close()

    return sent_pkts




def send_sync_rec(
    targets: str | Sequence[str],
    action: str,
    pin: int | str,
    seq: int,
    *,
    port: int = TCJ_UDP_PORT,
    fps_code: int = TCJ_FPS_23976,
    tc: Optional[Timecode] = None,
    use_utc: bool = False,
    latency_comp_ms: int = 0,
    sender_id: int = 0x5443,
    free_run: bool = True,
    tone_beep: bool = True,
    repeat: int = 1,
    repeat_interval_s: float = 0.015,
) -> Dict[str, object]:
    """Send authenticated TCJ1 Multi-Cam LAN Sync REC START/STOP datagrams to LAN peers.

    Enforces strict RFC1918 / link-local / loopback / LAN-broadcast IPv4 fence,
    positive 32-bit monotonic seq, and keyed 32-bit ARX session PIN tag.
    """
    if isinstance(targets, str):
        raw_targets = [targets]
    else:
        raw_targets = list(targets)
    if not raw_targets:
        raise ValueError("At least one LAN target IPv4 address is required")
    if not (1 <= port <= 65535):
        raise ValueError(f"Invalid UDP port: {port}")
    if not (1 <= repeat <= 5):
        raise ValueError(f"repeat must be 1..5, got {repeat}")
    if fps_code not in FPS_SPECS:
        raise ValueError(f"Unsupported fps_code: {fps_code}")

    validated_targets: List[str] = []
    need_bcast = False
    for ip in raw_targets:
        if not isinstance(ip, str) or not is_lan_ipv4(ip):
            raise ValueError(
                f"Refusing non-LAN destination {ip!r}. Only RFC1918, link-local "
                "(169.254/16), loopback (127/8), or LAN broadcast are permitted."
            )
        clean_ip = ip.strip()
        validated_targets.append(clean_ip)
        if is_broadcast_ipv4(clean_ip):
            need_bcast = True

    act = action.strip().lower()
    if act not in ("start", "stop"):
        raise ValueError(f"Invalid sync REC action {action!r}: expected 'start' or 'stop'")
    cmd = TCJ_CMD_SYNC_REC_START if act == "start" else TCJ_CMD_SYNC_REC_STOP

    if tc is None:
        use_tc, sub_us, epoch_s = tc_from_tod(fps_code, use_utc=use_utc)
    else:
        use_tc = tc
        sub_us = 0
        epoch_s = int(time.time())

    pkt = encode_sync_rec(
        act,
        pin,
        seq,
        tc=use_tc,
        fps_code=use_tc.fps_code,
        subframe_us=sub_us,
        latency_comp_ms=latency_comp_ms,
        sender_id=sender_id,
        tx_epoch_s=epoch_s,
        free_run=free_run,
        tone_beep=tone_beep,
        use_utc=use_utc,
    )
    pin_tag = struct.unpack_from("!I", pkt, 28)[0]

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    total_sent = 0
    try:
        if need_bcast:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        for rep_idx in range(repeat):
            for dst in validated_targets:
                sock.sendto(pkt, (dst, port))
                total_sent += 1
            if rep_idx + 1 < repeat and repeat_interval_s > 0.0:
                time.sleep(repeat_interval_s)
    finally:
        sock.close()

    return {
        "ok": True,
        "action": act,
        "cmd": cmd,
        "seq": seq,
        "tc": use_tc.formatted(),
        "fps": FPS_SPECS[use_tc.fps_code].name,
        "targets": validated_targets,
        "port": port,
        "packets_sent": total_sent,
        "packet_bytes": TCJ_SYNC_PKT_BYTES,
        "pin_tag_hex": f"{pin_tag:08x}",
        "sender_id": sender_id,
    }


# =============================================================================
# CLI Entry Point
# =============================================================================

def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description=(
            "Studio Master Timecode Beacon (UDP :9042 TCJ1) & "
            "48 kHz SMPTE 12M Bi-Phase Mark .WAV Generator for Sony ILCE-7CM2"
        )
    )
    p.add_argument(
        "--fps",
        default="23.976",
        help="Frame rate: 23.976, 24, 25, 29.97ndf, 29.97df, 30 (default: 23.976)",
    )
    p.add_argument(
        "--start-tc",
        default=None,
        help="Starting timecode HH:MM:SS:FF (or HH:MM:SS;FF for DF). Defaults to Time-of-Day.",
    )
    p.add_argument(
        "--tod",
        action="store_true",
        help="Use local system Time-of-Day (default when --start-tc is omitted).",
    )
    p.add_argument(
        "--utc",
        action="store_true",
        help="Use UTC instead of local time when running in --tod mode.",
    )

    # UDP Beacon options
    p.add_argument(
        "--target",
        action="append",
        default=[],
        help="LAN IPv4 camera target (repeatable for multi-cam sync; e.g. 192.168.1.50).",
    )
    p.add_argument(
        "--broadcast",
        action="store_true",
        help="Send to LAN broadcast 255.255.255.255 (in addition to any --target).",
    )
    p.add_argument("--port", type=int, default=TCJ_UDP_PORT, help="UDP port (default: 9042).")
    p.add_argument("--rate-hz", type=float, default=2.0, help="Beacons per second (default: 2.0).")
    p.add_argument("--count", type=int, default=0, help="Packets to send (0 = infinite).")
    p.add_argument(
        "--latency-ms",
        type=int,
        default=0,
        help="One-way Wi-Fi/LAN latency compensation in ms (0..500, default: 0).",
    )
    p.add_argument(
        "--sender-id",
        type=lambda s: int(s, 0),
        default=0x5443,
        help="16-bit sender ID (default: 0x5443).",
    )
    p.add_argument("--rec-run", action="store_true", help="Request Rec-Run instead of Free-Run.")
    p.add_argument("--force-jam", action="store_true", help="Set FORCE_JAM flag in TCJ1 beacons.")
    p.add_argument("--no-beep", action="store_true", help="Suppress camera confirmation beep.")

    # Multi-Cam LAN Sync REC options (Wave 54)
    p.add_argument(
        "--sync-rec",
        choices=("start", "stop"),
        default=None,
        help="Send authenticated Multi-Cam LAN Sync REC command (start or stop) over UDP :9042.",
    )
    p.add_argument(
        "--pin",
        default=None,
        help="Session PIN (1..8 digits, camera default 7201) required for --sync-rec.",
    )
    p.add_argument(
        "--seq",
        type=int,
        default=1,
        help="Monotonic sequence number (>= 1) for --sync-rec anti-replay guard.",
    )
    p.add_argument(
        "--repeat",
        type=int,
        default=1,
        help="Redundancy packet count (1..5) for --sync-rec (same seq; Followers dedupe).",
    )

    # .WAV LTC Generator options
    p.add_argument(
        "--export-ltc-wav",
        default=None,
        help="Output path for standard 48 kHz 16-bit SMPTE 12M LTC .WAV file.",
    )
    p.add_argument(
        "--duration",
        type=float,
        default=10.0,
        help="Duration in seconds for --export-ltc-wav (default: 10.0).",
    )
    p.add_argument(
        "--sample-rate",
        type=int,
        default=LTC_SAMPLE_RATE_DEFAULT,
        help="Sample rate in Hz for --export-ltc-wav (default: 48000).",
    )
    p.add_argument(
        "--level-db",
        type=float,
        default=-9.0,
        help="Output level in dBFS for --export-ltc-wav (default: -9.0 dBFS).",
    )
    p.add_argument(
        "--stereo-mode",
        choices=("mono", "stereo-both", "stereo-left", "stereo-right"),
        default="mono",
        help="Channel layout for --export-ltc-wav (default: mono).",
    )
    p.add_argument("--invert", action="store_true", help="Invert LTC waveform polarity.")
    p.add_argument(
        "--verify-wav",
        action="store_true",
        help="Decode exported .WAV with built-in reference LTC decoder to confirm integrity.",
    )
    p.add_argument("--quiet", action="store_true", help="Suppress per-packet console output.")
    return p


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    fps_code = parse_fps(args.fps)
    start_tc: Optional[Timecode] = None
    if args.start_tc is not None:
        start_tc = parse_tc(args.start_tc, fps_code)
        fps_code = start_tc.fps_code

    if args.export_ltc_wav:
        if start_tc is None:
            start_tc, _, _ = tc_from_tod(fps_code, use_utc=args.utc)
        info = write_ltc_wav(
            args.export_ltc_wav,
            start_tc,
            duration_s=args.duration,
            sample_rate=args.sample_rate,
            level_db=args.level_db,
            stereo_mode=args.stereo_mode,
            invert=args.invert,
        )
        if not args.quiet:
            print(
                f"Wrote SMPTE 12M LTC .WAV: {info['path']} "
                f"({info['fps']} fps, {info['start_tc']} -> {info['end_tc']}, "
                f"{info['num_frames']} frames, {info['sample_rate']} Hz, {info['stereo_mode']})"
            )
        if args.verify_wav:
            with wave.open(args.export_ltc_wav, "rb") as wf:
                nch = wf.getnchannels()
                sr = wf.getframerate()
                raw = wf.readframes(wf.getnframes())
            vals = struct.unpack(f"<{len(raw) // 2}h", raw)
            ch = 1 if args.stereo_mode == "stereo-right" else 0
            mono = vals[ch::nch]
            dec = decode_ltc_pcm_ref(mono, sample_rate=sr)
            if len(dec) < max(3, int(info["num_frames"]) - 2):
                print(
                    f"ERROR: LTC verify decoded only {len(dec)}/{info['num_frames']} frames!",
                    file=sys.stderr,
                )
                return 1
            if not args.quiet:
                print(
                    f"Verified LTC .WAV: {len(dec)}/{info['num_frames']} frames decoded "
                    f"({dec[0].formatted()} .. {dec[-1].formatted()})"
                )
        return 0

    targets = list(args.target)
    if args.broadcast:
        targets.append("255.255.255.255")
    if not targets:
        parser.error("Provide --target <LAN_IP> (or --broadcast) or --export-ltc-wav <file.wav>.")

    if args.sync_rec is not None:
        if args.pin is None:
            parser.error("--sync-rec requires --pin <PIN> (e.g. --pin 7201).")
        res = send_sync_rec(
            targets,
            args.sync_rec,
            args.pin,
            args.seq,
            port=args.port,
            fps_code=fps_code,
            tc=start_tc,
            use_utc=args.utc,
            latency_comp_ms=args.latency_ms,
            sender_id=args.sender_id,
            free_run=not args.rec_run,
            tone_beep=not args.no_beep,
            repeat=args.repeat,
        )
        if not args.quiet:
            print(
                f"[TCJ1 SYNC_REC_{res['action'].upper()} seq={res['seq']}] "
                f"{res['tc']} ({res['fps']}) tag=0x{res['pin_tag_hex']} "
                f"-> {', '.join(res['targets'])}:{res['port']} ({res['packets_sent']} pkt)"
            )
        return 0

    run_udp_beacon(
        targets,
        port=args.port,
        fps_code=fps_code,
        use_tod=(start_tc is None) or args.tod,
        use_utc=args.utc,
        start_tc=start_tc,
        rate_hz=args.rate_hz,
        count=args.count,
        latency_comp_ms=args.latency_ms,
        sender_id=args.sender_id,
        free_run=not args.rec_run,
        force_jam=args.force_jam,
        tone_beep=not args.no_beep,
        quiet=args.quiet,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
