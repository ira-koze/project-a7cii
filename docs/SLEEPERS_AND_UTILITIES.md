# Verified Sleepers, Battery UI Fix & Fn / Custom Key Map

All features documented here are **100% non-licensed** (zero commercial `LICENSE_TYPE_*` / DRM items), verified via offline disassembly to have real live execution paths in ILCE-7CM2 Ver. `2.01` `appFw.so` and/or `cpapp-b.bin`, and built with zero `.rela.dyn` ASLR overlaps and zero BSS overflows.

---

## 1. Verified Non-Licensed Sleepers (`sleeper_pack_c2_v1`)

Built by [`tools/builders/build_sleeper_pack_v1.py`](../tools/builders/build_sleeper_pack_v1.py) (Level 19/20, `appFw.so` RX cave `0x1657600..0x16576b0`, `176 B`, `16` `wzr`-only `st_accessor` stubs, `4` HAITA `.rodata` unlocks, `78` `MP_LD` visibility flags, `0 B` `.data`/`.bss`).

| # | Feature | Menu ID(s) | `st_accessor` `ret` (`span`) | HAITA / Backend Proof | Camera Menu Path & Benefit |
| ---: | --- | --- | --- | --- | --- |
| 1 | **Movie Aspect Marker: `16:9`** | `MID 0x194` r8 | `0x2868b80` (`0x28`) | `HAITA[0x0625]` `0x4b2f9f8`; maps via `0x4b92a30` → `wire_code = 15` → OSD IPC `0x90` | `Shooting -> Marker Display -> Aspect Marker -> 16:9` — exact **16:9 framing guide inside 3:2 Open Gate**! |
| 2 | **Preset Focus / Zoom + Lens Function Ring (`Preset Focus`)** | `MID 0x1f3`, `MID 0x3df` r2, `MID 0x58f..0x593` | `0x286c484` (`0x20`) | `HAITA[0x07bb]` `0x4b2c3ea`; live `PID 0x414e` (`appFw 0x3539458` → `cpapp 0x8db4c1`, 12+ lens-control sites) | `Focus -> AF/MF -> Preset Focus/Zoom` + `Setup -> Operation Customize -> Function Ring(Lens)`. Store & recall 5 repeatable focus/zoom marks via Custom Keys `1..5` (short = recall, 1s hold = register). |
| 3 | **Face Memory & Regist. Faces Priority** | `MID 0x20f`, `MID 0x211` | `0x2869c60` (`0x18`), `0x2869cb0` (`0x18`) | Live `PID 0x40ec` (`cpapp 0x35927d`) + `PID 0x408c` (`0x357f39`) + full `RegistFaceJudger` engine (`0x2c2662`) | `Focus -> Subject Recognition -> Face Memory` / `Regist. Faces Priority`. Register priority subjects for AF tracking in crowds. |
| 4 | **WB Capt. Frame Size (`Large / Medium / Small`)** | `MID 0x1df` | `0x2869620` (`0x18`) | Live `PID 0x4106` (`appFw 0x353fa5c` → `cpapp 0x8db43f` `FW: PID_SET_CUSTOM_WB_AREA`) | `Exposure/Color -> White Balance -> WB Capt. Frame Size`. Shrink Custom WB box to match small color checkers / grey cards. |
| 5 | **Audio Signals (`On: w/o shutter`, `On: shutter only`)** | `MID 0x438` r2, r3 | `0x286ce0c` (`0x20`) | `HAITA[0x07f8]` `0x4b2c2f1` (2 B) | `Setup -> Sound Option -> Audio signals`. Silence AF confirmation beeps while keeping shutter feedback (or vice versa). |
| 6 | **Audio Signal Volume (`0..5`)** | `MID 0x43b` | `0x286ce5c` (`0x20`) | Live `BKID 0x02cf12c3`, `view_audio_signals_volume_guage`, `scr7269_0001` (`0xf5`) | `Setup -> Sound Option -> Audio signals (Volume)`. 6-step volume control (`0..5`) instead of loud On/Off. |
| 7 | **Vertical Display (`On / Off`)** | `MID 0x418` | `0x286cac4` (`0x18`) | Live `BKID 0x02cf1906`, `set_vertical_display` (`0x20412c8`) | `Setup -> Finder/Monitor -> Vertical Display`. Rotates shooting HUD cleanly for 9:16 vertical rigging. |
| 8 | **Monitor Off dur REC (`On / Off`)** | `MID 0x18d` | `0x2868a68` (`0x18`) | Live consumer `0x2e3a3b8` | `Shooting -> Shooting Display -> Monitor Off dur REC`. Turns LCD off during long Open Gate takes to cut heat & power draw. |
| 9 | **Power OFF w/ Monitor** | `MID 0x432` | `0x286cd6c` (`0x18`) | Live consumer `0x31105b0` (`Power OFF` / `Not Power OFF`) | `Setup -> Power Setting Option -> Power OFF w/ Monitor`. Closing the vari-angle LCD powers down the camera automatically. |
| 10 | **Shoot. Timing Display (`Type 1..6 / Off`)** | `MID 0x423` | `0x286cbdc` (`0x20`) | Live `BKID 0x02cf0483`, `set_shoot_timing_display_seq` | `Shooting -> Shooting Display -> Shoot. Timing Display`. Visual frame-capture indicator when shooting Silent e-Shutter stills. |
| 11 | **Top Image (`Divider Frame / Rating 1..5`)** | `MID 0x1a6` + parent `0x5a595f4` | `0x2868dd8` (`0x28`) | Live IPC `0x34a7758` | `Shooting -> Selection/Memo Shot -> Top Image`. Auto-inserts a divider frame or star rating at the start of each burst. |
| 12 | **Reset EV Comp. (`Maintain / Reset`)** | `MID 0x1bf` | `0x2869170` (`0x18`) | Live `appFw` exposure comp reset controller | `Exposure/Color -> Exposure Comp. -> Reset EV Comp.` Automatically resets EV comp on power cycle or mode change. |
| 13 | **Auto Monitor OFF Extra Timers** | `MID 0x42b` r4, 5, 7..11 | `0x286ccf4` (`0x28`) | `HAITA[0x07f1]` `0x4b303a5` (7 B); live timers `0x310f958`/`0x31c7d5c` | `Setup -> Power Setting Option -> Auto Monitor OFF`. Adds `15s`, `30s`, `2m`, `3m`, `5m`, `10m`, and `30m` presets. |
| 14 | **Drive Mode Limit** | `MID 0x10d` | Leaf `0x5a18b90` | 12 live `BKIDs` (`0x02cf13f8+`) | `Shooting -> Drive Mode -> Drive Mode Limit`. Hide unused drive modes from the Drive Mode picker. |
| 15 | **Image Index (`25 Images` 5×5 & `12 Images` 4×3)** | `MID 0x251` r1, r2 | `0x286a4f8` (`0x20`) | Live playback grid layout handler | `Playback -> Playback Option -> Image Index`. Enables denser 12-up and 25-up thumbnail grids alongside stock 9-up. |
| 16 | **Touch Operation: `On: Playback Only`** | `MID 0x3e2` r1 | `0x286c4d4` (`0x18`) | Live touch-dispatch checks on `en == 1` | `Setup -> Touch Operation -> Touch Operation`. Disables accidental shooting touch while keeping full touch playback/pinch-zoom! |

---

## 2. Third-Party Battery `%` Display Restore & Caution Suppression (`battery_ui_c2_v1`)

Built by [`tools/builders/build_battery_ui_v1.py`](../tools/builders/build_battery_ui_v1.py) (Level 19/20, **16 instructions = `64 B`**, **`0 B` RX cave**, **`0 B` `.data`/`.bss`**, `0` `.rela.dyn` overlaps).

### Strict Hardware Safety Boundary
- **Pure UI-display & caution-popup patch in `appFw.so` ONLY.**
- **ZERO modification** to battery authentication handshake, USB-C PD / in-body charging circuitry, NTC thermal sensors, current limits, or low-voltage cutoff!
- Restores the real remaining percentage (`XX%` instead of `--%`) on third-party NP-FZ100 batteries that already report charge telemetry over the battery bus, and suppresses the repetitive `0x450` warning popup on power-on/swap.

### Verified Patch Sites (`appFw.so`)

| Group | Addresses & Stock → Patched Instruction | Purpose |
| --- | --- | --- |
| **Using-Battery `%` (`0x23a3240`)** | `0x23a327c`: `ldrb w21, [x3, #0x1a0]` → `mov w21, #0`<br>`0x23a330c`: `ldrb w21, [x20, #0x48]` → `mov w21, #0` | Stops UI from blanking primary battery `%` to `--%` when non-genuine flag is set (`show_pct` still depends on `pct > 0`). |
| **Sub-Battery `%` (`0x23a3604`)** | `0x23a3638`: `ldrb w22, [x3, #0x1a0]` → `mov w22, #0`<br>`0x23a36a4`: `ldrb w22, [x20, #0x48]` → `mov w22, #0` | Same display restore for sub-battery slot (note `w22` on a7C II). |
| **Summary `%` (`0x23a3ae4..0x23a3dc4`)** | `0x23a3ae4`, `0x23a3aec`, `0x23a3b08`, `0x23a3b10` (`w1`), `0x23a3be0`, `0x23a3c44`, `0x23a3db4`, `0x23a3dc4`: `ldrb w0/w1, [x20, #0x48/#0xb0]` → `mov w0/w1, #0` | Preserves real percentage in combined status/summary screens instead of overwriting with `-1`. |
| **`0x450` Caution Nag (`4` callers of `0x2862f80`)** | `0x1b07660` (`w0`), `0x1b076d4` (`w0`), `0x206153c` (`w23`), `0x2061a4c` (`w28`): `ldrb wX, [x0]` → `mov wX, #1` | Skips the non-genuine `0x450` caution dialog across using, sub, and both startup paths. |

---

## 3. Complete Fn Menu & Custom Key Assignment Table

Combined across `main_control_c2_v1`, `big6_pro_c2_v1`, and `dsqmenu_c2_v1` (all group counts strictly `<= 26`, every newly appended Fn item wired with a real native Sony icon and shooting-layer `0xd4` / `0x158` picker, and every Custom Key verified against live shooting-screen dispatch tables):

### Movie / Still / Playback Fn Menu Additions (`0x3e1a1c0`)

| Fn Menu Group | Added / Unhidden Item | `didx` | Still | Movie | Playback | Owner Module |
| --- | --- | --- | :---: | :---: | :---: | --- |
| **Shooting Display (`T0/G10`)** | `Monitor Off dur REC` | `0x18d` | — | Yes | — | `big6_pro_c2_v1` |
| **Shooting Display (`T0/G10`)** | `Shoot. Timing Display` | `0x423` | Yes | — | — | `big6_pro_c2_v1` |
| **Marker Display (`T0/G11`)** | `Aspect Marker` *(incl. `16:9`)* | `0x194` | — | Yes | — | `big6_pro_c2_v1` |
| **Exposure (`T1/G0`)** | `ISO/EI` | `0x51e` | — | Yes | — | `main_control_c2_v1` |
| **Exposure (`T1/G0`)** | `Base ISO` | `0x1b3` | — | Yes | — | `main_control_c2_v1` |
| **Exposure (`T1/G0`)** | `Shutter Mode` *(Speed ↔ Angle)* | `0x1a8` | — | Yes | — | `main_control_c2_v1` |
| **White Balance (`T1/G4`)** | `WB Capt. Frame Size` | `0x1df` | Yes | Yes | — | `big6_pro_c2_v1` |
| **Color/Tone (`T1/G5`)** | `Log Shooting` | `0x09c` | — | Yes | — | `main_control_c2_v1` |
| **Color/Tone (`T1/G5`)** | `Embed LUT File` | `0x09e` | — | Yes | — | `main_control_c2_v1` |
| **AF/MF (`T2/G0`)** | `Preset Focus/Zoom` (`scr0=0x158`) | `0x1f3` | Yes | Yes | — | `big6_pro_c2_v1` |
| **Subject Recog. (`T2/G2`)** | `Regist. Faces Priority` | `0x211` | Yes | Yes | — | `big6_pro_c2_v1` |
| **Finder/Monitor (`T4/G2`)** | `Select Finder/Monitor` | `0x40e` | Yes | Yes | Yes | `big6_pro_c2_v1` |
| **Finder/Monitor (`T4/G2`)** | `Monitor Flip Direction` | `0x417` | Yes | Yes | Yes | `big6_pro_c2_v1` |
| **Finder/Monitor (`T4/G2`)** | `Vertical Display` | `0x418` | Yes | Yes | — | `big6_pro_c2_v1` |
| **Display Option (`T4/G4`)** | `TC/UB Disp. Setting` | `0x41d` | Yes | Yes | Yes | `big6_pro_c2_v1` |
| **Display Option (`T4/G4`)** | `Gamma Display Assist` | `0x41e` | *(stock)* | *(stock)* | Yes | `big6_pro_c2_v1` |
| **Display Option (`T4/G4`)** | `Display LUT` | `0x420` | *(stock)* | *(stock)* | Yes | `big6_pro_c2_v1` |
| **Display Option (`T4/G4`)** | `De-Squeeze Display` | `0x421` | Yes | Yes | — | `main_control_c2_v1` |
| **Sound Option (`T4/G5`)** | `Audio Signal Volume` (`scr0=0xf5`) | `0x43b` | Yes | Yes | — | `big6_pro_c2_v1` |

### Custom Key (`0x3e3a0b8`) & Custom Dial (`0x3e11048`) Additions

| Category | Custom Key / Dial Item | `didx` | Assignable Modes | Owner Module |
| --- | --- | --- | --- | --- |
| **Exposure (`T1/G0`)** | `Shutter Mode` *(Speed ↔ Angle)* | `0x1a8` | Movie Custom Keys | `main_control_c2_v1` |
| **Exposure (`T1/G0`)** | `Base ISO Switch` *(1-click `800 ↔ 3200`)* | `0x51f` | Movie Custom Keys | `main_control_c2_v1` |
| **Exposure (`T1/G0`)** | `ISO/EI` | `0x51e` | Movie Custom Keys + Front/Rear/Wheel Dials | `main_control_c2_v1` |
| **AF/MF (`T2/G0`)** | `Preset Focus/Zoom 1..5` | `0x58f..0x593` | Still + Movie Custom Keys & Lens Hold Buttons | `big6_pro_c2_v1` |
| **Operation (`T4/G0`)** | `HOME` *(1-button Big6 Home toggle)* | `0x564` | All Movie Custom Keys | `big6_pro_c2_v1` |
| **Display Option (`T4/G6`)** | `De-Squeeze Display` | `0x421` | Still + Movie Custom Keys | `dsqmenu_c2_v1` |
| **Sound Option (`T4/G7`)** | `Audio Signal Volume` | `0x43b` | Still + Movie Custom Keys | `big6_pro_c2_v1` |

---

## 4. Already 100% Stock in Ver. `2.01` (No Mod Needed!)

A full sweep of all `1,412` non-licensed leaves confirmed that many commonly requested features are **already enabled (`vis=1`) in stock ILCE-7CM2 Ver. `2.01`**:

- **Direct RTMP / RTMPS / SRT Network Streaming** (`MID 0x2d3..0x2df`, parent `0x5aa8c90`, full `librtmp` / `libsrt` / GStreamer stack shipped).
- **Dynamic Active SteadyShot**, **Framing Stabilizer**, and **Auto Framing** (`MID 0x162`, `0x167`, `0x19d..0x1a0`, live `PID 0x40cb`).
- **Cinema Aspect Markers (14 ratios incl. `2.39:1` & `9:16`)** and **Stills Aspect Marker + Shading Mask (`0..15`)** (`MID 0x18f..0x196`).
- **Timecode / User Bits & HDMI TC Output** (`MID 0x15a..0x15f`, `0x44d`).
- **Bulb Timer** (`MID 0x1ac`), **Bright Monitoring** (`MID 0x513`), **Hi-Res Variable Shutter** (`MID 0x14b/14c`), **Focus Bracket** (`MID 0x121/122`), **Clip Flags `OK/NG/KEEP`** (`MID 0x236`), **Emphasized REC Display** (`MID 0x18e`), **Auto Power OFF Temp: High** (`MID 0x433`), **4K Time-Lapse Movie** (`PID 0x4174`), and **HDMI 4K 10-bit Output** (`MID 0x449`).
