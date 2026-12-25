# Wave 38 — Authentic 1993 DOOM E1M1 Engine Upgrade (`arcade_optin_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Module:** `arcade_optin_c2_v1` (Levels 36 / 37 / 38, strictly opt-in `--arcade`, default OFF)  
**Safety Profile:** 100% volatile RAM-only · `0` NAND · `0` NVRAM · `0` ADRP · `0` ARMv8.1 LSE · `0` FP/SIMD · `0` `R_AARCH64_ABS64` / Section 1B pointers · `<= 65,520 B` per `.so`

---

## 1. Overview

Wave 38 upgrades Mode 1 (**`Mini-DOOM 3D`**) inside `arcade_optin_c2_v1` from a minimal beacon raycaster into a full-featured **1993 DOOM E1M1 Hangar** engine while keeping all four sibling Arcade modes (`Digital Rain`, `Rain Over LiveView`, `Cinema Snake`, `Lens Breakout`) and every existing Ver. `2.01` hardware safety guard intact:

- **Donor Leaf & Native Rows Preserved:** Exclusive dead-owner donor leaf `0x05A980D8` (`didx=0x0172`, `grp=367`, `sid=0x060E`, `in_tab=0`, parent container `0x05A60218` `vis4c=0, vis4e=0`), native rows `0x05A8C638..0x05A8C9D0` (aliases `1273..1278`, `0` RB-tree rebinds, `0` live-leaf leaks).
- **Zero-Leak Input Guard Preserved:** Exclusive 232 B AP RX cave `0x01655400..0x016554E8` hooking `appFw+0x0179A20C` (`bl #0x01E7A054`), consuming all gameplay buttons and dials while passing `MENU` / `REC` / `PLAY` (with immediate non-blocking auto-exit and 2-frame OffBitmap wipe), `S1` / `S2` shutter, Power, and Mode Dial straight through to Sony firmware.
- **Sony CP Exposure Widget Guard Preserved:** Calls `osd_transfer_sender::hideCpWidget` (`0x017937FC` / `0x01793BB4`) cleanly on LiveView entry (`1`) and unconditionally restores (`0`) on `MENU`, `REC`, `PLAY`, `Off`, screen change, and Level 38 Put-Back.

---

## 2. Authentic 1993 DOOM E1M1 Engine Architecture

All rendering, DDA raycasting, perspective floor/ceiling stepping, sprite projection, AI, and HUD drawing execute in **pure fixed-point integer arithmetic (`Q12` / `Q16`, zero FP/SIMD registers)** on a logical **`320×240`** canvas upscaled crisp `2×` to **`640×480`** LCD (and cleanly centered on `1024×768` EVF, supporting both `RGBA4444` `fmt=1` and `ABGR8888` `fmt=2`).

### 2.1 E1M1 Multi-Room Map & 5 Classic 16×16 Wall Textures
All five textures are stored as flat nibble-packed 4-bit indexed tables (`k_ar_wall_tex[5][128]` + `k_ar_wall_pal[5][16]`, zero pointer tables):

1. **`AR_WALL_STARTAN (1)`:** E1M1 olive-tan riveted techbase metal panels with recessed grooves, corner bolts, weathering grain, and vented dark-green baseboard.
2. **`AR_WALL_STONE (2)`:** Staggered brown/gray castle stone masonry (`STONE2` / `BROWN1`) with recessed mortar joints and chiseled top highlights.
3. **`AR_WALL_COMPUTER (3)`:** Dark gunmetal console cabinet with glowing phosphor-green CRT waveform monitor, cyan radar grid, and blinking status LEDs (emissive full-bright shading in dim hallways).
4. **`AR_WALL_DOOR (4)`:** Recessed mid-tile parting ribbed steel blast doors framed by 45-degree black-and-yellow hazard caution stripes and a center lock LED that turns emerald while sliding open.
5. **`AR_WALL_EXIT (5)`:** Industrial switch housing with caution trim and a pulsing fiery red-orange exit button that turns emerald when activated to advance the E1M1 wave.

### 2.2 Directional Lighting, Multiplicative Distance Fog, Phobos Skybox & Sector Floors
- **Lighting:** Multiplicative fixed-point attenuation (`shade` `3..16`) preserves warm hue saturation into corridor shadows, darkens N/S vs. E/W faces (`3/4`), and dynamically illuminates nearby walls during Shotgun muzzle flashes (`flash_ticks > 0`).
- **Perspective Floor & Ceiling Pass:** Single integer division per scanline (`row_dist_q12`) with horizontal `Q16` stepping across unoccluded pixels only (`ry < col_top[cx]` / `ry > col_bot[cx]`), covering 5 distinct sector themes:
  - `AR_SEC_HANGAR (0)`: Dark beveled steel floor plates + recessed glowing fluorescent ceiling light fixtures.
  - `AR_SEC_COURTYARD (1)`: Weathered outdoor stone flagstones + **`F_SKY1` overcast Phobos cloud & craggy mountain silhouette skybox** scrolling smoothly across 360 degrees.
  - `AR_SEC_COMPUTER (2)`: Classic E1M1 royal blue carpet (`FLAT14`) beneath the CRT terminals.
  - `AR_SEC_ARMOR (3)`: Industrial grating over animated glowing green nukage channel in the NE Armor Alcove.
  - `AR_SEC_EXIT (4)`: Armored exit chamber floor with crimson hazard trim.

### 2.3 Real Z-Buffered Billboards (`zbuf[160]`), Animated Enemies & Pickups
- **160-Column Z-Buffer:** Records minimum perpendicular wall/door depth per 2-column pair (`zbuf[160]`) so all sprites clip accurately behind walls and parting blast-door leaves with zero bleed.
- **Back-to-Front Sorted Billboards (16×16 palette-indexed, floor-anchored):**
  - **Imp (`AR_ENEMY_IMP`):** Spiky brown demon with glowing red eyes, 2-frame walk cycle, raised-claw fireball attack stance, red-white hit-flash, death collapse corpse, and dodgeable glowing orange plasma fireballs.
  - **Zombieman (`AR_ENEMY_ZOMBIE`):** Green-armored space marine zombie with helmet, rifle, 2-frame walk cycle, muzzle-flash attack stance, hit-flash, and death collapse.
  - **Collectibles:** Medkit (`+25 HP`, white case with bold red cross), Shotgun Shells (`+4 AMMO`, olive crate with 4 red/brass shells), and Green Security Armor (`+50 ARMOR`, emerald Kevlar vest, absorbs 50% of incoming damage).

### 2.4 Metallic `STBAR` HUD, Animated Doomguy Face, Shotgun & Wireframe Automap
- **`640×64` Metallic Beveled `STBAR` (`y = 416..479`):** Four dark steel inset wells (`AMMO`, `HEALTH %`, `ARMOR %`, `E1M<n> / K:<kills> / SFX`) rendered with chunky beveled blood-red DOOM numerals (`k_ar_doom_digits[11][11]`, `2×`) flanking a centered recessed **`80×64` Doomguy Mugshot Bay** (`16×18` pixel art upscaled `3×` with idle left/right glance, evil grin on pickups, pain wince on hit, progressive low-HP bruising/blood, and KO state).
- **First-Person Centered Shotgun (`32×26` upscaled `4×`):** Smooth figure-8 walking bob, jagged multi-layer fiery muzzle flash with flying sparks, pump-action kickback with ejecting red/brass shell casing, and automatic backup Pistol silhouette when `ammo == 0`.
- **Toggleable Green Wireframe Automap (`DISP`):** Translucent scanline backdrop with explored-cell discovery bitmask (`explored[16]`), green wireframe walls, yellow doors, red exit marker, cyan pickups, red enemy blips, and white directional player arrow.

---

## 3. Ver. `2.01` Gated Hardware Speaker SFX (`adf_sys_request`)

Audio cues are queued lock-free by `ar_doom_step()` and dispatched solely on the background worker thread (`arcade_worker_step`, after releasing `state_lock`) with a 4-tick UIPC cooldown via verified Ver. `2.01` `adf_sys_request`:

| Symbol | Ver. `2.01` `appFw.so` VA | Purpose / Runtime Guard |
|---|---|---|
| `APPFW_ADF_REQUEST` | `0x034C7D98` | Speaker sound IPC (`adf_req_in`: `kind_id`, `arg1=1`, `sync=1`), 6-word prologue guard (`0xA9BE7BFD`) |
| `APPFW_GETTER_SILENT_MODE` / `OFF` | `0x028680BC` / `0x07E6F140` | Live Silent Mode (`0 = SILENT_ON` muted, `1 = SILENT_OFF` audible), 5-word prologue guard |
| `APPFW_GETTER_AUDIO_SIG` / `OFF` | `0x0286CDE8` / `0x07E735B8` | Live Audio Signals (`0 = ON`, `1 = SHUTTER_ONLY`, `2 = OTHER_ONLY`, `3 = OFF`), 5-word prologue guard |

Cue mapping (verified against Ver. `2.01` `/usr/share/avsystemsound/beeplist.txt`):
- `AR_SFX_SHOT` -> `KindID 2` (`BEEP_ID_SHA`)
- `AR_SFX_DOOR` -> `KindID 3` (`BEEP_ID_KASHA`)
- `AR_SFX_PICKUP` -> `KindID 4` (`BEEP_ID_FORCUSLOCK`)
- `AR_SFX_KILL` -> `KindID 5` (`BEEP_ID_RECSTART`)
- `AR_SFX_HURT` -> `KindID 6` (`BEEP_ID_RECSTOP`)

SFX are strictly muted whenever camera Silent Mode is ON, Audio Signals is OFF, the channel group is disabled (`SHUTTER_ONLY` vs. `OTHER_ONLY`), user mute (`Fn`/`ISO`) is enabled, recording is active, or outside live booted camera runtime.

---

## 4. Camera Controls (Sony ILCE-7CM2)

| Camera Control | Action in Mini-DOOM 3D |
|---|---|
| **D-Pad Up / Down** | Move Forward / Backward (with smooth walk bob & auto-opening blast doors) |
| **D-Pad Left / Right** or **Front/Rear/Control Wheel** | Smooth Turn Left / Right |
| **Drive / WB** | Strafe Left / Strafe Right (dodge Imp fireballs) |
| **Center (ENTER) / C2 / Trash** | Fire Shotgun (falls back to Pistol at 0 shells) |
| **C1** | Open Blast Door / Flip Exit Switch when facing one; otherwise Fire Shotgun |
| **AF-ON / AEL / Focus Hold** | Open Blast Door / Flip Exit Switch |
| **DISP** | Toggle Translucent Green Wireframe Automap |
| **Fn / ISO** | Toggle Speaker SFX Mute |
| **MENU / REC / PLAY** | Instant clean auto-exit, restore `hideCpWidget(0)`, 2-frame wipe & pass key through to Sony |

---

## 5. Verification Evidence & Staged Artifact Manifest

| Gate | Result |
|---|---|
| Host x86_64 Zig/Clang (`-O2 -Wall -Wextra -Werror`) | **PASS** — `1,163,319` assertions |
| Host x86_64 Ubuntu GCC 13.3.0 (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`) | **PASS** — `1,163,319` assertions (`0` warnings) |
| WSL2 QEMU AArch64 Cortex-A53 (`test_arcade_optin_v1_a64` + real ARM64 cave exec) | **PASS** — `1,163,363` assertions |
| Capstone PIC / ISA Audit (`pb_block`) | **PASS** — `43,696 B`, `9,360` insns, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` ABS64, `0` NVRAM, lock-free `arcade_get()` |
| Capstone AP RX Cave Audit (`0x01655400`) | **PASS** — `232 B <= 256 B`, `56` insns, `0` ADRP, `0` LSE, `0` FP/SIMD, `0` SVC |
| `c2_level_run.py --selftest` (Levels 36 / 37 / 38) | **PASS** — `36/36` × 3 |
| Global Collision & Static Live-Leaf Anti-Leak Audit (`audit_all_collisions.py`) | **PASS** — `0` overlaps across all peer headers, `0` Section 1B ptrs, `0` leaks |
| Layer-1 WSL2 QEMU Coexistence Smoke (`13`-module stack) | **PASS** — `12/12` `pb_callbacks`, `1,425` leaves / `5,823` rows, `0/962` live-leaf leaks, `13/13` clean put-back (`appfw_restored=True`, `cp_diff=0 B`) |
| Visual Proof Render (`640×480` RGBA4444 -> RGB) | Verified `.build_work/build_arcade_optin_v1/doom_preview.ppm` (`921,615 B`) & `doom_preview.png` (`14,124 B`) |

### Staged Output Binaries (`.build_work/build_arcade_optin_v1/out/`)

| Artifact | Size | Cap | SHA-256 |
|---|---:|---:|---|
| `libJit_c2_level36_arcade_optin_c2_v1.so` | `54,880 B` | `65,520 B` | `7eefd3560e55e207b68f44a3a249aca78aabffab8f1a4d2bdacb5f3e4b4aee10` |
| `libJit_c2_level37_arcade_optin_c2_v1.so` | `56,912 B` | `65,520 B` | `94595b93df7a4ad39f2b744862c847bc542224f6dab4b4ade5a20c7b0e34e266` |
| `libJit_c2_level38_arcade_optin_c2_v1.so` | `57,072 B` | `65,520 B` | `afb01dba76e6075562da17dc989b462b63ad6a37344bb5e972604fe8119610e3` |
| `pb_block` (`expected_pb_arcade_optin_c2_v1.h`) | `43,696 B` | — | `3d5a8184d9d95e11d517f61a02cf2aee1776c8865e2f62e85f3fb3b02e80d592` |
