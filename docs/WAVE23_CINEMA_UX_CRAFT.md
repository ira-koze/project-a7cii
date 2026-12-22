# Wave 23 — "Never Lost" Cinema UX & Visual Craft Architecture

**Target Camera:** Sony ILCE-7CM2 (a7C II, Ver. `2.01`, `appFw.so` SHA-256 `2ea02f7e…df539b`, `cpapp-b.bin` SHA-256 `f5a47758…56a1428`)  
**Suite Scope:** 100% Volatile RAM-Only Cinema Lab Pro Suite (Waves 1–22, Levels 36/37/38)  
**Safety Invariants:** **0** paid Sony commercial licenses (`LICENSE_TYPE_*`, 4K 120p, DCI 4K 24p untouched), **0** NAND/NVRAM writes (`Backup_write`, `/usr/data/lut` untouched), **0 B** new `appFw.so` RX cave, **0** ARMv8.1 LSE, **0** ADRP.

> **Visual Proof & Automated Safe-Zone Verification:**  
> All pixel geometry, 64-glyph rendering, multi-overlay stacking, EVF scaling, and Playback hygiene in this specification are verified by the executable Python compositor & validator `render_ux_mockups.py` — **301 / 301 safe-zone & glyph assertions PASS (`0 FAILED`)** in `safe_zone_validation.json`, verified across 6 pixel-exact 640×480 / 1024×768 visual mockups (`01_safe_zone_grid_640x480.png` .. `06_stills_recipes_and_playback_hygiene.png`).

---

## Executive Summary — The "Never Lost" Design Philosophy

An ARRI Alexa or Leica M operator never wonders *"is my LUT live?"*, *"am I in Open Gate or stock S35?"*, or *"did that button do anything?"*. Every state change gives immediate, calm, high-contrast confirmation, and when everything is at stock defaults the viewfinder disappears completely.

Our forensic audit of Waves 1–22 uncovered **9 concrete live-code UX bugs and friction points** already shipping in our deployed blocks (including a silent `ff60p` peer-discovery version mismatch that makes FF 4K 60p invisible in the status pill, 14 missing font glyphs silently corrupting Focus Rack / Pixel Shift / FF60 toasts, inverted Wake-Heal accent colors flashing amber for success, Focus Rack colliding with Compact Scopes and IRE/EL Zone legends, and always-on optical telemetry breaking stock-clean LiveView).

Wave 23 resolves every one of them with **4 tightly coupled pillars** that slot cleanly inside our existing `xpan_stills_c2_v1` OffBitmap compositor and `cinema_lab_label_c2_v1` hub (**0 new `.so` modules, 0 B new RX cave, 0 ABI breaks**):

1. **Unified 640×480 LCD & 1024×768 EVF Zero-Collision Safe-Zone Contract** — 4 dedicated non-overlapping zones (`A`, `B`, dynamic `C0..C3`, `D1..D3`) mathematically verified against Sony Stills, Movie (`STBY`/`REC`), `DISP=NO_INFO`, EVF, and real Ver. `2.01` CT6 hardware Playback OSD captures (`301/301 PASS`).
2. **Unified `UXMB` v1 Transient Action Toast Engine & 64-Glyph Font Upgrade** — 4-slot CAS-locked priority ring bus living inside `xpan_stills_c2_v1`'s free data-page tail (`H.data + 0xDA0`, 320 B) + 47-char crisp ARRI-style 1.5s toasts + 14 missing bitmap glyphs (+98 B) restoring `(`, `)`, `<`, `|`, `↔`, `●`, `━`, `°`, `!`, `,`, `?`, `_`, `~`, `—`.
3. **Ambient "Active Mods" Micro-Badge, Guided Physical-Meter Focus Rack & `Cinema HUD` Toggle** — 0 pixels drawn when everything is stock; 1-line translucent corner/top-safe active-mod pill (`OG 3:2 · FF60 · 1.5x · 2383`) whenever 1+ overrides are live; physical meter Focus Rack `A ━━━●━━ B` progress track; and a dedicated in-camera **`Cinema HUD`** leaf mounted on verified untouched Ver. `2.01` donor `0x05ab8790` (`didx=0x281`, 5 native iconless rows).
4. **Self-Explaining Cinema Lab Menu Audit & F-11 Standalone Hygiene** — Complete wording overhaul across all 14 existing leaves + Pixel Shift (slot #15) + Cinema HUD (slot #14), plus dynamic F-11 compaction so standalone kit modes never show dead donor rows.

---

## 1. Forensic UX Friction Audit (Waves 1–22 Ground Truth)

Every defect below was verified directly in deployed Ver. `2.01` C sources, builders, and hardware captures:

| ID | Severity | Exact Source Location | Root Cause Observed in Code | User-Facing Symptom on Camera | Wave 23 Resolution |
|---|---|---|---|---|---|
| **UX-01** | **CRITICAL** | `ff60p_menu_block.c:286` vs `xpan_stills_block.c:1320,1460` | Wave 20 v2 bumped `ff60p` `H.version` from `1u` → `2u` and stores live CP-synced mode in `dw[9]` (`cur_mode`). `xpan_stills` `resolve_peer_dw()` enforces `ph->version == 1u` and `read_peer_ff60p_mode()` reads `dw[3]` (`last`). | **`read_peer_ff60p_mode()` ALWAYS returns `0`!** Operators in FF 4K 60p (16:9 / 3:2 OG / 2.4:1) see **NO** `FF60` indicator in the LiveView status pill and have zero visual proof FF 60p is active vs stock S35! | Accept `version == 1u \|\| version == 2u` in `read_peer_ff60p_mode()`; read `dw[9]` (`cur_mode`) on v2; surface aspect-explicit tags (`FF60 16:9`, `FF60 3:2`, `FF60 2.4`). |
| **UX-02** | **HIGH** | `xpan_stills_block.c:576-648` | `XPAN_FONT_5X7[50][7]` lacks 14 characters already emitted by deployed modules: `(`, `)`, `<`, `\|`, `!`, `,`, `?`, `_`, `~`, `°`, `↔`, `●`, `━`, `—`. Unknown chars silently map to space (`0u`). | Deployed strings visibly break on-camera:<br>• `focus_rack_block.c:814` `"[A:1200<->B:3800\|2.5S] TAP"` → `[A:1200 ->B:3800 2.5S] TAP`<br>• `pixel_shift_block.c:458` `"Pixel Shift: 16 Shots (RAM-Only)"` → `PIXEL SHIFT: 16 SHOTS  RAM-ONLY `<br>• `ff60p_menu_block.c:1019` `"FF 60p ON: 3:2 OG (3840x2560)"` → `FF 60P ON: 3:2 OG  3840X2560 `<br>• `film_recipes_block.c:251` / `mlut_ram_block.c:1640` drop `(` and `)`. | Expand `XPAN_FONT_5X7` from 50 → 64 glyphs (+98 B) + decode UTF-8 2/3-byte glyphs `·`, `°`, `—`, `↔`, `●`, `━` directly in `xpan_next_glyph()`. |
| **UX-03** | **HIGH** | `cp_wake_heal_block.c:176-178` vs `xpan_stills_block.c:245-248` | Accent enum mismatch: `cp_wake_heal` defines `WH_ACCENT_GREEN = 0u`, `WH_ACCENT_AMBER = 2u`, `WH_ACCENT_RED = 3u`; `xpan_stills` defines `0=GOLD(amber)`, `1=TEAL(green)`, `2=CYAN`, `3=WARN(red)`. | `"Wake-Heal: CP Restored"` flashes **AMBER** (warning color) instead of **TEAL/GREEN**; `"CP Woke: Switch Stills to Heal"` flashes **CYAN** instead of **GOLD/AMBER**. Also once the 3.5s toast fades while `heal_pending==1`, there is no persistent reminder. | Align `WH_ACCENT_GREEN = 1u`, `WH_ACCENT_AMBER = 0u`, `WH_ACCENT_RED = 3u`; read `wake_heal` `dw[8]` (`heal_pending`) in `xpan_stills` to show persistent amber pill badge `HEAL->STILLS` until healed. |
| **UX-04** | **HIGH** | `xpan_stills_block.c:869-881` vs `scope_osd_block.c` (`wf_compute_ire_legend_y`) | Focus Rack bottom pill is hard-centered at `y=414..435`, `x≈170..470`. Compact Scopes occupy `x=376..631, y=278..431` and IRE/EL Zone Legend occupies `x=144..495, y=414..433`. | **~1,512 px collision** between Focus Rack pill and Compact Waveform/Parade, and **~5,400 px dead-on overlap** hiding the IRE / EL Zone stop legend! | Dynamic 4-dock Zone C placement (`C0` default, `C1` left-docked with Scope, `C2` elevated above 16:9/3:2 Legend, `C3` elevated above 2.4:1 Legend) with **0 px overlap** verified on LCD & EVF. |
| **UX-05** | **MEDIUM** | `focus_rack_block.c:811-845` | Focus Rack displays raw Sony internal motor encoder ticks (`[A:1200<->B:3800\|2.5S] TAP`) and relies on a 1px bottom border instead of a legible visual track. | First-time users don't know what `1200` vs `3800` means physically, nor which direction a pull is travelling, nor what step comes next (`Set A` → `Set B` → `Pull`). | Snapshot Ver. `2.01` `CHP_OFF_FOCUS_DIST_MM` (`appFw+0x7e829d8`) at Set A & Set B to display true meters (`1.2M`, `3.8M`, `INF`; fallback `%` if lens lacks distance encoder) + visual `A ━━━●━━ B` progress track & guided micro-prompts. |
| **UX-06** | **MEDIUM** | `xpan_stills_block.c:2069-2123` | `xpan_build_status_pill()` unconditionally appends `35MM F1.4 ... 42C 7.8V` even when **all Cinema Lab overrides are OFF**, and has no in-camera HUD mode toggle. Also omits active **RAM MLUT**, **Pixel Shift**, **Wake-Heal pending**, and **FF60 aspect**. | Violates pure-stock zero-clutter expectation (cannot shoot stock Sony UI cleanly without `DISP=NO_INFO`); operators cannot tell if a RAM MLUT or 16-shot Pixel Shift is armed at a glance. | Add `Cinema HUD` menu leaf (`0x05ab8790`) defaulting to **`Active Mods`** (0 px when all overrides OFF; 1-line pill only when 1+ mods active; opt-in `Mods + Optics` / `Full Pro HUD` / `Toasts Only` / `Off`), plus peer readers for `mlut_ram`, `pixel_shift`, `ff60p`, `cp_wake_heal`. |
| **UX-07** | **MEDIUM** | `ff60p_menu_block.c:398`, `pixel_shift_block.c:249`, `cp_wake_heal_block.c:292` | Three modules write toasts into `film_rolls`'s `+0x50` (`'2BMT'`) mailbox without locking or priority queuing. `toast_text[36]` truncates informative strings at 35 chars. | Running standalone modes (`--no-film-rolls`, `4k`, `5.7k`) **silently kills all toasts** from FF 4K 60p, Pixel Shift, and Wake-Heal! Simultaneous bursts (e.g., Wake-Heal + Creative Look change) overwrite each other. | Deploy unified 4-slot CAS-locked priority toast bus **`UXMB` v1** (`H.data + 0xDA0`, 48-byte strings) directly inside `xpan_stills_c2_v1`, with legacy fallback preserved. |
| **UX-08** | **MEDIUM** | `film_rolls_block.c` + `xpan_stills_block.c:2305-2324` | Film Rolls only swap 6 Creative Look slots (`VV2=4, FL=5, FL2=17, FL3=18, IN=6, SH=7`); slots `ST/PT/NT/VV/BW/SE` stay stock Sony. | Switching `Film Roll` to `Kodak/Cine 6` while Creative Look is on `ST` shows `"FILM ROLL · KODAK / CINE 6"` with **zero visible color change** — users assume Film Rolls failed! | When `roll != 0` and `cl_val` is unswapped (`ST/PT/NT/VV/BW/SE`), flash gold guidance toast `ROLL · KODAK ARMED (PICK VV2-SH)` and show pill tag `KODAK(ST)` until user picks a swapped slot, then show live stock (`KODAK GOLD 200 (FL)` / `GOLD 200`). |
| **UX-09** | **LOW** | `cinema_lab_block.c`, `build_*_v1.py`, `apply_a7cii_suite.py` | Container `0x008` statically declares 14 children; Pixel Shift lives only in `Drive Mode` (not Cinema Lab); `Pano Crop` doesn't indicate Stills-only; Focus Rack rows lack 1-2-3 numbering; standalone `--no-*` modes leave unpatched Sony donor rows visible in Cinema Lab. | Users hunting for Pixel Shift don't find it in Cinema Lab; Movie users wonder why `Pano Crop` is greyed out; standalone kit users see confusing stock donor menus inside Cinema Lab. | Wire Pixel Shift (slot #15) + `Cinema HUD` (slot #14) into Container `0x008` (16 of 18 slots used); apply F-11 dynamic compaction in `cinema_lab_label_c2_v1`; upgrade labels across all 16 leaves. |

---

## 2. Unified 640×480 LCD & 1024×768 EVF Safe-Zone Grid Contract

### 2.1 Ground-Truth Sony Native Keep-Out Rectangles (Ver. 2.01)

All coordinates are inclusive `[x0, y0, x1, y1]` in OffBitmap pixels, measured directly from Ver. `2.01` hardware captures (`wave18_screen_grab\captures\CT6_20261218T093634Z_level31_run_screen_grab_c2_v1\camera_osd.png`) and verified against `qemu-bench/visual_judge/visual_judge_runner.c` and `wave19_fixes/hud_polish/scope_osd/waveform_fc_core.h`.

| Sony Native Element | Mode Applicability | 640×480 LCD `[x0,y0,x1,y1]` | 1024×768 EVF `[x0,y0,x1,y1]` | Wave 23 Contract |
|---|---|---|---|---|
| **Top-Left Mode / Codec / Drive** | Stills & Movie | `[6, 4, 178, 42]` | `[10, 6, 285, 67]` | Strict 0 px overlap |
| **Top-Center `STBY` / `● REC 00:00:00`** | Movie | `[240, 4, 400, 44]` | `[384, 6, 640, 70]` | Strict 0 px overlap (`y >= 48` LCD / `y >= 76` EVF) |
| **Top-Right Card / Remaining / Batt** | Stills & Movie | `[496, 4, 636, 42]` | `[794, 6, 1018, 67]` | Strict 0 px overlap |
| **Top-Right Bluetooth / Status Icon** | Stills & Movie | `[596, 44, 636, 76]` | `[954, 70, 1018, 122]` | Strict 0 px overlap (`x1 <= 583` LCD / `<= 927` EVF) |
| **LCD Left Touch Function Strip** | LCD Only | `[0, 52, 46, 396]` | *(N/A on EVF)* | Strict 0 px overlap (`x0 >= 56` for full-width bars) |
| **LCD Right Touch Function Strip** | LCD Only | `[594, 80, 639, 396]` | *(N/A on EVF)* | Strict 0 px overlap for A/B/C/D3; D1 scopes intentionally dock bottom-right when user enables scopes (`x=376..631`) |
| **Bottom-Left Audio CH1/CH2 Meter** | Movie | `[8, 404, 104, 428]` | `[12, 646, 166, 685]` | Strict 0 px overlap (`C1` starts at `x=112` LCD / `176` EVF: +8/+10 px clearance!) |
| **Bottom Exposure Bar (`1/50 F2.8 ISO`)** | Stills & Movie | `[0, 438, 639, 479]` | `[0, 700, 1023, 767]` | Strict 0 px overlap (all bottom zones end `y1 <= 433` LCD / `<= 691` EVF) |
| **Central AF / Subject Framing Box** | Stills & Movie | `[140, 120, 499, 359]` | `[224, 192, 799, 575]` | Strict 0 px overlap for A, B, C0..C3, D2, D3! |
| **Real Playback OSD (CT6 Verified)** | Playback (`sm==4`) | Top-L `[6,3,44,34]`, Count `[427,3,507,34]`, Batt `[575,3,637,34]`, BT `[602,47,621,74]`, Rotate `[566,188,637,251]`, Qual `[429,364,632,389]`, Exp `[276,406,598,432]`, Meta `[6,445,485,472]` | Scaled `1.6×` | **100% SUPPRESSED** — 0 mod pixels drawn in `sysmode == 4`! |

### 2.2 Wave 23 Dedicated Non-Overlapping Overlay Zones

*(Reference diagram: `01_safe_zone_grid_640x480.png` — Unified 640×480 Safe-Zone Blueprint)*

| Zone | Role | 640×480 LCD `[x0,y0,x1,y1]` (Max W×H) | 1024×768 EVF `[x0,y0,x1,y1]` (Max W×H) | Clearances & Coexistence Rules |
|---|---|---|---|---|
| **Zone A** | **Ambient "Active Mods" Micro-Pill** | `[144, 50, 495, 63]` (`352×14`) | `[230, 80, 793, 107]` (`564×28`) | **+6 px** below STBY/REC (`y=44`); **+10 px** EVF (`y=70`). **0 px when stock**. Auto-yields immediately while Zone B Toast is active (`A ∩ B` mutually exclusive in time). Shifts +3 px below top Frame Guide hairline if intersecting. |
| **Zone B** | **1.5s Transient Action Toast** | Hold: `[112, 48, 527, 71]` (`416×24`)<br>Anim: `[112, 48, 527, 79]` (`416×32`) | Hold: `[179, 76, 844, 123]` (`666×48`)<br>Anim: `[179, 76, 844, 139]` (`666×64`) | **+4 px** below STBY/REC even at rest; slides **UP** from `y_base + 8*scale` → `y_base` (never enters `y<=44` LCD or `y<=70` EVF!). **+3 px** above Zone D3 even at peak slide. |
| **Zone C0** | **Focus Rack A↔B Track (Default)** | `[160, 410, 479, 433]` (`320×24`) | `[256, 644, 767, 691]` (`512×48`) | **+5 px** above Sony Bottom Bar (`y=438`); **+9 px** EVF (`y=700`); **+56 px** right of Audio meter. Active when no Scope/Legend occupies bottom band. |
| **Zone C1** | **Focus Rack (w/ Compact Scope D1)** | `[112, 410, 367, 433]` (`256×24`) | `[176, 644, 687, 691]` (`512×48`) | Automatically engaged when Scope mode `∈ {1,2,3,6,7,8}` (WF/VS/Hist/Parade/TL/W+TL). **+8 px** right of Audio (`x=104`), **+9 px** left of Scope (`x=376`). EVF: **+10 px** right of Audio, **+73 px** left of Scope! |
| **Zone C2** | **Focus Rack (w/ 16:9 or 3:2 Legend D2)** | `[160, 384, 479, 407]` (`320×24`) | `[256, 608, 767, 655]` (`512×48`) | Automatically engaged when Scope mode `∈ {4,5,9}` (FC/IRE/ELZ) and aspect ≠ 2.4:1. **+7 px** above Legend (`y=414`), **+25 px** below Central AF (`y=359`). |
| **Zone C3** | **Focus Rack (w/ 2.4:1 Legend D2)** | `[160, 364, 479, 387]` (`320×24`) | `[256, 578, 767, 625]` (`512×48`) | Automatically engaged when Scope mode `∈ {4,5,9}` and 2.4:1 active. **+5 px** below LCD AF (`359`) & **+7 px** above 2.4:1 Legend (`394`); **+3 px** below EVF AF (`575`) & **+5 px** above Legend (`630`). |
| **Zone D1** | **Compact Scopes v3** (`scope_osd`) | WF/Hist: `[376, 304, 631, 431]`<br>Parade/W+TL: `[376, 278, 631, 431]`<br>VS: `[472, 272, 631, 431]`<br>TL: `[536, 410, 631, 431]` | WF/Hist: `[760, 560, 1015, 687]`<br>Parade/W+TL: `[760, 534, 1015, 687]`<br>VS: `[856, 528, 1015, 687]`<br>TL: `[920, 666, 1015, 687]` | Unchanged from verified Wave 19 `scope_osd` v3 coordinates; strictly above bottom bar (`y<=431` / `<=687`). |
| **Zone D2** | **Full-Field IRE / EL Zone Legend** | 16:9/3:2: `[144, 414, 495, 433]`<br>2.4:1: `[144, 394, 495, 413]` | 16:9/3:2: `[336, 662, 687, 681]`<br>2.4:1: `[336, 630, 687, 649]` | Unchanged from verified Wave 19 `wf_compute_ire_legend_y()`; mutually exclusive with D1. |
| **Zone D3** | **Opt-In Telemetry Pro Focus Tape** | `[56, 82, 583, 117]` (`528×36`) | `[96, 142, 927, 191]` (`832×50`) | Only visible when `Cinema HUD == Full Pro HUD`. **+3 px** below Zone B max slide (`y=79` LCD / `139` EVF), **+3 px** above Central AF (`y=120` LCD / `192` EVF), clear of LCD touch strips (`x=46`/`594`). |

### 2.3 Strict Exclusivity & Zero-Clutter Suppression State Machine

`xpan_hook_draw_fb()` evaluates the following priority truth table on every OffBitmap frame before plotting a single pixel:

| Camera / Display State | Zone A (Mods Pill) | Zone B (Toast) | Zone C (Focus Rack) | Zone D3 (Telem Pro) | Frame Guides / XPAN Bars |
|---|---|---|---|---|---|
| **Playback (`sm == 4`) / Menu / Fn / Modal Dialog / Focus Mag** | **OFF (0 px)** | **OFF (0 px)** | **OFF (0 px)** *(except `[1:1 PUNCH-IN]` only if mag active & unoccluded)* | **OFF (0 px)** | **OFF (0 px)** |
| **`DISP = MONITOR_OFF (6)`** | **OFF (0 px)** | **OFF (0 px)** | **OFF (0 px)** | **OFF (0 px)** | **OFF (0 px)** |
| **`DISP = NO_INFO (1)`** *(1 tap of Sony DISP button)* | **OFF (0 px)** | **P0 WARN only** *(P1/P2 suppressed)* | **Active Pull only** *(idle pill hidden)* | **OFF (0 px)** | Kept (framing utility) |
| **`Scope = Astro Night Red (10)`** | **OFF (0 px)** | **Monochrome Red (`G=B=0`)** | **Monochrome Red (`G=B=0`)** | **OFF (0 px)** | Monochrome Red |
| **Pure Stock (`0` active mods) + `HUD = Active Mods`** | **OFF (0 px)** | Action-only *(0 idle px)* | **OFF (0 px)** | **OFF (0 px)** | **OFF (0 px)** |
| **`Zone B` Toast Currently Animating / Holding** | **YIELD (OFF)** | **ON** | **ON** *(non-overlapping bottom)* | **ON** *(below B anim)* | **ON** |
| **`Cinema HUD = Toasts Only`** | **OFF (0 px)** | **ON** | **ON** *(only while armed/pulling)* | **OFF (0 px)** | **ON** |
| **`Cinema HUD = Off (Stock UI)`** | **OFF (0 px)** | **P0 WARN only** *(e.g. CP reload / Wake-Heal)* | **ON** *(only during active pull)* | **OFF (0 px)** | **ON** |

### 2.4 Automated Validator Results & Visual Mockup Gallery

Running `render_ux_mockups.py` under the project venv (`python.exe -B`) executes **301 programmatic assertions**:
- Every Wave 23 zone (`A`, `B hold`, `B anim max`, `C0..C3`, `D1 WF/WFTL/VS`, `D2 16:9/2.4:1`, `D3`) against every applicable Sony native HUD rect on **both 640×480 LCD and 1024×768 EVF** (`Stills` and `Movie`).
- Every simultaneous Wave 23 inter-zone pair (`A vs C0..C3/D1/D2/D3`, `B anim vs C0..C3/D1/D2/D3`, `C1 vs D1`, `C2 vs D2 16:9`, `C3 vs D2 2.4:1`, `D3 vs C0..C3/D1/D2`).
- Strict `0 px` overlap against Central AF keep-out for `A`, `B`, `C0..C3`, `D2`, `D3`.
- Complete 64-glyph coverage check across all 14 canonical Wave 23 toast, Focus Rack, and Active Mods strings (0 dropped characters).

**Result:** `301 / 301 PASSED, 0 FAILED` (`safe_zone_validation.json`).

| Preview | File | What It Demonstrates |
|---|---|---|
| **01** | `01_safe_zone_grid_640x480.png` | Exact 640×480 keep-out blueprint showing Sony HUD zones (red) vs Wave 23 Zones A/B/C0..C3/D1/D2/D3 (cyan/gold/teal/amber). |
| **02** | `02_pure_stock_vs_active_mods.png` | Side-by-side: Pure Stock Sony LiveView (**0 mod pixels**) vs Active Cinema Stack (`OG 3:2 · FF60 · 1.5x · 2383`). |
| **03** | `03_transient_toasts_gallery.png` | Native 1:1 640×480 2×3 gallery of all 6 ARRI-style 1.5s toasts (FF 60p 3:2 OG, Open Gate 5.7K, Film Roll 2383, EL Zone MLUT, 16-Shot Pixel Shift, Wake-Heal Restored). |
| **04** | `04_focus_rack_guided_journey.png` | 4-stage Focus Rack A↔B flow: A Locked (`1.2M`) → B Locked (`3.8M`) → Live Pull `A ━━━●━━ B` in `C1` beside Compact Waveform → Live Pull in `C2` above EL Zone Legend. |
| **05** | `05_full_cinema_pro_stack_lcd_evf.png` | Simultaneous 4-zone stress test (Zone A + Zone D3 Focus Tape + Zone C1 Rack + Zone D1 Waveform + 2.39:1 Guides) on **both 640×480 LCD and 1024×768 EVF** with 0 px overlap. |
| **06** | `06_stills_recipes_and_playback_hygiene.png` | Stills `RECIPE · LEICA MONO` + XPAN 65:24 letterbox vs **real Ver. 2.01 CT6 hardware Playback capture** (`camera_osd.png`) proving 0 px mod leakage in Playback. |

---

## 3. Transient Action Toast Engine (`UXMB` v1) & 64-Glyph Font Upgrade

### 3.1 Architecture: Shared Volatile Ring Bus (`UXMB` v1) inside `xpan_stills_c2_v1`

Today, `ff60p_menu`, `pixel_shift`, and `cp_wake_heal` piggyback onto `film_rolls`'s `+0x50` mailbox, which silently fails whenever `--no-film-rolls` is used, has no concurrency lock, and truncates strings at 35 chars.

Wave 23 places a 320-byte, 4-slot priority ring bus directly in the **verified 616-byte free tail** of `xpan_stills_c2_v1`'s 4 KB RW data page (`sizeof(struct data)` is currently `0x0d98` = 3,480 B; `film_recipes`'s frozen ABI `0x70..0xef` and `ghost_buf` at `0x198..0xd97` do **NOT** shift by a single byte!).

#### Header Advertisement (`xpan_stills_block.c`, `struct hdr`, still 64 B, `version` stays `1u`):
```c
#define XPAN_UXMB_MAGIC      0x424D5855u /* 'UXMB' at hdr +0x38 */
#define XPAN_UXMB_DATA_OFF   0x00000DA0u /* offset in H.data at hdr +0x3c */

struct hdr {
    u32 magic, version;        /* +0x00: 'XPAN', +0x04: 1u (ABI preserved!) */
    u64 base;                  /* +0x08: appFw.so load base */
    u64 data;                  /* +0x10: 4096 B RW data page */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows; /* +0x18..+0x2f */
    u32 e_cond, e_hook;        /* +0x30..+0x37 */
    u32 uxmb_magic;            /* +0x38: XPAN_UXMB_MAGIC ('UXMB') */
    u32 uxmb_data_off;         /* +0x3c: XPAN_UXMB_DATA_OFF (0x0DA0) */
};
```

#### Shared Ring Bus ABI (`ux_toast_bus.h`, header-only, freestanding PIC, 0 LSE, 0 ADRP):
```c
#define UXMB_MAGIC           0x424D5855u /* 'UXMB' */
#define UXMB_VERSION         1u
#define UXMB_NSLOTS          4u
#define UXMB_TEXT_CAP        48u         /* 47 chars + NUL (fits 416 px Zone B @ 6px/glyph!) */

/* Priority tiers (lower number = higher priority) */
#define UX_PRIO_WARN         0u /* 3000ms: CP reload, Wake-Heal pending, thermal/batt, bad mode */
#define UX_PRIO_ACTION       1u /* 1500ms: User menu/key switch (OG, FF60, Roll, MLUT, Rack, PS) */
#define UX_PRIO_INFO         2u /* 1500ms: Boot banner, background confirmation */

/* Standardized ARRI/Leica Accent Palette (ALL modules MUST use these exact IDs!) */
#define UX_ACCENT_GOLD       0u /* #F5A623 — Kodak/Recipes, Armed/Step prompts, Wake-Heal Pending */
#define UX_ACCENT_TEAL       1u /* #10C890 — Fuji/EL Zone, Success/Restored (Wake-Heal OK!) */
#define UX_ACCENT_CYAN       2u /* #38BDF8 — Sensor/Codec/Aspect/Optics/Scopes/Pixel Shift */
#define UX_ACCENT_WARN       3u /* #F43F5E — Errors, Thermal >=63C, Mode Guards, CP Reloaded */
#define UX_ACCENT_SLATE      4u /* #CBD5E1 — Neutral "OFF / Stock Restored" confirmations */

/* Module source IDs (enables clean coalescing of rapid wheel clicks via UX_TF_REPLACE_SRC) */
#define UX_SRC_OG            1u
#define UX_SRC_FF60          2u
#define UX_SRC_ROLL          3u
#define UX_SRC_RECIPE        4u
#define UX_SRC_MLUT          5u
#define UX_SRC_RACK          6u
#define UX_SRC_PSHIFT        7u
#define UX_SRC_WAKEHEAL      8u
#define UX_SRC_SCOPE         9u
#define UX_SRC_FGUIDE        10u
#define UX_SRC_XPAN          11u
#define UX_SRC_SFX           12u
#define UX_SRC_DSQ           13u
#define UX_SRC_HUD           14u

#define UX_TF_REPLACE_SRC    (1u << 0) /* coalesce rapid clicks from same source_id */
#define UX_TF_SHOW_PROG      (1u << 1) /* render subtle bottom countdown hairline (default on) */

struct ux_toast_slot {
    u32  seq;               /* +0x00: monotonic sequence (> 0 when occupied) */
    u32  prio;              /* +0x04: UX_PRIO_* */
    u32  accent;            /* +0x08: UX_ACCENT_* */
    u32  dur_ms;            /* +0x0c: 0 = tier default (P0:3000, P1:1500, P2:1500) */
    u32  source_id;         /* +0x10: UX_SRC_* */
    u32  flags;             /* +0x14: UX_TF_* */
    char text[UXMB_TEXT_CAP]; /* +0x18..+0x47: NUL-terminated UTF-8/ASCII (<=47 chars) */
}; /* 72 bytes */

struct ux_toast_bus {
    volatile u32 magic;       /* +0x00: 'UXMB' (initialized lazily on first xpan_hook_draw_fb) */
    volatile u32 version;     /* +0x04: 1u */
    volatile u32 lock;        /* +0x08: ARMv8.0 LL/SC lock (0=free, 1=held) */
    volatile u32 write_seq;   /* +0x0c: incremented with RELEASE on each publish */
    volatile u32 read_seq;    /* +0x10: last sequence consumed by xpan_hook_draw_fb */
    volatile u32 dropped_cnt; /* +0x14: telemetry */
    volatile u32 active_prio; /* +0x18: priority of currently animating toast (0xFF=idle) */
    volatile u32 reserved;    /* +0x1c */
    struct ux_toast_slot slots[UXMB_NSLOTS]; /* +0x20..+0x13f (288 B) */
}; /* 320 bytes (0x140 B) @ xpan_data + 0x0DA0..0x0EDF */

_Static_assert(sizeof(struct ux_toast_slot) == 72u,  "ux_toast_slot must be 72 B");
_Static_assert(sizeof(struct ux_toast_bus)  == 320u, "ux_toast_bus must be 320 B");
```

#### Exact Lock-Free Peer Discovery & ARMv8.0 LL/SC Producer Helper (Zero `film_rolls` Dependency!):
```c
/* Discover UXMB bus via xpan_stills leaf 0x05A31D60 (+0xa8) on same mapped RX page (0 page-fault risk!). */
static volatile struct ux_toast_bus *ux_discover_bus(u64 appfw_base) {
    if (appfw_base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(appfw_base + 0x05A31D60ULL + 0xa8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= appfw_base && fn_va < appfw_base + 0x08000000ULL) return 0; /* stock appFw */
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != 0x4E415058u /* 'XPAN' */ || h32[1] != 1u || h64[1] != appfw_base) return 0;
    if (h32[14] != UXMB_MAGIC) return 0; /* +0x38 */
    u32 off = h32[15];                   /* +0x3c */
    u64 dp  = h64[2];                    /* +0x10 */
    if (dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0;
    if (off < 0x200u || off + sizeof(struct ux_toast_bus) > 4096u) return 0;
    volatile struct ux_toast_bus *bus = (volatile struct ux_toast_bus *)(dp + (u64)off);
    if (bus->magic != UXMB_MAGIC || bus->version != UXMB_VERSION) return 0;
    return bus;
}

/* Bounded-spin LL/SC publish (compiles to ldaxr/stlxr on Cortex-A53; 0 LSE, never blocks UI). */
static int ux_post_toast(u64 appfw_base, u32 src, u32 prio, u32 accent,
                         u32 dur_ms, u32 flags, const char *msg) {
    volatile struct ux_toast_bus *bus = ux_discover_bus(appfw_base);
    if (!bus || !msg || !msg[0]) return 0;
    for (u32 spin = 0u; spin < 64u; spin++) {
        if (__atomic_exchange_n(&bus->lock, 1u, __ATOMIC_ACQUIRE) == 0u) {
            u32 seq = bus->write_seq + 1u;
            /* Coalesce rapid updates from same source_id if unconsumed, else take ring slot */
            u32 idx = seq & (UXMB_NSLOTS - 1u);
            if ((flags & UX_TF_REPLACE_SRC) != 0u) {
                for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
                    if (bus->slots[k].seq > bus->read_seq && bus->slots[k].source_id == src) {
                        idx = k;
                        break;
                    }
                }
            }
            volatile struct ux_toast_slot *s = &bus->slots[idx];
            s->prio      = prio;
            s->accent    = accent;
            s->dur_ms    = dur_ms;
            s->source_id = src;
            s->flags     = flags;
            u32 i = 0u;
            while (i < UXMB_TEXT_CAP - 1u && msg[i] != '\0') { s->text[i] = msg[i]; i++; }
            s->text[i] = '\0';
            s->seq = seq;
            __atomic_store_n(&bus->write_seq, seq, __ATOMIC_RELEASE);
            __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
            return 1;
        }
    }
    return 0; /* contended -> caller may optionally fall back to legacy mailbox */
}
```

#### Consumer Policy & Motion Timing (`xpan_hook_draw_fb`):
- **Preemption Rule:** A higher-priority toast (`P0 WARN` < `P1 ACTION` < `P2 INFO`) immediately preempts a lower-priority toast. Equal-priority `P1 ACTION` from a new user click **replaces** the current toast cleanly with zero queue lag (`UX_TF_REPLACE_SRC`), while a queued `P0 WARN` never gets drowned out by `P2 INFO`.
- **Crisp ARRI/Leica Motion Curve (already integer-only cubic ease-out in `xpan_calc_toast_anim`):**
  - **Duration:** `1500 ms` standard (`P1 ACTION` / `P2 INFO`); `3000 ms` warnings (`P0 WARN`).
  - **Slide-In (`0..150 ms`):** Cubic ease-out **upward** from `y_base + 8*scale` → `y_base` (`48` LCD / `76` EVF), alpha `0 → 230` (never slides down into Sony `STBY/REC`!).
  - **Hold (`150..1300 ms`):** Crisp obsidian glass (`#0B0E14`, alpha `230`), `1 px` slate border (`#3E4656`), `3 px` left semantic accent bar, `1 px` bottom depleting progress hairline.
  - **Fade-Out (`1300..1500 ms`):** Pure opacity dissolve (`alpha 230 → 0`, zero vertical jitter), followed by guaranteed 2-frame double-buffer full-dirty clear (`clear_ticks = 2`).
- **Legacy Compatibility:** `xpan_stills` continues polling legacy `FCRK`/`MLTR`/`FILM` `+0x50` mailboxes during transition, so mixed Wave 21/23 binaries never drop toasts.

### 3.2 Canonical ARRI/Leica Toast Dictionary (All Modules)

Every string below is `<= 44` chars (fits cleanly inside Zone B `416 px` max width @ `6 px/char` + padding) and uses **100% supported 64-glyph characters**:

*(Reference diagram: `03_transient_toasts_gallery.png` — Transient Toasts Gallery)*

| Module | Trigger / State | Canonical Wave 23 Toast Copy (`<= 44 chars`) | Accent | Duration |
|---|---|---|---|---|
| **FF 4K 60p** | Mode 2 (3:2 OG) | `FF 4K 60P · 3:2 OPEN GATE (3840x2560)` | `CYAN` | 1.5 s |
| **FF 4K 60p** | Mode 1 (16:9) | `FF 4K 60P · 16:9 FULL-FRAME` | `CYAN` | 1.5 s |
| **FF 4K 60p** | Mode 3 (2.4:1) | `FF 4K 60P · 2.4:1 SCOPE (3840x1600)` | `CYAN` | 1.5 s |
| **FF 4K 60p** | Mode 0 (Off) | `STOCK S35 · 4K 60P (1.5x CROP)` | `SLATE` | 1.5 s |
| **Open Gate** | Mode 2 (5.7K 3:2) | `OPEN GATE · 5.7K 3:2 (24P)` | `CYAN` | 1.5 s |
| **Open Gate** | Mode 1 (4K 3:2) | `OPEN GATE · 4K 3:2 (24P)` | `CYAN` | 1.5 s |
| **Open Gate** | Mode 3/4/5 (2.4:1) | `CINEMASCOPE · 6.9K 2.4:1 (24P)` *(or `5.7K` / `4K`)* | `CYAN` | 1.5 s |
| **Open Gate** | Mode 0 (Off) | `OPEN GATE · OFF (STOCK 16:9)` | `SLATE` | 1.5 s |
| **Film Roll** | Switched on swapped slot | `ROLL · KODAK GOLD 200 (FL)` / `ROLL · FUJI CLASSIC NEG (FL)` | `GOLD` / `TEAL` | 1.5 s |
| **Film Roll** | **Switched on stock slot (`ST..SE`)** | `ROLL · KODAK ARMED (PICK VV2-SH)` | `GOLD` | 2.5 s |
| **Film Roll** | Stock Sony | `ROLL · STOCK SONY LOOKS` | `SLATE` | 1.5 s |
| **Film Recipe** | Recipe applied | `RECIPE · LEICA MONO` / `RECIPE · KODAK PORTRA` | `GOLD` | 1.5 s |
| **Film Recipe** | Restored | `RECIPE · OFF (RESTORED)` | `SLATE` | 1.5 s |
| **RAM MLUT** | Built-in / RAM slot | `MLUT · EL ZONE S-LOG3` / `MLUT · KODAK 2383 D65` | `TEAL` / `GOLD` | 1.5 s |
| **RAM MLUT** | Off | `MLUT · OFF (STOCK LOG)` | `SLATE` | 1.5 s |
| **Focus Rack** | Step 1 (Set A) | `RACK · A LOCKED (1.2M) — SET B` | `GOLD` | 1.5 s |
| **Focus Rack** | Step 2 (Set B) | `RACK · B LOCKED (3.8M) — READY` | `CYAN` | 1.5 s |
| **Focus Rack** | Cancelled / Cleared | `RACK · STOPPED` / `RACK · A & B CLEARED` | `SLATE` | 1.5 s |
| **Focus Rack** | AF-C Guard | `RACK · SWITCH LENS TO MF` | `WARN` | 2.5 s |
| **Pixel Shift** | 16-Shot / 4-Shot | `PIXEL SHIFT · 16-SHOT (0 NVRAM SAFE)` / `4-SHOT` | `CYAN` | 1.8 s |
| **Pixel Shift** | Off | `PIXEL SHIFT · OFF` | `SLATE` | 1.5 s |
| **Wake-Heal** | Auto-healed in Stills | `WAKE-HEAL · CP RESTORED (OK)` | **`TEAL`** *(fixed!)* | 2.0 s |
| **Wake-Heal** | Woke in Movie/PB | `CP WOKE · SWITCH STILLS TO HEAL` | **`GOLD`** *(fixed!)* | 3.0 s |
| **Wake-Heal** | Guard failed | `WAKE-HEAL · SKIPPED (RE-APPLY USB)` | `WARN` | 3.0 s |
| **Cinema HUD** | HUD Mode Changed | `HUD · ACTIVE MODS` / `HUD · FULL PRO` / `HUD · OFF` | `CYAN` | 1.5 s |

### 3.3 64-Glyph `XPAN_FONT_5X7` Extension (+14 Glyphs = +98 Bytes)

Adding indices `50..63` to `XPAN_FONT_5X7` in `xpan_stills_block.c` eliminates every silently-dropped character observed in deployed toasts and enables genuine typographic craft (`↔`, `●`, `━`, `°`, `—`) in just **98 bytes** of `.rodata`:

```c
/* Appended directly after index 49 ('>') in XPAN_FONT_5X7[64][7] (+98 B) */
{ 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }, /* 50: '(' */
{ 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, /* 51: ')' */
{ 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }, /* 52: '<' */
{ 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 53: '|' */
{ 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 54: '!' */
{ 0x00, 0x00, 0x00, 0x00, 0x06, 0x06, 0x08 }, /* 55: ',' */
{ 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 }, /* 56: '?' */
{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }, /* 57: '_' */
{ 0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00 }, /* 58: '~' */
{ 0x06, 0x09, 0x06, 0x00, 0x00, 0x00, 0x00 }, /* 59: '°' (UTF-8 C2 B0) */
{ 0x00, 0x04, 0x0A, 0x1F, 0x0A, 0x04, 0x00 }, /* 60: '↔' (UTF-8 E2 86 94) */
{ 0x00, 0x0E, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 }, /* 61: '●' (UTF-8 E2 97 8F) */
{ 0x00, 0x00, 0x00, 0x1F, 0x1F, 0x00, 0x00 }, /* 62: '━' (UTF-8 E2 94 81) */
{ 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 63: '—' (UTF-8 E2 80 94) */
```
*(In `xpan_next_glyph(const char *s, u32 *pos)`, decode ASCII `0x20..0x7E` in 1 byte, Latin-1 UTF-8 `C2 B7` → `43 ('·')` and `C2 B0` → `59 ('°')` in 2 bytes, and `E2 80 94` / `E2 86 94` / `E2 94 81` / `E2 97 8F` in 3 bytes — ~35 lines of pure C, zero libc dependencies!)*

---

## 4. Ambient "Active Mods" Micro-Badge, Guided Focus Rack & `Cinema HUD` Toggle

### 4.1 Pure-Stock Zero-Clutter Rule & Active-Mods Grammar (`Zone A`)

*(Reference diagram: `02_pure_stock_vs_active_mods.png` — Pure Stock vs Active Cinema Stack)*

In the default **`Cinema HUD = Active Mods`** setting:
- **When ZERO Cinema Lab overrides are active:** `xpan_build_status_pill()` emits an empty string → **0 pixels drawn** (100% pure stock Sony LiveView!).
- **When 1+ overrides are active:** Renders a razor-slim `14 px` translucent pill (`#0A0D13` @ `72%` alpha, `1 px` rim, `2 px` semantic left accent bar) in Zone A (`y=50..63` LCD / `80..107` EVF), joining active tags with ` · ` in strict deterministic priority order (capped to `<= 52` chars / `352 px` LCD):

| Priority | Source Peer | Verification & Read Path (0 DMA, 0 Syscalls) | Mode Filter | Compact Pill Tag | Pill Accent Escalation |
|---|---|---|---|---|---|
| **1 (Alert)** | `cp_wake_heal` (`0x05a053e0`) | `dw[8]` (`heal_pending != 0`) | Stills & Movie | `HEAL->STILLS` | `WARN` / `GOLD` (highest priority!) |
| **2 (Alert)** | Thermal / Battery (`appFw`) | `temp_warn \|\| hot_c>=63 \|\| batt_mv<6800` | Stills & Movie | `65C!` / `6.6V!` | `WARN` *(surfaced even in `Active Mods`!)* |
| **3 (Sensor)** | `og_menu` (`0x05a43bc8`) | `dw[3]` (`last` 1..5) | Movie (`sm==3`) | `OG 4K`, `OG 5.7K`, `CS 6.9K`, `CS 5.7K`, `CS 4K` | `CYAN` |
| **4 (Sensor)** | `ff60p_menu` (`0x05aa80b0`) | **FIXED v2:** `version<=2`, `dw[9]` (`cur_mode` 1..3) | Movie (`sm==3`) | `FF60 16:9`, `FF60 3:2`, `FF60 2.4` | `CYAN` |
| **5 (Crop)** | `xpan_stills` (local) | `d->mode` (`1..2`) | Stills (`sm==2`) | `XPAN 65:24`, `2.35:1` | `CYAN` |
| **6 (Drive)** | `pixel_shift` (`0x05a3c338`) | **NEW:** `magic=='SHFT'`, `dw[17]` (`cur_val` 1..2) | Stills (`sm==2`) | `PS4`, `PS16` | `CYAN` |
| **7 (Optics)** | `evf_dsq` (`0x05a10c08`) | `dw[3]` (`1..10`) | Stills & Movie | `1.33x`..`2.0x` / `1.33V`..`2.0V` | `CYAN` |
| **8 (Color)** | `mlut_ram` (`0x059eca18`) | **NEW:** `magic=='MLTR'`, `dw[8]` (`active_mode`), `builtin_active_id`, `pool->active_slot` | Stills & Movie | `S-709`, `ELZ`, `ARRI FC`, `2383`, `C709`, `TRI-X`, `LUT#N` | `TEAL` (ELZ) / `GOLD` (2383) |
| **9 (Color)** | `film_rolls` (`0x05a22440`) | `dw[3]` (`1..2`) + live `cl_val` (`0x7e70598`) | Stills & Movie | Live stock (`GOLD 200`, `PORTRA`, `CHROME`, `NEG`…) if swapped; else **`KODAK(ST)`** / **`FUJI(ST)`**! | `GOLD` / `TEAL` |
| **10 (Stills FX)** | `stills_fx` (`0x05a657a8`) | `dw[3]` (`1..8`), `dw[8]` (`armed`) | Stills (`sm==2`) | `DEXP ARMED`, `COMP NN`, `35MM`, `800T`, `FRAME` | `GOLD` |
| **11 (Scopes)** | `scope_osd` (`0x05a196d0`) | `dw[6]` (`1..9`; `10=Astro Red` hides pill) | Stills & Movie | `WF`, `VS`, `HIST`, `FC`, `IRE`, `PRDE`, `TL`, `W+TL`, `ELZ` | `CYAN` |
| **12 (Opt-In)** | Optics & Power (`appFw`) | **ONLY when `HUD ∈ {Mods+Optics, Full Pro}`** | Stills & Movie | `35MM F1.4 · 42C 7.8V` | *(inherits)* |

#### Exact `read_peer_ff60p_mode()` Fix (`xpan_stills_block.c:1460`):
```c
static u32 read_peer_ff60p_mode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + PEER_FF60_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return 0u;
    u64 blk = fn_va & ~0xfffULL;
    const volatile struct hdr *ph = (const volatile struct hdr *)blk;
    if (ph->magic != PEER_FF60_MAGIC || (ph->version != 1u && ph->version != 2u) || ph->base != H.base) return 0u;
    if (blk + (u64)ph->e_avail != fn_va || ph->data < 0x10000ULL || (ph->data & 0xfffULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)ph->data;
    u32 m = (ph->version >= 2u) ? dw[9] /* cur_mode */ : dw[3] /* v1 last */;
    return (m <= 3u) ? m : 0u;
}
```

#### New Lock-Free Peer Readers (`mlut_ram`, `pixel_shift`, `cp_wake_heal`):
- **`read_peer_mlut_tag()`**: Discovers `mlut_ram_c2_v1` at `PEER_MLTR_LEAF_VA = 0x059ECA18UL` (`magic == 'MLTR'`, `version == 1u`), checks `mlut_data->active_mode` (`dw[8]`), reads `builtin_active_id` (`1..5` → `ELZ`, `ARRI FC`, `2383`, `C709`, `TRI-X`) or `S-709` (`active_mode==1`) or `RAM #N` (`active_mode >= 7 && <= 22`). **0 DMA, 0 syscalls.**
- **`read_peer_pixel_shift_mode()`**: Discovers `pixel_shift_c2_v1` at `0x05A3C338UL` (`magic == 'SHFT' = 0x54464853u`, `version == 1u`), reads `dw[17]` (`cur_val`: `0=Off, 1=PS4, 2=PS16`). **0 DMA, 0 syscalls.**
- **`read_peer_wake_heal_pending()`**: Uses `probe_wake_heal()` (`0x05A053E0UL`, `magic ∈ {'WHAL','WHAP'}`), reads `((const volatile u32 *)ph->data)[8]` (`heal_pending`). If non-zero, escalates Zone A pill to `HEAL->STILLS`.

### 4.2 Guided Physical-Meter Focus Rack Bar (`Zone C0..C3`)

*(Reference diagram: `04_focus_rack_guided_journey.png` — Focus Rack Guided Journey)*

1. **Physical Distance Recording (`focus_rack_block.c`):**
   - Append two `u32` fields (`dist_a_mm`, `dist_b_mm`, +8 B) to `struct focus_data` after `lv_armed` (`0x138+`, 0 ABI shift!).
   - Inside `execute_set_point_now()`, prologue-verify Ver. `2.01` `CHP_GETTER_FOCUS_DIST_MM` (`appFw + 0x2871e48`) and sample `*(u32*)(appFw + 0x7e829d8)` (millimeters, `0x7FFFFFFF = INF`, `0 = unavail`).
   - Format physical marks (`1.2M`, `3.8M`, `INF`); if a vintage/unencoded lens reports `0`, fall back seamlessly to normalized encoder percent (`A:24%` / `B:78%`) instead of opaque raw ticks like `A:1200`.
2. **Structured Visual Progress Bar (`Zone C` in `xpan_stills_block.c`):**
   - **Armed/Idle:** `RACK · A 1.2M ↔ B 3.8M (2.5S) · TAP` (or when only A is locked: `RACK · A 1.2M — TAP TO SET B`).
   - **Active Pull (`hud_prog_pct <= 100`):** Renders a dedicated graphic track inside Zone C (`24 px` LCD / `48 px` EVF): left label `A 1.2M`, crisp center track with filled cyan/gold bar + bright glowing `●` scrubber bead at `prog_pct`, right label `3.8M B` + speed tag `2.5S`!
3. **Automatic 4-Dock Anti-Collision Placement:**
   - Read live `scope_mode` + `og_mode`/`ff60_mode` in `xpan_hook_draw_fb()`:
     - `scope_mode ∈ {1,2,3,6,7,8}` → dock **`Zone C1`** (`x=112..367, y=410..433` LCD; `176..687, 644..691` EVF).
     - `scope_mode ∈ {4,5,9}` & 2.4:1 active → dock **`Zone C3`** (`x=160..479, y=364..387` LCD; `256..767, 578..625` EVF).
     - `scope_mode ∈ {4,5,9}` & 16:9/3:2 → dock **`Zone C2`** (`x=160..479, y=384..407` LCD; `256..767, 608..655` EVF).
     - Otherwise → dock **`Zone C0`** (`x=160..479, y=410..433` LCD; `256..767, 644..691` EVF).

### 4.3 Opt-In Telemetry Pro Focus Tape Strip (`Zone D3`)

*(Reference diagram: `05_full_cinema_pro_stack_lcd_evf.png` — Full Cinema Pro Stack LCD and EVF)*

When the operator explicitly selects **`Cinema HUD → Full Pro HUD`**, `xpan_stills_c2_v1` activates the compact 2-row optical DoF & focus tape strip in **Zone D3** (`[56, 82, 583, 117]` on 640×480 LCD; `[96, 142, 927, 191]` on 1024×768 EVF):
- **Row 1:** `35MM  F1.4  2.4M  DOF 2.1-2.9M  H:29.2M    42°C  7.8V` (right-aligned thermal + voltage; flips `WARN` red if `>= 63°C` or `< 6.8V`).
- **Row 2:** Logarithmic ARRI/RED-style focus distance tape (`0.5M · 1M · 2M · 5M · 15M · INF`) with a live teal DoF bracket highlighting `[near_mm .. far_mm]` and crisp gold focus caret at `focus_dist_mm`.
- **Zero Collisions:** Starts 3 px below Zone B's maximum slide envelope (`79` LCD / `139` EVF), ends 3 px above Central AF (`120` LCD / `192` EVF), and stays 10 px inside both LCD touch strips (`46` / `594`).

### 4.4 New In-Camera `Cinema HUD` Menu Leaf (Zero New `.so`, Zero RX Cave!)

Scanning live Ver. `2.01` `appFw.so` against every deployed & staged module confirms an **untouched, 100%-exclusive dead (`en9=0`) donor leaf** with 5 native iconless rows:

| Attribute | Verified Ver. `2.01` Value | Collision Audit |
|---|---|---|
| **Donor Leaf VA** | **`0x05ab8790`** (`en9 = 0`, hidden container `0x5a791f0`) | **0 collisions** across all Waves 1–22 headers |
| **Leaf IDs** | `didx = 0x281`, `sid = 0x06eb`, `st_mv = 0x0101` (Stills & Movie!), `scr0 = 0x02e1` (ENTER-to-commit), `has_commit = True` | Verified in `appFw.so` RELRO table |
| **5 Native Iconless Rows** | Rows **`2689..2693`** @ **`0x05a8a0d8`** (stride `0xB8`) | **0 collisions** (`0x05a8a0d8..0x05a8a46f` completely untouched) |
| **Host Binary** | Hosted directly inside existing **`xpan_stills_c2_v1`** (+~320 B code, +96 B `rec_hud` at `H.data + 0x0f30`) | **0 new `.so`**, **0 B RX cave**, **0 NVRAM** |
| **Cinema Lab Slot** | Container `0x008` (`0x05acd2c8`) **Slot #14** (of 18) & Tab 0 G01 (`0x051dfbc0`) | 2 spare slots still remain (#16, #17)! |

**5 Self-Explaining `Cinema HUD` Choices:**
1. **`Active Mods`** *(Default)* — Pure stock UI when all mods are OFF; translucent Zone A pill whenever 1+ overrides are live + crisp 1.5s Zone B toasts.
2. **`Mods + Optics`** — Zone A pill always appends focal length, aperture, sensor °C, and battery V.
3. **`Full Pro HUD`** — Enables Zone A pill + Zone B toasts + Zone D3 ARRI optical DoF & focus tape strip.
4. **`Toasts Only`** — Zero persistent corner/top badge; flashes 1.5s Zone B confirmation pills on changes only.
5. **`Off (Stock UI)`** — 100% pure Sony UI (suppresses Zone A, Zone D3, and routine P1/P2 toasts; keeps critical P0 safety warnings like `CP WOKE · SWITCH STILLS TO HEAL`).

---

## 5. Complete Cinema Lab Menu Label & Sub-Option Audit (All 16 Leaves)

Every label below was checked against its module's exact `struct *_label_slot.text[N]` fixed ASCII cap so builders compile without widening any label struct.

### 5.1 Master Cinema Lab Hub Ordering (Container `0x008`, `0x05acd2c8` — 16 of 18 Slots)

Grouping by mental model (**Capture → Monitor/Assist → Color/Film → Stills & Craft**) eliminates aimless scrolling:

| Slot | Leaf VA | `didx` | Module | Current Leaf Title | Wave 23 Self-Explaining Title | Sub-Options Before → **After (Exact Cap Verified)** |
|---|---|---|---|---|---|---|
| **0** | `0x05a43bc8` | `0x09a` | `og_menu` | `Open Gate` | **`Open Gate 24p`** *(cap 16)* | `Off 16:9` → **`Off (16:9)`** · `4K 3:2` → **`4K 3:2 OG`** · `4K 2.4:1` → **`4K 2.4:1`** · `5.7K 3:2` → **`5.7K 3:2 OG`** · `5.7K 2.4:1` → **`5.7K 2.4:1`** · `6.9K 2.4:1` → **`6.9K 2.4:1`** |
| **1** | `0x05aa80b0` | `0x441` | `ff60p_menu` | `FF 4K 60p` | **`FF 4K 60p`** *(cap 16)* | `Off (Stock S35)` · `FF 60p 16:9` · `FF 60p 3:2 OG` · `FF 60p 2.4:1` *(already crystal clear — keep!)* |
| **2** | `0x059f2dc8` | `0x1a8` | `shutter_dial_v22` | *(Native)* `Shutter Mode` | *(Native)* `Shutter Mode` | Native Sony `Angle` / `Speed` *(unchanged)* |
| **3** | `0x05a10c08` | `0x421` | `evf_dsq` | `De-Squeeze Display` | **`Anamorphic Dsq`** *(cap 16)* | `Off` · `1.33x`..`2.0x` · `1.33x Vert`..`2.0x Vert` *(clearer than `1.33x V`)* |
| **4** | `0x05a196d0` | `0x422` | `scope_osd` | `Cinema Scopes` | **`Cinema Scopes`** | `Off` · `Waveform` · `Vectorscope` · `Histogram` · `False Color` · `IRE Spectrum` · `RGB Parade` · `Traffic Light` · `WF + Traffic` · `EL Zone S-Log3` · `Astro Night Red` *(clear — keep!)* |
| **5** | `0x05a59068` | `0x42c` | `frame_guides` | `Cinema Frame Guides` | **`Frame Guides`** | `Off` · `2.39:1 Scope` · `1.85:1 Cinema` · `16:9 Broadcast` · `16:9 + 9:16` · `2.39 + 9:16` · `2.39 + 4:5` · `16:9 + 4:5` · `9:16 Vertical` · `4:5 Portrait` · `Rule of Thirds` · `Action+Title` *(keep!)* |
| **6** | `0x05a53430` | `0x42e` | `frame_guides` | `Guide Matte` | **`Guide Matte`** | `Lines Only` · `25% Matte` · `50% Matte` · `75% Matte` · `100% Solid` · `50% + Thirds` *(keep!)* |
| **7** | `0x05a86b50` | `0x166` | `frame_guides` | `Composition Grid` | **`Comp. Grid (22)`** | `Off` + 22 named composition grids *(keep!)* |
| **8** | `0x05a7f400` | `0x25e` | `focus_rack` | `Focus Rack A-B` | **`Focus Rack A-B`** *(cap 16)* | **`Set Point A` → `1. Set Point A`**<br>**`Set Point B` → `2. Set Point B`**<br>**`Rack A <-> B` → `3. Pull A<->B`**<br>**`1:1 Punch-In` → `1:1 Focus Check`**<br>**`Speed Fast 1.0s` → `Speed: 1.0s`**<br>**`Speed Med 2.5s` → `Speed: 2.5s`**<br>**`Speed Slow 5.0s` → `Speed: 5.0s`**<br>**`Speed Ultra 8s` → `Speed: 8.0s`**<br>**`Speed Snap AF` → `Speed: Snap AF`**<br>**`Stop Rack` → `Stop Pull`**<br>**`Clear A & B` → `Clear A & B`** *(every string `<= 15` chars -> fits `text[16]`!)* |
| **9** | `0x059eca18` | `0x263` | `mlut_ram` | `RAM MLUT Select` | **`Monitor LUT`** *(cap 20)* | `Off (Stock)` · `S-709` · `EL Zone S-Log3` · `ARRI False Color` · `Kodak 2383 D65` · `Clean Cine 709` · `Tri-X B&W Print` · `RAM #1`..`RAM #16` · `Import SD *.cube` *(keep!)* |
| **10** | `0x05a534f0` | `0x42f` | `film_recipes` | `Film Recipes` | **`Film Recipes`** | `Off (Restore)` · `Leica Chrome` · `Kodak Portra` · `CineStill 800T` · `XPAN Classic` · `Kodachrome 64` · `Velvia 50` · `Aerocolor 2460` · `Ricoh Positive` · `Kodak Gold 200` *(keep!)* |
| **11** | `0x05a22440` | `0x18c` | `film_rolls` | `Film Roll` | **`Film Roll (CL)`** *(hints Creative Look!)* | `Stock Sony` → **`Off (Sony CL)`** · `Fuji/Ricoh 6` → **`Fuji/Ricoh (6)`** · `Kodak/Cine 6` → **`Kodak/Cine (6)`** |
| **12** | `0x05a31d60` | `0x0d4` | `xpan_stills` | `Pano Crop` | **`Pano Crop`** *(cap 12; Stills-only)* | `Off` · `65:24 XPAN` · `2.35:1` *(add Movie caution toast `PANO CROP · SWITCH TO STILLS`)* |
| **13** | `0x05a657a8` | `0x144` | `stills_fx` | `Stills Film FX` | **`Stills Film FX`** | `Off` · `35mm Fine` · `35mm Classic` · `35mm 800T+Hal` · `Double Exp` · `Anamorph 1.33x` · `Anamorph 1.6x` · `Live Composite` · `Gallery Frame` *(keep!)* |
| **14** | **`0x05ab8790`** | **`0x281`** | **`xpan_stills` (NEW)** | *(Dead Donor)* | **`Cinema HUD`** | **`Active Mods`** · **`Mods + Optics`** · **`Full Pro HUD`** · **`Toasts Only`** · **`Off (Stock UI)`** |
| **15** | `0x05a3c338` | `0x130` | **`pixel_shift` (LINKED)** | *(Drive Mode only)* | *(Native)* `Pixel Shift` | Native Sony `Off` / `On: 4 Shots` / `On: 16 Shots` + 18 intervals *(also stays in Drive Mode!)* |

*(Container `0x008` has 18 slots; Slots #16 and #17 remain spare for future waves!)*

### 5.2 F-11 Standalone-Mode Hygiene & CLI Clarity (`cinema_lab_label_c2_v1` & `apply_a7cii_suite.py`)

When users run standalone modes (`apply_a7cii_suite.py 4k`, `5.7k`, `menus-only`, or `--no-mlut` / `--no-pixel-shift`), unloaded children previously remained listed in Container `0x008`, showing blank or confusing stock Sony donor menus:
- **Dynamic Runtime Compaction in `cinema_lab_label_c2_v1` (`clab_cond()`, 53,376 B spare!):** On first open (guarded by `label == 0`), inspect each of the 16 candidate children's `leaf_va + 0xa8` (`avail`) pointer. A child is **installed** iff either (a) it is a native non-L37 feature (`shutter_dial_v22` `0x059f2dc8` when `en9==1`) OR (b) `avail` points outside `[appFw_base, appFw_base + 0x08000000)` (pointing into a loaded Level 37 mmap block). Compact Container `0x008`'s child table and Tab 0 G01 to ONLY active children so a user NEVER sees a dead donor menu!
- **One-Line Console Summary in `apply_a7cii_suite.py`:** After deployment completes, print a clean grouped checklist (`Active in Cinema Lab: [Open Gate 24p, FF 4K 60p, Cinema Scopes, ...] | Quick Hint: Press DISP for clean screen; Cinema HUD -> Full Pro HUD for focus tape`).

---

## 6. Exact RAM, `.so` Headroom Budget & Verification Plan

### 6.1 `xpan_stills_c2_v1` 4 KB Volatile Data Page Map (0 Offset Shift!)

```
0x0000..0x0047  (  72 B)  dw[0..17]  Level 36 telemetry header                  [FROZEN]
0x0048..0x006f  (  40 B)  OSD HAL & dirty-ring state                            [FROZEN]
0x0070..0x00ef  ( 128 B)  film_recipes ABI (toast_watch_init..watch_xpan_ok)    [FROZEN]
0x00f0..0x0197  ( 168 B)  fg/w15/scope/sfx watchers + lib handles + rec[8]      [FROZEN]
0x0198..0x0d97  (3072 B)  ghost_buf[64 * 48] seqlock Onion-Skin buffer          [FROZEN]
----------------------------------------------------------------------------------------
0x0d98..0x0d9f  (   8 B)  hud_mode (0..4) + hud_staged (0..5)                   [NEW W23]
0x0da0..0x0edf  ( 320 B)  struct ux_toast_bus (4x72B CAS priority ring @ +0xDA0)[NEW W23]
0x0ee0..0x0f0f  (  48 B)  active_toast_text[48] (47-char Zone B buffer)         [NEW W23]
0x0f10..0x0f2f  (  32 B)  watch_ff60/ps/wh + telem_pro_draws + hud_commits      [NEW W23]
0x0f30..0x0f8f  (  96 B)  rec_hud[2 * 6] (Cinema HUD leaf + 5 row mktext recs)  [NEW W23]
0x0f90..0x0fff  ( 112 B)  FREE TAIL HEADROOM (3,984 / 4,096 B used)
```

### 6.2 Exact Deployed L37 `.so` Headroom Budget (Cap = `65,520 B`)

| Module (Level 37 `.so`) | Current Size | Current Spare | Wave 23 Delta (Est.) | Post-W23 Spare | Scope of Change |
|---|---:|---:|---:|---:|---|
| `xpan_stills_c2_v1` | `48,304 B` | `17,216 B` | `+3,800 B` | **`~13,416 B`** | +14 glyphs (`+98 B`), `UXMB` consumer, `ff60p` v2 / `mlut` / `ps` / `wh` peer readers, Zone C0..C3 rack track, Zone D3 Focus Tape, `Cinema HUD` leaf `0x05ab8790`. |
| `cinema_lab_label_c2_v1` | `12,144 B` | `53,376 B` | `+750 B` | **`~52,626 B`** | 16 children (add `Cinema HUD` #14 + `Pixel Shift` #15) + F-11 dynamic compaction. |
| `focus_rack_c2_v1` | `31,032 B` | `34,488 B` | `+620 B` | **`~33,868 B`** | Sample `dist_a_mm`/`dist_b_mm` (`0x7e829d8`), numbered 1/2/3 menu labels, `UXMB` guided toasts. |
| `ff60p_menu_c2_v1` | `26,392 B` | `39,128 B` | `+380 B` | **`~38,748 B`** | `UXMB` producer helper (`ux_post_toast`) + ARRI toast copy. |
| `cp_wake_heal_c2_v1` | `39,984 B` | `25,536 B` | `+240 B` | **`~25,296 B`** | Fix inverted accents (`GREEN=1`, `AMBER=0`) + `UXMB` producer helper. |
| `pixel_shift_c2_v1` | `15,168 B` | `50,352 B` | `+340 B` | **`~50,012 B`** | `UXMB` producer helper + `PIXEL SHIFT · 16-SHOT (0 NVRAM SAFE)` toast. |
| `mlut_ram_c2_v1` | `32,408 B` | `33,112 B` | `+340 B` | **`~32,772 B`** | `UXMB` producer helper + `Monitor LUT` title polish. |
| `film_recipes_c2_v1` | `25,080 B` | `40,440 B` | `+340 B` | **`~40,100 B`** | `UXMB` producer helper + `RECIPE · <NAME>` copy. |
| `og_menu_c2_v1` *(tight)* | `63,576 B` | `1,944 B` | **`+0 B`** | **`1,944 B`** | Label strings only (`Open Gate 24p` / `4K 3:2 OG`); `xpan_stills` already watches `og_ok` directly! |
| `film_rolls_c2_v1` *(tight)* | `62,400 B` | `3,120 B` | **`+0 B`** | **`3,120 B`** | Label strings only; `xpan_stills` already watches `fr_ok` + `cl_val` directly and emits standby-slot warning! |
| `scope_osd_c2_v1` | `56,472 B` | `9,048 B` | **`+0 B`** | **`9,048 B`** | Unchanged! `xpan_stills` reads `scope_mode` lock-free and automatically docks Zone C1/C2/C3 around Scopes v3. |
| `frame_guides_c2_v1` | `53,440 B` | `12,080 B` | **`+0 B`** | **`12,080 B`** | Unchanged! |
| `stills_fx_c2_v1` *(tight)* | `62,224 B` | `3,296 B` | **`+0 B`** | **`3,296 B`** | Unchanged (headroom preserved for Wave 22 Clean-ISO)! |

### 6.3 Recommended Implementation Order & Visual Digital Twin Hard-Fail Gates

When implementing Wave 23 in a dedicated build wave, execute in 3 fast, independently verifiable stages:

1. **Stage A (Core UX Engine — `xpan_stills_c2_v1`):** Land the 64-glyph font, `UXMB` v1 bus (`+0xDA0`), `ff60p` v2 + `mlut` + `ps` + `wh` peer readers, Pure-Stock 0-px rule, Zone C0..C3 Focus Rack track, Zone D3 Focus Tape, and `Cinema HUD` leaf `0x05ab8790`.
2. **Stage B (Producers & Hygiene — `focus_rack`, `cp_wake_heal`, `ff60p_menu`, `pixel_shift`, `mlut_ram`, `film_recipes`, `cinema_lab_label`):** Fix Wake-Heal accent constants (`GREEN=1, AMBER=0`), add physical meters + numbered 1/2/3 labels to `focus_rack`, switch producers to `ux_post_toast()`, and enable F-11 dynamic compaction + 16-child hub in `cinema_lab_label`.
3. **Stage C (Visual Digital Twin & Hardware Gates — `qemu-bench/visual_judge/run_visual_judge.py`):** Add 7 mandatory hard-fail assertions mirroring `render_ux_mockups.py`:
   - `W23_PURE_STOCK_ZERO_PX`: `HUD=Active Mods` + all mods OFF → **exact `0` non-transparent mod pixels** on OffBitmap!
   - `W23_FF60_V2_VISIBLE`: `ff60p` `H.version==2`, `dw[9]==2` → Zone A renders `FF60 3:2`!
   - `W23_FONT_64_NO_DROPS`: Render `( ) < | ! , ? _ ~ ° ↔ ● ━ —` → non-zero glyph coverage on every character!
   - `W23_WAKE_HEAL_ACCENT_TEAL`: `cp_wake_heal` restored toast → accent bar RGB == `#10C890` (teal, NOT amber)!
   - `W23_RACK_SCOPE_ZERO_OVERLAP`: Focus Rack + Compact Waveform (`C1`), + EL Zone Legend (`C2`), + 2.4:1 Legend (`C3`) → **0 overlapping pixels** on both `640×480` LCD and `1024×768` EVF!
   - `W23_PLAYBACK_ZERO_LEAK`: `sysmode == 4` with all mods ON + active toast → **0 mod pixels**!
   - `W23_DISP_NO_INFO_CLEAN`: `disp_mode == 1` → **0 Zone A / Zone D3 / P1 toast pixels**!

---

## Appendix — Deliverable Inventory (`wave23_cinema_ux/`)

- `WAVE23_CINEMA_UX_CRAFT.md` — Complete architecture, forensic audit, safe-zone contract, `UXMB` v1 C ABI, 16-leaf menu wording audit, and `.so` headroom budget.
- `render_ux_mockups.py` — Zero-dependency executable mockup compositor & 301-check automated safe-zone validator.
- `safe_zone_validation.json` — Machine-readable safe-zone validation report (`301 / 301 PASS`, `0 FAILED`).
- `mockups/01_safe_zone_grid_640x480.png` .. `mockups/06_stills_recipes_and_playback_hygiene.png` — Verified visual safe-zone & HUD mockup renders.
