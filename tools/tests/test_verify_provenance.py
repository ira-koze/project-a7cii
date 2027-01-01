#!/usr/bin/env python3
"""Unit & C/Python Cross-Verification Suite for `tools/verify_provenance.py`.

Verifies:
  1. Official RFC 8032 Section 7.1 Ed25519 Test Vectors 1, 2, and 3 (pubkey, sign, verify, 1-bit tamper).
  2. Strict RFC 8032 malleability & non-canonical point rejection (`S >= L`, `y >= p`, `x == 0 & sign == 1`).
  3. Embedded deterministic C-signed fixture (`ed25519_freestanding.h` + `provenance_sign_core.h`) +
     1-bit pixel tamper rejection, size mismatch, claim tamper, wrong pubkey, malformed sidecar.
  4. Live C-to-Python cross-verification (compiles `test_provenance_sign_v1.c` via `ziglang` or `gcc`/`cc`
     when available, generates a fresh C-signed media + `.prov.json` + `PROV_PUB.KEY`, verifies authentic,
     then proves 1-bit pixel flip fails closed).
  5. CLI exit codes (`0` authentic, `1` tampered, `2` error), default `<media>.prov.json`, `--pubkey`, `--json`.

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import importlib.util
import io
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
SRC_DIR = TOOLS_DIR / "src"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import verify_provenance as VP  # noqa: E402


# Exact C-signed fixture emitted by tools/tests/test_provenance_sign_v1.c (--emit-fixture)
C_FIXTURE_MEDIA_LEN = 49157
C_FIXTURE_SHA256 = "fd6e4c2d866a9b6a5cac2077f21f738bee1ea18ae423cc8f8f3185433ea95dbd"
C_FIXTURE_PUBKEY = "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025"
C_FIXTURE_SIG = (
    "46841673fb5cc8459e23e06fcd86153c2370ba15b4fa0e629366061ea52d09bd"
    "2835dbd5e3077a6e53b07e2fc2ffbfe8556cd8b310f3bcc1341386ac8868080d"
)
C_FIXTURE_SIDECAR = (
    '{"claim":{"schema":"a7cii-prov-v1","camera":"ILCE-7CM2","fw":"2.01",'
    '"file":"DSC00777.JPG","size":49157,'
    f'"sha256":"{C_FIXTURE_SHA256}","utc":1798765432,"pubkey":"{C_FIXTURE_PUBKEY}"'
    f'}},"sig":"{C_FIXTURE_SIG}"}}\n'
)


def _make_c_fixture_media_bytes() -> bytes:
    return bytes(((i * 37) ^ (i >> 5) ^ 0x5A) & 0xFF for i in range(C_FIXTURE_MEDIA_LEN))


def _find_c_compiler() -> list[str] | None:
    if importlib.util.find_spec("ziglang") is not None:
        return [sys.executable, "-B", "-m", "ziglang", "cc"]
    for cc in ("gcc", "clang", "cc"):
        found = shutil.which(cc)
        if found:
            return [found]
    return None


class TestRFC8032Ed25519(unittest.TestCase):
    VECTORS = (
        (
            "TEST1",
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
            "",
            "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
            "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b",
        ),
        (
            "TEST2",
            "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
            "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
            "72",
            "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
        ),
        (
            "TEST3",
            "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
            "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
            "af82",
            "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
            "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a",
        ),
    )

    def test_rfc8032_vectors_1_2_3(self):
        for name, sk_h, pk_h, msg_h, sig_h in self.VECTORS:
            with self.subTest(vector=name):
                sk = bytes.fromhex(sk_h)
                exp_pk = bytes.fromhex(pk_h)
                msg = bytes.fromhex(msg_h)
                exp_sig = bytes.fromhex(sig_h)

                got_pk = VP.ed25519_pubkey(sk)
                self.assertEqual(got_pk, exp_pk)
                got_sig = VP.ed25519_sign(sk, msg)
                self.assertEqual(got_sig, exp_sig)
                self.assertTrue(VP.ed25519_verify(got_pk, msg, got_sig))

                # 1-bit tamper on R, S, pk, msg
                bad_r = bytearray(got_sig)
                bad_r[0] ^= 0x01
                self.assertFalse(VP.ed25519_verify(got_pk, msg, bytes(bad_r)))

                bad_s = bytearray(got_sig)
                bad_s[63] ^= 0x01
                self.assertFalse(VP.ed25519_verify(got_pk, msg, bytes(bad_s)))

                bad_pk = bytearray(got_pk)
                bad_pk[7] ^= 0x10
                self.assertFalse(VP.ed25519_verify(bytes(bad_pk), msg, got_sig))

                self.assertFalse(VP.ed25519_verify(got_pk, msg + b"\x00", got_sig))

    def test_strict_malleability_and_non_canonical_rejections(self):
        sk = bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60")
        pk = VP.ed25519_pubkey(sk)
        msg = b"Sony ILCE-7CM2"
        sig = VP.ed25519_sign(sk, msg)
        self.assertTrue(VP.ed25519_verify(pk, msg, sig))

        # S + L >= L must fail closed
        s_val = int.from_bytes(sig[32:], "little")
        mal_s = (s_val + VP._L).to_bytes(32, "little")
        self.assertFalse(VP.ed25519_verify(pk, msg, sig[:32] + mal_s))
        # Exact S == L must fail closed
        self.assertFalse(VP.ed25519_verify(pk, msg, sig[:32] + VP._L.to_bytes(32, "little")))
        # Non-canonical y == p must fail closed
        noncanon_y = VP._P.to_bytes(32, "little")
        self.assertFalse(VP.ed25519_verify(noncanon_y, msg, sig))
        # x == 0 with sign bit == 1 (y = 1, sign = 1) must fail closed
        bad_zero_x = bytearray(32)
        bad_zero_x[0] = 1
        bad_zero_x[31] = 0x80
        self.assertFalse(VP.ed25519_verify(bytes(bad_zero_x), msg, sig))


class TestProvenanceVerifierAndCrossVerify(unittest.TestCase):
    def test_embedded_c_signed_fixture_and_1bit_tamper(self):
        media = _make_c_fixture_media_bytes()
        res = VP.verify_bytes_provenance(media, C_FIXTURE_SIDECAR, pubkey_hex=C_FIXTURE_PUBKEY)
        self.assertTrue(res["verified"])
        self.assertEqual(res["status"], "VERIFIED AUTHENTIC")
        self.assertEqual(res["reason"], "ok")
        self.assertTrue(res["sha256_match"])
        self.assertTrue(res["size_match"])
        self.assertTrue(res["sig_valid"])
        self.assertTrue(res["pubkey_match"])
        self.assertEqual(res["actual_sha256"], C_FIXTURE_SHA256)
        self.assertEqual(res["actual_size"], C_FIXTURE_MEDIA_LEN)
        self.assertEqual(res["claim"]["file"], "DSC00777.JPG")

        # 1-bit pixel tamper -> MUST FAIL CLOSED
        tampered = bytearray(media)
        tampered[25000] ^= 0x01
        bad = VP.verify_bytes_provenance(bytes(tampered), C_FIXTURE_SIDECAR, pubkey_hex=C_FIXTURE_PUBKEY)
        self.assertFalse(bad["verified"])
        self.assertEqual(bad["status"], "TAMPERED")
        self.assertEqual(bad["reason"], "sha256_mismatch")
        self.assertFalse(bad["sha256_match"])
        self.assertTrue(bad["sig_valid"])

        # Re-hash tampered media into sidecar without private key -> signature MUST FAIL CLOSED
        forged_sc = C_FIXTURE_SIDECAR.replace(C_FIXTURE_SHA256, bad["actual_sha256"])
        forged = VP.verify_bytes_provenance(bytes(tampered), forged_sc, pubkey_hex=C_FIXTURE_PUBKEY)
        self.assertFalse(forged["verified"])
        self.assertEqual(forged["status"], "TAMPERED")
        self.assertEqual(forged["reason"], "invalid_signature")
        self.assertTrue(forged["sha256_match"])
        self.assertFalse(forged["sig_valid"])

        # Wrong expected pubkey -> MUST FAIL CLOSED
        wrong_pk = "00" * 32
        pk_bad = VP.verify_bytes_provenance(media, C_FIXTURE_SIDECAR, pubkey_hex=wrong_pk)
        self.assertFalse(pk_bad["verified"])
        self.assertEqual(pk_bad["reason"], "pubkey_mismatch")
        self.assertFalse(pk_bad["pubkey_match"])

        # Truncated media -> size_mismatch / sha256_mismatch
        trunc = VP.verify_bytes_provenance(media[:-1], C_FIXTURE_SIDECAR)
        self.assertFalse(trunc["verified"])
        self.assertFalse(trunc["size_match"])
        self.assertFalse(trunc["sha256_match"])

    def test_malformed_sidecar_and_extra_keys_fail_closed(self):
        media = b"sample-media"
        self.assertEqual(VP.verify_bytes_provenance(media, "{bad json")["reason"], "invalid_sidecar_json")
        self.assertEqual(VP.verify_bytes_provenance(media, "[]")["reason"], "invalid_sidecar_json")
        self.assertEqual(VP.verify_bytes_provenance(media, "{}")["reason"], "invalid_schema")

        # Extra smuggled key inside claim must fail closed
        doc = json.loads(C_FIXTURE_SIDECAR)
        doc["claim"]["extra"] = "smuggled"
        res = VP.verify_bytes_provenance(_make_c_fixture_media_bytes(), json.dumps(doc))
        self.assertFalse(res["verified"])
        self.assertEqual(res["reason"], "invalid_schema")

        # Bad pubkey hex format
        res_pk = VP.verify_bytes_provenance(media, C_FIXTURE_SIDECAR, pubkey_hex="not-hex")
        self.assertFalse(res_pk["verified"])
        self.assertEqual(res_pk["reason"], "invalid_pubkey")

    def test_file_streaming_and_cli_exit_codes(self):
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            # 150 KB file exercises multi-chunk streaming (> 2x 64 KB chunks)
            seed = bytes.fromhex("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb")
            pk_hex = VP.ed25519_pubkey(seed).hex()
            media_bytes = bytes((i * 29 + 3) & 0xFF for i in range(150000))
            mp = td_p / "C0042.MP4"
            sp = td_p / "C0042.MP4.prov.json"
            pp = td_p / "PROV_PUB.KEY"
            mp.write_bytes(media_bytes)
            pp.write_text(pk_hex + "\n", encoding="utf-8")

            import hashlib
            claim = {
                "schema": VP.SCHEMA_ID,
                "camera": "ILCE-7CM2",
                "fw": "2.01",
                "file": mp.name,
                "size": len(media_bytes),
                "sha256": hashlib.sha256(media_bytes).hexdigest(),
                "utc": 1798765432,
                "pubkey": pk_hex,
            }
            sc = VP.sign_claim_dict(seed, claim)
            sp.write_text(json.dumps(sc, separators=(",", ":")) + "\n", encoding="utf-8")

            # CLI authentic -> exit 0
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = VP.main([str(mp), "--pubkey", str(pp), "--json"])
            self.assertEqual(rc, 0)
            out = json.loads(buf.getvalue())
            self.assertTrue(out["verified"])
            self.assertEqual(out["status"], "VERIFIED AUTHENTIC")

            # Flip 1 bit in media file -> CLI exit 1 (TAMPERED)
            tbuf = bytearray(media_bytes)
            tbuf[131072] ^= 0x80
            mp.write_bytes(bytes(tbuf))
            buf2 = io.StringIO()
            with redirect_stdout(buf2):
                rc2 = VP.main([str(mp), "--pubkey", pk_hex, "--json"])
            self.assertEqual(rc2, 1)
            out2 = json.loads(buf2.getvalue())
            self.assertFalse(out2["verified"])
            self.assertEqual(out2["status"], "TAMPERED")

            # Missing media -> CLI exit 2 (ERROR)
            buf3 = io.StringIO()
            with redirect_stdout(buf3):
                rc3 = VP.main([str(td_p / "NO_SUCH.JPG")])
            self.assertEqual(rc3, 2)

    def test_live_c_signer_to_python_verifier_cross_check(self):
        cc = _find_c_compiler()
        if cc is None:
            self.skipTest("No C compiler (ziglang/gcc/clang) available in PATH")
        test_c = TESTS_DIR / "test_provenance_sign_v1.c"
        with tempfile.TemporaryDirectory() as td:
            td_p = Path(td)
            exe = td_p / ("prov_fixture_gen.exe" if sys.platform == "win32" else "prov_fixture_gen")
            r_cc = subprocess.run(
                cc + ["-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST=1",
                      f"-I{SRC_DIR}", str(test_c), "-o", str(exe)],
                capture_output=True, text=True, timeout=90,
            )
            self.assertEqual(r_cc.returncode, 0, f"C compile failed:\n{r_cc.stderr}")
            r_run = subprocess.run([str(exe), "--emit-fixture", str(td_p)], capture_output=True, text=True, timeout=30)
            self.assertEqual(r_run.returncode, 0, f"C fixture gen failed:\n{r_run.stderr}")

            mp = td_p / "DSC00777.JPG"
            sp = td_p / "DSC00777.JPG.prov.json"
            pk = (td_p / "PROV_PUB.KEY").read_text(encoding="utf-8").strip()

            res = VP.verify_media_provenance(mp, sp, pubkey_hex=pk)
            self.assertTrue(res["verified"], f"C->Python cross-verify failed: {res}")
            self.assertEqual(res["status"], "VERIFIED AUTHENTIC")
            self.assertTrue(res["sha256_match"])
            self.assertTrue(res["sig_valid"])
            self.assertTrue(res["pubkey_match"])

            # Flip 1 bit in the C-generated media file -> Python MUST detect tamper!
            raw = bytearray(mp.read_bytes())
            raw[len(raw) // 2] ^= 0x01
            mp.write_bytes(bytes(raw))
            bad = VP.verify_media_provenance(mp, sp, pubkey_hex=pk)
            self.assertFalse(bad["verified"])
            self.assertEqual(bad["status"], "TAMPERED")
            self.assertFalse(bad["sha256_match"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
