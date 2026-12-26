# Wave 39: USB-C UAC2 Digital Wireless Mic & GoPro Labs-Style Optical QR Config / Sub-Frame Timecode Sync

**Target Hardware:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Deliverables:**
1. `usb_audio_mic_c2_v1` (`--usb-mic`, Levels 36/37/38 `pb_block`) — Digital USB-C UAC2 Wireless Microphone Capture -> `BTAB` (`0x40146BF00`, 48 kHz stereo/mono `s16le`)
2. `qr_labs_c2_v1` (`--qr-labs`, Levels 36/37/38 `pb_block`) + `tools/qr_labs_gen.py` — GoPro Labs-Style Optical QR Config, Sub-Frame Timecode Sync & High-Contrast 640×480 On-Screen Crew QR Renderer

> **Strict Hardware & Safety Guarantees:** `0` NAND writes, `0` NVRAM writes, `0` paid Sony commercial licenses, `0` `ADRP`, `0` ARMv8.1 LSE, `0` FP/SIMD instructions or registers, `0` `R_AARCH64_ABS64` / `R_AARCH64_RELATIVE` / Section 1B internal string pointers, `<= 65,520 B` per `.so` (`DT_SONAME=libJit.so`, `0 DT_NEEDED`), `0 pwrite64` in Level 36, lock-free `*_get()` callbacks, `100%` RO DMA (`dir == 0`) for QR live-view sampling, and deterministic L38 Put-Back teardown at `H+0x34`.

---

## 1. Exclusive Ver. `2.01` Donor Allocations (0 Collisions, 0 Live-Container Leaks)

Both modules use the verified **100% dead-parent donor leaf + 100% orphan sole-owned rows (`0x05F7`) with RB-tree rebind** pattern (`0` Tab `0..7` refs, `0` live-parent containers, `0` shared rows):

| Module | `UX_SRC` | Donor Leaf | `LEAF_VA` | `grp` | `sid` | Sole Parent Container | Orphan Rows (`0x05F7`) | Row Aliases | RB-Tree Rebind |
|---|---:|---|---|---:|---|---|---|---|---|
| `usb_audio_mic_c2_v1` | `49u` | `0x0269` | `0x05AE9680` | `608` | `0x06D8` | `0x0266 @ 0x05AC1E98` (`vis4c=0, vis4e=0`) | `r[0..5]` (`0x05A093B8..0x05A09750`) | `5201..5206` | `1513 -> 608` |
| `qr_labs_c2_v1` | `50u` | `0x026A` | `0x05AE0B18` | `609` | `0x06D9` | `0x0266 @ 0x05AC1E98` (`vis4c=0, vis4e=0`) | `r[6..11]` (`0x05A09808..0x05A09BA0`) | `5207..5212` | `1513 -> 609` |

Both leaves natively carry `en9 = 0` (`0 -> 1` in L37, restored `1 -> 0` in L38), `scr = (0x02E1, 0x04B7)`, `stmv = 0x0101`, and `nrows = 3 -> 6` (`rows_ptr` redirected to shadow rows inside `pb_block` so stock rows remain untouched).

---

## 2. Deliverable 1 — `usb_audio_mic_c2_v1` (`--usb-mic`)

### 2.1 Ver. `2.01` Kernel, ALSA & xHCI Binary Forensics

Direct inspection of unpacked Ver. `2.01` `nflasha15` (mounted at `/usr`) and `vmlinux.bin` confirms:

- **Kernel Vermagic:** `4.9.337-scel+ SMP preempt mod_unload aarch64` (GCC 6.4.0 Sony CE Linux 14.0.1.0).
- **All 11 Required Kernel Modules Ship Stock in `/usr/kmod/`:**

| Load Order | Module | Size (B) | Verified `.modinfo` `depends` |
|---:|---|---:|---|
| 1 | `/usr/kmod/xhci-hcd.ko` | `169,136` | *(none)* |
| 2 | `/usr/kmod/xhci-plat-hcd.ko` | `13,688` | `xhci-hcd` |
| 3 | `/usr/kmod/soundcore.ko` | `13,936` | *(none)* |
| 4 | `/usr/kmod/snd.ko` | `85,216` | `soundcore` |
| 5 | `/usr/kmod/snd-timer.ko` | `35,264` | `snd` |
| 6 | `/usr/kmod/snd-pcm.ko` | `124,512` | `snd,snd-timer` |
| 7 | `/usr/kmod/snd-hwdep.ko` | `14,672` | `snd` |
| 8 | `/usr/kmod/snd-seq-device.ko` | `10,328` | `snd` |
| 9 | `/usr/kmod/snd-rawmidi.ko` | `35,976` | `snd,snd-seq-device` |
| 10 | `/usr/kmod/snd-usbmidi-lib.ko` | `31,240` | `snd-rawmidi,snd` |
| 11 | `/usr/kmod/snd-usb-audio.ko` | `220,360` | `snd-usbmidi-lib,snd-pcm,snd,snd-hwdep` |

- **Why Stock Firmware Never Uses USB-C Mics:** `libInfraStreamingUsb.so` only loads `soundcore` + `snd` + `snd-timer` + `snd-pcm` + `usb_f_uac2` for USB *Gadget* UAC2 webcam streaming, and `libInfraUsbCmn.so` only loads `xhci-hcd` + `usb-storage` for host mass-storage — stock firmware never loads `snd-usb-audio.ko`.
- **Safe On-Demand Module Loading:** `usb_audio_mic_c2_v1` checks `/proc/modules` first and loads missing `.ko` files in strict dependency order via raw Linux `finit_module` (`__NR_finit_module = 273`, fallback `init_module = 105`), gracefully accepting `EEXIST` (`-17`). On **Off** and **L38 Put-Back**, it closes the ALSA capture FD and drains the worker cleanly **without** calling `delete_module()` (avoiding kernel refcount / USB-gadget teardown panics).

### 2.2 Honest Ver. `2.01` DWC3 USB-C Host / OTG Behavior

Binary inspection of `vmlinux.bin`, `usb_portMonitor.ko`, `usb_buspwr.ko`, `libUsbControl.so`, and `libUsbBusPower.so` establishes exact hardware behavior for the a7C II's USB-C port:

1. **Dual-Role DWC3 Controller Built-In:** `vmlinux.bin` compiles in `dwc3-of-cxd`, `dwc3_cxd_init_typec`, `dwc3_typec_notifier`, `dr_mode`, and Sony's `usb_otgcore` (`/dev/usb/otgcore`: `"transfer to Host"`, `"transfer to Gadget"`, `"transition to IDLE mode"`, `usb_otg_control_enable_rchost`).
2. **USB-C CC Role Detection (`usb_portMonitor.ko` + `usb_buspwr.ko`):** `usb_portMonitor.ko` drives `usb_otgcore_set_cid`, `usb_otgcore_set_vbus`, and `usb_buspw_ic_set_port_role` based on the Type-C CC pin pull-down (`Rd = 5.1 kΩ`) or pull-up (`Rp`).
3. **Practical Field Requirements for Host Mode:**
   - **Camera Setting:** Set Sony **USB Connection Mode** to **Select When Connected** or avoid locking the port to **PC Remote / MSC / USB Streaming** (Gadget mode), because an active Gadget session holds `usb_otgcore` in Gadget role.
   - **Direct C-to-C vs. Passive OTG Adapter:** USB-C UFP microphones/receivers that present a standards-compliant `5.1 kΩ` `Rd` on CC (e.g., DJI Mic 2 RX, Rode Wireless Pro RX, Zoom F3 in USB-Audio mode) can negotiate Host role directly on a compliant USB-C cable when `usb_otgcore` is in DRP/Host-capable state. **However**, if a mic or cable uses non-standard CC wiring, if the mic acts as a DRP source (charging port), or if Sony's `usb_portMonitor` keeps the port in Gadget/Idle, a **passive USB-C OTG host adapter (USB-C male with 5.1 kΩ host signaling to USB-A female) + USB-A-to-C cable** is required to deterministically force `dwc3` into Host mode and assert 5 V VBUS via `usb_buspwr.ko`.
   - **Always Run Row 1 (`Probe USB-C Audio`) First:** Row 1 is 100% read-only and non-invasive — it scans `/proc/asound/cards`, `/dev/snd/pcmC*D0c`, `/usr/kmod/snd-usb-audio.ko`, and `BTAB` ring readiness, posting an instant UXMB status toast before any `finit_module()` or ALSA capture starts.

### 2.3 Binary-Verified Ver. `2.01` Raw ALSA PCM IOCTL ABI & Pure-Integer DSP

Zero `libasound.so` / libc heap dependency — `usb_audio_mic_block.c` speaks directly to `/dev/snd/pcmC<n>D0c` via AArch64 `svc #0` (`__NR_ioctl = 29`) using exact LP64 kernel structs verified against Ver. `2.01` `snd-pcm.ko`:

- `SNDRV_PCM_IOCTL_PVERSION = 0x80044100`
- `SNDRV_PCM_IOCTL_INFO = 0x81204101`
- `SNDRV_PCM_IOCTL_HW_REFINE = 0xC2604110` (`sizeof(snd_pcm_hw_params) = 608 B`)
- `SNDRV_PCM_IOCTL_HW_PARAMS = 0xC2604111` (`608 B`)
- `SNDRV_PCM_IOCTL_SW_PARAMS = 0xC0884113` (`sizeof(snd_pcm_sw_params) = 136 B`)
- `SNDRV_PCM_IOCTL_PREPARE = 0x4140`, `START = 0x4142`, `DROP = 0x4143`
- `SNDRV_PCM_IOCTL_READI_FRAMES = 0x80184151` (`sizeof(snd_xferi) = 24 B`)

**Format Negotiation Priority (`48 kHz`):** `S32_LE` (10) → `S24_3LE` (32, packed 3-byte 24-bit UAC2) → `S24_LE` (6, 24-in-32) → `S16_LE` (2), trying stereo (`2 ch`) then mono (`1 ch`, duplicated to stereo).  
**Pure-Integer Audio Pipeline (`usb_audio_mic_core.h`):**
- Converts `S16_LE`, `S24_3LE`, `S24_LE`, and `S32_LE` (mono or stereo) into `48 kHz` stereo `s16le` with zero floating-point/SIMD instructions.
- Applies optional **+6 dB** (`×2`) gain, **Dual-Mono Safety (-6 dB)** (`L = 0 dB` primary, `R = L >> 1` `-6.02 dB` safety track), and a piecewise pure-integer soft peak limiter (knee at `28,672`, 4:1 compression above knee, hard clamp `[-32767, +32767]`).
- Measures pre-limiter peak dBFS (pure-integer 6 dB/octave + 1 dB sub-step lookup) and clipping sample counts (`|s| >= 32,400`), publishing live telemetry to `UXMB` (`UX_SRC_USBMIC = 49u`) and `H.data + 0x0200` (`'UMIC'` v1).
- Injects frames directly into the proven `avcam_bt_audio_c2_v1` **`BTAB`** mailbox (`0x40146BF00`, 48 KB DMM ring allocated/mapped via `/dev/mem` + `libsencore.so` DMM or attaching to existing live `BTAB` ring).

### 2.4 Menu Map (`0x0269`, `USB-C Digital Mic`)

| Row | Alias | Label | Behavior |
|---:|---:|---|---|
| 0 | `5201` | `Off` | Stops capture cleanly, closes ALSA FD, releases DMM ring if self-owned, clears `BTAB` active flag |
| 1 | `5202` | `Probe USB-C Audio` | 100% read-only probe of `/proc/asound/cards`, `/dev/snd/pcmC*D0c`, `snd-usb-audio.ko`, and `BTAB` -> UXMB toast |
| 2 | `5203` | `USB Mic: 48kHz Stereo` | Captures 48 kHz 24/32/16-bit UAC2 stereo/mono with soft limiter -> `BTAB 0x40146BF00` |
| 3 | `5204` | `USB Mic: Dual-Mono Safety (-6dB)` | L = 0 dB primary track, R = -6 dB safety track -> `BTAB 0x40146BF00` |
| 4 | `5205` | `USB Mic Gain (+6 dB)` | Clean pure-integer +6 dB gain + soft saturation limiter -> `BTAB 0x40146BF00` |
| 5 | `5206` | `USB Mic Test Meter` | Live UXMB dBFS peak readout (`USB MIC | -12dB [OK]` / `CLIP!`) without soft-limiting the pre-meter clip detector |

---

## 3. Deliverable 2 — `qr_labs_c2_v1` (`--qr-labs`) & `tools/qr_labs_gen.py`

### 3.1 Pure-Integer ISO/IEC 18004 QR V1–V3 Codec (`qr_labs_core.h`)

Zero external libraries, zero heap, zero FP/SIMD:
- **GF(256) Reed-Solomon (`0x11D`):** Encoder + full **Syndrome → Berlekamp-Massey → Chien Search → Forney Formula → Fail-Closed Re-Syndrome Verification** decoder correcting up to `t = 3` (V1-L), `t = 5` (V2-L), `t = 7` (V3-L), and multi-block V3-Q/H symbol errors; rejects any uncorrectable frame with `-1`.
- **BCH(15,5) Format Info Codec:** Masks with `0x5412`, reads both format copies, and corrects up to 3 bit flips via nearest-Hamming-distance decode (`d_min = 7`).
- **Optical Scanner on LiveView (`320×180` RO Luma):**
  - Samples `LC PRC` L1 (`0x0169D840`, fallback `ADAM PRC` `0x01211C80`) via `libsencore.so` `sen_xfer(dir = 0)` (**100% read-only DMA invariant**) under cooperative `scope_dmm_yield_acquire/release` (`DMYL`).
  - Uses lazy anonymous `mmap` (~120 KB scratch allocated ONLY while active and unmapped on Off / L38 Put-Back).
  - Runs 20×12 contrast-weighted adaptive local thresholding, 1:1:3:1:1 horizontal/vertical cross-checked finder detection, orientation identification via cross product `(a - TL) × (b - TL)`, and Q8 fixed-point bilinear perspective grid sampling (with ±0.5 module BR corner nudges).
- **Cinema Command Parser:**
  - `!T<unix_ms>` (or 10-digit seconds `×1000`): computes sub-frame delta against `CLOCK_REALTIME`, stores `tc_offset_ms` + `synced_epoch_ms`.
  - `!S<R>/<S>/<T>` (numeric `1..99` or letter `A..Z` roll): updates local state and pushes directly to peer `digital_slate_c2_v1` (`0x05AE6598`, `'SLAT'`).
  - `!C<name>`: normalizes and latches active cinema preset cue.
  - Emits crisp UXMB toast (`QR SYNCED | R05 S11 T03 | +9MS`) + optional hardware confirm beep via Ver. `2.01` `0x034C7D98` (`BEEP_ID_RECSTART = 5`, `0` NVRAM) with 2.5 s duplicate-QR debounce.

### 3.2 High-Contrast 640×480 On-Screen Crew QR Renderer (`libObj.so`)

- Directly acquires Ver. `2.01` `libObj.so` `GRM_fbrmLockSwap` (`0x0F8F38`) + `LIBOBJ_GPERM_FINISH` (`0x1074C8`), blits a high-contrast 4-module white quiet-zone QR card + 5×7 bitmap caption strip into BOTH `OnBitmap` (`*(fimpl + 0x68)`) and `OffBitmap` (`*(fimpl + 0x70)`) supporting both `RGBA4444` (`fmt = 1`) and `ABGR8888` (`fmt = 2`), issues `dsb sy`, and releases `GRM_fbrmUnlockSwap` (`0x0F8F54`) — **0 `appFw.so` RX code caves**.
- Cleanly hides on menus (LiveView visibility gate via `APPFW_SCRMGR_PTR`) and triggers `draw_state_b` redraw clear on Off & L38 Put-Back.

### 3.3 Menu Map (`0x026A`, `QR Labs & TC Sync`)

| Row | Alias | Label | Behavior |
|---:|---:|---|---|
| 0 | `5207` | `Off` | Stops scanner / clears on-screen QR card via redraw & unmaps lazy scratch |
| 1 | `5208` | `Scan QR: Sync TC & Config` | Optical `LC PRC` RO luma scanner parsing `!T`, `!S`, `!C` -> peer `digital_slate` + TC offset + confirm beep + UXMB toast |
| 2 | `5209` | `Show QR: Wi-Fi Gallery` | Probes peer `wifi_gallery_c2_v1` (`0x05A23040`, `'WGAL'`) or `wlan0`/`p2p0` `SIOCGIFADDR`, renders `http://<ip>:<port>/?pin=<pin>` QR onto OSD |
| 3 | `5210` | `Show QR: Active Slate + TC` | Reads peer `digital_slate` + Ver. `2.01` SMPTE TC PRM (`0x07EEC278`), renders live `!S<R>/<S>/<T> TC<HH:MM:SS:FF>` QR onto OSD |
| 4 | `5211` | `Show QR: Camera Rig Card` | Reads Ver. `2.01` Focal/Aperture/Shutter/ISO/Log PRM getters, renders `A7CII V2.01 <lens> <exp> ISO<n> [LOG]` QR onto OSD |
| 5 | `5212` | `QR Self-Test (Loopback)` | Encodes `!T1735123456789!S02/07/03!CCINE` to synthetic 320×180 luma, flips a full 5×5 data module, runs optical finder + GF(256) RS decode, verifies round-trip -> `QR LABS | LOOPBACK OK` |

### 3.4 Companion Zero-Dependency Generator (`tools/qr_labs_gen.py`)

Pure-Python 3.10+ ISO/IEC 18004 QR Version 1–4 (EC-L & EC-M) encoder emitting crisp **SVG** (XML-escaped), **PNG** (stdlib `zlib`+`CRC32`, zero Pillow), and **ASCII/Unicode** output — importable as a library (e.g. by Studio Hub) or run from CLI:

```powershell
python -B tools/qr_labs_gen.py --tc now --slate 01/04/02 --preset SLOG3 --format svg --out slate_sync.svg
python -B tools/qr_labs_gen.py --tc 1735123456789 --slate A/04/02 --format png --out sync.png
python -B tools/qr_labs_gen.py --slate 02/07/03 --format ascii
```

---

## 4. Verification Summary & Artifact Manifest

### 4.1 Build, Disassembly, Unit & Coexistence Test Results

| Gate | `usb_audio_mic_c2_v1` | `qr_labs_c2_v1` |
|---|---|---|
| Ver. `2.01` Binary ABI Audit | PASS (dlsym GOT, DMM alloc/free, 11/11 ALSA+xHCI `.ko`) | PASS (dlsym GOT, 7/7 PRM getters, BEEP_SYNC, libObj OSD, libsencore Xfer) |
| Dead-Parent + Orphan-Row Audit | PASS (`0x0269` + `0x05F7 r[0..5]`, `0` live leaks) | PASS (`0x026A` + `0x05F7 r[6..11]`, `0` live leaks) |
| ELF64 Reloc & Capstone PIC Audit | `0` ABS64/RELATIVE (167 relocs), `0` ADRP/LSE/FP/SIMD, `0` Sec-1B ptrs, lock-free `umic_get()` | `0` ABS64/RELATIVE (181 relocs), `0` ADRP/LSE/FP/SIMD, `0` Sec-1B ptrs, lock-free `qrlb_get()` |
| PIC Block Size | `18,464 B` (`code 0x40..0x3d38`) | `33,248 B` (`code 0x40..0x7690`) |
| L36 / L37 / L38 `.so` Sizes (`<= 65,520 B`) | `29,784 B` / `31,616 B` / `31,416 B` | `44,568 B` / `46,400 B` / `46,192 B` |
| Host Clang / Ubuntu GCC 13 `-Werror` | **66/66 PASS** / **66/66 PASS** | **77/77 PASS** / **77/77 PASS** |
| WSL2 QEMU AArch64 (`cortex-a53`) | **66/66 PASS** | **77/77 PASS** |
| `tools/tests/test_qr_labs_gen.py` | *(n/a)* | **7/7 PASS** (incl. Python->PNG->C optical cross-codec!) |
| `c2_level_run.py --selftest` | **36/36** × 3 (L36/L37/L38) | **36/36** × 3 (L36/L37/L38) |
| Layer-1 QEMU Coexistence (`menu_walker`) | **PASS** (`0/962` live-leaf leaks, `6/6` rows, `6/6` labels, w/ `bt_mic+bt_earbud_mic+pro_audio_lab`) | **PASS** (`0/962` live-leaf leaks, `6/6` rows, `6/6` labels, w/ `digital_slate+wifi_gallery+usb_audio_mic`) |
| Global `audit_all_collisions.py` | **PASS** (`0` collisions, `0` Sec-1B ptrs, `0` `.rela.dyn` overlaps) | **PASS** (`0` collisions, `0` Sec-1B ptrs, `0` `.rela.dyn` overlaps) |

### 4.2 Staged Level 36 / 37 / 38 Binary SHA-256 Manifest

- `b06c66365dc540587d2f65fbaf7b823202211984553fe003eb2f7f32caf3c10a`  `libJit_c2_level36_usb_audio_mic_c2_v1.so` (`29,784 B`)
- `4915f7b01880c318ed74ca1c0412d633b60d4f25c1d27301bf1649ac2766f1ec`  `libJit_c2_level37_usb_audio_mic_c2_v1.so` (`31,616 B`)
- `f783de74829cd71c1312ad03c0bdd130da7fac2883b6d2710b5469762b7672ca`  `libJit_c2_level38_usb_audio_mic_c2_v1.so` (`31,416 B`)
- `7aa9331434f8129e2b149eb57c0e5d1b5a6d6302e68d03f311d88a148d731470`  `libJit_c2_level36_qr_labs_c2_v1.so` (`44,568 B`)
- `5d7b3176cc3608842be8633a8e77bcd54c5ab8d50e99794b6d2c0f8063ef4907`  `libJit_c2_level37_qr_labs_c2_v1.so` (`46,400 B`)
- `a91e3d19fecae8047e7e14de1edcadf86d8eb1cf7f44ab7b7f223c991dfe9ea1`  `libJit_c2_level38_qr_labs_c2_v1.so` (`46,192 B`)
