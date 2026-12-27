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
  guard.recordSent(infoPre, 0);
  let blockedWriteBeforeId = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite); } catch (e) { blockedWriteBeforeId = e instanceof P.GuardRefusalError; }
  let blockedDeleteBeforeId = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pDel); } catch (e) { blockedDeleteBeforeId = e instanceof P.GuardRefusalError; }

  guard.markIdentityVerified({
    verified: true,
    probes: P.IDENTITY_PROBES.map((pr) => ({ path: pr.path, ok: true })),
  });
  const info1 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info1, 0);
  const info2 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite);
  guard.recordSent(info2, 0);
  const info3 = await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pPath);
  guard.recordSent(info3, 0);
  let blockedSecondWrite = false;
  try { await guard.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, pWrite); } catch (e) { blockedSecondWrite = e instanceof P.GuardRefusalError; }

  // All 5 identity paths must remain strictly read-only (refuse FILE_DELETE2 even when verified)
  let allIdPathsDeleteRefused = true;
  for (const idPath of P.IDENTITY_PATHS) {
    const gRo = new P.ServicePacketGuard(pin, elf.length);
    gRo.markIdentityVerified({
      verified: true,
      probes: P.IDENTITY_PROBES.map((pr) => ({ path: pr.path, ok: true })),
    });
    const sel = await gRo.classifyAndValidate(P.PFUNC_ADJUST_CONTROL, P.buildSetFilePathPayload(idPath));
    gRo.recordSent(sel, 0);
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

    js_txt = JS_PATH.read_text(encoding="utf-8")
    assert "subtle.digest" in js_txt and "SHA-256" in js_txt, "webusb_pmca.js must use WebCrypto SHA-256!"
    print("  [PASS] Zero-CDN, zero-donation-prompt, zero-XSS, zero-buzzword, zero-leak security audit (4/4 files clean)")


def main():
    print("=== Testing tools/webusb_loader/ (Wave 36 Zero-Install WebUSB RAM Loader) ===")
    test_node_syntax()
    test_protocol_and_crypto_parity()
    test_identity_gate_and_pid_enforcement()
    test_security_zero_cdn_zero_leak_audit()
    print("=== ALL WEBUSB LOADER TESTS PASSED ===")


if __name__ == "__main__":
    main()
