# Sony ILCE-7CM2 (a7C II, Ver. 2.01) — Wave 5 Flagship Cinema Pro Gems Audit & `cinema_pro_pack_c2_v1`

- **Module:** `cinema_pro_pack_c2_v1` (Level 19 Apply / Level 20 Revert, `appFw.so` `PT_LOAD[0]` `MP_LM_ORDERED=1` + `PT_LOAD[1]` `MP_LD=1`)
- **Exclusive RX Cave:** `0x1657ae0..0x1657b20` (**`64 B`** used of `752 B` budget `0x1657ae0..0x1657dd0`, strictly before `.rela.plt` `0x1657de0`; `0 B` `.data`/`.bss`/`.rodata`, `0` `ADRP`, `0` `.rela.dyn`/`.rela.plt` overlaps across `974,404` relocations)
- **Header Counts:** `mp_lm = 63` (`4` guards + `59` writes), `mp_ld = 37` (`3` guards + `34` writes), `MP_MAX = 64`
- **Host Unit Tests (`test_cinema_pro_pack_v1.c`, `-O2 -Wall -Wextra -Werror`):** **`ALL 4446 CHECKS PASSED (0 failures)`**
- **Cross-Module Collision Audit:** **`0` collisions across ALL 13 active co-resident `appFw.so` + `expected_pb_*.h` modules** (`lcdcycle_c2_v1`, `shutter_dial_c2_v21`, `fx3_pack_c2_v2`, `big6_home_c2_v2`, `cineei_ui_c2_v4`, `main_control_c2_v1`, `sleeper_pack_c2_v1`, `battery_ui_c2_v1`, `big6_pro_c2_v1`, `precap_ui_c2_v1`, `expected_pb_dsqmenu_c2_v1.h`, `expected_pb_og_menu_c2_v1.h`, `expected_pb_og_menu_pal_c2_v1.h`) + `dsqmenu_c2_v1.json` + `DSQ_LD_RANGES`
- **Cross-Compiled `.so` Artifacts (byte-identical in BOTH `a7cii-open-gate-test` and `a7cii-open-gate-kit-v1` `helper_c2\`):**
  - `libJit_c2_level19_cinema_pro_pack_c2_v1.so`: **`27,064 B`** (`<= 65,520 B`), SHA-256: `2681bc251d1de7d406d7aeaec902fb6cad332a5ddc0d940f4550b529fc2a77e1`
  - `libJit_c2_level20_cinema_pro_pack_c2_v1.so`: **`27,016 B`** (`<= 65,520 B`), SHA-256: `d22c2c718d8e20c2216ed64416239b0af878aff80ba23f523850cfa2b96fd403`
- **Strict Licensing & Quality Policy:** ZERO commercial/paid upgrade licenses or DRM (`LICENSE_TYPE_*` strictly off-limits and excluded). ZERO dead stubs, ZERO identical jump-table aliases, ZERO duplicate menus, ZERO edits to Waves 1–4 modules or `apply_a7cii_suite.py`.

---

## 1. Priority 1–4 Honest Binary Verdicts (Unpacked Ver. 2.01 Firmware)

Every priority candidate from the Wave 5 brief was audited directly against unpacked Ver. 2.01 `appFw.so`, `cpapp-b.bin`, `av-cam.bin`, and `libmpr.so`:

| Priority / Topic | Verdict | Exact Binary Proof (Ver. 2.01) |
|---|---|---|
| **P1 — True `24.00p` DCI Cinema Frame Rate** | **STRICTLY EXCLUDED (`LICENSE_TYPE_DCI4K_24P`)** | `appFw.so` explicitly gates `24.00p` under commercial license `LICENSE_TYPE_DCI4K_24P` (`PRM_license_type_dci4k24p_available`, `VAL_HAITA_exposure_mode_rec_frame_rate_file_format_s_i_dci_4k_MOVIE_2400P_DCI4K`). Standard UHD/HD `Rec Frame Rate` leaves (`0x025..0x029`) have **0** `24.00p` rows; ONLY `0x02a` (`XAVC S-I DCI 4K`), `0x054` (`S&Q DCI 4K`), and `0x449` r13 (`24.00p 10bit` HDMI) carry `24.00p`. Zero analysis or modification performed. |
| **P2 — High-Frequency Anti-Flicker / `Var. Shutter` (`HIGH_RES_SS`) in Movie Mode** | **ALREADY 100% STOCK** | `MID 0x14b` (`Var. Shutter`, `vis9=1`, Fn `T0/G6 #5` `c9=(1,1,0)`), `MID 0x14c` (`Var. Shutter Set.`, `vis9=1`, CK `T0/G6 #6` `c9=Still+Movie`), `MID 0x4f3` (`Var. Shutter Select`, `vis9=1`, Still+Movie CK), and `MID 0x4f4` (`Anti-flicker Tv Scan`, `vis9=1`, Still+Movie CK) are **all enabled out-of-the-box in Movie mode** on Ver. 2.01! *(Enable `Var. Shutter` + `Anti-flicker Tv Scan` directly in the stock Movie menu for indoor 60Hz LED banding.)* `MID 0x14a` (`Anti-flicker Shoot.`) is Stills-only across all Sony models (`c0=c2=c3=c5=c9=(1,0,0)`). |
| **P3 — Aspect Markers / Safety Zone / Center Marker / Guideframe** | **ALREADY 100% STOCK** *(+ `16:9` already in `sleeper_pack_c2_v1`)* | `0x192` (`Marker Display`), `0x193` (`Center Marker`), `0x194` (`Aspect Marker`: 14 stock ratios + Row 8 `16:9` already unlocked in `sleeper_pack_c2_v1`), `0x195` (`Safety Zone: Off / 80% / 90%`), `0x196` (`Guideframe`), Stills `0x18f..0x191` (with 0–15 shading), Playback `0x257..0x258`, and CK `0x514`/`0x58d`/`0x58e` are all stock `vis9=1`. Zero `dual_aspect` / `Aspect Marker 2` / extra Safety Zone rows exist in `appFw.so`. Custom Grid Lines 1–4 are excluded (`LICENSE_TYPE_GRIDLINE`). |
| **P4 — Cinema/Workflow Stock Check** | **ALREADY 100% STOCK** | `Breathing Comp.` (`0x0bb`), `Release w/o Lens/Card` (`0x146`/`0x147`), `Audio Rec Level` (`0x14e`, also on stock Custom Dial), `Auto Framing` (`0x19d`), `Focus Map` (`0x213`/`0x558`), `Shot Mark 1/2` (`0x50b/50c/577/578`), `Auto Power OFF Temp.` (`0x433`), `Emphasized REC Display` (`0x18e`), `TC/UB` full suite (`0x15a..0x15f`, `0x44d`), `Bright Monitoring` (`0x513` Still CK — Stills-only across all models), `Clip Flag OK/NG/KEEP` (`0x236`/`0x504..0x50a`), `Bulb Timer` (`0x1ac`), `Focus Bracket` (`0x121/122`), `Sbj Recog Frm Disp.` Still (`0x20d`) & Movie (`0x20e`). User LUT slots are fixed at 16 (`r3..r18`), and firmware has no 4K or 4:2:2 Proxy rows. |

---

## 2. What `cinema_pro_pack_c2_v1` Unlocks (11 Live-Verified Gem Groups, Zero License, Zero Collision)

### A. Core Cinema, Playback Fn & Control Gems

| # | Feature | Exact `appFw.so` Sites | Live Consumer / Event Proof (Ver. 2.01) | Collision Exclusion Notes |
|---:|---|---|---|---|
| **1** | **Cinema Clip Naming Master Switch (`File Name Format: Cam ID + Reel#`)** | `MP_LD`: `MID 0x0d9` Row 1 (`0x5a4718a`: `0x0000 -> 0x0001`). `MP_LM`: `HAITA[0x05ae]` `tbl[1]` @ `0x4b2df21` (`00 -> 01`, `cnt=5`, stock `01 00 01 01 01`). | Live branch @ `0x2deeca0`: `bl #0x28678c4; ldr w0, [x0]; cmp w0, #1; b.eq #0x2def174` (**38 live sequence callers**). Completes `fx3_pack_c2_v2` (`0x0da..0x0dd` + `0x426`) which unlocked the Cam ID / Reel# settings but missed the Row 1 selector! | **NEVER touches `0x28678e8`** (`fx3_pack_c2_v2` hooks `0x0d9` `st_acc` `ret`!). |
| **2** | **Full Customizable 12-Slot Playback Function (`Fn`) Menu** | `MP_LD`: parent container `0x5aaedd0` (`'\ue804Fn Menu Settings'`, col9 @ `+0x4c = 0x5aaee1c`, cb `0x1bf20e0 -> mov w0,#1; ret`) + 12 leaves `0x3a2..0x3ad` (`Upper 1..6` `0x5ad01f0..0x5ad05b0` + `Lower 1..6` `0x5acfd70..0x5ad0130`, `+0x3e`). `MP_LM`: CK `0x594` (`T4/G0 #10` @ `0x3ea30c6` -> `CK_PB_KEYS`) + **25 hidden native-icon `vis9=1` Playback Fn Menu items** (`+0x21`, 0 count bumps!). | `0x594` `ev=0x021f000d` has **142 live handler hits** in `0x50d0000..0x51a6d00`, `scr1=0xca`, FX2 `c0 = 00*12 + 01 01` (`CK_PB_KEYS`, assignable onto stock `vis9=1` Playback `Fn/Send` `0x384`, `C1`, `C2`, `MOVIE`, `Focus Hold`). All 25 PB Fn items verified `vis9=1`, sibling-backed, live callbacks (e.g. `0x57e` PB Fn uses `0x1bf0190 -> 0x28a8fcc` + `scr1=0x31c`, 4 live callers). Pairs with `big6_pro_c2_v1`'s 5 Playback Fn items (`Display LUT`, `Gamma Display Assist`, `TC/UB Disp`, `Select Finder/Monitor`, `Monitor Flip Direction`) for a complete 12-tile cinema review grid! | 100% disjoint from `big6_pro_c2_v1` (`T4/G0 #5` `0x3ea2b76`, `T4/G4 #4..#6`, `T4/G2 #4..#5`). |
| **3** | **Movie Flexible Exposure 1-Button Custom Keys (`Av`, `Tv`, `ISO` Auto/Manual)** | `MP_LM`: `T1/G0 #10` `0x1b9` (`0x3e54d2a`), `#12` `0x1ba` (`0x3e54f4a`), `#14` `0x1bb` (`0x3e5516a`) -> `CK_MOVIE_KEYS` (`bytes 6,7,11`). | `vis9=1`; `ev=0x021a0018`, `0x021a001a`, `0x021a001c` — **34 live hits each**! Stock a7C II only exposes Long-Press variants (`0x520..0x522`), hiding single-press switches. | Strictly disjoint from `main_control_c2_v1` (`#7`, `#9`, `#24`, count `0x3e54204`). |
| **4** | **Continuous Shooting Speed Boost 1-Button Custom Keys (`Hold` & `Toggle`)** | `MP_LM`: `T0/G4 #9` `0x582` (`0x3e42216` -> `CK_STILL_HOLD_KEYS`) & `#11` `0x584` (`0x3e42436` -> `CK_STILL_KEYS`). | Completes `fx3_pack_c2_v2`'s `0x117`/`0x59d` Speed Boost unlock! `0x582` `ev=0x02170003` (**31 hits**), `0x584` `ev=0x021a006c` (**32 hits**). | Explicitly excludes dead duplicate slots `0x583` (`0` hits) & `0x585` (`0` hits). |
| **5** | **Flagship Cinema Monitoring, AF, S&Q & Workflow CKs / Fn Menu / Custom Dial** | `MP_LM` (0 count bumps): `0x572` Monitor Brightness CK (`0x3eabb22`, Still+Movie), `0x571` Switch Monitor Flip Disp CK (`0x3eabc32`, Still+Movie+PB), `0x53d` Tracking On Hold CK (`0x3e706da`, Still Hold), `0x554` Sbj Recog Frm Disp. CK (`0x3e728e6`, Still+Movie), `0x567` Follow Custom (Movie) CK (`0x3ea2ea6`) + `0x597` Follow Movie Fnct Menu Still Fn (`0x3e2f71b`), `0x4e1` S&Q Rec Frame Rate + `0x056` S&Q Frame Rate Movie Fn (`0x3e1a4bc`/`0x3e1a4fc`) & Movie CKs (`0x3e3ae16`/`0x3e3af26`), `0x233` Protect PB CK (`0x3ec0402`), **`0x1cc` Flash Comp. Custom Dial** (`0x3e127b9` -> `[1,1,1,0,0]`). | `0x572` `ev=0x02160072` (**34 hits**), `0x571` `ev=0x021b0002` (**37 hits**), `0x53d` `ev=0x02170014` (**34 hits**), `0x554` `ev=0x021a002a` (**39 hits**), `0x4e1`/`0x056` (`ev=0x0216000c/0e` live), `0x233` (`ev=0x02220002`, **25 hits**), `0x567` FX2 `c0 = 010101000101...`, `0x1cc` FX2 `c0 = [1,1,1,0,0]`. (`0x57e` CK excluded: `ev=0x0222000a` has `0` table hits.) | 100% disjoint from `main_control_c2_v1`, `big6_pro_c2_v1`, `dsqmenu_c2_v1`. |

### B. Live-Verified Hardware/UI Sleepers (6 PASS, `64 B` Exclusive RX Cave `0x1657ae0..0x1657b20`)

Every sleeper below passed fail-closed Ver. 2.01 disassembly, jump-table distinctness, calibrated `0x36e81cc` IPC stub detection, HAITA table resolution, `st_acc` BSS-span validation, and `0x80`-byte `0xA5` canary stub simulation:

| # | Sleeper Feature | `MP_LD` + `HAITA` Sites | RX Cave Stub (`0x1657ae0..0x1657b20`) | Live Consumer Proof (Ver. 2.01) |
|---:|---|---|---|---|
| **6** | **Secondary / My Image Style Creative Look: `FL2` & `FL3` (`MID 0x5f2`)** | Rows 7 & 8 (`en=7, 8`) + `HAITA[0x0880]` `tbl[7..8]` @ `0x4b32bff..0x4b32c00` (`00 00 -> 01 01`). | `CreativeLook2_FL2_FL3`: `0x286dc44 -> 0x1657ae0` (`8 B`, `sp=0x28`): `strh wzr, [x0, #0x1c]; ret` | Jump table `0x4c2a218` (`base=0x310f4a8`) routes `en=7 -> 0x310f5a0` (`mov w0, #0x11`) & `en=8 -> 0x310f5a8` (`mov w0, #0x12`), both distinct from stock rows and error `0x310f5d0`. |
| **7** | **Viewfinder Magnification: `Standard / Zoom Out` (`MID 0x414`) — Menu + Fn ONLY** | Leaf `0x414` + rows 0/1 + Still/Movie Fn `T4/G2 #1` (`0x3e303f3`: `00 00 -> 01 01`). **NEVER touches CK `0x3ea9ef4`** (`dsqmenu_c2_v1`!). | `VFMagnifi`: `0x286ca24 -> 0x1657ae8` (`12 B`, `sp=0x18`): `strh wzr, [x0, #0x14]; strb wzr, [x0, #0x16]; ret` | `0x2d9a328` (Std `0`) vs `0x2d9a390` (Zoom Out `1`) both write live `prop 0x1a65` (`0x2887cb0`/`0x2887cc4`, 11 callers) + `cpapp-b.bin` live `VF_MAG` (3 hits) / `MAGNIFI` (5 hits). |
| **8** | **Touch Sensitivity: `Sensitive / Standard` (`MID 0x400`)** | Leaf `0x400` + rows 0/1 (`en=0, 1`). | `TouchSensitivity`: `0x286c4fc -> 0x1657af4` (`12 B`, `sp=0x18`): `strh wzr, [x0, #0x14]; strb wzr, [x0, #0x16]; ret` | `0x2dfe918 -> 0x36e901c(cmd=0xc9) -> 0x36e81cc(0xc9) @ 0x36e8b34` returns live **`0x08821491`** (4/4 calibrated against `0x90/0xc1/0xdd` live `0x0882xxxx` & `0xbf` ProductSC `0x7fffffff` stub!). |
| **9** | **Enlarge Menu Screen on Custom Button 2 (`MID 0x408` Row 2)** | Row 2 (`en=2`) + `HAITA[0x07d5]` `tbl[2]` @ `0x4b2e5a2` (`00 -> 01`). | `EnlargeMenu_C2`: `0x286c894 -> 0x1657b00` (`8 B`, `sp=0x20`): `strb wzr, [x0, #0x17]; ret` | Live C2 handler @ `0x1b14c64` (`bl #0x286c870; ldr w23, [x0]; cmp w23, #2; b #0x1b14c1c`, verified across 22 callers; identical dispatch to stock C1 @ `0x1b14c08`, opens `scr 0x35c`). |
| **10** | **Monitor Low Bright (`MID 0x429`, 9 auto-dim LCD timers)** | Leaf `0x429` + 9 unique timer rows (`en=0..8`). | `MonLowBright`: `0x286cccc -> 0x1657b08` (`16 B`, `sp=0x20`): `str wzr, [x0, #0x14]; str wzr, [x0, #0x18]; strh wzr, [x0, #0x1c]; ret` | Live consumers `0x310f94c` & `0x31c7d50` store `0x429` into separate struct fields (`[x19, #0x14]` / `[x19, #0x2c]`) alongside `0x42b` (`Auto Monitor OFF`). |
| **11** | **Select Finder/Monitor: `Auto: 2` (`MID 0x40e` Row 2 — Disable EVF Eye Sensor When LCD Open!)** | Row 2 (`en=2`, `0x59f8592`) + `HAITA[0x07d9]` `tbl[2]` @ `0x4b2caba` (`00 -> 01`). *(Row 1 `Auto: 1` strictly skipped — identical to stock `Auto`!)* | `FinderMon_Auto2`: `0x286c934 -> 0x1657b18` (`8 B`, `sp=0x20`): `strb wzr, [x0, #0x17]; ret` | Jump table `0x4b8a944` (`base=0x2d9ab24`) routes `en=2 -> 0x2d9ab90`, setting live `prop 0x1a6f` (`0x2887e40`/`0x2887e54`, 10 callers) to `2` (distinct from stock `en=0/1 -> 0x2d9ab24` = `0` and `Manual` = `1`). |

---

## 3. Confirmed No-Ops, Stubs, Duplicates & Hardware-Absent Candidates (Strictly Excluded)

| Candidate | MID(s) | Exclusion Reason & Hard Binary Proof |
|---|---|---|
| **Product Showcase Set** | `0x197`, `0x515` | Calls OSD IPC `cmd 0xbf` (`0x2dfebd8 -> 0x36e9048`), which maps via `0x36e81cc` to **`0x7fffffff` no-op stub**. |
| **Monitor Flip Direction: `Mirror Flip` (`en=4..6`)** | `0x417` r4/r5/r6 | Jump table `0x4b8a9b0` (`base=0x2d9d498`) maps `en=4 -> 0x2d9d4f8`, `en=5 -> 0x2d9d528`, `en=6 -> 0x2d9d554` — **identical** to stock `en=1/2/3`! Caught & rejected by live fail-closed gate. |
| **Select Finder/Monitor: `Auto: 1`** | `0x40e` r1 (`0x59f84da`) | Jump table `0x4b8a944` maps `en=1` identically to stock `en=0` (`0x2d9ab24 -> prop 0x1a6f = 0`). *(Only `Auto: 2` r2 is distinct and included!)* |
| **Sbj Recog Frm Disp. Combined Leaf** | `0x20c` | Stock Ver. 2.01 already shows separate Still (`0x20d`) & Movie (`0x20e`) `Sbj Recog Frm Disp.` leaves (`vis9=1`); `0x554` 1-button Custom Key is included instead. |
| **FTP Protected Trans. Custom Key** | `0x57e` CK (`0x3e8e076`) | `ev=0x0222000a` has **0** event-table hits in `0x50d0000..0x51a6d00`. *(Playback Fn Menu item `0x57e` IS live via `0x1bf0190 -> 0x28a8fcc` + `scr1=0x31c` and is included!)* |
| **TC/UB Disp. Setting: `Duration`** | `0x41d` r1 | Row 1 has `en = 0`, identical to stock Row 0 (`Counter`, `en = 0`) — pure label alias, not a distinct display mode. |
| **Finder Frame Rate: `Higher` (240Hz)** | `0x416` r2 | `0x2d9a664` routes `w19 == 1` (`High`) and `w19 == 2` (`Higher`) identically to `0x2d9a778` (120Hz EVF panel ceiling). |
| **Display Quality / Finder Frame Rate in Movie** | `0x415`, `0x416` | Stills-only across all Sony models (`c0=c2=c3=c5=c9=(1,0,0)`). |
| **Custom Focus Area `1..3` / `Spot: XS` / `Spot: XL`** | `0x1fb` r5, `0x1fc`, `0x5a4` | `appFw 0x3529a4c` jump table `0x4c7cfcc` routes `case 5` directly to error handler `0x3529d00`, and `case 3` (`0x3529b70`) asserts on `w1 > 2`. |
| **Step Zoom & `0x5fc` Cinema Shutter Speeds** | `0x16d`/`0x4fd`, `0x5fc` | `0x16d` and `0x5fc` both have **0** sequence callers and **0** IPC callers (`st[seq=0, ipc=0] val[seq=0, ipc=0]`). |
| **Speed Boost Duplicate Custom Key Slots** | `0x583`, `0x585` | `ev=0x02170004` (`0x583`) and `ev=0x021a006d` (`0x585`) have **0** event-table hits (only `0x582` and `0x584` are live!). |
| **REC Lamp / Fan Control** | `0x454`, `0x455` | Hardware absent on ILCE-7CM2 (no front/rear tally LED, passively cooled). |
| **Duplicate / Redundant Menu Leaves** | `0x142`, `0x434`, `0x3e0`, `0x152..155`, `0x43c` r5, `0x41f` r1 | Stock a7C II already displays `0x141` (`Shutter Type`), `0x436` (`Volume Settings`), `0x3e1` (`Dial / Wheel Lock`; no joystick on body), `0x150` (`Wind Noise Reduct.`), and `0x43c` r4 (`PC Remote`). `0x41f` r1 is `S-Log2` (absent on a7C II). |
| **Picture Profile `PP7/PP8/PP9` & `Cinematic Vlog`** | `0x1e3` r7–9, `0x19a` | `S-Log2` string absent in `appFw.so` (blank Gamma label risk in PP7–9); `Cinematic Vlog` forces 2.35:1 letterbox/overrides that conflict with Open Gate & Cine EI. |

---

## 4. Reproducible Build, Test & Verification Command

Set `A7CII_MOD_ROOT` to your local workspace containing the unpacked Ver. 2.01 firmware and helper kit, then run:

```bash
A7CII_MOD_ROOT=/path/to/your-workspace python -B tools/builders/build_cinema_pro_pack_v1.py
```

This single deterministic command verifies Ver. 2.01 stock bytes, calibrates `st_acc`/HAITA/events/`0x36e81cc`, simulates all 6 cave stubs (`0x1657ae0..0x1657b20`), audits `0` `.rela.dyn`/`.rela.plt` overlaps and `0` cross-module collisions across all 13 active co-resident modules, generates `helper\expected_mp_cinema_pro_pack_c2_v1.h`, runs `test_cinema_pro_pack_v1.c` (`4,446/4,446` checks PASS with `-O2 -Wall -Wextra -Werror`), cross-compiles freestanding AArch64 L19 & L20 `.so`s (`27,064 B` / `27,016 B`), and copies byte-identical `.so` files to BOTH `a7cii-open-gate-test` and `a7cii-open-gate-kit-v1` `helper_c2\`.
