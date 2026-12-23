# Wave 24 — Frontier Cinema Tools & New IMX710 Positive-Margin Silicon Modes

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` — 100% Volatile RAM-Only (`0` NAND writes, `0` NVRAM writes, `0` paid Sony commercial licenses, `0` `M4ROOT`/`DATABASE.BIN` mutations, `DT_SONAME=libJit.so`, all binaries `<= 65,520 B`).

---

## Part I — Wave 24 Frontier Cinema Tools (`wave24_frontier_impl`)

### 1. Hyperfocal Servo Lock + Live Near/Far DoF Bar (`focus_rack_c2_v1` + `xpan_stills_c2_v1`)
- **Optics Math:** Computes exact hyperfocal distance `H = f² / (N · CoC) + f` using live focal length and aperture with sensor-aware Circle of Confusion (`0.029 mm` Full-Frame / `0.019 mm` APS-C), publishing live Near, Far, and Hyperfocal distances to `w24_hyp_peer @ +0x0300`.
- **1-Click Servo Lock:** Rows `2520..2521` (*Snap Hyperfocal* / *Unlock*) command E-mount focus stepping to `H` and engage volatile Manual Focus (`PID 0x4023`, `0` NVRAM) with `UXMB` v1 toast feedback and Zone D3 `[HYP LOCK]` Near/Far/H readout in the Pro HUD.
- **Verification:** `test_focus_rack_v1` **`282/282 PASS`** (Host + WSL2 QEMU AArch64).

### 2. Live Auto-ETTR Clip-Margin Meter + 1-Click Snap (`scope_osd_c2_v1` + `xpan_stills_c2_v1`)
- **Zero-DMA Hardware Luma Histogram:** Reads Sony's live hardware luma histogram (`0x0287d17c → 0x07e8a3c0`) with PRC L1 4-channel Y/R/G/B fallback to compute real-time highlight headroom in `0.1 EV` increments across S-Log3, Rec.709, and HLG, publishing to `w24_ettr_peer @ +0x17F000`.
- **HUD & Standby-Only Auto-Snap:** Zone A/D3 renders live `ETTR +1.7EV` / `CLIP` badges without HUD collision; Rows `132/133` (*ETTR Live* / *Auto-ETTR Snap*) adjust exposure compensation in Standby only (`PID 0x4048 / 0x401c / 0x4029`), strictly clamped to `[-9..+9]` (`±3.0 EV`).
- **Verification:** `test_waveform_fc_core` **`551/551 PASS`** · `test_scope_osd_v1` **`254/254 PASS`**.

### 3. On-Camera Proxy-OFF Safety Warning (`xpan_stills_c2_v1`)
- **Live Guard:** Reads `BKID 0x0276` Proxy Recording status (`0x02860dc8 → 0x07e65c38`, self-pointer guarded) whenever Movie high-FPS modes (`120p/100p` or FF 4K 60p 3:2) are active with Proxy Recording left ON, firing an edge-triggered `UX_PRIO_WARN` toast and persistent Zone A `PRX!` pill so operators disable Proxy Recording before pressing REC.
- **Verification:** `test_xpan_stills_v1` **`70,628/70,628 PASS`** (Host + WSL2 QEMU AArch64).

### 4. Digital TC Slate + Hardware Sync Beep + On-Set JSON Sidecar (`digital_slate_c2_v1`, L36/37/38)
- **Zero-Cave Standalone Module:** `0 B` RX cave, `0` NVRAM, `0` `M4ROOT`/`DATABASE.BIN` touches. Uses verified Ver. `2.01` unused donor leaf `0x05AE6598` (`didx=0x0A7`, `grp=166`, `en9=0`, `in_tab=0`, 8 native iconless rows `603..610 @ 0x05A55990`, `UX_SRC_SLATE=16u`).
- **Optical & Audio Sync:** Reads live SMPTE Timecode (`0x7eec278`), Clip ID (`0x7f02768`), and optics telemetry; fires a single-call hardware speaker sync beep (`0x034c7d98`, `BEEP_ID_RECSTART=5`) synchronized with a 1-frame high-contrast optical clapboard on `OffBitmap` (via `xpan_stills` peer hook `e_hook=+0x34`).
- **Detached JSON Sidecar:** Writes clean on-set metadata logs to `/mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON` via detached POSIX I/O plus automatic REC-stop logging, keeping Sony's `M4ROOT` database untouched.
- **Verification:** `test_digital_slate_v1` **`82/82 PASS`** (including real QEMU POSIX JSON sidecars parsed with `json.loads()`) + Layer-1 real Ver. `2.01` firmware smoke (`42/42` callback transitions, `1,425` menu leaves walked, `0` errors, `cp_diff = 0 B`).

---

## Part II — New IMX710 Positive-Margin Silicon Modes (`wave24_silicon_modes`)

Both modes are opt-in standalone Lab R&D profiles (mutually exclusive with `og_multi`/`ff60p`/`scope120p`), passing 4-stage Concrete ARMv7-R Silicon Oracle (`11/11` Invariants `A–P`), `ARMv7RStrictITSim` (`12/12`), `av-cam.bin` + `libmpr.so` resolver suites, and co-residency audits (`0` conflicts vs `cp_wake_heal WH_ICACHE_STUB 0x00c2ff00..0x00c2ff3f` and all playback/ergonomic modules):

### 5. `1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL` (`og1080_hfr_c2_v1`, `--lab-og1080-hfr`)
- **Sensor & Readout:** `11-bit 3×3` binned `2334×1554` (`S3 = 1722`, `T_ro = 8.515–8.525 ms`, `ZAF_ALT = 1795`, `slv = (0,3,0,3,0x40)`, `zpd = 2`) with `+1.48 ms` to `+11.48 ms` positive blanking margin across `50p`, `59.94p`, and `100p PAL`.
- **Pipeline:** `0x0b20` EIS `2160×1440` + `0x0ae0` Direct `1920×1280` (`100p PAL` YC pool `0x4fa → 0x295` 12×8 MiB for 10-bit 4:2:2), 51 HD profiles on 1-core `esram=0xb40`, AVC L5.1 / HEVC L5.0, stock `elst`.
- **Strict Stock Isolation:** `119.88p NTSC` (physically floored at `8.515 ms > 8.342 ms`) and `24p/25p/30p` stay **100% stock**.
- **Footprint & Tests:** CP RX `0x00c2f400..0x00c2fd4c` (`2,380 B`), `libmpr.so` RX `0x2e4700..0x2e48e0` (`480 B`). Host resolver **`330/330 PASS`**, `247` `av-cam.bin` + `41` `libmpr.so` sites verified.

### 6. `Gate 3 Mode B PAL 50p 28-Block 12-Bit Unbinned 2.40:1 CinemaScope` (`gate3_pal50_12b_c2_v1`, `--lab-gate3-pal50`)
- **Sensor & Readout:** Full-width **12-bit unbinned** `7008×2688` V-ROI on `0x0821` (`MSEL=0x02`, `r0005=0x05`, `r0006/07=1103`, `r0008/09=1354`, `r000e=21`, `r0010=28`, `r0019=38`, `tbl_b[8]=1`) → `4336×1662` LRC → `3840×1600` (`2.40:1`, `50.000 fps`, `S3 = 2844`, **`T_ro = 19.281 ms < 20.000 ms`**, `+0.719 ms / +106L` margin, `ZAF_ALT = 2875 < 2950`, `SLVS = 977 MP/s`, `Normal2Core` native).
- **Strict Stock Isolation:** NTSC `59.94p` and PAL `25p` APS-C/FF stay **100% stock**; 18 4K 50p PAL profiles, stock AVC L5.2 / HEVC L5.1, stock `elst`.
- **Footprint & Tests:** CP RX `0x00c2f400..0x00c2fb58` (`1,880 B`), `libmpr.so` RX `0x2e4700..0x2e48a0` (`416 B`). Host resolver **`163/163 PASS`**, `79` `av-cam.bin` + `37` `libmpr.so` sites verified.
