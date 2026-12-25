# Wave 35 Feature A — Wireless Bluetooth `A2DP` Headphone Monitoring (`bt_a2dp_mon_c2_v1`, `--bt-a2dp`)

> **Status:** Built, binary-verified against Sony ILCE-7CM2 (`a7C II`) Ver. `2.01` `libbsa.so`, `bsa_server`, and `appFw.so`, and verified across Host x86_64 (`66/66`), WSL2 QEMU AArch64 (`66/66`), ELF64 reloc / Capstone PIC / Section `1B` audits (`0` errors), `c2_level_run --selftest` (`36/36` on Levels `36`/`37`/`38`), Layer-1 QEMU Coexistence (`0/962` live-leaf leaks, clean L38 Put-Back), and global `audit_all_collisions.py`. Opt-in via `--bt-a2dp` (default OFF).
>
> **Safety Envelope:** 100% volatile RAM-only (`0` NAND writes, `0` NVRAM writes, `0` paid Sony commercial licenses, `0 B` `appFw.so` RX cave, `0 B` CP footprint, `0` `R_AARCH64_ABS64` / `R_AARCH64_RELATIVE` / Section `1B` internal ASCII pointers, `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP-arith, lock-free `bta2dp_get()`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, all `.so <= 65,520 B`).

---

## 1. Executive Summary

Sony ILCE-7CM2 (a7C II) Ver. `2.01` ships a full Broadcom BSA Bluetooth stack (`bsa_server` + `libbsa.so`) that compiles **A2DP Source (`BSA_Av*`)**, **`SBC_Encoder` (`0x42681c`)**, **`bsa_media_task` (`0x4e66c8`)**, and **`UIPC_CH_ID_AV_0 = 5`** live in production firmware (first discovered in `docs/WAVE33_BT_HEADSET_HFP_A2DP.md`). Sony never wired a menu option to expose wireless headphone monitoring.

`bt_a2dp_mon_c2_v1` activates that native A2DP Source + SBC pipeline cleanly from volatile RAM via an exclusive 6-row menu leaf (`BT A2DP Monitor`), streaming:

- **Live 48 kHz 16-bit stereo PCM** tapped read-only from the volatile `av-cam.bin` `BTAB` v1 bridge (`0x40146BF00 -> lpcm_phys`, `1536` frames = `6144 B` = `32.000 ms` slots) whenever `avcam_bt_audio_c2_v1` is active (falling back gracefully to silent stereo frames when no active LPCM producer is running), OR
- **Pure-integer 1 kHz `-18.0 dBFS` stereo monitor calibration tone** (`48` exact samples/cycle at `48,000 Hz`, `0.000 Hz` error, `0.0` DC offset, `16`-sample click-free linear fade-in/fade-out, `64` slots = `2.048 s`) on Row 5 (`Test 1kHz Tone -> BT`) for instant wireless headphone verification.

---

## 2. Ver. `2.01` Binary Verification (`libbsa.so` & `bsa_server`)

### 2.1 Reference Firmware Binaries

| Binary (Ver. `2.01` `nflasha15`) | SHA-256 |
|---|---|
| `lib/libbsa.so` | `4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187` |
| `bin/bsa_server` | `4e2c75171967ceaf99ddc5f63dde64a905035802c39da16d8b4f2cb560a230ea` |
| `lib/appFw.so` | `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b` |
| `lib/libObj.so` | `c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc` |

### 2.2 All 29 Verified `libbsa.so` Dynamic Exports

Every symbol resolved at runtime via `dlopen("libbsa.so", RTLD_NOW | RTLD_NOLOAD)` (falling back to `RTLD_NOW | RTLD_LOCAL` if not yet mapped) and `dlsym` is mechanically verified at build time by `tools/builders/build_bt_a2dp_mon_v1.py` against Ver. `2.01` `libbsa.so`:

| Export | RVA | Export | RVA | Export | RVA |
|---|---:|---|---:|---|---:|
| `BSA_MgtOpenInit` | `0x10bd4` | `BSA_AvDeregister` | `0x16cd4` | `BSA_DiscStartInit` | `0x11fbc` |
| `BSA_MgtOpen` | `0x10c64` | `BSA_AvOpenInit` | `0x16d54` | `BSA_DiscStart` | `0x1204c` |
| `BSA_MgtCloseInit` | `0x10f0c` | `BSA_AvOpen` | `0x16dd0` | `BSA_DiscAbortInit` | `0x12128` |
| `BSA_MgtClose` | `0x10f84` | `BSA_AvCloseInit` | `0x16e50` | `BSA_DiscAbort` | `0x121a0` |
| `BSA_AvEnableInit` | `0x16824` | `BSA_AvClose` | `0x16ec8` | `BSA_SecBondInit` | `0x12888` |
| `BSA_AvEnable` | `0x168a4` | `BSA_AvStartInit` | `0x16f48` | `BSA_SecBond` | `0x12904` |
| `BSA_AvDisableInit` | `0x169c4` | `BSA_AvStart` | `0x16fd8` | `UIPC_Open` | `0x0b4b0` |
| `BSA_AvDisable` | `0x16a3c` | `BSA_AvStopInit` | `0x1709c` | `UIPC_Close` | `0x0b5a0` |
| `BSA_AvRegisterInit` | `0x16ac8` | `BSA_AvStop` | `0x1711c` | `UIPC_Send` | `0x0b6e8` |
| `BSA_AvRegister` | `0x16b68` | `BSA_AvDeregisterInit` | `0x16c5c` | — | — |

### 2.3 Disassembly-Proven Struct Layouts & Critical Ver. `2.01` ABI Correction

Every structure in `tools/src/bt_a2dp_mon_core.h` is enforced with C11 `_Static_assert` on `sizeof(...)` and `offsetof(...)`, derived directly from Capstone AArch64 disassembly of Ver. `2.01` `libbsa.so` and `bsa_server`:

| Struct | Wire / Struct Size | IPC ID | Disassembly Proof & Key Field Offsets |
|---|---:|---:|---|
| `tBSA_MGT_OPEN` | `112 B` | — | `BSA_MgtOpenInit @ 0x10bd4`: `+0x00 char uipc_path[100]` (`"/tmp_bt/"`), `+0x68 callback`. `BSA_MgtOpen` returns `0` or `0x73` (`ALREADY_CONNECTED` when `appFw.so` already opened MGT — handled cleanly without closing Sony's shared MGT session). |
| `tBSA_AV_ENABLE` | `40 B` | `0x258` | `BSA_AvEnableInit @ 0x16824` / `BSA_AvEnable @ 0x168a4`: `+0x00 sec_mask`, `+0x02 u16 features`, `+0x04 aptx_caps[11]`, `+0x0f sec_caps[11]`, `+0x20 p_cback` (NULL rejected by `cbz`). |
| `tBSA_AV_REGISTER` | `132 B` | `0x25a` | `BSA_AvRegisterInit @ 0x16ac8`: `+0x00 channel=0x40` (`BSA_AV_CHNL_AUDIO`), `+0x02 handle` (OUT), `+0x03 uipc_channel` (OUT = `5`, `UIPC_CH_ID_AV_0`), `+0x04 service_name[128]`. |
| `tBSA_AV_OPEN` | `9 B` | `0x25c` | `BSA_AvOpenInit @ 0x16d54` / `BSA_AvOpen @ 0x16dd0`: `+0x00 bd_addr[6]`, `+0x06 handle`, `+0x07 use_rc`, `+0x08 sec_mask`. |
| `tBSA_AV_START` | `28 B` | `0x25e` | `BSA_AvStartInit @ 0x16f48` / `BSA_AvStart @ 0x16fd8`: `+0x00 format=5` (`BSA_AV_MEDIA_FEEDING_PCM`), `+0x04 u16 sampling_freq=48000`, `+0x06 u16 num_channel=2`, `+0x08 u8 bit_per_sample=16`, `+0x10 u8 feeding_mode` (`0=sync`, `1=async`), `+0x14 u32 latency` (explicitly range-checked in `BSA_AvStart` via `sub w0, w2, #4; cmp w0, #0x4c; b.ls` -> **`4 <= latency <= 80 ms`**; Row 3 uses `20 ms`), `+0x1a cp_scms_flag=2`, `+0x1b uipc_channel=5`. |
| **`tBSA_AV_STOP`** | **`2 B`** | **`0x25f`** | **Critical Ver. `2.01` Fix vs Wave 33 draft:** `BSA_AvStopInit @ 0x17108` executes `strh wzr, [x20]; mov w0, #5; strb w0, [x20, #1]` and `bsa_server` `bsa_sv_av_stop_hdlr @ 0x4dbd38/0x4dbdbc` reads `ldrb w1, [x20, #1]; cmp w1, #5` (`uipc_channel`) and `ldrb w1, [x20]` (`pause`). Therefore **`+0x00 = pause` and `+0x01 = uipc_channel (5)`**, NOT reversed! |
| `tBSA_DISC_START` | `40 B` | `0x0c8` | `BSA_DiscStartInit @ 0x11fbc`: `+0x00 duration=8`, `+0x08 p_cback` (MUST be non-NULL), `+0x10 services`, `+0x20 device_type=1` (BR/EDR). |
| `tBSA_SEC_BOND` | `6 B` | `0x12d` | `BSA_SecBond @ 0x12904`: `+0x00 bd_addr[6]`. |
| `tBSA_AV_OPEN_MSG` | `14 B` | `0x4266` | Event `0`: `+0x00 u16 status`, `+0x02 channel`, `+0x03 handle`, `+0x04 bd_addr[6]`. |
| `tBSA_AV_CLOSE_MSG` | `4 B` | `0x4267` | Event `1`: `+0x00 u16 status`, `+0x02 channel`, `+0x03 handle`. |
| `tBSA_AV_START_MSG` | `24 B` | `0x426b` | Event `2`: `+0x00 u16 status`, `+0x02 channel`, `+0x03 uipc_channel`, `+0x14 media_receiving_started`. |
| `tBSA_AV_STOP_MSG` | `6 B` | `0x426c` | Event `3` (`bsa_server @ 0x4db2a0..0x4db2d8`): `+0x00 u16 status`, `+0x02 channel`, `+0x03 pause`, `+0x04 uipc_channel`. |
| `tBSA_DISC_NEW_MSG` | `524 B` (`0x20c`) | `0x40cb` | `bsa_sv_bta_disc_evt_hdlr @ 0x4c16e0..0x4c196c`: `+0x000 bd_addr[6]`, `+0x006 class_of_device[3]`, `+0x009 name[249]`, `+0x104 s32 rssi`, `+0x108 u32 services`, `+0x116 eir_data[240]`. |

### 2.4 Audio Sink Discovery Filter

During `Scan & Pair Earbuds`, `bta2dp_cod_is_audio_sink()` selects the strongest-RSSI BR/EDR Audio Sink (`services & 0x00000010` or Bluetooth Class of Device Major `0x04` Audio/Video with Rendering `0x040000` / Audio `0x200000` service bits or headphone/headset/speaker minor classes `{1, 2, 5, 6, 7, 10}`), explicitly rejecting phones (Major `0x02`), computers (Major `0x01`), peripherals (Major `0x05`), cameras (Major `0x06`), and video-only devices (Minor `4`, `>= 11`).

---

## 3. Menu Architecture, Donor Leaf & Runtime Lifecycle

### 3.1 Exclusive Ver. `2.01` Donor Leaf Proof

- **Donor Leaf:** `didx = 0x00FC`, `LEAF_VA = 0x05A19850` (`grp = 233`, `sid = 0x05BA`, `en9 = 0 -> 1`, `nrows = 8 -> 6`, directly mounted in **Tab 2 Group 03 slot 9/19**, 100% exclusive row array `rptr_users = [('0xfc', 0)]`).
- **Exclusive Native Rows:** `0x059C01C0..0x059C060F` (6 exclusive rows, aliases `810..815`, stock icons cleared `-> 0xFFFFFFFF`, `idx60` aligned `0..5`).
- **Leak & Collision Check:** `0` collisions across all `102` existing `appFw.so` headers (`KIT` + `TEST` + `.build_work/` + Wave 36/37 peer claims); `0/962` live-leaf row leaks verified in Layer-1 QEMU Menu Walker; `6/6` live AArch64 row transitions & `6/6` runtime labels verified in Layer-1 QEMU.

| Row | Alias | Menu Label | Runtime Behavior | UXMB Toast (`UX_SRC_BTA2DP = 35`) |
|---:|---:|---|---|---|
| 0 | `810` | `Off` | Signals worker shutdown (`BSA_AvStop` -> `UIPC_Close(5)` -> `BSA_AvClose` -> `BSA_AvDeregister` -> `BSA_AvDisable`), frees 12 KB scratch `mmap`, resets telemetry | `A2DP · OFF` |
| 1 | `811` | `Scan & Pair Earbuds` | Runs 8-window BR/EDR inquiry (`BSA_DiscStart`), picks strongest-RSSI A2DP sink, calls `BSA_SecBond` + `BSA_AvOpen` | `A2DP · SCANNING EARBUDS` -> `A2DP · CONNECTED` (or `A2DP · NO EARBUDS FOUND`) |
| 2 | `812` | `Monitor Live (48kHz)` | Starts synchronous `48 kHz` 16-bit stereo PCM (`feeding_mode=0`) over `UIPC_CH_ID_AV_0 = 5`, tapping `BTAB` v1 live ring (`0x40146BF00`) | `A2DP · MONITOR 48KHZ` |
| 3 | `813` | `Monitor + Low-Lat` | Starts asynchronous low-latency `48 kHz` stereo PCM (`feeding_mode=1`, `latency=20 ms` within Ver. `2.01` `4..80 ms` range) | `A2DP · LOW-LAT 20MS` |
| 4 | `814` | `Reconnect Last BT` | Immediately re-opens cached in-RAM earbud `BD_ADDR` without re-scanning (fails safely with warning if none cached yet) | `A2DP · CONNECTED` (or `A2DP · NO CACHED BT`) |
| 5 | `815` | `Test 1kHz Tone -> BT` | Streams `64 × 32 ms` (`2.048 s`) pure-integer 1 kHz `-18.0 dBFS` stereo sine wave (`peak = 4125`) directly through `bsa_server` `SBC_Encoder` | `A2DP · TONE SENT` |

### 3.2 Real-Silicon Safety & Teardown Guarantees

- **Zero Stack Bloat:** The 6 KB PCM slot + 4 KB discovery/API scratch buffer is allocated via a private `12 KB` anonymous `mmap` inside the `SCHED_OTHER` detached worker (`PTHREAD_CREATE_DETACHED`, `256 KB` stack) and unmapped via `munmap` on exit.
- **Lock-Free Menu & HUD Path:** `bta2dp_get()` executes zero syscalls, zero locks, and zero `bl`/`blr` calls (verified by Capstone). Lock-free 64-byte `struct bta2dp_hud_telemetry` (`'A2DP'` v1) is published at `H.data + 0x0200`.
- **Sony Menu ABI & `libObj.so` Relabeling:** Matches Ver. `2.01` `raw_video_block.c` (`bta2dp_avail() -> 0u`, `bta2dp_get() -> 0..5`, `bta2dp_set(0..5) -> 1u`, `bta2dp_commit(alias) -> 1u`, `bta2dp_cond() -> 1u`), relabeling the 7 string slots once via `libObj.so` `LIBOBJ_IMPL (0x2EC9B8)` + `mktext` + `/proc/self/mem` `pwrite64` (avoiding direct RELRO writes).
- **L38 Put-Back Teardown:** `H.e_putback` (`+0x34`, offset `0x1280`) is called automatically by `reclaim_pb_loader.c` during Level 38 unload, setting `d->shutdown = 1`, waiting cleanly up to `~1.0 s` for the worker to stop A2DP / close UIPC / unmap scratch, and leaving `appFw.so` byte-for-byte restored.

---

## 4. Build Artifacts & Verification Evidence

### 4.1 Staged Artifacts (`.build_work/build_bt_a2dp_mon_v1/`)

| Artifact | Size | Budget Headroom | SHA-256 |
|---|---:|---:|---|
| `helper_c2/libJit_c2_level36_bt_a2dp_mon_c2_v1.so` | `19,952 B` | `45,568 B` free (`<= 65,520 B`) | `fddd3da3c0bc979258e5b809ae220775754dd201b6cd842b0a926c46c2a7ba5e` |
| `helper_c2/libJit_c2_level37_bt_a2dp_mon_c2_v1.so` | `21,544 B` | `43,976 B` free (`<= 65,520 B`) | `dffb504b46113b7d900336846827a12dd828f48d959f4bd58079c63415256b09` |
| `helper_c2/libJit_c2_level38_bt_a2dp_mon_c2_v1.so` | `21,296 B` | `44,224 B` free (`<= 65,520 B`) | `2df6133b24f0933a75e6a422cd67b974b582607fbb2efc2011d4b923cb9aad5e` |
| `helper_pp/expected_pb_bt_a2dp_mon_c2_v1.h` | `pb_block = 9,808 B` | `code = 0x40..0x2150` | Generated cleanly (`0` Section `1B` internal ASCII ptrs) |

### 4.2 Automated Verification Gates (ALL PASS)

- **`[LIBBSA ABI]`:** `29/29` Ver. `2.01` `libbsa.so` dynamic exports verified.
- **`[AP COLLISION]`:** `0` collisions across all `102` existing `appFw.so` headers (`KIT` + `TEST` + `.build_work/`).
- **`[ELF64 RELOC]`:** `0` `R_AARCH64_ABS64` / `R_AARCH64_RELATIVE`, `0` `.data.rel.ro*` across `133` relocations in `blk.o`.
- **`[CAPSTONE PIC]`:** `9,808 B` block (`9,796 B` code), `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP-arith, `0` NVRAM, `0` Section `1B` internal ASCII ptrs, lock-free `bta2dp_get()`.
- **`[ELF SO CHECK]`:** `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` `pwrite64` in Level 36 read-only verifier.
- **`[HOST C TEST]`:** `zig cc -O2 -Wall -Wextra -Werror -std=gnu11 tools/tests/test_bt_a2dp_mon_v1.c` -> **`66 passed, 0 failed`** (ABI offsets, CoD filter, exact 1 kHz `-18 dBFS` tone & fade-in/out, peak dBFS meter, full mocked `libbsa.so` Scan/Pair/Live/Low-Lat/Reconnect/Tone/Error/L38 Put-Back state machine).
- **`[QEMU AArch64 TEST]`:** `aarch64-linux-musl -mcpu=cortex_a53 -static` under `qemu-aarch64-static -cpu cortex-a53` -> **`66 passed, 0 failed`**.
- **`[SELFTEST]`:** `c2_level_run --selftest` -> Levels `36`, `37`, `38`: **`36/36 PASS`** each.
- **`[LAYER-1 QEMU]`:** Real Ver. `2.01` `appFw.so` coexistence smoke with `bt_mic_c2_v1`, `pro_audio_lab_c2_v1`, and `raw_stack_c2_v1` -> **`PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/962, didx=0x00fc transitions=6/6, labels=6/6, clean L38 putback)`**.
- **`[GLOBAL COLLISION AUDIT]`:** `audit_all_collisions.py` (61 profiles incl. combined `menus-only-lab-58k-50p-bt-a2dp` + `menus-only-lab-58k-50p-af-spot-bt-a2dp`): **`0` collisions, `0` live-leaf leaks, `0` `.rela.dyn` overlaps, `0` Section `1B` ABS64 pointers**.

---

## 5. Owned Source Files

- `tools/src/bt_a2dp_mon_core.h`
- `tools/src/bt_a2dp_mon_block.c`
- `tools/builders/build_bt_a2dp_mon_v1.py`
- `tools/tests/test_bt_a2dp_mon_v1.c`
- `docs/WAVE35_BT_A2DP_HEADPHONE_MONITOR.md`
