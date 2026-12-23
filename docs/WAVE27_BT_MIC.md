# Wave 27 — Camera-Side Bluetooth Classic Wireless Mic (`avcam_bt_audio_c2_v1` + `bt_mic_c2_v1`)

**Target Hardware & Firmware:** Sony ILCE-7CM2 (a7C II), Official Firmware Ver. `2.01`  
**Modules Delivered:**
1. **`avcam_bt_audio_c2_v1`** (Levels `19` / `20`, opt-in `--bt-mic`) — Fail-safe VIPT `av-cam.bin` 48 kHz LPCM audio bridge (`CdLpcmPinSender::OpenLpcmMemUnit` + `SendLpcmPin`)
2. **`bt_mic_c2_v1`** (Levels `36` / `37` / `38`, Cinema Lab Slot `#24`, opt-in `--bt-mic`) — Camera-side Broadcom BSA SPP RFCOMM receiver (`/tmp_bt/` + `libbsa.so`) with automatic stale-pairing self-heal (`BSA_SecRemoveDevice`), 48 KB DMM audio ring bridge, `UXMB` v1 toasts (`UX_SRC_BTMIC = 23u`), and lock-free Cinema HUD telemetry (`BTMC` v1 @ `H.data + 0x0200`)

---

## 1. Honest Verification Boundary

| Verification Gate | Status | Evidence |
|---|---|---|
| Ver. `2.01` `libbsa.so`, `libInfraBluetoothClassic.so`, `libInfraBluetoothCore.so` AArch64 disassembly & ABI proof | **VERIFIED (Offline Binary)** | All 23 exports & exact struct sizes/offsets locked via `_Static_assert` in `bt_bsa_abi.h` |
| Ver. `2.01` `av-cam.bin` cave & hook disassembly + REAL AArch64 machine-code execution | **VERIFIED (WSL2 QEMU AArch64)** | Compiled cave bytes (`1,476 B`, `368` insns, `0` ADRP, `0` LSE, `0` FP/SIMD regs) executed live under `qemu-aarch64-static`: `38/38` (L19) + `37/37` (L20) PASS (`0` failed) |
| `avcam_bt_audio_c2_v1` VIPT L19/L20 loader + CT6 parser + Capstone + Collision + Selftest | **VERIFIED (Host + QEMU)** | Host `6/6` (L19) + `5/5` (L20), CT6 parser `done=True`, `165` peer `av-cam.bin` headers `0` collisions, `36/36` `c2_level_run --selftest` (L19 & L20) |
| `bt_mic_c2_v1` Host + QEMU AArch64 unit & integration tests (mock `libbsa.so` + `BTM1`/`BTA1` + IMA-ADPCM + `BSA_SecRemoveDevice` + `BTAB` + `BTMC` + `UXMB`) | **VERIFIED (Host + QEMU AArch64)** | `96/96` PASS on Host x86_64 AND `96/96` PASS on WSL2 `qemu-aarch64-static` (`0` failed) |
| `bt_mic_c2_v1` PIC block + L36/37/38 `.so` Capstone + Collision + Selftest | **VERIFIED (Offline)** | PIC `16,192 B` (`0` ADRP, `0` LSE, `0` FP/SIMD regs, lock-free `bt_get`), `0` `pwrite64` in L36, `252` peer `appFw.so` headers `0` collisions, `36/36` `c2_level_run --selftest` (L36, L37, L38) |
| Combined Layer-1 QEMU Smoke (`avcam_bt_audio` L19 -> `bt_mic` L37 -> Re-Apply -> L36 -> Live Callbacks -> 1,425-leaf Menu Walker -> L38 + L20 Put-Back) | **VERIFIED (WSL2 Layer-1 QEMU)** | `all_ok=True`, `5/5` callback transitions, `6` runtime `makeText` labels, `menu_walker.ok=True` (`1,425` leaves, `5,867` rows, `0` errors), `appfw_text_restored=True`, `cp_diff_bytes=0`, `dmm_alloc==dmm_free` |
| **Live-Silicon Hardware Validation (Real Sony ILCE-7CM2 + Android `apps/android-bt-mic/`)** | **PENDING (Hardware Required)** | Ready for user live-camera bring-up per Section 6 below |

---

## 2. Binary-Proven Ver. `2.01` `libbsa.so` Structs & ABI

Verified directly by disassembling Ver. `2.01` `libbsa.so` (`158,944 B`, SHA-256 `4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187`), `libInfraBluetoothClassic.so` (`Spp::*`, `SppUipc::*`), and `libInfraBluetoothCore.so` (`sony_mgt_open*`, `sony_sec_remove_device*`). Zero guessed Broadcom SDK headers were used.

### 2.1 Verified Struct Sizes & Field Offsets (`bt_mic/bt_bsa_abi.h`)

| Struct | Verified `sizeof` | Field Offsets (Binary-Proven) | Firmware Proof Anchor |
|---|---:|---|---|
| `tBSA_MGT_OPEN` | `0x70` (`112 B`) | `+0x00 char uipc_path[100]` (`"/tmp_bt/"`), `+0x64 u8 pad[4]`, `+0x68 callback` | `BSA_MgtOpenInit` (`0x010bd4`: `7 x stp xzr, xzr`), `UIPC_Init` (`0x00b450`: `memcpy(..., 0x64)`), `BSA_MgtOpen` (`0x010cd8`: `ldr x0, [x20, #0x68]`) |
| `tBSA_MGT_CLOSE` | `0x04` (`4 B`) | `+0x00 u32 dummy` | `BSA_MgtCloseInit` (`0x010f0c`: `str wzr, [x20]`) |
| `tBSA_DG_ENABLE` | `0x08` (`8 B`) | `+0x00 p_cback` | `BSA_DgEnable` (`0x019ffc`: `cmd=0x4b0, len=8`) |
| `tBSA_DG_DISABLE` | `0x01` (`1 B`) | `+0x00 u8 dummy` | `BSA_DgDisable` (`0x01a0e8`: `cmd=0x4b1, len=1`) |
| `tBSA_DG_LISTEN` | `0x3C` (`60 B`) | `+0x00 u8 service` (`1`), `+0x01 u8 sec_mask` (`0x12`), `+0x02 char service_name[35]`, `+0x26 u16 handle` (**OUT**), `+0x28 u16 uuid.len`, `+0x2C u8 uuid.uu[16]` | `BSA_DgListen` (`0x01a1c8`: `mov w2, #0x3c`; `0x01a284`: `strh w0, [x21, #0x26]`), `Spp::pvtCoreDgListen` (`0x018090`) |
| `tBSA_DG_CLOSE` / `SHUTDOWN` | `0x02` (`2 B`) | `+0x00 u16 handle` | `BSA_DgClose` (`cmd=0x4b4, len=2`), `BSA_DgShutdown` (`cmd=0x4b5, len=2`) |
| `tBSA_DG_OPEN_MSG` | `0x0E` (`14 B`) | `+0x00 u16 status`, `+0x02 u8 bd_addr[6]`, `+0x08 u8 service`, `+0x0A u16 handle`, `+0x0C u8 uipc_channel` (`0x0B..0x11`) | `bsa_dg_event_hdlr` (`0x01a5b8`), `Spp::openSessionEvent` (`0x018bd4`) |
| `tBSA_DG_CLOSE_MSG` | `0x02` (`2 B`) | `+0x00 u16 handle` | `Spp::recv_spp_callback` (`0x01924c`) |
| `tBSA_SEC_REMOVE_DEV` | `0x06` (`6 B`) | `+0x00 u8 bd_addr[6]` | `BSA_SecRemoveDeviceInit` (`0x012bec`), `BSA_SecRemoveDevice` (`0x012c68`: `cmd=0x134, len=6`) |
| `BT_HDR` | `0x08` (`8 B`) | `+0x00 u16 event`, `+0x02 u16 len`, `+0x04 u16 offset`, `+0x06 u16 layer_specific` | `uipc_cl_dg_send_buf` (`0x0107e8`), `SppUipc::recv_callback` (`0x019684`) |

### 2.2 Critical Broadcom BSA / UIPC Traps Caught by Disassembly

1. **`UIPC_Send` Rejects DG Channels (`0x0B..0x11`):** Disassembly of `UIPC_Send` (`0x00b6e8`) proved it explicitly returns `0` for DG channels `0x0B..0x11`. Downlink `BTA1` acks MUST allocate a `BT_HDR` + 12-byte payload via `GKI_getbuf(20)` and transmit via **`UIPC_SendBuf(ch_id, p_buf)`** (`0x00b664` -> `uipc_cl_dg_send_buf` `0x0107e8`), re-arming with `UIPC_Ioctl(ch_id, 7 /* UIPC_REQ_TX_READY */, NULL)` and freeing via `GKI_freebuf(p_buf)` on failure.
2. **RX Re-Arm & Buffer Ownership:** `UIPC_Open` (`0x00b4b0`) delivers incoming `BT_HDR *` event notifications (`4 = RX_DATA_READY`, `5 = TX_DATA_READY`, `3 = CLOSE`) that the callback MUST free via `GKI_freebuf(p_msg)`. After `UIPC_Read` (`0x00b7e8`) drains to `0` bytes, `UIPC_Ioctl(ch_id, 8 /* UIPC_REQ_RX_READY */, NULL)` MUST be called to re-arm RX notifications (matching Sony's `SppUipc::recv_callback`).
3. **Co-Existence with Sony's Own Bluetooth Stack (`0x73`):** `BSA_MgtOpen` (`0x010c64`) returns `0x73` (`BSA_ERR_ALREADY_CONNECTED`) when Sony's own Creators' App / RMT-P1BT connection already holds the process MGT handle. `bt_mic_c2_v1` treats `0x73` as reusable (`mgt_owned = 0`) and NEVER calls `BSA_MgtClose` on teardown unless it opened a fresh session (`mgt_owned = 1`), preserving Sony's native Bluetooth services.

---

## 3. Ver. `2.01` `av-cam.bin` Bridge (`avcam_bt_audio_c2_v1`, L19/L20)

- **Target Binary:** Ver. `2.01` `av-cam.bin` (`13,797,088 B`, SHA-256 `90343f5f2edc0393ad8809d907cfe648dfd3a82ce0ef39cf06167929d8955096`, phys `0x401000000`, KVA `0xffffffc001000000`).
- **Proven Unused RWX Cave (Page `0x000000`):** `0x000200..0x0009DF` (`2,016 B` pure `0x00`; exhaustive scan proved `0` `B/BL/ADR/LDR_LIT`, `0` KVA pointers, `0` direct page-0 `ADRP` references `>= 0x1b0`, `0` overlap across all `165` audited peer `av-cam.bin` headers):
  - `0x000200..0x0007C3` (`1,476 B`, `368` AArch64 instructions, `0` ADRP, `0` LSE, `0` FP/SIMD regs): `avcam_bt_open_hook` (`0x000200`), `avcam_bt_send_hook` (`0x000280`), `avcam_bt_on_open_c`, `avcam_bt_on_send_c`.
  - `0x000900..0x00097F` (`128 B` = two 64-byte cachelines, phys `0x401000900`): lock-free `struct btab_mailbox` (`BTAB` v1) — Cacheline 0 (`+0x00..+0x3F`) written strictly by `av-cam.bin`, Cacheline 1 (`+0x40..+0x7F`) written strictly by AP Linux (`bt_mic_c2_v1`).
- **Two Aligned 4-Byte Hook Sites:**
  - `0x083054` (`CdLpcmPinSender::OpenLpcmMemUnit`): stock `695200b9` (`str w9, [x19, #0x50]`) -> `bl #0x200`. Executes displaced store, exports `{magic='BTAB', version=1, lpcm_phys=[x19+0x58], lpcm_size=[x19+0x60], open_count++}`, preserves all GPRs + NZCV.
  - `0x082e70` (`CdLpcmPinSender::SendLpcmPin`): stock `c91200f9` (`str x9, [x22, #0x20]`) -> `bl #0x280`. Executes displaced store, preserves all GPRs (critically including `w8 == 1`, which remains live until `0x082ebc: strb w8, [x22, #0x6c]`!) + NZCV.
- **Zero-Glitch Fail-Safe Audio Injection:**
  - Translates both `slot_addr` and `bt_ring_phys` dynamically through Ver. `2.01` `av-cam.bin`'s own linear PA->KVA region table at `+0x3321d8` (zero hardcoded KVA deltas; out-of-range or unaligned pointers are safely rejected).
  - Active injection requires ALL of: `bt_enable == 1`, `chunk_bytes == 0x1800` (48 kHz 2ch 16-bit LPCM; 4ch/24-bit `0x6000` mode cleanly passes through untouched!), `bt_ring_bytes == 0xC000`, `cntvct_el0 - bt_heartbeat_cnt <= bt_max_age_ticks` (250 ms), and `bt_wp - bt_rp >= 0x1800`.
  - Applies pure-integer Q8 gain (`256 = 0 dB`, `512 = +6 dB`, `1024 = +12 dB`) with exact s16 saturation, 256-frame (`5.33 ms`) linear engage/disengage crossfades, and `dc cvac; dsb sy` cache cleaning on the written slot.
  - Whenever Off, disconnected, stale (>250 ms), underrun, or 4ch/24-bit: **zero bytes modified after disengage -> 100% bit-exact stock internal/3.5mm/MI-shoe mic pass-through.**
- **Safe VIPT Multi-Page Hot-Patch Ordering (`avcam_bt_audio_loader.c`):**
  - Maps all 3 pages (`0x000000`, `0x082000`, `0x083000`) at user VAs aligned mod 2 MB to `MP_AV_KVA + page` so `dc cvau; dsb ish; ic ivau; dsb ish; isb` hits exact VIPT kernel indices.
  - L19 writes cave + mailbox -> syncs page 0 -> writes hooks -> syncs hook pages.
  - L20 disarms `bt_enable = 0` -> restores stock 4-byte instructions -> syncs hook pages -> drains `10 ms` (`SYS_nanosleep`) -> zeroes cave & mailbox -> syncs page 0.

---

## 4. Exclusive Donor Leaf & `bt_mic_c2_v1` (L36/37/38, Cinema Lab Slot `#24`)

### 4.1 100%-Exclusive Donor Leaf Proof (`didx < 0x200`)

| Property | Verified Ver. `2.01` Value | Safety Guarantee |
|---|---|---|
| Donor Leaf VA / `didx` | `0x05AF5978` / `didx = 0x0011` (`< 0x200`) | Strictly disjoint from all existing modules & peer `didx >= 0x200` range |
| Group / ENTER-Commit | `grp = 17` -> `ENTER-commit[17] == 0x0011` | Native popup commit table works with `0` RB-tree rebinds |
| Unique SID | `sid = 0x0508` (`all_sid_users == 1`, `live_sid_peers == []`) | 100% unique SID across entire Ver. `2.01` firmware |
| Stock Visibility (`en9`) | `u3e (en9) == 0`, `en28 == 01 00` (Stills-only stock -> `01 01`) | Disabled in stock firmware; enabled cleanly for Stills & Movie |
| Parent Container | `0x05ACD2C8`, `vis9 (+0x4C) == 0` | **100% dead parent container** — zero ghost item in stock Sony tabs |
| Exclusive Native Rows | `5` rows (`aliases 49..53`, `vals 0..4`) @ `0x05AC3310` | `0` live-leaf `rows_ptr` sharing; stock row icons (`+0x0C`/`+0x48` on rows `0..3`, non-relocated) cleanly cleared to `0xFF` & restored on L38 |
| Pointer Slots | `15` `R_AARCH64_RELATIVE` slots (`5` leaf + `10` rows) | All in `PT_GNU_RELRO`, restored verbatim on L38 Put-Back |
| AP RX Cave / CP Footprint | **`0 B` AP RX cave / `0 B` CP footprint** | 100% Wake-Heal compatible; zero `seg0` writes |
| Cross-Module Collisions | **`0` overlaps across `252` peer `appFw.so` headers** | Includes Wave 27 `mlut_ram_c2_v1`, `motion_lab_c2_v1` & all Waves 1–26 headers |

### 4.2 Native Menu Rows (`BT Wireless Mic`)

| Row | Alias | Val | Label | Behavior |
|---:|---:|---:|---|---|
| 0 | `49` | `0` | `Off (Stock Mic)` | Disarms `bt_enable = 0`, stops worker, closes UIPC/DG, frees 48 KB DMM ring & scratch -> 100% stock mic |
| 1 | `50` | `1` | `BT Mic On (Auto-Heal)` | Starts BSA SPP server (`"A7C2 BT Mic"`, UUID `0x1101`, `sec_mask = 0x12`), bridges 48 kHz LPCM at `0 dB` (`gain_q8 = 256`), auto-heals stale bonds via `BSA_SecRemoveDevice` |
| 2 | `51` | `2` | `BT Mic +6dB Boost` | Live `+6 dB` (`gain_q8 = 512`) integer boost with exact s16 saturation |
| 3 | `52` | `3` | `BT Mic +12dB Boost` | Live `+12 dB` (`gain_q8 = 1024`) integer boost with exact s16 saturation |
| 4 | `53` | `4` | `Force Unpair & Heal` | Immediately invokes `BSA_SecRemoveDevice(peer_bd_addr)` + recycles SPP listener while staying active in Auto-Heal `0 dB` mode |

### 4.3 Peer Integration Contracts

- **UXMB v1 Toast Bus (`ux_toast_bus.h`):** Uses dedicated source ID `UX_SRC_BTMIC = 23u` to emit priority toasts on mode changes, connect (`BT MIC * CONNECTED`), disconnect (`BT MIC * FALLBACK STOCK`), and stale-bond self-heal (`BT MIC * BOND HEALED`).
- **Cinema HUD Telemetry (`BTMC` v1):** Advertised in the 64-byte PIC block header at `+0x38 = 'BTMC' (0x434D5442)` and `+0x3C = 0x0200u`. Lock-free 64-byte `struct btmc_hud_telemetry` at `H.data + 0x0200` exposes live `state`, `mode`, `gain_db`, `peak_q15`, `peak_dbfs_q8`, `peak_dbfs_abs`, `buffer_fill_ms`, `flags` (`connected|clipping|muted|adpcm|avcam_live|healed`), `underrun_count`, `heals_total`, `slots_injected`, `seq`, and `peer_bd_addr[6]`.

---

## 5. Exact Artifact Inventory & SHA-256 Hashes (`wave27_bt_mic/out/`)

| Artifact Path (relative to `wave27_bt_mic/out/`) | Bytes | Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `helper_c2/libJit_c2_level19_avcam_bt_audio_c2_v1.so` | `24,704` | `40,816 B` | `d8d9145b2610a23e8902948ffedaeaf18f2aa78d078abd2bcb4ac0c7f649a6d4` |
| `helper_c2/libJit_c2_level20_avcam_bt_audio_c2_v1.so` | `24,864` | `40,656 B` | `e5f14b8159d41266af00ef948d2d280a2cd0b0482e40e217e4623d3d9804b1bf` |
| `helper_c2/libJit_c2_level36_bt_mic_c2_v1.so` | `26,152` | `39,368 B` | `93e93e97d5a60100d83b8f5ed582773cad9066638507769ac1b819bafe9ff61d` |
| `helper_c2/libJit_c2_level37_bt_mic_c2_v1.so` | `27,728` | `37,792 B` | `c3f53b46c3ecb0c9149aa07a6157e85e06bbc2753b1df3693b21f5ca7ca11235` |
| `helper_c2/libJit_c2_level38_bt_mic_c2_v1.so` | `27,584` | `37,936 B` | `b379846fd39dede51918a5c318ae5dfcb632827c9b064618254cfce320f54523` |
| `helper/expected_mp_avcam_bt_audio_c2_v1.h` | `25,219` | — | `5b5966247fe8735edca82962c78fdc64f1685bce491c0d002f81cfa756cf559e` |
| `helper_pp/expected_pb_bt_mic_c2_v1.h` | `112,328` | — | `06d3f19a93c3f7ea23da10b57373797ed8d23e041b60435a09e169ff4ec5f25e` |
| `designs/avcam_bt_audio_c2_v1.json` | `1,543` | — | `5bc37c226cb69dbd80a88a3ca632f2067fc91a63312b580b94f4277ead23a447` |
| `designs/bt_mic_c2_v1.json` | `1,843` | — | `69c856db6530782c58809f5560eba1ed821df74f345616bb409a81593d24ea1f` |
| `qemu_layer1_report.json` | `4,346` | — | `4fe9f9f095be02d2ddb40f93128c04cba3a3c6a230e12de31f773b0e0909dcf8` |

**ELF & Safety Audit Summary (All 5 `.so` + Cave + PIC Block):**
- `DT_SONAME = libJit.so`, `0` `DT_NEEDED`, `0` undefined dynsyms, `<= 27,728 B` (`> 37 KB` below `65,520 B` USB cap)
- `0` ARMv8.1 LSE instructions, `0` FP/SIMD instructions or register operands (`\b[vqdshb]\d{1,2}\b`), `0` `ADRP` in PIC cave/block, `0` `pwrite64` syscalls in L36
- `0` NAND/NVRAM write addresses, `0` paid-license tokens, `0` clean-room leaks across entire `wave27_bt_mic/` tree (`32/32` files)

---

## 6. Live-Silicon Bring-Up & Verification Procedure

> **Prerequisite:** Sony ILCE-7CM2 on Firmware Ver. `2.01`, Bluetooth enabled in Sony Network menu (`Bluetooth Function = On`), and the Android companion APK (`apps/android-bt-mic/`) installed on an Android phone paired with the camera.

1. **Apply Opt-In BT Mic Stack (Volatile RAM-Only):**
   - Apply `avcam_bt_audio_c2_v1` (Level `19`) followed by `bt_mic_c2_v1` (Level `37`) (alongside Cinema Lab Slot `#24` or standalone).
   - Run read-only Level `36` check (`libJit_c2_level36_bt_mic_c2_v1.so`) and confirm `== level 36 verdict: APPLIED`.
2. **Pass-Through Sanity Check (BT Mic = Off):**
   - Record a 5-second test clip with `BT Wireless Mic = Off (Stock Mic)`.
   - Verify stock internal / 3.5 mm / MI-shoe audio records cleanly with zero dropouts or artifacts, and confirm Level `36` telemetry reports `mode=0` and `avcam_bt_audio` mailbox `bt_enable=0`.
3. **Wireless SPP Connect & Live 48 kHz LPCM Recording:**
   - Select `BT Mic On (Auto-Heal)` in Cinema Lab -> `BT Wireless Mic`.
   - Open `apps/android-bt-mic/` on the paired Android phone and tap **Connect & Stream** (48 kHz IMA-ADPCM 4:1 or PCM16).
   - Confirm `UXMB` toast `BT MIC * CONNECTED`, live peak dBFS in Level `36` telemetry (`avcam=1 bsa=1 conn=1 pushed>0 inj>0`), and record a 10-second 4K movie clip speaking into the phone mic.
   - Switch live to `BT Mic +6dB Boost` / `+12dB Boost` and verify clean gain increase without overflow wraparound.
4. **Zero-Glitch Fallback & Stale-Bond Self-Heal Verification:**
   - Walk out of Bluetooth range or tap **Disconnect** mid-recording -> verify click-free 5.33 ms crossfade back to the internal camera mic (zero recording abort, zero silence lockup).
   - Simulate a stale bond (forget camera on phone while camera retains old link key) and attempt reconnect OR select `Force Unpair & Heal` -> verify automatic `BSA_SecRemoveDevice` heal (`heals>=1`, toast `BT MIC * BOND HEALED`) and clean re-pairing without a cold boot or factory reset.
5. **Clean Volatile Teardown (Put-Back):**
   - Switch menu to `Off (Stock Mic)` (or run Level `38` directly — the L38 loader automatically disarms `bt_enable`, drains the worker, closes BSA/UIPC, and frees the 48 KB DMM ring).
   - Run Level `38` (`bt_mic_c2_v1`) followed by Level `20` (`avcam_bt_audio_c2_v1`) -> confirm both print `DONE: every site holds the target bytes (put back)` and a cold power cycle leaves `0` persistent firmware changes.
