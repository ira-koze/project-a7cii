# Wave 10–Wave 15 — Features, Suite Plan & QEMU Smoke Harness (ILCE-7CM2 Ver. 2.01)

> **Wave 15 `"CINEMA LAB"` Flagship Suite & High-FPS CinemaScope / Uncropped FF `4K 60p`:** See [`WAVE15_CINEMA_LAB_AND_FF60P.md`](WAVE15_CINEMA_LAB_AND_FF60P.md) for the complete Wave 15 35-step plan, 9-mode Scopes v2, Frame Guides & NEON Matte, `"Cinema Lab"` Main-Menu Hub, 9 Atomic Film Recipes, 16-slot RAM MLUT + `push_mlut_cube.py`, Focus Rack, Mode A `S35 4K 2.4:1 @ 50p/60p`, and Opt-In Lab R&D (`--lab-ff60p*` / `--lab-pal50-ff`) 4-step bench gate protocol.

Wave 10 adds five in-camera features and a host-only QEMU AArch64 smoke harness; Waves 11–13 harden live hardware workflows, Focus Map, Shutter Angle, and Imola2 underflow grace; **Wave 14 + Wave 14.1 Hotfix** delivers six major live-silicon breakthroughs; **Wave 15** expands `--mode multi` to **35 steps** (`11` L36 telemetry menus, `142` pinned custom helpers, `25/25` QEMU AArch64 profiles PASS):
1. **`og_menu[_pal]_c2_v1` & `xpan_stills_c2_v1` (WBI Power-Switch CP-Reload Self-Heal & RED Toast):** Proved `upm.ko` `k_upm_off_factor_handler_inacting_cp` powers CP completely OFF on normal power-switch OFF/APO while AP LPDDR4 (`im.elf`, `libmpr.so`, `av-cam.bin`, L37 blocks) survives in self-refresh. `og_menu` now checks `og_multi_cp` hooks first: on stock CP reload it makes 0 CP DMA writes, self-heals `av-cam.bin` + `libmpr+0x459f00` + `d->last` back to `Off 16:9` (preventing `moov`/`SPS` mismatch!), and emits `OG_ERR_CP_RELOADED = 19`; on awake reg desync it probes hardware truth and auto-recovers. `xpan_stills` adds atomic `pending_alias` coalescing, `XPAN_ERR_CP_RELOADED = 12` self-heal (`mode=0` + `clear_ticks=2`), a high-priority **3.0 s RED `"CP RELOADED - RE-APPLY SUITE"`** toast for both `xpan_stills` & `og_menu`, and crisp per-commit Pano toasts.
2. **NEW `markers_og_c2_v1` (L19/20, `--no-markers-og`, 0 paid licenses):** Pure `appFw.so` RX cave (`0x016573e0..0x016575f4` & `0x01657c10..0x01657d4c`, 3 ordered 4 B hooks at `0x02d4557c`, `0x023d3aa8`, `0x023d5c50`, strictly Movie `sysmode == 3`): dynamically frames all 15 Sony Aspect Markers, Safety Zone 80%/90%, Guideframe, Center Marker, red REC border & **free Grid Lines `1..4` ONLY** (never touching paid Custom Grid Lines `5..8` / `LICENSE_TYPE_GRIDLINE`!) across LCD/EVF/HDMI + live DSQ (`100%` stock pass-through in Mode 0 `Off 16:9`, Stills & Playback).
3. **`film_rolls_c2_v1` (Wave 14.1 Hotfix — 14 Proven Regions + `HasIsoGam` AE Safety + `dsb sy` Barriers + `dw[15]` Preflight Diag + Pure-RAM CL Bounce):** Removed Region 14 (`0x01109188`, `GamDir[41..44]`) after proving `SetupGamParams` (`0x0042b3bc`) always uses Movie slot `[6]` (already updated by Region 1 `0x00e08790`) while `HasIsoGam` (`0x00ad7404 -> 0x0088574c` AE metering) requires `GamDir[41..44][0..5] == NULL` (`HasIsoGam == 0`); aligned Region 3 (`GamDir[15..16]`) to Sony's Movie slot-6 convention; added `dsb sy` DMA barriers; packed `0xE0000000 | (reg<<24) | (off<<12) | (flags<<8) | got_byte` preflight diagnostics into `dw[15]` on `FILM_ERR_PREFLIGHT (8)` (decoded by `tools/dump_wave10_telemetry.py`); and retained pure-RAM `cur_cl -> ST(0) -> cur_cl` dirty-cache bounce (`0` NVRAM) + `1.00×` Photo==Movie parity (`0.00` gray drift, `0` clip, min `5.72 dE2000`).
4. **`stills_fx_c2_v1` (Direct DCT-Domain Seamless 35mm Grain & Hybrid Highlight-Only NEON Halation):** Replaced heavy spatial hash noise with precomputed coprime periodic band-limited silver-halide tiles (`13×13` + `17×17`, `lcm = 1,768 px`, 48 KB L2-hot) injected directly into zigzag DCT bins (`0` IDCT/FDCT for `35mm Fine`/`Classic` -> **`~0.7–0.85 s`** est. Cortex-A53!), plus conservative DCT highlight scanner skipping IDCT/halation/FDCT on dark strips (`~1.0–1.35 s` for `35mm 800T+Hal`, down from `4.48 s`!), **2× smaller JPEGs**, `1c == 4c` bit-exact.
5. **`play57proxy_c2_v2` (Wave 14.1 Hotfix — Cave 2 Hook #23 `RecvCallbackDecOpenComplete` `0x103740` + State-8 `INTERNAL_PAUSE` EOF Reopen Fix + `720p 24.00p` Fix + Zero-Wedge No-Proxy Recovery):** Expanded Cave 2 (`0x09be00..0x09c090`, 656 B padded inside dead factory UART benchmark, 12 B `.bss` tail `0x459f20` `{open_fmt, reopen_flag, reopen_open_pending}`): added Hook #23 `cave2_hook_decopen_cmp` (`0x103740`) to promote `{2,4,5,8} -> 1 (PREPARATION)` and invoke `SendMovieReaderStart(0)` during cross-codec reopens; fixed `cave2_hook_decstop_cmp` (`0x102df0`) to preserve `reopen_flag` on state `8` (`INTERNAL_PAUSE` clip EOF) instead of wiping it and wedging `s_state = 7`; retains `SetDecCloseParam` (`0x102b7c`) flicker guard, `0x10c9a8` `720p 24.00p` `sp=0x34->0x11` fix, and zero-wedge No-Proxy recovery.
6. **Prior Wave 13 Foundations Retained:** `focusmap_og_c2_v1` (`0x00a45344`, 45/45 OG Focus Map), `scope_osd_c2_v1` (full OG/CS/EVF/DSQ viewport + `352×20` IRE legend), `shutter_dial_c2_v22` (canonical `180° -> C2 -> 1/50`, `0` ghost tables), and `avdec_og_c2_v2` (VIPT 90-vsync underflow grace).

Every runtime module is **volatile RAM-only** (zero NAND, zero NVRAM / `Backup_write` writes) and is undone by a 10–15 s battery pull or the reverse-order Level 38/20/17 Put-Back.

> [!NOTE]
> Paths below use `<MOD_ROOT>` for your local working directory. Set two environment variables once per shell: `A7CII_MOD_ROOT` (= `<MOD_ROOT>`) and `A7CII_PYTHON` (your Python interpreter, e.g. the kit's virtual-env `python.exe`). No Sony firmware, keys, or compiled blobs are shipped in this repository; build everything locally from your own Ver. `2.01` update file.

---

## 1. Feature Table

| Feature | Modules (Levels) | Camera Menu Path | Options | RAM-only |
| --- | --- | --- | --- | :---: |
| **6-Mode Live Open Gate & CinemaScope + native high bitrates** | `og_multi_cp[_pal]_c2_v1` (L16/17), `og_multi_file[_pal]_c2_v1` (L19/20), `og_menu[_pal]_c2_v1` (L36/37/38) | Stills dial: `MENU > Shooting > Image Quality/Rec > Open Gate`, Stills Main 1 `(1,19)`, Stills Fn, Stills Custom Key | `Off 16:9` · `4K 3:2` · **`4K 2.4:1` (`3840×1600`, Wave 11)** · `5.7K 3:2` · `5.7K 2.4:1` · `6.9K 2.4:1` | Yes |
| **Universal EVF + LCD + HDMI De-Squeeze** | `evffill_c2_v1` (L16/17), `dsqmenu_c2_v2` (L36/37/38) | `MENU > Setup > Display Option > De-Squeeze Display`, Movie Main 2, Fn, Stills & Movie Custom Key | `Off` (default) · `1.33x` · `1.5x` · `1.6x` · `1.8x` · `2.0x` · `1.33x V` · `1.5x V` · `1.6x V` · `1.8x V` · `2.0x V` | Yes |
| **Sony Native Focus Map 45/45 Open Gate Fix** | `focusmap_og_c2_v1` (L16/17, Wave 13) | Native Sony `Focus Map` (`--no-focusmap-og` to skip) | Full `45/45` edge-to-edge in `3:2` OG, stock-identical in `16:9`, `0` bar bleed in `2.4:1` (`0x00a45344: bls -> b`) | Yes |
| **Full Open Gate `3:2` & CinemaScope `2.4:1` Shooting Markers & Free Grid Lines** | `markers_og_c2_v1` (L19/20, Wave 14) | Native Sony `Marker Display` & free `Grid Line` (`--no-markers-og` to skip) | All 15 Aspect Markers, Safety Zone 80%/90%, Guideframe, Center Marker, red REC border & free Grid Lines `1..4` ONLY (0 paid licenses), LCD/EVF/HDMI + live DSQ | Yes |
| **6-Mode Zero-Ghosting NEON Cinema Scopes OSD** | `scope_osd_c2_v1` (L36/37/38, Wave 13) | `MENU > Setup > Display Option > Cinema Scopes`, Main 1/2, Movie Custom Key | `Off` · `Waveform` · `Vectorscope` · `Histogram` · `False Color` (ARRI Key) · `IRE Spectrum` (11-band) + `352×20` IRE Legend Bar under HUD, full `640×480` OG / `640×300` CS / EVF / De-Squeeze viewport | Yes |
| **Live Custom Film Rolls (Photochemical v2, Photo==Movie)** | `film_rolls_c2_v1` (L36/37/38, Wave 14.1) | `MENU > Shooting > Shooting Display > Film Roll` (Stills & Movie) | `Stock Sony` · `Fuji/Ricoh 6` · `Kodak/Cine 6` (14 proven regions + `HasIsoGam` AE safety + `dsb sy` barriers + `dw[15]` `0xE0000000` diag + CL dirty-cache bounce + 1.00× Photo==Movie parity) | Yes |
| **XPAN / 2.35:1 Pano Crop Stills + 60 fps OSD Toasts** | `xpan_cp_c2_v1` (L16/17), `xpan_stills_c2_v1` (L36/37/38, Wave 14) | `MENU > Shooting > Image Quality/Rec > Pano Crop` (Stills only) | `Off` · `65:24 XPAN` · `2.35:1` (`pending_alias` coalescing + `XPAN_ERR_CP_RELOADED = 12` self-heal + 3.0 s RED CP-reload toast + crisp Pano toasts) | Yes |
| **Stills Film FX & 33 MP Double Exposure (Direct DCT Grain + Hybrid NEON Halation)** | `stills_fx_c2_v1` (L36/37/38, Wave 14) | `MENU > Shooting > Shutter/Silent > Stills Film FX` + Stills Custom Key (`C1`/`C2`/`C3`) | `Off` · `35mm Fine` (`~0.7–0.85 s`) · `35mm Classic` (`~0.7–0.85 s`) · `35mm 800T+Hal` (`~1.0–1.35 s`) · `Double Exp` (`<=48 MB`) · `Anamorph 1.33x/1.6x` (2× smaller JPEGs, `1c==4c` bit-exact) | Yes |
| **QEMU smoke harness** | `tools/qemu_smoke/` (host only) | — | `--mode <m>`, `--all-modes`, `--strict-pins` | n/a |

### Feature notes (Wave 11 Updated)

- **Open Gate 6-Mode & CinemaScope (`4K 2.4:1`, `5.7K 2.4:1`, `6.9K 2.4:1`):** Visual order is `Off 16:9` (`577`), `4K 3:2` (`578`), **`4K 2.4:1` (`1538`, `3840×1600`, plays back natively on Imola2 without Proxy)**, `5.7K 3:2` (`579`), `5.7K 2.4:1` (`1541`), `6.9K 2.4:1` (`1545`). Stage-2 `og_multi_cp` crops true centered `1:1` square-pixel `2.4:1` in both Full-Frame (`7008×2920`) and Super35 (`4608×1920`), with exact `2.4:1` letterbox framing on LCD, OLED EVF, and HDMI. `og_commit()` uses atomic `pending_alias` coalescing so rapid scrolling on `0x00d4` popups never drops the final click.
- **Native bitrates & playback fixes in `--mode multi`** (no `--pro-bitrate` needed):
  - `Off 16:9` / `4K 3:2` / `4K 2.4:1`: 4K Pro Bitrate `200M` (**HEVC L5.2 `0x9c`** on `4:2:0` 10-bit to prevent L5.1 160M HRD overflow, matched by `play2560_c2_v2` `hvcC`), `280M` (50/60p 10-bit HS), `150M` (8-bit S), plus **100% stock Sony `16M` 10-bit HEVC L4.1 Proxy** (fixes Wave 10 `>4K` proxy playback). `avdec_og_c2_v2` also patches `XAVC S-I` `entry[1] @ 0xbfe2dc -> 4096×2560`.
  - `5.7K 3:2` / `5.7K 2.4:1` / `6.9K 2.4:1`: `100M`/`140M` Rec Settings record at **300 Mbps** and `50M`/`60M` (PAL `45M`/`75M`) at **190 Mbps**, with stock `16M` Proxy playback via `play57proxy_c2_v2`.
- **De-Squeeze v2** works in Open Gate 3:2/2.4:1 Movie, 16:9 Movie and Stills (`3:2`, `4:3`, `16:9`, `1:1`), on the **OLED EVF (`1024×768`)**, rear LCD (`720×480`) and HDMI, keeping AF/Eye-AF/Tracking frames visible and defaulting to `Off`.
- **Film Rolls (Wave 11):** Relocated `FL2`/`FL3` `GamTblData` (`3,456 B`) from `0x010ffbc0` (which collided with `cpapp`'s live runtime ring buffer) to unused `BLK13` zero banks `0x0179b100..0x0179be80` (14 regions total), fixed `0x3528804` converter + `HAITA[0x066b][17..18]`, and added immediate volatile LiveView color refresh (`0x2506ff0`/`0x2506218`, `0` NVRAM).
- **Pano Crop + 60 fps Cinema OSD Toast Engine (Wave 11):** Fixed stuck-menu freeze by passing `x20` (`gfxeng + 0xb0`) to `libObj + 0x1133e4` `PrepareSwap`, upgraded `read_active_screen_id()` to top-most `ScreenManager` z-order, added full-screen `OffBitmap` invalidation (`0x12e478`), and embedded a zero-extra-hook **60 fps Cinema OSD Toast Engine** showing live banners for Creative Look / Film Roll, Open Gate, Pano Crop, De-Squeeze, and Stills Film FX.
- **Stills Film FX (Wave 11):** Fixed BIONZ XR hardware **headerless-SOI (`FF DB`)** JPEG buffers (`main_jpg` `0x676` & `screen_nail + 0xa4` `0x675`, preserving `had_soi` scatter-gather invariant), moved hook to single `mpr::RecordStill` choke point `0x34d40f0 -> 0x357c9f0`, raised Double Exposure & staging limit to **`48 MB`** (33 MP Extra Fine `4:2:2`), and wired **Stills Custom Key** (`C1`/`C2`/`C3` via `Shooting > Shutter/Silent > Stills Film FX`). Shoot `RAW + JPEG` for an untouched `.ARW` master alongside every Film-FX `.JPG`.
- **Shutter Angle / Big6 / Sleepers / Cine EI (Wave 11):** Fixed Shutter Angle `ExposureMode` bitmask `0x06318000u` (`Movie/S&Q/TL` `S` & `M`) + automatic `Flex Tv` Auto→Manual (`0x2608164`); unlocked Big6 `Shooting Screen` container (`0x5a66ba4`) + volatile auto-default `Swipe Down` (`0` NVRAM via `0x2a6c730 -> nop`) + `Swipe Down` on Movie Fn; removed dead `MonOffDurRec` (14 sleepers) & Stills-only gated `Shoot. Timing Display`; added Cine EI Peaking coring `Tramp3` (`0x34e8118 -> 0x1657b60`).

---

## 2. Suite Step Plan (`--mode multi`, NTSC — 29 steps)

PAL (`--pal`) uses the `_pal` variants and `ogsq880_c2_v1` for step 2.

| # | Lvl | Module | Purpose | Skip flag |
| ---: | ---: | --- | --- | --- |
| 1 | 13 | `dmmwb4688_c2_v1` | Full-height DMM pool (cold boot, Stills) | — |
| 2 | 5 | `ogsq_c2_v1` | Open Gate sensor records | — |
| 3 | 16 | `og_multi_cp_c2_v1` | 6-mode CP rate/scaler/YC stubs + centered `1:1` `2.4:1` Stage-2 crop | — |
| 4 | 19 | `og_multi_file_c2_v1` | 6-mode `libmpr` resolver + mode-independent `5.7K`/`6.9K` parse + 4K Pro Bitrate + stock `16M` Proxy | — |
| 5 | 16 | `lcdfill_c2_v2` | Rear-LCD 3:2 fill | — |
| 6 | 16 | `evffill_c2_v1` | EVF/LCD/HDMI coherent RW aspect (`0x1157d0`/`0x115780`) + De-Squeeze + AF helper | `--no-dsq` |
| 7 | 16 | `focusmap_og_c2_v1` | Sony Native Focus Map `45/45` Open Gate Fix (`0x00a45344: bls -> b`, Wave 13) | `--no-focusmap-og` |
| 8 | 19 | `markers_og_c2_v1` | Full Open Gate `3:2` & CinemaScope `2.4:1` Shooting Markers & free Grid Lines `1..4` (0 paid licenses, live DSQ, Wave 14) | `--no-markers-og` |
| 9 | 19 | `play2560_c2_v2` | All-OG `chk_h6` + `L5.2`/`L6.0` HEVC + `Mp4Valid_4K` aspect playback gates | `--no-play2560` |
| 10 | 19 | `avdec_og_c2_v2` | Imola2 decoder (`4096×2560` LongGOP/S-I + `1920×1280`) + 90-vsync underflow grace (VIPT, Wave 13) | `--no-play2560` |
| 11 | 19 | `play57proxy_c2_v2` | `>4K` Proxy redirect + Cave 2 cross-codec reopen (`0x103740` Hook #23 + state-8 EOF fix + `0x459f28`) + `720p 24p` fix + `0x459f10` bridge (Wave 14.1) | `--no-play57proxy` |
| 12 | 37 | `dsqmenu_c2_v2` | 11-choice De-Squeeze menu + `0x459f10` PB aspect bridge (`PB_ASPECT_REG 0x001157d0`) | `--no-dsq` |
| 13 | 37 | `og_menu_c2_v1` | 6-mode Open Gate menu (WBI CP-reload `err=19` Mode 0 self-heal + reg desync recovery, `0` NVRAM, Wave 14) | — |
| 14 | 19 | `shutter_dial_c2_v22` | Shutter Angle v22 (0 ghost `1/24..1/96` mismatch, `appfw_lock` + `*0x285f130` projection, Wave 13) | `--no-shutter` |
| 15 | 19 | `fx3_pack_c2_v3` | FX3 + Film Look Pack v3 | `--no-fx3` |
| 16 | 19 | `big6_home_c2_v2` | Big6 Home Screen (container unlock + auto-default Swipe Down) | `--no-big6` |
| 17 | 16 | `cineei_cp_c2_v1` | Cine EI (CP side) | `--no-cineei` |
| 18 | 19 | `cineei_ui_c2_v4` | Cine EI v4 (UI side + fixed step-down Peaking `Tramp3`, Wave 12) | `--no-cineei` |
| 19 | 19 | `main_control_c2_v2` | Main 1/2 cinema UX | `--no-main-ctrl` |
| 20 | 19 | `sleeper_pack_c2_v1` | 14 non-licensed sleepers (dead `MonOffDurRec` removed) | `--no-sleepers` |
| 21 | 19 | `battery_ui_c2_v1` | 3rd-party battery `%` | `--no-battery` |
| 22 | 19 | `big6_pro_c2_v1` | Big6 Pro UX (`Swipe Down` Movie Fn + `HOME` CK + Swipe-Up dismiss) | `--no-big6-pro` |
| 23 | 19 | `cinema_pro_pack_c2_v1` | Cinema Pro Pack | `--no-cinema-pro` |
| 24 | 19 | `frontier_cinema_c2_v1` | Frontier Cinema Pack | `--no-frontier` |
| 25 | 37 | `scope_osd_c2_v1` | 6-Mode NEON Scopes (Full `640×480` OG / `640×300` CS / EVF / DSQ + `352×20` IRE legend, Wave 13) | `--no-scopes` |
| 26 | 37 | `film_rolls_c2_v1` | Film Roll menu (14 proven regions + `HasIsoGam` AE safety + `dsb sy` + `dw[15]` diag + CL bounce + 1.00× Photo==Movie, Wave 14.1) | `--no-film-rolls` |
| 27 | 16 | `xpan_cp_c2_v1` | Stills crop cave (Hook 1 `0x004a8398` + live Hook 2 `0x00b0e0ac` refresh, Wave 13) | `--no-xpan` |
| 28 | 37 | `xpan_stills_c2_v1` | Pano Crop menu (`pending_alias` + CP-reload `err=12` self-heal + 3.0 s RED toast + 60 fps OSD Toasts, Wave 14) | `--no-xpan` |
| 29 | 37 | `stills_fx_c2_v1` | Stills Film FX (Direct DCT seamless 35mm grain `~0.7–0.85 s` + hybrid NEON halation `~1.0–1.35 s`, Wave 14) | `--no-stills-fx` |

**Step counts:** `multi` = **29**; the other full Open Gate modes (`4k`, `5.7k`, `6.9k`, `6.1k`, `6.5k`, `5.7k-4x3`) = **28**; `menus-only` = **20** (includes `evffill_c2_v1` + `focusmap_og_c2_v1` + `markers_og_c2_v1` + `dsqmenu_c2_v2` + Film Rolls, Pano Crop and Stills Film FX); `shutter-only` = **1**.

> [!WARNING]
> `--no-fx3` without `--no-film-rolls` is allowed but prints a warning: the `FL2`/`FL3` roll slots cannot be reached from the Creative Look menu, because `fx3_pack_c2_v3` is what makes those rows visible.

---

## 3. Commands (PowerShell, from the repo checkout)

```powershell
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:A7CII_MOD_ROOT = '<MOD_ROOT>'   # folder holding a7cii-open-gate-kit-v1, a7cii-open-gate-test and unpacked_201
$PY = $env:A7CII_PYTHON
Set-Location '<repo checkout>'     # sony-a7cii-feature-research

# Offline one-session selftest (no USB), then live apply
& $PY -B tools\apply_a7cii_suite.py --mode multi --selftest
& $PY -B tools\apply_a7cii_suite.py --mode multi --go

# Host-only QEMU smoke tests
& $PY -B tools\qemu_smoke\run_wave10_smoke.py --mode multi
& $PY -B tools\qemu_smoke\run_wave10_smoke.py --all-modes --strict-pins
```

**Read-only Level 36 telemetry** (0 `pwrite64`; run after `--go` with the camera connected in Mass Storage mode). Wave 11 auto-clears the prior RAM-disk result file (`OG.last_result_sha()`) and adds **`--telemetry all`** to check all 6 Level 37 menus in **ONE USB session** and print extracted `verdict` / `dw[]` / `scope prc:` summaries:

```powershell
& $PY -B tools\apply_a7cii_suite.py --telemetry all --selftest               # all 6 L36 checks simulated
& $PY -B tools\apply_a7cii_suite.py --telemetry all --go                     # all 6 L36 checks live in ONE USB session
& $PY -B tools\apply_a7cii_suite.py --telemetry stills_fx_c2_v1 --go         # single design live, read-only
```

Valid `--telemetry` values: `all`, `og_menu_c2_v1`, `og_menu_pal_c2_v1`, `dsqmenu_c2_v2`, `film_rolls_c2_v1`, `xpan_stills_c2_v1`, `stills_fx_c2_v1`, `scope_osd_c2_v1`.

| Level 36 design | Telemetry words | Wave 14.1 L36 pin (from `CUSTOM_PINS`) |
| --- | ---: | --- |
| `og_menu_c2_v1` | 18 | `60327fc0c05a5119677f135485edfb94e7fb7c490a1e2c5b05cfb0ecffb44775` |
| `og_menu_pal_c2_v1` | 18 | `1eff847b1ea2df307b3a80691eb02e1fbb59d25fd65429054ffa94f74d54048f` |
| `dsqmenu_c2_v2` | 18 | `a0cb2970d1dc18e9687b2994be3931f28ff9bb25f494deb59f71402c466417de` |
| `film_rolls_c2_v1` | 18 | `aa573d66c967e816cbad1aefe3831967972270c8f13cdc180f55636ea2de2df2` |
| `xpan_stills_c2_v1` | 18 | `1f6bd06a0b40b895d520f945b7409b756fe54bc760ea4ce40ae1aab7f63402e9` |
| `stills_fx_c2_v1` | 24 | `16fe1b686b0e20be6952944851ec1fa5dd5e1e40c95e8331161e9aaeac432869` |
| `scope_osd_c2_v1` | 64 | `e10e7d1ee72426614d2bf0495dfa695b07ffd2c40870825a7ccbc7bf837c0aa1` |

> [!IMPORTANT]
> **Before any USB re-apply or Put-Back:** with the dial on Stills, set `Open Gate = 4K 3:2`, `De-Squeeze Display = Off`, `Film Roll = Stock Sony`, `Pano Crop = Off`, `Stills Film FX = Off`, or battery-pull for 10–15 s. Otherwise the byte checks refuse safely (`NOT DONE`, zero writes).

---

## 4. QEMU Smoke Harness (`tools/qemu_smoke/`)

Runs the real compiled step libraries against real Ver. `2.01` userland binaries on the host before anything reaches a camera. It is unprivileged (WSL2, `unshare -Ur -m`, no `sudo`).

| Layer | What it runs | What it proves |
| --- | --- | --- |
| **Layer 1: user-mode AArch64** (`qemu-aarch64-static` under WSL2) | A static guest runner maps `appFw.so`, `libObj.so`, `libmpr.so`, `libsencore.so` at their real `PT_LOAD` addresses, with emulated `/proc/self/maps`, `/proc/self/mem`, a sparse `/dev/mem` (including `av-cam.bin`), and a deterministic stock CP RAM image. | Every step's constructor applies (`DONE`) and re-applies idempotently (`NOTHING TO DO`). Every patched menu leaf is auto-discovered and its `cond`/`avail`/`get`/`set`/`commit` run for all option rows in Stills, Movie and Playback, including disallowed-mode guards and runtime label synthesis. All patched `st_accessor` and getter cave hooks execute. Level 36 reports `APPLIED`. A full reverse Put-Back returns `appFw.so` `.text` and CP RAM byte-for-byte to stock with balanced DMM alloc/free. |
| **Menu walker** (`appfw_menu_walker.py`) | Offline audit of the post-apply `appFw.so` menu tree and RB-trees | Container/leaf/row integrity, alias→mid parity, Fn/Custom Key/Dial deltas, icon resources |
| **Layer 2: full-system** (`chocotan/a7c2-qemu`, optional) | Asset pin verifier + WSL2 setup script; headless OSD/menu capture when `qemu-system-aarch64` is provisioned | Upstream emulator inputs match your Ver. `2.01` firmware. Needs one-time `sudo` host provisioning, so it is not part of the default run. |

**Bugs caught before hardware (both now fixed in `stills_fx_c2_v1`):**
1. The label builder wrote runtime string IDs into the read-checked `pb_block`, so Level 36 reported `NOT READY` and Level 38 Put-Back refused after the first menu open. Labels now go only to the `appFw.so` RELRO label slots, as `og_menu`/`dsqmenu_c2_v2` already did.
2. `sfx_commit()` had no Stills-only guard. It now refuses any non-Stills sysmode.

Updated Wave 14 `stills_fx_c2_v1` pins (Direct DCT-domain seamless coprime 35mm grain + hybrid highlight-only NEON halation): L36 `16fe1b686b0e20be6952944851ec1fa5dd5e1e40c95e8331161e9aaeac432869` (59,824 B), L37 `7ace7d2b0245536ef8366eb56c6cd2eca24a642080fbf9ddded05c4a1318fb1c` (62,104 B), L38 `e580adb9a99a4b7822ee7aab81defdf34a30d6ad364896dcfc6715d715f6bd7e` (61,576 B).

---

## 5. Verification Summary (Wave 15)

| Gate | Result |
| --- | --- |
| **Suite 1 — `audit_all_collisions.py`** (root & repo, incl. `clab_rel_ptrs[25]`, Wave 15 `og_multi_*_w15`, Mode A/B/C/Baseline, 12 L37 PB menus) | **24/24 profiles PASS** (`32` MP + `18` CP + `12` L37 = **62 unique modules**): 100% real-firmware stock match, `0` write/guard/tree collisions, `0` `.rela.dyn` overlaps, `0` runtime-DMA / `.bss` tail conflicts |
| **Suite 2 — `verify_all_modes.py`** (root & repo) | 17/17 external branches + 0 ADRP/ADR in `play57proxy_v2.bin` + **37/37** one-session profiles (incl. Lab R&D & Wave 15 opt-outs) + **25/25** CLI conflict guards + 2/2 warning checks + **14/14** Level 36 telemetry selftests (12 single + `all` NTSC/PAL) PASS |
| **Suite 3 — `verify_og_multi_wave4.py`** (root & repo) | **PASS:** **80/80** Wave 4–15 `.so` parity & `<= 65,520 B`, **12/12** L37 menus, `og_multi_*_w15` + Mode A/B/C/Baseline + `cinema_lab_c2_v1` + 671 6-mode `av-cam` runs (`9,720 B`), `0` collisions, `0` `__pycache__` |
| **Suite 4 — Launcher, Telemetry & USB `.cube` Selftests** | `apply_a7cii_suite.py --selftest` (**35/35** steps PASS) + `--telemetry all --selftest` (**11/11** L36 PASS) + `dump_wave10_telemetry.py --selftest` (**11/11** PASS) + `push_mlut_cube.py --selftest` (`17³`/`33³` IPSX + CRC32 + 3/3 CT6 sim PASS) |
| **Suite 5 — `c2_level_run.py --selftest`** (all 43 new/updated Wave 15 `.so` files across BOTH `kit` & `test`) | **86/86 runs PASS** (`36/36` each = **3,096/3,096 checks**) |
| **Suite 6 — Companion Apps, NVRAM Audit & ELF Safety** | `apps/desktop` **23/23** PASS · `apps/bridge` **15/15** PASS · `verify_nvram_persistence_c2.py` **10/10** PASS (`0` NVRAM writes) · **331/331** unique `.so` checked (max `63,576 B <= 65,520 B`, 44/44 Wave 15 `DT_SONAME=libJit.so`, 13/13 L36 `0` `pwrite64`, `0` `Backup_write`/NVRAM/`/usr/data/lut`/license strings) |
| **Suite 7 — Full WSL2 QEMU AArch64 Smoke (`run_wave10_smoke.py --all-modes --strict-pins`)** | **25/25 profiles PASS** (`Layer 2 Ver. 2.01 pins=PASS`, `113.5 s`). In `--mode multi`: **35/35** apply & idempotent re-apply (`PINNED`), **11/11** Level 37 leaves (**108 live commits**, **147 runtime `0x01xxxxxx` labels**, `mode_guard=OK`) + Container `0x008` `clab_cond()` live label synthesis, 52/52 st_accessors + 20/20 getters, `0x459f10` PB aspect bridge, **11/11** L36 `APPLIED`, **35/35** reverse Put-Back (`appFw .text stock=True`, `CP diff bytes=0`, `DMM alloc/free=73/73`), Menu Walker `0 errors / 0 warnings` |
| **Suite 8 — 4-Way Pin Parity & Strict Zero-Leak Repo Audit** | **142/142** `CUSTOM_PINS` 4-way parity (`test == kit == root == repo`), **8/8** root==repo tools byte-identical, **0** leaks, **0** forbidden binaries/headers/`__pycache__`, `ast.parse()` PASS on all `.py` files |

See also: [`WAVE15_CINEMA_LAB_AND_FF60P.md`](WAVE15_CINEMA_LAB_AND_FF60P.md) · [`OPEN_GATE_ARCHITECTURE.md`](OPEN_GATE_ARCHITECTURE.md#7-live-in-camera-multi-mode-open-gate-switching---mode-multi) · [`CINEMA_FEATURES.md`](CINEMA_FEATURES.md) · [`MEMORY_MAP_AND_VERIFICATION.md`](MEMORY_MAP_AND_VERIFICATION.md) · [`TROUBLESHOOTING_AND_PERSISTENCE.md`](TROUBLESHOOTING_AND_PERSISTENCE.md).
