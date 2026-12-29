# Sony a7C II (Ver. 2.01) Zero-Install WebUSB RAM Loader

Standalone, zero-dependency, offline browser loader for volatile RAM modules on **Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)** using WebUSB and WebCrypto.

## Supported Platforms

- **Desktop:** Google Chrome or Microsoft Edge (Windows, macOS, Linux)
- **Mobile:** Unrooted Android phone/tablet with Chrome + a USB-C OTG cable (no Python, no laptop, no PC drivers required on Android)

> WebUSB requires a secure context (`https://` or `http://localhost`). For local desktop use, serve this folder over loopback:
>
> ```bash
> python3 -B -m http.server 8000 --bind 127.0.0.1 --directory tools/webusb_loader
> ```
>
> Then open `http://127.0.0.1:8000/` in Chrome or Edge.

## Safety Guarantees

1. **100% Volatile RAM Only (`0` NAND persistence, `0` NVRAM writes) & Mandatory 5-Partition Identity Gate:**
   - Enforces exact USB VID:PID gating (`0x054C:0x0E8A` Mass Storage before `StartSenser`, and strict `0x054C:0x0336` Service Mode ONLY — legacy `0x02A9` is hard-refused).
   - Verifies exact byte length and SHA-256 across all **5 read-only ILCE-7CM2 Ver. 2.01 (`32014_05.2025101101`) identity files** (`DeviceInfo.xml`, `version.txt`, `chassis`, `LayoutMaster_Menu.uxc`, `DmmCfg.bin`) BEFORE any `SET_FILE2` or `FILE_DELETE2` command.
   - Strictly restricts execution paths to the volatile allowlist (`/tmp/jiritsu/libJit.so`, `/tmp_wbshd/readcheck_result.txt`, `/tmp/jbusy`), and hard-blocks NVRAM backup writes (`0x0603`) and coprocessor NOR debug commands (`0x060B`).
   - Always deletes `/tmp/jiritsu/libJit.so` immediately after execution and verifies `ST_NO_FILE (0x10000006)`.
   - Always sends `StopSenser` in a `finally` block so the camera exits Service Mode cleanly.
   - A cold boot (battery removal) restores 100% stock firmware state.
2. **Mandatory Pre-Flight SHA-256 Verification:**
   - Every selected `.so` file is hashed locally via `crypto.subtle.digest('SHA-256', ...)` and checked in constant time against a user-loaded JSON or `sha256sum` manifest before a single USB byte is transmitted.
   - Any missing pin, hash mismatch, non-ELF file, or file larger than `65,520 B` locks deployment and refuses to transmit.
3. **Zero External Dependencies / Zero CDNs:**
   - Strictly enforces a `connect-src 'none'` Content-Security-Policy. All hashing, protocol framing, and UI rendering happen offline inside your browser.

## Protocol Coverage (`webusb_pmca.js`)

Matches the verified Sony PMCA-RE USB framing:

- **USB IDs:** `VID 0x054C`, `PID 0x0E8A` (a7C II Mass Storage), `PID 0x0336` (Service Mode ONLY; legacy `0x02A9` strictly refused)
- **MSC Bulk-Only Transport (BBB):** 31-byte CBW (`USBC`), 13-byte CSW (`USBS`), SCSI `TEST UNIT READY` (`0x00`), `REQUEST SENSE` (`0x03`), `INQUIRY` (`0x12`), Sony `ExtCmd` (`0x7A`)
- **Service Mode (`Senser`):** `StartSenser` `(1, 0x37FF, 0xD7AA)`, `StopSenser` `(1, 0xC800, 0x2855)`, 3-round 516-byte big-endian `AuthPacket` (SHA-1 length-mask + SHA-256), 12-byte little-endian `SenserPacketHeader`, `AdjustControl` (`0x40`) category `0x1001` (`SET_FILE_PATH 0x400F`, `SET_FILE2 0x4010`, `GET_FILE2 0x4011`, `FILE_DELETE2 0x4012`).

## Hardware-Free Verification

- Click **Run Dry-Run Self-Test** inside `index.html` to test CBW/CSW framing, Senser auth, SHA-256 tamper refusal, guard refusals, and simulated Service Mode execution without hardware.
- CLI automated suite:
  ```bash
  node --check tools/webusb_loader/webusb_pmca.js
  python3 -B tools/tests/test_webusb_loader.py
  ```
