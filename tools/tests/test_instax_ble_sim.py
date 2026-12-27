#!/usr/bin/env python3
"""Unit tests for tools/instax_ble_sim.py (Virtual Instax Link BLE Printer Simulator)."""
from __future__ import annotations

import pathlib
import sys
import unittest

sys.dont_write_bytecode = True

TOOLS_DIR = pathlib.Path(__file__).resolve().parent.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import instax_ble_sim as S  # noqa: E402


class TestInstaxBleSimulator(unittest.TestCase):
    def test_checksum_ones_complement_and_tamper_rejection(self) -> None:
        pkt = S.build_tx_packet(0x00, 0x02, b"\x02")
        self.assertEqual(pkt[:2], b"\x41\x62")
        self.assertEqual(len(pkt), 8)
        self.assertEqual(pkt[-1], 0x50)
        self.assertTrue(S.instax_validate_checksum(pkt))
        tampered = bytearray(pkt)
        tampered[6] ^= 0x01
        self.assertFalse(S.instax_validate_checksum(bytes(tampered)))

    def test_all_three_models_live_and_dry_run_byte_exact(self) -> None:
        sample = b"\xff\xd8\xff\xe0" + bytes((i * 37 + 11) & 0xFF for i in range(3850)) + b"\xff\xd9"
        for model, exp_wh, att in [
            ("mini", [600, 800], 80),
            ("square", [800, 800], 100),
            ("wide", [1260, 840], 20),
        ]:
            live = S.simulate_print_session(sample, model=model, dry_run=False, att_slice=att)
            self.assertTrue(live["verified_byte_exact"])
            self.assertEqual(live["target_size"], exp_wh)
            self.assertEqual(live["printed"], 1)
            self.assertEqual(live["film_before"] - live["film_after"], 1)

            dry = S.simulate_print_session(sample, model=model, dry_run=True, att_slice=att)
            self.assertTrue(dry["verified_byte_exact"])
            self.assertEqual(dry["printed"], 0)
            self.assertEqual(dry["film_before"], dry["film_after"])

    def test_rejects_oversized_jpeg_and_out_of_film(self) -> None:
        huge = b"\xff\xd8" + b"\x00" * 110_000 + b"\xff\xd9"
        with self.assertRaises(RuntimeError):
            S.simulate_print_session(huge, model="mini")

        p = S.VirtualInstaxPrinter(model="mini", photos_left=0)
        resp = p.feed_ble_write(S.build_tx_packet(0x10, 0x80))
        self.assertIsNotNone(resp)
        assert resp is not None
        self.assertEqual(resp[6], 0x03)
        self.assertEqual(p.printed_count, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
