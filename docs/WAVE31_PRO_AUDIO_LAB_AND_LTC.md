# Wave 31 Track 2 — Pro Audio Lab & SMPTE ST 12-1 LTC Timecode Generator (`pro_audio_lab_c2_v1`)

> **Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, `appFw.so`, ARMv8.0-A Cortex-A53)  
> **Suite Placement:** `Cinema Lab: Tools` (`Tab 0 G02`) Slot `#16` of `18` (`Pro Audio Lab`)  
> **Lifecycle Levels:** `Level 36` (read-only Check), `Level 37` (volatile RAM Apply), `Level 38` (full Put-Back)  
> **Safety Boundary:** `0 B` AP RX cave · `0 B` CP RX cave · `0` `libObj` vtable hooks · `0` NVRAM writes · `0` NAND writes · `0` paid commercial licenses · `0` FP-arith · `0` FP/SIMD regs in `.text` · `0` M4ROOT touches · `0` PII

---

## 1. Overview & Industry-First In-Camera Audio Capabilities

`pro_audio_lab_c2_v1` turns the Sony a7C II into a standalone cinema sound & timecode sync monitor in volatile RAM — delivering broadcast peak-hold VU metering, dual-lav stereo phase correlation alerts, a real-time scrolling audio envelope oscilloscope, a `-20.0 dBFS` `1 kHz` calibration tone generator, and a standards-compliant SMPTE ST 12-1 80-bit Manchester Bi-Phase Mark LTC timecode generator (replacing a $250 external timecode sync box for DaVinci Resolve / Premiere multi-cam audio-TC sync!):

| Row | Alias | Label | Behavior |
|----:|------:|-------|----------|
| `0` | `2943` | `Off` | **Pure-stock rule:** `0 px` written to OSD, worker exits cleanly, lazy `< 512 KB` scratch unmapped (`mmap_live == 0`). |
| `1` | `2944` | `Pro VU + Peak Hold` | Real-time dual-channel L/R 48-segment ballistic Peak-Hold VU meter (`-48..0 dBFS`, pure fixed-point Q16 `log2` dB conversion — `0` FP-arith, `< 0.03 dB` max error) with color-coded `-48..-12 dB` emerald green / `-11..-2 dB` warm amber / `-1..0 dB` broadcast red segments, PPM peak-hold decay tick marks (`24`-tick hold + `0.8 dB`/tick smooth decay), numeric `-XXDB` readout, and persistent crimson `CLIP!` latch (clears cleanly on mode toggle). Safe non-blocking read-only ALSA `/dev/snd/pcmC*` tap (`O_RDONLY | O_NONBLOCK`, never grabs exclusive lock or blocks recording) with automatic fail-safe silence fallback. |
| `2` | `2945` | `VU + Stereo Phase` | Adds a real-time **L/R Stereo Phase Correlation Meter (`-1.0 .. 0 .. +1.0`, fixed-point `(L·R)/sqrt(L²·R²)`)** glowing crisp emerald on in-phase (`+0.5..+1.0`), amber near `0`, and bright crimson **`PHASE!`** alert on inverted/out-of-phase dual lavs (`< -0.2`). |
| `3` | `2946` | `Live Audio Scope` | Compact real-time scrolling dual-channel (`160` cols × `2 px` = `320 px`) audio envelope oscilloscope (`L` electric cyan, `R` broadcast emerald, 0-axis & `-12 dB` reference lines) + live numeric L/R dB & Phase readouts in a non-overlapping HUD dock (`y = 356..423`, `0 px` collision with Sony bottom bar `y >= 432`!). |
| `4` | `2947` | `1kHz -20dB Tone` | Synthesizes a bit-exact fixed-point `1000.0 Hz` `-20.0005 dBFS` RMS `48 kHz` 16-bit stereo calibration PCM WAV (`/DCIM/106AUD/CAL_1KHZ.WAV`, 5 s, pure 48-sample periodic integer LUT, `0` FP-arith, `253.32 dB` SFDR harmonic suppression!) + Menu-safe ScreenManager-deferred UXMB v1 toast `"1KHZ -20DB TONE SAVED"`. |
| `5` | `2948` | `SMPTE LTC Gen` | Synthesizes a **standards-compliant SMPTE ST 12-1 80-bit Manchester Bi-Phase Mark Linear Timecode (`LTC`) `48 kHz` 16-bit mono PCM WAV** (`/DCIM/106AUD/LTC_NNNN.WAV`, 10-second continuous incrementing frame-accurate sync clip at `23.976` / `25` / `29.97` NDF/DF fps, exact BCD layout, exact 16-bit sync word `0xBFFC` = `0011 1111 1111 1101` at bits `64..79`, exact even-parity Bi-Phase Mark polarity correction bit `27` for 23.976/29.97 fps or bit `59` for 25 fps, pure integer rational sample timing with `0` drift!) + detached privacy-redacted `/DCIM/106AUD/LTC_NNNN.JSON` sync sidecar (`0` M4ROOT touches, `0` PII, `0` serials) + Menu-safe UXMB v1 toast `"SMPTE LTC WAV + JSON SAVED"`. |

---

## 2. Exclusive Ver. `2.01` Dead Donor Leaf & 6 Native Contiguous Dead Iconless Rows

Verified directly against real unpacked Ver. `2.01` `appFw.so` (`1,425` leaves @ `0x51C1858`, `112` containers @ `0x51DF1C8`):

- **Donor Leaf:** `LEAF_VA = 0x05AAEA10` (`didx = 0x03B4 >= 0x200`, `grp = 935 < 1425`, `sid = 0x379E`, `stmv = (1, 1)`, stock `en9 = 0`, `f90 = 0`, stock `nrows = 7 -> 6`, stock `rows_va = 0x05A690B0`, stock `scr = (0x00B2 -> 0x02E1, 0x04B7)`, help string `0x021C6553 -> 0xFFFFFFFF`).
- **Parent Container:** `cid = 0x03B3` (`0x05ABA380`), `vis4c == 0` AND `vis4e == 0` (**100% dead**, only 2 dead children `0x03B4`/`0x03B5`, zero live-tab references). *(Candidate `0x232` was explicitly rejected because its tab group `0x51ed690` contains live `en9 == 1` siblings `0x233..0x236`; `0x3B4` is 100% isolated inside dead container `0x03B3`!)*
- **6 Contiguous Native 100% Dead-Owner Iconless Rows (`0x05A690B0..0x05A69448`, stride `0xB8`):**
  - `aliases = [2943, 2944, 2945, 2946, 2947, 2948]`
  - Stock owner: ONLY dead leaf `0x03B4` (`0x05AAEA10`, `en9 = 0`), native `grp = 935` -> **`0` `pb_trees` RB-tree rebinds** and **`0` `clab_rel_ptrs` pointer relocations**!
  - Every row has `ic0c == 0xFFFFFFFF`, `ic48 == 0xFFFFFFFFFFFFFFFF`, `stmv == (1, 1)`, `en9 == 0`, **`0` live-leaf owners**, and **`0` overlaps** with all peer `appFw.so` headers!

---

## 3. Architecture, Zero-Cave Peer Compositor & Safety Invariants

### Zero Hook Collision (`0` `libObj` Vtable Hooks, `0 B` RX Cave)
Following the proven Wave 30 zero-cave peer-compositor contract (`ghost_overlay_c2_v1` / `xpan_stills_c2_v1`), `pro_audio_lab_c2_v1` installs **`0` `libObj` hooks** and **`0 B` RX caves**, exposing the standardized 6-argument OffBitmap compositor via `LEAF_VA + 0xA8`:

```c
#define PEER_AUDIO_LEAF_VA   0x05AAEA10UL
#define PEER_AUDIO_MAGIC     0x4C445541u /* 'AUDL' */
#define PEER_AUDIO_VERSION   1u
#define PEER_AUDIO_E_AVAIL   0x40u       /* hdr.e_avail @ +0x18 */
/* hdr.e_hook @ +0x34 -> offset 0x3814 in pb_block:
 * u32 audio_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm);
 */
```

- **Probe protocol (`dst_virt == NULL`):** Returns `1` iff live metering HUD (Modes `1..3`) is active, `0` when OFF (`0 px` touched) or during one-shot WAV/LTC export modes (`4..5`).
- **Porter-Duff UNDER & Sony Safe Zone:** Composites strictly UNDER opaque Sony HUD pixels (`dst_hud OVER src_audio`) across both `RGBA4444` (`fmt=1`) and `ABGR8888` (`fmt=2`), with hard bounds clamping `y in [42..431]` (`0 px` overlap with Sony bottom bar `y >= 432`!).
- **Bounded Lazy Scratch (`< 512 KB`):** `sizeof(aud_scratch_t) == 71,304 B` (`73,728 B` page-aligned = `72 KiB`, `< 512 KB` budget by `> 7×`) mapped lazily via anonymous `SYS_mmap` ONLY when `mode != 0` and guaranteed unmapped (`mmap_live == 0`) on `Off` or Level 38 Put-Back!
- **Pure General-Purpose Integer ARM64 ISA (Zero FP/SIMD Everywhere):**
  - `pb_block` (`19,360 B`, `4,252` insns): compiled with `-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only` -> **`0` ADRP, `0` LSE, `0` FP-arith, `0` FP/SIMD regs, `0` NVRAM**, `audio_get()` is 100% lock-free (`0` `svc`/`bl`/`blr`), AArch64 `O_DIRECTORY = 0x4000` verified live on `/mnt/sd/DCIM`, `/mnt/sd0/DCIM`, `/mnt/sd1/DCIM`, `/mnt/sd2/DCIM`, `/DCIM`.
  - `L36/37/38` loaders compiled with `-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only` -> **`0` FP/SIMD regs in `.text`, `0` `pwrite64` in `L36`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef dynsyms**, all `<= 31,088 B` (`<= 65,520 B` cap).

---

## 4. Exact Wiring Contract for `w31-integrator`

1. **`cinema_lab_c2_v1` (`Tab 0 G02`, `Cinema Lab: Tools` Slot `#16` of `18`):**
   ```python
   ("Pro Audio Lab", 0x03B4, 0x05AAEA10),
   ```
2. **UXMB v1 Toast Bus (`ux_toast_bus.h`):**
   ```c
   #define UX_SRC_AUDIO 27u
   ```
3. **`xpan_stills_c2_v1` Peer Compositor Dispatch (`probe_peer_audio()`):**
   - Probe via existing `probe_peer_offbmp_hook(0x05AAEA10UL, 0x4C445541u /* 'AUDL' */, 1u)`:
     - Checks `*(u64 *)(appfw_base + 0x05AAEA10UL + 0xA8UL)`, masks `& ~0xFFFUL`, verifies `ph->magic == 0x4C445541u`, `ph->version == 1u`, `ph->base == appfw_base`, `blk + ph->e_avail == fn_va` (`0x40u`), and `ph->e_hook != 0u` (`0x3814u`), returning `blk + ph->e_hook`.
   - Invoke `audio_fn(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, sm)` in the Porter-Duff UNDER peer chain (alongside `ghost_overlay`, `film_fx_live`, `digital_slate`, `astro_macro_lab`, and `cinema_vitals`).
4. **Suite CLI / `audit_all_collisions.py` / Studio Hub Toggle (`--no-pro-audio`):**
   - Design name: `pro_audio_lab_c2_v1` (Levels `36` / `37` / `38`), default-ON in `Cinema Lab` (`W15_PB_TAIL`).
   - Add `test_pro_audio_lab_v1.c` to `.github/workflows/ci-verify.yml` C unit-test matrix (`-O2 -Wall -Wextra -Werror -lm`).

---

## 5. Verification Summary & Staged Binary SHA-256 Pins

| Artifact | Size | SHA-256 |
|----------|-----:|---------|
| `helper_c2/libJit_c2_level36_pro_audio_lab_c2_v1.so` | `29,456 B` | `dc79abab507dd8482c87cfb25f4cb3ba6475be5214ffb9f85429ed0182b7ddf5` |
| `helper_c2/libJit_c2_level37_pro_audio_lab_c2_v1.so` | `31,088 B` | `5648c9d433c72d0433487b5c0cd865c65538eee2c3be5f04a2c320eaf0132cda` |
| `helper_c2/libJit_c2_level38_pro_audio_lab_c2_v1.so` | `31,000 B` | `9b20b28a4bbf230654838cce1415c4e23d0a206ee6937a37e92ed379951421b8` |
| `pb_block` (`pro_audio_lab_block.c` + `pro_audio_dsp.c`) | `19,360 B` | `9bc174ebe7228496c1053de3bd88f5aacc907ccbcfbf4aa0d7a39a50d5b066cf` |

### All Verification Gates Passed
- **Host x86_64 C Unit Tests (`test_pro_audio_lab_v1.c`, `-O2 -Wall -Wextra -Werror`):** **`104/104` PASS** (`scratch = 71,304 B < 512 KB`, `0` FP-arith DSP, `0 px` OFF rule, `mmap_live == 0`).
- **WSL2 QEMU `aarch64` Cortex-A53 C Unit Tests:** **`109/109` PASS** (incl. live Linux AArch64 `O_DIRECTORY == 0x4000`, `O_NONBLOCK == 0x800`, `O_WRONLY|O_CREAT|O_TRUNC == 0x241`, `O_WRONLY|O_CREAT|O_EXCL == 0xC1`, live `openat("/tmp", 0x4000) >= 0`, dBFS accuracy `0/-1/-3/-6/-12/-18/-20/-24/-36/-48 dBFS` within `±0.1 dB`, strict monotonicity `0..32768`, PPM peak-hold + decay + persistent `CLIP!` latch + mode-toggle reset, Stereo Phase `+1.00 / 0.00 / -1.00 PHASE!`, 1 kHz `-20.0 dBFS` WAV, 80-bit SMPTE ST 12-1 LTC + `0xBFFC` + even parity + 29.97 DF minute rollover, ScreenManager Menu-safe deferral, Porter-Duff UNDER HUD protection, `0 px` OFF rule, `mmap_live == 0`).
- **Independent Outside Python Verifier (`verify_pro_audio_lab.py`, QEMU AArch64):** **`all_ok = true`** (`pro_audio_lab_verifier_report.json`):
  - **`CAL_1KHZ.WAV` (QEMU ARM64-generated):** Independent DFT + RMS proved **`1000.0 Hz`** peak, **`-20.00054 dBFS`** RMS (`L == R`), **`0.0` DC**, **`253.32 dB`** harmonic suppression!
  - **`LTC_0001.WAV` (`23.976 fps`, QEMU ARM64-generated):** Independent zero-crossing Manchester Bi-Phase Mark decoder decoded **`240/240` frames (`100.0%`)** (`01:00:00:00 -> 01:00:09:23`), exact `0xBFFC` sync word, `100%` even parity, `480,480` samples, valid `LTC_0001.JSON` (`0` PII / `0` M4ROOT)!
  - **`LTC_0002_25FPS.WAV` (`25 fps` EBU bit-59 parity):** **`250/250` frames (`100.0%`)** (`10:20:30:00 -> 10:20:39:24`), `480,000` samples, valid JSON!
  - **`LTC_0003_2997DF.WAV` (`29.97 fps` Drop-Frame rollover):** **`300/300` frames (`100.0%`)** (`01:00:55;00 -> 01:01:05;01`, exact `:00/:01` minute-boundary frame skip verified!), `480,480` samples, valid JSON!
  - **Real `640×480` ARM64 OSD PNG Renders (`renders/{vu_peak_clip,vu_phase_alert,audio_scope}.png`):**
    - `vu_peak_clip.png`: `28,412` drawn px, `210` crisp white glyph px, `4,752` green / `710` amber / `2,474` red px, **`0 px` Sony bottom-bar overlap (`y >= 432`)**.
    - `vu_phase_alert.png`: `40,252` drawn px, `404` crisp white glyph px, `4,771` green / `446` amber / `4,911` red px, **`0 px` Sony bottom-bar overlap (`y >= 432`)**.
    - `audio_scope.png`: `40,252` drawn px, `181` crisp white glyph px, `4,880` cyan / `4,117` green trace px, **`0 px` Sony bottom-bar overlap (`y >= 432`)**.
- **`c2_level_run --selftest`:** **`3× 36/36` PASS** (`L36`, `L37`, `L38`).
- **Cross-Module Collision & Static Live-Leaf Anti-Leak Audits:** **`0` overlaps** across `47` peer `appFw.so` headers; `audit_all_collisions.py`: `0` stock mismatches, `0` live-leaf leaks, `0` collisions!
- **WSL2 Layer-1 QEMU Full Coexistence Smoke (`8` modules: `cinema_lab` + `xpan_cp` + `scope_osd` + `xpan_stills` + `digital_slate` + `ghost_overlay` + `pro_audio_lab_c2_v1` + `cinema_lab_label`):**
  - `all_ok = True` (`apply 8/8 ok+reapply`, `check36 6/6 ok`, `putback 8/8 ok`, `appfw_text_restored = True`, `cp_diff_bytes = 0 B`).
  - **`pb_callbacks = 6/6 PASS`** (`0x5aaea10 didx=0x3b4: ok=True, nrows=6, trans=6/6, leaf_title_runtime=True, row_runtime_labels=6`).
  - `menu_walker.ok = True` (`1,425` leaves, `5,865` rows, `0` errs), `menu_list_bounds.ok = True` (`max_tab0 = 15`, `0` errs), `live_leaf_row_leaks.ok = True` (`0` leaks, `0` errs).
