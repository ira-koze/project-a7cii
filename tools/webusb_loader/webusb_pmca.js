/**
 * webusb_pmca.js — Zero-Install WebUSB Mass Storage & Sony Service-Mode RAM Loader
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) over Chrome / Edge / Android USB-C OTG
 *
 * Protocol framing matches the verified Sony PMCA-RE USB layer:
 *   - USB IDs: VID 0x054C, PID 0x0E8A (a7C II Mass Storage), PID 0x0336 (Service Mode ONLY; legacy 0x02A9 refused)
 *   - MSC Bulk-Only Transport (BBB): 31-byte CBW ("USBC") & 13-byte CSW ("USBS"), SCSI Inquiry / Sense / 0x7A ExtCmd
 *   - Senser Auth: Vendor control requests StartSenser (1, 0x37FF, 0xD7AA) / StopSenser (1, 0xC800, 0x2855)
 *     + 3-round 516-byte big-endian AuthPacket (SHA-1 faulty length-mask or SHA-256)
 *   - Service Packet: 12-byte little-endian SenserPacketHeader + AdjustControl (0x40) category 0x1001:
 *       SET_FILE_PATH (0x400F), SET_FILE2 (0x4010), GET_FILE2 (0x4011), FILE_DELETE2 (0x4012)
 *   - Strict Safety Guards:
 *       * Enforces exact MSC VID:PID 0x054C:0x0E8A BEFORE START_SENSER and strict Service PID 0x0336 (refuses 0x02A9)
 *       * Mandatory read-only 5-partition Ver. 2.01 (32014_05.2025101101) camera identity gate (exact length + SHA-256
 *         across DeviceInfo.xml, version.txt, chassis, LayoutMaster_Menu.uxc, DmmCfg.bin) BEFORE ANY SET_FILE2/FILE_DELETE2
 *       * Verifies EVERY .so SHA-256 via WebCrypto (crypto.subtle.digest('SHA-256', ...)) against a user-loaded
 *         manifest BEFORE transmitting a single USB byte (refuses on mismatch, missing pin, or size > 65,520 B)
 *       * Strict read-only identity + volatile path allowlist; hard-refuses NVRAM writes (0x0603) & NOR debug (0x060B)
 *       * Unconditionally deletes /tmp/jiritsu/libJit.so after load and confirms ST_NO_FILE (0x10000006)
 *       * Unconditionally sends StopSenser in finally
 *
 * Zero external dependencies. Zero CDNs. Works in Browser (<script>) and Node.js (require()).
 */
(function (root, factory) {
  "use strict";
  const api = factory();
  if (typeof module === "object" && module.exports) {
    module.exports = api;
  }
  if (root) {
    root.SonyWebUsbPmca = api;
  }
})(typeof globalThis !== "undefined" ? globalThis : (typeof window !== "undefined" ? window : this), function () {
  "use strict";

  // =========================================================================
  // Verified USB / MSC / Sony Service-Mode Constants
  // =========================================================================
  const SONY_VID = 0x054c;
  const SONY_PID_A7CII_MSC = 0x0e8a;
  const SONY_PID_SENSER = 0x0336;
  const SONY_PID_SENSER_LEGACY = 0x02a9; // Deprecated legacy PID — strictly refused by service PID gate
  const SONY_SENSER_PIDS = Object.freeze([SONY_PID_SENSER]);

  const EXPECTED_MODEL = "ILCE-7CM2";
  const EXPECTED_FIRMWARE = "2.01";
  const EXPECTED_BUILD_ID = "32014_05.2025101101";
  const EXPECTED_CHASSIS = "CXD90057+CXD90058";

  const LIB_MAX_BYTES = 65520; // Single-packet upload cap (Erlla / libsencore.so)
  const USB_PACKET_SIZE = 512;
  const SENSER_PART_MAX = 0x100000;
  const MAX_SERVICE_REPLY_BYTES = 16 * 1024 * 1024; // 16 MiB hard cap on Senser replies

  // Closure-private registry so ONLY the frozen clean-room synthetic fixture may be used
  // with MockSonyCameraTransport in offline self-tests; real transports & forged probes are blocked.
  const _APPROVED_MOCK_PROBE_SETS = new WeakSet();
  const _MOCK_VERIFY_SYM = Symbol("mockIdentityVerify");

  const READCHECK_HEADER_RE = /^readcheck 1 level (0|[1-9]\d*)\n/;
  const READCHECK_FOOTER_RE = /\n(== done, bytes written before this line: )(0|[1-9]\d*)\n$/;

  function inferModuleLevel(fileName) {
    const m = String(fileName || "").match(/(?:^|[\\/])libJit_c2_level(\d+)_[^\\/]+\.so$/i);
    return m ? parseInt(m[1], 10) : null;
  }

  // Mass Storage Bulk-Only Transport (BBB)
  const CBW_SIGNATURE = 0x43425355; // "USBC" LE
  const CSW_SIGNATURE = 0x53425355; // "USBS" LE
  const CBW_SIZE = 31;
  const CSW_SIZE = 13;
  const MSC_DIR_OUT = 0x00;
  const MSC_DIR_IN = 0x80;

  const SCSI_OP_TEST_UNIT_READY = 0x00;
  const SCSI_OP_REQUEST_SENSE = 0x03;
  const SCSI_OP_INQUIRY = 0x12;
  const SONY_MSC_OP_EXT_CMD = 0x7a;

  const SONY_VENDOR_START_SENSER = Object.freeze({ request: 1, value: 0x37ff, index: 0xd7aa });
  const SONY_VENDOR_STOP_SENSER = Object.freeze({ request: 1, value: 0xc800, index: 0x2855 });

  const AUTH_PACKET_SIZE = 516; // 2 B BE ~cmd + 2 B BE salt + 512 B data
  const SENSER_HEADER_SIZE = 12;

  const PFUNC_PRODUCT_INFO = 0x10;
  const PFUNC_ADJUST_CONTROL = 0x40;
  const CATEGORY_JIRITSU = 0x1001;

  const CMD_SET_FILE_PATH = 0x400f;
  const CMD_SET_FILE2 = 0x4010;
  const CMD_GET_FILE2 = 0x4011;
  const CMD_FILE_DELETE2 = 0x4012;

  // Read-only 5-partition Ver. 2.01 (32014_05.2025101101) identity paths (GET_FILE2 ONLY; never written/deleted)
  const PATH_DEVICE_INFO = "../../usr/share/pmbp/DeviceInfo.xml";
  const PATH_VERSION_TXT = "../../version.txt";
  const PATH_CHASSIS = "../../root/chassis";
  const PATH_LAYOUT_MENU = "../../usr/share/app/LayoutMaster_Menu.uxc";
  const PATH_DMM_CFG = "../../cp/DmmCfg.bin";

  const PATH_LIBJIT = "/tmp/jiritsu/libJit.so";
  const PATH_RESULT = "../../tmp_wbshd/readcheck_result.txt";
  const PATH_BUSY = "../../tmp/jbusy";

  // Exact ILCE-7CM2 Ver. 2.01 fingerprints across nflasha7 (/), nflasha15 (/usr), and nflasha8 (/cp).
  // Clean-room: lengths, SHA-256 digests, and short ASCII platform stamps only — zero Sony binary payloads bundled.
  const IDENTITY_PROBES = Object.freeze([
    Object.freeze({
      name: "DeviceInfo.xml",
      path: PATH_DEVICE_INFO,
      expectedLen: 517,
      expectedSha256: "e44713178fad970870ead845c93abdfcf150c418de11b306da91f2d09d67c1b7",
      partition: "nflasha15:/usr",
      expectedAscii: null,
    }),
    Object.freeze({
      name: "version.txt",
      path: PATH_VERSION_TXT,
      expectedLen: 19,
      expectedSha256: "78f5c0e07e722e356a744b12f439fb492daa286409f49d471a5ebf7fdbb196c7",
      partition: "nflasha7:/",
      expectedAscii: EXPECTED_BUILD_ID,
    }),
    Object.freeze({
      name: "chassis",
      path: PATH_CHASSIS,
      expectedLen: 18,
      expectedSha256: "7880368a5b3a8efe7e19337e225fc1248dca9e8f1f96eb111823eb66588417e1",
      partition: "nflasha7:/",
      expectedAscii: EXPECTED_CHASSIS,
    }),
    Object.freeze({
      name: "LayoutMaster_Menu.uxc",
      path: PATH_LAYOUT_MENU,
      expectedLen: 3636,
      expectedSha256: "281ea2348ba605ceb4807c013382b0c408155b31316fdad36e8e229b8a35ed44",
      partition: "nflasha15:/usr",
      expectedAscii: null,
    }),
    Object.freeze({
      name: "DmmCfg.bin",
      path: PATH_DMM_CFG,
      expectedLen: 43508,
      expectedSha256: "d3466cee62fd86d927236a2c6c37dd633f76cdc181b4ad07a9863696aab76660",
      partition: "nflasha8:/cp",
      expectedAscii: null,
    }),
  ]);

  const IDENTITY_PATHS = Object.freeze(IDENTITY_PROBES.map((p) => p.path));

  const ALLOWED_PATHS = Object.freeze([
    ...IDENTITY_PATHS,
    PATH_LIBJIT,
    PATH_RESULT,
    PATH_BUSY,
  ]);

  const ST_OK = 0x00000000;
  const ST_LOAD_FAILED = 0x10000000;
  const ST_NO_FILE = 0x10000006;
  const ST_REMOVE_FAILED = 0x1000000b;
  const ST_BUSY = 0x10000011;

  const STATUS_TEXT = Object.freeze({
    [ST_OK]: "ok",
    [ST_NO_FILE]: "no such file",
    [ST_LOAD_FAILED]: "written, but the camera could not load it",
    [ST_BUSY]: "refused: /tmp/jbusy exists",
    [ST_REMOVE_FAILED]: "remove failed",
    0x10000004: "service partition did not mount",
    0x10000008: "open for writing failed",
    0x10000009: "short write",
    0x1000000f: "refused: service partition full",
    0x10000015: "no transfer buffer",
    0x1000001c: "folder create failed",
    0x10000201: "request refused as malformed",
  });

  // Verified 3 x 512-byte Sony Senser challenge keys (matching pmca/usb/constants.py)
  const SENSER_KEYS_SHA1_B64 = Object.freeze([
    "fQKEHg7t2y9/w9ffiLXZmuOOsbC56YmkRALLjBFWjexdnbxtR+GgZicmWC9+y26nvC7n+xLJc4rKRWTLlMCnnlc9OXSWFlE/0dPpWqvxs1ltPE+B5xJfknwTJ9UE0OBEiGsVZl2DF5j0w/HJPmP5D4du175h2i+SHj6IpwhcvTwg0wmrR9wkNE8cOqXxjxe91VhjUUAal5sYnhXGBNt7B5MxXD2ai/9j3r8bQLU/bPMfPddRF8a4uEPzBIwUW+eJWk3nb0RBD1NSf0E5WWMzffXwU6rcHnz6oonH61Z0oWGcpEET4Ps7lBL0jfCFXu+O2M6SYm1sS55MqA7/EAQAqZ3GQ2RrlDks1Cq16DyN5S/Si9dXjq6KHNfQKJ0n2+ur/wRAuaXvK6QpLZM/nYsAqVeyMNYFxAnl1XfdGL5L1jM6175+IE1Dl6R/3gN3Gdgy32OdNwX237j3kRzgSfvrUbPJi8ECh8Leb4IdFJVCSxb89cQ5XAr6yHt3xfMSKRVOEx/0r4t/ABCVkSWPiGd/phBuYxM+b8mYMFXPgwr35M7N3IGRPHOX/iVh7R1BUrec1U4I/EKau7sBaUjudan9T2KY7wZ51j62BCV9+3jmxjzreIREnGKr+iLW6s16KNCLKe0/ayDTikQ1+CoBFXb9OYcJcKVtIV5ZwdMKli/D7tU=",
    "1v3zdGy6qUcLcUIiw7EtU1ryqkcB/GwmQ24SjLw/0IiFL4loj24+g5nuwzFnNdi5hyKyJPz5PPRjLclykZ7i1hBstZ7ZQDL8ge84+ZwpwRhSkHFhX5YGux7Ti7VPcByJBN0LRMPnSM/TTogf1Zp5OQyKIIJ+6Icpq0HIa2DxatAsEhhGBG2CtPeg06ANXfqllkyg36UB/OxJWyWTKZoXYI9Dp97b9tZ1GRk8ZIROedl1u5kuEL+gzNx6xq8pLF0s6g+/G5+ztw6JQhmHgXRr3fuXDrpcQdxjh4R9bKRdfBuovAULhjGzFYnpC13uatY0vtOgoWR8FhxfxskMR+41sBDui/KAd87bV5DO6MPu99U2MZf2D0oHbIy2g+N9CqljwGgdmPu3zF6OFoM4gQUl3rQ6nRfUwYIGIJo6QRaPYdJoGTPkDHwbsuZSvHA6bfG+OllcPu6zmscA5a7j4ptEWNrE+CwOJUb+jkB3/6tcjhn+3srMZC+O0l9FCheMBTnNedjr5DedoMAm2d/rcVSBzEmYOmMj8zbHq3IzghQWDPoop9vu9qhH9v6SGSjSiMrnUccpFS5a9ErRJK1Y/USkKmnSZXLcWK8HWSNl+Dt1BlyJzE9oijEDNOBnwgne4JGg7xc6wOmhx+NyG9h/LL63ppZqH/zeEb2joH2/1TPZ5Cs=",
    "WNxd9uXDsANSlaivV4OmZq5YeniAr05oB8SMTNAUSqgYV3Ul/pdVGtrYCd8teRtTZ9iQo7lvGC5t5wVrM15EOlU6NW+QD0k2x8jdTZ3io0hbKTts0ftHeWL4C7jmscAjZkjxQTdc72/KmMWcEDTJ3lU7o4kro/dZ5ANMasodffvekMVmAZXc6wXR7lijQMdsgwUP/OrDP0K+Q7lppnwbpjHO+DuXh/pd17cSNqozX+UQLcY/BLKjoizb63L5P8prOy3GTSEd6i0rVxgPLjcGT8bAInip6kfEa1GOsRs4ZCNdZADRnbf2TsusRKY6EqJAiX5BEBoY9kj1ULWltaijSz5m4gIIMDcp0CWv4TSE2yTGfslIfp14CcO7EoYPwtGQ4+cimoXOCYEFCG0YdWLWfiuFAqfVk9eyoUKn4YYSnPj+moA/4AwBVGA6mLwv0I7nkxZP6LWljWWjPMaJ8aKR9ldsLWKiJmB7C4AaEJA8RA7z67ktT/zruGplst/9E/42+gXZk25h4fB0bwJrY0FYfudEOOcRQZpo/yOcT9XBrZaUokZV/zVYvuQfqtn8DHBUjAS9sPVMbGuwF/WaIFOm9wk+lKoceN9Wo8Mal3bjwjflcXw7klef7RTH2rxoFbx2E9YnUga4bicX2Qrg81PZFGHiSHxD9jIsk6TaZf2QuqA=",
  ]);

  const SENSER_KEYS_SHA256_B64 = Object.freeze([
    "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",
  ]);

  // =========================================================================
  // Custom Error Types
  // =========================================================================
  class ProtocolError extends Error {
    constructor(msg) {
      super(msg);
      this.name = "ProtocolError";
    }
  }

  class GuardRefusalError extends Error {
    constructor(msg) {
      super(msg);
      this.name = "GuardRefusalError";
    }
  }

  class VerificationError extends Error {
    constructor(msg) {
      super(msg);
      this.name = "VerificationError";
    }
  }

  // =========================================================================
  // Byte, Encoding & WebCrypto Helpers
  // =========================================================================
  function decodeBase64(b64) {
    if (typeof Buffer !== "undefined" && typeof Buffer.from === "function") {
      return new Uint8Array(Buffer.from(b64, "base64"));
    }
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  const SENSER_KEYS_SHA1 = Object.freeze(SENSER_KEYS_SHA1_B64.map(decodeBase64));
  const SENSER_KEYS_SHA256 = Object.freeze(SENSER_KEYS_SHA256_B64.map(decodeBase64));

  function concatBytes(...chunks) {
    let total = 0;
    for (const c of chunks) total += c.byteLength;
    const out = new Uint8Array(total);
    let off = 0;
    for (const c of chunks) {
      out.set(c instanceof Uint8Array ? c : new Uint8Array(c), off);
      off += c.byteLength;
    }
    return out;
  }

  function asciiToBytes(str) {
    const out = new Uint8Array(str.length);
    for (let i = 0; i < str.length; i++) {
      const code = str.charCodeAt(i);
      if (code > 0x7f) {
        throw new ProtocolError("Non-ASCII character in protocol path/string");
      }
      out[i] = code;
    }
    return out;
  }

  function bytesToAscii(bytes) {
    let s = "";
    for (let i = 0; i < bytes.length; i++) s += String.fromCharCode(bytes[i]);
    return s;
  }

  function bytesToHex(bytes) {
    const arr = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    let out = "";
    for (let i = 0; i < arr.length; i++) {
      out += arr[i].toString(16).padStart(2, "0");
    }
    return out;
  }

  function constantTimeEqualHex(a, b) {
    if (typeof a !== "string" || typeof b !== "string") return false;
    const la = a.toLowerCase();
    const lb = b.toLowerCase();
    if (la.length !== lb.length || la.length === 0) return false;
    let diff = 0;
    for (let i = 0; i < la.length; i++) {
      diff |= la.charCodeAt(i) ^ lb.charCodeAt(i);
    }
    return diff === 0;
  }

  function isValidSha256Hex(s) {
    return typeof s === "string" && /^[0-9a-fA-F]{64}$/.test(s);
  }

  const SHA256_K = new Uint32Array([
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
  ]);

  function _rotr32(n, b) {
    return ((n >>> b) | (n << (32 - b))) >>> 0;
  }

  function sha256PureJs(data) {
    const msg = data instanceof Uint8Array ? data : new Uint8Array(data);
    const padZeroLen = (56 - ((msg.length + 1) % 64) + 64) % 64;
    const totalLen = msg.length + 1 + padZeroLen + 8;
    const buf = new Uint8Array(totalLen);
    buf.set(msg, 0);
    buf[msg.length] = 0x80;

    const dv = new DataView(buf.buffer);
    const bitsHi = Math.floor((msg.length * 8) / 0x100000000) >>> 0;
    const bitsLo = (msg.length * 8) >>> 0;
    dv.setUint32(totalLen - 8, bitsHi, false);
    dv.setUint32(totalLen - 4, bitsLo, false);

    let h0 = 0x6a09e667;
    let h1 = 0xbb67ae85;
    let h2 = 0x3c6ef372;
    let h3 = 0xa54ff53a;
    let h4 = 0x510e527f;
    let h5 = 0x9b05688c;
    let h6 = 0x1f83d9ab;
    let h7 = 0x5be0cd19;
    const w = new Uint32Array(64);

    for (let off = 0; off < totalLen; off += 64) {
      for (let i = 0; i < 16; i++) {
        w[i] = dv.getUint32(off + i * 4, false);
      }
      for (let i = 16; i < 64; i++) {
        const s0 = (_rotr32(w[i - 15], 7) ^ _rotr32(w[i - 15], 18) ^ (w[i - 15] >>> 3)) >>> 0;
        const s1 = (_rotr32(w[i - 2], 17) ^ _rotr32(w[i - 2], 19) ^ (w[i - 2] >>> 10)) >>> 0;
        w[i] = (w[i - 16] + s0 + w[i - 7] + s1) >>> 0;
      }
      let a = h0, b = h1, c = h2, d = h3, e = h4, f = h5, g = h6, h = h7;
      for (let i = 0; i < 64; i++) {
        const S1 = (_rotr32(e, 6) ^ _rotr32(e, 11) ^ _rotr32(e, 25)) >>> 0;
        const ch = ((e & f) ^ ((~e) & g)) >>> 0;
        const t1 = (h + S1 + ch + SHA256_K[i] + w[i]) >>> 0;
        const S0 = (_rotr32(a, 2) ^ _rotr32(a, 13) ^ _rotr32(a, 22)) >>> 0;
        const maj = ((a & b) ^ (a & c) ^ (b & c)) >>> 0;
        const t2 = (S0 + maj) >>> 0;
        h = g;
        g = f;
        f = e;
        e = (d + t1) >>> 0;
        d = c;
        c = b;
        b = a;
        a = (t1 + t2) >>> 0;
      }
      h0 = (h0 + a) >>> 0;
      h1 = (h1 + b) >>> 0;
      h2 = (h2 + c) >>> 0;
      h3 = (h3 + d) >>> 0;
      h4 = (h4 + e) >>> 0;
      h5 = (h5 + f) >>> 0;
      h6 = (h6 + g) >>> 0;
      h7 = (h7 + h) >>> 0;
    }

    const out = new Uint8Array(32);
    const odv = new DataView(out.buffer);
    odv.setUint32(0, h0, false);
    odv.setUint32(4, h1, false);
    odv.setUint32(8, h2, false);
    odv.setUint32(12, h3, false);
    odv.setUint32(16, h4, false);
    odv.setUint32(20, h5, false);
    odv.setUint32(24, h6, false);
    odv.setUint32(28, h7, false);
    return out;
  }

  function getSubtleCrypto() {
    const c = (typeof globalThis !== "undefined" && globalThis.crypto) ||
      (typeof window !== "undefined" && window.crypto);
    if (c && c.subtle && typeof c.subtle.digest === "function") {
      return c.subtle;
    }
    if (typeof require === "function") {
      try {
        const nodeCrypto = require("crypto");
        if (nodeCrypto && nodeCrypto.webcrypto && nodeCrypto.webcrypto.subtle) {
          return nodeCrypto.webcrypto.subtle;
        }
      } catch (_e) {
        // Fall through to pure-JS SHA-256 fallback
      }
    }
    return null;
  }

  async function sha256Bytes(data) {
    const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
    const subtle = getSubtleCrypto();
    if (subtle) {
      // Copy into a cleanly bounded ArrayBuffer so subarrays hash strictly their own slice
      const sliceBuf = u8.buffer.slice(u8.byteOffset, u8.byteOffset + u8.byteLength);
      const digest = await subtle.digest("SHA-256", sliceBuf);
      return new Uint8Array(digest);
    }
    return sha256PureJs(u8);
  }

  async function sha256Hex(data) {
    return bytesToHex(await sha256Bytes(data));
  }

  // Exact replica of Sony Senser's SHA-1 with length & 0x1f bug (pmca/usb/crypto.py)
  function _rotl32(n, b) {
    return ((n << b) | (n >>> (32 - b))) >>> 0;
  }

  function sha1WithLength(message, explicitLen) {
    const msg = message instanceof Uint8Array ? message : new Uint8Array(message);
    const bitLenBytes = explicitLen < 0 ? msg.length : explicitLen;
    const padZeroLen = (56 - ((msg.length + 1) % 64) + 64) % 64;
    const totalLen = msg.length + 1 + padZeroLen + 8;
    const buf = new Uint8Array(totalLen);
    buf.set(msg, 0);
    buf[msg.length] = 0x80;

    const dv = new DataView(buf.buffer);
    const bitsHi = Math.floor((bitLenBytes * 8) / 0x100000000) >>> 0;
    const bitsLo = (bitLenBytes * 8) >>> 0;
    dv.setUint32(totalLen - 8, bitsHi, false);
    dv.setUint32(totalLen - 4, bitsLo, false);

    let h0 = 0x67452301;
    let h1 = 0xefcdab89;
    let h2 = 0x98badcfe;
    let h3 = 0x10325476;
    let h4 = 0xc3d2e1f0;
    const w = new Uint32Array(80);

    for (let off = 0; off < totalLen; off += 64) {
      for (let j = 0; j < 16; j++) {
        w[j] = dv.getUint32(off + j * 4, false);
      }
      for (let j = 16; j < 80; j++) {
        w[j] = _rotl32((w[j - 3] ^ w[j - 8] ^ w[j - 14] ^ w[j - 16]) >>> 0, 1);
      }
      let a = h0;
      let b = h1;
      let c = h2;
      let d = h3;
      let e = h4;
      for (let i = 0; i < 80; i++) {
        let f, k;
        if (i < 20) {
          f = (d ^ (b & (c ^ d))) >>> 0;
          k = 0x5a827999;
        } else if (i < 40) {
          f = (b ^ c ^ d) >>> 0;
          k = 0x6ed9eba1;
        } else if (i < 60) {
          f = ((b & c) | (b & d) | (c & d)) >>> 0;
          k = 0x8f1bbcdc;
        } else {
          f = (b ^ c ^ d) >>> 0;
          k = 0xca62c1d6;
        }
        const temp = (_rotl32(a, 5) + f + e + k + w[i]) >>> 0;
        e = d;
        d = c;
        c = _rotl32(b, 30);
        b = a;
        a = temp;
      }
      h0 = (h0 + a) >>> 0;
      h1 = (h1 + b) >>> 0;
      h2 = (h2 + c) >>> 0;
      h3 = (h3 + d) >>> 0;
      h4 = (h4 + e) >>> 0;
    }

    const out = new Uint8Array(20);
    const odv = new DataView(out.buffer);
    odv.setUint32(0, h0, false);
    odv.setUint32(4, h1, false);
    odv.setUint32(8, h2, false);
    odv.setUint32(12, h3, false);
    odv.setUint32(16, h4, false);
    return out;
  }

  function sha1Faulty(message) {
    const msg = message instanceof Uint8Array ? message : new Uint8Array(message);
    return sha1WithLength(msg, msg.length & 0x1f);
  }

  // =========================================================================
  // MSC Bulk-Only Transport (CBW / CSW) & SCSI Framing (pmca/usb/driver/generic)
  // =========================================================================
  function packCBW({ tag = 0, dataTransferLength = 0, flags = MSC_DIR_OUT, lun = 0, command }) {
    const cmd = command instanceof Uint8Array ? command : new Uint8Array(command || []);
    if (cmd.length < 1 || cmd.length > 16) {
      throw new ProtocolError("CBW SCSI command length must be 1..16 bytes, got " + cmd.length);
    }
    const buf = new Uint8Array(CBW_SIZE);
    const dv = new DataView(buf.buffer);
    dv.setUint32(0, CBW_SIGNATURE, true);
    dv.setUint32(4, tag >>> 0, true);
    dv.setUint32(8, dataTransferLength >>> 0, true);
    buf[12] = flags & 0xff;
    buf[13] = lun & 0x0f;
    buf[14] = cmd.length & 0x1f;
    buf.set(cmd, 15);
    return buf;
  }

  function unpackCSW(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || []);
    if (u8.length < CSW_SIZE) {
      throw new ProtocolError("CSW truncated: got " + u8.length + " bytes, need 13");
    }
    const dv = new DataView(u8.buffer, u8.byteOffset, CSW_SIZE);
    const sig = dv.getUint32(0, true);
    if (sig !== CSW_SIGNATURE) {
      throw new ProtocolError("Invalid CSW signature: 0x" + sig.toString(16));
    }
    return {
      signature: "USBS",
      tag: dv.getUint32(4, true),
      dataResidue: dv.getUint32(8, true),
      status: u8[12],
    };
  }

  function buildTestUnitReadyCdb() {
    return new Uint8Array(6);
  }

  function buildInquiryCdb(allocLen) {
    return new Uint8Array([SCSI_OP_INQUIRY, 0, 0, 0, allocLen & 0xff, 0]);
  }

  function buildRequestSenseCdb(allocLen = 18) {
    return new Uint8Array([SCSI_OP_REQUEST_SENSE, 0, 0, 0, allocLen & 0xff, 0]);
  }

  function buildSonyExtCmdCdb(cmdU32) {
    const cdb = new Uint8Array(12);
    cdb[0] = SONY_MSC_OP_EXT_CMD;
    const dv = new DataView(cdb.buffer);
    dv.setUint32(1, cmdU32 >>> 0, true);
    return cdb;
  }

  function parseMscSense(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || []);
    if (u8.length < 14) {
      return { key: 0xff, asc: 0xff, ascq: 0xff, isOk: false, isBusy: false, isInvalidOp: false };
    }
    const key = u8[2] & 0x0f;
    const asc = u8[12];
    const ascq = u8[13];
    return {
      key,
      asc,
      ascq,
      isOk: key === 0 && asc === 0 && ascq === 0,
      isBusy: key === 0x09 && asc === 0x81 && ascq === 0x81,
      isInvalidOp: key === 0x05 && asc === 0x20 && ascq === 0x00,
    };
  }

  function parseInquiry(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || []);
    if (u8.length < 32) {
      throw new ProtocolError("SCSI INQUIRY response too short: " + u8.length);
    }
    const vendor = bytesToAscii(u8.subarray(8, 16)).replace(/[ \0]+$/, "");
    const product = bytesToAscii(u8.subarray(16, 32)).replace(/[ \0]+$/, "");
    const revision = u8.length >= 36 ? bytesToAscii(u8.subarray(32, 36)).replace(/[ \0]+$/, "") : "";
    return {
      vendor,
      product,
      revision,
      isSonyMscCamera: vendor === "Sony" && (product === "DSC" || product === "Camcorder"),
    };
  }

  // =========================================================================
  // Sony Service Mode (Senser) Packet & Auth Framing
  // =========================================================================
  function packAuthPacket(cmd, data = new Uint8Array(0), salt = 0) {
    const payload = data instanceof Uint8Array ? data : new Uint8Array(data);
    if (payload.length > 512) {
      throw new ProtocolError("AuthPacket data exceeds 512 bytes");
    }
    const buf = new Uint8Array(AUTH_PACKET_SIZE);
    const dv = new DataView(buf.buffer);
    dv.setUint16(0, (~cmd) & 0xffff, false); // Big-endian bitwise NOT
    dv.setUint16(2, salt & 0xffff, false);   // Big-endian salt
    buf.set(payload, 4);
    return buf;
  }

  function unpackAuthPacket(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || []);
    if (u8.length !== AUTH_PACKET_SIZE) {
      throw new ProtocolError("AuthPacket must be 516 bytes, got " + u8.length);
    }
    const dv = new DataView(u8.buffer, u8.byteOffset, AUTH_PACKET_SIZE);
    const rawCmd = dv.getUint16(0, false);
    const salt = dv.getUint16(2, false);
    const ret = (((~rawCmd) & 0xffff) - salt) & 0xffff;
    return {
      rawCmd,
      salt,
      ret,
      data: u8.slice(4),
    };
  }

  function packSenserHeader({ size, pFunc, sequence, version = 0, miconType = 0, offsetType = 0, response = 0 }) {
    const buf = new Uint8Array(SENSER_HEADER_SIZE);
    const dv = new DataView(buf.buffer);
    dv.setUint32(0, size >>> 0, true);
    dv.setUint16(4, pFunc & 0xffff, true);
    dv.setUint16(6, sequence & 0xffff, true);
    buf[8] = version & 0xff;
    buf[9] = miconType & 0xff;
    buf[10] = offsetType & 0xff;
    buf[11] = response & 0xff;
    return buf;
  }

  function unpackSenserHeader(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || []);
    if (u8.length < SENSER_HEADER_SIZE) {
      throw new ProtocolError("SenserPacketHeader truncated: " + u8.length);
    }
    const dv = new DataView(u8.buffer, u8.byteOffset, SENSER_HEADER_SIZE);
    return {
      size: dv.getUint32(0, true),
      pFunc: dv.getUint16(4, true),
      sequence: dv.getUint16(6, true),
      version: u8[8],
      miconType: u8[9],
      offsetType: u8[10],
      response: u8[11],
    };
  }

  function packAdjustCommand(category, command, body = new Uint8Array(0)) {
    const b = body instanceof Uint8Array ? body : new Uint8Array(body);
    const out = new Uint8Array(4 + b.length);
    const dv = new DataView(out.buffer);
    dv.setUint16(0, category & 0xffff, true);
    dv.setUint16(2, command & 0xffff, true);
    out.set(b, 4);
    return out;
  }

  function buildSetFilePathPayload(pathStr) {
    if (!ALLOWED_PATHS.includes(pathStr)) {
      throw new GuardRefusalError("Refused non-allowlisted service path: " + pathStr);
    }
    const pathBytes = asciiToBytes(pathStr);
    return packAdjustCommand(CATEGORY_JIRITSU, CMD_SET_FILE_PATH, concatBytes(new Uint8Array([0x00]), pathBytes));
  }

  function buildGetFile2Payload() {
    return packAdjustCommand(CATEGORY_JIRITSU, CMD_GET_FILE2, new Uint8Array([0x00, 0xff, 0x00]));
  }

  async function buildSetFile2Payload(libBytes, expectedSha256Hex) {
    const u8 = libBytes instanceof Uint8Array ? libBytes : new Uint8Array(libBytes || []);
    if (u8.length === 0 || u8.length > LIB_MAX_BYTES) {
      throw new VerificationError("Library size " + u8.length + " bytes outside valid range 1.." + LIB_MAX_BYTES);
    }
    if (!isValidSha256Hex(expectedSha256Hex)) {
      throw new VerificationError("Invalid expected SHA-256 pin format");
    }
    const actual = await sha256Hex(u8);
    if (!constantTimeEqualHex(actual, expectedSha256Hex)) {
      throw new VerificationError(
        "SHA-256 mismatch before upload: actual=" + actual + " expected=" + expectedSha256Hex.toLowerCase()
      );
    }
    return packAdjustCommand(
      CATEGORY_JIRITSU,
      CMD_SET_FILE2,
      concatBytes(new Uint8Array([0x00, 0xff, 0x00]), u8)
    );
  }

  function buildFileDelete2Payload() {
    return packAdjustCommand(CATEGORY_JIRITSU, CMD_FILE_DELETE2, new Uint8Array([0x00, 0xff]));
  }

  // =========================================================================
  // Mandatory USB VID:PID Gates (Exact ILCE-7CM2 MSC 054C:0E8A & Service 054C:0336)
  // =========================================================================
  function _fmtUsbId(v) {
    return typeof v === "number" && Number.isInteger(v) && v >= 0 && v <= 0xffff
      ? v.toString(16).toUpperCase().padStart(4, "0")
      : "????";
  }

  function verifyMscDeviceId(vendorId, productId) {
    if (vendorId !== SONY_VID || productId !== SONY_PID_A7CII_MSC) {
      throw new GuardRefusalError(
        "IDENTITY REFUSED: expected " + EXPECTED_MODEL + " Mass Storage 054C:0E8A before START_SENSER, got " +
        _fmtUsbId(vendorId) + ":" + _fmtUsbId(productId) + ". Nothing was switched, written, or deleted."
      );
    }
  }

  function verifyServiceDeviceId(vendorId, productId) {
    if (vendorId !== SONY_VID || !SONY_SENSER_PIDS.includes(productId)) {
      throw new GuardRefusalError(
        "IDENTITY REFUSED: expected " + EXPECTED_MODEL + " Service Mode 054C:0336 (legacy 0x02A9 refused), got " +
        _fmtUsbId(vendorId) + ":" + _fmtUsbId(productId) + ". Nothing was staged, written, or deleted."
      );
    }
  }

  function evaluateReadcheckResult(resultText, opts = {}) {
    const raw = String(resultText || "");
    const expectedLevel = (opts && Number.isInteger(opts.expectedLevel)) ? opts.expectedLevel : null;

    // Scan FULL raw output (not only after levelIdx) so pre-section UNDO INCOMPLETE / NOT DONE never bypass.
    if (raw.includes("UNDO INCOMPLETE") || raw.includes("UNDO_INCOMPLETE")) {
      return { ok: false, undoIncomplete: true, reason: "UNDO INCOMPLETE" };
    }
    if (!raw) {
      return { ok: false, undoIncomplete: false, reason: "empty readcheck_result.txt" };
    }
    if (/(?:^|\n)NOT DONE:/.test(raw)) {
      return { ok: false, undoIncomplete: false, reason: "NOT DONE (rolled back)" };
    }

    // Always require canonical `readcheck 1 level <N>\n` header even when expectedLevel === null.
    const hdrMatch = raw.match(READCHECK_HEADER_RE);
    if (!hdrMatch) {
      return { ok: false, undoIncomplete: false, reason: "missing readcheck 1 level header" };
    }
    const detectedLevel = parseInt(hdrMatch[1], 10);
    if (expectedLevel !== null && detectedLevel !== expectedLevel) {
      return {
        ok: false,
        undoIncomplete: false,
        reason: "mismatched readcheck header level " + detectedLevel + " != expected " + expectedLevel,
      };
    }

    // Require anchored completion trailer AND exact CT6 byte offset (int(group) === digitsOffset == done.start(1)).
    const footerMatch = READCHECK_FOOTER_RE.exec(raw);
    if (!footerMatch) {
      return { ok: false, undoIncomplete: false, reason: "missing completion trailer" };
    }
    const footerLineStart = footerMatch.index + 1;
    const digitsOffset = footerLineStart + footerMatch[1].length;
    const declaredBytes = parseInt(footerMatch[2], 10);
    if (declaredBytes !== digitsOffset) {
      return {
        ok: false,
        undoIncomplete: false,
        reason: "completion trailer byte count mismatch (" + declaredBytes + " != " + digitsOffset + ")",
      };
    }

    const levelMarker = "\n== level " + detectedLevel + ":";
    const levelIdx = raw.indexOf(levelMarker);
    if (levelIdx < 0 || levelIdx >= footerLineStart) {
      return { ok: false, undoIncomplete: false, reason: "missing level " + detectedLevel + " section header" };
    }
    const activeSection = raw.slice(levelIdx, footerLineStart);
    if (/(?:^|\n)!! /.test(activeSection) || activeSection.includes(": !! ")) {
      return { ok: false, undoIncomplete: false, reason: "problem/refusal reported (!!)" };
    }
    if (/\bFAIL\b/.test(activeSection)) {
      return { ok: false, undoIncomplete: false, reason: "FAIL reported in readcheck_result.txt" };
    }
    if (/(?:^|\n)DONE:\s/.test(activeSection)) {
      return { ok: true, undoIncomplete: false, reason: "DONE" };
    }
    if (/(?:^|\n)NOTHING TO DO:\s/.test(activeSection)) {
      return { ok: true, undoIncomplete: false, reason: "NOTHING TO DO" };
    }
    return { ok: false, undoIncomplete: false, reason: "no DONE / NOTHING TO DO verdict line" };
  }

  function _validateIdentitySummary(summary, expectedProbes) {
    return Boolean(
      summary &&
      summary.verified === true &&
      summary.model === EXPECTED_MODEL &&
      summary.firmware === EXPECTED_FIRMWARE &&
      summary.buildId === EXPECTED_BUILD_ID &&
      summary.chassis === EXPECTED_CHASSIS &&
      Array.isArray(summary.probes) &&
      summary.probes.length === expectedProbes.length &&
      summary.probes.every((rec, idx) => {
        const exp = expectedProbes[idx];
        return Boolean(
          rec &&
          rec.ok === true &&
          rec.path === exp.path &&
          rec.bytes === exp.expectedLen &&
          isValidSha256Hex(rec.sha256) &&
          constantTimeEqualHex(rec.sha256, exp.expectedSha256)
        );
      })
    );
  }

  // =========================================================================
  // Strict Allowlist Packet Guard (Mirrors ct6_level1_run.py Guard)
  // =========================================================================
  class ServicePacketGuard {
    constructor(expectedLibSha256 = null, expectedLibSize = 0) {
      this.expectedLibSha256 = expectedLibSha256 ? expectedLibSha256.toLowerCase() : null;
      this.expectedLibSize = expectedLibSize;
      this.selectedPath = null;
      this.writes = 0;
      this.allowResultDelete = false;
      this.identityVerified = false;
    }

    markIdentityVerified(summary) {
      if (!_validateIdentitySummary(summary, IDENTITY_PROBES)) {
        throw new GuardRefusalError(
          "IDENTITY REFUSED: invalid or non-canonical 5-partition identity verification summary; write/delete remains blocked."
        );
      }
      this.identityVerified = true;
    }

    _markMockIdentityVerified(sym, summary, approvedProbes) {
      if (
        sym !== _MOCK_VERIFY_SYM ||
        !_APPROVED_MOCK_PROBE_SETS.has(approvedProbes) ||
        !_validateIdentitySummary(summary, approvedProbes)
      ) {
        throw new GuardRefusalError(
          "IDENTITY REFUSED: invalid mock 5-partition identity verification summary; write/delete remains blocked."
        );
      }
      this.identityVerified = true;
    }

    assertVendorRequestAllowed(req) {
      const okStart =
        req.request === SONY_VENDOR_START_SENSER.request &&
        req.value === SONY_VENDOR_START_SENSER.value &&
        req.index === SONY_VENDOR_START_SENSER.index;
      const okStop =
        req.request === SONY_VENDOR_STOP_SENSER.request &&
        req.value === SONY_VENDOR_STOP_SENSER.value &&
        req.index === SONY_VENDOR_STOP_SENSER.index;
      if (!okStart && !okStop) {
        throw new GuardRefusalError(
          "Refused unlisted vendor request (" + req.request + ", 0x" + req.value.toString(16) + ", 0x" + req.index.toString(16) + ")"
        );
      }
      if (req.data && req.data.byteLength > 0) {
        throw new GuardRefusalError("Refused vendor request carrying unexpected data bytes");
      }
    }

    async classifyAndValidate(pFunc, packetData) {
      if (pFunc !== PFUNC_ADJUST_CONTROL) {
        throw new GuardRefusalError("Refused pFunc 0x" + pFunc.toString(16) + " (only AdjustControl 0x40 allowed)");
      }
      if (!packetData || packetData.length < 4) {
        throw new GuardRefusalError("Refused truncated AdjustControl packet");
      }
      const dv = new DataView(packetData.buffer, packetData.byteOffset, 4);
      const category = dv.getUint16(0, true);
      const command = dv.getUint16(2, true);
      const body = packetData.subarray(4);

      if (category === 0x060b) {
        throw new GuardRefusalError("Hard-blocked coprocessor NOR debug category 0x060B");
      }
      if (category === 0x0603) {
        throw new GuardRefusalError("Hard-blocked NVRAM backup write category 0x0603");
      }
      if (category !== CATEGORY_JIRITSU) {
        throw new GuardRefusalError("Refused unlisted category 0x" + category.toString(16));
      }

      if (command === CMD_SET_FILE_PATH) {
        if (body.length < 2 || body[0] !== 0x00) {
          throw new GuardRefusalError("Malformed SET_FILE_PATH body");
        }
        const path = bytesToAscii(body.subarray(1));
        if (!ALLOWED_PATHS.includes(path)) {
          throw new GuardRefusalError("Refused SET_FILE_PATH outside strict allowlist: " + path);
        }
        return { name: "SET_FILE_PATH", path };
      }

      if (command === CMD_GET_FILE2) {
        if (body.length !== 3 || body[0] !== 0x00 || body[1] !== 0xff || body[2] !== 0x00) {
          throw new GuardRefusalError("Malformed GET_FILE2 body");
        }
        if (!this.selectedPath) {
          throw new GuardRefusalError("Refused GET_FILE2 without prior SET_FILE_PATH");
        }
        return { name: "GET_FILE2", path: this.selectedPath };
      }

      if (command === CMD_SET_FILE2) {
        if (!this.identityVerified) {
          throw new GuardRefusalError(
            "IDENTITY REFUSED: 5-partition Ver. 2.01 camera identity gate has not passed; SET_FILE2 blocked."
          );
        }
        if (this.selectedPath !== PATH_LIBJIT) {
          throw new GuardRefusalError("Refused SET_FILE2 when selected path is not " + PATH_LIBJIT);
        }
        if (this.writes > 0) {
          throw new GuardRefusalError("Refused second SET_FILE2 write in a single library step");
        }
        if (!this.expectedLibSha256) {
          throw new GuardRefusalError("Refused SET_FILE2 without pinned SHA-256 verification");
        }
        if (body.length < 4 || body[0] !== 0x00 || body[1] !== 0xff || body[2] !== 0x00) {
          throw new GuardRefusalError("Malformed SET_FILE2 prefix");
        }
        const libBytes = body.subarray(3);
        if (libBytes.length === 0 || libBytes.length > LIB_MAX_BYTES || libBytes.length !== this.expectedLibSize) {
          throw new GuardRefusalError("Refused SET_FILE2 size " + libBytes.length + " != pinned " + this.expectedLibSize);
        }
        const actual = await sha256Hex(libBytes);
        if (!constantTimeEqualHex(actual, this.expectedLibSha256)) {
          throw new GuardRefusalError("Refused SET_FILE2: SHA-256 verification failed at wire guard");
        }
        return { name: "SET_FILE2", path: this.selectedPath, sha256: actual };
      }

      if (command === CMD_FILE_DELETE2) {
        if (!this.identityVerified) {
          throw new GuardRefusalError(
            "IDENTITY REFUSED: 5-partition Ver. 2.01 camera identity gate has not passed; FILE_DELETE2 blocked."
          );
        }
        if (body.length !== 2 || body[0] !== 0x00 || body[1] !== 0xff) {
          throw new GuardRefusalError("Malformed FILE_DELETE2 body");
        }
        if (this.selectedPath === PATH_RESULT && this.allowResultDelete) {
          return { name: "FILE_DELETE2", path: PATH_RESULT };
        }
        if (this.selectedPath !== PATH_LIBJIT) {
          throw new GuardRefusalError("Refused FILE_DELETE2 on path " + String(this.selectedPath));
        }
        return { name: "FILE_DELETE2", path: PATH_LIBJIT };
      }

      throw new GuardRefusalError("Refused unlisted command 0x" + command.toString(16));
    }

    recordSent(info, responseCode, statusCode = undefined) {
      if (info.name === "SET_FILE_PATH") {
        if (responseCode === 0 && statusCode === ST_OK) {
          this.selectedPath = info.path;
        } else {
          this.selectedPath = null;
        }
      } else {
        if (info.name === "SET_FILE2") this.writes += 1;
        if (info.name === "FILE_DELETE2" && info.path === PATH_RESULT) this.allowResultDelete = false;
        this.selectedPath = null;
      }
    }
  }

  // =========================================================================
  // Manifest Parsing & Pre-Flight SHA-256 Verification (Refuses on Mismatch!)
  // =========================================================================
  function parseManifest(text) {
    const trimmed = String(text || "").trim();
    if (!trimmed) {
      throw new VerificationError("Manifest is empty");
    }
    const pins = Object.create(null);
    const levels = Object.create(null);
    let model = "ILCE-7CM2";
    let firmware = "2.01";
    let order = [];

    if (trimmed.startsWith("{") || trimmed.startsWith("[")) {
      let obj;
      try {
        obj = JSON.parse(trimmed);
      } catch (err) {
        throw new VerificationError("Invalid JSON manifest: " + err.message);
      }
      if (Array.isArray(obj)) {
        for (const row of obj) {
          if (!row || typeof row.file !== "string" || !isValidSha256Hex(row.sha256)) {
            throw new VerificationError("Invalid entry in JSON array manifest");
          }
          const base = row.file.split(/[\\/]/).pop();
          pins[base] = row.sha256.toLowerCase();
          if (Number.isInteger(row.level) && row.level > 0) levels[base] = row.level;
          order.push(base);
        }
      } else if (obj && typeof obj === "object") {
        if (Object.prototype.hasOwnProperty.call(obj, "model")) {
          if (typeof obj.model !== "string" || obj.model.trim() !== EXPECTED_MODEL) {
            throw new VerificationError(
              "Unsupported manifest model '" + String(obj.model) + "'; expected '" + EXPECTED_MODEL + "'"
            );
          }
          model = EXPECTED_MODEL;
        }
        if (Object.prototype.hasOwnProperty.call(obj, "firmware")) {
          if (typeof obj.firmware !== "string" || obj.firmware.trim() !== EXPECTED_FIRMWARE) {
            throw new VerificationError(
              "Unsupported manifest firmware '" + String(obj.firmware) + "'; expected '" + EXPECTED_FIRMWARE + "'"
            );
          }
          firmware = EXPECTED_FIRMWARE;
        }
        const map = obj.files || obj.pins || obj.modules;
        if (Array.isArray(map)) {
          for (const row of map) {
            if (!row || typeof row.file !== "string" || !isValidSha256Hex(row.sha256)) {
              throw new VerificationError("Invalid module row in manifest");
            }
            const base = row.file.split(/[\\/]/).pop();
            pins[base] = row.sha256.toLowerCase();
            if (Number.isInteger(row.level) && row.level > 0) levels[base] = row.level;
            order.push(base);
          }
        } else if (map && typeof map === "object") {
          for (const [k, v] of Object.entries(map)) {
            const hash = typeof v === "string" ? v : (v && typeof v.sha256 === "string" ? v.sha256 : "");
            if (!isValidSha256Hex(hash)) {
              throw new VerificationError("Invalid SHA-256 pin for " + k);
            }
            const base = k.split(/[\\/]/).pop();
            pins[base] = hash.toLowerCase();
            if (v && typeof v === "object" && Number.isInteger(v.level) && v.level > 0) levels[base] = v.level;
            order.push(base);
          }
        } else {
          // Flat { filename: sha256 } object
          for (const [k, v] of Object.entries(obj)) {
            if (k === "model" || k === "firmware" || k === "notes") continue;
            if (typeof v !== "string" || !isValidSha256Hex(v)) {
              throw new VerificationError("Invalid SHA-256 value for key " + k);
            }
            const base = k.split(/[\\/]/).pop();
            pins[base] = v.toLowerCase();
            order.push(base);
          }
        }
      }
    } else {
      // Standard sha256sum text lines: "<64-hex>  <filename>"
      const lines = trimmed.split(/\r?\n/);
      for (const rawLine of lines) {
        const line = rawLine.trim();
        if (!line || line.startsWith("#")) continue;
        const m = line.match(/^([0-9a-fA-F]{64})\s+\*?(.+)$/);
        if (!m) {
          throw new VerificationError("Unrecognized sha256sum manifest line: " + line.slice(0, 64));
        }
        const base = m[2].trim().split(/[\\/]/).pop();
        pins[base] = m[1].toLowerCase();
        order.push(base);
      }
    }

    if (order.length === 0) {
      throw new VerificationError("Manifest contains zero SHA-256 entries");
    }
    for (const base of order) {
      if (!(base in levels)) {
        const inferred = inferModuleLevel(base);
        if (inferred !== null) levels[base] = inferred;
      }
    }
    return { model, firmware, pins, levels, order };
  }

  /**
   * Verifies every selected .so file using crypto.subtle.digest('SHA-256', ...)
   * against the parsed manifest BEFORE any USB transfer may begin.
   *
   * @param {Array<{name: string, bytes: Uint8Array}>} fileList
   * @param {{pins: Record<string, string>, order?: string[]}} manifest
   * @param {{requireAllManifestFiles?: boolean}} [opts]
   */
  async function verifyPayloadManifest(fileList, manifest, opts = {}) {
    if (!manifest || !manifest.pins || Object.keys(manifest.pins).length === 0) {
      throw new VerificationError("A valid SHA-256 manifest must be loaded before verification");
    }
    const items = [];
    const byName = Object.create(null);

    for (const f of fileList || []) {
      const base = String(f.name || "").split(/[\\/]/).pop();
      if (!base.endsWith(".so")) continue;
      const bytes = f.bytes instanceof Uint8Array ? f.bytes : new Uint8Array(f.bytes || []);
      byName[base] = bytes;
    }

    const names = Object.keys(byName).sort();
    if (names.length === 0) {
      return {
        ok: false,
        verifiedCount: 0,
        failedCount: 1,
        items: [{ name: "(none)", size: 0, actualSha256: "", expectedSha256: "", status: "FAIL", reason: "No .so files selected" }],
      };
    }

    let verifiedCount = 0;
    let failedCount = 0;

    for (const name of names) {
      const bytes = byName[name];
      const expected = manifest.pins[name] || "";
      const actual = await sha256Hex(bytes);
      let status = "PASS";
      let reason = "Verified";

      const isElf = bytes.length >= 4 && bytes[0] === 0x7f && bytes[1] === 0x45 && bytes[2] === 0x4c && bytes[3] === 0x46;

      if (bytes.length === 0) {
        status = "FAIL";
        reason = "Empty file (0 bytes)";
      } else if (bytes.length > LIB_MAX_BYTES) {
        status = "FAIL";
        reason = "Exceeds 65,520-byte camera upload limit (" + bytes.length + " B)";
      } else if (!isElf) {
        status = "FAIL";
        reason = "Not an ELF binary (missing 0x7F 'ELF' magic)";
      } else if (!expected) {
        status = "FAIL";
        reason = "Unlisted in SHA-256 manifest (refused)";
      } else if (!constantTimeEqualHex(actual, expected)) {
        status = "FAIL";
        reason = "SHA-256 mismatch (refused)";
      }

      if (status === "PASS") verifiedCount++;
      else failedCount++;

      const expectedLevel =
        manifest.levels && Number.isInteger(manifest.levels[name])
          ? manifest.levels[name]
          : inferModuleLevel(name);
      items.push({
        name,
        size: bytes.length,
        actualSha256: actual,
        expectedSha256: expected,
        expectedLevel,
        status,
        reason,
        bytes: status === "PASS" ? bytes : null,
      });
    }

    if (opts.requireAllManifestFiles) {
      for (const reqName of Object.keys(manifest.pins)) {
        if (!byName[reqName]) {
          failedCount++;
          items.push({
            name: reqName,
            size: 0,
            actualSha256: "",
            expectedSha256: manifest.pins[reqName],
            status: "FAIL",
            reason: "Missing required file from manifest",
            bytes: null,
          });
        }
      }
    }

    // Order verified items by manifest order if provided
    if (Array.isArray(manifest.order) && manifest.order.length > 0) {
      const rank = Object.create(null);
      manifest.order.forEach((n, idx) => { rank[n] = idx; });
      items.sort((a, b) => {
        const ra = a.name in rank ? rank[a.name] : 999999;
        const rb = b.name in rank ? rank[b.name] : 999999;
        return ra !== rb ? ra - rb : a.name.localeCompare(b.name);
      });
    }

    return {
      ok: failedCount === 0 && verifiedCount > 0,
      verifiedCount,
      failedCount,
      items,
    };
  }

  // =========================================================================
  // WebUSB Device Transport Wrapper (Browser Chrome/Edge/Android OTG)
  // =========================================================================
  class WebUsbTransport {
    constructor(usbDevice) {
      this.device = usbDevice;
      this.interfaceNumber = -1;
      this.epIn = -1;
      this.epOut = -1;
    }

    get vendorId() { return this.device.vendorId; }
    get productId() { return this.device.productId; }

    async open() {
      if (!this.device.opened) {
        await this.device.open();
      }
      if (!this.device.configuration) {
        await this.device.selectConfiguration(1);
      }
      const cfg = this.device.configuration;
      for (const iface of cfg.interfaces) {
        for (const alt of iface.alternates) {
          let epIn = -1;
          let epOut = -1;
          for (const ep of alt.endpoints) {
            if (ep.type === "bulk" && ep.direction === "in" && epIn < 0) epIn = ep.endpointNumber;
            if (ep.type === "bulk" && ep.direction === "out" && epOut < 0) epOut = ep.endpointNumber;
          }
          if (epIn >= 0 && epOut >= 0) {
            this.interfaceNumber = iface.interfaceNumber;
            this.epIn = epIn;
            this.epOut = epOut;
            await this.device.claimInterface(this.interfaceNumber);
            if (alt.alternateSetting !== 0) {
              await this.device.selectAlternateInterface(this.interfaceNumber, alt.alternateSetting);
            }
            return;
          }
        }
      }
      throw new ProtocolError("No bulk IN/OUT endpoints found on selected USB device");
    }

    async close() {
      if (this.device && this.device.opened) {
        if (this.interfaceNumber >= 0) {
          try { await this.device.releaseInterface(this.interfaceNumber); } catch (_e) {}
        }
        try { await this.device.close(); } catch (_e) {}
      }
    }

    async writeBulk(data) {
      const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
      const res = await this.device.transferOut(this.epOut, u8);
      if (res.status !== "ok") {
        if (res.status === "stall") await this.device.clearHalt("out", this.epOut);
        throw new ProtocolError("USB bulk OUT failed: " + res.status);
      }
      if (res.bytesWritten !== u8.length) {
        throw new ProtocolError(
          "USB bulk OUT short write: wrote " + res.bytesWritten + " of " + u8.length + " bytes"
        );
      }
      return res.bytesWritten;
    }

    async readBulk(length) {
      const res = await this.device.transferIn(this.epIn, length);
      if (res.status !== "ok") {
        if (res.status === "stall") await this.device.clearHalt("in", this.epIn);
        throw new ProtocolError("USB bulk IN failed: " + res.status);
      }
      if (!res.data) return new Uint8Array(0);
      return new Uint8Array(res.data.buffer, res.data.byteOffset, res.data.byteLength);
    }

    async vendorRequestOut(request, value, index) {
      const res = await this.device.controlTransferOut({
        requestType: "vendor",
        recipient: "other",
        request,
        value,
        index,
      });
      if (res.status !== "ok") {
        throw new ProtocolError("USB vendor control transfer failed: " + res.status);
      }
    }
  }

  // =========================================================================
  // High-Level MSC Inquiry & Sony Service-Mode RAM Loader Session
  // =========================================================================
  class SonyRamLoaderSession {
    constructor(transport, onLog = null) {
      this.transport = transport;
      this.onLog = typeof onLog === "function" ? onLog : () => {};
      this.sequence = 1;
      this.mscTag = 1;
    }

    log(msg) {
      this.onLog(msg);
    }

    // --- MSC BBB Helpers (VID 0x054C / PID 0x0E8A) ---
    async mscCommandIn(cdb, readLen) {
      const tag = this.mscTag++;
      await this.transport.writeBulk(packCBW({
        tag,
        dataTransferLength: readLen,
        flags: MSC_DIR_IN,
        lun: 0,
        command: cdb,
      }));
      const data = readLen > 0 ? await this.transport.readBulk(readLen) : new Uint8Array(0);
      const csw = unpackCSW(await this.transport.readBulk(CSW_SIZE));
      if (csw.tag !== tag) {
        throw new ProtocolError("MSC CSW tag mismatch: got " + csw.tag + " expected " + tag);
      }
      return { data, csw };
    }

    async mscInquiry() {
      verifyMscDeviceId(this.transport.vendorId, this.transport.productId);
      const probe = await this.mscCommandIn(buildInquiryCdb(36), 36);
      if (probe.csw.status !== 0) {
        const senseRes = await this.mscCommandIn(buildRequestSenseCdb(18), 18);
        const sense = parseMscSense(senseRes.data);
        throw new ProtocolError("MSC INQUIRY failed (sense " + sense.key + "/" + sense.asc + "/" + sense.ascq + ")");
      }
      return parseInquiry(probe.data);
    }

    // --- Senser Auth Helpers ---
    async _sendAuthPacket(cmd, data = new Uint8Array(0)) {
      await this.transport.writeBulk(packAuthPacket(cmd, data, 0));
      const raw = await this.transport.readBulk(AUTH_PACKET_SIZE);
      return unpackAuthPacket(raw);
    }

    async startSenser(guard) {
      guard.assertVendorRequestAllowed(SONY_VENDOR_START_SENSER);
      await this.transport.vendorRequestOut(
        SONY_VENDOR_START_SENSER.request,
        SONY_VENDOR_START_SENSER.value,
        SONY_VENDOR_START_SENSER.index
      );
    }

    async stopSenser(guard) {
      guard.assertVendorRequestAllowed(SONY_VENDOR_STOP_SENSER);
      await this.transport.vendorRequestOut(
        SONY_VENDOR_STOP_SENSER.request,
        SONY_VENDOR_STOP_SENSER.value,
        SONY_VENDOR_STOP_SENSER.index
      );
    }

    async authenticateSenser(opts = {}) {
      const allowMscSwitch = Boolean(opts && opts.allowMscSwitch);
      if (allowMscSwitch) {
        if (
          this.transport.vendorId !== SONY_VID ||
          (this.transport.productId !== SONY_PID_A7CII_MSC && !SONY_SENSER_PIDS.includes(this.transport.productId))
        ) {
          verifyMscDeviceId(this.transport.vendorId, this.transport.productId);
        }
      } else {
        verifyServiceDeviceId(this.transport.vendorId, this.transport.productId);
      }
      const isPid0336 = this.transport.productId === SONY_PID_SENSER;
      for (let i = 0; i < 3; i++) {
        const chall = await this._sendAuthPacket(1);
        if (chall.ret !== 2 && chall.ret !== 8) {
          throw new ProtocolError("Unexpected Senser auth challenge code: " + chall.ret);
        }
        const keys = chall.ret === 2 ? SENSER_KEYS_SHA1 : SENSER_KEYS_SHA256;
        const input = isPid0336 ? concatBytes(chall.data, keys[i]) : chall.data.subarray(0, 4);
        const digest = chall.ret === 2 ? sha1Faulty(input) : await sha256Bytes(input);
        const reply = await this._sendAuthPacket(3, concatBytes(new Uint8Array([0x01]), digest));
        if (reply.ret !== 4) {
          throw new ProtocolError("Senser auth round " + (i + 1) + " rejected: " + reply.ret);
        }
      }
      const fin = await this._sendAuthPacket(5);
      if (fin.ret !== 6 || fin.data[0] !== 1) {
        throw new ProtocolError("Senser auth final check failed (ret=" + fin.ret + ", status=" + fin.data[0] + ")");
      }
      this.log("Service authentication succeeded (3 rounds verified).");
    }

    // --- Phase A: Switch camera from Mass Storage (0x0E8A) to Service Mode (0x0336) ---
    async switchMscToServiceMode() {
      // Mandatory pre-switch MSC USB VID:PID gate BEFORE START_SENSER (054C:0E8A ONLY)
      verifyMscDeviceId(this.transport.vendorId, this.transport.productId);
      const guard = new ServicePacketGuard();
      this.log("Verified MSC 054C:0E8A (ILCE-7CM2). Sending StartSenser request on Mass Storage interface...");
      try {
        await this.startSenser(guard);
      } catch (_e) {
        // Camera may immediately drop off the bus to re-enumerate as 0x0336
      }
      try {
        await this.authenticateSenser({ allowMscSwitch: true });
      } catch (_e) {
        this.log("Camera disconnected from Mass Storage to re-enumerate in Service Mode (0x0336).");
      }
    }

    // --- Service Mode Packet Exchange (matching ct1_common.read_service_answer) ---
    async _readServiceAnswer(expectedSeq) {
      let rawHdr = new Uint8Array(0);
      for (let tries = 0; tries < 4; tries++) {
        rawHdr = await this.transport.readBulk(SENSER_HEADER_SIZE);
        if (rawHdr.length > 0) break;
      }
      const hdr = unpackSenserHeader(rawHdr);
      if (hdr.sequence !== expectedSeq) {
        throw new ProtocolError("Service answer sequence " + hdr.sequence + " != expected " + expectedSeq);
      }
      if (hdr.size > MAX_SERVICE_REPLY_BYTES) {
        throw new ProtocolError("Service answer size " + hdr.size + " exceeds safe limit " + MAX_SERVICE_REPLY_BYTES);
      }
      const chunks = [];
      let totalReceived = 0;
      const total = hdr.size;
      let lastResponse = hdr.response;
      while (totalReceived < total) {
        const partRem = Math.min(total - totalReceived, SENSER_PART_MAX);
        let gotPart = 0;
        let empties = 0;
        while (gotPart < partRem) {
          const want = Math.min(partRem - gotPart, 0x8000);
          const ask = Math.ceil(want / USB_PACKET_SIZE) * USB_PACKET_SIZE;
          const chunk = await this.transport.readBulk(ask);
          if (chunk.length === 0) {
            empties++;
            if (empties > 4) throw new ProtocolError("Service answer stalled at " + totalReceived + "/" + total);
            continue;
          }
          if (chunk.length > want) {
            throw new ProtocolError("Service answer overrun: " + chunk.length + " > " + want);
          }
          empties = 0;
          chunks.push(chunk);
          gotPart += chunk.length;
          totalReceived += chunk.length;
        }
        if (totalReceived < total) {
          const nextHdr = unpackSenserHeader(await this.transport.readBulk(SENSER_HEADER_SIZE));
          if (nextHdr.sequence !== expectedSeq) {
            throw new ProtocolError("Multi-part service answer sequence mismatch");
          }
          if (nextHdr.size > MAX_SERVICE_REPLY_BYTES) {
            throw new ProtocolError("Multi-part service answer size " + nextHdr.size + " exceeds safe limit");
          }
          lastResponse = nextHdr.response;
        }
      }
      return { response: lastResponse, data: concatBytes(...chunks) };
    }

    async sendGuardedAdjust(guard, payload) {
      const info = await guard.classifyAndValidate(PFUNC_ADJUST_CONTROL, payload);
      const seq = this.sequence;
      const header = packSenserHeader({
        size: payload.length,
        pFunc: PFUNC_ADJUST_CONTROL,
        sequence: seq,
      });
      await this.transport.writeBulk(concatBytes(header, payload));
      const ans = await this._readServiceAnswer(seq);
      this.sequence += 1;
      if (ans.response !== 0) {
        guard.recordSent(info, ans.response, null);
        throw new ProtocolError(info.name + " returned transport error " + ans.response);
      }
      if (!ans.data || ans.data.length < 4) {
        guard.recordSent(info, ans.response, null);
        throw new ProtocolError(
          info.name + " returned truncated Jiritsu status reply (" + (ans.data ? ans.data.length : 0) + " bytes)"
        );
      }
      const status = new DataView(ans.data.buffer, ans.data.byteOffset, 4).getUint32(0, true);
      guard.recordSent(info, ans.response, status);
      return { status, body: ans.data.subarray(4) };
    }

    async _selectPath(guard, pathStr) {
      const sel = await this.sendGuardedAdjust(guard, buildSetFilePathPayload(pathStr));
      if (sel.status !== ST_OK) {
        throw new ProtocolError(
          "SET_FILE_PATH(" + pathStr + ") failed: 0x" + sel.status.toString(16) +
          " (" + (STATUS_TEXT[sel.status] || "unknown") + ")"
        );
      }
      return sel;
    }

    async _readPath(guard, pathStr) {
      await this._selectPath(guard, pathStr);
      return this.sendGuardedAdjust(guard, buildGetFile2Payload());
    }

    async _deletePath(guard, pathStr) {
      await this._selectPath(guard, pathStr);
      return this.sendGuardedAdjust(guard, buildFileDelete2Payload());
    }

    _resolveAuthorizedIdentityProbes(requestedProbes) {
      const probes = requestedProbes !== undefined ? requestedProbes : IDENTITY_PROBES;
      if (probes === IDENTITY_PROBES) {
        return { probes: IDENTITY_PROBES, isCanonical: true };
      }
      if (this.transport instanceof MockSonyCameraTransport && _APPROVED_MOCK_PROBE_SETS.has(probes)) {
        return { probes, isCanonical: false };
      }
      throw new GuardRefusalError(
        "IDENTITY REFUSED: custom or forged identity probes are blocked; canonical Ver. 2.01 IDENTITY_PROBES are required."
      );
    }

    /**
     * Mandatory read-only 5-partition Ver. 2.01 (32014_05.2025101101) camera identity gate.
     * Reads all five allowlisted firmware identity files across nflasha7 (/), nflasha15 (/usr),
     * and nflasha8 (/cp) via GET_FILE2 ONLY (0 writes, 0 deletes) and enforces exact byte length,
     * constant-time SHA-256, and ASCII platform stamps before unlocking SET_FILE2 / FILE_DELETE2.
     */
    async verifyCameraIdentity(guard = null, opts = {}) {
      // Fail closed immediately: a reused guard MUST lose verified status before re-probing.
      if (guard) {
        guard.identityVerified = false;
      }
      verifyServiceDeviceId(this.transport.vendorId, this.transport.productId);
      const { probes, isCanonical } = this._resolveAuthorizedIdentityProbes(opts ? opts.probes : undefined);

      const activeGuard = guard || new ServicePacketGuard();
      activeGuard.identityVerified = false;
      const records = [];
      let seenBuild = EXPECTED_BUILD_ID;
      let seenChassis = EXPECTED_CHASSIS;

      this.log("Verifying 5-partition ILCE-7CM2 Ver. 2.01 (32014_05.2025101101) camera identity (read-only)...");
      for (const probe of probes) {
        if (
          !IDENTITY_PATHS.includes(probe.path) ||
          !Number.isInteger(probe.expectedLen) ||
          probe.expectedLen <= 0 ||
          !isValidSha256Hex(probe.expectedSha256)
        ) {
          throw new GuardRefusalError("IDENTITY REFUSED: malformed identity probe " + String(probe && probe.name));
        }
        let readRes;
        try {
          readRes = await this._readPath(activeGuard, probe.path);
        } catch (err) {
          if (err instanceof GuardRefusalError) throw err;
          throw new VerificationError(
            "IDENTITY REFUSED: unreadable " + probe.name + " [" + probe.partition + "] (" + err.message + "); " +
            "nothing was staged, written, or deleted."
          );
        }
        if (readRes.status !== ST_OK || !readRes.body || readRes.body.length === 0) {
          throw new VerificationError(
            "IDENTITY REFUSED: " + probe.name + " [" + probe.partition + "] missing or unreadable " +
            "(status 0x" + readRes.status.toString(16) + "); expected " + EXPECTED_MODEL + " Ver. " +
            EXPECTED_FIRMWARE + " build " + EXPECTED_BUILD_ID + ". Nothing was staged, written, or deleted."
          );
        }
        const actualSha = await sha256Hex(readRes.body);
        const preview = probe.expectedAscii !== null
          ? bytesToAscii(readRes.body.subarray(0, Math.min(readRes.body.length, 48))).trim()
          : null;
        if (readRes.body.length !== probe.expectedLen || !constantTimeEqualHex(actualSha, probe.expectedSha256)) {
          const extra = preview !== null ? (", got text='" + preview + "' vs expected='" + probe.expectedAscii + "'") : "";
          const knownNote = probe.name === "version.txt" && preview === "32014_05.2025092301"
            ? " [Known earlier Ver. 2.01 build 32014_05.2025092301 is intentionally blocked for safety — see Issue #15.]"
            : "";
          throw new VerificationError(
            "IDENTITY REFUSED: " + probe.name + " [" + probe.partition + "] mismatch — got " + readRes.body.length +
            " B sha256=" + actualSha.slice(0, 16) + "..., expected " + probe.expectedLen +
            " B sha256=" + probe.expectedSha256.slice(0, 16) + "..." + extra + "; target is " + EXPECTED_MODEL +
            " Ver. " + EXPECTED_FIRMWARE + " build " + EXPECTED_BUILD_ID + ". Nothing was staged, written, or deleted." +
            knownNote
          );
        }
        if (probe.expectedAscii !== null) {
          const txt = bytesToAscii(readRes.body).trim();
          if (txt !== probe.expectedAscii) {
            throw new VerificationError(
              "IDENTITY REFUSED: " + probe.name + " text '" + txt + "' != '" + probe.expectedAscii +
              "'. Nothing was staged, written, or deleted."
            );
          }
          if (probe.name === "version.txt") seenBuild = txt;
          if (probe.name === "chassis") seenChassis = txt;
        }
        records.push({
          name: probe.name,
          path: probe.path,
          partition: probe.partition,
          bytes: readRes.body.length,
          sha256: actualSha,
          ok: true,
        });
      }

      const summary = {
        verified: true,
        model: EXPECTED_MODEL,
        firmware: EXPECTED_FIRMWARE,
        buildId: seenBuild,
        chassis: seenChassis,
        probes: records,
      };
      if (isCanonical) {
        activeGuard.markIdentityVerified(summary);
      } else {
        activeGuard._markMockIdentityVerified(_MOCK_VERIFY_SYM, summary, probes);
      }
      this.log(
        "Identity gate PASS: " + summary.model + " Ver. " + summary.firmware +
        " build=" + summary.buildId + " chassis=" + summary.chassis +
        " (" + records.length + "/5 partition fingerprints matched, 0 writes)."
      );
      return summary;
    }

    /**
     * Runs ONE verified volatile RAM-loader library in Service Mode (0x0336 ONLY).
     * Mirrors ct6_level1_run.py + tools/camera_identity_gate.py step-for-step:
     *   1. Enforce exact Service Mode VID:PID 0x054C:0x0336 (refuse 0x02A9) and verify library SHA-256.
     *   2. StartSenser + 3-round authenticate.
     *   3. Mandatory read-only 5-partition Ver. 2.01 (32014_05.2025101101) camera identity gate BEFORE ANY write/delete.
     *   4. Ensure /tmp/jiritsu/libJit.so, readcheck_result.txt, and /tmp/jbusy are absent.
     *   5. Upload verified library to /tmp/jiritsu/libJit.so (camera runs constructor in RAM) and require ST_OK.
     *   6. Unconditionally delete /tmp/jiritsu/libJit.so (require ST_OK) and verify ST_NO_FILE (0x10000006).
     *   7. Read & strictly verify /tmp_wbshd/readcheck_result.txt, then clear it (require ST_OK + ST_NO_FILE).
     *   8. Unconditionally send StopSenser in finally (wrapped in try/catch so cleanup never masks real errors).
     */
    async runVerifiedLibrary({
      name,
      bytes,
      expectedSha256,
      expectedDeviceInfoSha256 = null,
      clearResultAfter = true,
      identityProbes = IDENTITY_PROBES,
      expectedLevel = null,
    }) {
      verifyServiceDeviceId(this.transport.vendorId, this.transport.productId);
      const { probes: authorizedProbes } = this._resolveAuthorizedIdentityProbes(identityProbes);
      const libPayload = await buildSetFile2Payload(bytes, expectedSha256);
      const guard = new ServicePacketGuard(expectedSha256, bytes.length);
      let resultText = "";
      let verdict = null;
      let uploadStatus = ST_OK;
      let identity = null;
      let primaryErr = null;

      await this.startSenser(guard);
      try {
        await this.authenticateSenser();

        // Step 1: Mandatory read-only 5-partition Ver. 2.01 camera identity gate (0 writes, 0 deletes)
        identity = await this.verifyCameraIdentity(guard, { probes: authorizedProbes });
        if (expectedDeviceInfoSha256) {
          const diHash = identity.probes[0].sha256;
          if (!constantTimeEqualHex(diHash, expectedDeviceInfoSha256)) {
            throw new VerificationError("DeviceInfo.xml hash mismatch: " + diHash);
          }
        }

        // Step 2-4: Confirm clean state before sending anything
        const checkLib = await this._readPath(guard, PATH_LIBJIT);
        if (checkLib.status !== ST_NO_FILE) {
          throw new ProtocolError("Refused: /tmp/jiritsu/libJit.so already exists on camera");
        }
        const checkRes = await this._readPath(guard, PATH_RESULT);
        if (checkRes.status !== ST_NO_FILE) {
          throw new ProtocolError("Refused: previous readcheck_result.txt still exists on camera");
        }
        const checkBusy = await this._readPath(guard, PATH_BUSY);
        if (checkBusy.status !== ST_NO_FILE) {
          throw new ProtocolError("Refused: /tmp/jbusy is present on camera");
        }

        // Step 5 & 6: Upload verified library, then ALWAYS delete it in finally (requiring ST_OK + ST_NO_FILE)
        this.log("Uploading verified " + name + " (" + bytes.length + " B, SHA-256 " + expectedSha256.slice(0, 12) + "...)");
        await this._selectPath(guard, PATH_LIBJIT);
        let uploadErr = null;
        try {
          const up = await this.sendGuardedAdjust(guard, libPayload);
          uploadStatus = up.status;
          this.log("Upload status: 0x" + uploadStatus.toString(16) + " (" + (STATUS_TEXT[uploadStatus] || "unknown") + ")");
        } catch (err) {
          uploadErr = err;
        } finally {
          this.log("Removing temporary /tmp/jiritsu/libJit.so from camera...");
          let cleanupErr = null;
          try {
            const del = await this._deletePath(guard, PATH_LIBJIT);
            if (del.status !== ST_OK) {
              throw new ProtocolError(
                "Cleanup failed: FILE_DELETE2(" + PATH_LIBJIT + ") returned 0x" +
                del.status.toString(16) + " (" + (STATUS_TEXT[del.status] || "unknown") + ")"
              );
            }
            const verifyGone = await this._readPath(guard, PATH_LIBJIT);
            if (verifyGone.status !== ST_NO_FILE) {
              throw new ProtocolError(
                "Cleanup check failed: /tmp/jiritsu/libJit.so returned 0x" +
                verifyGone.status.toString(16) + " (expected ST_NO_FILE 0x10000006)"
              );
            }
            this.log("Confirmed /tmp/jiritsu/libJit.so removed (ST_NO_FILE).");
          } catch (err) {
            cleanupErr = err;
          }
          if (cleanupErr) {
            if (uploadErr) {
              throw new ProtocolError(
                "Upload failed (" + uploadErr.message + ") AND libJit.so cleanup failed (" + cleanupErr.message + ")"
              );
            }
            throw cleanupErr;
          }
        }
        if (uploadErr) {
          throw uploadErr;
        }
        if (uploadStatus !== ST_OK) {
          throw new ProtocolError(
            "Upload failed for " + name + ": SET_FILE2 returned 0x" + uploadStatus.toString(16) +
            " (" + (STATUS_TEXT[uploadStatus] || "unknown") + ")"
          );
        }

        // Step 7: Read & strictly verify result from volatile RAM disk (/tmp_wbshd/readcheck_result.txt)
        const resRead = await this._readPath(guard, PATH_RESULT);
        if (resRead.status !== ST_OK || !resRead.body || resRead.body.length === 0) {
          throw new ProtocolError(
            "Module " + name + " produced no readable " + PATH_RESULT +
            " (status 0x" + resRead.status.toString(16) + ")"
          );
        }
        resultText = bytesToAscii(resRead.body);
        const resolvedExpectedLevel = Number.isInteger(expectedLevel) ? expectedLevel : inferModuleLevel(name);
        verdict = evaluateReadcheckResult(resultText, { expectedLevel: resolvedExpectedLevel });
        if (verdict.undoIncomplete) {
          throw new VerificationError(
            "CRITICAL: " + name + " reported UNDO INCOMPLETE. " +
            "Cold-boot the camera immediately (battery out 10-15s) before anything else."
          );
        }
        if (!verdict.ok) {
          throw new VerificationError(
            "Module " + name + " did not succeed (" + verdict.reason + "). Aborting remaining modules."
          );
        }
        if (clearResultAfter) {
          guard.allowResultDelete = true;
          const resDel = await this._deletePath(guard, PATH_RESULT);
          if (resDel.status !== ST_OK) {
            throw new ProtocolError(
              "Result cleanup failed: FILE_DELETE2(" + PATH_RESULT + ") returned 0x" +
              resDel.status.toString(16) + " (" + (STATUS_TEXT[resDel.status] || "unknown") + ")"
            );
          }
          const resGone = await this._readPath(guard, PATH_RESULT);
          if (resGone.status !== ST_NO_FILE) {
            throw new ProtocolError(
              "Result cleanup check failed: " + PATH_RESULT + " returned 0x" +
              resGone.status.toString(16) + " (expected ST_NO_FILE 0x10000006)"
            );
          }
        }
      } catch (err) {
        primaryErr = err;
        throw err;
      } finally {
        this.log("Sending StopSenser to return camera to normal mode...");
        try {
          await this.stopSenser(guard);
        } catch (stopErr) {
          this.log("WARNING: StopSenser cleanup failed: " + stopErr.message);
          if (!primaryErr) {
            throw stopErr;
          }
        }
      }

      return {
        name,
        uploadStatus,
        resultText,
        verdict,
        identity,
      };
    }
  }

  // =========================================================================
  // Hardware-Free Mock Transport & Complete In-Browser Dry-Run Self-Test
  // =========================================================================
  async function createSyntheticIdentityFixture() {
    // Pure clean-room synthetic 5-partition fixture (zero Sony binary blobs bundled)
    const files = {
      [PATH_DEVICE_INFO]: asciiToBytes("<plist>synthetic-shared-device-info</plist>"),
      [PATH_VERSION_TXT]: asciiToBytes(EXPECTED_BUILD_ID),
      [PATH_CHASSIS]: asciiToBytes(EXPECTED_CHASSIS + "\n"),
      [PATH_LAYOUT_MENU]: asciiToBytes("SYNTH_N15_LAYOUT_201_".repeat(16)),
      [PATH_DMM_CFG]: asciiToBytes("SYNTH_N8_DMMCFG_201__".repeat(32)),
    };
    const probes = [];
    for (const base of IDENTITY_PROBES) {
      const data = files[base.path];
      probes.push(Object.freeze({
        name: base.name,
        path: base.path,
        expectedLen: data.length,
        expectedSha256: await sha256Hex(data),
        partition: base.partition,
        expectedAscii: base.expectedAscii,
      }));
    }
    const frozenProbes = Object.freeze(probes);
    _APPROVED_MOCK_PROBE_SETS.add(frozenProbes);
    return { probes: frozenProbes, files };
  }

  class MockSonyCameraTransport {
    constructor(mode = "senser", opts = {}) {
      this.vendorId = typeof opts.vendorId === "number" ? opts.vendorId : SONY_VID;
      this.productId = typeof opts.productId === "number"
        ? opts.productId
        : (mode === "msc" ? SONY_PID_A7CII_MSC : SONY_PID_SENSER);
      this.mode = mode;
      this.started = false;
      this.stopped = false;
      this.authRound = 0;
      this.authenticated = false;
      this.selectedPath = null;
      this.files = opts.files
        ? Object.assign({}, opts.files)
        : {
          [PATH_DEVICE_INFO]: asciiToBytes("<DeviceInfo><Model>ILCE-7CM2</Model><Firmware>2.01</Firmware></DeviceInfo>"),
        };
      this.rxQueue = [];
      this.vendorLog = [];
      this.readPaths = [];
      this.setFile2Count = 0;
      this.deleteFile2Count = 0;
      this.simulatedLevel = Number.isInteger(opts.simulatedLevel) ? opts.simulatedLevel : 1;
    }

    async vendorRequestOut(request, value, index) {
      this.vendorLog.push({ request, value, index });
      if (value === SONY_VENDOR_START_SENSER.value) {
        this.started = true;
        this.authRound = 0;
        this.authenticated = false;
      } else if (value === SONY_VENDOR_STOP_SENSER.value) {
        this.stopped = true;
      }
    }

    async writeBulk(data) {
      const u8 = data instanceof Uint8Array ? data : new Uint8Array(data);
      // MSC CBW handling
      if (this.mode === "msc" && u8.length === CBW_SIZE && new DataView(u8.buffer, u8.byteOffset).getUint32(0, true) === CBW_SIGNATURE) {
        const dv = new DataView(u8.buffer, u8.byteOffset);
        const tag = dv.getUint32(4, true);
        const opcode = u8[15];
        if (opcode === SCSI_OP_INQUIRY) {
          const inq = new Uint8Array(36);
          inq.set(asciiToBytes("Sony    "), 8);
          inq.set(asciiToBytes("DSC             "), 16);
          inq.set(asciiToBytes("2.01"), 32);
          this.rxQueue.push(inq);
        }
        const csw = new Uint8Array(CSW_SIZE);
        const cdv = new DataView(csw.buffer);
        cdv.setUint32(0, CSW_SIGNATURE, true);
        cdv.setUint32(4, tag, true);
        cdv.setUint32(8, 0, true);
        csw[12] = 0;
        this.rxQueue.push(csw);
        return u8.length;
      }

      // Senser AuthPacket (516 B)
      if (!this.authenticated && u8.length === AUTH_PACKET_SIZE) {
        const pkt = unpackAuthPacket(u8);
        if (pkt.ret === 1) {
          const chall = new Uint8Array(512);
          for (let i = 0; i < 512; i++) chall[i] = (i + this.authRound * 17) & 0xff;
          this._lastChallenge = chall;
          // Use SHA-256 (ret=8) on rounds 0/2 and SHA-1 faulty (ret=2) on round 1 to exercise BOTH paths!
          const modeCode = this.authRound === 1 ? 2 : 8;
          this._lastMode = modeCode;
          this.rxQueue.push(packAuthPacket(modeCode, chall, 0));
          return u8.length;
        }
        if (pkt.ret === 3) {
          const keys = this._lastMode === 2 ? SENSER_KEYS_SHA1 : SENSER_KEYS_SHA256;
          const expected = this._lastMode === 2
            ? sha1Faulty(concatBytes(this._lastChallenge, keys[this.authRound]))
            : await sha256Bytes(concatBytes(this._lastChallenge, keys[this.authRound]));
          const got = pkt.data.subarray(1, 1 + expected.length);
          const match = pkt.data[0] === 1 && bytesToHex(got) === bytesToHex(expected);
          if (!match) {
            this.rxQueue.push(packAuthPacket(0x99, new Uint8Array(0), 0));
            return u8.length;
          }
          this.authRound += 1;
          this.rxQueue.push(packAuthPacket(4, new Uint8Array(0), 0));
          return u8.length;
        }
        if (pkt.ret === 5) {
          this.authenticated = this.authRound === 3;
          this.rxQueue.push(packAuthPacket(6, new Uint8Array([this.authenticated ? 1 : 0]), 0));
          return u8.length;
        }
      }

      // Senser Service Packet (12 B header + payload)
      const hdr = unpackSenserHeader(u8.subarray(0, SENSER_HEADER_SIZE));
      const payload = u8.subarray(SENSER_HEADER_SIZE, SENSER_HEADER_SIZE + hdr.size);
      const dv = new DataView(payload.buffer, payload.byteOffset, 4);
      const command = dv.getUint16(2, true);
      const body = payload.subarray(4);
      let replyBody = new Uint8Array(4);
      const rdv = new DataView(replyBody.buffer);

      if (command === CMD_SET_FILE_PATH) {
        this.selectedPath = bytesToAscii(body.subarray(1));
        rdv.setUint32(0, ST_OK, true);
      } else if (command === CMD_GET_FILE2) {
        this.readPaths.push(this.selectedPath);
        if (this.selectedPath && this.files[this.selectedPath]) {
          const f = this.files[this.selectedPath];
          replyBody = new Uint8Array(4 + f.length);
          new DataView(replyBody.buffer).setUint32(0, ST_OK, true);
          replyBody.set(f, 4);
        } else {
          rdv.setUint32(0, ST_NO_FILE, true);
        }
      } else if (command === CMD_SET_FILE2) {
        this.setFile2Count += 1;
        const lib = body.subarray(3);
        this.files[this.selectedPath] = lib.slice();
        const simLv = this.simulatedLevel;
        const resBody =
          "readcheck 1 level " + simLv + "\n" +
          "euid 0\n" +
          "== level " + simLv + ": simulated volatile RAM load\n" +
          "DONE: simulated volatile RAM load (" + lib.length + " B)\n";
        const lead = "== done, bytes written before this line: ";
        this.files[PATH_RESULT] = asciiToBytes(resBody + lead + (resBody.length + lead.length) + "\n");
        rdv.setUint32(0, ST_OK, true);
      } else if (command === CMD_FILE_DELETE2) {
        this.deleteFile2Count += 1;
        if (this.selectedPath && this.files[this.selectedPath]) {
          delete this.files[this.selectedPath];
          rdv.setUint32(0, ST_OK, true);
        } else {
          rdv.setUint32(0, ST_NO_FILE, true);
        }
      }
      this.rxQueue.push(packSenserHeader({
        size: replyBody.length,
        pFunc: hdr.pFunc,
        sequence: hdr.sequence,
        response: 0,
      }));
      this.rxQueue.push(replyBody);
      return u8.length;
    }

    async readBulk(_length) {
      if (this.rxQueue.length === 0) return new Uint8Array(0);
      return this.rxQueue.shift();
    }
  }

  async function runDryRunSelfTest() {
    const checks = [];
    const record = (name, ok, detail = "") => {
      checks.push({ name, ok: Boolean(ok), detail });
    };

    // 1. CBW / CSW exact framing
    const cbw = packCBW({ tag: 0x11223344, dataTransferLength: 36, flags: MSC_DIR_IN, lun: 0, command: buildInquiryCdb(36) });
    record("MSC CBW 31-byte USBC framing", cbw.length === 31 && bytesToAscii(cbw.subarray(0, 4)) === "USBC" && cbw[14] === 6 && cbw[15] === 0x12);
    const cswRaw = new Uint8Array([0x55, 0x53, 0x42, 0x53, 0x44, 0x33, 0x22, 0x11, 0, 0, 0, 0, 0]);
    const csw = unpackCSW(cswRaw);
    record("MSC CSW 13-byte USBS decode", csw.tag === 0x11223344 && csw.status === 0 && csw.dataResidue === 0);

    // 2. MSC Inquiry on simulated 0x0E8A device
    const mockMsc = new MockSonyCameraTransport("msc");
    const mscSess = new SonyRamLoaderSession(mockMsc);
    const inq = await mscSess.mscInquiry();
    record("MSC SCSI Inquiry (Sony DSC)", inq.isSonyMscCamera && inq.vendor === "Sony" && inq.product === "DSC");

    // 3. Sony faulty SHA-1 vector match against pmca/usb/crypto.py
    const faultyHex = bytesToHex(sha1Faulty(asciiToBytes("hello sony a7cii webusb test 1234567890")));
    record("Senser sha1_faulty matches PMCA-RE", faultyHex === "767efdf1a33ae50e1b60adcd9b83461da1b641df", faultyHex);

    // 4. SHA-256 verification gate: PASS on genuine ELF, REFUSE on 1-bit tamper & >65,520 B
    const fakeElf = new Uint8Array(128);
    fakeElf.set([0x7f, 0x45, 0x4c, 0x46, 2, 1, 1, 0], 0);
    for (let i = 8; i < fakeElf.length; i++) fakeElf[i] = (i * 13) & 0xff;
    const goodPin = await sha256Hex(fakeElf);
    const manifest = parseManifest(JSON.stringify({
      model: "ILCE-7CM2",
      firmware: "2.01",
      files: { "libJit_c2_level36_wifi_gallery_c2_v1.so": goodPin },
    }));

    const repOk = await verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: fakeElf }], manifest);
    record("SHA-256 manifest verification PASS", repOk.ok && repOk.verifiedCount === 1 && repOk.failedCount === 0);

    const tampered = fakeElf.slice();
    tampered[64] ^= 0x01;
    const repBad = await verifyPayloadManifest([{ name: "libJit_c2_level36_wifi_gallery_c2_v1.so", bytes: tampered }], manifest);
    record("SHA-256 tamper 1-bit REFUSED", !repBad.ok && repBad.failedCount === 1 && repBad.items[0].reason.includes("mismatch"));

    let threwOnTamperedUpload = false;
    try {
      await buildSetFile2Payload(tampered, goodPin);
    } catch (e) {
      threwOnTamperedUpload = e instanceof VerificationError;
    }
    record("Wire builder refuses tampered payload before USB write", threwOnTamperedUpload);

    const oversized = new Uint8Array(LIB_MAX_BYTES + 1);
    oversized.set([0x7f, 0x45, 0x4c, 0x46], 0);
    const overManifest = parseManifest((await sha256Hex(oversized)) + "  libJit_oversize.so\n");
    const repOver = await verifyPayloadManifest([{ name: "libJit_oversize.so", bytes: oversized }], overManifest);
    record("Oversized > 65,520 B .so REFUSED", !repOver.ok && repOver.items[0].reason.includes("65,520"));

    // 5. Packet Guard refuses NVRAM write (0x0603) and NOR debug (0x060B)
    const guard = new ServicePacketGuard(goodPin, fakeElf.length);
    let blockedNvram = false;
    let blockedNor = false;
    try { await guard.classifyAndValidate(PFUNC_ADJUST_CONTROL, packAdjustCommand(0x0603, 2, new Uint8Array(4))); }
    catch (e) { blockedNvram = e instanceof GuardRefusalError; }
    try { await guard.classifyAndValidate(PFUNC_ADJUST_CONTROL, packAdjustCommand(0x060b, 1, new Uint8Array(4))); }
    catch (e) { blockedNor = e instanceof GuardRefusalError; }
    record("Packet Guard blocks NVRAM (0x0603) & NOR debug (0x060B)", blockedNvram && blockedNor);

    // 6. Strict USB PID gates: refuse non-0E8A MSC before START_SENSER & refuse legacy 0x02A9 Service PID
    const wrongMsc = new MockSonyCameraTransport("msc", { productId: 0x0df3 });
    let blockedWrongMsc = false;
    try {
      await new SonyRamLoaderSession(wrongMsc).switchMscToServiceMode();
    } catch (e) {
      blockedWrongMsc = e instanceof GuardRefusalError && wrongMsc.vendorLog.length === 0;
    }
    record("MSC gate refuses non-0E8A PID before START_SENSER", blockedWrongMsc);

    const legacySenser = new MockSonyCameraTransport("senser", { productId: SONY_PID_SENSER_LEGACY });
    let blockedLegacyPid = false;
    try {
      await new SonyRamLoaderSession(legacySenser).runVerifiedLibrary({
        name: "libJit_c2_level36_wifi_gallery_c2_v1.so",
        bytes: fakeElf,
        expectedSha256: goodPin,
      });
    } catch (e) {
      blockedLegacyPid =
        e instanceof GuardRefusalError &&
        legacySenser.vendorLog.length === 0 &&
        legacySenser.setFile2Count === 0 &&
        legacySenser.deleteFile2Count === 0;
    }
    record("Service PID gate refuses legacy 0x02A9 before START_SENSER", blockedLegacyPid && SONY_SENSER_PIDS.length === 1 && SONY_SENSER_PIDS[0] === SONY_PID_SENSER);

    // 7. 5-partition identity gate refuses mismatched firmware BEFORE SET_FILE2 / FILE_DELETE2
    const synth = await createSyntheticIdentityFixture();
    const badVerFiles = Object.assign({}, synth.files, { [PATH_VERSION_TXT]: asciiToBytes("32014_04.2024090101") });
    const mockWrongCam = new MockSonyCameraTransport("senser", { files: badVerFiles });
    let blockedWrongId = false;
    try {
      await new SonyRamLoaderSession(mockWrongCam).runVerifiedLibrary({
        name: "libJit_c2_level36_wifi_gallery_c2_v1.so",
        bytes: fakeElf,
        expectedSha256: goodPin,
        identityProbes: synth.probes,
      });
    } catch (e) {
      blockedWrongId =
        e instanceof VerificationError &&
        mockWrongCam.setFile2Count === 0 &&
        mockWrongCam.deleteFile2Count === 0 &&
        mockWrongCam.stopped === true;
    }
    record("5-partition identity gate refuses wrong version.txt before SET_FILE2/FILE_DELETE2", blockedWrongId);

    // 8. Full end-to-end simulated Service Mode (0x0336) 5-partition verify + RAM load + delete + StopSenser
    const mockSenser = new MockSonyCameraTransport("senser", { files: synth.files, simulatedLevel: 36 });
    const sess = new SonyRamLoaderSession(mockSenser);
    const runRes = await sess.runVerifiedLibrary({
      name: "libJit_c2_level36_wifi_gallery_c2_v1.so",
      bytes: fakeElf,
      expectedSha256: goodPin,
      identityProbes: synth.probes,
    });
    const cleanAfter = !(PATH_LIBJIT in mockSenser.files) && !(PATH_RESULT in mockSenser.files);
    record(
      "Full simulated 0x0336 5-partition gate + RAM load + delete + StopSenser",
      runRes.uploadStatus === ST_OK &&
      runRes.identity &&
      runRes.identity.verified === true &&
      runRes.identity.probes.length === 5 &&
      runRes.resultText.includes("simulated volatile RAM load") &&
      cleanAfter &&
      mockSenser.stopped === true
    );

    const passed = checks.filter((c) => c.ok).length;
    return {
      ok: passed === checks.length,
      passed,
      total: checks.length,
      checks,
    };
  }

  return Object.freeze({
    // Constants
    SONY_VID,
    SONY_PID_A7CII_MSC,
    SONY_PID_SENSER,
    SONY_PID_SENSER_LEGACY,
    SONY_SENSER_PIDS,
    EXPECTED_MODEL,
    EXPECTED_FIRMWARE,
    EXPECTED_BUILD_ID,
    EXPECTED_CHASSIS,
    LIB_MAX_BYTES,
    MAX_SERVICE_REPLY_BYTES,
    CBW_SIGNATURE,
    CSW_SIGNATURE,
    CBW_SIZE,
    CSW_SIZE,
    MSC_DIR_OUT,
    MSC_DIR_IN,
    SCSI_OP_TEST_UNIT_READY,
    SCSI_OP_REQUEST_SENSE,
    SCSI_OP_INQUIRY,
    SONY_MSC_OP_EXT_CMD,
    SONY_VENDOR_START_SENSER,
    SONY_VENDOR_STOP_SENSER,
    AUTH_PACKET_SIZE,
    SENSER_HEADER_SIZE,
    PFUNC_PRODUCT_INFO,
    PFUNC_ADJUST_CONTROL,
    CATEGORY_JIRITSU,
    CMD_SET_FILE_PATH,
    CMD_SET_FILE2,
    CMD_GET_FILE2,
    CMD_FILE_DELETE2,
    PATH_DEVICE_INFO,
    PATH_VERSION_TXT,
    PATH_CHASSIS,
    PATH_LAYOUT_MENU,
    PATH_DMM_CFG,
    PATH_LIBJIT,
    PATH_RESULT,
    PATH_BUSY,
    IDENTITY_PROBES,
    IDENTITY_PATHS,
    ALLOWED_PATHS,
    ST_OK,
    ST_LOAD_FAILED,
    ST_NO_FILE,
    ST_REMOVE_FAILED,
    ST_BUSY,
    STATUS_TEXT,
    SENSER_KEYS_SHA1,
    SENSER_KEYS_SHA256,

    // Errors
    ProtocolError,
    GuardRefusalError,
    VerificationError,

    // Crypto & encoding
    sha256PureJs,
    sha256Bytes,
    sha256Hex,
    sha1Faulty,
    constantTimeEqualHex,
    isValidSha256Hex,
    bytesToHex,
    asciiToBytes,
    bytesToAscii,
    concatBytes,

    // Framing
    packCBW,
    unpackCSW,
    buildTestUnitReadyCdb,
    buildInquiryCdb,
    buildRequestSenseCdb,
    buildSonyExtCmdCdb,
    parseMscSense,
    parseInquiry,
    packAuthPacket,
    unpackAuthPacket,
    packSenserHeader,
    unpackSenserHeader,
    packAdjustCommand,
    buildSetFilePathPayload,
    buildGetFile2Payload,
    buildSetFile2Payload,
    buildFileDelete2Payload,

    // Guard, Identity Gates, Manifest, Transport, Session, Dry-Run Self-Test
    verifyMscDeviceId,
    verifyServiceDeviceId,
    inferModuleLevel,
    evaluateReadcheckResult,
    ServicePacketGuard,
    parseManifest,
    verifyPayloadManifest,
    WebUsbTransport,
    SonyRamLoaderSession,
    createSyntheticIdentityFixture,
    MockSonyCameraTransport,
    runDryRunSelfTest,
  });
});
