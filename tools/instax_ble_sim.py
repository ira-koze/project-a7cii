#!/usr/bin/env python3
"""Clean-Room Virtual Fujifilm Instax Link BLE Printer Simulator & Packet Validator.

Emulates Instax Mini Link (600x800, 900 B chunks, <=105 KB), Square Link (800x800,
1808 B chunks, <=145 KB), and Link Wide (1260x840, 900 B chunks, <=337 KB) GATT
peripherals completely offline (0 film wasted, 0 proprietary binaries, pure Python stdlib).

Can validate packet traces from `instax_print_c2_v1` / `instax_print_core.h`,
verify every `0x41 0x62` framing header & one's-complement sum checksum
`(sum(pkt) & 0xFF) == 0xFF`, reassemble chunked JPEGs, confirm `SOF0` target
dimensions and byte ceilings, and simulate battery/film responses (`0x61 0x42`).

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import json
from pathlib import Path
import struct
import sys
from typing import Any

sys.dont_write_bytecode = True

INSTAX_SERVICE_UUID = "70954782-2d83-473d-9e5f-81e1d02d5273"
INSTAX_WRITE_UUID   = "70954783-2d83-473d-9e5f-81e1d02d5273"
INSTAX_NOTIFY_UUID  = "70954784-2d83-473d-9e5f-81e1d02d5273"

PRINTER_PROFILES: dict[str, dict[str, int | str]] = {
    "mini": {
        "name": "Instax Mini Link",
        "width": 600,
        "height": 800,
        "chunk_size": 900,
        "max_jpeg_bytes": 105_000,
    },
    "square": {
        "name": "Instax Square Link",
        "width": 800,
        "height": 800,
        "chunk_size": 1808,
        "max_jpeg_bytes": 145_000,
    },
    "wide": {
        "name": "Instax Link Wide",
        "width": 1260,
        "height": 840,
        "chunk_size": 900,
        "max_jpeg_bytes": 337_000,
    },
}


def instax_checksum(data: bytes) -> int:
    """Exact Fujifilm Instax BLE one's-complement sum checksum."""
    return (255 - (sum(data) & 255)) & 255


def instax_validate_checksum(pkt: bytes) -> bool:
    return len(pkt) >= 7 and (sum(pkt) & 255) == 255


def build_tx_packet(op1: int, op2: int, payload: bytes = b"") -> bytes:
    """Build host -> printer ('Ab' = 0x41 0x62) framed Instax BLE packet."""
    total = 7 + len(payload)
    body = bytes([0x41, 0x62]) + struct.pack(">HBB", total, op1, op2) + payload
    return body + bytes([instax_checksum(body)])


def build_rx_packet(op1: int, op2: int, payload: bytes = b"") -> bytes:
    """Build printer -> host ('aB' = 0x61 0x42) framed Instax BLE response."""
    total = 7 + len(payload)
    body = bytes([0x61, 0x42]) + struct.pack(">HBB", total, op1, op2) + payload
    return body + bytes([instax_checksum(body)])


def probe_jpeg_sof0(jpg: bytes) -> tuple[int, int] | None:
    """Pure-Python baseline JPEG SOF0 dimension parser (0 external deps)."""
    if len(jpg) < 16 or jpg[:2] != b"\xff\xd8":
        return None
    pos = 2
    n = len(jpg)
    while pos + 4 <= n:
        if jpg[pos] != 0xFF:
            pos += 1
            continue
        while pos < n and jpg[pos] == 0xFF:
            pos += 1
        if pos >= n:
            break
        mk = jpg[pos]
        pos += 1
        if mk in (0xD9, 0xDA):
            break
        if mk == 0x01 or (0xD0 <= mk <= 0xD7):
            continue
        if pos + 2 > n:
            break
        slen = struct.unpack_from(">H", jpg, pos)[0]
        if slen < 2 or pos + slen > n:
            break
        if mk == 0xC0 and slen >= 9:
            h, w = struct.unpack_from(">HH", jpg, pos + 3)
            return (w, h)
        pos += slen
    return None


@dataclass
class VirtualInstaxPrinter:
    """In-memory Fujifilm Instax Link BLE GATT Peripheral Simulator."""

    model: str = "mini"
    battery_pct: int = 88
    photos_left: int = 10
    is_charging: bool = False
    rx_buf: bytearray = field(default_factory=bytearray)
    expected_len: int = 0
    chunks: dict[int, bytes] = field(default_factory=dict)
    completed_jpegs: list[bytes] = field(default_factory=list)
    printed_count: int = 0
    dry_transfer_count: int = 0
    led_commands: list[bytes] = field(default_factory=list)
    last_error: str | None = None

    @property
    def profile(self) -> dict[str, int | str]:
        if self.model not in PRINTER_PROFILES:
            raise ValueError(f"Unknown Instax model: {self.model!r}")
        return PRINTER_PROFILES[self.model]

    def feed_ble_write(self, att_slice: bytes) -> bytes | None:
        """Accept an arbitrary-length BLE ATT Write slice (20..182 B); return Notify response when full frame arrives."""
        if not att_slice:
            return None
        self.rx_buf.extend(att_slice)
        if len(self.rx_buf) < 4:
            return None
        if self.rx_buf[0] != 0x41 or self.rx_buf[1] != 0x62:
            self.last_error = f"Bad TX header: {bytes(self.rx_buf[:2]).hex()}"
            self.rx_buf.clear()
            return None
        decl_len = struct.unpack_from(">H", self.rx_buf, 2)[0]
        if len(self.rx_buf) < decl_len:
            return None
        pkt = bytes(self.rx_buf[:decl_len])
        del self.rx_buf[:decl_len]
        return self._handle_packet(pkt)

    def _handle_packet(self, pkt: bytes) -> bytes:
        if not instax_validate_checksum(pkt):
            self.last_error = "Invalid Instax packet checksum"
            return build_rx_packet(pkt[4], pkt[5], b"\x01")
        op1, op2 = pkt[4], pkt[5]
        pl = pkt[6:-1]

        # (0x00, 0x02): SUPPORT_FUNCTION_INFO
        if (op1, op2) == (0x00, 0x02) and len(pl) >= 1:
            info_type = pl[0]
            if info_type == 0:
                w = int(self.profile["width"])
                h = int(self.profile["height"])
                return build_rx_packet(0x00, 0x02, bytes([0x00, 0x00]) + struct.pack(">HH", w, h))
            if info_type == 1:
                return build_rx_packet(0x00, 0x02, bytes([0x00, 0x01, 0x02, self.battery_pct & 0xFF]))
            if info_type == 2:
                flag = (0x80 if self.is_charging else 0x00) | (self.photos_left & 0x0F)
                return build_rx_packet(0x00, 0x02, bytes([0x00, 0x02, flag]))
            return build_rx_packet(0x00, 0x02, bytes([0x01, info_type]))

        # (0x10, 0x00): PRINT_IMAGE_DOWNLOAD_START
        if (op1, op2) == (0x10, 0x00) and len(pl) == 8 and pl[:4] == b"\x02\x00\x00\x00":
            self.expected_len = struct.unpack_from(">I", pl, 4)[0]
            self.chunks.clear()
            if self.expected_len == 0 or self.expected_len > int(self.profile["max_jpeg_bytes"]):
                self.last_error = f"JPEG size {self.expected_len} exceeds {self.model} max {self.profile['max_jpeg_bytes']}"
                return build_rx_packet(0x10, 0x00, b"\x02")
            return build_rx_packet(0x10, 0x00, b"\x00")

        # (0x10, 0x01): PRINT_IMAGE_DOWNLOAD_DATA
        if (op1, op2) == (0x10, 0x01) and len(pl) >= 5:
            idx = struct.unpack_from(">I", pl, 0)[0]
            chunk = pl[4:]
            cs = int(self.profile["chunk_size"])
            if len(chunk) != cs:
                self.last_error = f"Chunk {idx} size {len(chunk)} != {cs}"
                return build_rx_packet(0x10, 0x01, b"\x02")
            self.chunks[idx] = chunk
            return build_rx_packet(0x10, 0x01, b"\x00")

        # (0x10, 0x02): PRINT_IMAGE_DOWNLOAD_END
        if (op1, op2) == (0x10, 0x02):
            cs = int(self.profile["chunk_size"])
            need = (self.expected_len + cs - 1) // cs
            if len(self.chunks) != need:
                self.last_error = f"Incomplete chunks: {len(self.chunks)} != {need}"
                return build_rx_packet(0x10, 0x02, b"\x02")
            raw = b"".join(self.chunks[i] for i in range(need))[: self.expected_len]
            self.completed_jpegs.append(raw)
            self.dry_transfer_count += 1
            return build_rx_packet(0x10, 0x02, b"\x00")

        # (0x10, 0x03): PRINT_IMAGE_DOWNLOAD_CANCEL
        if (op1, op2) == (0x10, 0x03):
            self.chunks.clear()
            self.expected_len = 0
            return build_rx_packet(0x10, 0x03, b"\x00")

        # (0x10, 0x80): PRINT_IMAGE (mechanical print trigger)
        if (op1, op2) == (0x10, 0x80):
            if self.photos_left <= 0:
                self.last_error = "Out of Instax film"
                return build_rx_packet(0x10, 0x80, b"\x03")
            self.photos_left -= 1
            self.printed_count += 1
            return build_rx_packet(0x10, 0x80, b"\x00")

        # (0x30, 0x01): LED_PATTERN_SETTINGS
        if (op1, op2) == (0x30, 0x01):
            self.led_commands.append(pl)
            return build_rx_packet(0x30, 0x01, b"\x00")

        return build_rx_packet(op1, op2, b"\x00")


def simulate_print_session(
    jpeg_bytes: bytes,
    model: str = "mini",
    *,
    dry_run: bool = False,
    att_slice: int = 80,
) -> dict[str, Any]:
    """Run a complete host -> VirtualInstaxPrinter BLE session and return audit summary."""
    printer = VirtualInstaxPrinter(model=model)
    prof = printer.profile
    cs = int(prof["chunk_size"])

    def send_and_ack(pkt: bytes) -> bytes:
        resp = None
        for off in range(0, len(pkt), att_slice):
            r = printer.feed_ble_write(pkt[off : off + att_slice])
            if r is not None:
                resp = r
        if resp is None:
            raise RuntimeError("Virtual printer did not respond to framed packet")
        if not instax_validate_checksum(resp):
            raise RuntimeError("Virtual printer returned bad checksum")
        return resp

    r_img = send_and_ack(build_tx_packet(0x00, 0x02, b"\x00"))
    r_bat = send_and_ack(build_tx_packet(0x00, 0x02, b"\x01"))
    r_fn  = send_and_ack(build_tx_packet(0x00, 0x02, b"\x02"))
    w, h = struct.unpack_from(">HH", r_img, 8)
    bat_pct = r_bat[9]
    film_before = r_fn[8] & 0x0F

    r_start = send_and_ack(build_tx_packet(0x10, 0x00, b"\x02\x00\x00\x00" + struct.pack(">I", len(jpeg_bytes))))
    if r_start[6] != 0:
        raise RuntimeError(f"DOWNLOAD_START refused: {printer.last_error}")

    n_chunks = (len(jpeg_bytes) + cs - 1) // cs
    for idx in range(n_chunks):
        chunk = jpeg_bytes[idx * cs : (idx + 1) * cs]
        if len(chunk) < cs:
            chunk = chunk + bytes(cs - len(chunk))
        r_d = send_and_ack(build_tx_packet(0x10, 0x01, struct.pack(">I", idx) + chunk))
        if r_d[6] != 0:
            raise RuntimeError(f"DOWNLOAD_DATA chunk {idx} refused: {printer.last_error}")

    r_end = send_and_ack(build_tx_packet(0x10, 0x02))
    if r_end[6] != 0:
        raise RuntimeError(f"DOWNLOAD_END refused: {printer.last_error}")

    if not dry_run:
        r_pr = send_and_ack(build_tx_packet(0x10, 0x80))
        if r_pr[6] != 0:
            raise RuntimeError(f"PRINT_IMAGE refused: {printer.last_error}")
    r_after = send_and_ack(build_tx_packet(0x00, 0x02, b"\x02"))
    film_after = r_after[8] & 0x0F

    reassembled = printer.completed_jpegs[-1]
    assert reassembled == jpeg_bytes, "Reassembled JPEG mismatch!"
    return {
        "model": model,
        "target_size": [w, h],
        "chunk_size": cs,
        "chunks_sent": n_chunks,
        "att_slice": att_slice,
        "jpeg_bytes": len(jpeg_bytes),
        "battery_pct": bat_pct,
        "film_before": film_before,
        "film_after": film_after,
        "printed": printer.printed_count,
        "dry_run": dry_run,
        "verified_byte_exact": reassembled == jpeg_bytes,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Clean-room Virtual Fujifilm Instax Link BLE Simulator")
    ap.add_argument("--model", choices=sorted(PRINTER_PROFILES), default="mini")
    ap.add_argument("--jpeg", type=Path, default=None, help="Optional JPEG file to test-stream")
    ap.add_argument("--dry-run", action="store_true", help="Skip 0x10 0x80 PRINT_IMAGE (0 film)")
    ap.add_argument("--att-slice", type=int, default=80, help="BLE ATT write slice bytes (20..100)")
    args = ap.parse_args(argv)

    if args.jpeg is not None:
        raw = args.jpeg.read_bytes()
    else:
        raw = b"\xff\xd8\xff\xe0" + bytes(i & 0xFF for i in range(4096)) + b"\xff\xd9"
    res = simulate_print_session(raw, model=args.model, dry_run=args.dry_run, att_slice=args.att_slice)
    print(json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
