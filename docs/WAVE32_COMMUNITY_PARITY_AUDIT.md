# Wave 32 Community Parity Audit — Sony ILCE-7CM2 (Ver. `2.01`)

**Target Firmware:** Official Sony ILCE-7CM2 (a7C II) Ver. `2.01` (`BODYDATA.DAT` SHA-256 `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31`)  
**Audited Binaries (Read-Only Disassembly):**
- `appFw.so` (`99,960,744 B`, SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`)
- `cpapp-b.bin` (`18,090,880 B`, base `0x00108000`, SHA-256 `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428`)
- `SysSound.bin` (`66,368 B`, bit-for-bit identical in `nflasha15/share/avsystemsound/SysSound.bin` and `nflasha8/SysSound.bin`, SHA-256 `5d94c660c48afde364fbb936105abdaf5c35f8bf8fc0bfd6945cd12146f6824a`)
- `share/app/string_english*.uxc`, `share/app/image.uxb`, `share/avsystemsound/beeplist.txt`

**Safety & Licensing Contract:** 100% Free, GPL-3.0 Open-Source, 100% Volatile LPDDR4 RAM-Only (`0` NAND flash writes, `0` NVRAM / `Backup_write` calls, `0` paid Sony commercial upgrade licenses). Negative findings and physical/cold-boot boundaries are reported with the same rigor as Go designs.

---

## Executive Summary Matrix (6 Audited Community Features)

| # | Community Feature | Reference Ecosystem Project(s) | Ver. `2.01` Honest Verdict | Brick Risk (Our Design) | Key Ver. `2.01` Addresses / Proof |
|---|---|---|---|---|---|
| **1** | **Skip `"Running on NTSC."` / `"Running on PAL."` Startup Popup** | PAL/NTSC region mods | **GO (Wake/Resume RAM-Only; Cold-Boot Boundary Documented)** | **0 (RAM-Only)** | `appFw.so` `0x02060dcc` (`[CONTROLLER][REP_BOOT]`), Sites `0x0206179c` & `0x02061cf8`, `backup_get_default_ntsc_pal` `0x035aacfc`, UXC `0x0200A1B7` / `0x0200A1B6`, Screens `0x36B` / `0x373` |
| **2** | **Sony `FL2` / `FL3` Creative Looks & Playback Look-ID Badge** | `a7c2-fl23-macos`, `QAQLeonard/a7c2-tools` | **ALREADY SHIPPED (`film_rolls_c2_v1`) + NATIVE PLAYBACK ICONS VERIFIED LIVE** | **0 (RAM-Only)** | `0x035287f0` (`0x03528838` gate), CP `0x0179B100` GamTbl cave + `0x01108d98/eb0`, Playback `translator_icon_content_info_creative_look` `0x023d1cf0` (`idx=22 -> 0x02004AAF`, `idx=23 -> 0x02004AC7` in `image.uxb`) |
| **3A** | **Vertical Display Orientation** | `QAQLeonard/a7c2-tools` | **STRONG GO (`0 B` AP RX Cave, Live Engine in Ver. `2.01`!)** | **0 (RAM-Only)** | Leaves `0x05A19A90` / `0x05A28AE8` (`en9=0`), rows `0x059C0F68` / `0x059C1020`, `sid=0x07E3`, volatile RAM `0x07E732B8` (`0x0286caa0`, **21 live callers**), `area_check_data_vertical.dat` (`1,024,593 B`) |
| **3B** | **Custom E-Shutter Sound (`SysSound.bin` / `BEEP_ID_*`)** | `QAQLeonard/a7c2-tools` | **GO (Tier 1 Instant Remap in AP RAM; Tier 2 Custom 32B-BFP Waveform in CP RAM after 1 RO Probe)** | **0 (RAM-Only)** | `SysSound.bin` (`2,074 × 32 B` BFP frames), `beeplist.txt` parser `0x02759ae8` (`0xB0` stride), `set_adf_table` `0x03439620` -> IPC `0x76` (`0x034ec05c`), `START_SYSTEM_SOUND` `0x034f2f84` |
| **4** | **Aspect6 Full Superset (`17:6`, `65:24`, `5:4`, `7:6`, `21:9`, `2.35:1`)** | `Aspect6` | **STRONG GO (Exact 16-px MCU & `640×480` Geometry Proven for All 6)** | **0 (RAM-Only)** | `cpapp-b.bin` `GetStillImageSize` `0x004a82f4` (`0x004a8398` hooks both `[r8]` W & `[r8,#2]` H); `<= 0.27%` AR error on 33 MP (`5:4` = `0.000%` exact `5840×4672`) and `<= 0.25%` on LCD/EVF |
| **5** | **14-Bit Linear RAW HDR Bracket Merge (3-Shot -> 16-bit HDR `.DNG`)** | In-camera HDR RAW / CompRAW HDR | **PROTOTYPED & VERIFIED (`50/50` Host + `50/50` QEMU ARM64, `0` FP/LSE/ADRP)** | **0 (RAM-Only)** | `tools/src/raw_hdr_merge_core.{h,c}` (`3,624 B` / `906` ARM64 insns, `+9.06 dB` shadow SNR, 2×2 Bayer chroma-safe taper, anti-ghost, 28-tag DNG 1.4, bit-exact `0x6c7703523ef9c4f2`) |
| **6** | **Third-Party E-Mount Lens Limits** | `a7c2-lens` | **HONEST NO-GO (15 fps N/A on 10 fps body; Optical TC physical collision; Breathing requires per-lens polynomial, not bool flag)** | **N/A** | `cpapp` `0x004d0c58` (`DividedInfoBreathingCorrectionData`), `0x003e5ae0` (`CacheFlashBreathingCorrectionData` `0x00ceebb0`), `0x0040c90e` (`Mount_GetLensModelID` `0x01a03cdc`), `appFw` `0x03521660` |

---

## 1. Skip `"Running on NTSC."` / `"Running on PAL."` Startup Popup

### 1.1 Exact Ver. `2.01` UXC String IDs & Caution Tables

Decoding Sony's `UXC` string bank format (`(bank_id << 13) | record_index`, with `libObj` text-type tag `0x02000000`) directly from `nflasha15_unpacked/share/app/string_english_horizontal.uxc` (and `string_english_vertical.uxc`, `bank = 0x0005`):

| String | Bank | Index | 24-bit UXC ID | `appFw.so` `libObj` ID | Caution / Message Table VAs |
|---|---:|---:|---|---|---|
| `"Running on PAL."` | `0x0005` | `438` (`0x01B6`) | `0x00A1B6` | `0x0200A1B6` | `.rodata 0x0372D3D0` (`idx 0x0D50`), `.rodata 0x041ABC10` |
| `"Running on NTSC."` | `0x0005` | `439` (`0x01B7`) | `0x00A1B7` | `0x0200A1B7` | `.rodata 0x0372D3D8` (`idx 0x0D51`), `.rodata 0x041ABBE0` |

### 1.2 Exact `appFw.so` Trigger Disassembly (`[CONTROLLER][REP_BOOT]`)

`backup_get_default_ntsc_pal()` (`0x035AACFC`, reading factory regional default `0x010704FD`) has **exactly one caller** in the entire 100 MB `appFw.so` binary: **`0x02061128`**, inside the boot screen controller **`0x02060DCC`** (vtable entry `.data.rel.ro 0x05B0C510`, debug tag `0x04121CC0: "[CONTROLLER][REP_BOOT]"` and `0x04121D51: "<NPAL> dst:%08x, setting:%08x, default:%08x, nw_rst:%02x"`).

At boot / resume, `0x02060DCC` reads three state values:
- `dst` (`[x29, #0xA8]`) via `0x02881ECC` -> `*(u32*)(appfw + 0x07ECC688)` (`ntsc_pal_selector_dst`: `1` = selector supported)
- `setting` (`[x29, #0xAC]`) via `0x0287ABD8` -> `*(u32*)(appfw + 0x07E82C90)` (`0` = NTSC, `1` = PAL)
- `default` (`[x29, #0xB8]`) via `0x035AACFC` (`backup_get_default_ntsc_pal`)

It then evaluates the popup condition at **two exact sites** inside `0x02060DCC`:

1. **Site A — Normal Boot Path (`0x0206179C..0x0206188C`):**
   ```asm
   0x0206179c: ldr  w0, [x29, #0xa8]   ; dst
   0x020617a0: cmp  w0, #1
   0x020617a4: b.ne #0x206189c         ; skip if dst != 1
   0x020617a8: ldr  w1, [x29, #0xac]   ; setting (0=NTSC, 1=PAL)
   0x020617ac: ldr  w0, [x29, #0xb8]   ; default (factory region)
   0x020617b0: cmp  w0, w1
   0x020617b4: ldr  w1, [x29, #0xa4]   ; nw_rst
   0x020617b8: cset w0, eq
   0x020617bc: orr  w0, w1, w0         ; skip if setting == default || nw_rst != 0
   0x020617c0: cbnz w0, #0x206189c
   ...
   0x020617e0: ldr  w0, [x29, #0xac]
   0x020617e4: cbz  w0, #0x2061880     ; setting==0 (NTSC) -> mov w2, #0x36b ("Running on NTSC.")
   0x020617e8: cmp  w0, #1
   0x020617ec: b.eq #0x2061888         ; setting==1 (PAL)  -> mov w2, #0x373 ("Running on PAL.")
   ```

2. **Site B — Suspend-to-RAM Resume / Power-Switch Wake Path (`0x02061CF8..0x02061DBC`):**
   ```asm
   0x02061cf8: ldr  w0, [x29, #0xa8]   ; dst
   0x02061cfc: cmp  w0, #1
   0x02061d00: ldr  w0, [x29, #0x98]   ; boot_type == 3 (resume)
   0x02061d04: ccmp w0, #3, #0, eq
   0x02061d08: b.ne #0x2061dd0         ; skip popup
   0x02061d0c: ldr  w1, [x29, #0xac]   ; setting
   0x02061d10: ldr  w0, [x29, #0xb8]   ; default
   0x02061d14: cmp  w1, w0
   0x02061d18: b.eq #0x2061dd0         ; skip if setting == default
   ...
   0x02061d38: ldr  w0, [x29, #0xac]
   0x02061d3c: cbz  w0, #0x2061da8     ; -> mov w2, #0x36b ("Running on NTSC.")
   0x02061d40: cmp  w0, #1
   0x02061d44: b.eq #0x2061db8         ; -> mov w2, #0x373 ("Running on PAL.")
   ```

### 1.3 Clean 100% Volatile RAM Suppression Design (`0` NAND, `0` NVRAM)

- **Patch Footprint (2 AArch64 words in volatile `appFw.so` `.text`, `0 B` RX cave, `0` NVRAM):**
  - `0x020617A4`: `b.ne #0x206189c` (`0x540007C1`) -> unconditional `b #0x206189c` (`0x1400003E`)
  - `0x02061D08`: `b.ne #0x2061dd0` (`0x54000641`) -> unconditional `b #0x2061dd0` (`0x14000032`)
- **Alternative `0`-word `.text` design:** Because `0x035AACFC` (`backup_get_default_ntsc_pal`) has a single caller (`0x02061128`), a 3-instruction RAM patch at `0x035AACFC` loading `*(u32*)(appfw + 0x07E82C90)` into `*x0` and returning forces `default == setting` for both Site A and Site B identically without touching `REP_BOOT` control flow.
- **Level 38 Put-Back:** Restores original instructions bit-for-bit (`0` bytes left modified).
- **Honest Cold-Boot Boundary:** Because `REP_BOOT` runs during initial battery insertion *before* USB-C Jiritsu loads volatile RAM modules, a 100% volatile RAM hook suppresses the `"Running on NTSC."` / `"Running on PAL."` popup on **every Suspend-to-RAM wake and power-switch cycle** (the exact on-set lifecycle preserved by our silicon-proven `911 ms` Wake-Heal!), while keeping signed NAND and `Backup` NVRAM (`0x010704FD`) 100% factory untouched (`0` brick risk).

---

## 2. Sony `FL2` / `FL3` Creative Looks & Playback Look-ID Badge

### 2.1 Why Our Volatile RAM `film_rolls_c2_v1` Already Supersedes Flash-Based `a7c2-fl23-macos`

Binary audit of Ver. `2.01` `appFw.so` + `cpapp-b.bin` confirms that Sony's firmware already contains the UI metadata and Cetus IPC routes for `FL2` and `FL3`:
- **Creative Look Leaf (`0x05A2FDE0`):** Row 6 (`0x05999298`, `cl_val = 17` -> `FL2`, UXC `0x00A9CC` / `0x1C6E0B`) and Row 7 (`0x05999350`, `cl_val = 18` -> `FL3`, UXC `0x00AA62` / `0x1C6E0A`) ship in stock Ver. `2.01`.
- **IPC Gate (`APPFW_FL23_CONV_FN` @ `0x035287F0`):** Jump table `0x04C7CF7C` (`10` entries) already maps `base_look` onto Cetus `PID 0x402F` codes `0x11` (`FL2`) and `0x12` (`FL3`) when gated open at `0x03528838` (`0x01000706`).
- **Coprocessor ISP Tables (`cpapp-b.bin`):** Stock Ver. `2.01` leaves `GamDir` entries `gam[5..6]` (`0x01108D98`) / `gam[15..16]` (`0x01108EB0`) NULL and CC1/BLK13 banks `22..25` (`0x01795380` / `0x0179A490`) zeroed. Our existing **`film_rolls_c2_v1`** module populates all **14 pure-data CP ISP regions** — including dedicated `FL2`/`FL3` Photo+Movie 129-point `GamTblData` curves in unused BLK13 zero banks `26..30` (`0x0179B100`, `3,456 B`) — strictly in volatile RAM (`0 B` `cpapp` `.text` patches, `0` NAND, `0` NVRAM, `61 KB` 4-cluster bulk DMA), delivering 12 photochemical film rolls (`Photo == Movie` parity) with **zero brick risk** (unlike persistent flash/NVRAM tools such as `a7c2-fl23-macos`).

### 2.2 Playback EXIF / Look-ID Badge Audit (`0x023D1CF0`)

Disassembly of `translator_icon_content_info_creative_look::translate` (`0x023D1CF0`) reveals that **Ver. `2.01` already includes full native Playback icon and text support for `FL2` and `FL3`**:

- Reads Stills EXIF `content_info` Creative Look code from `[x3, #0xD64]` (enabled flag `[x3, #0xD60]`) or Movie metadata from `[x3, #0x2F14]` (`[x3, #0x2F10]`), bounds-checked via `cmp w1, #0x17; b.hi 0x23d1da4` against the **24-entry jump table at `0x041AF2DC`**:

| `content_info` Enum | Creative Look | Jump Target | `libObj` Icon Resource ID | Verified in `image.uxb`? |
|---:|---|---|---|---|
| `0` (`0x00`) | `ST` | `0x023D1DEC` | `0x02000713` | Yes (`27` refs) |
| `1` (`0x01`) | `PT` | `0x023D1E30` | `0x02000714` | Yes |
| `2` (`0x02`) | `NT` | `0x023D1E20` | `0x02000719` | Yes |
| `6` (`0x06`) | `BW` | `0x023D1E68` | `0x0200071E` | Yes |
| `12` (`0x0C`) | `VV` | `0x023D1E28` | `0x02000715` | Yes |
| `17` (`0x11`) | `SE` | `0x023D1E70` | `0x0200071F` | Yes |
| `18` (`0x12`) | `IN` | `0x023D1E40` | `0x02002262` | Yes |
| `19` (`0x13`) | `FL` | `0x023D1E38` | `0x02002261` | Yes (`7` refs) |
| `20` (`0x14`) | `SH` | `0x023D1E58` | `0x02002263` | Yes |
| `21` (`0x15`) | `VV2` | `0x023D1E60` | `0x02002260` | Yes |
| **`22` (`0x16`)** | **`FL2`** | **`0x023D1E48`** | **`0x02004AAF`** | **Yes (`11` refs)** |
| **`23` (`0x17`)** | **`FL3`** | **`0x023D1E50`** | **`0x02004AC7`** | **Yes (`7` refs)** |

- Similarly, the Creative Look label switch at `0x0217FD0C` (`mov w26, #0xA9CC` -> `'FL2'`) and `0x0217FD14` (`mov w26, #0xAA62` -> `'FL3'`) already renders native `FL2`/`FL3` text strings.
- **Wave 32 Playback Custom Film-Roll Badge Enhancement:** When reviewing images captured under `film_rolls_c2_v1` (Roll A Fuji/Ricoh 6 or Roll B Kodak/Cine 6), Sony's native Playback screen already renders `VV2 / FL / FL2 / FL3 / IN / SH` from MakerNote EXIF. Pairing an optional read-only Playback HUD badge inside `xpan_stills_c2_v1`'s `OffBitmap` hook (displaying the active custom stock alias such as `FL2 · PORTRA 400` or `FL3 · CINESTILL 800T` when `sysmode == 4` Playback Info is open) gives full custom Look-ID visibility with `0` NAND writes.

---

## 3. Vertical Display Orientation & Custom E-Shutter Sound

### 3A. Vertical Display Orientation (`A7C II Tools` Parity) — **STRONG GO (`0 B` RX Cave)**

Disassembly of Ver. `2.01` `appFw.so` establishes that Sony's **Vertical Display** orientation engine is **compiled in and live** on ILCE-7CM2 (`PRODUCT_MODEL_PP`, col `9`), gated solely by `en9 = 0` menu visibility flags:

| Artifact / Symbol | Ver. `2.01` Address / Value | Forensic Proof |
|---|---|---|
| BKID | `0x02CF1906` (`BKID_APP_SETTING_VERTICAL_DISPLAY`) | Paired with `sid = 0x07E3`; registered in `.text` at `0x02EFBB3C`, `0x02F7C100`, `0x02FF99DC` |
| UXC Strings | `0x008C86` (`"Vertical Display"`), `0x008E45/46`, `0x0064FD` | `string_english_func_j.uxc` + `string_english_g.uxc` (notes mutual exclusion with `TC`/`U-Bit`) |
| Vertical Layout Assets | `share/app/area_check_data_vertical.dat` (`1,024,593 B`) + 34× `string_*_vertical.uxc` | All 34 languages ship vertical string banks (`Bank 0x0005` odd banks `1..67`) |
| Menu Leaves | `0x05A19A90` (`en_flags=[1,1,1,0...]`) & `0x05A28AE8` (`en_flags=[0,0,0,0,1,...,1]`) | Both have `en9 = 0` for `PP`, `nrows = 2`, `rows = 0x059C0F68`, `sid = 0x07E3` |
| Menu Rows | `0x059C0F68` (`alias=3148`, `idx60=0`, `en9=0`) & `0x059C1020` (`alias=3149`, `idx60=1`, `en9=0`) | `0 = VERTICAL_DISPLAY_ON`, `1 = VERTICAL_DISPLAY_OFF` |
| Callbacks | `cond=0x01BF20E0`, `get=0x01BA4BB0`, `set=0x01C12D4C`, `commit=0x01C271EC`, `avail=0x01BA4B08` | Standard `.data.rel.ro` leaf callbacks |
| Volatile `.bss` State | `appfw + 0x07E732B8` (getter `0x0286CAA0`, meta `0x0286CAB4` -> `+0x07E732C0`) | **21 live callers** (`0x1E4C5E4`, `0x1E64674`, `0x1E6CD10`, `0x1ED0BE4`, `0x1ED9704`, `0x1F68710`, `0x20412D8`, `0x2579484`, etc.) |
| Product-Class Gate (`0x01E4C5E4..0x01E4C6CC`) | `bl 0x01797D44` (`PRM_FEATURE_MANAGER_menu_item`) -> `cmp w0, #0x19` (`LS` only!) | **Does NOT block `PP` (`menu_item == 9`)!** When `*(u32*)(0x07E732B8) == 0` (`ON`), `PP` falls directly through to `0x01E4C658` and reads screen-rotation table `[0x05B4CFD0 + sid*0x60 + 0x10]`! |

**RAM-Only Module Architecture (`vertical_disp_c2_v1`, `0 B` RX Cave, `0` NVRAM):**
- Identical architecture to Wave 31 `lang_unlock_c2_v1`: enable `en9: 0 -> 1` on `0x05A19A90` (and its 2 rows `0x059C0F68` / `0x059C1020`), hook `.data.rel.ro` `get`/`set`/`commit`/`avail` into an anonymous RX `pb_block` that toggles volatile `*(u32*)(appfw + 0x07E732B8)` + shadow and notifies `sid=0x07E3` **without** invoking `Backup_write` (`0x02CF1906`), and restores original bytes cleanly on L38 Put-Back.
- *Hardware Bring-Up Caveat:* Verify on physical ILCE-7CM2 that every active `PP` LiveView screen ID has vertical coordinates in `area_check_data_vertical.dat` and honor Sony's `TC`/`U-Bit` mutual exclusion (`0x0064FD`).

### 3B. Custom E-Shutter Sound (`SysSound.bin` / `BEEP_ID_*`) — **GO (Two-Tier RAM-Only, `0` NAND)**

#### Decoded `SysSound.bin` Binary Format & Slot Map

Inspection of `SysSound.bin` (`66,368 B`, `0x10340` B, SHA-256 `5d94c660c48afde364fbb936105abdaf5c35f8bf8fc0bfd6945cd12146f6824a`, identical across `nflasha15` and `nflasha8`) and `share/avsystemsound/beeplist.txt` confirms:
- **Exact Framing:** `66,368 / 32 = 2,074` fixed **32-byte Sony BFP/ADPCM frames**. Across all `2,074` frames, `byte[0]` strictly lies in `{0..8, 16..24}` (`0/2074` frames `> 0x1F`, whereas 16-byte stride violates this on `1,534/4,148` positions): bit 4 selects predictor filter (`{0, 1}`), bits 3..0 encode block shift exponent (`0..8`), and bytes `1..31` store 31 signed 8-bit residual samples.
- **E-Shutter `PIN` Slots (`beeplist.txt`):**

| `BEEP_ID_*` | ID | Stock Sound File | `FileOffset` | `Size` | Frames (32 B) |
|---|---:|---|---:|---:|---:|
| `BEEP_ID_KA` | `0x0001` | `Dslr_Emnt_Shutter_Ka.bin` | `0x0000` | `0x0080` | `4` |
| `BEEP_ID_SHA` | `0x0002` | `Dslr_Emnt_Shutter_Sha.bin` | `0x0080` | `0x04C0` | `38` |
| `BEEP_ID_KASHA` | `0x0003` | `Dslr_Emnt_10FPS_Kasha2.bin` | `0x0540` | `0x04C0` | `38` |
| `BEEP_ID_SPOT_KASHA` | `0x003C` | `20fps_KaSha.bin` | `0x4A40` | `0x15C0` | `174` |
| `BEEP_ID_SHUTTER_SHA_12BIT_APSC` | `0x003E` | `Dslr_Emnt_Shutter_Sha2.bin` | `0x6000` | `0x04C0` | `38` |
| `BEEP_ID_SHUTTER_SHA_14BIT_FULL` | `0x003F` | `Dslr_Emnt_Shutter_Sha3.bin` | `0x64C0` | `0x0740` | `58` |
| `BEEP_ID_SHUTTER_SHA_14BIT_APSC` | `0x0040` | `Dslr_Emnt_Shutter_Sha4.bin` | `0x6C00` | `0x05C0` | `46` |
| `BEEP_ID_SHUTTER_KASHA_12BIT_APSC` | `0x0041` | `Dslr_Emnt_Shutter_PP_12Bit_APSC.bin` | `0x71C0` | `0x0380` | `28` |
| `BEEP_ID_SHUTTER_KASHA_14BIT_FULL` | `0x0042` | `Dslr_Emnt_10FPS_Kasha3.bin` | `0x7540` | `0x0740` | `58` |
| `BEEP_ID_SHUTTER_KASHA_14BIT_APSC` | `0x0043` | `Dslr_Emnt_10FPS_Kasha4.bin` | `0x7C80` | `0x05C0` | `46` |

- **Runtime Dispatch Chain (`appFw.so` -> `cpapp-b.bin` / `av-cam.bin`):**
  1. `appFw.so` `0x02759AE8` opens `/usr/share/avsystemsound/beeplist.txt` (`0x048CFA83`, `<= 0x7800 B`) and parses each entry into an in-memory array of `0xB0`-byte (`176`-byte) descriptors holding `FileOffset` (`+0x40`), `Size` (`+0x30`), `KindID` (`+0x24`), `Priority` (`+0x20`), and `RsrcAcsType` (`+0x21`).
  2. `model::sequence_set_audio_signals::set_adf_table` (`0x03439620`) packs the `0xB0`-byte entry fields and transmits them over IPC `0x76` (`0x034C7458` -> `0x034EC05C`) to the CP/Imola2 `AdfSystemSound` (`GleeOutput`, `av-cam.bin` `RecvSystemSound @ 0x00402E26`) audio engine.
  3. Triggering a sound invokes `MSGID_START_SYSTEM_SOUND_CMD` (`0x034C7D98` -> `0x034F2F84`, IPC `0x9B`, header `0x200D/0x032B`, target `0x747`).

#### 100% Volatile RAM-Only Custom Sound Architecture (`0` NAND Writes)
Unlike NAND-patching tools (`A7C II Tools`, which flashes `SysSound.bin` into internal storage), a zero-brick volatile RAM design cleanly splits into two tiers:
1. **Tier 1 — Instant AP-RAM Slot Remapping (`0 B` NAND, `0` CP Writes):** Mutate the parsed `0xB0`-byte `beeplist` entries in `appFw.so` RAM (or intercept `set_adf_table @ 0x03439620`) to point E-shutter `BEEP_ID_*` slots (`0x0001..0x0003`, `0x003E..0x0043`) at any built-in sound profile (`20fps_KaSha` `0x4A40`, crisp `12Bit_APSC` `0x71C0`, silent `0x0000` length, etc.) and commit live via IPC `0x76`.
2. **Tier 2 — True Custom WAV -> 32B-BFP Upload into Volatile CP RAM (`0 B` NAND):** At boot, `nflasha8/SysSound.bin` (`66,368 B`) is staged into CP/Imola2 DRAM. One read-only live-silicon `readcheck` signature scan matching the unique 32-byte `Dslr_Emnt_Shutter_Sha.bin` fingerprint (`17 00 01 01 03 00 FE 00 ...` at `+0x80`) pins the live runtime CP DRAM address; Studio Hub's WAV->32B-BFP encoder then uploads custom mechanical-Leica / rangefinder / film-SLR shutter clicks strictly into volatile RAM over `DMMCP` DMA + `sen_control_cache_cpimj(1, ...)` (`0` NAND writes, 10s battery pull restores factory Sony shutter click).

---

## 4. Aspect6 Full Superset (`17:6`, `65:24`, `5:4`, `7:6`, `21:9`, `2.35:1`)

### 4.1 `cpapp-b.bin` `GetStillImageSize` (`0x004A82F4`) Bidirectional Crop Proof

Disassembly of `cpapp-b.bin` `GetStillImageSize` (`0x004A82F4..0x004A83A8`) proves both width and height are written right at our existing `xpan_cp_c2_v1` Hook 1 (`0x004A8398`):
```asm
0x004a8390: ldrh.w   r0, [sp]        ; stock width  (u16)
0x004a8394: strh.w   r0, [r8]        ; out->w = stock_w
0x004a8398: ldrh.w   r0, [sp, #2]    ; stock height (u16)  <-- Hook 1 b.w #0x00c2fea0
0x004a839c: strh.w   r0, [r8, #2]    ; out->h = stock_h
```
Because both `[sp]` (`stock_w`) and `[sp, #2]` (`stock_h`) sit on the stack and `[r8]` (`out->w`) / `[r8, #2]` (`out->h`) are writable right at Hook 1, extending `xpan_cp_c2_v1` to cover **all 6 Aspect6 ratios** requires **zero new CP hook sites**:
- **Letterboxed panoramas (`17:6`, `65:24`, `2.35:1`, `21:9`):** Keep `out->w = stock_w`, crop `out->h = (((stock_w * den) / num) + 8) & ~15` (exact 16-px 4:2:0 JPEG MCU alignment).
- **Pillarboxed medium/large-format ratios (`5:4`, `7:6`):** Keep `out->h = stock_h`, crop `out->w = (((stock_h * num) / den) + 8) & ~15` — identically to how stock Sony `4:3` (`6224×4672`) and `1:1` (`4672×4672`) center-crop sensor width!

### 4.2 Verified Centered 33 MP (`7008×4672`) & Multi-Size Capture Table (16-px MCU Aligned)

Every single dimension satisfies `W % 16 == 0`, `H % 16 == 0`, even centered offset `(x0 % 2 == 0, y0 % 2 == 0)`, and `<= 0.27%` aspect error (`5:4` is **`0.000%` exact**):

| Aspect6 Ratio | Exact Fraction | 33 MP FF L (`7008×4672`) | Center Offset `(x0, y0)` | Crop Axis | Output MP | Aspect Err | FF M / APS-C L | FF S | APS-C M | APS-C S | ScreenNail (`1920` / `1616`) |
|---|---|---|---|---|---:|---:|---|---|---|---|---|
| **`17:6`** | `17:6` (`2.833`) | **`7008 × 2480`** | `(0, 1096)` | V (Letterbox) | `17.38 MP` | `0.266%` | `4608×1632` | `3504×1232` | `3072×1088` | `2304×816` | `1920×672` / `1616×576` |
| **`65:24`** *(XPAN)* | `65:24` (`2.708`) | **`7008 × 2592`** | `(0, 1040)` | V (Letterbox) | `18.16 MP` | `0.171%` | `4608×1696` | `3504×1296` | `3072×1136` | `2304×848` | `1920×704` / `1616×592` |
| **`2.35:1`** *(Scope)* | `47:20` (`2.350`) | **`7008 × 2976`** | `(0, 848)` | V (Letterbox) | `20.86 MP` | `0.206%` | `4608×1968` | `3504×1488` | `3072×1312` | `2304×976` | `1920×816` / `1616×688` |
| **`21:9`** *(Cinema)* | `7:3` (`2.333`) | **`7008 × 3008`** | `(0, 832)` | V (Letterbox) | `21.08 MP` | `0.152%` | `4608×1968` | `3504×1504` | `3072×1312` | `2304×992` | `1920×816` / `1616×688` |
| **`5:4`** *(4×5 LF)* | `5:4` (`1.250`) | **`5840 × 4672`** | `(584, 0)` | H (Pillarbox) | `27.28 MP` | **`0.000%`** | `3840×3072` | `2928×2336` | `2560×2048` | `1920×1536` | `1344×1080` / `1344×1080` |
| **`7:6`** *(6×7 MF)* | `7:6` (`1.167`) | **`5456 × 4672`** | `(776, 0)` | H (Pillarbox) | `25.49 MP` | `0.098%` | `3584×3072` | `2720×2336` | `2384×2048` | `1792×1536` | `1264×1080` / `1264×1080` |

*(Note: `65:24` and `2.35:1` match existing `xpan_stills_block.c` lines 15–20 bit-for-bit. If an operator prefers DCI `64:27` [`2.370:1`] over `21:9` [`7:3 = 2.333:1`], `7008 × 2960` is 1 MCU row shorter than `2.35:1`.)*

### 4.3 Verified `640×480` OffBitmap Geometry (`3:2` LCD & `4:3` EVF)

Matches `frame_guides_block.c::fg_compute_active_viewport` / `fg_inscribe_aspect` and `xpan_stills_block.c::xpan_calc_aspect_bar_height` (exact anamorphic pixel-aspect mapping on `640×480` `RGBA4444`/`ABGR8888`, `<= 0.25%` physical panel aspect error):

| Aspect6 Ratio | LCD `3:2` Viewport `(0,0,640,480)` Active Rect | LCD Bars `(L/R, T/B)` | LCD Phys AR (Err) | EVF `4:3` Viewport `(0,27,640,426)` Active Rect | EVF Bars in VP `(L/R, T/B)` | EVF Phys AR (Err) |
|---|---|---|---|---|---|---|
| **`17:6`** | `(0, 113, 640, 254)` | `(0 px, 113 px)` | `2.8346` (`0.05%`) | `(0, 127, 640, 226)` | `(0 px, 100 px)` *(127 tot)* | `2.8319` (`0.05%`) |
| **`65:24`** | `(0, 107, 640, 266)` | `(0 px, 107 px)` | `2.7068` (`0.06%`) | `(0, 122, 640, 236)` | `(0 px,  95 px)` *(122 tot)* | `2.7119` (`0.13%`) |
| **`2.35:1`** | `(0,  87, 640, 306)` | `(0 px,  87 px)` | `2.3529` (`0.13%`) | `(0, 104, 640, 272)` | `(0 px,  77 px)` *(104 tot)* | `2.3529` (`0.13%`) |
| **`21:9`** | `(0,  86, 640, 308)` | `(0 px,  86 px)` | `2.3377` (`0.19%`) | `(0, 103, 640, 274)` | `(0 px,  76 px)` *(103 tot)* | `2.3358` (`0.10%`) |
| **`5:4`** | `(54,  0, 532, 480)` | `(54 px,  0 px)` | `1.2469` (`0.25%`) | `(54,  27, 532, 426)` | `(54 px,  0 px)` | `1.2488` (`0.09%`) |
| **`7:6`** | `(71,  0, 498, 480)` | `(71 px,  0 px)` | `1.1672` (`0.04%`) | `(71,  27, 498, 426)` | `(71 px,  0 px)` | `1.1690` (`0.20%`) |

**Integration Path (`xpan_stills_c2_v1` v2 + `frame_guides_c2_v1`):** `frame_guides_c2_v1` already supports both pillarbox and letterbox rects with `FG_MATTE_100` solid blackout; upgrading `xpan_cp_c2_v1` Hook 1 (`0x004A8398`) + adding a 30-line symmetric vertical-bar helper to `xpan_stills_block.c` (and moving to a 7-row dead donor leaf for `Off + 6 ratios`) delivers 100% Aspect6 parity with `0` NAND writes.

---

## 5. 14-Bit Linear RAW HDR Bracket Merge Kernel (`raw_hdr_merge_core.{h,c}`)

### 5.1 Architecture (Ready to Plug Into `raw_stack_c2_v1` v3)

Staged at `tools/src/raw_hdr_merge_core.h`, `tools/src/raw_hdr_merge_core.c`, and `tools/tests/test_raw_hdr_merge_v1.c`:
- **Pure-Integer Fixed-Point Radiance Fusion (`0` float, `0` heap, `0` libc):**
  - Accepts `2` or `3` 14-bit linear Bayer RAW frames sorted darkest-to-brightest with Q8 exposure ratios `exp_ratio_q8[k]` (default `-2 / 0 / +2 EV` = `256 / 1024 / 4096`), subtracting IMX710 black level (`512`) and scaling into 16-bit linear CFA space (`0..65535`, `scale_q8 = 1057`).
  - **Inverse-Variance SNR Weighting:** Weights scale with relative exposure (`snr_gain[k] = exp_ratio_q8[k] >> 4`), letting photon-rich `+2 EV` shots dominate deep shadows (`+9.06 dB` SNR boost over a single `0 EV` shot).
  - **2×2 Bayer Quad-Coupled Highlight Taper:** Computes `qmax_lin = max(R, G1, G2, B)` across each 2×2 superpixel and applies one unified highlight taper `[80%, 95%]` to all 4 photosites — preventing magenta highlight tint when Green saturates ahead of Red/Blue.
  - **Highlight-Aware Poisson-Gaussian Anti-Ghosting:** Anchors moving-subject rejection to `0 EV` (`anchor_idx = 1`), automatically falling back to `-2 EV` (`ref_k = 0`) whenever `0 EV` enters highlight saturation so bright clouds/sky are never falsely rejected.
  - **Streaming 64-Row Bands + Even Bayer Alignment:** Processes `7008×4672` in 64-row bands matching `raw_stack_c2_v1` v3's `< 4 MB` anonymous-`mmap` budget and supports per-frame even-pixel `(dx, dy)` shifts.
  - **28-Tag 16-Bit Linear Adobe DNG 1.4 Emitter (`hdr_dng16_build_header`):** Writes strictly ascending TIFF 6.0 / DNG 1.4 tags (`BitsPerSample=16`, `Photometric=32803`, `BlackLevel=0`, `WhiteLevel=65535`, Sony ILCE-7CM2 D65 `ColorMatrix1`, `AsShotNeutral`, `LinearResponseLimit=1/1`, and `BaselineExposure=+200/100` so Lightroom/DaVinci Resolve opens midtones at exact `0 EV` with `+2 EV` unclipped highlight headroom).

### 5.2 Verification Results (`-O2 -Wall -Wextra -Werror` + Capstone ARM64 ISA Audit)

| Gate | Result | Measured Evidence |
|---|---|---|
| **Host x86_64 Unit Tests** (`ziglang cc -std=c99 -O2 -Wall -Wextra -Werror`) | **PASS (`50/50`)** | Deep-shadow SNR `+9.06 dB`, max linear ramp error `<= 20 LSB` (`< 0.03%`), R/G highlight error `< 0.25%` (`0` magenta), `80/80` unsaturated `+2/-2 EV` moving-subject quads rejected, `0` false highlight rejections, `<= 10 LSB` shifted alignment, 28-tag DNG 1.4 valid |
| **WSL2 QEMU ARM64 Cortex-A53 Static Unit Tests** (`-target aarch64-linux-musl -mcpu=cortex_a53 -O2 -Wall -Wextra -Werror`) | **PASS (`50/50`)** | **Bit-exact** DNG16 `FNV1a-64 = 0x6c7703523ef9c4f2` identical to Host x86_64 |
| **Freestanding ARM64 Object ISA Audit** (`-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only -mno-implicit-float -mcmodel=tiny -Oz`) | **PASS** | `.text = 3,624 B` (`906` insns), **`0` FP/SIMD registers**, **`0` FP-arith**, **`0` ADRP**, **`0` ARMv8.1 LSE**, **`0` undefined libc symbols** |

---

## 6. Third-Party E-Mount Lens Limits (`a7c2-lens`) — Honest Go / No-Go Proof

Auditing `appFw.so` and `cpapp-b.bin` separates three distinct claims often grouped under "third-party E-mount lens limits":

| Sub-Feature | Honest Verdict on ILCE-7CM2 Ver. `2.01` | Exact Ver. `2.01` Binary / Hardware Proof |
|---|---|---|
| **1. `15 fps` Third-Party Burst-Rate Cap** | **N/A / PHYSICAL NO-GO** | Sony's `15 fps` third-party AF-C burst cap applies to `30–120 fps` stacked-sensor bodies (a1 / a9 III). The ILCE-7CM2 (IMX710) physical burst ceiling is **`10 fps` Hi+** on both mechanical and electronic shutter regardless of lens vendor (`cpapp` `customFps_Elec_HiPlus` @ `0x00F7C09C`). There is no `15 fps` third-party cap to remove on a7C II. |
| **2. Focus Breathing Compensation on 3rd-Party Lenses** | **UI-SPOOF NO-GO / CALIBRATED-TABLE LAB R&D** | `appFw.so` `0x03521660` (`convert_breathing_correction_lens_type_notify`) and `0x0352C3E8` (`set_breathing_compensation_i`, `PID_SET_BREATHING_CORRECTION`) are only UI/IPC relays. Inside `cpapp-b.bin`, `0x004D0C58` (`FW: Breathing off id:%04x`) calls `0x00B273F0` to verify that the lens actually transmitted a **per-lens optical breathing magnification polynomial** over the E-mount serial protocol (`Camera::Lens::DividedInfoBreathingCorrectionData` @ `0x00CE70B0`, `CallBack_BreathingCorrectionDataCom_1st/2nd`, flash cache `CacheFlashBreathingCorrectionData @ 0x003E5AE0` -> `0x00CEEBB0`). Third-party lenses fail with `data_ptr is null` (`0x00F87C1D`). Spoofing `NID_BREATHING_CORRECTION_LENS_TYPE = SUPPORT` without a real optical breathing curve produces zero or erratic focal pumping; genuine support would require injecting calibrated per-lens breathing polynomials into CP RAM (`Lab R&D`). |
| **3. Sony Optical Teleconverters (`SEL14TC` / `SEL20TC`)** | **PHYSICAL HARDWARE SAFETY NO-GO** | `cpapp-b.bin` `Mount_GetLensModelID` (`0x0040C90E`) reads active lens struct `*(u32*)0x01A03CDC` (`[+0x2B..+0x2C]` `LensModelID` and `[+0x67..+0x68]` `TeleconID` when `*(u32*)(0x01A03AC0 + 0x10) == 5` via `0x00A909B0`), while `PID_SET_E_TELECON` (`0x00354710` -> `[0x0165A720 + 0x1E4]`) is strictly digital Smart/Clear-Image Teleconverter. Sony's optical `SEL14TC`/`SEL20TC` teleconverters feature a protruding front optical group that physically collides with the rear glass of unsupported third-party lenses; bypassing teleconverter checks carries physical optical-damage risk and is therefore classified an **Honest No-Go**. |
