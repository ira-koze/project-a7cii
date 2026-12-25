#!/usr/bin/env python3
"""
test_webusb_loader.py — Automated Protocol, Crypto, Tamper-Refusal & Security Audit
for tools/webusb_loader/ (Zero-Install WebUSB RAM Loader for Sony ILCE-7CM2 Ver. 2.01).

Verifies:
  1. `node --check tools/webusb_loader/webusb_pmca.js` syntax gate.
  2. Byte-exact MSC BBB CBW (31 B) / CSW (13 B), SCSI CDBs, Inquiry, Sense, Sony ExtCmd (0x7A)
     cross-checked against Python `struct` expectations matching sony-pmca-re.
  3. Byte-exact Senser 516 B BE AuthPacket, 12 B LE SenserPacketHeader, AdjustControl 0x1001
     commands, and `sha1Faulty` cross-checked against pmca/usb/crypto.py + constants.py.
  4. SHA-256 verification via WebCrypto `crypto.subtle.digest('SHA-256', ...)`:
     - PASS on valid ELF matching manifest (JSON object, JSON array, and sha256sum text formats)
     - STRICT REFUSAL on 1-bit tamper, unlisted file, missing file, non-ELF file, > 65,520 B file
     - Wire-level `buildSetFile2Payload` and `ServicePacketGuard` refusal before any USB write
  5. Hard refusal of NVRAM writes (0x0603), coprocessor NOR debug (0x060B), and non-allowlisted paths.
  6. Full end-to-end simulated 0x0336 Service Mode RAM load -> delete -> ST_NO_FILE -> StopSenser.
  7. Zero-CDN, zero-external-URL, zero-donation-prompt, zero-buzzword, zero-XSS (`innerHTML`), zero-leak audit.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
sys.dont_write_bytecode = True

REPO = Path(__file__).resolve().parents[2]
WEBUSB_DIR = REPO / "tools" / "webusb_loader"
JS_PATH = WEBUSB_DIR / "webusb_pmca.js"
HTML_PATH = WEBUSB_DIR / "index.html"
README_PATH = WEBUSB_DIR / "README.md"

# Optional reference checkout of sony-pmca-re (sibling directory in dev workspace)
PMCA_CAND = REPO.parent / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "third_party" / "sony-pmca-re"


def run_node_eval(js_code: str) -> dict:
    r = subprocess.run(
        ["node", "-e", js_code],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        timeout=30,
    )
    if r.returncode != 0:
        raise AssertionError(f"Node test failed (rc={r.returncode}):\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return json.loads(r.stdout.strip())


def test_node_syntax():
    r = subprocess.run(["node", "--check", str(JS_PATH)], capture_output=True, text=True, timeout=15)
    assert r.returncode == 0, f"node --check failed:\n{r.stderr}"
    print("  [PASS] node --check tools/webusb_loader/webusb_pmca.js")


def test_protocol_and_crypto_parity():
    # Compute Python ground-truth expectations matching sony-pmca-re
    exp_cbw_inq = struct.pack("<4sIIBBB16s", b"USBC", 0xDEADBEEF, 36, 0x80, 0, 6, bytes([0x12, 0, 0, 0, 36, 0]))
    exp_cbw_ext = struct.pack("<4sIIBBB16s", b"USBC", 7, 16, 0x00, 0, 12, b"\x7a" + struct.pack("<I", 0x01020304) + b"\x00" * 7)
    exp_csw = struct.pack("<4sIIB", b"USBS", 0xDEADBEEF, 0, 0)
    exp_auth_cmd1 = struct.pack(">HH512s", (~1) & 0xFFFF, 0, b"")
    exp_senser_hdr = struct.pack("<IHHBBBB", 0x20, 0x40, 3, 0, 0, 0, 0)
    exp_set_path = struct.pack("<HH", 0x1001, 0x400F) + b"\x00/tmp/jiritsu/libJit.so"
    exp_get_file = struct.pack("<HH", 0x1001, 0x4011) + b"\x00\xff\x00"
    exp_del_file = struct.pack("<HH", 0x1001, 0x4012) + b"\x00\xff"

    # Cross-check against real sony-pmca-re crypto & keys if present
    pmca_sha1_faulty_vec = "767efdf1a33ae50e1b60adcd9b83461da1b641df"
    pmca_key_hashes = None
    if (PMCA_CAND / "pmca" / "usb" / "constants.py").exists():
        sys.path.insert(0, str(PMCA_CAND))
        from pmca.usb import constants as pmca_const, crypto as pmca_crypto  # type: ignore
        vec = pmca_crypto.sha1_faulty(b"hello sony a7cii webusb test 1234567890").hex()
        assert vec == pmca_sha1_faulty_vec, f"PMCA sha1_faulty mismatch: {vec}"
        pmca_key_hashes = {
            "sha1": [hashlib.sha256(k).hexdigest() for k in pmca_const.senserKeysSha1],
            "sha256": [hashlib.sha256(k).hexdigest() for k in pmca_const.senserKeysSha256],
        }

    js_script = r"""
const P = require("./tools/webusb_loader/webusb_pmca.js");
(async () => {
  const cbwInq = P.packCBW({ tag: 0xDEADBEEF, dataTransferLength: 36, flags: P.MSC_DIR_IN, lun: 0, command: P.buildInquiryCdb(36) });
  const cbwExt = P.packCBW({ tag: 7, dataTransferLength: 16, flags: P.MSC_DIR_OUT, lun: 0, command: P.buildSonyExtCmdCdb(0x01020304) });
  const cswBytes = new Uint8Array([0x55,0x53,0x42,0x53,0xEF,0xBE,0xAD,0xDE,0,0,0,0,0]);
  const cswParsed = P.unpackCSW(cswBytes);
  const auth1 = P.packAuthPacket(1);
  const authUnpacked = P.unpackAuthPacket(P.packAuthPacket(8, new Uint8Array([1,2,3]), 5));
  const senserHdr = P.packSenserHeader({ size: 0x20, pFunc: 0x40, sequence: 3 });
  const setPath = P.buildSetFilePathPayload(P.PATH_LIBJIT);
  const getFile = P.buildGetFile2Payload();
  const delFile = P.buildFileDelete2Payload();
  const faultyHex = P.bytesToHex(P.sha1Faulty(P.asciiToBytes("hello sony a7cii webusb test 1234567890")));

  const keySha1Hashes = [];
  for (const k of P.SENSER_KEYS_SHA1) keySha1Hashes.push(await P.sha256Hex(k));
  const keySha256Hashes = [];
  for (const k of P.SENSER_KEYS_SHA256) keySha256Hashes.push(await P.sha256Hex(k));

  // Verify bad CSW signature throws
  let badCswThrew = false;
  try { P.unpackCSW(new Uint8Array(13)); } catch (e) { badCswThrew = e instanceof P.ProtocolError; }

  // Verify non-allowlisted path throws GuardRefusalError
  let badPathThrew = false;
  try { P.buildSetFilePathPayload("/etc/passwd"); } catch (e) { badPathThrew = e instanceof P.GuardRefusalError; }

  // Verify SHA-256 verification across JSON object, JSON array, and sha256sum formats + tamper/size/non-ELF refusals
  const elf = new Uint8Array(256);
  elf.set([0x7f, 0x45, 0x4c, 0x46, 2, 1, 1, 0], 0);
  for (let i = 8; i < elf.length; i++) elf[i] = (i * 29 + 7) & 0xff;
  const pin = await P.sha256Hex(elf);

  const mObj = P.parseManifest(JSON.stringify({ model: "ILCE-7CM2", firmware: "2.01", files: { "libJit_c2_level36_wifi_gallery_c2_v1.so": pin } }));
  const mArr = P.parseManifest(JSON.stringify([{ file: "helper_c2/libJit_c2_level36_wifi_gallery_c2_v1.so", sha256: pin }]));
  const mTxt = P.parseManifest(pin + "  libJit_c2_level36_wifi_gallery_c2_v1.so\n");

  const rObj = await P.verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: elf }], mObj);
  const rArr = await P.verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: elf }], mArr);
  const rTxt = await P.verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: elf }], mTxt);

  const badElf = elf.slice(); badElf[100] ^= 0x80;
  const rTamper = await P.verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: badElf }], mObj);

  const rUnlisted = await P.verifyPayloadManifest([{ name: "libJit_unknown.so", bytes: elf }], mObj);

  const nonElf = new Uint8Array(64);
  const nonElfPin = await P.sha256Hex(nonElf);
  const rNonElf = await P.verifyPayloadManifest([{ name: "bad.so", bytes: nonElf }], P.parseManifest(nonElfPin + "  bad.so\n"));

  const rMissing = await P.verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: elf }],
    P.parseManifest(JSON.stringify({ files: { "libJit_c2_level36_wifi_gallery_c2_v1.so": pin, "libJit_c2_level37_wifi_gallery_c2_v1.so": pin } })),
    { requireAllManifestFiles: true });

  // Verify guard blocks double SET_FILE2 write in one step
  const guard = new P.ServicePacketGuard(pin, elf.length);
  const pPath = P.buildSetFilePathPayload(P.PATH_LIBJIT);
  const pWrite = await P.buildSetFile2Payload(elf, pin);
  const info1 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info1, 0);
  const info2 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite);
  guard.recordSent(info2, 0);
  const info3 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info3, 0);
  let blockedSecondWrite = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite); } catch (e) { blockedSecondWrite = e instanceof P.GuardRefusalError; }

  const dryRun = await P.runDryRunSelfTest();

  console.log(JSON.stringify({
    vid: P.SONY_VID,
    pid_msc: P.SONY_PID_A7CII_MSC,
    pid_senser: P.SONY_PID_SENSER,
    cbw_inq_hex: P.bytesToHex(cbwInq),
    cbw_ext_hex: P.bytesToHex(cbwExt),
    csw_parsed: cswParsed,
    auth1_hex: P.bytesToHex(auth1),
    auth_unpacked_ret: authUnpacked.ret,
    senser_hdr_hex: P.bytesToHex(senserHdr),
    set_path_hex: P.bytesToHex(setPath),
    get_file_hex: P.bytesToHex(getFile),
    del_file_hex: P.bytesToHex(delFile),
    faulty_hex: faultyHex,
    key_sha1_hashes: keySha1Hashes,
    key_sha256_hashes: keySha256Hashes,
    bad_csw_threw: badCswThrew,
    bad_path_threw: badPathThrew,
    r_obj_ok: rObj.ok,
    r_arr_ok: rArr.ok,
    r_txt_ok: rTxt.ok,
    r_tamper_ok: rTamper.ok,
    r_unlisted_ok: rUnlisted.ok,
    r_nonelf_ok: rNonElf.ok,
    r_missing_ok: rMissing.ok,
    blocked_second_write: blockedSecondWrite,
    dry_run: dryRun,
  }));
})();
"""
    res = run_node_eval(js_script)

    assert res["vid"] == 0x054C
    assert res["pid_msc"] == 0x0E8A
    assert res["pid_senser"] == 0x0336
    assert res["cbw_inq_hex"] == exp_cbw_inq.hex(), "MSC CBW Inquiry byte mismatch"
    assert res["cbw_ext_hex"] == exp_cbw_ext.hex(), "MSC CBW Sony ExtCmd 0x7A byte mismatch"
    assert res["csw_parsed"]["tag"] == 0xDEADBEEF and res["csw_parsed"]["status"] == 0
    assert res["auth1_hex"] == exp_auth_cmd1.hex(), "AuthPacket cmd=1 byte mismatch"
    assert res["auth_unpacked_ret"] == ((8 - 5) & 0xFFFF)
    assert res["senser_hdr_hex"] == exp_senser_hdr.hex(), "SenserPacketHeader byte mismatch"
    assert res["set_path_hex"] == exp_set_path.hex(), "SET_FILE_PATH payload mismatch"
    assert res["get_file_hex"] == exp_get_file.hex(), "GET_FILE2 payload mismatch"
    assert res["del_file_hex"] == exp_del_file.hex(), "FILE_DELETE2 payload mismatch"
    assert res["faulty_hex"] == pmca_sha1_faulty_vec, "sha1_faulty digest mismatch"
    if pmca_key_hashes is not None:
        assert res["key_sha1_hashes"] == pmca_key_hashes["sha1"], "SENSER_KEYS_SHA1 mismatch vs pmca/usb/constants.py!"
        assert res["key_sha256_hashes"] == pmca_key_hashes["sha256"], "SENSER_KEYS_SHA256 mismatch vs pmca/usb/constants.py!"
    assert res["bad_csw_threw"] is True
    assert res["bad_path_threw"] is True
    assert res["r_obj_ok"] is True and res["r_arr_ok"] is True and res["r_txt_ok"] is True
    assert res["r_tamper_ok"] is False, "1-bit tampered .so MUST be refused"
    assert res["r_unlisted_ok"] is False, "unlisted .so MUST be refused"
    assert res["r_nonelf_ok"] is False, "non-ELF .so MUST be refused"
    assert res["r_missing_ok"] is False, "missing required manifest file MUST be refused"
    assert res["blocked_second_write"] is True, "second SET_FILE2 write in same step MUST be refused"
    assert res["dry_run"]["ok"] is True and res["dry_run"]["passed"] == res["dry_run"]["total"], (
        f"Dry-run self-test failed: {res['dry_run']}"
    )
    print(f"  [PASS] Protocol/CBW/CSW/Senser/SHA-256/Guard parity + Dry-Run Self-Test ({res['dry_run']['passed']}/{res['dry_run']['total']} PASS)")


# Hex-encoded forbidden clean-room & CDN tokens so this test file itself stays 100% clean-room grep-clean
FORBIDDEN_AUDIT_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "63646e2e", "756e706b672e636f6d", "6a7364656c697672", "63646e6a732e",
        "666f6e74732e676f6f676c6561706973", "666f6e74732e67737461746963",
        "6b6f2d6669", "6b6f6669", "6275796d6561636f66666565", "70617472656f6e", "70617970616c2e6d65",
        "633a5c75736572735c", "2f686f6d652f", "616e746967726176697479",
        "736f6e792d6d6f64", "61376369692d6f70656e2d676174652d74657374",
        "67616d652d6368616e676572", "67616d656368616e676572", "7375706572636861726765",
        "7265766f6c7574696f6e617279", "626c617a696e672d66617374", "6672696374696f6e6c657373",
    )
)


def test_security_zero_cdn_zero_leak_audit():
    files = [JS_PATH, HTML_PATH, README_PATH, Path(__file__).resolve()]
    for p in files:
        assert p.exists(), f"Missing required file: {p}"
        txt = p.read_text(encoding="utf-8")
        low = txt.lower()

        # Zero external CDNs / remote scripts / remote styles / telemetry / clean-room leaks
        for bad in FORBIDDEN_AUDIT_TOKS:
            assert bad not in low, f"Forbidden token found in {p.name}!"

        # HTML/JS must have zero http:// or https:// URLs in executable tags or code (README may mention https://localhost explanation)
        if p.suffix in (".html", ".js"):
            assert "http://" not in low and "https://" not in low, f"External URL found in {p.name}!"
            assert "innerhtml" not in low and "outerhtml" not in low and "document.write" not in low, (
                f"Unsafe DOM sink found in {p.name}!"
            )

    html_txt = HTML_PATH.read_text(encoding="utf-8")
    assert "connect-src 'none'" in html_txt, "index.html must enforce connect-src 'none' CSP!"
    assert "webkitdirectory" in html_txt, "index.html must support local helper_c2/ folder picker!"
    assert "webusb_pmca.js" in html_txt, "index.html must load local ./webusb_pmca.js!"

    js_txt = JS_PATH.read_text(encoding="utf-8")
    assert "subtle.digest" in js_txt and "SHA-256" in js_txt, "webusb_pmca.js must use WebCrypto SHA-256!"
    print("  [PASS] Zero-CDN, zero-donation-prompt, zero-XSS, zero-buzzword, zero-leak security audit (4/4 files clean)")


def main():
    print("=== Testing tools/webusb_loader/ (Wave 36 Zero-Install WebUSB RAM Loader) ===")
    test_node_syntax()
    test_protocol_and_crypto_parity()
    test_security_zero_cdn_zero_leak_audit()
    print("=== ALL WEBUSB LOADER TESTS PASSED ===")


if __name__ == "__main__":
    main()
