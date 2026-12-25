# Wave 23.1 — Proxy-OFF Crash-Prevention & On-Camera Safety UX Report

- **Target Hardware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01`
- **Scope:** 100% volatile RAM-only (`0` NAND/NVRAM writes, `0` paid Sony commercial license touches)
- **Triggering Telemetry:** Live `AVCAM_ULOG` bench telemetry proved:
  1. Sony executes `VIDEO_ENC_OPEN` (`ImolaCreateCh`) + Imola2 DMM pool allocation **immediately upon exiting the menu into Movie Live View** (not waiting for REC).
  2. When **Proxy Recording = ON** (`ENC_PROXY`, `XAVC_PROXY_AVC 1280x720 59.94p QT6M`, `ch:1`, `tbl_index:284`), Sony's dual-channel encoder re-creation collides with 2CORE 120p capture on menu exit.

---

## Executive Summary (3-Layer Defense-in-Depth)

| Layer | Question / Target | Verdict & Binary-Proven Result |
|---|---|---|
| **Layer 1 (`av-cam.bin`)** | Can `scope120p_file_c2_v1` safely fix Proxy compat or table-block Proxy `ch:1` at 120p? | **NO (Honest Hardware & Firmware Verdict):** Proxy Recording **MUST be OFF** at 120p/100p. `av-cam.bin` has **0** 120p/100p Proxy descriptors, HEVC Proxy (`st=0x13`) lacks `uc=6`, AVC Proxy (`st=0x14` `idx=284 -> 285`) triggers `[IMLCMNWRAP]Redo Proxy CreateCh` into **simultaneous dual-channel `2CORE_ESRAM_SPEED` (`0x46f`)** at `792.6–861.7 MP/s` (`737.28 MP/s` Main + `55.30–124.42 MP/s` Proxy), and `setup_create_ch_param @ 0x21ba08..0x21ba44` has a **silent-NULL DSP submission bug** on DMM failure. Table-blocking `idx=285` (`comp[0]`) would break **183 stock `uc=6` modes**; returning `0xFF` without upstream Proxy mute desyncs `ImolaEncStart (0x21c348)`. |
| **Layer 2 (`appFw.so` + Cinema HUD)** | Where is Sony's live RAM Proxy Recording state, and how can Cinema HUD warn on-camera? | **100% Disassembly-Proven:** Live active Proxy Recording (`BKID 0x0276`, 51 callers across 17 live UI screens + MPR/HAITA) is returned by **`appFw.so + 0x02860dc8`** -> **`appFw.so + 0x07e65c38`** (`u32`: **`0 = ON`**, **`1 = OFF`**, **`2 = INVALID`**, proven at `convert2proxyParams @ 0x03554ef4`), with boot-initialized self-pointer guard at **`appFw.so + 0x07e65c48 == H.base + 0x07e65c40`** (`0x02860ddc`). Cleanly drives a `UXMB` v1 `UX_PRIO_WARN` toast (`"PROXY REC ON · TURN OFF FOR 120P"`) + Zone A amber `PRX!` pill in `xpan_stills_block.c`. |
| **Layer 3 (`apply_a7cii_suite.py` & Studio Hub)** | How do we prevent user crashes immediately before USB load / menu switch? | **Implemented & Verified:** Added high-visibility `lab_preflight_checklist()` banner right before `--lab-scope120p` plan/execution (visible in NTSC/PAL dry-run, `--selftest`, and `--go`) + post-load `--go` reminder + updated `--lab-scope120p` help text, mirrored by context-aware `preflight_hints` in Studio Hub (`/api/plan`). |

---

## Layer 1 — `av-cam.bin` Ver. `2.01` Binary Proof (Proxy Compat & Imola2 2CORE Budget)

Inspected flat ARM64 firmware image `av-cam.bin` (`0xd286e0` B, base `0x0`, Sony Ver. `2.01`).

### 1.1 Descriptor Table Audit (`0x39188C`, stride `0x90`, 689 entries)

| `idx` | Offset | `st` (`+0x00`) | `f4` (`+0x04`) | `fr` (`+0x08`) | `w×h` (`+0x7e/+0x80`) | `u38` (`+0x38`) | `uc` (`+0x3c`) | `+0x78` `(esr<<16)\|core` | `comp[0..6]` (`+0x40`) | Role |
|---:|---|---|---|---|---|---:|---:|---|---|---|
| `10` (stock) | `0x391e2c` | `0x04` (AVC Main) | `0` | `6` (120p) | `1920×1080` | `0` | `1` (`CORE0_ESRAM`) | `0x00010000` (`CORE0+ESRAM`) | `(10, 10, ...)` | Stock FREE XAVC S HD 120p |
| `10` (`scope120p`) | `0x391e2c` | `0x04` (AVC Main) | `0` | `6` (120p) | **`3840×1600`** | **`2`** | **`6` (`2CORE_ESRAM`)** | **`0x00010002` (`2CORE+ESRAM`)** | `(10, 10, ...)` | Patched `scope120p_file_c2_v1` (AVC High L6.0 `0x3c`, half-H `800`) |
| `284` | `0x39b84c` | `0x14` (AVC Proxy) | `0xffffffff` | `0` (60p) | `1280×720` | `1` | `5` (`CORE1_ESRAM`) | `0x00010001` (`CORE1+ESRAM`) | `(1, 10, ...)` | **Exact live `AVCAM_ULOG` Proxy (`id:116100`, 4K60p peer `uc=1`)** |
| `285` | `0x39b8dc` | `0x14` (AVC Proxy) | `0xffffffff` | `0` (60p) | `1280×720` | `2` | `6` (`2CORE_ESRAM`) | `0x00010002` (`2CORE+ESRAM`) | `(6, 10, ...)` | AVC Proxy 2CORE peer (`id:116104`, peer `uc=6`) |
| `289 / 290` | `0x39bb1c / 0x39bbac` | `0x14` (AVC Proxy) | `0xffffffff` | `1` (50p) | `1280×720` | `1 / 2` | `5 / 6` | `0x10001 / 0x10002` | `(1,...) / (6,...)` | PAL 50p 720p AVC Proxy pair |
| `309 / 310` | `0x39c65c / 0x39c6ec` | `0x14` (AVC Proxy) | `0xffffffff` | `0` (60p) | `1920×1080` | `1 / 2` | `5 / 6` | `0x10001 / 0x10002` | `(1,...) / (6,...)` | NTSC 60p 1080p AVC Proxy pair |
| `651 / 653` | `0x3a86bc / 0x3a87dc` | `0x13` (HEVC Proxy) | `0` | `0 / 1` | `1920×1080` | `1` | `5` (`CORE1_ESRAM`) | `0x00010001` (`CORE1+ESRAM`) | `(1, 0, 3, 2, 10, ...)` | **HEVC Proxy 1080p — NO `uc=6` in `comp[]`!** |
| `661 / 663` | `0x3a8c5c / 0x3a8d7c` | `0x13` (HEVC Proxy) | `0` | `0 / 1` | `1280×720` | `1` | `5` (`CORE1_ESRAM`) | `0x00010001` (`CORE1+ESRAM`) | `(1, 0, 3, 2, 10, ...)` | **HEVC Proxy 720p — NO `uc=6` in `comp[]`!** |

**Key Structural Facts (Verified across all 689 descriptors):**
1. **Zero 120p/100p Proxy descriptors exist** (`fr in {6, 8}` is absent from every `st=0x13` and `st=0x14` row; embedded source paths confirm Sony's proxy codecs stop at `proxy_progressive_60p50p.cpp`).
2. **183 stock descriptors use `uc=6` (`2CORE_ESRAM_SPEED`)** — including 4K 50p/60p/30p/25p/24p, 8K, and All-I modes — and **56 descriptors** (`idx=185..330` `st=0x14`, `idx=334..372` `st=0x11`, `idx=596..629` `st=0x15`) list `6` in `comp[]`.

### 1.2 Exact Menu-Exit Failure Path (`IMLCMNWRAP::CreateCh_Enc` & `alloc_create_ch_mem`)

1. **`IMLCMNWRAP::CreateCh_Enc` (`0x2262ec..0x22665c`) — `[IMLCMNWRAP]Redo Proxy CreateCh`:**
   - When Main (`w23 == 1`) opens `idx=10` (`uc=6`) upon exiting the menu while Proxy (`x28`) is still active from 4K 60p (`idx=284`, `uc=5`, `comp=[1, 10, ...]`), `0x2263c0..0x2263f8` checks whether Main's `uc=6` exists in Proxy's `comp[0..6]`.
   - Because `6` is absent from `idx=284` (and from HEVC Proxy `idx=651/661`), `0x2263fc..0x2264bc` logs **`[IMLCMNWRAP]Redo Proxy CreateCh`** (`0x43b418`), tears down Proxy (`bl #0x21bb9c`), and re-runs `CreateCh` (`bl #0x21adc0`) on Proxy `ch:1` with `peer_uc=6`.
   - **If Proxy is HEVC (`st=0x13`):** `find_create_ch_table (0x222960)` returns `-1` -> `0x21bb18` sets `[x19+#8] = *(0x44d20d) = 0xFF` (`INVALID_CH`), logging `enc handler create_ch fail by unsupported format` (`0x43b455`).
   - **If Proxy is AVC (`st=0x14`, exact live `AVCAM_ULOG` case):** `find_create_ch_table` selects **`idx=285`** (`u38=2, uc=6, core=2, esr=1`), forcing **BOTH Main `ch:0` (`3840×1600 @ 120p`) and Proxy `ch:1` (`1280×720 @ 60p` or `1920×1080 @ 60p`) onto `2CORE_ESRAM_SPEED` simultaneously**!

2. **Imola2 2CORE ESRAM Sharing & Pixel-Rate Ceiling (`alloc_create_ch_mem @ 0x21a8a8` & `imola_common_mem_mgr @ 0x229874 / 0x22a834`):**
   - ESRAM pool lookup table `0x32a730[core]`: `core=0 -> 0x470` (`0xFE160000`, `2.375 MiB`), `core=1 -> 0x471` (`0xFE3C0000`, `2.375 MiB`), `core=2 -> 0x46f` (combined 2CORE ESRAM).
   - `imola_common_mem_mgr` ref-counts `{0x46f, 0x470, 0x471, 0x485}` (`0x3ec2f4`) by exact `unit_type`: two `2CORE` channels share the single `0x46f` ESRAM arena, while `0x46f` + `0x471` physically overlap `CORE1` ESRAM (`0xFE3C0000..0xFE620000`).
   - Tier-2 pixel-rate ceiling in `alloc_create_ch_mem` (`0x21acf0..0x21acfc`): `0x3b538000` = **`995,328,000 px/s`** (`3840×2160 @ 120p`).
     - `scope120p` Main alone (`3840×1600 @ 120p`) consumes **`737,280,000 px/s` (`74.1%` of 2CORE max)** plus 4K Tier-2 DDR pools (`0x3917ec` cls 2: `0x486 / 0x474 / 0x477 / 0x47a`).
     - Adding concurrent 2CORE Proxy (`idx=285` `1280×720 @ 60p` = `55.30 MP/s`, or `idx=310` `1920×1080 @ 60p` = `124.42 MP/s`) pushes dual-channel 2CORE throughput to **`792.6–861.7 MP/s`** sharing `0x46f` ESRAM + simultaneous DDR DMM pools (`0x602/0x604/0x606`).
   - Sony itself disables Proxy Recording at HD 100p/120p (`appFw.so` `proxy_set_mute_on_hd100p120p_proxy_recording_off @ 0x0253c70c`) and at 4K 120p (`idx=48`).

3. **Sony's Silent-NULL DSP Crash Bug (`setup_create_ch_param @ 0x21ba08..0x21ba80`):**
   ```asm
   0x0021ba08: bl    #0x21a8a8          ; alloc_create_ch_mem()
   0x0021ba0c: tbnz  w0, #0, #0x21ba44  ; ok -> copy allocated addresses
   0x0021ba10..0x0021ba40:              ; log "[ENCHANDLER]alloc_create_ch_mem" (0x43ac5f)
   ; BUG: NO RETURN / ABORT! Falls straight into 0x21ba44 with zeroed [x19+0x1060..0x1098]!
   0x0021ba44: ldr   x8, [x19, #0x1060] ; 0x0 -> FrmBuf CD adrs
   0x0021ba48: str   x8, [x20, #0x18]   ; passed straight to ImolaCreateCh (0x2671b0) -> DSP crash/WDT!
   ```

4. **Why Table-Only Blocking in `scope120p_file_c2_v1` Cannot Safely Replace Proxy-OFF:**
   - **Removing `6` from `idx=285/290/310/315` `comp[0]` breaks stock modes:** All 183 stock `uc=6` descriptors share those same AVC Proxy rows.
   - **Returning `0xFF` (`INVALID_CH`) from `av-cam.bin` alone desyncs `REC`:** While `IMLENCSTAT` (`0x24776c..0x247840`) handles `cmn_ch == 0xFF` non-fatally on `VIDEO_ENC_OPEN` (`"[IMLENCSTAT]imola unsupported format. MPR set invalid enc_open params(not error. possible operation as specified)"` at `0x441818` + `"[IMLENCSTAT]imola resource layer expect enc_close"` at `0x44188a`, replying `VIDEO_ENC_OPEN_COMP` with status `0`), if `appFw`/`libmpr` still believe Proxy is ON and issue `VIDEO_ENC_START` on `ch:1`, `ImolaEncStart (0x21c348..0x21c3ac)` aborts with `"not execute ImolaCreateCh collectly before enc_start"` (`0x438478`).
   - **Honest Verdict:** **Proxy Recording MUST be set to OFF before selecting XAVC S HD 120p/100p.**
   - *(Optional Future Wave 23.2 Hardening)*: Two clean code hooks could provide belt-and-suspenders protection even if a user forgets:
     1. Fix the silent-NULL fallthrough at `av-cam.bin @ 0x21ba0c..0x21ba44` so `alloc_create_ch_mem == 0` cleanly aborts `CreateCh` (`0xFF`) instead of feeding `0x0` into Imola2 DSP.
     2. Gate `proxy_enable = false` upstream in `appFw.so` `convert2proxyParams (0x03554ed4)` or `libmpr.so` whenever `XAVC S HD 120p/100p` is active so `VIDEO_ENC_OPEN` for `ch:1` is never emitted.

---

## Layer 2 — On-Camera Live Warning UX (`appFw.so` Ver. `2.01` + Cinema HUD / `UXMB` v1)

Inspected `appFw.so` (`ELF64 AArch64`, Ver. `2.01`, `model_data` singleton base `0x07e504d8`).

### 2.1 Disassembly-Proven Ver. `2.01` Live RAM Getters & Enum Values

Sony maintains per-bank Proxy Recording storage (Movie/S&Q default `BKID 0x027e`, Memory Recall `BKID 0x027f`, and additional mode banks at `0x02860e68` / `0x02860eb8`), and **synchronizes the currently active bank** (`0x0260ac48..0x0260e218`) into a **single canonical live active slot: `BKID 0x0276` (`0x02860dc8 -> 0x07e65c38`)**.

| Symbol / Role | `appFw.so` Getter VA | Global RAM Offset | Callers | Verification Proof |
|---|---:|---:|---:|---|
| **Live Active Proxy Recording (`BKID 0x0276`, PRIMARY)** | **`0x02860dc8`** | **`0x07e65c38`** (`u32`) | **51** | Read by **17 live UI/OSD screens** (`0x01e67ed0..0x0202ae98`), MPR/REC snapshot (`0x023f6e9c`, `0x0310fb60..0x0320ee50`), and all HAITA checks (`0x025cee74..0x02689e20`). Synced from all mode/MR banks (`0x0260d4d8..0x0260e218`). |
| **Live Active Proxy Meta / Boot-Init Guard (`BKID 0x0276`)** | **`0x02860ddc`** | **`0x07e65c40`** (`24 B`) | **29** | Boot initializer `0x02a9aab0..0x02a9aabc` stores self-pointer **`H.base + 0x07e65c40`** into **`+0x08` (`0x07e65c48`)** — guarantees 100% live-boot detection (`0` on zero-init QEMU `.bss`). |
| Movie/S&Q Bank Backup (`BKID 0x027e`, secondary) | `0x02860f08` | `0x07e65d38` (`u32`) | 19 | Paired with `BKID 0x027e` at `0x02513f10..0x02513f20`; synced into `0x07e65c38` by `0x0260af40` & `0x0260dec8`. (Note: does NOT reflect MR1/MR2/MR3 overrides; always read `0x07e65c38`!) |
| Proxy File Format (`BKID 0x0280`, AVC vs HEVC) | `0x02860f58` | `0x07e65d78` (`u32`) | 15 | Read in MPR snapshot at `0x023f6e24` (`mov w0, #0x280` at `0x023ecca8`). |
| Proxy Record Setting (`BKID 0x0282`, 720p/1080p) | `0x02860fa8` | `0x07e65db8` (`u32`) | 15 | Read in MPR snapshot at `0x023f6e4c` (`mov w0, #0x282` at `0x023ecce0`). |

#### Exact Disassembly of `appFw.so + 0x02860dc8` (Live Active Proxy Recording Getter)
```asm
0x02860dc8: 80af0290  adrp  x0, #0x7e50000
0x02860dcc: 00601391  add   x0, x0, #0x4d8          ; 0x07e504d8 (model_data base)
0x02860dd0: 00544091  add   x0, x0, #0x15, lsl #12  ; 0x07e654d8
0x02860dd4: 00801d91  add   x0, x0, #0x760          ; 0x07e65c38 (&live_proxy_recording)
0x02860dd8: c0035fd6  ret
```
- **5-Instruction Prologue Guard (`u32[5]`):** `{ 0x9002af80u, 0x91136000u, 0x91405400u, 0x911d8000u, 0xd65f03c0u }`

#### Exact Enum Values (Disassembly-Proven in `infra_wrapper_mpr::detail::convert2proxyParams @ 0x03554ed4`)
```asm
0x03554ef4: cbz   w0, #0x3554f3c   ; w0 == 0 -> PROXY_RECORDING_ON  (enables Proxy stream!)
0x03554ef8: cmp   w0, #2
0x03554efc: b.hi  #0x35550dc       ; out-of-range error
0x03554f04: strb  wzr, [x4]        ; w0 == 1 (OFF) or 2 (INVALID) -> proxy_enable = false
```
- **`0u` = `PROXY_RECORDING_ON`** *(CRITICAL: 0 is ON, NOT OFF — requires boot-init self-pointer guard so zeroed QEMU `.bss` never false-triggers!)*
- **`1u` = `PROXY_RECORDING_OFF`**
- **`2u` = `PROXY_RECORDING_INVALID`**

### 2.2 Clean On-Camera `Cinema HUD` (`xpan_stills_block.c`) + `UXMB` v1 Warning Design

`xpan_stills_c2_v1` is already loaded inside `--mode menus-only --lab-scope120p` (Step 27 of 33) and drives both the `UXMB` v1 4-slot CAS toast bus (`H.data + 0x0DA0`, `ux_toast_bus.h`) and the Zone A status pill (`xpan_build_status_pill_v2`).

1. **Zero-Syscall, QEMU-Safe Direct Reader (`xpan_stills_block.c`):**
   ```c
   #define APPFW_PROXY_REC_FN       0x02860DC8ULL /* BKID 0x0276: live active Proxy Recording getter */
   #define APPFW_PROXY_REC_VAL_OFF  0x07E65C38ULL /* u32: 0=ON, 1=OFF, 2=INVALID */
   #define APPFW_PROXY_REC_META_OFF 0x07E65C40ULL /* 24B struct; +0x08 holds self-ptr after appFw boot */

   static const u32 G_PROXY_REC_FN[5] = {
       0x9002af80u, 0x91136000u, 0x91405400u, 0x911d8000u, 0xd65f03c0u
   };

   /* Returns 1 iff Ver. 2.01 appFw.so is booted on live silicon AND live Proxy Recording == ON (0). */
   static u32 read_proxy_rec_on_direct(void) {
       if (H.base < 0x10000ULL) return 0u;
       if (!prologue_ok(H.base, APPFW_PROXY_REC_FN, G_PROXY_REC_FN, 5u)) return 0u;
       /* Guard against zero-init QEMU .bss (0 == ON): require boot-initialized self-pointer at +0x08! */
       u64 meta_va = H.base + APPFW_PROXY_REC_META_OFF;
       if (*(const volatile u64 *)(meta_va + 8ULL) != meta_va) return 0u;
       return (*(const volatile u32 *)(H.base + APPFW_PROXY_REC_VAL_OFF) == 0u) ? 1u : 0u;
   }
   ```

2. **Two-Part Unobtrusive On-Camera UX (Movie Mode `sm == 3u` Only):**
   - **Trigger Condition:** `is_liveview && sm == 3u && proxy_on != 0u` while a 120p / 2CORE Proxy-incompatible mode is loaded (e.g., `scope120p` active or `ff60_mode == 2u/3u`).
   - **Part A — Edge-Triggered `UXMB` v1 Warning Toast (3000 ms, fires once on Movie entry or Proxy OFF→ON transition, never spams):**
     - `prio = UX_PRIO_WARN` (`0`), `accent = UX_ACCENT_GOLD` (`0`, `#F5A623` amber) or `UX_ACCENT_WARN` (`3`, `#F43F5E`), `dur_ms = 3000u`.
     - Text (`32` chars `< 47`-char `UXMB` max): **`"PROXY REC ON · TURN OFF FOR 120P"`** (ASCII fallback `"PROXY REC ON - TURN OFF FOR 120P"` matching `xpan_stills` 5×7 glyph set).
     - Because `UX_PRIO_WARN` pierces both `HUD=Off` and `DISP=NO_INFO` (while honoring `DISP=MONITOR_OFF`), the shooter sees the warning immediately in Movie Live View **before** opening the menu to select `XAVC S HD 120p`.
   - **Part B — Persistent Zone A Amber Safety Pill (`xpan_build_status_pill_v2`):**
     - Placed alongside Priority 1 (`HEAL->STILLS`) and Priority 2 (thermal / battery alerts) so it surfaces in default `HUD=Active Mods` mode and clears immediately the moment **Movie → Proxy Recording = Off** (`0x07e65c38` changes `0 -> 1`).

---

## Layer 3 — Immediate CLI & Studio Hub Pre-Flight UX Guard

Implemented in `tools/apply_a7cii_suite.py` (synced at repo root) and `apps/studio_hub/`:

1. **CLI Pre-Flight Checklist (`lab_preflight_checklist(args, family)`):**
   Printed unconditionally before the step plan for `--lab-scope120p` in NTSC dry-run, PAL dry-run, `--selftest`, and `--go`:
   ```text
   !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
     PRE-FLIGHT CHECKLIST -- --lab-scope120p (2.40:1 CinemaScope 120p (NTSC))
   ------------------------------------------------------------------------------
     1. Set Movie -> Proxy Recording = OFF before switching to XAVC S HD 120p
        (or 100p PAL). Sony fires VIDEO_ENC_OPEN on menu exit; leaving Proxy ON
        triggers Imola2 2CORE_ESRAM_SPEED (0x46f) contention & immediate reboot.
     2. Note: --mode menus-only --lab-scope120p runs standalone (no Open Gate / FF 60p menus in this session)
     3. Battery pull (10 s) always restores 100% stock
   !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
   ```
2. **Post-load `--go` reminder** after `ALL 33 STEPS APPLIED CLEANLY IN ONE USB SESSION!`, confirming `Movie -> Proxy Recording = OFF` before unplugging USB.
3. **Studio Hub Smart Pre-Flight (`apps/studio_hub/hub_model.py` -> `/api/plan` `preflight_hints`):** Elevates an amber warning card **`Set Movie → Proxy Recording = Off`** on the Install view and Pre-Flight modal whenever `scope120p` or high-FPS CinemaScope modes are selected.

---

## Verification Results (Zero USB Touched)

| Check | Command | Result |
|---|---|---|
| NTSC Dry-Run | `python -B tools/apply_a7cii_suite.py --mode menus-only --lab-scope120p` | **PASS** (33 steps + NTSC `120p (NTSC)` pre-flight banner) |
| PAL Dry-Run | `python -B tools/apply_a7cii_suite.py --mode menus-only --lab-scope120p --pal` | **PASS** (33 steps + PAL `100p (PAL)` pre-flight banner) |
| Proxy UX & Binary Proof Regression | Targeted NTSC/PAL dry-run, 33-step selftests, negative checks & `av-cam.bin`/`appFw.so` byte proofs | **PASS (8/8)** |
| Targeted Suite Regression | All 5 `--lab-scope120p` modes (`33/33/34/31/29` steps) + `menus-only` (`29`) + `multi` (`40`) + 4 conflict guards | **PASS (11/11)** |
| Studio Hub Pre-Flight Hints | `python -B apps/studio_hub/test_studio_hub.py` | **PASS (16/16)** |


---

## Wave 32.1 Resolution — Smart Proxy Auto-Gate (`proxy_autogate_c2_v1`) & `ExcMgr` Resume Crash Guard

Instead of asking users to manually toggle **Movie → Proxy Recording = Off** before switching into high-FPS / 2CORE modes, Wave 32.1 ships **`proxy_autogate_c2_v1`** (default-ON across all non-`shutter-only` profiles; opt-out via `--no-proxy-autogate`), compiled from `tools/src/proxy_autogate_cave.S` (`324 B` in virgin `.rela.dyn` cave `appFw.so + 0x01655A00..0x01655B44`, magic `'PRXG'`, `0` ADRP/LSE/FP-SIMD, `0` `av-cam.bin` code writes, `0` NVRAM writes):

1. **Hook 1 — Upstream Proxy Auto-Gate (`appFw.so + 0x03554EF4`, `infra_wrapper_mpr::detail::convert2proxyParams`):**
   - Intercepts the single universal choke point (only 2 callers in `appFw.so`: `MprMovieSetParam @ 0x035709F4` on LiveView `VIDEO_ENC_OPEN` and `MprMovieRecStart @ 0x03574C54`).
   - Reads MPR framerate enum `w3` (`0=23.98p, 1=24p, 2=25p, 3=29.97p, 5=50p, 7=59.94p, 8=100p, 9=119.88p`) and dynamically probes loaded peer states (`ff60p_menu_c2_v1` `'F60P'` `cur_mode`, `cp_wake_heal_lab_c2_v1` `'WHAL'`):
     - **`100p / 119.88p` (`w3 ∈ {8, 9}`):** ALWAYS auto-mutes `ENC_PROXY` (`w0 = 1 → 0x03554F00` clean `PROXY_OFF` path) — protects `--lab-scope120p`, `--lab-sq240p`, `--lab-og1080-120p`, `--lab-og1080-hfr` 100p, and `--lab-allfps` 100p/120p with zero manual menu changes.
     - **`23.98p / 24p / 25p` (`w3 ≤ 2`):** ALWAYS preserves Proxy ON so `play57proxy_c2_v2` 5.7K/6.1K/6.5K/6.9K 16M HEVC Proxy recording & in-camera playback remain 100% intact.
     - **`50p / 59.94p` (`w3 ∈ {5, 7}`):** Auto-mutes when `ff60p_menu_c2_v1` `cur_mode != 0` (`1=FF 16:9, 2=3:2 OG, 3=2.40 Scope`) OR when a Lab CP mode (`'WHAL'`) is active; stock S35 50p/60p (`cur_mode == 0`) stays Proxy ON.
     - **`29.97p` (`w3 == 3`):** Preserves Proxy ON on Flagship/stock; auto-mutes when Lab CP (`'WHAL'`, e.g. `--lab-6k30p-scope` 2CORE / Lab 30p) is active.
   - Leaves Sony's saved Proxy menu setting completely untouched (`0` NVRAM writes) and never causes `ImolaEncStart` desync because `libmpr.so` receives Sony's exact native `PROXY_OFF` parameter block before `VIDEO_ENC_OPEN`.

2. **Hook 2 — `ExcMgr::run_exclusion` `INT_MIN` Suspend-to-RAM Resume Guard (`appFw.so + 0x02470F4C`):**
   - Bench kernel telemetry (`CT6_20261224T112352Z`) captured `im.elf(AppFw)` faulting `0.642 s` into Power OFF → ON Suspend-to-RAM resume at `appFw.so + 0x02470F58` (`ldr w2, [x20, x2, lsl #3]`, `lr = 0x02471BAC`) because Sony checked `eid == 0x80000000` (`INT_MIN`) in sibling routines (`0x0246F560`, `0x024715FC`) but omitted that check at `0x02470F4C` (`ldrsw x2, [x1, #8]`).
   - Hook 2 guards `tbnz x2, #31, 0x02471050` (clean ABI epilogue return), preventing the `0.642 s` resume `SEGV -> WARMBOOT` so 911 ms Suspend-to-RAM `cp_wake_heal_c2_v1` runs reliably on Power OFF → ON.

3. **Calm On-Camera HUD (`xpan_stills_c2_v1`):**
   - Probes `0x03554EF4` + `'PRXG'` magic at `0x01655A00`: when active, replaces the amber `PRX!` / `"PROXY REC ON · TURN OFF FOR 120P"` warning with a calm teal **`PRX AUTO`** Zone A pill + one-time info toast **`"PROXY AUTO-MUTED · HIGH-FPS"`** (preserving the amber warning as fallback when `--no-proxy-autogate` is passed).
   - Verified with `16/16` Host + `121/121` WSL2 QEMU AArch64 real-cave execution tests, `70,679` `xpan_stills_v1` host assertions, and `0` collisions across all `appFw.so` peer headers.
