# Wave 6 Main 1 / Main 2 + Big6 Cinema UX Report — Sony ILCE-7CM2 (a7C II Ver. 2.01)

**Author:** `main2-big6-ux-fixer`  
**Target Firmware:** Sony ILCE-7CM2 (a7C II) Ver. 2.01 (`appFw.so`, `image_00/01/02_32_IPSX.uxc`)  
**Deliverables Ready for `@wave5-verifier` Audit & Coordinator Integration:**
1. **`fx3_pack_c2_v3`** (cave `0x1656600..0x16567ff`, supersedes `fx3_pack_c2_v2`)
2. **`main_control_c2_v2`** (cave `0x1657300..0x16575ff`, supersedes `main_control_c2_v1`)
3. **`big6_home_c2_v2` / `big6_pro_c2_v1`** — audited 100% clean, zero empty boxes, zero churn required

---

## 1. Root Causes & Binary-Proven Fixes for All 3 Live-Camera Bugs

### Bug 1: Duplicate `Log Shooting Setting` ("one with all settings and one with just Embed LUT")
- **Root Cause A (`MENU > Shooting > Image Quality/Rec`, `fx3_pack_c2_v2`):**
  - Stock a7C II Ver. 2.01 already ships container `0x5a99d68` (`Log Shooting Setting`, `mid=0x09b`, `col9=1`) with all 3 children enabled (`col9=1`): `Log Shooting` (`0x59f2d08`, `lid=0x09c`), `Color Gamut` (`0x59a30b8`, `lid=0x09d`), and `Embed LUT File` (`0x5a04c60`, `lid=0x09e`, rows `0x5a7c970/a28/ae0` all `col9=1`).
  - `fx3_pack_c2_v2` additionally unlocked FX2's duplicate container `0x5ac1908` (`0x5ac1954=1`) and FX2's duplicate `Embed LUT File` leaf `0x5a18d10` (`lid=0x09f`, `0x5a18d4e=1`), while leaving FX2's `\ue660Log Shooting` and `\ue660Color Gamut` hidden (`col9=0`). This produced the second `Log Shooting Setting` menu containing *only* `Embed LUT File`.
  - **Fix (`fx3_pack_c2_v3`):** Removed the 2 duplicate visibility writes (`0x5ac1954` and `0x5a18d4e`) while keeping the `0x28672d0` handler stub and all Cine EI / Custom LUT / Base ISO unlocks intact (`mp_ld` reduced `60 -> 58`).
- **Root Cause B (Main 2 Dashboard, `main_control_c2_v1`):**
  - Stock a7C II Main 2 `(2,1)` already renders `[64] mid=0x09b` (`Log Shooting Setting`, native `style=16`). `main_control_c2_v1` duplicated it by placing `[41] mid=0x09c` (`Log Shooting`) at `(2,13)`.
  - **Fix (`main_control_c2_v2`):** Removed duplicate `0x09c` from Main 2 (keeping stock `[64] mid=0x09b` as the single clean `Log Shooting Setting` tile on Main 2, while retaining `Log Shooting` `0x09c` in Movie Fn Menu `T1/G5 #6` with crisp dynamic `70x60` icons).

### Bug 2: Blank / Missing Icons on `Log Shooting`, `Embed LUT File` (and `De-Squeeze Display` / `Shutter Mode`)
- **Root Cause (`appFw.so` icon pipeline):**
  - Main 1/2 and Fn Menu icon lookup (`0x1b6bc34 -> 0x1b6b044 -> 0x1b668a0 -> 0x1b66988`) reads the active row's `ic1` (`row+0x48`) / `ic2` (`row+0x4c`). When `0xffffffff`, it falls back via `0x1b6afe4 -> 0x1b638fc -> 0x1b63950` (`ldr w20, [x0, #0x60]`) to `leaf+0x60`.
  - Stock `Log Shooting` (`0x59f2d08`), `Embed LUT File` (`0x5a04c60`), `Shutter Mode` (`0x59f2dc8`), and `De-Squeeze Display` (`0x5a10c08`) all had `0xffffffff` in `leaf+0x60` and all `row[*]+0x48/+0x4c`, causing blank tiles.
- **Fix (`main_control_c2_v2`):**
  - Every icon ID is build-time verified present as a real `70x60` (`flg=0xc0000000`) Sony resource in `image_00/01/02_32_IPSX.uxc` with **ZERO duplicate LUT icons**:
    - **`Embed LUT File` (`0x5a04c60`, Log Shooting Setting & Movie Fn `T1/G5 #7`):** Distinct Write/Embed File icons — `leaf+0x60 = 0x020047de`, `row[0]` On = `(0x020047e9, 0x02004812)`, `row[1]` Off = `(0x020047f3, 0x02004887)` (ZERO overlap with `Display LUT`'s `0x02003c4b` / `0x02003c1d`!).
    - **`Log Shooting` (`0x59f2d08`, Movie Fn `T1/G5 #6`):** `leaf+0x60 = 0x02003aea` (`70x60` S-Log3), `row[0]` Off = `(0x02001447, 0x0200145b)` (Picture Profile OFF — distinct from `Display LUT`!), `row[1..2]` Flex ISO = `(0x02003aea, 0x02003be8)`, `row[3]` Cine EI Quick = `(0x02003ba2, 0x02003ba2)`, `row[4]` Cine EI = `(0x02003b82, 0x02003b82)`.
    - **`Shutter Mode` (`0x59f2dc8`, Main 1 `(1,3)`, Main 2 `(2,12)` Flex, Movie Fn `T1/G0 #9`, Custom Key):** `leaf+0x60 = 0x02002f7d` (`70x60` Shutter), `row[0]` Speed = `(0x02002737, 0x02002737)`, `row[1]` Angle = `(0x02002f7d, 0x02002f7d)`.
    - **`De-Squeeze Display` (`mid=0x414`, `0x5a10c08`, Main 2 `(2,14)` + Fn `T4/G4 #7`):** `0x02004879` (`70x60` Aspect/Frame) supplied via **Hook 3** at `0x1b63950` (`0` bytes written inside `dsqmenu_c2_v1`!).
    - **`Cinema Scopes` (`mid=0x415`, `0x5a196d0`, Main 1 `(1,16)` when Log!=Off / Main 2 `(2,17)` when Log==Off + Fn `T4/G4 #8`):** `0x02002f7b` (`70x60` wordless 3D multi-plane scope/graticule graph grid from unused `Pixel Shift` leaf `didx=0x130` `vis9=0`, visually verified via LZ4K UXC decode; replaced old `0x02002f72` Audio icon) supplied via **Hook 3** at `0x1b63950` (`0` bytes written inside `scope_osd_c2_v1`!).
    - **`Open Gate` (`mid=0x09a`, `0x5a43bc8`, Stills Main 1 `(1,19)`):** Native `70x60` `4K` AoV Frame icon `0x02004b57` (already stock on leaf+0x60!).
    - **Native `70x60` Main 2 Cinema Monitoring Tiles:** `Marker Display` (`0x189`), `Zebra Display` (`0x1e0`), and `Peaking Display` (`0x212`) ship complete stock `70x60` icon pairs.

### Bug 3: Empty Box Right Next to `Display LUT` & Duplicate Side-by-Side LUT Icons
- **Binary Audit of `scr7286_0001` (Big6 Home Screen) vs `scr7001_1003` (Main 1 Dashboard):**
  - Full audit of `scr7286_0001` (`big6_home_c2_v2`, `big6_pro_c2_v1`, and Log-ON handler `0x238f3dc` / `0x238f618..0x238f658`) confirmed Big6 has **6/6 live tiles** (FPS, Shutter Speed/Angle, Iris, ISO/EI, White Balance, Picture Profile/LUT/Creative Look), **0 `Display LUT` tiles**, and **0 empty boxes**.
  - The empty box right next to `Display LUT` is **Main 1 (`scr7001_1003`) Row 4 Col 4 — slot `(1,16)`**, immediately to the right of `(1,15) Display LUT`:
    - When `Log Shooting == Off` (or in Stills): `(1,15)` = `[56] Gamma Display Assist`, `(1,16)` = `[57] Gamma Disp. Assist Typ.` (`cond = 0x1be3258`, returns `1`).
    - When Movie `Log Shooting != Off`: `(1,15)` swaps to `[58] Display LUT`, while `[57]` hides (`0x1be3258 == 0`), leaving `(1,16)` completely blank!
- **Final Coordinated Fix (`main_control_c2_v2`):**
  - Wired **`Cinema Scopes` (`mid=0x415`, `scope_osd_c2_v1`)** into Main 1 `(1,16)` via repurposed dead descriptor `[30]` (`0x59fb7d8`, gated by `!appfw_cond_gamma_assist()`) AND into Main 2 `(2,17)` via `[65]` (`0x5a54fd0`, gated by `appfw_cond_gamma_assist() != 0`), so:
    - Movie `Log != Off`: `(1,15) Display LUT` + `(1,16) Cinema Scopes` (distinct 3D multi-plane scope/graph icon `0x02002f7b`, **ZERO duplicate LUT icons**, **20/20 Main 1 slots filled!**).
    - Movie `Log == Off`: `(1,15) Gamma Display Assist` + `(1,16) Gamma Disp. Assist Typ.` (100% stock!) + `(2,17) Cinema Scopes` on Main 2 (strictly mutually exclusive with `[30]`!).
  - Wired **`Open Gate` (`mid=0x09a`, `og_menu_c2_v1`)** into **Stills Main 1 `(1,19)`** via repurposed dead descriptor `[67]` (`0x5a1c328`), where `og_avail()` is active & clickable (auto-hides cleanly without `og_menu_c2_v1`).

---

## 2. Final Main 1 & Main 2 Layout Summary

- **Movie Main 1 (`scr7001_1003`, 20/20 slots — ZERO empty boxes, ZERO duplicate LUT icons):**
  - `(1,3)`: `Shutter Mode` (`[13] mid=0x19f`, `!Flex`, `70x60` Speed/Angle icons) / stock `Tv A/M` (`Flex`)
  - `(1,4)`: `Shutter Speed` / FX2 `Shutter Angle` (`mid=0x5d1`) / `Var. Shutter` (`w=2->1`)
  - `(1,7..8)`: FX2 `Base ISO` (`mid=0x1aa`) + `ISO/EI` (`mid=0x510`) in Cine EI / Cine EI Quick
  - `(1,15)`: `Gamma Display Assist` (`Log=Off`) / `Display LUT` (`Log!=Off`)
  - `(1,16)`: `Gamma Disp. Assist Typ.` (`Log=Off`) / **`Cinema Scopes`** (`[30] mid=0x415`, `Log!=Off`, `70x60` 3D multi-plane scope/graph `0x02002f7b` via Hook 3)
- **Movie Main 2 (`scr7001_1003` — ZERO duplicate Log Shooting, ZERO blank icons):**
  - `(2,1)`: Stock `[64] mid=0x09b` `Log Shooting Setting` (single clean entry!)
  - `(2,2..11)`: Stock a7C II Main 2 tiles untouched
  - `(2,12)`: `[69] mid=0x19f` `Shutter Mode` (Flex Exposure only; `70x60` Speed/Angle icons)
  - `(2,13)`: `[41] mid=0x189` `Marker Display` (native `70x60` On/Off icons)
  - `(2,14)`: `[29] mid=0x414` `De-Squeeze Display` (auto-shows w/ `dsqmenu_c2_v1`, `70x60` `0x02004879` via Hook 3)
  - `(2,15)`: `[33] mid=0x1e0` `Zebra Display` (native `70x60` On/Off icons)
  - `(2,16)`: `[63] mid=0x212` `Peaking Display` (native `70x60` On/Off icons)
  - `(2,17)`: `[65] mid=0x415` **`Cinema Scopes`** (`Log=Off` only; strictly mutually exclusive with Main 1 `(1,16)`)
- **Stills Main 1 (`scr7001_1003`, col9 `+0x54`):**
  - `(1,1..18)`: Stock a7C II Stills Main 1 tiles untouched
  - `(1,19)`: `[67] mid=0x09a` **`Open Gate`** (1-tap Open Gate switcher right in Stills mode where `og_avail()` is active; auto-hides without `og_menu_c2_v1`)
- **Stills Safety Proof:** All 9 repurposed descriptors (`[13]`, `[29]`, `[30]`, `[33]`, `[41]`, `[63]`, `[65]`, `[67]`, `[69]`) were verified `(0,0)` in BOTH a7C II Stills (`dptr+0x54`) AND Movie (`dptr+0xec`).

---

## 3. Verification, Test, & Artifact Checksums

### Verification Matrix
| Check | `fx3_pack_c2_v3` | `main_control_c2_v2` |
|---|---|---|
| RX Cave Allocation | `0x1656600..0x1656670` (112 B / 512 B budget) | `0x1657300..0x16573e0` (224 B / 768 B budget) |
| `.data` / `.bss` in Cave | `0 B` / `0 B` | `0 B` / `0 B` |
| Capstone ADRP Count | `0` (100% ASLR/PC-relative) | `0` (100% ASLR/PC-relative) |
| Host Unit Tests (`-O2 -Wall -Wextra -Werror`) | **PASS** (2274 checks, 0 dupes) | **PASS** (584 desc + 14 ev + 11 icon cases) |
| Real Ver. 2.01 `appFw.so` Stock Byte Match | **100%** (`18` LM + `58` LD) | **100%** (`45` LM + `47` LD) |
| `.rela.dyn` / `.rela.plt` 8-byte Overlaps | **0** | **0** |
| UXC `70x60` (`flg=0xc0000000`) Icon Audit | N/A | **16/16 PASS** |
| Ordering Invariants (`MP_LM_ORDERED`) | Guards -> Cave -> Hooks | Guards -> Cave -> Hooks -> Fn/CK Items -> Counts |
| Cross-Module Audit (ALL `appFw.so` headers + PB peers) | **0 conflicts** | **0 conflicts** (incl. `dsqmenu`, `scope_osd`, `og_menu`) |
| ELF Limit (`<= 65,520 B`) & Dual-Deploy Parity | **PASS** (bit-identical) | **PASS** (bit-identical) |

### Built Headers & Dual-Deployed `.so` Binaries (Ready for `apply_a7cii_suite.py` Pins)

Headers (in `a7cii-open-gate-test\windows\tools\camera_tests\CT6_memory_read_check\helper\`):
- `expected_mp_fx3_pack_c2_v3.h` (`mp_lm=18`, `mp_ld=58`, `MP_MAX=80`)
- `expected_mp_main_control_c2_v2.h` (`mp_lm=45`, `mp_ld=47`, `MP_MAX=64`)

Dual-deployed identically to BOTH:
- `a7cii-open-gate-test\windows\tools\camera_tests\CT6_memory_read_check\helper_c2\`
- `a7cii-open-gate-kit-v1\windows\tools\camera_tests\CT6_memory_read_check\helper_c2\`

| Binary | Size (B) | SHA-256 |
|---|---:|---|
| `libJit_c2_level19_fx3_pack_c2_v3.so` | `26184` | `15e7ba227ce412ecd9e86072115022d33188e071f1d508450d3e974797dd3a72` |
| `libJit_c2_level20_fx3_pack_c2_v3.so` | `26136` | `7cbdc781c2d343e1f27212479c5a5042000633d9cf5e2cd5b799e5422556371e` |
| `libJit_c2_level19_main_control_c2_v2.so` | `26784` | `4838cb012592282066172f9e03992f9f742f28d02eee87d0f81bc7638efe0664` |
| `libJit_c2_level20_main_control_c2_v2.so` | `26736` | `3c93a6d833f317d6e22ec1488e8e300f980e81f9167712c80b6ac878c3d9445a` |

Unchanged Big6 binaries verified bit-identical in both directories:
- `libJit_c2_level19_big6_home_c2_v2.so` (`23744` B, `df38f11209e9d094d2038e12356b66787b7bea2ebccbe07c379400efcd7cac2a`)
- `libJit_c2_level20_big6_home_c2_v2.so` (`23704` B, `2cdac4e0299d426f89bd199e3403572f66e5ce7dc7d4e5b7b1bfbc0860c3f909`)
- `libJit_c2_level19_big6_pro_c2_v1.so` (`25232` B, `480cbec5a75ea9d375aa7ef2c8f197e977be3db3c71318676f6c28f10dc041bf`)
- `libJit_c2_level20_big6_pro_c2_v1.so` (`25200` B, `12e71e3db3233b749f65dae2747c29978b3e6dcaded5723b8a5460523c6f6564`)

### Build & Test Sources (in `tools/`)
- `tools/builders/build_fx3_pack_v3.py`, `tools/tests/test_fx3_pack_v3.c`
- `tools/src/main_control_v2.c`, `tools/src/main_control_v2.ld`, `tools/tests/test_main_control_v2.c`, `tools/builders/build_main_control_v2.py`
