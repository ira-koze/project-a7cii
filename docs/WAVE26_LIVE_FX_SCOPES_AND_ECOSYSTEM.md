# Wave 26 — Live NEON Film FX, 3-IPC Scopes v4.1, Fast Bulk Film Rolls, Full Companion Parity, One-Click Packaging & Android BT Wireless Mic (`ILCE-7CM2`, Ver. `2.01`)

Wave 26 expands **Cinema Lab** to **24 live modules** (`50` default Flagship steps with Proven `911 ms` Suspend-to-RAM Wake-Heal, `51` with opt-in `--tune-grain`, `52` with opt-in `--af-spot --no-wake-heal`, `20` read-only Level 36 telemetry checks), brings all six companion apps to `v26.0` parity with automated cross-platform standalone Studio Hub packaging, and ships the Android Bluetooth Wireless Mic companion + verified freestanding ARM64 `BTM1` audio core — while maintaining **`0 B`** new AP/CP RX cave footprint on all Wave 26 modules, **`0`** NVRAM/NAND writes, **`0`** paid Sony commercial license touches (`0` `LICENSE_TYPE_*`), and **100% untouched** silicon-proven `cp_wake_heal[_pal]_c2_v1` & `scope120p*` binaries.

---

## 1. Track A — Zero-Lag 60fps Scopes v4.1 (`3-IPC` Persistent DMM + `scope_dmm_yield`) & `>3×` Faster Film Rolls (`[P2-04]`)

### 1.1 `scope_dmm_yield.h` — Unified Lock-Free DMM Unit `0x192` Handshake (`DMYL @ dp + 0x17F080`)
- **`scope_osd_c2_v1` v4.1** upgrades Tier B capture from ephemeral per-frame DMM alloc/free (`5` CP IPCs/frame) to **persistent `61,440 B` DMM holding** during steady LiveView (**`3` CP IPCs/frame — `11.7×` fewer CP IPCs than v3!**), while keeping Tier A `0.0 ms` 60fps Hardware IPSX False Color / IRE Spectrum / EL Zone / Astro Red intact (`mlut_scope_peer_v3.h`).
- Publishes a 64-byte Dekker-ordered `struct scope_dmm_yield_ctrl` (`MAGIC = 'DMYL'`, v1) at **`dp + 0x17F080`** inside `scope_osd`'s 1.5 MB RW `state_mem` (with a 64 B cacheline guard after `w24_ettr_peer @ 0x17F000`, zero shift to any existing field, pure ARMv8.0 LL/SC atomics, `0` LSE).
- **Wired across all 5 DMM Unit `0x192` peers:** `scope_osd_c2_v1`, `film_rolls_c2_v1`, `dsqmenu_c2_v2`, `cinema_textures_c2_v1`, and `film_fx_live_c2_v1`. Any peer needing Unit `0x192` increments `yield_req` (`SEQ_CST`), `scope_osd` frees DMM strictly before clearing `dmm_held = 0` (`<2 ms`), and resumes persistent holding immediately once the peer releases — **zero DMM contention, zero timeouts, zero DMM leaks (`alloc == free`)**.
- **Verification:** `551/551` core + `279/279` Host & WSL2 QEMU AArch64 unit tests + `11/11` non-`HOST_TEST` live AArch64 pthread Dekker tests PASS.

### 1.2 Fast `61,440 B` Bulk Film Rolls (`film_rolls_c2_v1`, `[P2-04]` Part 2)
- Upgrades `film_rolls_c2_v1` from `4,096 B` single-page DMM transfers to **`61,440 B` bulk DMM** across **4 strictly-in-table CP RAM clusters** (`32,768 B` snapshot + `23,616 B` verify scratch, zero touch of inter-table gaps `0x01795BB0..0x017960AF`), with transparent `4,096 B` fallback and full mid-cluster fault-injection rollback.
- **Measured DMA Reduction:**
  - Total `sen_dma_transfer` calls per Film Roll switch: **`62 → 18` (`3.44×` reduction, `-71.0%`)**
  - ISP color-table region DMAs (`14` regions → `4` clusters): **`56 → 12` (`4.67×` reduction, `-78.6%`)**
- **Verification:** `19,567/19,567` Host + WSL2 QEMU AArch64 tests PASS against real Ver. `2.01` `cpapp-b.bin` (100.000% bit-identical 24 MB CP RAM vs 4 KB path), plus `38,291/38,291` (`dsqmenu_c2_v2`) and `128/128` (`cinema_textures_c2_v1`) PASS.

---

## 2. Track B — Real-Time Live Film FX (`film_fx_live_c2_v1`, Cinema Lab Slot `#23`, `0 B` Cave) & 24-Child Hub

### 2.1 `film_fx_live_c2_v1` (Levels 36/37/38, Exclusive Donor `0x0110 / 0x05ADDAD8`, Default ON)
- Wires our verified ARM64 Cortex-A53 NEON kernel (`tools/src/live_halation_neon.{h,c}`, `4.89 ms/frame`) into a live loadable Cinema Lab module paired with Wave 25's baked **Optical Cinema Textures** + opt-in **`--tune-grain`**:
  - **Exclusive Donor Allocation (0 collisions across 160 peer `appFw.so` headers, `0` RB-tree rebinds):** `didx = 0x0110`, `LEAF_VA = 0x05ADDAD8`, `grp = 271`, `sid = 0x05C3`, `7` exclusive native iconless rows `896..902 @ 0x05AAFC20`.
  - **7 Live Presets:** `Off` (default: 0 px overlay, 0 worker threads, 0 scratch mapped), `Halation 250D (Soft)`, `Halation 800T (Red)`, `35mm Grain (250D)`, `35mm Grain (500T)`, `Cinema Full (250D)`, `Cinema Night (800T)`.
  - **Zero-Lag, Zero-Heap, Read-Only DMA Pipeline:** Lazy worker pthread + lazy anonymous `mmap` scratch (`~1.46 MB`, unmapped on `Off` / Put-Back), **100% Read-Only DMA (`dir == 0`)** via ephemeral `61,440 B` bulk DMM (`2` DMAs for 16:9 `320×180`, `3` DMAs for 3:2 OG `320×213`, unified `scope_dmm_yield.h` handshake), completion-synchronized AdamSequencer ring (`0x01211c80`) dedup, 24 fps grain tile cadence, urgent `DRAW_STATE_B = 0` wakeup, steady `STANDBY` + `RECORDING` operation (auto-pausing on REC transitions / Menus / Playback), automatic mutual exclusion vs full-field `scope_osd` modes (`False Color / IRE Spectrum / EL Zone / Astro Red`), and `UXMB` v1 toast (`UX_SRC_FILMFX = 22u`).
  - **24-Child Cinema Lab Hub & Porter-Duff UNDER Compositing (`xpan_stills_c2_v1`):** `cinema_lab` expands cleanly to `24` children with F-11 opt-out compaction (`--no-film-fx-live`), and `xpan_stills_c2_v1` dispatches `film_fx_live`'s `e_hook` (`MAGIC = 'FFXL'`) strictly **underneath** XPAN black bars, Frame Guides, Mattes, Focus Rack HUD, Astro 650 nm HFR, Toasts, Slate, and Sony HUD.
- **Verification:** `163/163` Host + `163/163` WSL2 QEMU AArch64 NEON bit-exact tests PASS (`0` pixel diffs, `15,136 B` PIC, `30` NEON ops, `0 ADRP`, `0 LSE`, `0 FP`, `100%` RO DMA `dir == 0`, `0 NVRAM`), `103/103` `cinema_lab` PASS, `70,649/70,649` `xpan_stills` PASS, and 5-step combined Layer-1 QEMU smoke `all_ok = True` (`1,425` leaves, `0` errors, `cp_diff = 0 B`).

---

## 3. Track C — Companion App Parity (`v26.0`) & Automated Cross-Platform Packaging

- **Full `v26.0` Parity across all 5 Loader/Hub Apps (`34` default-ON toggles + opt-in `--tune-grain` & `--af-spot`, `50`-step Flagship, Proxy-OFF pre-flight warnings):**
  - `apps/studio_hub/` (`APP_VERSION = "26.0"`, `17/17` PASS)
  - `apps/desktop/` (`loader_model.py` + `a7cii_loader_gui.py`, `23/23` PASS)
  - `apps/bridge/` (`BRIDGE_VERSION = "2.6.0"`, `15/15` PASS)
  - `apps/android/` (unrooted USB-C OTG Kotlin loader: `SuitePlan.kt`, `MainActivity.kt`, `SonyUsbAndSuitePlanTest.kt`)
  - `apps/ios-companion/` (`A7CIICompanionApp.swift`)
- **Automated Cross-Platform Standalone Releases (`.github/workflows/release-studio-hub.yml`):**
  - Runs all in-repo test suites before packaging, then builds & smoke-tests standalone PyInstaller executables for **Windows x64 (`.exe`)**, **macOS Apple Silicon (`.app.zip`)**, and **Linux x64** + `SHA256SUMS.txt`, attaching them directly to every `v*` GitHub Release (zero compiled binaries committed to git!).

---

## 4. Track D — Android Bluetooth Wireless Mic Companion & Camera `BTM1` Core

- **Android Kotlin + Jetpack Compose App (`apps/android-bt-mic/`):** Captures 48 kHz 16-bit PCM (`AudioRecord` `UNPROCESSED`/`VOICE_COMMUNICATION` fallback), applies a C1-continuous soft-knee peak limiter, streams framed `BTM1` packets (`IMA-ADPCM 195 kbps` long-range OR `PCM16 768 kbps`) over Bluetooth Classic RFCOMM SPP with a screen-off foreground service, live 24-segment VU meter, and reflection-free stale-bond reconnect policy.
- **Freestanding ARM64 Camera Receiver Core (`tools/src/bt_mic_core.{h,c}` + `tools/tests/test_bt_mic_v1.c`):** Pure-integer `7,620 B` PIC (`0 ADRP`, `0 LSE`, `0 FP`, `0` heap, `0` NVRAM) implementing `BTM1`/`BTA1` parsing, CRC-16, 4:1 IMA-ADPCM decoding, `256 ms` jitter ring buffer with click-free micro-PLC & zero-crossing drift compensation, exact `0x1800`-byte `CdLpcmPinSender` slot output, and Broadcom `BSA_SecRemoveDevice` stale-bond self-heal FSM (`176/176` Host + QEMU AArch64 assertions PASS, bit-exact C↔Kotlin golden vectors).
- **Honest Live-Silicon Status:** Built directly on Ver. `2.01` `libbsa.so` + `av-cam.bin` `CdLpcmPinSender` (`0x082fd8`) binary proofs; live `/tmp_bt/` `bsa_server` handshake and runtime `x19` ring binding are documented for live-camera bring-up in [`docs/WAVE26_BT_MIC_ARCHITECTURE.md`](WAVE26_BT_MIC_ARCHITECTURE.md).

---

## 5. CLI Quick Reference (Wave 26)

```powershell
$env:PYTHONDONTWRITEBYTECODE='1'
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest              # 50-step Flagship + Proven Wake-Heal offline check
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --go                    # Apply 50-step Flagship + Proven Wake-Heal in ONE USB session
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --tune-grain --go       # 51-step Flagship + Opt-In Imola2 --tune-grain (Wake-Heal ON!)
python -B tools\apply_a7cii_suite.py --mode multi --pal --go                             # 50-step PAL Flagship + Proven PAL Wake-Heal
python -B tools\apply_a7cii_suite.py --mode multi --lab-ff60p-2f --af-spot --no-wake-heal --go  # 52-step Flagship + Opt-In Real Spot XS/XL Custom AF
python -B tools\apply_a7cii_suite.py --telemetry all --go                                # Read-only L36 telemetry check (20 menus, 0 RAM writes)
```
