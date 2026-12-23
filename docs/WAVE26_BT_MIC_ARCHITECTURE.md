# Wave 26 — Android Bluetooth Wireless Mic Companion & Ver. `2.01` Camera Audio Core Architecture (`ILCE-7CM2`)

Wave 26 introduces a clean-room, end-to-end **Bluetooth Classic RFCOMM SPP Wireless Microphone** pipeline connecting any unrooted Android phone (`apps/android-bt-mic/`) directly to the Sony **ILCE-7CM2 (a7C II, Firmware Ver. `2.01`)** camera-side freestanding pure-C audio receiver core (`tools/src/bt_mic_core.{h,c}`), with **0** NAND/NVRAM writes, **0** `LICENSE_TYPE_*` touches, **0** floating-point / libc heap / ADRP / ARMv8.1 LSE instructions in camera code, and automatic Broadcom BSA stale-pairing self-healing.

---

## 1. Honest Verification Boundary (Binary-Proven vs Offline-Verified vs Live-Silicon Pending)

| Layer | Status | Exact Evidence |
| --- | --- | --- |
| **Ver. `2.01` Camera Bluetooth Stack (`bsa_server`, `libbsa.so`, `libInfraBluetoothClassic.so`, `libInfraBluetoothCore.so`)** | **Binary-Proven in Ver. `2.01` Firmware** | Directly verified from `nflasha15_unpacked` (`startBTCore.sh`, ELF `.dynsym` export addresses & sizes listed in Section 2). |
| **Ver. `2.01` Audio LPCM Ring Pipeline (`av-cam.bin` `CdLpcmPinSender` & `SET_LPCM`)** | **Binary-Proven in Ver. `2.01` Firmware** | Directly disassembled from `nflasha3_unpacked/av-cam.bin` (`0x082fd8..0x0830bc`, `0x082ca0..0x082ed8`, `0x0c1260..0x0c1400`, Section 3). |
| **Camera Pure-C Core (`tools/src/bt_mic_core.{h,c}`)** | **Compiled & Verified (Host x86_64 + WSL2 QEMU AArch64 + Capstone PIC)** | `176/176` assertions PASS on both x86_64 and Cortex-A53 `qemu-aarch64-static`; freestanding ARM64 PIC = `7,620 B` (`7,312 B` `.text` / `1,828` insns, `308 B` `.rodata`, `0` ADRP, `0` LSE, `0` FP, `0` `.data/.bss/.got`, `0` undef, `0` NVRAM). |
| **Android Kotlin Companion (`apps/android-bt-mic/`) & `BTM1`/`BTA1` Wire Parity** | **Implemented & Cross-Language Parity Verified** | Lookup tables, flags, CRC-16-CCITT, IMA-ADPCM (`244 B` / 10 ms), `BTM1`, and `BTA1` golden vectors verified bit-for-bit identical between `bt_mic_core.c` (x86_64 & AArch64) and `BtmProtocol.kt` / `BtmProtocolTest.kt`. Gradle APK build (`./gradlew :app:assembleDebug`) runs on a machine with Android SDK 35. |
| **Live `/tmp_bt/` `bsa_server` SPP Handshake & Runtime `CdLpcmPinSender` Heap Pointer (`x19`) Binding** | **Requires Live Silicon Verification** | Not yet executed on physical a7C II hardware. No live-silicon audio captures are claimed; Section 7 defines the exact 2-step read-only silicon bring-up probe. |

---

## 2. Binary-Proven Ver. `2.01` Bluetooth Classic Stack (`nflasha15_unpacked`)

### 2.1 Daemon Boot (`/usr/bin/startBTCore.sh`)
On Ver. `2.01`, the AP Linux side launches Broadcom's Bluetooth Server Architecture daemon (`bsa_server`, `8,620,728 B`, SHA-256 prefix `4e2c75171967ceaf`) with firmware blob `/usr/bin/bt_firm.hcd` (`60,143 B`, SHA-256 prefix `0ef5f870e88b0afb`):

```sh
/usr/bin/bsa_server -k /tmp_bt/ble_local_keys -u /tmp_bt/ -d /dev/ttyAMA3 -p /usr/bin/bt_firm.hcd -all=0 &
```

*(If `/dev/ttyBT` exists on ASTRA targets it overrides `/dev/ttyAMA3`; creating `/tmp_bt/DEBUG` enables `-b /log/snoop.cfa -all=5 > /log/bsa_log.txt` for HCI snoop diagnostics.)*

### 2.2 Verified `/usr/lib/libbsa.so` Exports (`158,944 B`, SHA-256 `4b59efa6874e09c7`)

| Category | Verified `.dynsym` Exports (File VA / Size) | Role in Wave 26 |
| --- | --- | --- |
| **BSA IPC Management** | `BSA_MgtOpenInit` (`0x10bd4`, 144 B), `BSA_MgtOpen` (`0x10c64`, 392 B), `BSA_MgtClose` (`0x10f84`, 172 B) | Connects camera receiver client to `/tmp_bt/` `bsa_server` socket. |
| **SPP RFCOMM Data Gateway** | `BSA_DgEnableInit` (`0x19fac`), `BSA_DgEnable` (`0x19ffc`), `BSA_DgListenInit` (`0x1a140`), `BSA_DgListen` (`0x1a1c8`), `BSA_DgOpenInit` (`0x1a350`), `BSA_DgOpen` (`0x1a3dc`), `BSA_DgCloseInit` (`0x1a428`), `BSA_DgClose` (`0x1a4a0`), `BSA_DgDisableInit` (`0x1a070`), `BSA_DgDisable` (`0x1a0e8`) | Hosts standard SPP RFCOMM server (`00001101-0000-1000-8000-00805F9B34FB`) receiving `BTM1` audio frames from Android. |
| **UIPC Streaming Channel** | `UIPC_Open` (`0xb4b0`), `UIPC_Read` (`0xb7e8`), `UIPC_Send` (`0xb6e8`), `UIPC_Close` (`0xb5a0`), `UIPC_Ioctl` (`0xb880`) | Low-overhead streaming read of `BTM1` uplink packets and write of 12-byte `BTA1` downlink acks. |
| **Stale-Bond Self-Heal** | `BSA_SecRemoveDeviceInit` (`0x12bec`), `BSA_SecRemoveDevice` (`0x12c68`), `BSA_SecBondInit` (`0x12888`), `BSA_SecBond` (`0x12904`), `BSA_SecSetSecurityInit` (`0x1240c`), `BSA_SecSetSecurity` (`0x12490`) | Evicts stale link keys automatically on `AUTH_FAIL` / `KEY_MISSING` / `LMP_TIMEOUT` or phone `BTM_FLAG_REBIND_REQ`. |
| **A2DP Sink (Reference)** | `BSA_AvkEnableInit` (`0x178dc`), `BSA_AvkEnable` (`0x17954`), `BSA_AvkOpenInit` (`0x17db4`), `BSA_AvkOpen` (`0x17e2c`) | Present in stock `libbsa.so`, though Wave 26 uses SPP RFCOMM (`BTM1`) for deterministic 48 kHz 10 ms framing, telemetry acks, and zero SBC/re-sampling latency. |

### 2.3 Sony Wrapper Libraries (Verified Exports)
- `/usr/lib/libInfraBluetoothClassic.so` (`138,448 B`, SHA-256 `37c0d3d14815622a`): exports `InfraBTClassicCore::startSppServer` (`0x012300`), `stopSppServer` (`0x012374`), `sppSessionOpenEvent` (`0x0124f4`), `sppSessionCloseEvent` (`0x0125c4`), `sppSendData` (`0x012780`), and `InfraBTClassicDataHolder::findSppUipc` (`0x014f68`).
- `/usr/lib/libInfraBluetoothCore.so` (`297,392 B`, SHA-256 `f58ec9d2b38982dd`): exports `sony_sec_remove_device_init` (`0x018724`), `sony_sec_remove_device` (`0x018734`), `sony_sec_bond_init` (`0x01858c`), `sony_sec_bond` (`0x01859c`), and re-exports `BSA_SecRemoveDevice` (`0x02bef8`) / `BSA_SecBond` (`0x02bb94`).

---

## 3. Binary-Proven Ver. `2.01` Audio LPCM Pipeline (`nflasha3_unpacked/av-cam.bin`)

`av-cam.bin` (`13,797,088 B`, SHA-256 prefix `90343f5f2edc0393`, physical base `0x401000000`, KVA `0xffffffc001000000`) drives the camera's 48 kHz LPCM encoder feed via `CdLpcmPinSender`:

1. **`CdLpcmPinSender::OpenLpcmMemUnit` (`0x082fd8..0x0830bc`):**
   - Checks `[x19 + 0x50] == 0x20` (already open guard).
   - Reads DMM memory unit ID from `[x19 + 0x4c]` and opens it via `0x278940` with DMM tag `0x810b076a` (`mov w3, #-0x7ef50000; movk w3, #0x76a`).
   - Stores returned physical ring base `[sp + 0x10]` into **`[x19 + 0x58]`**, byte size `[sp + 0x70]` into **`[x19 + 0x60]`**, and state `0x20` into `[x19 + 0x50]`.
2. **`CdLpcmPinSender::SendLpcmPin` (`0x082ca0..0x082ed8`):**
   - Builds a `0x20`-byte `SSAU` header (`'S','S','A','U'`) + `0x20`-byte `ETRY` header (`'E','T','R','Y'`) + `0x70`-byte entry payload.
   - Selects slot stride `w26` from mode byte `[x19 + 0x88]`:
     - `[x19 + 0x88] == 0` (**2ch / 16-bit 48 kHz**): **`0x1800` B** (`6,144 B` = `1,536` interleaved stereo `s16` frames = **`32.000 ms`**).
     - `[x19 + 0x88] != 0` (**4ch / 24-bit 48 kHz**): **`0x6000` B** (`24,576 B` = `32.000 ms`).
   - Cycles **8 ring slots (`0..7`)** in `[x19 + 0x18]` (`cmp w8, #7; csinc w9, wzr, w8, eq; str w9, [x19, #0x18]`).
   - Writes total ring bytes `w26 << 3` (`0xC000 B` = `49,152 B` = `256 ms` for 2ch/16-bit) to `[x22 + 0x18]`, ring base `x11 = [x19 + 0x58]` to `[x22 + 0x10]`, current slot address `x11 + slot_idx * w26` to `[x22 + 0x20]`, and slot byte size `w26` to `[x22 + 0x28]`.
3. **LPCM Buffer Handoff (`bgm/sfmc_bgm_output_audio.cpp`):**
   - `SET_LPCM(vfc, Rp)` (`0x0c1260..0x0c136c`, format string at `0x4084b8`) and `check_enough_lpcm_data_for_send_pin` (`0x0c1370..`) synchronize LPCM read pointers into `AvcEncAudioModule`.

`tools/src/bt_mic_core.c` matches this exact hardware cadence: `btm_fill_lpcm_slot(ring, out_s16_stereo, 1536, &telem)` outputs exact `0x1800`-byte (`6,144 B`) interleaved stereo `s16` 48 kHz slots backed by an 8-slot (`12,288`-frame = `256 ms`) SPSC ring buffer.

---

## 4. Shared Wire Protocol (`BTM1` / `BTA1`)

Transport: **Bluetooth Classic RFCOMM SPP** (`00001101-0000-1000-8000-00805F9B34FB`).

### 4.1 Phone → Camera Uplink Frame (`BTM1`, 16-Byte LE Header + Payload)

| Offset | Size | Type | Field | Semantics |
| --- | --- | --- | --- | --- |
| `0..3` | 4 B | `u8[4]` | `magic` | ASCII `"BTM1"` (`42 54 4D 31`) |
| `4..5` | 2 B | `u16 LE` | `seq` | Monotonic wrapping sequence counter (`0..65535`) |
| `6..7` | 2 B | `u16 LE` | `flags` | `bit0`=stereo, `bit1`=muted, `bit2`=keepalive, `bit3`=rebind_req, `bit4`=ima_adpcm (0=raw PCM16) |
| `8..9` | 2 B | `u16 LE` | `sample_rate_div100` | `480` (`48,000 Hz`) |
| `10..11` | 2 B | `u16 LE` | `payload_bytes` | Payload byte length (`0..2048`) |
| `12..13` | 2 B | `u16 LE` | `peak_q15` | Sender peak magnitude (`0..32767`) |
| `14..15` | 2 B | `u16 LE` | `crc16_ccitt` | CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`) over `header[0..13] + payload` |

**Payload Modes (10 ms @ 48 kHz = 480 samples/packet):**
- **IMA-ADPCM 4:1 Mono (`BTM_FLAG_IMA_ADPCM`):** `4`-byte self-sync header `[s16 LE predictor, u8 step_index (0..88), u8 0]` + `240` nibble bytes (low nibble = even sample, high nibble = odd sample) = **`244 B` payload (`195.2 kbps`, `208 kbps` wire)** — resilient across 15–20 m indoor Bluetooth Classic EDR links, and dropping any single packet never corrupts the next packet's decoder state.
- **IMA-ADPCM 4:1 Stereo (`BTM_FLAG_IMA_ADPCM | BTM_FLAG_STEREO`):** `8`-byte L+R header + `480` nibble bytes (low nibble = L, high nibble = R) = **`488 B` payload (`390.4 kbps`)**.
- **Raw PCM16 LE (`BTM_FLAG_IMA_ADPCM == 0`):** `960 B` mono (`768 kbps`) or `1,920 B` interleaved stereo (`1,536 kbps`). Mono inputs are expanded dual-mono (`L = R`) into the camera stereo ring.

### 4.2 Camera → Phone Downlink Ack (`BTA1`, 12 Bytes LE)

| Offset | Size | Type | Field | Semantics |
| --- | --- | --- | --- | --- |
| `0..3` | 4 B | `u8[4]` | `magic` | ASCII `"BTA1"` (`42 54 41 31`) |
| `4..5` | 2 B | `u16 LE` | `status_flags` | `bit0`=connected, `bit1`=recording, `bit2`=clipping, `bit3`=stale_bond_healed, `bit4`=muted, `bit5`=adpcm_active |
| `6..7` | 2 B | `u16 LE` | `underrun_count` | Saturating camera jitter-buffer underrun count |
| `8` | 1 B | `u8` | `buffer_fill_ms` | Remaining camera ring cushion (`0..255 ms`) |
| `9` | 1 B | `u8` | `peak_dbfs_abs` | Camera peak level magnitude (`0..96`, representing `-0..-96 dBFS`) |
| `10..11` | 2 B | `u16 LE` | `crc16_ccitt` | CRC-16/CCITT-FALSE over bytes `[0..9]` |

---

## 5. Camera Receiver Core & Stale-Bond Self-Heal FSM (`tools/src/bt_mic_core.{h,c}`)

- **Streaming Resync Parser (`btm_parser_feed`):** Handles 1-byte reads, split headers/payloads, leading/inter-frame garbage, and false `"BTM1"` magic inside garbage (advances by 1 byte on bad header/CRC so overlapping valid frames are never skipped).
- **SPSC 48 kHz Jitter Ring (`btm_ring_t`):** `12,288` stereo frames (`8 × 1,536` = `256 ms`), ARMv8.0 acquire/release (`ldar`/`stlr`, zero LSE).
  - **Pre-buffering:** Holds clean silence until fill reaches `slot_frames + target_delay_frames` (`32 ms + 32 ms = 64 ms` -> `32 ms` steady-state cushion after every slot read).
  - **Zero-Crossing Drift Compensation:** When post-read cushion drifts above `80 ms` (`3,840` frames), drops 1 sample at the lowest-energy zero-crossing (`-1` frame / `32 ms` = `650 ppm` pull-in). When cushion drifts below `24 ms` (`1,152` frames), duplicates 1 zero-crossing sample (`+1` frame / `32 ms`). Within `[24..80 ms]`, audio passes 100% bit-transparently.
  - **Micro-PLC:** On packet loss / underrun, smoothly fades `last_l` / `last_r` toward exact `0` via symmetric integer decay `(s * 251) >> 8` (`~0.17 dB/sample`, zero clicks/pops, exact zero convergence).
- **Broadcom BSA Stale-Pairing Self-Heal FSM (`btm_bt_fsm_t`):**
  ```
  IDLE --(START)--> LISTENING --(SPP_OPEN)--> STREAMING
                       ^                          |
                       |              (AUTH_FAIL / KEY_MISSING /
                (TICK >= deadline)     LMP_TIMEOUT / REBIND_REQ)
                       |                          v
                   RE_LISTEN <--(DONE/FAIL)-- BSA_SEC_REMOVE_DEV
                                               [emits BTM_ACT_SEC_REMOVE_DEVICE
                                                -> BSA_SecRemoveDevice(peer_bd_addr)]
  ```
  - Exponential backoff (`500 ms -> 1,000 ms -> 2,000 ms -> 4,000 ms -> cap 8,000 ms`), capped heal budget (`2` per `15 s` cooldown window) to prevent runaway removal loops, and `3,000 ms` silence watchdog.

---

## 6. Offline Verification Results

- **Host x86_64 (`-O2 -Wall -Wextra -Werror`):** `176/176` assertions PASS (`tools/tests/test_bt_mic_v1.c`).
- **WSL2 QEMU AArch64 Cortex-A53 (`-target aarch64-linux-musl -mcpu=cortex_a53 -static -O2`):** `176/176` assertions PASS, golden parity vectors bit-identical to x86_64.
- **Freestanding AArch64 PIC Capstone Audit (`-mcpu=cortex_a53-fp_armv8-neon -mno-outline-atomics -Os -mcmodel=tiny -ffreestanding -fno-builtin -fPIE -mgeneral-regs-only -nostdlib`):**
  - Total binary: **`7,620 B`** (`.text = 7,312 B` / `1,828` ARM64 instructions, `.rodata = 308 B`)
  - **`0` ADRP**, **`0` ARMv8.1 LSE**, **`0` FP/SIMD**, **`0 B` `.data/.bss/.got/.rela*`**, **`0` undefined symbols**, **`0` NVRAM / `LICENSE_TYPE_*` references**.
- **Cross-Language Parity (`bt_mic_core.c` <-> `BtmProtocol.kt`):**
  - `CRC-16("123456789") = 0x29b1`
  - `IMA_MONO_PAY = 000000007077777767cf9b26`
  - `BTM1_FRAME   = 42544d312a001000e0010c00007dbe7e000000007077777767cf9b26`
  - `BTA1_ACK     = 425441310b0003002006d0b3`

---

## 7. Exact 2-Step Real-Silicon Bring-Up Probe (When Connecting a Live a7C II)

Before enabling live audio injection into camera recordings, run these two strictly read-only / non-NVRAM silicon verification steps on a Ver. `2.01` a7C II:

1. **Step 1 — AP Linux `/tmp_bt/` Broadcom BSA SPP Loopback Verification (Zero Audio Injection):**
   - Confirm `/tmp_bt/` sockets are active (`startBTCore.sh` running `bsa_server`).
   - Run a small RAM-only AP test client calling `BSA_MgtOpenInit` / `BSA_MgtOpen` (`/tmp_bt/`) → `BSA_DgEnable` → `BSA_DgListen` (SPP UUID `00001101-0000-1000-8000-00805F9B34FB`) and feeding `UIPC_Read` bytes directly into `btm_receiver_ingest()`.
   - Connect `apps/android-bt-mic/` over Bluetooth Classic SPP, stream 30 s of IMA-ADPCM (`195 kbps`) and PCM16 (`768 kbps`), confirm `BTA1` acks update live on Android, and test forced stale-bond recovery (`BSA_SecRemoveDevice`) cleanly.
2. **Step 2 — Read-Only `av-cam.bin` `CdLpcmPinSender` Instance (`x19`) & DMM Cache Probe:**
   - Enter Movie standby (`48 kHz / 16-bit 2ch` audio) and capture the live `CdLpcmPinSender` instance pointer (`x19`) observed at `OpenLpcmMemUnit` (`0x082fd8`) / `SendLpcmPin` (`0x082e50`).
   - Verify **read-only** first:
     - `[x19 + 0x50] == 0x20` (open)
     - `[x19 + 0x88] == 0` (2ch/16-bit -> `0x1800`-byte stride)
     - `[x19 + 0x58]` points to a valid DMM physical buffer with `[x19 + 0x60] >= 0xC000` (`8 × 0x1800 B`)
     - `[x19 + 0x18]` increments `0..7` once every `32 ms`
   - Once the runtime `[x19 + 0x58]` DMM mapping and cacheability attributes (`dc cvac` / uncached DMM window) are confirmed on live silicon, bind `btm_receiver_pull_lpcm_slot(&rx, slot_ptr, 1536, &telem)` directly to the upcoming slot `((slot_idx + 1) & 7) * 0x1800` inside the live Movie recording pipeline.
