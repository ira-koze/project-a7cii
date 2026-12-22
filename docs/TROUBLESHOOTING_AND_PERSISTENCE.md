# Troubleshooting, Workflows & NVRAM Persistence Matrix

---

## 1. Recovery & Reset (Zero Flash Writes = Zero Brick Risk)

Every code and table patch applied by `tools/apply_a7cii_suite.py` lives **exclusively in volatile RAM**. Nothing is written to NAND flash.

- **Instant Return to 100% Stock RAM:**
  1. Turn the camera **OFF** and unplug USB.
  2. Remove the **NP-FZ100 battery** for **10–15 seconds** (wait for internal capacitors to discharge).
  3. Reinsert the battery and power on. All volatile RAM patches are wiped cleanly.
- **If an Apply Stops Mid-Session:** Do **not** record with a partially applied suite. Cold-boot via battery pull, confirm the camera is in **STILLS** mode (before entering Movie mode), and re-run cleanly.

---

## 2. USB Mass Storage → Service Mode Setup

1. **Camera Settings:**
   - `MENU -> Setup -> USB -> USB Connection Mode` → **`Mass Storage`**
   - `MENU -> Setup -> USB -> USB LUN Setting` → `Multi` (default)
   - Power on after a cold boot, keep the mode dial on **STILLS** (required for Step 1 `dmmwb4688_c2_v1` before Movie DMM pools are initialized), and connect via USB-C data cable.
2. **Platform USB Driver & Companion App Setup (Windows, macOS, Android, iOS/iPadOS):**
   - **Windows (`libusb-win32` / `libusb0`):** Installing `libusb0` for Sony Mass Storage (`VID_054C&PID_0E8A`) intentionally replaces Windows' default `USBSTOR` driver. As a result, the camera LCD shows *"Check the connected device"* and Windows Explorer shows **no drive letter** — this is **normal and expected** until `apply_a7cii_suite.py` (or the Desktop GUI) opens the USB device via `libusb`.
   - **macOS, Unrooted Android USB-C OTG & iOS/iPadOS Bridge:** macOS uses native `libusb` + `diskutil unmountDisk` (zero Zadig needed); Android talks directly to `054C:0E8A`/`054C:0336` via `UsbManager` over a USB-C OTG cable; iOS/iPadOS uses the SwiftUI Companion App + local Wi-Fi USB Bridge. See **[Cross-Platform Companion Apps](CROSS_PLATFORM_APPS.md)** and **[`apps/`](../apps/README.md)**.
3. **Stale Result File on Camera RAM Disk:**
   - If a previous interrupted run left a stale result file in `/tmp`, pass `--clear-result <64-hex-sha256>` (printed by the runner), or simply battery-pull for 10–15 seconds to wipe `/tmp` cleanly.
4. **Always Verify Offline First (PowerShell, from the repo checkout (`A7CII_MOD_ROOT` = folder holding the kit + `unpacked_201`); set `A7CII_MOD_ROOT` / `A7CII_PYTHON` once):**
   ```powershell
   $env:PYTHONDONTWRITEBYTECODE='1'; $PY=$env:A7CII_PYTHON; Set-Location '<repo checkout>'
   & $PY -B tools\apply_a7cii_suite.py --mode multi --selftest
   & $PY -B tools\qemu_smoke\run_wave10_smoke.py --mode multi     # optional host-only QEMU smoke test
   ```

---

## 3. Proxy Playback Setup (`5.7K`, `6.9K`, `6.1K`, `6.5K`, `5.7K 4:3`)

- **4K 3:2 (`3840×2560`), 4K 2.4:1 (`3840×1600`, Wave 11), XAVC S-I 4K, and 1080p 3:2 (`1920×1280`):** Play back **natively** in-camera with full LPCM audio (`play2560_c2_v2` + `avdec_og_c2_v2`) — no Proxy required!
- **`>4K` Modes (`5.7K`, `6.9K`, `6.1K`, `6.5K`, `5.7K-4x3` — including `--mode multi` when switched to `5.7K 3:2`, `5.7K 2.4:1` or `6.9K 2.4:1`):**
  - Enable **`MENU -> Shooting -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = ON`** (Wave 11 restores 100% stock Sony `16M` 10-bit HEVC L4.1 / `720p` AVC proxies so `play57proxy_c2_v2` plays every `>4K` clip cleanly).
  - `play57proxy_c2_v2` transparently redirects playback of any `>4096px` clip to its `/SUB/<stem>S03.MP4` (or `S01.MP4`) proxy with silent video-only scrubbing/pause/FF/RW.
  - **If `Proxy Recording = OFF`:** Attempting to play a `>4K` clip cleanly shows **`"Unable to display."`** instead of freezing the camera (a deliberate safety guard in `play57proxy_c2_v2`). The recorded clip on your SD card is completely intact and plays normally on PC/Mac.
- **Open Gate Auto-Safe Fallbacks (auto-resumes immediately when returned to 24p/25p 4K Movie):**
  1. `Rec Frame Rate != 24p` (NTSC) / `25p` (PAL) (e.g. `30p`/`60p`/`120p`) → auto-safe stock `3840×2160` 16:9 (`200M/280M/150M` Pro Bitrate stays active).
  2. `S&Q Motion` or `Interval / Time-Lapse` → auto-safe stock `16:9`.
  3. `File Format = XAVC S HD (1080p)` in `2.4:1` modes → stock `1920×1080` (`1920×1280` 3:2 in `3:2` modes).
  4. `APS-C / Super35 = On`: `2.4:1` modes crop true `1:1` Super35 `2.40:1`; for `3:2` Open Gate, keep `APS-C/S35 = Off` (Full-Frame).
  5. `Power Save` deep sleep or power switch `OFF -> ON` clears volatile RAM back to stock until re-applied over USB.

---

## 4. S&Q Motion & Time-Lapse Guidance

- **Wave 3 & Wave 4 Auto-Safe Modules (`og_multi_cp[_pal]_c2_v1`, `og_multi_file[_pal]_c2_v1`, `outsz2560_safe_c2_v3`, `og57cp_safe_c2_v2`, `ogan69cp_safe_c2_v2`, `ogfile2560_safe_c2_v3`, `ogfile57_safe_c2_v2`, `ogfile69_safe_c2_v2`):**
  - Both `cpapp-b.bin` (gating `SyncRCCalc` and `YC` pool on `([r8,#0xc]->[0xb98] & 7) not in {2, 4, 6}`) and `libmpr.so` (gating all 4 hooks on `sq_mode == 0`) **automatically fall back to stock `16:9`** during S&Q Motion and Time-Lapse, matching `av-cam.bin`'s untouched stock S&Q descriptors (`f4 != 0`: `120` / `240`) with zero YC buffer overrun.
  - S&Q `3:2` Open Gate itself is still a No-Go because `set_movie_format_sq` (`0x3454e68`) commands `cpapp` with `Fr = 0` (`60p`/`50p` 16:9 sensor class).
- **Legacy / Beyond-5.7K Modules:** If running non-Auto-Safe Beyond-5.7K PAL modules (`6.1k`, `6.5k`, `5.7k-4x3`), stay in standard Movie `XAVC S 4K 25p` and avoid S&Q `24p`/`25p` playback rate (use `30p`/`60p` NTSC or `50p` PAL if switching to S&Q).

---

## 5. Cine EI & Base ISO Workflow (`cineei_cp_c2_v1` + `cineei_ui_c2_v4`)

1. **Choose `Cine EI` vs `Cine EI Quick` (`Shooting -> Image Quality/Rec -> Log Shooting Setting`):**
   - **`Cine EI` (Manual Base ISO):** You explicitly switch between **`Base ISO 800` (L)** and **`Base ISO 3200` (H)** using Main 1 `Base ISO`, Movie Fn `Base ISO`, or a Custom Key (`Base ISO Switch`). The **ISO/EI** dial adjusts only the monitoring LUT Exposure Index (`-2.0E..+2.0E`, i.e., `200..3200` on Low Base / `800..12800` on High Base) while keeping the recorded S-Log3 sensor locked strictly to native ISO `800` or `3200`.
   - **`Cine EI Quick` (Automatic Base ISO):** Just turn the **ISO/EI** dial — the camera automatically stays on **Low Base (`ISO 800`, L)** up through `EI 2500` and flips cleanly to **High Base (`ISO 3200`, H)** at `EI >= 3200` (`QuickThresh = 0x0d`). In `Cine EI Quick`, the manual **`Base ISO`** tile/button is intentionally **greyed out** by `cineei_ui_c2_v4` (matching Sony FX3/FX30 behavior) so it cannot desync `BaseSens` from `EIQuick`.
2. **Why `EI 3200 (H)` Looks Cleaner Than `EI 2500 (L)`:**
   - This is **authentic Dual Native ISO Cine EI physics**, not a bug: at `EI 2500 (L)`, the IMX710 sensor is locked to Low-Gain ISO `800` (`wire 0x14`) and `cpapp` applies a **`+1.67 EV` (`+426 Q8`)** digital monitoring LUT push; stepping one click to `EI 3200 (H)` switches the sensor's dual-conversion-gain circuit to native High-Gain ISO `3200` (`wire 0x1a`) with **`0.00 EV` (`0 Q8`)** digital LUT offset — producing dramatically cleaner shadows!
3. **Monitoring LUTs & Recording:**
   - Enable **`Display LUT = On`** and set **`Embed LUT File = Off`** to view a clean Rec.709 or False Color LUT on the LCD/EVF while recording unbaked 10-bit S-Log3 footage.
4. **Still-Mode Safety & Live `StopEV` HUD (`cineei_ui_c2_v4`):**
   - Switching to the **Stills** dial automatically clears wire `BaseSens` and passes normal Still ISO through untouched; toggling `Base ISO` updates the `+/- X.XE` HUD indicator immediately; and all 6 `IPC 0x200d/0x15f` MLUT callers are clamped at single chokepoint `0x34efc24` (eliminating the `v3` Cine EI horizontal-banding amplifier — see Section 6 below).
5. **Stock-Reboot Warning:** Remember **Tier 1C** below — before shooting on unpatched stock firmware after a battery pull, switch `Log Shooting` back to `Off` or `Flexible ISO` (or reload the RAM suite).

---

## 6. Video Lines, Banding & Flicker Troubleshooting

Wave 3 and Wave 4 binary forensic audits verified that the core **Full-Frame Normal Movie** 5.7K / 6.9K / 4K 24p/25p pipeline (`dmmwb4688_c2_v1`, `og57n`/`ogsq`/`ogan7008`, `cp_split880_stub`, `SIZE_TABLE` 105 xrefs, all `av-cam.bin` 2-core tile splits `+0x56` per `0x222f18..0x222f44`, `play2560_c2_v2`, `avdec_og_c2_v2`, `play57proxy_c2_v2`, `lcdfill_c2_v2`, `cineei_cp_c2_v1`) is clean, **fixed 5 binary bugs in Wave 3**, and **eliminated the `v3` Cine EI horizontal-banding amplifier in Wave 4 (`cineei_ui_c2_v4`)** (see below).

If you see **"lines" in recorded video**, distinguish the 4 causes immediately by visual appearance:

| Visual Appearance | Most Likely Root Cause | Immediate Fix / Verification |
| --- | --- | --- |
| **Broad, soft, horizontal dark bands rolling/scrolling slowly vertically** *(Most common indoors in 60 Hz regions!)* | **60 Hz Mains / 120 Hz LED PWM Flicker vs `180°` Shutter Angle:** At `180°`, `shutter_dial_c2_v22` commands **`1/48s`** (23.98p cinema) / **`1/50s`** / **`1/125s`** (60p) / **`1/250s`** (120p). Under US 60 Hz mains / 120 Hz LEDs, `1/48s` (2.5 cycles) and `1/50s` (2.4 cycles) beat against PWM flicker, producing classic rolling horizontal bars that did not appear at stock `1/60s`. | Switch Shutter Angle from **`180°` -> `144°`** (`1/60s` @ 24p for 60 Hz mains) or **`172.8°`** (`1/50s` @ 24p for 50 Hz mains), **or** enable Sony **Anti-Flicker / Var. Shutter**. Confirm by shooting outdoors in daylight (zero bars). |
| **Fine static horizontal noise/banding lines in dark shadows (especially in Cine EI)** | **(a) Pre-Wave-4 `cineei_ui_c2_v3` MLUT Gain Amplifier (FIXED in `v4`!):** In `v3`, 5 of 6 callers of `0x34c8c18` (`IPC 0x200d/0x15f SET_ISO` -> `cpapp` MLUT `base_iso`) passed Normal Movie ISO (`100..200`), driving `ddl_VfxSetMlutEIGain` (`(ei << 9) / base_iso`) up to **`+5.0..+7.0 EV` (`+30..+42 dB`)** and exposing IMX710 row-noise banding!<br>**(b) Extreme High-ISO / `ISO 51,200` factory BK4 default.** | Update to Wave 4 **`cineei_ui_c2_v4`** (locks ALL 6 `IPC 0x200d/0x15f` callers at single chokepoint `0x34efc24` so MLUT gain stays strictly within `[-2.0 EV .. +2.0 EV]`, plus clamps all 20 raw-`.bss`/`.set` paths & `EI_Active` `0x1e02`). |
| **Hard digital tearing, diagonal wrap, or green/pink stride lines** | **(a) APS-C / Super 35 Mode ON in 5.7K / 6.9K 24p:** Selects unpatched 16:9 sensor mode `0x08c1` (`4608×2592 < 5760×3840`), and `libmpr.so` has no APS-C flag.<br>**(b) Pre-Wave-3 Binary Bugs (FIXED below):** S&Q/Time-Lapse 24p/25p YC overrun, 1080p AVC Level 4.0/4.1 metadata, NTSC 4K 30p `0x880` sharing, or 4K 8-bit `case_id == 0`. | Set **`APS-C S35 Shooting = Off`** (use Full-Frame mode for 5.7K / 6.9K 24p) and run Wave 4 **`--mode multi`** (or Wave 3 Auto-Safe modules). |
| **Corrupted raw frame or crash right on first Movie entry** | **`dmmwb4688_c2_v1` precondition violated** (applied after entering Movie mode instead of from a cold boot in Stills). | Battery-pull 10–15s, boot directly into **STILLS**, and re-apply cleanly. |

### Wave 4 & Wave 3 Binary Video Pipeline Fixes
0. **[WAVE 4 CRITICAL] Cine EI `IPC 0x200d/0x15f` `+5..+7 EV` Horizontal-Banding Amplifier & Raw-`.bss` Bypasses (`cineei_ui_c2_v4`):** `v3` hooked only 1 of 6 callers (`0x344daf8`) of `0x34c8c18` (`IPC 0x200d/0x15f SET_ISO` -> `cpapp` MLUT `base_iso`), leaving 5 callers (`0x3104d3c`, `0x338e7c0`, `0x33a5c34`, `0x33a7c28`, `0x33a9f48`) sending Normal Movie ISO `100..200` and driving `ddl_VfxSetMlutEIGain` (`0x0b7d08e`, `(ei << 9) / base_iso`) to `+30..+42 dB`; additionally, 20 property-table `0x5584c38` `.set`/`.act` getters read raw `.bss` directly and `EI_Active` (`0x1e02`) was unclamped. Fixed in `cineei_ui_c2_v4` via single chokepoint `0x34efc24` (gated on `MovieMode != 0 && LogShooting in {2,3}`), Still-mode guard on PID `0x4029`, all 20 raw-`.bss`/`.set` clamps, and live `StopEV` sync (`cineei_cp_c2_v1` audited 100% clean).
1. **[CRITICAL] NTSC 4K 30p Split-Record Sharing (`outsz2560_safe_c2_v3` & `og_multi_cp_c2_v1`):** `v2` lacked `cp_split880_stub` (`0x273220 -> 0x00c2f490`), feeding `3942` sensor rows into `ogsq_c2_v1`'s `4688`-row ISP records (`746` phantom rows → lines/hang in 4K 30p NTSC). Fixed by bundling `cp_split880_stub`.
2. **[CRITICAL] S&Q & Time-Lapse `24p`/`25p` 14.4 MB YC Buffer Overrun + CP/MP Mismatch (ALL Wave 3 & Wave 4 Auto-Safe CP + MP modules):** Stock `YC` loader (`0x4be2bc`) detected S&Q and allocated `0x2d9` (`13.2 MB`), while Wave 2 `SyncRCCalc` (`0x4d43b0`/`0x4d43cc`) checked only playback FPS `[r6,#0x88]` and emitted `5760×3840` (`27.6 MB` → **14.4 MB overrun!**) / `6912×2880` (`24.9 MB`) / `3840×2560` (`18.4 MB`) while `av-cam.bin` S&Q descriptors (`f4 != 0`) stayed `3840×2160`, and `libmpr.so` never checked `sq_mode`. Fixed in both `cpapp-b.bin` (Thumb-2 stubs checking `([r8,#0xc]->[0xb98] & 7) not in {2, 4, 6}`) and `libmpr.so` (`0x11e3b4` `ldr w2,[x21,#0x134]` passing `sq_mode` via unused `[x1,#0x28]` to sync/async `MP4TrackMerge`, plus `w22` / `[x21,#0x134]` in `SetEncOpenParam`/`2` & `HEVC_elst_gate`).
3. **[HIGH] 1080p `1920×1280` AVC Profile Level & Aux Height (`og_multi_file*`, `ogfile57_safe_c2_v2`, `ogfile2560_safe_c2_v3`):** All 12 `1920×1080` main profiles left `prof+0xa7` (`level_idc`, read @ `0x21ef54`/`0x222c10`) at `0x28`/`0x29` (Level 4.0/4.1, `MaxFS = 8,192 < 9,600` MBs!) and `prof+0x90 = 1080`. Fixed to **`0x33` (Level 5.1, matching `play2560_c2_v2`)** and **`1280`**.
4. **[HIGH] Missing `case_id == 0` (XAVC S 4K 8-bit 4:2:0) & 4K AVC `prof+0x90` (`og_multi_file*`, `ogfile2560_safe_c2_v3`):** Added `case_id == 0u` to `MP4TrackMerge`, patched `prof+0x90 -> 2560` on all 21 4K AVC profiles (keeping upstream `lv=0x33/0x96` for native `play2560_c2_v2` playback), and removed `.rodata`/ADRP.
5. **[MEDIUM] Global `is_sub == 0u && sq_mode == 0u` Gate:** Applied uniformly across both 4K and HD combs in `SetEncOpenParam2`.

---

## 7. NVRAM Persistence vs Volatile RAM-Only Matrix

Every persistence claim below is **100% binary-verified** against unpacked Ver. `2.01` `appFw.so`, `cpapp-b.bin`, `av-cam.bin`, `libmpr.so`, and all **12 regional BK4 profiles** (`0110_backup/SYSIPSX-DSLR/PP/*.bin`, 29,176 properties each) by [`tools/verify_nvram_persistence_c2.py`](../tools/verify_nvram_persistence_c2.py) (`10/10` suites PASS).

### Why Many Unlocked Settings Survive Battery Pulls (While Open Gate Cannot)

1. **Stock BK4 Cold-Boot Loader + Normal-Reboot HAITA Skip (`appFw.so`):**
   - Sony already ships the NVRAM property slots (`BKID_APP_*` `0x02cfXXXX`, `6,450` named records, `42/42` audited BKIDs `12/12` regions uniform) in stock Ver. `2.01`. Changing an unlocked setting in-camera writes directly to BK4 via `Backup_write` (`PLT 0x165eb40`) + `Backup_sync_all` (`PLT 0x165f400`).
   - On a cold boot after a battery pull, Sony's boot loader (`0x209d25c -> 0x2e8cb70 / 0x2e8cd7c -> 0x2eee7c0`) loads every BK4 property directly into RAM **and skips HAITA clamping** (`0x2f393f8: cmp w23, w19 ; ... ; b.eq #0x2f39448` bypasses `check_setting_value_after_uud` whenever firmware version is unchanged!).
   - **CRITICAL a7C II vs a7 IV BKID Warning:** Never reuse a7 IV `0x02cfXXXX` IDs on an a7C II! On ILCE-7CM2 Ver. `2.01`, `Shutter Mode` is **`0x02cf1700`** and `Shutter Angle` is **`0x02cf1702`** (whereas ILCE-7M4 6.02 uses `0x02cf1702` / `0x02cf1704`).
2. **Why Open Gate Itself Is Strictly Volatile RAM-Only:**
   - Stock Ver. `2.01` has **0** Open Gate / 3:2 movie BKIDs, **0** `OPEN_GATE` / `VIDEO_FORMAT_5016x3344P` strings, and **0** 3:2 descriptors across all `689` `av-cam.bin` encoder descriptors (`0x39188c`).
   - Open Gate requires live RAM code and table patches across 4 spaces (`cpapp` sensor/scaler, `DrvParam`, `av-cam.bin`, `libmpr.so`), which intentionally reset on every battery pull (zero NAND writes = **0% brick risk**).

### Tier 1A — Survives Battery Pull in NVRAM **AND Stays Active on 100% Stock Reboot**

| Feature (Module) | Verified a7C II Ver. `2.01` `BKID_APP_*` | BK4 (`sz / attr / def`) | Exact Stock-Reboot Behavior (Before Reloading RAM Suite) |
| --- | --- | --- | --- |
| **Shutter Mode & Angle** (`shutter_dial_c2_v22`) | `0x02cf1700` `..._MODE_SHUTTER` (+MR `1701`)<br>`0x02cf1702` `..._SHUTTER_ANGLE` (+MR `1703`) | `1B / 0x60 / 00`<br>`1B / 0x60 / 10` (`180°`) | **Active w/ stock dial caveat:** HUD stays in Shutter Angle (`180.0°`), but stock `0x28a9fbc` returns `1`, so `0x1b087f4..0x1b087fc` routes the dial to raw shutter speed and `0x268454c` blocks angle edits until `shutter_dial_c2_v22` reloads. |
| **FL2 / FL3 Creative Looks** (`fx3_pack_c2_v3`) | `0x02cf036f` `..._CREATIVE_STYLE_PLUS` | `1B / 0x60 / 00` | **Active:** Selected FL2/FL3 look stays active in live view & recording; menu rows hide until reloaded. |
| **Embed LUT File** (`fx3_pack_c2_v3`) | `0x02cf1021` `..._EMBED_LUT_FILE` | `1B / 0x60 / 00` | **100% Active:** 19 ungated consumers; continues embedding LUT metadata on stock reboot. |
| **Cinema Clip Naming** (`fx3_pack_c2_v3`) | `0x02cf02a3`, `16d3`, `16d4`, `1944` (`4B`), `1242` | `1B/4B / 0x40` | **100% Active:** 37 ungated IPC/muxer consumers (`A001C0001_...` naming stays live). |
| **Speed Boost Settings** (`fx3_pack_c2_v3`) | `0x02cf12d8`, `0x02cf12f0` | `1B / 0x60 / 06` | **Active:** Configured boost rate persists (settings row hidden when stock). |
| **Cinema Pro Pack & Frontier Cinema Settings** (`cinema_pro_pack_c2_v1`, `frontier_cinema_c2_v1`) | Native `BKID_APP_*` slots | `1B / 0x40..0x60` | **Active:** Native Sony firmware settings persist in BK4 NVRAM; hidden menu entries reappear upon reloading the RAM suite. |
| **Preset Focus/Zoom 1..5 & Lens Ring** (`sleeper_pack` + `big6_pro`) | `0x02cf0b7f..` (`4B / 0x10`)<br>`0x02cf046c` `..._FUNCTION_RING` | `4B / 0x10`<br>`1B / 0x40 / 00` | **100% Active:** Saved positions + Custom Keys (`didx 0x58f..0x593`, stock `col9=1`) + Lens Ring keep working stock! |
| **Face Memory & Regist. Faces Priority** (`sleeper_pack`) | `/setting/facerec` (RW internal flash)<br>`0x02cf03ab` | Flash DB<br>`1B / 0x60 / 00` | **100% Active:** Registered face DB persists in `/setting/facerec`; `0x02cf03ab` has 0 `st_gated` checks. |
| **WB Capt. Frame Size** (`sleeper_pack`) | `0x02cf13e9` `..._WB_CAUTURE_SIZE` | `1B / 0x40 / 00` | **Active:** Persists in NVRAM. |
| **Audio Signals & Volume `0–5`** (`sleeper_pack` + `big6_pro`) | `0x02cf048b`, `0x02cf12c3` | `1B / 0x40 / 00, 05` | **100% Active:** 11 & 13 ungated consumers — beep mode & volume persist live! |
| **Vertical Display / Mon Off dur REC / Power OFF w/ Mon / Timing Disp / Top Image / Reset EV / Auto Mon Off / Drive Limit / Image Index 12-25 / Touch Playback-Only** | `0x02cf1906`, `031c`, `1017`, `0483`, `12cb`, `0340`, `0487`, `13f8..`, `03c9`, `046e` | `1B / 0x40..0x60` | **100% Active:** All persist in NVRAM and continue working on stock reboot (hidden menus reappear upon reloading suite). |
| **Aspect Marker: `16:9`** (`sleeper_pack`) | `0x02cf0324` `..._MARKER_DISPLAY_ASPECT` | `1B / 0x40 / 00` | **Active w/ caveat:** Survives cold boot, **but** stock `0x26b05f8..0x26b0668` resets `val == 8 (16:9)` back to `0` if format-change cleanup `0x26b03e4` runs while stock. |
| **Native-Wired Custom Keys & Fn Slots** (`big6_pro` + `main_control`) | `0x02cf0404..045a`, `12e2..12ed` | `4B / 0x40` | **100% Active:** `Preset Focus/Zoom 1..5`, `TC/UB Disp`, `Gamma Disp Assist`, `Display LUT`, `Select Finder/Monitor`, `Monitor Flip Dir`, and `ISO/EI` keep working stock. |

### Tier 1B — Survives Battery Pull in NVRAM, **Harmlessly Dormant Stock**, Auto-Restores on Reload

- **Big6 `Swipe Down -> Open Home Screen`** (`0x02cf196d`, `def = 01`, `0 = Home`) & **`HOME` Custom Key** (`didx 0x564`): Safely stored in NVRAM; stock `0x1b1d0f4 -> 0x28a06c8` blocks opening Big6 on stock boot and wakes back up automatically the instant `big6_home_c2_v2` + `big6_pro_c2_v1` reload.
- **Mod-Appended Custom Keys & Fn Slots** (`Shutter Mode 0x1a8`, `De-Squeeze 0x421`, `Log Shooting 0x09c`, `Embed LUT 0x09e`, `Aspect Marker 0x194`, `Mon Off REC 0x18d`, `Vert Disp 0x418`, `WB Capt 0x1df`, `PresetFZ 0x1f3`, `RegFacesPrio 0x211`): Stored `didx` survives in NVRAM; stock firmware safely greys/no-ops them without crashing and restores them automatically on reload.

### Tier 1C — CRITICAL STOCK-REBOOT HAZARDS & RECOVERY (User Warning!)

> **WARNING #1 — Cine EI / Cine EI Quick (`0x02cf101d`, `1023`, `1025`, `1027`, `1029`, `102b`):**
> All 6 Cine EI BKIDs survive a battery pull in NVRAM with **zero boot clamping** (`0x2ef2544`). If you pull the battery and shoot **stock firmware without reloading the RAM suite**, stock `cpapp-b.bin` initializes `[0x01aa5277]` and `[0x01aa4b87]` to `0` (forcing `BaseSens = 0xff` and disabling Dual Native ISO HCG), while stock `appFw.so` `0x288e3a0 == 0` breaks EI rendering!
>
> **Required habit:** Either reload the RAM suite after a battery swap, **or** switch `Log Shooting` back to **`Off`** or **`Flexible ISO`** before shooting on unpatched stock firmware!

> **WARNING #2 — Stock `0x02cf195c` `{0, 1, 2}` Exclusion-Map Limit (PERMANENTLY FIXED IN WAVE 8 — Zero NVRAM Writes!):**
> Stock Ver. `2.01` populates the `appFw.so` exclusion map (`0x7e4d260`, table `VA 0x041d79a0`) for `BKID 0x02cf195c` (`BKID_APP_SETTING_ANGLE_OF_VIEW_QUALITY`, `sid = 0x0584`) with **ONLY `count = 3` valid values `{0, 1, 2}`**. Writing `0x03` (as pre-Wave-8 builds did when selecting `6.9K`) causes `0x24706c8` to return `0x80000000` (`INT_MIN`) and faults `run_exclusion` (`appFw + 0x2470f58`) in a **P / A / S / M / Auto cold-boot SEGV bootloop** on stock firmware (while Memory Recall `1` / `2` / `3` still boot cleanly because `0x02cf195d` overrides RAM `0x7e6e460` with `0x00`).
>
> - **Wave 8 Permanent Fix:** `og_menu[_pal]_c2_v1` is now **100% volatile RAM-only (0 NVRAM writes / 0 `Backup_write` calls)** — verified via Capstone disassembly of every instruction in the PIC block. Never write non-native enum values (`>= 3`) to HAITA-bound `0x02cf195c`.
> - **Zero-PC Recovery (if ever stuck on P/A/S/M/Auto from an older pre-Wave-8 build):** Unplug USB -> turn mode dial to **`1`**, **`2`**, or **`3`** -> **`Setup (Yellow Suitcase) -> Reset/Save Settings -> Setting Reset -> Camera Settings Reset -> Enter`**. This resets `0x02cf195c` (`attr = 0x60`, bit 5 = 1) back to `0x00` while preserving MR `1`/`2`/`3` (`attr = 0xc0`), Custom Keys, Fn, Date/Time, and Language (`attr = 0x40`).

### Tier 2 — 100% Volatile RAM-Only (Resets Cleanly on Battery Pull = 0% Brick Risk)

- **Open Gate Recording, Live 5-Mode Switcher & Playback** (`dmmwb4688`, `og_multi_cp*`, `og_multi_file*`, `og_menu*` [Wave 9/10: **0 NVRAM writes**, lock-free RAM-only `og_get`, CAS `og_commit` + DMM retry, `0x02e1` list screen, `dw[0..17]` telemetry, native 4K Pro Bitrate + 300M/190M], `ogsq*`/`og57n*`/`ogan7008*`, `outsz2560_safe`/`og57cp_safe`/`ogan69cp_safe`, `ogfile*`, `lcdfill_c2_v2`, `play2560_c2_v2`, `avdec_og_c2_v2`, `play57proxy_c2_v2`, `hevc25_c2_v1`, `bitrate_4k_pro_c2_v1`).
- **Live Hardware Cinema Scopes OSD** (`scope_osd_c2_v1` — Wave 9 Level 37 anonymous `mmap` block + `state_mem`, hybrid 3-tier VPH / `AdamSequencer PRC` / `LC PRC` uncompressed Movie YUV, contiguous multi-row DMA, anti-zombie wipe + partial-dirty False Color fix, 16-bit `RGBA4444` `fmt=1` + 32-bit `ABGR8888` `fmt=2` blitter, lock-free atomic CAS `draw_state_B` UI wakeup, `dw[0..63]` telemetry; stops cleanly on Level 38 Put-Back or battery pull).
- **Custom 9-Ratio De-Squeeze** (`dsqmenu_c2_v1` — explicitly keeps stock `0x02cf1961 = 0`) and **Wave 10 Universal De-Squeeze** (`evffill_c2_v1` + `dsqmenu_c2_v2` — RW word `0x001157c0`, defaults to `Off`).
- **Wave 10 Film Rolls** (`film_rolls_c2_v1`): the roll selection and its ISP tables are RAM-only. After a battery pull the six Creative Look slots render stock Sony looks again. A stored `FL2`/`FL3` Creative Look choice is the separate `fx3_pack_c2_v3` Tier 1A setting.
- **Wave 10 Pano Crop & Stills Film FX** (`xpan_cp_c2_v1`, `xpan_stills_c2_v1`, `stills_fx_c2_v1`): RAM-only registers and buffers. Files already saved keep their crop or effect, and new shots after a battery pull are stock.
- **Third-Party Battery `%` & Caution Fix** (`battery_ui_c2_v1`).
- **Main 1/2 Dashboard, Dial Hooks & Hidden Menu Visibility (`MP_LD` / `col9`)**.

### Wave 6–12 Mode Rules, Scopes OSD, Telemetry & Opt-In Flag Constraints
- **Live 6-Mode ARM64 NEON Cinema Scopes OSD (`scope_osd_c2_v1`, Wave 12, default-on; `--no-scopes` to skip):** Uses `PRC L1` low-latency read-only DMA (`30–36` DMAs FC/Spectrum, `15–18` DMAs WF/VS/Hist; `3×–6×` fewer PCIe ioctls), `drain_wgt` `gx[0x310]` full-clear anti-ghosting, ARM64 NEON pre-pack & HUD-underlay blit, ARRI/CineAlta Exposure Key (transparent midtones) + 11-band `IRE Spectrum` + on-screen IRE Legend Bar, and top-most `ScreenManager` z-order auto-hide. See [`WAVE6_LIVE_SCOPE_OSD.md`](WAVE6_LIVE_SCOPE_OSD.md).
- **Automatic Per-Clip Playback Aspect (`evffill_c2_v1` + `dsqmenu_c2_v2` + `play57proxy_c2_v2`, Wave 12):** Playing back `2.4:1` (`3840×1600`, `5760×2400` proxy, `6912×2880` proxy), `3:2` (`3840×2560`, `1920×1280`, `5760×3840` proxy), or `16:9` clips automatically frames LCD/EVF/HDMI to the clip's true aspect ratio via the `0x459f10` bridge (`PB_ASPECT_REG 0x001157d0`), independent of the active LiveView Open Gate mode, and resets to `16:9` on playback close. `5.7K`/`6.9K` clips also parse cleanly in Playback even when `og_menu` is set to `Off 16:9`, `4K 3:2`, or `4K 2.4:1`.
- **One-Session Read-Only Telemetry (`--telemetry all --go`):** Runs all 6 read-only Level 36 checks (`og_menu[_pal]_c2_v1`, `dsqmenu_c2_v2`, `film_rolls_c2_v1`, `xpan_stills_c2_v1`, `stills_fx_c2_v1`, `scope_osd_c2_v1`) in ONE USB session, auto-clearing the prior result file (`OG.last_result_sha()`), and prints extracted `verdict` / `dw[]` / `scope prc:` summaries.
- **`--pro-bitrate` (`bitrate_4k_pro_c2_v1`):** **Strictly allowed ONLY with `--mode 4k` and `--mode menus-only`**. Attempting `--pro-bitrate` on `multi`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`, or `shutter-only` is refused cleanly before any USB transfer. `--mode multi` natively includes 4K Pro Bitrate (`200M` L5.2 / `280M` / `150M`) + stock `16M` 10-bit HEVC L4.1 Proxy.
- **Opt-out flags:** `--no-film-rolls`, `--no-xpan` (skips both Pano Crop + OSD Toast steps), `--no-stills-fx`, `--no-dsq` (skips `evffill_c2_v1` + `dsqmenu_c2_v2`, which are also part of `menus-only` with default `Off` = zero stretch). Step counts: `multi` 27, other full modes 26, `menus-only` 18.
- **`--no-fx3` without `--no-film-rolls`:** allowed with a non-fatal warning. Film Rolls still load, but the `FL2`/`FL3` roll slots cannot be reached from the Creative Look menu.
- **`--hevc30` (NTSC 4K 30p 4:2:2 10-bit HEVC):** Uses verified `hevc25_c2_v1` on **NTSC** modes (`not --pal`, incompatible with `--hevc25`, `--si-hevc`, PAL-only modes, or `shutter-only`). Keep `--hevc25` for PAL 25p.
- **`--precap` Conflict Guard (R&D Only):** `--precap` (`precap_ui_c2_v1`) and `sleeper_pack_c2_v1` both modify `appFw.so:ld 0x5a595f4` (`Selection/Memo Shot` parent container), so `--precap` is refused unless `--no-sleepers` is also specified.

### Live In-Camera 5-Mode Open Gate Switcher (`--mode multi` — Wave 10, Zero-NVRAM)

- **Switch `Off 16:9` / `4K 3:2` / `5.7K 3:2` / `5.7K 2.4:1` / `6.9K 2.4:1` Directly In-Camera (Zero USB Re-Apply & Zero NVRAM Writes!):**
  - Load with `& $PY -B tools\apply_a7cii_suite.py --mode multi --go` (add `--pal` for 25p; boots immediately into **`4K 3:2`**).
  - Turn the mode dial to **STILLS** (`*get_sysmode() == 2` enforced — switching is safely blocked while in Movie mode), then switch via **`MENU -> Shooting -> Image Quality/Rec -> Open Gate`** (Wave 9 `0x02e1` ENTER-to-commit list screen — scrolling never live-commits!), **Stills Main 1 `(1,19)`**, **Stills Fn Menu**, or an assigned **Stills Custom Key** (lock-free RAM-only `og_get()` with 0 DMM/DMA, CAS-serialized `og_commit()` + 15× DMM unit `0x192` retry backoff, clean `CID 0x3975` caution, Stills leaf+row visibility, `dw[0..17]` Level 36 telemetry, and 100% volatile RAM-only with **0 NVRAM writes**; see [`WAVE6_OG_MENU_UX.md`](WAVE6_OG_MENU_UX.md)):
    1. **`Off (16:9)`** — bit-exact stock `3840×2160` + `1920×1080`
    2. **`4K 3:2`** — `3840×2560` + `1920×1280` (native in-camera playback + audio)
    3. **`5.7K 3:2`** — `5760×3840` + `1920×1280` (enable Proxy Recording ON for playback)
    4. **`5.7K 2.4:1`** — `5760×2400` + stock `1080p` (Wave 10; enable Proxy Recording ON for playback)
    5. **`6.9K 2.4:1`** — `6912×2880` + stock `1080p` (enable Proxy Recording ON for playback)
  - Bitrates are native in `--mode multi`: `Off`/`4K 3:2` use 4K Pro Bitrate `200M/280M/150M` + `33M` 10-bit HEVC Proxy, and the 5.7K/6.9K modes record the `100M/140M` settings at `300 Mbps` and `50M/60M` (PAL `45M/75M`) at `190 Mbps`. Use a V90-class card. Do **not** pass `--pro-bitrate` with `multi`; it is refused.
  - Turn back to **MOVIE** and press REC! No battery pull or USB cable required.
  - Under the hood, `og_menu[_pal]_c2_v1` (Level 37 anonymous `mmap` PIC block on dead donor leaf `didx=0x09a`) flips the `cpapp` mode register (`0x00115780`, followed immediately by mandatory `sen_control_cache_cp(1, 0x00115780, 64)` L1D+L2 invalidation), the `libmpr.so` `.bss` tail register (`+0x459f00`), `DrvParam` (`0x8c0` NTSC / `0x880` PAL) and `av-cam.bin` data descriptors. With `dsqmenu_c2_v2` (Wave 10) the De-Squeeze ratio lives in its own RW word, so Open Gate switches leave it untouched. There are **zero runtime executable code rewrites**, and any error triggers strict reverse-order rollback.
- **USB Re-Apply & Put-Back Prerequisite (IMPORTANT — all Wave 10 plans):**
  - The suite boots into **`Open Gate = 4K 3:2`**, **`De-Squeeze Display = Off`**, **`Film Roll = Stock Sony`**, **`Pano Crop = Off`** and **`Stills Film FX = Off`**. If any of these were changed in-camera, the live RAM bytes no longer match the post-apply state, so USB re-apply (`--go`) or USB Put-Back will safely refuse with an expected-byte mismatch (`NOT DONE`, zero writes performed).
  - **Before running USB re-apply or USB Put-Back:** turn the mode dial to **STILLS** and set `Open Gate = 4K 3:2`, `De-Squeeze Display = Off`, `Film Roll = Stock Sony`, `Pano Crop = Off`, `Stills Film FX = Off`, **or** simply pull the battery for 10–15 seconds to return RAM to 100% stock first.
- **Instant `16:9` at Any Time via Frame Rate:** In `--mode multi` and all Wave 3 Auto-Safe modes, switching **Rec Frame Rate** from `24p` (NTSC) / `25p` (PAL) to **`30p`/`60p`/`120p`** (NTSC) or **`50p`/`100p`** (PAL) also records clean stock `16:9` immediately.

---

## 8. Wave 10 Feature Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| De-Squeeze shows no change after loading | Wave 10 De-Squeeze defaults to **`Off`** (zero stretch) | `MENU -> Setup -> Display Option -> De-Squeeze Display` and pick `1.33x`…`2.0x` (or a `V` ratio). Works on EVF, LCD and HDMI in Stills & Movie. |
| AF / Tracking frames vanish while de-squeezed | Clear Image / Digital Zoom is active (`>1.0x`) | Return to `1.0x` zoom. Frames are shown at `1.0x` on all panels. |
| `Film Roll` greyed out or change refused | Recording is active, or you are in Playback | Stop recording or leave Playback, then change the roll. |
| Film Roll `FL2`/`FL3` looks not selectable | Suite loaded with `--no-fx3` | Reload without `--no-fx3` (or also pass `--no-film-rolls`). |
| `Pano Crop` greyed out | Movie mode or Playback | Stills only. Turn the dial to Stills. |
| Pano Crop has no effect | Aspect Ratio is `4:3` or `1:1`, or the file is RAW | Only `3:2` / `16:9` JPEGs are cropped. RAW `.ARW` keeps full sensor data by design. |
| `Stills Film FX` greyed out / no effect | Movie mode, or the image is not a baseline JPEG (RAW, other formats) | Stills only. Non-baseline streams are saved unchanged on purpose. |
| `Double Exp` second shot not blended | Mode switched away (disarms and frees the buffer) or resolution changed between shots | Stay in `Double Exp` and keep the same image size for both shots. |
| USB re-apply / Put-Back says `NOT DONE` | Live settings differ from the post-apply state | See the **USB Re-Apply & Put-Back Prerequisite** above, or battery-pull 10–15 s. |

**Read-only Level 36 telemetry** (0 writes). After `--go`, with the camera connected in Mass Storage mode, from the repo checkout (`A7CII_MOD_ROOT` = folder holding the kit + `unpacked_201`):

```powershell
$PY = $env:A7CII_PYTHON; Set-Location '<repo checkout>'
& $PY -B tools\apply_a7cii_suite.py --telemetry <design> --go        # add nothing for a dry run, or --selftest for the simulated camera
```

`<design>` is one of `og_menu_c2_v1`, `og_menu_pal_c2_v1`, `dsqmenu_c2_v2`, `film_rolls_c2_v1`, `xpan_stills_c2_v1`, `stills_fx_c2_v1`, `scope_osd_c2_v1`. `--telemetry` registers the pinned Wave 10 libraries (`CUSTOM_PINS`) and then runs the kit's read-only Level 36 check. Calling the kit's `c2_level_run.py` directly is refused, because its own pin list has no Wave 10 designs. Pins: [`WAVE10_FEATURES_AND_QEMU.md`](WAVE10_FEATURES_AND_QEMU.md#3-commands-powershell-from-mod_root).

**Host-side QEMU smoke test first.** Run `& $PY -B tools\qemu_smoke\run_wave10_smoke.py --mode multi` (or `--all-modes --strict-pins`) before any hardware session. A `SMOKE VERDICT: PASS` means every step applied, re-applied, committed every menu row, passed Level 36 and put back to byte-exact stock in emulation.
