# Sony a7C II (`ILCE-7CM2`, Ver. `2.01`) — USB Service Mode & Jiritsu Wire Protocol Specification

This document specifies the **exact wire-level USB protocol** used to transition a Sony **ILCE-7CM2 (a7C II, Ver. `2.01`)** from USB Mass Storage into Service Mode (`Senser`) and execute volatile RAM-only modules in **one single USB session** (`one_session`).

> **Scope & Intellectual Property Notice**
>
> This specification documents the **public USB framing, state machine, opcodes, and safety guards** derived from open-source [`ma1co/Sony-PMCA-RE`](https://github.com/ma1co/Sony-PMCA-RE) and [`ArcaneLantern/a7iv-open-gate-test`](https://github.com/ArcaneLantern/a7iv-open-gate-test) / `a7cii` tooling. **Zero proprietary Sony firmware binaries or challenge keys are included here.**

---

## 1. USB Device Identifiers & Interfaces

| Camera State | USB `VID:PID` | Interface Class | Interface Protocol | Bulk Endpoints | Notes |
| --- | --- | --- | --- | --- | --- |
| **Mass Storage Mode (MSC)** | `054C:0E8A` | `0x08` (Mass Storage) | `0x50` (Bulk-Only Transport / BBB) | `EP_OUT` (idx 0), `EP_IN` (idx 0) | Camera set to `Setup -> USB -> USB Connection Mode = Mass Storage` |
| **Service Mode (`Senser`)** | `054C:0336` *(legacy Sony: `054C:02A9`)* | `0xFF` (Vendor-Specific) | Vendor | `EP_OUT[0]` / `EP_IN[0]` (command channel); `EP_OUT[1]` / `EP_IN[1]` (terminal — unused & blocked by guard) | Re-enumerates after Phase 2 switch; stays active until `STOP_SENSER` or disconnect |

### Host OS Interface Takeover Requirements (Before Phase 1)

| Host OS | Action Before Opening `054C:0E8A` |
| --- | --- |
| **Windows** | `libusb-win32` (`libusb0`) or WinUSB bound via Zadig to **both** `054C:0E8A` and `054C:0336`. |
| **macOS** | Enumerate `IOUSBHostDevice` via `ioreg -a -r -c IOUSBHostDevice -l`, find attached whole `IOMedia` BSD disk(s) (e.g. `disk4`), run `diskutil unmountDisk /dev/<disk>` (unmount, never eject), then call `detach_kernel_driver(0)` as `root` (`sudo`). |
| **Linux** | Resolve `/sys/bus/usb/devices/*` and `/proc/self/mounts`, `umount` mounted camera partitions, then `detach_kernel_driver(0)` as `root` (or with udev rules). |
| **Android (Unrooted)** | Request permission via `UsbManager.requestPermission()`, open `UsbDeviceConnection`, call `claimInterface(iface0, true)` (`force = true` detaches Android's kernel mass-storage driver without root). |

---

## 2. State Machine Overview

```text
[Cold Boot: Camera on STILLS, USB = Mass Storage (054C:0E8A)]
                         │
                         ▼
  Phase 1: Mass Storage Identification (MSC BBB / SCSI)
    - SCSI TEST UNIT READY (0x00) + INQUIRY (0x12)
    - Verify vendor == "Sony" and product in {"DSC", "Camcorder"}
                         │
                         ▼
  Phase 2: Switch to Service Mode (MSC -> Senser)
    - USB Control Transfer OUT: START_SENSER (bmRequestType=0x43, bRequest=1, wValue=0x37FF, wIndex=0xD7AA)
    - 3-round AuthPacket challenge/response on Bulk EP 0 (may drop off bus mid-exchange as camera switches)
    - Camera re-enumerates as 054C:0336 (bInterfaceClass=0xFF)
      (Note: a7C II may display its USB connection prompt — select "Mass Storage" on LCD; host waits up to 120s)
                         │
                         ▼
  Phase 3: Service Mode Session Auth (on 054C:0336)
    - USB Control Transfer OUT: START_SENSER (0x43, 1, 0x37FF, 0xD7AA)
    - 3-round AuthPacket challenge/response + finalize cmd 5 -> expect status 1
                         │
                         ▼
  Phase 4: One-Session Multi-Step Jiritsu Loop (N steps, 1 USB connection)
    For each pinned module (1..N):
      4a. Known-answer check: read ../../usr/share/pmbp/DeviceInfo.xml
      4b. Pre-flight guards:
            - /tmp/jiritsu/libJit.so must NOT exist (or delete ONLY if SHA-256 is in known kit pins)
            - ../../tmp_wbshd/readcheck_result.txt must NOT exist (or delete ONLY if SHA-256 matches prior saved step)
            - ../../tmp/jbusy must NOT exist
      4c. Select /tmp/jiritsu/libJit.so -> SET_FILE2 (0x4010) with pinned ELF bytes (<= 65,520 B)
            (Camera writes & dlopen()s constructor -> applies RAM patches -> writes result to RAM disk)
      4d. ALWAYS delete /tmp/jiritsu/libJit.so via FILE_DELETE2 (0x4012) and confirm ST_NO_FILE (0x10000006)
      4e. Read ../../tmp_wbshd/readcheck_result.txt via GET_FILE2 (0x4011), parse & verify step outcome
      4f. Record result SHA-256 as clear-key for Step i+1; stop immediately on any non-OK verdict
                         │
                         ▼
  Phase 5: Guaranteed Teardown (always executed in finally)
    - USB Control Transfer OUT: STOP_SENSER (bmRequestType=0x43, bRequest=1, wValue=0xC800, wIndex=0x2855)
    - Close USB handle; camera returns to normal shooting with all RAM patches active
```

---

## 3. Wire Framing Details

### 3.1 Phase 1 — USB Mass Storage Bulk-Only Transport (BBB)

Standard USB Mass Storage Class Bulk-Only Transport (`bInterfaceProtocol = 0x50`) on Bulk `EP_OUT[0]` / `EP_IN[0]`:

- **Command Block Wrapper (CBW — 31 bytes, little-endian):**
  | Offset | Size | Field | Value |
  | --- | --- | --- | --- |
  | `0x00` | 4 | `dCBWSignature` | `0x43425355` (`"USBC"`) |
  | `0x04` | 4 | `dCBWTag` | Host-chosen transaction tag |
  | `0x08` | 4 | `dCBWDataTransferLength` | Expected data phase length in bytes |
  | `0x0C` | 1 | `bmCBWFlags` | `0x00` = Host-to-Device (OUT), `0x80` = Device-to-Host (IN) |
  | `0x0D` | 1 | `bCBWLUN` | `0x00` |
  | `0x0E` | 1 | `bCBWCBLength` | CDB length (`6`..`16`) |
  | `0x0F` | 16 | `CBWCB` | Zero-padded SCSI Command Descriptor Block |

- **Command Status Wrapper (CSW — 13 bytes, little-endian):**
  | Offset | Size | Field | Value |
  | --- | --- | --- | --- |
  | `0x00` | 4 | `dCSWSignature` | `0x53425355` (`"USBS"`) |
  | `0x04` | 4 | `dCSWTag` | Echoed CBW tag |
  | `0x08` | 4 | `dCSWDataResidue` | Unprocessed byte count |
  | `0x0C` | 1 | `bCSWStatus` | `0x00` = Command Passed; non-zero -> issue SCSI `REQUEST SENSE` (`0x03`, 18 bytes) |

- **Identification CDBs:**
  - `TEST UNIT READY`: `[0x00, 0, 0, 0, 0, 0]` (0 data bytes)
  - `INQUIRY`: `[0x12, 0, 0, 0, 0x24, 0]` (36 bytes IN):
    - Bytes `8..15`: Vendor ID (ASCII, trimmed -> `"Sony"`)
    - Bytes `16..31`: Product ID (ASCII, trimmed -> `"DSC"` or `"Camcorder"`)

---

### 3.2 Phase 2 & 3 — Vendor Control Transfers & `Senser` Auth Framing

#### Vendor Control Transfers (`EP0`)

Both `START_SENSER` and `STOP_SENSER` are **zero-length** USB Control OUT transfers:
- `bmRequestType = 0x43` (`CTRL_OUT | CTRL_TYPE_VENDOR | CTRL_RECIPIENT_OTHER`)

| Operation | `bmRequestType` | `bRequest` | `wValue` | `wIndex` | Data |
| --- | --- | --- | --- | --- | --- |
| `START_SENSER` | `0x43` | `0x01` | `0x37FF` | `0xD7AA` | empty (`0` bytes) |
| `STOP_SENSER` | `0x43` | `0x01` | `0xC800` | `0x2855` | empty (`0` bytes) |

> **Guard Rule:** No other vendor control transfer is ever permitted by the transport guard.

#### `AuthPacket` (516 bytes, **big-endian**, over Bulk `EP_OUT[0]` / `EP_IN[0]`)

| Offset | Size | Field | Encoding |
| --- | --- | --- | --- |
| `0x00` | 2 | `cmd_inv` | `uint16_be`: bitwise NOT of command (`~cmd & 0xFFFF`) |
| `0x02` | 2 | `salt` | `uint16_be`: `0x0000` on host TX; camera echo salt on RX |
| `0x04` | 512 | `data` | Zero-padded payload |

On RX, the decoded return code is `ret = ((~cmd_inv) & 0xFFFF) - salt`.

**Handshake Flow (3 challenge rounds + finalize):**
1. For round `i` in `0, 1, 2`:
   - Send `AuthPacket(cmd=1, data=b"")`; read 516-byte response.
   - Expect `ret == 2` (legacy SHA-1 challenge) or `ret == 8` (SHA-256 challenge; used on modern BIONZ XR `054C:0336`).
   - Compute response digest from the challenge bytes (plus the round's local Sony-PMCA-RE key material when talking to `PID 0x0336`; **not bundled in this repository**).
   - Send `AuthPacket(cmd=3, data=b"\x01" + digest)`; expect `ret == 4`.
2. Finalize:
   - Send `AuthPacket(cmd=5, data=b"")`; expect `ret == 6` and `response.data[0] == 0x01`.

During Phase 2 on `054C:0E8A`, the camera may disconnect mid-exchange as it transitions to `054C:0336` — this is expected. Wait for `054C:0336` (`bInterfaceClass = 0xFF`) to enumerate (up to 120 s on a7C II while confirming the LCD USB prompt), then run Phase 3 on `054C:0336`.

---

### 3.3 Phase 4 — `Senser` Service Packet Framing (on `054C:0336`)

Every service request and response uses a **12-byte little-endian `SenserPacketHeader`** (`struct <IHHBBBB`) over Bulk `EP_OUT[0]` / `EP_IN[0]`:

| Offset | Size | Field | Type | Notes |
| --- | --- | --- | --- | --- |
| `0x00` | 4 | `size` | `uint32_le` | Total payload byte length (not counting the 12-byte header) |
| `0x04` | 2 | `pFunc` | `uint16_le` | Function group (`0x0010` ProductInfo, `0x0040` AdjustControl) |
| `0x06` | 2 | `sequence` | `uint16_le` | Monotonically incrementing sequence number starting at `1` |
| `0x08` | 1 | `version` | `uint8` | `0x00` |
| `0x09` | 1 | `miconType` | `uint8` | `0x00` |
| `0x0A` | 1 | `offsetType` | `uint8` | `0x00` |
| `0x0B` | 1 | `response` | `uint8` | `0x00` on TX; `0x00` = OK for `PFUNC_ADJUST` (`0x40`) on RX |

#### Critical Implementation Detail — Response Reader (Why PMCA-RE's Default Reader Drifts)
- On `054C:0336`, the camera sends each response part (up to `SENSER_PART_MAX = 0x100000` / 1 MiB) as:
  1. A **12-byte header** in its own short USB Bulk IN transfer (tolerate up to 4 zero-length packets before treating as stalled).
  2. Immediately followed by the part's raw payload bytes, read in chunks of up to `0x8000` (32 KiB) rounded up to the `512`-byte USB High-Speed packet multiple, **never** asking for more than the remaining part length (so the read never swallows the next 12-byte header).
- **Do NOT** discard an extra 512 bytes after every `0x8000` chunk (classic PMCA-RE's `SonySenserDevice.sendSenserPacket` behavior) — on BIONZ XR `054C:0336`, no padding packet is emitted, and skipping 512 bytes corrupts multi-chunk reads!

---

### 3.4 Jiritsu File Control Commands (`PFUNC_ADJUST = 0x0040`, Category `0x1001`)

Inside `PFUNC_ADJUST` (`pFunc = 0x0040`), every payload begins with a **4-byte little-endian `CommandHeader`** (`uint16_le category`, `uint16_le code`), followed by the command body. Every response payload begins with a **4-byte little-endian `uint32_le status`**.

| Command Name | `pFunc` | `category` | `code` | Request Body (after 4B header) | Response Body (after 4B status) | Purpose |
| --- | --- | --- | --- | --- | --- | --- |
| `SET_FILE_PATH` | `0x0040` | `0x1001` | `0x400F` | `0x00` + ASCII path bytes | *(empty)* | Selects target path for the **single** next file command (camera clears path after one use) |
| `SET_FILE2` | `0x0040` | `0x1001` | `0x4010` | `0x00 0xFF 0x00` + raw ELF `.so` bytes (max `65,520` bytes) | *(empty)* | Writes `/tmp/jiritsu/libJit.so` and triggers `dlopen()` constructor |
| `GET_FILE2` | `0x0040` | `0x1001` | `0x4011` | `0x00 0xFF 0x00` | File bytes | Reads previously selected path |
| `FILE_DELETE2` | `0x0040` | `0x1001` | `0x4012` | `0x00 0xFF` | *(empty)* | Deletes previously selected path |

#### Strictly Allowlisted Camera Paths (Transport Guard)

A compliant client **MUST** reject any `SET_FILE_PATH` outside these exact 4 paths:

| Path Bytes | Target on Camera | Permitted Operations |
| --- | --- | --- |
| `../../usr/share/pmbp/DeviceInfo.xml` | Read-only system XML | `GET_FILE2` only (known-answer check) |
| `/tmp/jiritsu/libJit.so` | Service partition loader slot (must be exact literal path for `dlopen()`) | `GET_FILE2`, `SET_FILE2` (once per step, SHA-256 pinned), `FILE_DELETE2` (always cleaned up) |
| `../../tmp_wbshd/readcheck_result.txt` | Volatile RAM disk result output | `GET_FILE2`, `FILE_DELETE2` (only when SHA-256 matches previously saved result) |
| `../../tmp/jbusy` | Busy lockfile probe | `GET_FILE2` only (must return `ST_NO_FILE`) |

#### Jiritsu Status Codes (`uint32_le`)

| Code | Constant | Meaning |
| --- | --- | --- |
| `0x00000000` | `ST_OK` | Success |
| `0x10000000` | `ST_LOAD_FAILED` | Written, but camera could not `dlopen()` library |
| `0x10000004` | `ST_MOUNT_FAILED` | Service partition did not mount |
| `0x10000006` | `ST_NO_FILE` | No such file (expected on pre-flight checks & post-delete confirm) |
| `0x10000008` | `ST_OPEN_WRITE_FAILED` | Open for writing failed |
| `0x10000009` | `ST_SHORT_WRITE` | Short write |
| `0x1000000B` | `ST_REMOVE_FAILED` | Delete failed |
| `0x1000000F` | `ST_PARTITION_FULL` | Refused: service partition full |
| `0x10000011` | `ST_BUSY` | Refused: `/tmp/jbusy` exists |
| `0x10000015` | `ST_NO_BUFFER` | No transfer buffer |
| `0x1000001C` | `ST_MKDIR_FAILED` | Folder create failed |
| `0x10000201` | `ST_MALFORMED` | Request refused as malformed (e.g., missing prior `SET_FILE_PATH`) |

---

## 4. Mandatory Client Safety Invariants

Every cross-platform implementation (Desktop, Android USB-OTG, or Bridge-backed) MUST enforce these invariants:

1. **Pre-Send SHA-256 Verification:** Hash every `.so` module in memory and verify `0 < len(bytes) <= 65520` and exact match against the pinned 64-hex SHA-256 before opening or writing to USB.
2. **Strict Packet Allowlist:** Block all non-allowlisted `pFunc` values (`0x20` firmware update, `0xFF00..0xFF03`, `category 0x0603` backup writes, `category 0x060B` coprocessor NOR flash writes, `code 0x4003` service partition format, `code 0x4006` firmware route, and Bulk endpoint index `!= 0`).
3. **Single-Write-Per-Step & Guaranteed Delete:** Allow at most one `SET_FILE2` per step onto `/tmp/jiritsu/libJit.so`, immediately followed by `FILE_DELETE2` + `GET_FILE2` expecting `ST_NO_FILE` even if `SET_FILE2` returned an error.
4. **Stop-on-First-Failure:** In `one_session`, parse `readcheck_result.txt` after every step (`complete`, `done` or `nothing_to_do`, and never `undo_incomplete`). Abort immediately if any step fails so later dependent steps are never sent.
5. **Guaranteed `STOP_SENSER`:** Always issue `STOP_SENSER` (`0x43, 0x01, 0xC800, 0x2855`) in a `finally` block before closing the USB device.
