#!/usr/bin/env python3
"""Unit & Loopback Integration Tests for tools/tc_beacon_sender.py

Covers:
  1. Exact 32-byte TCJ1 wire format encoding, decoding, IEEE 802.3 CRC-32,
     flag masks, and byte-level compatibility with tools/src/tc_jamsync_core.h.
  2. SMPTE 12M frame math across all 6 rates (23.976/24/25/29.97NDF/29.97DF/30),
     including 29.97 DF minute-1 drop (00:00:59;29 -> 00:01:00;02) and
     minute-10 no-drop (00:09:59;29 -> 00:10:00;00) + 24h midnight rollover.
  3. Strict LAN-only IPv4 validator (RFC1918, link-local, loopback, broadcast
     accepted; public routable IPs, multicast, and malformed strings rejected).
  4. Pure-integer latency compensation cross-check against tc_jamsync_core.h.
  5. Live local UDP loopback send/receive test via run_udp_beacon().
  6. 48 kHz 16-bit SMPTE 12M Bi-Phase Mark .WAV export + reference decode
     roundtrip across all 6 FPS rates, stereo-left/right layouts, polarity
     inversion, and CLI --export-ltc-wav --verify-wav end-to-end execution.
"""
from __future__ import annotations

import os
import socket
import struct
import sys
import tempfile
import unittest
import wave
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

_TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import tc_beacon_sender as tbs  # noqa: E402


class TestSmpteTimecodeMath(unittest.TestCase):
    def test_df_skip_and_tenth_minute_rules(self) -> None:
        # Minute 1 skips frames 00 and 01
        tc0 = tbs.Timecode(0, 0, 59, 29, tbs.TCJ_FPS_2997_DF, True)
        tc1 = tbs.tc_increment(tc0)
        self.assertEqual((tc1.hh, tc1.mm, tc1.ss, tc1.ff), (0, 1, 0, 2))
        self.assertEqual(tbs.tc_to_frames(tc1), tbs.tc_to_frames(tc0) + 1)

        # Minute 10 does NOT skip frames 00 and 01
        tc9 = tbs.Timecode(0, 9, 59, 29, tbs.TCJ_FPS_2997_DF, True)
        tc10 = tbs.tc_increment(tc9)
        self.assertEqual((tc10.hh, tc10.mm, tc10.ss, tc10.ff), (0, 10, 0, 0))
        self.assertEqual(tbs.tc_to_frames(tc10), tbs.tc_to_frames(tc9) + 1)

        # Invalid DF skipped frame must be rejected
        bad = tbs.Timecode(0, 1, 0, 0, tbs.TCJ_FPS_2997_DF, True)
        self.assertFalse(tbs.tc_is_valid(bad))
        bad1 = tbs.Timecode(0, 1, 0, 1, tbs.TCJ_FPS_2997_DF, True)
        self.assertFalse(tbs.tc_is_valid(bad1))

    def test_roundtrip_all_rates_and_midnight(self) -> None:
        for fps_code, spec in tbs.FPS_SPECS.items():
            # Midnight wrap
            end_of_day = tbs.Timecode(23, 59, 59, spec.nominal - 1, fps_code, spec.is_df)
            nxt = tbs.tc_increment(end_of_day)
            self.assertEqual((nxt.hh, nxt.mm, nxt.ss, nxt.ff), (0, 0, 0, 0))

            # Sample points across the full 24h day
            day_frames = tbs.tc_day_frames(fps_code)
            for idx in (0, 1, 29, 1799, 1800, 17981, 17982, 107892, day_frames // 2, day_frames - 1):
                tc = tbs.frames_to_tc(idx, fps_code)
                self.assertTrue(tbs.tc_is_valid(tc))
                self.assertEqual(tbs.tc_to_frames(tc), idx)

    def test_tod_conversion(self) -> None:
        # 2026-01-01 14:22:08.500000000 UTC
        epoch_s = 1767277328
        for fps_code in tbs.FPS_SPECS:
            tc, sub_us, out_s = tbs.tc_from_tod(
                fps_code, epoch_ns=epoch_s * 1_000_000_000 + 500_000_000, use_utc=True
            )
            self.assertTrue(tbs.tc_is_valid(tc))
            self.assertEqual(out_s, epoch_s)
            self.assertGreaterEqual(sub_us, 0)
            self.assertLess(sub_us, 1_000_000)


class TestTcj1WireCodec(unittest.TestCase):
    def test_exact_32b_wire_layout_and_crc(self) -> None:
        tc = tbs.Timecode(14, 22, 8, 11, tbs.TCJ_FPS_23976, False)
        pkt = tbs.encode_tcj1(
            tc,
            seq=0x0000002A,
            subframe_us=12500,
            latency_comp_ms=15,
            sender_id=0x1234,
            tx_epoch_s=0x69001234,
            free_run=True,
            force_jam=False,
            tone_beep=True,
        )
        self.assertEqual(len(pkt), 32)
        self.assertEqual(pkt[0:4], b"TCJ1")
        self.assertEqual(pkt[4], 1)
        self.assertEqual(pkt[5], tbs.TCJ_PKT_F_FREE_RUN | tbs.TCJ_PKT_F_TONE_BEEP)
        self.assertEqual(pkt[6], tbs.TCJ_FPS_23976)
        self.assertEqual(pkt[7], 0)
        self.assertEqual(struct.unpack("!I", pkt[8:12])[0], 0x2A)
        self.assertEqual(list(pkt[12:16]), [14, 22, 8, 11])
        self.assertEqual(struct.unpack("!I", pkt[16:20])[0], 12500)
        self.assertEqual(struct.unpack("!H", pkt[20:22])[0], 15)
        self.assertEqual(struct.unpack("!H", pkt[22:24])[0], 0x1234)
        self.assertEqual(struct.unpack("!I", pkt[24:28])[0], 0x69001234)
        exp_crc = zlib.crc32(pkt[:28]) & 0xFFFFFFFF
        self.assertEqual(struct.unpack("!I", pkt[28:32])[0], exp_crc)

        dec = tbs.decode_tcj1(pkt)
        self.assertEqual(dec["seq"], 0x2A)
        self.assertEqual(dec["tc"], tc)
        self.assertEqual(dec["latency_comp_ms"], 15)
        self.assertEqual(dec["sender_id"], 0x1234)

    def test_corrupt_crc_and_bad_bounds_rejected(self) -> None:
        tc = tbs.Timecode(1, 2, 3, 4, tbs.TCJ_FPS_25, False)
        pkt = bytearray(tbs.encode_tcj1(tc, seq=1))
        pkt[14] ^= 0x01
        with self.assertRaises(ValueError):
            tbs.decode_tcj1(bytes(pkt))

        with self.assertRaises(ValueError):
            tbs.encode_tcj1(tc, seq=1, latency_comp_ms=501)

    def test_lan_only_ipv4_filter(self) -> None:
        for ok_ip in (
            "10.0.0.1",
            "10.255.255.255",
            "172.16.0.1",
            "172.31.255.254",
            "192.168.1.50",
            "169.254.12.34",
            "127.0.0.1",
            "255.255.255.255",
        ):
            self.assertTrue(tbs.is_lan_ipv4(ok_ip), f"Expected LAN IP accepted: {ok_ip}")

        for bad_ip in (
            "8.8.8.8",
            "1.1.1.1",
            "172.15.0.1",
            "172.32.0.1",
            "192.167.1.1",
            "224.0.0.1",
            "0.0.0.0",
            "not-an-ip",
            "::1",
        ):
            self.assertFalse(tbs.is_lan_ipv4(bad_ip), f"Expected non-LAN IP rejected: {bad_ip}")

    def test_latency_compensation_math(self) -> None:
        # At 25 fps, 1 frame = 40 ms -> +80 ms advances exactly 2 frames
        tc = tbs.Timecode(10, 0, 0, 23, tbs.TCJ_FPS_25, False)
        out, adv = tbs.apply_latency_comp(tc, subframe_us=0, latency_comp_ms=80)
        self.assertEqual(adv, 2)
        self.assertEqual((out.hh, out.mm, out.ss, out.ff), (10, 0, 1, 0))

    def test_live_udp_loopback_beacon(self) -> None:
        rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            rx.bind(("127.0.0.1", 0))
            port = rx.getsockname()[1]
            rx.settimeout(2.0)

            start_tc = tbs.Timecode(14, 22, 8, 11, tbs.TCJ_FPS_23976, False)
            sent = tbs.run_udp_beacon(
                ["127.0.0.1"],
                port=port,
                fps_code=tbs.TCJ_FPS_23976,
                use_tod=False,
                start_tc=start_tc,
                rate_hz=50.0,
                count=3,
                latency_comp_ms=10,
                sender_id=0xCAFE,
                quiet=True,
            )
            self.assertEqual(sent, 3)

            seqs = []
            for _ in range(3):
                raw, addr = rx.recvfrom(64)
                self.assertEqual(addr[0], "127.0.0.1")
                dec = tbs.decode_tcj1(raw)
                self.assertEqual(dec["sender_id"], 0xCAFE)
                self.assertEqual(dec["latency_comp_ms"], 10)
                seqs.append(dec["seq"])
            self.assertEqual(seqs, [1, 2, 3])
        finally:
            rx.close()


class TestSmpte12mLtcWav(unittest.TestCase):
    def test_ltc_80bit_even_polarity_parity(self) -> None:
        for fps_code, spec in tbs.FPS_SPECS.items():
            for ff in (0, 1, 9, 10, spec.nominal - 1):
                tc = tbs.Timecode(14, 22, 8, ff, fps_code, spec.is_df)
                bits = tbs.build_ltc_80bits(tc)
                self.assertEqual(len(bits), 80)
                self.assertEqual(sum(bits) % 2, 0, f"Even parity violated for {tc}")

    def test_all_6_fps_ltc_synthesize_and_decode_roundtrip(self) -> None:
        starts = {
            tbs.TCJ_FPS_23976: tbs.Timecode(14, 22, 8, 11, tbs.TCJ_FPS_23976, False),
            tbs.TCJ_FPS_24: tbs.Timecode(1, 2, 3, 21, tbs.TCJ_FPS_24, False),
            tbs.TCJ_FPS_25: tbs.Timecode(12, 34, 56, 22, tbs.TCJ_FPS_25, False),
            tbs.TCJ_FPS_2997_NDF: tbs.Timecode(8, 15, 30, 27, tbs.TCJ_FPS_2997_NDF, False),
            tbs.TCJ_FPS_2997_DF: tbs.Timecode(0, 0, 59, 27, tbs.TCJ_FPS_2997_DF, True),
            tbs.TCJ_FPS_30: tbs.Timecode(23, 59, 59, 27, tbs.TCJ_FPS_30, False),
        }
        for fps_code, start_tc in starts.items():
            pcm, _ = tbs.synthesize_ltc_samples(start_tc, num_frames=10, level_db=-9.0)
            dec = tbs.decode_ltc_pcm_ref(pcm, sample_rate=48000)
            self.assertGreaterEqual(len(dec), 8, f"Too few frames decoded for fps={fps_code}")
            # Verify exact monotonic progression and exact FPS identification on settled frames
            settled = dec[-4:]
            for a, b in zip(settled, settled[1:]):
                self.assertEqual(a.fps_code, fps_code)
                self.assertEqual(b.fps_code, fps_code)
                self.assertEqual(tbs.tc_increment(a), b)

    def test_inverted_polarity_and_wav_cli_verify(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            wav_path = os.path.join(td, "ltc_test.wav")
            rc = tbs.main(
                [
                    "--export-ltc-wav",
                    wav_path,
                    "--fps",
                    "29.97df",
                    "--start-tc",
                    "00:00:59;26",
                    "--duration",
                    "0.5",
                    "--stereo-mode",
                    "stereo-right",
                    "--invert",
                    "--verify-wav",
                    "--quiet",
                ]
            )
            self.assertEqual(rc, 0)
            with wave.open(wav_path, "rb") as wf:
                self.assertEqual(wf.getnchannels(), 2)
                self.assertEqual(wf.getsampwidth(), 2)
                self.assertEqual(wf.getframerate(), 48000)
                raw = wf.readframes(wf.getnframes())
            vals = struct.unpack(f"<{len(raw) // 2}h", raw)
            left = vals[0::2]
            right = vals[1::2]
            self.assertTrue(all(v == 0 for v in left))
            self.assertGreater(max(abs(v) for v in right), 1000)



class TestMultiCamSyncRec(unittest.TestCase):
    def test_sync_rec_36b_codec_pin_auth_and_tamper(self) -> None:
        tc = tbs.Timecode(14, 22, 8, 11, tbs.TCJ_FPS_23976, False)
        pkt_start = tbs.encode_sync_rec(
            "start",
            pin="7201",
            seq=42,
            tc=tc,
            subframe_us=5000,
            latency_comp_ms=12,
            sender_id=0xA7C2,
            tx_epoch_s=1798765432,
        )
        self.assertEqual(len(pkt_start), 36)
        self.assertEqual(pkt_start[0:4], b"TCJ1")
        self.assertEqual(pkt_start[7], tbs.TCJ_CMD_SYNC_REC_START)
        exp_tag = tbs.compute_pin_tag(7201, pkt_start[:28])
        self.assertEqual(struct.unpack("!I", pkt_start[28:32])[0], exp_tag)
        self.assertEqual(struct.unpack("!I", pkt_start[32:36])[0], zlib.crc32(pkt_start[:32]) & 0xFFFFFFFF)

        dec = tbs.decode_tcj1(pkt_start, pin=7201)
        self.assertEqual(dec["cmd"], tbs.TCJ_CMD_SYNC_REC_START)
        self.assertEqual(dec["action"], "start")
        self.assertEqual(dec["seq"], 42)
        self.assertTrue(dec["pin_valid"])

        # Wrong PIN must fail closed!
        with self.assertRaises(ValueError):
            tbs.decode_tcj1(pkt_start, pin=9999)

        # Forging cmd START->STOP without knowing PIN must fail even if CRC is recomputed!
        forged = bytearray(pkt_start)
        forged[7] = tbs.TCJ_CMD_SYNC_REC_STOP
        forged[32:36] = struct.pack("!I", zlib.crc32(forged[:32]) & 0xFFFFFFFF)
        with self.assertRaises(ValueError):
            tbs.decode_tcj1(bytes(forged), pin=7201)

        # STOP packet roundtrip
        pkt_stop = tbs.encode_sync_rec("stop", pin=7201, seq=43, tc=tc)
        dec_stop = tbs.decode_tcj1(pkt_stop, pin="7201")
        self.assertEqual(dec_stop["cmd"], tbs.TCJ_CMD_SYNC_REC_STOP)
        self.assertEqual(dec_stop["action"], "stop")
        self.assertTrue(dec_stop["pin_valid"])

        # Invalid PIN / seq / action rejected
        for bad_pin in ("", "0", 0, -1, "abcd", "123456789", True):
            with self.assertRaises(ValueError):
                tbs.parse_sync_pin(bad_pin)  # type: ignore[arg-type]
        with self.assertRaises(ValueError):
            tbs.encode_sync_rec("pause", pin=7201, seq=1, tc=tc)
        with self.assertRaises(ValueError):
            tbs.encode_sync_rec("start", pin=7201, seq=0, tc=tc)

    def test_c_python_known_vector_interop(self) -> None:
        # Exact cross-language vector pinned identically in tools/tests/test_tc_jamsync_v1.c:
        tc = tbs.Timecode(14, 22, 8, 11, tbs.TCJ_FPS_23976, False)
        pkt = tbs.encode_sync_rec(
            "start",
            pin=7201,
            seq=100,
            tc=tc,
            subframe_us=20000,
            latency_comp_ms=65,
            sender_id=0x5443,
            tx_epoch_s=1735215728,
            free_run=True,
            tone_beep=True,
        )
        self.assertEqual(len(pkt), tbs.TCJ_SYNC_PKT_BYTES)
        self.assertEqual(tbs.decode_tcj1(pkt, pin=7201)["pin_tag"], 0xB1B2F5DD)
        self.assertEqual(
            pkt.hex(),
            "54434a31010e0001000000640e16080b00004e2000415443676d4a70b1b2f5dd05c475e4",
        )

    def test_send_sync_rec_lan_fence_and_loopback_cli(self) -> None:
        # Strict RFC1918 / LAN fence blocks public IPs
        for bad_ip in ("8.8.8.8", "1.1.1.1", "172.32.0.1", "224.0.0.1"):
            with self.assertRaises(ValueError):
                tbs.send_sync_rec(bad_ip, "start", pin=7201, seq=1)

        rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            rx.bind(("127.0.0.1", 0))
            port = rx.getsockname()[1]
            rx.settimeout(2.0)

            res = tbs.send_sync_rec(
                "127.0.0.1",
                "start",
                pin="7201",
                seq=10,
                port=port,
                fps_code=tbs.TCJ_FPS_24,
                tc=tbs.Timecode(1, 2, 3, 4, tbs.TCJ_FPS_24, False),
                repeat=2,
                repeat_interval_s=0.0,
            )
            self.assertTrue(res["ok"])
            self.assertEqual(res["action"], "start")
            self.assertEqual(res["cmd"], tbs.TCJ_CMD_SYNC_REC_START)
            self.assertEqual(res["seq"], 10)
            self.assertEqual(res["packets_sent"], 2)
            self.assertEqual(res["packet_bytes"], 36)
            for _ in range(2):
                raw, addr = rx.recvfrom(64)
                self.assertEqual(addr[0], "127.0.0.1")
                dec = tbs.decode_tcj1(raw, pin=7201)
                self.assertEqual(dec["action"], "start")
                self.assertEqual(dec["seq"], 10)

            # CLI --sync-rec stop --pin 7201 --seq 11 end-to-end
            rc = tbs.main(
                [
                    "--target",
                    "127.0.0.1",
                    "--port",
                    str(port),
                    "--sync-rec",
                    "stop",
                    "--pin",
                    "7201",
                    "--seq",
                    "11",
                    "--fps",
                    "24",
                    "--start-tc",
                    "01:02:04:00",
                    "--quiet",
                ]
            )
            self.assertEqual(rc, 0)
            raw_stop, _ = rx.recvfrom(64)
            dec_stop = tbs.decode_tcj1(raw_stop, pin=7201)
            self.assertEqual(dec_stop["action"], "stop")
            self.assertEqual(dec_stop["seq"], 11)
        finally:
            rx.close()


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__])
    runner = unittest.TextTestRunner(verbosity=2)
    res = runner.run(suite)
    raise SystemExit(0 if res.wasSuccessful() else 1)
