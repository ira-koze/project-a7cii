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

  // Verify guard blocks SET_FILE2 and FILE_DELETE2 BEFORE 5-partition identity verification,
  // AND blocks double SET_FILE2 write after identity verification, AND keeps all 5 identity paths read-only.
  const guard = new P.ServicePacketGuard(pin, elf.length);
  const pPath = P.buildSetFilePathPayload(P.PATH_LIBJIT);
  const pWrite = await P.buildSetFile2Payload(elf, pin);
  const pDel = P.buildFileDelete2Payload();
  const infoPre = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(infoPre, 0, P.ST_OK);
  let blockedWriteBeforeId = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite); } catch (e) { blockedWriteBeforeId = e instanceof P.GuardRefusalError; }
  let blockedDeleteBeforeId = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pDel); } catch (e) { blockedDeleteBeforeId = e instanceof P.GuardRefusalError; }

  const canonicalSummary = {
    verified: true,
    model: P.EXPECTED_MODEL,
    firmware: P.EXPECTED_FIRMWARE,
    buildId: P.EXPECTED_BUILD_ID,
    chassis: P.EXPECTED_CHASSIS,
    probes: P.IDENTITY_PROBES.map((pr) => ({
      path: pr.path,
      bytes: pr.expectedLen,
      sha256: pr.expectedSha256,
      ok: true,
    })),
  };
  guard.markIdentityVerified(canonicalSummary);
  const info1 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info1, 0, P.ST_OK);
  const info2 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite);
  guard.recordSent(info2, 0, P.ST_OK);
  const info3 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info3, 0, P.ST_OK);
  let blockedSecondWrite = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite); } catch (e) { blockedSecondWrite = e instanceof P.GuardRefusalError; }

  // All 5 identity paths must remain strictly read-only (refuse FILE_DELETE2 even when verified)
  let allIdPathsDeleteRefused = true;
  for (const idPath of P.IDENTITY_PATHS) {
    const gRo = new P.ServicePacketGuard(pin, elf.length);
    gRo.markIdentityVerified(canonicalSummary);
    const sel = await gRo.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, P.buildSetFilePathPayload(idPath));
    gRo.recordSent(sel, 0, P.ST_OK);
    let refused = false;
    try { await gRo.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pDel); } catch (e) { refused = e instanceof P.GuardRefusalError; }
    if (!refused) allIdPathsDeleteRefused = false;
  }

  // Verify pure-JS SHA-256 fallback matches WebCrypto SHA-256 across edge lengths
  let pureJsShaMatches = true;
  for (const n of [0, 1, 55, 56, 63, 64, 65, 128, 1024]) {
    const sample = new Uint8Array(n);
    for (let i = 0; i < n; i++) sample[i] = (i * 37 + 11) & 0xff;
    const wHex = await P.sha256Hex(sample);
    const pHex = P.bytesToHex(P.sha256PureJs(sample));
    if (wHex !== pHex) pureJsShaMatches = false;
  }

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
    blocked_write_before_id: blockedWriteBeforeId,
    blocked_delete_before_id: blockedDeleteBeforeId,
    blocked_second_write: blockedSecondWrite,
    all_id_paths_delete_refused: allIdPathsDeleteRefused,
    pure_js_sha_matches: pureJsShaMatches,
    senser_pids: Array.from(P.SONY_SENSER_PIDS),
    identity_probes: P.IDENTITY_PROBES,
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
    assert res["blocked_write_before_id"] is True, "SET_FILE2 before identity gate MUST be refused"
    assert res["blocked_delete_before_id"] is True, "FILE_DELETE2 before identity gate MUST be refused"
    assert res["blocked_second_write"] is True, "second SET_FILE2 write in same step MUST be refused"
    assert res["all_id_paths_delete_refused"] is True, "all 5 identity paths MUST stay read-only"
    assert res["pure_js_sha_matches"] is True, "pure-JS SHA-256 fallback MUST match WebCrypto"
    assert res["senser_pids"] == [0x0336], f"SONY_SENSER_PIDS must be strictly [0x0336], got {res['senser_pids']}"
    assert res["dry_run"]["ok"] is True and res["dry_run"]["passed"] == res["dry_run"]["total"], (
        f"Dry-run self-test failed: {res['dry_run']}"
    )
    print(f"  [PASS] Protocol/CBW/CSW/Senser/SHA-256/Guard parity + Dry-Run Self-Test ({res['dry_run']['passed']}/{res['dry_run']['total']} PASS)")


def test_identity_gate_and_pid_enforcement():
    # Cross-check exact 5 Ver. 2.01 probes against tools/camera_identity_gate.py
    tools_dir = REPO / "tools"
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    import camera_identity_gate as CIG  # noqa: E402

    expected_probes = [
        {
            "name": pr.name,
            "path": pr.wire_path.decode("ascii"),
            "expectedLen": pr.expected_len,
            "expectedSha256": pr.expected_sha256,
            "partition": pr.partition,
            "expectedAscii": pr.expected_ascii,
        }
        for pr in CIG.IDENTITY_PROBES
    ]

    js_script = r'''
const P = require("./tools/webusb_loader/webusb_pmca.js");
(async () => {
  const elf = new Uint8Array(128);
  elf.set([0x7f, 0x45, 0x4c, 0x46, 2, 1, 1, 0], 0);
  for (let i = 8; i < elf.length; i++) elf[i] = (i * 19 + 3) & 0xff;
  const pin = await P.sha256Hex(elf);

  // 1. MSC PID gate: exact 054C:0E8A required before START_SENSER
  const wrongMscResults = [];
  for (const [vid, pid, label] of [
    [0x054c, 0x0df3, "A7 IV"],
    [0x054c, 0x0e8b, "a7CR"],
    [0x054c, 0x0e7b, "a6700"],
    [0x054c, 0x0d9a, "FX3"],
    [0x054c, 0x0336, "ServicePID_in_MSC"],
    [0x1234, 0x0e8a, "nonSonyVID"],
  ]) {
    const tr = new P.MockSonyCameraTransport("msc", { vendorId: vid, productId: pid });
    let refused = false;
    try {
      await new P.SonyRamLoaderSession(tr).switchMscToServiceMode();
    } catch (e) {
      refused = e instanceof P.GuardRefusalError && e.message.includes("IDENTITY REFUSED");
    }
    wrongMscResults.push({ label, refused, vendorPackets: tr.vendorLog.length });
  }

  // Valid 054C:0E8A MSC switch IS allowed to send START_SENSER
  const okMsc = new P.MockSonyCameraTransport("msc", { vendorId: 0x054c, productId: 0x0e8a });
  await new P.SonyRamLoaderSession(okMsc).switchMscToServiceMode();

  // 2. Service PID gate: strictly 0x0336 (refuse legacy 0x02A9, 0x0E8A, wrong VID)
  const wrongSvcResults = [];
  for (const [vid, pid, label] of [
    [0x054c, 0x02a9, "legacy_02A9"],
    [0x054c, 0x0e8a, "msc_0E8A"],
    [0x054c, 0x096f, "other_096F"],
    [0x1234, 0x0336, "nonSonyVID"],
  ]) {
    const tr = new P.MockSonyCameraTransport("senser", { vendorId: vid, productId: pid });
    let refused = false;
    try {
      await new P.SonyRamLoaderSession(tr).runVerifiedLibrary({
        name: "libJit_test.so",
        bytes: elf,
        expectedSha256: pin,
      });
    } catch (e) {
      refused = e instanceof P.GuardRefusalError && e.message.includes("IDENTITY REFUSED");
    }
    wrongSvcResults.push({
      label,
      refused,
      vendorPackets: tr.vendorLog.length,
      setFile2: tr.setFile2Count,
      delFile2: tr.deleteFile2Count,
    });
  }

  // 3. Default real Ver. 2.01 IDENTITY_PROBES refuse a mock camera BEFORE SET_FILE2/FILE_DELETE2
  const mockDefault = new P.MockSonyCameraTransport("senser");
  let defaultRefused = false;
  try {
    await new P.SonyRamLoaderSession(mockDefault).runVerifiedLibrary({
      name: "libJit_test.so",
      bytes: elf,
      expectedSha256: pin,
    });
  } catch (e) {
    defaultRefused = e instanceof P.VerificationError && e.message.includes("IDENTITY REFUSED");
  }

  // 4. Synthetic 5-partition matrix: wrong OR missing version.txt (incl. earlier 2.01 32014_05.2025092301),
  //    chassis, LayoutMaster_Menu.uxc, DmmCfg.bin, or DeviceInfo.xml ALL refuse BEFORE SET_FILE2/FILE_DELETE2!
  const synth = await P.createSyntheticIdentityFixture();
  const cases = [
    ["wrong_version_200", P.PATH_VERSION_TXT, P.asciiToBytes("32014_04.2024090101")],
    ["earlier_version_201_issue15", P.PATH_VERSION_TXT, P.asciiToBytes("32014_05.2025092301")],
    ["missing_version_txt", P.PATH_VERSION_TXT, null],
    ["wrong_chassis", P.PATH_CHASSIS, P.asciiToBytes("CXD90056+CXD90058\n")],
    ["missing_chassis", P.PATH_CHASSIS, null],
    ["wrong_layout_menu", P.PATH_LAYOUT_MENU, P.asciiToBytes("OTHER_MODEL_LAYOUT".repeat(10))],
    ["missing_layout_menu", P.PATH_LAYOUT_MENU, null],
    ["wrong_dmm_cfg", P.PATH_DMM_CFG, P.asciiToBytes("A7CR_61MP_DMMCFG__".repeat(32))],
    ["missing_dmm_cfg", P.PATH_DMM_CFG, null],
    ["wrong_device_info", P.PATH_DEVICE_INFO, P.asciiToBytes("<plist>wrong-device</plist>")],
    ["missing_device_info", P.PATH_DEVICE_INFO, null],
  ];

  const partitionResults = [];
  for (const [label, targetPath, badVal] of cases) {
    const files = Object.assign({}, synth.files);
    if (badVal === null) {
      delete files[targetPath];
    } else {
      files[targetPath] = badVal;
    }
    // Pre-plant a stale libJit.so and result file to prove even FILE_DELETE2 cleanup is refused!
    files[P.PATH_LIBJIT] = elf.slice();
    files[P.PATH_RESULT] = P.asciiToBytes("stale");

    const tr = new P.MockSonyCameraTransport("senser", { files });
    let refused = false;
    let errMsg = "";
    try {
      await new P.SonyRamLoaderSession(tr).runVerifiedLibrary({
        name: "libJit_test.so",
        bytes: elf,
        expectedSha256: pin,
        identityProbes: synth.probes,
      });
    } catch (e) {
      refused = e instanceof P.VerificationError && e.message.includes("IDENTITY REFUSED");
      errMsg = e.message;
    }
    partitionResults.push({
      label,
      refused,
      setFile2: tr.setFile2Count,
      delFile2: tr.deleteFile2Count,
      stopped: tr.stopped,
      issue15Note: errMsg.includes("Issue #15"),
    });
  }

  console.log(JSON.stringify({
    probes: P.IDENTITY_PROBES,
    wrong_msc: wrongMscResults,
    ok_msc_started: okMsc.started,
    wrong_svc: wrongSvcResults,
    default_refused: defaultRefused,
    default_writes: mockDefault.setFile2Count,
    default_deletes: mockDefault.deleteFile2Count,
    default_stopped: mockDefault.stopped,
    partition_results: partitionResults,
  }));
})();
'''
    res = run_node_eval(js_script)
    assert res["probes"] == expected_probes, (
        f"webusb_pmca.js IDENTITY_PROBES drift vs camera_identity_gate.py!\n"
        f"JS: {res['probes']}\nPY: {expected_probes}"
    )
    assert res["ok_msc_started"] is True
    for row in res["wrong_msc"]:
        assert row["refused"] is True and row["vendorPackets"] == 0, f"Wrong MSC not blocked cleanly: {row}"
    for row in res["wrong_svc"]:
        assert (
            row["refused"] is True
            and row["vendorPackets"] == 0
            and row["setFile2"] == 0
            and row["delFile2"] == 0
        ), f"Wrong Service PID not blocked cleanly: {row}"
    assert res["default_refused"] is True and res["default_writes"] == 0 and res["default_deletes"] == 0
    assert res["default_stopped"] is True
    for row in res["partition_results"]:
        assert (
            row["refused"] is True
            and row["setFile2"] == 0
            and row["delFile2"] == 0
            and row["stopped"] is True
        ), f"Partition mismatch/missing not blocked before SET_FILE2/FILE_DELETE2: {row}"
        if row["label"] == "earlier_version_201_issue15":
            assert row["issue15Note"] is True, "Missing Issue #15 advisory note on 32014_05.2025092301"
    print(
        f"  [PASS] 5-partition Ver. 2.01 identity gate + exact MSC 054C:0E8A & Service 054C:0336 gates "
        f"({len(res['wrong_msc'])} MSC + {len(res['wrong_svc'])} Service + {len(res['partition_results'])} partition refusals verified)"
    )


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
    assert "res.verdict" in html_txt and "P.ST_OK" in html_txt, "index.html must verify uploadStatus & verdict!"
    assert "expectedLevel: item.expectedLevel" in html_txt, "index.html must pass expectedLevel to runVerifiedLibrary!"
    # Syntax-check inline <script> block in index.html using node --check
    m_inline = re.search(r"<script>\s*(.*?)\s*</script>", html_txt, re.S)
    assert m_inline is not None, "index.html missing inline script block"
    r_inline = subprocess.run(
        ["node", "--check", "--input-type=commonjs"],
        input=m_inline.group(1),
        capture_output=True,
        text=True,
        timeout=15,
    )
    assert r_inline.returncode == 0, f"index.html inline script syntax error:\n{r_inline.stderr}"

    js_txt = JS_PATH.read_text(encoding="utf-8")
    assert "subtle.digest" in js_txt and "SHA-256" in js_txt, "webusb_pmca.js must use WebCrypto SHA-256!"
    print("  [PASS] Zero-CDN, zero-donation-prompt, zero-XSS, zero-buzzword, zero-leak security audit (4/4 files clean)")




def test_nelson_webusb_safety_regressions():
    """Regression suite covering WEB_1..WEB_5 safety-gate findings."""
    js_script = r"""
const P = require("./tools/webusb_loader/webusb_pmca.js");
(async () => {
  const elf = new Uint8Array(128);
  elf.set([0x7f, 0x45, 0x4c, 0x46, 2, 1, 1, 0], 0);
  for (let i = 8; i < elf.length; i++) elf[i] = (i * 23 + 5) & 0xff;
  const pin = await P.sha256Hex(elf);
  const synth = await P.createSyntheticIdentityFixture();

  // Helper to build a full valid readcheck transcript
  function makeValidResult(level, bodyLine) {
    const body =
      "readcheck 1 level " + level + "\n" +
      "euid 0\n" +
      "== level " + level + ": apply test_mod\n" +
      bodyLine + "\n";
    const lead = "== done, bytes written before this line: ";
    return body + lead + (body.length + lead.length) + "\n";
  }

  // --- WEB_1: Truncated replies (<4 B) MUST throw ProtocolError, never coerce to ST_OK ---
  const web1 = {};
  for (const [label, replyBytes] of [
    ["empty_0B", new Uint8Array(0)],
    ["short_2B", new Uint8Array([0x00, 0x00])],
  ]) {
    const tr = new P.MockSonyCameraTransport("senser", { files: synth.files });
    tr.authenticated = true;
    const origWrite = tr.writeBulk.bind(tr);
    tr.writeBulk = async function (data) {
      const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
      const hdr = P.unpackSenserHeader(u8.subarray(0, P.SENSER_HEADER_SIZE));
      this.rxQueue.push(P.packSenserHeader({
        size: replyBytes.length,
        pFunc: hdr.pFunc,
        sequence: hdr.sequence,
        response: 0,
      }));
      if (replyBytes.length > 0) this.rxQueue.push(replyBytes);
      return u8.length;
    };
    const guard = new P.ServicePacketGuard(pin, elf.length);
    const sess = new P.SonyRamLoaderSession(tr);
    let threw = false;
    try {
      await sess.sendGuardedAdjust(guard, P.buildSetFilePathPayload(P.PATH_DEVICE_INFO));
    } catch (e) {
      threw = e instanceof P.ProtocolError && e.message.includes("truncated");
    }
    web1[label] = { threw, selectedPathNull: guard.selectedPath === null };
  }

  // --- WEB_2: SET_FILE_PATH non-ST_OK status MUST abort & MUST NOT mutate guard.selectedPath ---
  const g2 = new P.ServicePacketGuard(pin, elf.length);
  const selInfo = await g2.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, P.buildSetFilePathPayload(P.PATH_DEVICE_INFO));
  g2.recordSent(selInfo, 0, 0x10000201);
  const pathNullOnErrStatus = g2.selectedPath === null;
  g2.recordSent(selInfo, 0); // missing status must fail closed too
  const pathNullOnMissingStatus = g2.selectedPath === null;

  const trBadPath = new P.MockSonyCameraTransport("senser", { files: synth.files });
  trBadPath.authenticated = true;
  trBadPath.selectedPath = "WRONG_FILE";
  trBadPath.files["WRONG_FILE"] = P.asciiToBytes("SHOULD_NEVER_BE_READ");
  const origWrite2 = trBadPath.writeBulk.bind(trBadPath);
  trBadPath.writeBulk = async function (data) {
    const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
    const hdr = P.unpackSenserHeader(u8.subarray(0, P.SENSER_HEADER_SIZE));
    const payload = u8.subarray(P.SENSER_HEADER_SIZE, P.SENSER_HEADER_SIZE + hdr.size);
    const cmd = new DataView(payload.buffer, payload.byteOffset, 4).getUint16(2, true);
    if (cmd === P.CMD_SET_FILE_PATH) {
      const rb = new Uint8Array(4);
      new DataView(rb.buffer).setUint32(0, 0x10000201, true);
      this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
      this.rxQueue.push(rb);
      return u8.length;
    }
    return origWrite2(data);
  };
  let readPathAborted = false;
  try {
    await new P.SonyRamLoaderSession(trBadPath)._readPath(new P.ServicePacketGuard(), P.PATH_DEVICE_INFO);
  } catch (e) {
    readPathAborted = e instanceof P.ProtocolError && e.message.includes("10000201");
  }
  // Also verify _deletePath aborts without issuing FILE_DELETE2 when SET_FILE_PATH returns 0x10000201
  const gDel2 = new P.ServicePacketGuard(pin, elf.length);
  gDel2.markIdentityVerified({
    verified: true,
    model: P.EXPECTED_MODEL,
    firmware: P.EXPECTED_FIRMWARE,
    buildId: P.EXPECTED_BUILD_ID,
    chassis: P.EXPECTED_CHASSIS,
    probes: P.IDENTITY_PROBES.map((pr) => ({
      path: pr.path,
      bytes: pr.expectedLen,
      sha256: pr.expectedSha256,
      ok: true,
    })),
  });
  let deletePathAborted = false;
  try {
    await new P.SonyRamLoaderSession(trBadPath)._deletePath(gDel2, P.PATH_LIBJIT);
  } catch (e) {
    deletePathAborted = e instanceof P.ProtocolError && e.message.includes("10000201");
  }
  const web2 = {
    pathNullOnErrStatus,
    pathNullOnMissingStatus,
    readPathAborted,
    deletePathAborted,
    readsIssued: trBadPath.readPaths.length,
    deletesIssued: trBadPath.deleteFile2Count,
  };

  // --- WEB_3a: Forged A7 IV identity probes & markIdentityVerified digest/length pinning ---
  const a7ivFiles = {
    [P.PATH_DEVICE_INFO]: P.asciiToBytes("<DeviceInfo>ILCE-7M4</DeviceInfo>"),
    [P.PATH_VERSION_TXT]: P.asciiToBytes("29010_06.2025010101"),
    [P.PATH_CHASSIS]: P.asciiToBytes("A7IV_CHASSIS_0000\n"),
    [P.PATH_LAYOUT_MENU]: P.asciiToBytes("A7IV_LAYOUT_MENU_".repeat(4)),
    [P.PATH_DMM_CFG]: P.asciiToBytes("A7IV_DMM_CFG_".repeat(8)),
  };
  const forgedProbes = [];
  for (const base of P.IDENTITY_PROBES) {
    const d = a7ivFiles[base.path];
    forgedProbes.push({
      name: base.name,
      path: base.path,
      expectedLen: d.length,
      expectedSha256: await P.sha256Hex(d),
      partition: base.partition,
      expectedAscii: null,
    });
  }
  const trA7iv = new P.MockSonyCameraTransport("senser", { files: a7ivFiles });
  let forgedProbesRefused = false;
  try {
    await new P.SonyRamLoaderSession(trA7iv).runVerifiedLibrary({
      name: "libJit_test.so",
      bytes: elf,
      expectedSha256: pin,
      identityProbes: forgedProbes,
    });
  } catch (e) {
    forgedProbesRefused = e instanceof P.GuardRefusalError && e.message.includes("IDENTITY REFUSED");
  }

  // Cloned synth probes must also be rejected
  let clonedSynthRefused = false;
  try {
    await new P.SonyRamLoaderSession(new P.MockSonyCameraTransport("senser", { files: synth.files })).runVerifiedLibrary({
      name: "libJit_test.so",
      bytes: elf,
      expectedSha256: pin,
      identityProbes: synth.probes.slice(),
    });
  } catch (e) {
    clonedSynthRefused = e instanceof P.GuardRefusalError;
  }

  // Synthetic probes on a non-MockSonyCameraTransport (real transport) must be rejected
  let nonMockSynthRefused = false;
  const fakeRealTransport = {
    vendorId: P.SONY_VID,
    productId: P.SONY_PID_SENSER,
    vendorRequestOut: async () => {},
    writeBulk: async () => 0,
    readBulk: async () => new Uint8Array(0),
  };
  try {
    await new P.SonyRamLoaderSession(fakeRealTransport).runVerifiedLibrary({
      name: "libJit_test.so",
      bytes: elf,
      expectedSha256: pin,
      identityProbes: synth.probes,
    });
  } catch (e) {
    nonMockSynthRefused = e instanceof P.GuardRefusalError;
  }

  // Direct markIdentityVerified checks against canonical IDENTITY_PROBES
  const gPin = new P.ServicePacketGuard(pin, elf.length);
  let markMissingShaRefused = false;
  try {
    gPin.markIdentityVerified({
      verified: true,
      model: P.EXPECTED_MODEL,
      firmware: P.EXPECTED_FIRMWARE,
      buildId: P.EXPECTED_BUILD_ID,
      chassis: P.EXPECTED_CHASSIS,
      probes: P.IDENTITY_PROBES.map((pr) => ({ path: pr.path, ok: true })),
    });
  } catch (e) {
    markMissingShaRefused = e instanceof P.GuardRefusalError;
  }
  let markWrongShaRefused = false;
  try {
    gPin.markIdentityVerified({
      verified: true,
      model: P.EXPECTED_MODEL,
      firmware: P.EXPECTED_FIRMWARE,
      buildId: P.EXPECTED_BUILD_ID,
      chassis: P.EXPECTED_CHASSIS,
      probes: P.IDENTITY_PROBES.map((pr, i) => ({
        path: pr.path,
        bytes: pr.expectedLen,
        sha256: i === 0 ? "0".repeat(64) : pr.expectedSha256,
        ok: true,
      })),
    });
  } catch (e) {
    markWrongShaRefused = e instanceof P.GuardRefusalError;
  }
  let markWrongLenRefused = false;
  try {
    gPin.markIdentityVerified({
      verified: true,
      model: P.EXPECTED_MODEL,
      firmware: P.EXPECTED_FIRMWARE,
      buildId: P.EXPECTED_BUILD_ID,
      chassis: P.EXPECTED_CHASSIS,
      probes: P.IDENTITY_PROBES.map((pr, i) => ({
        path: pr.path,
        bytes: i === 4 ? pr.expectedLen + 1 : pr.expectedLen,
        sha256: pr.expectedSha256,
        ok: true,
      })),
    });
  } catch (e) {
    markWrongLenRefused = e instanceof P.GuardRefusalError;
  }

  // --- WEB_3b: ST_LOAD_FAILED, bad readcheck verdicts, ST_REMOVE_FAILED, stranded files ---
  async function runScenario(customizer) {
    const tr = new P.MockSonyCameraTransport("senser", { files: Object.assign({}, synth.files) });
    customizer(tr);
    let err = null;
    let res = null;
    try {
      res = await new P.SonyRamLoaderSession(tr).runVerifiedLibrary({
        name: "libJit_test.so",
        bytes: elf,
        expectedSha256: pin,
        identityProbes: synth.probes,
      });
    } catch (e) {
      err = { name: e.name, message: e.message };
    }
    return { err, res, stopped: tr.stopped, libPresent: P.PATH_LIBJIT in tr.files, setFile2Count: tr.setFile2Count };
  }

  // Helper to intercept specific commands in MockSonyCameraTransport
  function interceptCmd(tr, handler) {
    const orig = tr.writeBulk.bind(tr);
    tr.writeBulk = async function (data) {
      const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
      if (this.authenticated && u8.length >= P.SENSER_HEADER_SIZE + 4) {
        const hdr = P.unpackSenserHeader(u8.subarray(0, P.SENSER_HEADER_SIZE));
        const payload = u8.subarray(P.SENSER_HEADER_SIZE, P.SENSER_HEADER_SIZE + hdr.size);
        const cmd = new DataView(payload.buffer, payload.byteOffset, 4).getUint16(2, true);
        const handled = handler.call(this, cmd, hdr, payload);
        if (handled) return u8.length;
      }
      return orig(data);
    };
  }

  // 1. SET_FILE2 returns ST_LOAD_FAILED (0x10000000) -> MUST still delete libJit.so, stopSenser, and THROW!
  const scLoadFailed = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr, payload) {
      if (cmd === P.CMD_SET_FILE2) {
        this.setFile2Count += 1;
        this.files[this.selectedPath] = payload.subarray(7).slice();
        this.files[P.PATH_RESULT] = P.asciiToBytes(makeValidResult(1, "DONE: fake"));
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_LOAD_FAILED, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
  });

  // 2. readcheck_result.txt bad verdicts -> MUST THROW VerificationError
  const badVerdictCases = [
    ["undo_incomplete", "readcheck 1 level 16\neuid 0\n== level 16: apply\n!! UNDO INCOMPLETE: write-back failed\n"],
    ["not_done", makeValidResult(16, "NOT DONE: guard mismatch at 0x1000")],
    ["bang_line", makeValidResult(16, "!! refused: bad word\nDONE: spoofed")],
    ["fail_word", makeValidResult(16, "FAIL: readback mismatch")],
    ["missing_trailer", "readcheck 1 level 16\neuid 0\n== level 16: apply\nDONE: ok\n"],
    ["missing_verdict", makeValidResult(16, "site 0x1000: checked")],
  ];
  const badVerdictResults = {};
  for (const [label, resultStr] of badVerdictCases) {
    const sc = await runScenario((tr) => {
      interceptCmd(tr, function (cmd, hdr, payload) {
        if (cmd === P.CMD_SET_FILE2) {
          this.setFile2Count += 1;
          this.files[this.selectedPath] = payload.subarray(7).slice();
          this.files[P.PATH_RESULT] = P.asciiToBytes(resultStr);
          const rb = new Uint8Array(4);
          new DataView(rb.buffer).setUint32(0, P.ST_OK, true);
          this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
          this.rxQueue.push(rb);
          return true;
        }
        return false;
      });
    });
    badVerdictResults[label] = {
      threwVerif: sc.err !== null && sc.err.name === "VerificationError",
      stopped: sc.stopped,
      libPresent: sc.libPresent,
    };
  }

  // 3. Valid NOTHING TO DO and Level 1 pcie noise before == level 13: MUST PASS
  const pcieBody =
    "readcheck 1 level 13\neuid 0\n== file /proc/driver/pcie/0\n!! read failed -21\n" +
    "== level 13: apply dmm\nDONE: all four sites hold the target bytes (apply)\n";
  const pcieLead = "== done, bytes written before this line: ";
  const pcieOk = P.evaluateReadcheckResult(pcieBody + pcieLead + (pcieBody.length + pcieLead.length) + "\n", { expectedLevel: 13 });
  const nothingToDoOk = P.evaluateReadcheckResult(makeValidResult(19, "NOTHING TO DO: every site already holds the target bytes"), { expectedLevel: 19 });

  // 4. FILE_DELETE2(libJit.so) returns ST_REMOVE_FAILED -> MUST THROW ProtocolError
  const scDelLibFailed = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr) {
      if (cmd === P.CMD_FILE_DELETE2 && this.selectedPath === P.PATH_LIBJIT) {
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_REMOVE_FAILED, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
  });

  // 5. FILE_DELETE2(libJit.so) returns ST_OK, but libJit.so remains present (not ST_NO_FILE) -> MUST THROW
  const scLibStranded = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr) {
      if (cmd === P.CMD_FILE_DELETE2 && this.selectedPath === P.PATH_LIBJIT) {
        // Pretend delete returned ST_OK without actually removing file
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_OK, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
  });

  // 6. FILE_DELETE2(readcheck_result.txt) returns ST_REMOVE_FAILED -> MUST THROW
  const scDelResFailed = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr) {
      if (cmd === P.CMD_FILE_DELETE2 && this.selectedPath === P.PATH_RESULT) {
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_REMOVE_FAILED, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
  });

  // 7. FILE_DELETE2(readcheck_result.txt) returns ST_OK but file remains present -> MUST THROW
  const scResStranded = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr) {
      if (cmd === P.CMD_FILE_DELETE2 && this.selectedPath === P.PATH_RESULT) {
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_OK, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
  });

  // --- WEB_4: parseManifest rejects non-ILCE-7CM2 model or non-2.01 firmware ---
  const manifestCases = [
    ["wrong_model_a7iv", JSON.stringify({ model: "ILCE-7M4", firmware: "2.01", files: { "a.so": pin } })],
    ["wrong_fw_500", JSON.stringify({ model: "ILCE-7CM2", firmware: "5.00", files: { "a.so": pin } })],
    ["wrong_fw_200", JSON.stringify({ model: "ILCE-7CM2", firmware: "2.00", files: { "a.so": pin } })],
    ["nonstring_model", JSON.stringify({ model: 7, firmware: "2.01", files: { "a.so": pin } })],
  ];
  const web4 = {};
  for (const [label, rawJson] of manifestCases) {
    let threw = false;
    try { P.parseManifest(rawJson); } catch (e) { threw = e instanceof P.VerificationError; }
    web4[label] = threw;
  }

  // --- WEB_5: WebUsbTransport recipient="other", short writeBulk rejection, stopSenser try/catch ---
  let capturedCtrl = null;
  const fakeUsbDev = {
    vendorId: P.SONY_VID,
    productId: P.SONY_PID_SENSER,
    controlTransferOut: async (setup) => { capturedCtrl = setup; return { status: "ok" }; },
    transferOut: async (_ep, _data) => ({ status: "ok", bytesWritten: 10 }),
    clearHalt: async () => {},
  };
  const wtr = new P.WebUsbTransport(fakeUsbDev);
  wtr.epOut = 1;
  await wtr.vendorRequestOut(1, 0x37ff, 0xd7aa);
  let shortWriteThrew = false;
  try {
    await wtr.writeBulk(new Uint8Array(100));
  } catch (e) {
    shortWriteThrew = e instanceof P.ProtocolError && e.message.includes("short write");
  }

  // Verify stopSenser error in finally does NOT mask real primary VerificationError
  const scStopDoesNotMask = await runScenario((tr) => {
    interceptCmd(tr, function (cmd, hdr, payload) {
      if (cmd === P.CMD_SET_FILE2) {
        this.setFile2Count += 1;
        this.files[this.selectedPath] = payload.subarray(7).slice();
        this.files[P.PATH_RESULT] = P.asciiToBytes("readcheck 1 level 16\neuid 0\n== level 16: apply\n!! UNDO INCOMPLETE\n");
        const rb = new Uint8Array(4);
        new DataView(rb.buffer).setUint32(0, P.ST_OK, true);
        this.rxQueue.push(P.packSenserHeader({ size: 4, pFunc: hdr.pFunc, sequence: hdr.sequence, response: 0 }));
        this.rxQueue.push(rb);
        return true;
      }
      return false;
    });
    const origVendor = tr.vendorRequestOut.bind(tr);
    tr.vendorRequestOut = async function (req, val, idx) {
      if (val === P.SONY_VENDOR_STOP_SENSER.value) {
        throw new P.ProtocolError("USB cable unplugged during StopSenser");
      }
      return origVendor(req, val, idx);
    };
  });

  // --- Phase 2 Regressions: W2_1a..W2_1e (evaluateReadcheckResult + expectedLevel) & W2_2 (verifyCameraIdentity guard reset) ---
  // W2_1a: Missing readcheck 1 level header MUST be rejected even when expectedLevel === null
  const w2_1a_body = "DONE: forged\n";
  const w2_1a_lead = "== done, bytes written before this line: ";
  const w2_1a = P.evaluateReadcheckResult(
    w2_1a_body + w2_1a_lead + (w2_1a_body.length + w2_1a_lead.length) + "\n",
    { expectedLevel: null }
  );

  // W2_1b: Pre-section UNDO INCOMPLETE & NOT DONE before == level <L>: MUST be rejected
  const w2_1b_undo_body =
    "readcheck 1 level 1\neuid 0\n!! UNDO INCOMPLETE: pre-section\n== level 1: apply\nDONE: ok\n";
  const w2_1b_undo = P.evaluateReadcheckResult(
    w2_1b_undo_body + w2_1a_lead + (w2_1b_undo_body.length + w2_1a_lead.length) + "\n",
    { expectedLevel: 1 }
  );
  const w2_1b_notdone_body =
    "readcheck 1 level 1\neuid 0\nNOT DONE: pre-section\n== level 1: apply\nDONE: ok\n";
  const w2_1b_notdone = P.evaluateReadcheckResult(
    w2_1b_notdone_body + w2_1a_lead + (w2_1b_notdone_body.length + w2_1a_lead.length) + "\n",
    { expectedLevel: 1 }
  );

  // W2_1c: Wrong trailer byte count (999999, 0, off-by-1, body-only without lead) MUST be rejected
  const w2_1c_base = "readcheck 1 level 16\neuid 0\n== level 16: apply\nDONE: ok\n";
  const w2_1c_huge = P.evaluateReadcheckResult(w2_1c_base + w2_1a_lead + "999999\n", { expectedLevel: 16 });
  const w2_1c_zero = P.evaluateReadcheckResult(w2_1c_base + w2_1a_lead + "0\n", { expectedLevel: 16 });
  const w2_1c_nolead = P.evaluateReadcheckResult(w2_1c_base + w2_1a_lead + w2_1c_base.length + "\n", { expectedLevel: 16 });
  const w2_1c_exact = P.evaluateReadcheckResult(
    w2_1c_base + w2_1a_lead + (w2_1c_base.length + w2_1a_lead.length) + "\n",
    { expectedLevel: 16 }
  );

  // W2_1d: Wrong level (level 6 result for a level 37 module) MUST be rejected both explicitly and via filename inference
  const w2_1d_tr = new P.MockSonyCameraTransport("senser", { files: Object.assign({}, synth.files), simulatedLevel: 6 });
  let w2_1d_threw = false;
  try {
    await new P.SonyRamLoaderSession(w2_1d_tr).runVerifiedLibrary({
      name: "libJit_c2_level37_wifi_gallery_c2_v1.so",
      bytes: elf,
      expectedSha256: pin,
      identityProbes: synth.probes,
    });
  } catch (e) {
    w2_1d_threw = e instanceof P.VerificationError && e.message.includes("mismatched readcheck header level 6 != expected 37");
  }
  const w2_1d_manifest = P.parseManifest(JSON.stringify({
    model: "ILCE-7CM2",
    firmware: "2.01",
    files: { "libJit_c2_level37_wifi_gallery_c2_v1.so": pin },
  }));
  const w2_1d_rep = await P.verifyPayloadManifest(
    [{ name: "libJit_c2_level37_wifi_gallery_c2_v1.so", bytes: elf }],
    w2_1d_manifest
  );

  // W2_1e: MockSonyCameraTransport emits exact CT6 byte offset (done.start(1) == resBody.length + lead.length)
  const w2_1e_tr = new P.MockSonyCameraTransport("senser", { files: Object.assign({}, synth.files), simulatedLevel: 37 });
  const w2_1e_res = await new P.SonyRamLoaderSession(w2_1e_tr).runVerifiedLibrary({
    name: "libJit_c2_level37_wifi_gallery_c2_v1.so",
    bytes: elf,
    expectedSha256: pin,
    identityProbes: synth.probes,
    expectedLevel: 37,
  });

  // W2_2: verifyCameraIdentity() MUST reset activeGuard.identityVerified = false before probing
  const reusedGuard = new P.ServicePacketGuard(pin, elf.length);
  reusedGuard.markIdentityVerified({
    verified: true,
    model: P.EXPECTED_MODEL,
    firmware: P.EXPECTED_FIRMWARE,
    buildId: P.EXPECTED_BUILD_ID,
    chassis: P.EXPECTED_CHASSIS,
    probes: P.IDENTITY_PROBES.map((pr) => ({
      path: pr.path,
      bytes: pr.expectedLen,
      sha256: pr.expectedSha256,
      ok: true,
    })),
  });
  const wasVerifiedBefore = reusedGuard.identityVerified === true;
  const badCamTr = new P.MockSonyCameraTransport("senser", {
    files: Object.assign({}, synth.files, { [P.PATH_VERSION_TXT]: P.asciiToBytes("32014_04.2024090101") }),
  });
  badCamTr.authenticated = true;
  let w2_2_threw = false;
  try {
    await new P.SonyRamLoaderSession(badCamTr).verifyCameraIdentity(reusedGuard, { probes: synth.probes });
  } catch (e) {
    w2_2_threw = e instanceof P.VerificationError;
  }
  const resetAfterFailure = reusedGuard.identityVerified === false;

  console.log(JSON.stringify({
    web1,
    web2,
    w2: {
      w2_1a_ok: w2_1a.ok,
      w2_1b_undo: w2_1b_undo,
      w2_1b_notdone: w2_1b_notdone,
      w2_1c_huge_ok: w2_1c_huge.ok,
      w2_1c_zero_ok: w2_1c_zero.ok,
      w2_1c_nolead_ok: w2_1c_nolead.ok,
      w2_1c_exact_ok: w2_1c_exact.ok,
      w2_1d_threw,
      w2_1d_inferred_level: w2_1d_rep.items[0].expectedLevel,
      w2_1e_ok: w2_1e_res.verdict && w2_1e_res.verdict.ok === true,
      w2_2_wasVerifiedBefore: wasVerifiedBefore,
      w2_2_threw,
      w2_2_resetAfterFailure: resetAfterFailure,
    },
    web3a: {
      forgedProbesRefused,
      forgedVendorPackets: trA7iv.vendorLog.length,
      forgedSetFile2: trA7iv.setFile2Count,
      clonedSynthRefused,
      nonMockSynthRefused,
      markMissingShaRefused,
      markWrongShaRefused,
      markWrongLenRefused,
    },
    web3b: {
      scLoadFailed: { threwProto: scLoadFailed.err !== null && scLoadFailed.err.name === "ProtocolError", stopped: scLoadFailed.stopped, libPresent: scLoadFailed.libPresent },
      badVerdictResults,
      pcieOk,
      nothingToDoOk,
      scDelLibFailed: { threwProto: scDelLibFailed.err !== null && scDelLibFailed.err.name === "ProtocolError", stopped: scDelLibFailed.stopped },
      scLibStranded: { threwProto: scLibStranded.err !== null && scLibStranded.err.name === "ProtocolError", stopped: scLibStranded.stopped },
      scDelResFailed: { threwProto: scDelResFailed.err !== null && scDelResFailed.err.name === "ProtocolError", stopped: scDelResFailed.stopped },
      scResStranded: { threwProto: scResStranded.err !== null && scResStranded.err.name === "ProtocolError", stopped: scResStranded.stopped },
    },
    web4,
    web5: {
      ctrlRecipient: capturedCtrl && capturedCtrl.recipient,
      ctrlRequestType: capturedCtrl && capturedCtrl.requestType,
      shortWriteThrew,
      stopDoesNotMaskPrimary: scStopDoesNotMask.err !== null &&
        scStopDoesNotMask.err.name === "VerificationError" &&
        scStopDoesNotMask.err.message.includes("UNDO INCOMPLETE"),
    },
  }));
})();
"""
    res = run_node_eval(js_script)

    # WEB_1
    for lbl in ("empty_0B", "short_2B"):
        assert res["web1"][lbl]["threw"] is True and res["web1"][lbl]["selectedPathNull"] is True, (
            f"WEB_1 failed for {lbl}: {res['web1'][lbl]}"
        )

    # WEB_2
    assert res["web2"]["pathNullOnErrStatus"] is True
    assert res["web2"]["pathNullOnMissingStatus"] is True
    assert res["web2"]["readPathAborted"] is True
    assert res["web2"]["deletePathAborted"] is True
    assert res["web2"]["readsIssued"] == 0, f"WEB_2 read issued despite SET_FILE_PATH error: {res['web2']}"
    assert res["web2"]["deletesIssued"] == 0, f"WEB_2 delete issued despite SET_FILE_PATH error: {res['web2']}"

    # WEB_3a
    w3a = res["web3a"]
    assert w3a["forgedProbesRefused"] is True and w3a["forgedVendorPackets"] == 0 and w3a["forgedSetFile2"] == 0
    assert w3a["clonedSynthRefused"] is True
    assert w3a["nonMockSynthRefused"] is True
    assert w3a["markMissingShaRefused"] is True
    assert w3a["markWrongShaRefused"] is True
    assert w3a["markWrongLenRefused"] is True

    # WEB_3b
    w3b = res["web3b"]
    assert w3b["scLoadFailed"]["threwProto"] is True and w3b["scLoadFailed"]["stopped"] is True and w3b["scLoadFailed"]["libPresent"] is False
    for lbl, row in w3b["badVerdictResults"].items():
        assert row["threwVerif"] is True and row["stopped"] is True and row["libPresent"] is False, (
            f"WEB_3b bad verdict {lbl} not rejected cleanly: {row}"
        )
    assert w3b["pcieOk"]["ok"] is True and w3b["pcieOk"]["reason"] == "DONE"
    assert w3b["nothingToDoOk"]["ok"] is True and w3b["nothingToDoOk"]["reason"] == "NOTHING TO DO"
    assert w3b["scDelLibFailed"]["threwProto"] is True and w3b["scDelLibFailed"]["stopped"] is True
    assert w3b["scLibStranded"]["threwProto"] is True and w3b["scLibStranded"]["stopped"] is True
    assert w3b["scDelResFailed"]["threwProto"] is True and w3b["scDelResFailed"]["stopped"] is True
    assert w3b["scResStranded"]["threwProto"] is True and w3b["scResStranded"]["stopped"] is True

    # WEB_4
    for lbl, threw in res["web4"].items():
        assert threw is True, f"WEB_4 manifest check {lbl} was not rejected!"

    # WEB_5
    w5 = res["web5"]
    assert w5["ctrlRecipient"] == "other" and w5["ctrlRequestType"] == "vendor", f"WEB_5 recipient mismatch: {w5}"
    assert w5["shortWriteThrew"] is True, "WEB_5 short bulk write must throw ProtocolError"
    assert w5["stopDoesNotMaskPrimary"] is True, f"WEB_5 stopSenser masked real error: {w5}"

    # Phase 2 regressions: W2_1a..W2_1e & W2_2
    w2 = res["w2"]
    assert w2["w2_1a_ok"] is False, f"W2_1a missing header must be rejected: {w2}"
    assert w2["w2_1b_undo"]["ok"] is False and w2["w2_1b_undo"]["undoIncomplete"] is True, f"W2_1b pre-section UNDO must fail: {w2}"
    assert w2["w2_1b_notdone"]["ok"] is False, f"W2_1b pre-section NOT DONE must fail: {w2}"
    assert w2["w2_1c_huge_ok"] is False and w2["w2_1c_zero_ok"] is False and w2["w2_1c_nolead_ok"] is False, (
        f"W2_1c wrong trailer byte offset must fail: {w2}"
    )
    assert w2["w2_1c_exact_ok"] is True, f"W2_1c exact CT6 byte offset must pass: {w2}"
    assert w2["w2_1d_threw"] is True and w2["w2_1d_inferred_level"] == 37, f"W2_1d wrong level must fail: {w2}"
    assert w2["w2_1e_ok"] is True, f"W2_1e exact mock trailer must pass: {w2}"
    assert w2["w2_2_wasVerifiedBefore"] is True and w2["w2_2_threw"] is True and w2["w2_2_resetAfterFailure"] is True, (
        f"W2_2 reused guard must reset identityVerified=false on re-probe: {w2}"
    )

    print("  [PASS] Nelson WebUSB safety regressions WEB_1..WEB_5 + W2_1a..W2_1e & W2_2 (header/offset/pre-section/level/guard reset)")


def main():
    print("=== Testing tools/webusb_loader/ (Wave 36 Zero-Install WebUSB RAM Loader) ===")
    test_node_syntax()
    test_protocol_and_crypto_parity()
    test_identity_gate_and_pid_enforcement()
    test_nelson_webusb_safety_regressions()
    test_security_zero_cdn_zero_leak_audit()
    print("=== ALL WEBUSB LOADER TESTS PASSED ===")


if __name__ == "__main__":
    main()
