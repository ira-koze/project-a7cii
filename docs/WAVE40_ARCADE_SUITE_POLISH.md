# Wave 40 — Full Camera Arcade Suite Polish & Unified Speaker SFX (`arcade_optin_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, ARMv8.0-A Cortex-A53)  
**Module:** `arcade_optin_c2_v1` (Levels 36 / 37 / 38, strictly opt-in `--arcade`, default OFF)  
**Safety Profile:** 100% volatile RAM-only · `0` NAND · `0` NVRAM · `0` ADRP · `0` ARMv8.1 LSE · `0` FP/SIMD · `0` `R_AARCH64_ABS64` / `.data.rel.ro` / Section 1B pointers · `<= 65,520 B` per `.so` · Mach-O (`aarch64-macos`) `HOST_TEST` clean

---

## 1. Overview

Following real-silicon validation of `arcade_optin_c2_v1` and user feedback requesting that every sibling arcade mode match `Mini-DOOM 3D` in visual craft and speaker audio feedback, Wave 40 elevates all four non-DOOM modes inside `arcade_optin_core.h` & `arcade_optin_block.c` to the same iconic retro arcade cabinet standard while keeping **Mini-DOOM 3D (Mode 1)** 100% pixel-identical and preserving all Ver. `2.01` hardware safety guards:

- **Mode 1 (`Mini-DOOM 3D`) — 100% Intact:** Zero visual or gameplay regression (exact `14,124 B` 640×480 E1M1 preview PNG match).
- **Mode 2 (`Digital Rain`) — Phosphor CRT Arcade Cabinet:** Upgraded with foreground phosphor head bloom, interactive `DATA SURGE` horizontal scanline shockwave + spark burst, `DISP` 3-way CRT phosphor color cycling (`CRT:GRN` / `CRT:AMB` / `CRT:CYN`), floating beveled status banner, `640×64` metallic beveled cabinet STBAR (`SPEED`, `SURGE`, `BAUD`, `SFX:ON/OFF`) with a live animated **Dual-Trace CRT Oscilloscope** center bay, and gated speaker SFX.
- **Mode 3 (`Rain Over LiveView`) — Transparent Alpha=0 Overlay:** Preserves transparent `alpha=0` background and `ar_fb_px_under_hud` Sony HUD protection while adding phosphor-green surge shimmer waves, HUD-safe surge sparks, and gated speaker SFX.
- **Mode 4 (`Cinema Snake`) — Emerald CRT Arcade Cabinet:** Upgraded with an emerald CRT scanline bezel + toggleable grid (`DISP`), 3D-lit beveled glowing snake with directional eyes + animated flickering crimson forked tongue + tapered tail, glowing crimson cinema apple with pulsing halo & leaf stem, timed **Golden Film Reel** (`+50` pts + top-bezel countdown bar), `2X`/`3X`/`4X` combo chain + impact spark bursts, red/gold edge vignette flashes, `640×64` metallic beveled cabinet STBAR with a live reactive **Emerald Viper Mascot** center bay (tracking travel direction, happy chomp grin on eat, KO red X-eyes on Game Over), and gated speaker SFX.
- **Mode 5 (`Lens Breakout`) — Metallic Aperture Arcade Cabinet:** Upgraded with a deep synth-indigo neon perspective grid + reactive wall bounce rails, **2-Hit Armored Metallic Titanium Bricks** (row 0 on Stage 1, rows 0–1 on Stage 2+) with corner rivets, gold crest, and visible fracture cracks when damaged, 3D-lit beveled neon glass rows, falling beveled power-up capsules (`WIDE` paddle `+28 px`, `+100` `BONUS`, `+1` `LIFE`), progressive in-stage speed-up, glowing plasma orb with 4-frame motion trail (shifting fiery orange-gold on `3X+` combo), knurled aluminum aperture-ring paddle with impact glow, shatter spark debris, `640×64` metallic beveled cabinet STBAR with glowing beveled life orbs and a live reactive **G-Master Lens Aperture Diaphragm** center bay, and gated speaker SFX.

---

## 2. Compact Register-Only `ar_fb_t` Architecture (Fitting Inside `<= 65,520 B`)

To deliver DOOM-grade visuals across all 5 active modes inside the strict `65,520 B` `.so` cap with `0` FP/SIMD and `0` `.data.rel.ro` pointer tables:

1. **Register-Only `ar_fb_t` Draw ABI:** Internal primitives (`ar_fb_fill`, `ar_fb_bevel`, `ar_fb_text`, `ar_fb_num`, `ar_fb_stbar_chassis`, `ar_fb_banner`, `ar_fb_sparks`, `ar_fb_edge_flash`, `ar_fb_gameover`) accept a single `const ar_fb_t *fb` register instead of 5 separate framebuffer arguments, eliminating stack argument spills across DOOM and all 4 upgraded modes (saving `> 10 KB` of AArch64 PIC code!).
2. **Shared DOOM-Grade Cabinet Assets (Zero Duplicate ROM Tables):**
   - `ar_fb_num` reuses DOOM's `k_ar_doom_digits[11][11]` with a compact 48-byte `k_ar_num_pal[6][4]` color-theme table (DOOM Red, DOOM Warn, Emerald CRT, Cabinet Gold, Electric Cyan, Amber CRT).
   - `ar_fb_stbar_chassis` renders the exact `640×64` riveted metallic beveled chassis and 4 inset wells across DOOM (`accent=0`), Digital Rain, Cinema Snake, and Lens Breakout.
   - `k_ar_banners[14]` stores all floating combo/status banners as a flat pointer-free `.rodata` struct array (`0` `R_AARCH64_ABS64`, `0` `.data.rel.ro`).
3. **Pure-Integer Q4 Impact Spark Engine (`ar_spark_t`, 12 B/slot × 16 slots):** Deterministic xorshift32 radial burst spawner, Q4 velocity + optional gravity + drag integrator, and arena-clipped (or `under_hud`-preserving) fading renderer.
4. **Mach-O (`aarch64-macos`) `HOST_TEST` Compatibility:** Guarded `__attribute__((section(".text.1avail")))` in `arcade_optin_block.c` with `#ifndef HOST_TEST` and marked host-only static helpers `__attribute__((unused))` under `#ifdef HOST_TEST`, passing `zig cc -target aarch64-macos -DHOST_TEST=1 -O2 -Wall -Wextra -Werror` cleanly on both `test_arcade_optin_v1.c` and standalone `arcade_optin_block.c`.

---

## 3. Unified Gated Hardware Speaker SFX (`adf_sys_request @ 0x034C7D98`)

`arcade_worker_step` drains `sfx_pending` & `sfx_muted` uniformly across **all 5 active modes** and dispatches through DOOM's proven worker-thread, 4-tick cooldown, Silent-Mode (`0x07E6F140`) / Audio-Signals (`0x07E735B8`) / REC / User-Mute (`Fn`/`ISO`) gated `adf_sys_request` path (`0` NVRAM!):

| Mode | `AR_SFX_SHOT` (KindID 2 `SHA`) | `AR_SFX_DOOR` (KindID 3 `KASHA`) | `AR_SFX_PICKUP` (KindID 4 `FOCUSLOCK`) | `AR_SFX_KILL` (KindID 5 `RECSTART`) | `AR_SFX_HURT` (KindID 6 `RECSTOP`) |
|---|---|---|---|---|---|
| **Mini-DOOM 3D** | Shotgun / Pistol fire | Blast door slide | Medkit / Shells / Armor | Enemy kill / Wave clear | Player hurt / Death |
| **Digital Rain / LiveView** | Data Surge pulse | CRT phosphor color cycle | Rain speed up / down | — | — |
| **Cinema Snake** | — | CRT grid toggle / Restart | Apple eat / 2X–3X combo | Speed-up / 4X / Golden Reel | Wall / Self crash |
| **Lens Breakout** | Ball launch / serve | Paddle bounce / Armor clang | Brick shatter / 2X–3X | Power-up / 4X / Stage clear | Ball lost / Game Over |

---

## 4. Camera Controls (All Modes)

| Camera Control | Mini-DOOM 3D | Digital Rain / LiveView | Cinema Snake | Lens Breakout |
|---|---|---|---|---|
| **D-Pad / Control Wheel** | Move & Turn | Speed 1X–4X | Steer (anti-180 guard) | Move Aperture Paddle |
| **Center / C2 / Trash** | Fire Shotgun / Pistol | Data Surge Shockwave | Restart after Game Over | Serve Ball / Restart |
| **DISP** | Toggle Wireframe Automap | Cycle CRT Phosphor (Mode 2) | Toggle Emerald CRT Grid | Toggle Neon Grid |
| **Fn / ISO** | Toggle Speaker SFX Mute | Toggle Speaker SFX Mute | Toggle Speaker SFX Mute | Toggle Speaker SFX Mute |
| **MENU / REC / PLAY** | Instant clean auto-exit + restore `hideCpWidget(0)` + 2-frame OffBitmap wipe + pass through |

---

## 5. Verification Evidence & Staged Artifact Manifest

| Gate | Result |
|---|---|
| Host x86_64 Zig/Clang (`-O2 -Wall -Wextra -Werror`) | **PASS** — `1,163,516` assertions (`0` warnings) |
| Host x86_64 Ubuntu GCC 13.3.0 (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`) | **PASS** — `1,163,516` assertions (`0` warnings) |
| macOS Mach-O (`zig cc -target aarch64-macos -DHOST_TEST=1 -O2 -Wall -Wextra -Werror`) | **PASS** — `test_arcade_optin_v1.c` & standalone `arcade_optin_block.c` (`0` warnings) |
| WSL2 QEMU AArch64 Cortex-A53 (`test_arcade_optin_v1_a64` + real ARM64 cave exec) | **PASS** — `1,163,560` assertions |
| Capstone PIC / ISA Audit (`pb_block`) | **PASS** — `51,792 B`, `11,196` insns, `0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` ABS64, `0` `.data.rel.ro`, `0` NVRAM, lock-free `arcade_get()` |
| Capstone AP RX Cave Audit (`0x01655400`) | **PASS** — `232 B <= 256 B`, `56` insns, `0` ADRP, `0` LSE, `0` FP/SIMD, `0` SVC |
| `c2_level_run.py --selftest` (Levels 36 / 37 / 38) | **PASS** — `36/36` × 3 |
| Standalone `tools/audit_all_collisions.py` | **PASS** — `73` mode profiles, `61` `expected_pb_*.h` PIC-ptr clean, `0` collisions, `0` `.rela.dyn` overlaps, `0` live-leaf leaks |
| Layer-1 WSL2 QEMU Coexistence Smoke (`13`-module stack) | **PASS** — `12/12` `pb_callbacks`, `1,425` leaves / `5,823` rows, `0/962` live-leaf leaks, `13/13` clean put-back (`appfw_restored=True`, `cp_diff=0 B`) |
| Visual Proof Renders (`640×480` RGBA4444 -> PNG, visually inspected) | Verified `.build_work/build_arcade_optin_v1/{doom,rain,snake,breakout}_preview.png` |
| Bytecode Hygiene | **PASS** — `0` `.pyc` files |

### Staged Output Binaries (`.build_work/build_arcade_optin_v1/out/`)

| Artifact | Size | Cap | SHA-256 |
|---|---:|---:|---|
| `libJit_c2_level36_arcade_optin_c2_v1.so` | `62,976 B` | `65,520 B` | `dae28da210de874e885b87813f4ade998245826da5c7a5f9628d26d0d1e2c8e3` |
| `libJit_c2_level37_arcade_optin_c2_v1.so` | `65,008 B` | `65,520 B` | `838672e63d13e6b3a6293af59488b3eeb61d3fde2af998547ed3ad121e4050d8` |
| `libJit_c2_level38_arcade_optin_c2_v1.so` | `65,168 B` | `65,520 B` | `819306b05d82fffcbbf9204bfabbb2b5aaa9c327a17dc85dc7c9affe6af45ba9` |
| `pb_block` (`expected_pb_arcade_optin_c2_v1.h`) | `51,792 B` | — | `eb7ee3db5d2cbaf8ddf335f0ec70732312dcdce1036870f470dcdc33da7e89bc` |
