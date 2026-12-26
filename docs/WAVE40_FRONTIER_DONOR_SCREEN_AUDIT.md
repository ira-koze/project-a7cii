# Wave 40 — Ver. 2.01 Frontier Donor Screen/Widget Audit, SD `Fsys` Fix & Cinema Lab Integration

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`appFw.so` SHA-256 `2ea02f7e...`, `libInfraFsys.so` SHA-256 `33451a88...`)  
**Scope:** Full Ver. `2.01` binary audit across all 14 Frontier opt-in leaves, relocation & Radio-List archetype enforcement for all 10 broken/defective leaves (+ `qr_labs` peer pointer update), `#339` `libInfraFsys.so` `"/dev/mmcaa"` MBR-SDHC/SDXC fix across all 4 Frontier SD modules, and Cinema Lab `Tab 0 G04` (`"Cinema Lab: Frontier"`) integration.

---

## 1. Root-Cause Diagnosis of Real-Silicon Hardware Failures

Real-silicon testing uncovered three concrete menu widget failures plus a menu-organization gap:

1. **`wifi_gallery_c2_v1` (old `didx=0x0238`, `0x05A23040`):** *"opened a voice memo thing with an option to like increase the number"*
   - **Ver. `2.01` Root Cause:** `0x0238` is Sony's stock **`Voice Memo Play Vol.`** leaf (`Tab 5 G02[6]`). Its primary screen ID at `+0x20` is **`0x00ED` (`scr7185_0001`)** — Sony's dedicated numeric volume stepper screen, **NOT** the standard radio-list screen `0x02E1` (`scr7001_1005`). Even with valid `pb_block` rows, Sony's UI router launched the Voice Memo volume stepper widget.
2. **`apple_live_photo_c2_v1` (old `didx=0x0024`, `0x05AD08B0`):** *"gives you two choices which fps, but it didn't change to either it just stayed off"*
   - **Ver. `2.01` Root Cause:** `0x0024` is Sony's stock **`Rec Frame Rate`** child[0] inside **LIVE container `cid=0x0023` (`[IC]Movie Settings`, `vis=(1,1)`)**, with `scr=(0x02E1, 0x00D4 scr7036_0009)` and custom `cond` `0x01B887D0`. Worse, `appFw.so` **`0x01B5DADC`** hard-hijacks `didx in [0x0024..0x002A]` and dynamically rewrites the menu list to the active movie codec's frame-rate choices (`30p`/`24p`) instead of using our patched row callbacks!
3. **`melanin_tone_c2_v1` (old `didx=0x002A`, `0x05AE2770`):** *"melanin skin lab crashed when i went on it but same thing its just fps not necessarily like choices"*
   - **Ver. `2.01` Root Cause (Dual Bug):**
     - Same live `cid=0x0023` **`Rec Frame Rate`** FPS hijacker (`0x01B5DADC`, `scr=(0x02E1, 0x00D4)`, custom `cond` `0x01B88D10`), which crashed on real silicon when entering the hijacked FPS handler on `0x002A` with mismatched row metadata.
     - In addition, `melanin_tone_block.c::mltn_set()` returned `0u` instead of `1u` on commit, preventing Sony's radio-list selector from acknowledging state transitions; fixed to return `1u`.
4. **Cinema Lab Organization:** *"frontier stuff if chosen should be featured in cinema labs as well"*
   - Previously none of the 14 Frontier opt-in leaves were linked into Cinema Lab (`Tab 0`). Added dedicated **`Tab 0 G04` (`0x051E0460`, `gid=67`, `"Cinema Lab: Frontier"`)** listing all 14 Frontier leaves (`<= 18` cap), auto-hidden with zero blank rows when Frontier opt-ins are OFF!

---

## 2. Exact Ver. `2.01` Binary Rule for Standard Multi-Choice Radio-List Leaves

Comparing our 9 proven real-silicon working Radio-List leaves (`precap_timeshift` `0x029A`, `ghost_overlay` `0x02A5`, `digital_slate` `0x00A7`, `hw_cinema_ctrl` `0x0174`, `arcade_optin` `0x0172`, `pro_audio_lab` `0x03B4`, `focus_rack` `0x025E`, `scope_osd` `0x0422`, `evf_auto_debounce` `0x002B`) against all 14 Frontier leaves establishes the **strict Wave 40 Gold Radio-List Archetype** (now enforced by build-time `assert` in every relocated Frontier builder):

| Leaf Struct Offset | Required Ver. `2.01` Value | Meaning / Failure Prevented |
|---|---|---|
| `+0x20` (`scr0`) | `0x000002E1` (`scr7001_1005`) | Standard vertical radio-list screen (rejects `0x00ED` Voice Memo stepper, `0x00D4` wheel/ND picker, `0x011F` View Mode) |
| `+0x24` (`scr1`) | `0x000004B7` (`none`) | No secondary custom widget override (rejects `0x00D4` FPS/dial overlay) |
| `+0x28..+0x29` (`stmv`) | `(1, 1)` | Native Stills + Movie visibility without side-effects |
| `+0x3E` (`en9`) | `0` in stock | Dead leaf in stock firmware -> stays 100% invisible when module is uninstalled |
| `+0x60` (`ic60`) | `0xFFFFFFFF` | Iconless clean radio row (zero stale stock icon leak) |
| `+0x70` (`cond`) | `0x01BF20E0` | Generic stock `always_true` condition stub (no custom Sony subsystem gate like `0x01B887D0` / `0x01B8AAE8`) |
| `+0xBC` (`sub_link`) | `0x00000B81` | Terminal leaf (no chained sub-screen like `0x004D` / `0x0079`) |
| Tab `0..7` refs | `0` | Never leaks into Sony's stock camera/network/playback tabs |
| Parent containers (`0x51DF1C8`) | Every parent `vis4c == 0 && vis4e == 0` | Dead-parent invariant: never leaks into live Sony containers (`cid=0x0023`, `0x004B`, `0x0078`, `0x01A5`) |
| `didx` hijack blacklist | Excluded from `FORBIDDEN_HIJACK_DIDX` | Rejects `0x0024..0x0047`, `0x004E..0x0054`, `0x0056..0x0074`, `0x0081..0x0098`, `0x01A6..0x01A7`, `0x01BD`, `0x0221`, `0x0238`, `0x040C`, `0x059D` |

### Disassembly Proof of Borrowed Orphan `block_rows` ASLR Safety

Because clean dead-parent `scr=(0x02E1, 0x04B7)` leaves typically carry 2–3 stock rows while Frontier modules require 6–8 choices, each relocated builder pairs its clean donor leaf with a disjoint slice of 100%-orphan rows from dead leaf `0x01A9` (`0x059FA610`, 0 parents, `en9=0`, `grp=416`) or `0x05F7` (`r[26..32]`, `grp=1513`), using:
1. A copy of those `0xB8`-byte row descriptors embedded at `pb_block + rows_off` with `LEAF_VA + 0x58` repointed via `pb_ptr` (`"rows"`) and `idx60` / `sid64` patched in both `block_rows` and `appFw + ROW_BASE_VA`.
2. `pb_trees` RB-tree rebinding (`0x07602F70`, `alias`, `old_grp -> LEAF_GRP`) so ENTER commits route straight to `LEAF_GRP`.

Disassembling **all 11 call sites** in Ver. `2.01` `appFw.so` (`0x01B50000..0x01B80000`) that load `*(leaf + 0x58)` alongside `*(leaf + 0x54)` (`0x01b5a3d0`, `0x01b63f38`, `0x01b6d3f0`, `0x01b6eaf8`, `0x01b6ebe8`, `0x01b6f070`, `0x01b6f7c0`, `0x01b7674c`, `0x01b767d4`, `0x01b76850`, `0x01b768d0`) proves:
- Every accessor reads **only** `{+0x00 alias1, +0x04 alias2, +0x1E stmv[2], +0x60 idx60, +0xAC nsub=0}` from `*(leaf + 0x58)`.
- All callbacks (`+0x58 cond`, `+0x98 avail`) and label IDs (`+0x08 la`, `+0x10 lb`) are resolved via the global alias table `0x051C7168[alias]` -> `appFw + ROW_BASE_VA`, where `pb_ptr` and `label_init_once` patch them in-place with full ASLR safety.
- **Zero** code paths ever dereference `+0x58` or `+0x98` through `*(leaf + 0x58)`.

---

## 3. Complete 14-Module Frontier Donor Screen Audit & Relocation Table

| # | Module | Old `didx` / VA | Old Stock Identity & Defect | New `didx` / VA | New `grp` / `sid` | Borrowed Orphan Rows & Aliases (RB-Tree) | Status |
|---|---|---|---|---|---|---|---|
| 1 | `wifi_gallery` | `0x0238` / `0x05A23040` | *Voice Memo Play Vol.* (`scr=0x00ED scr7185_0001` numeric stepper, T5G02[6]) | `0x026B` / `0x05AE4AD0` | `610` / `0x06DA` | `0x01A9 r[46..51]` (`0x059A0CC8`, `1496..1501`, `416->610`) | **RELOCATED + `#339` Fsys** |
| 2 | `apple_live_photo` | `0x0024` / `0x05AD08B0` | *Rec Frame Rate* (live `cid=0x0023`, `scr1=0x00D4`, `0x01B5DADC` FPS hijack) | `0x0280` / `0x05A8DAF8` | `631` / `0x06EA` | `0x01A9 r[52..57]` (`0x059A1118`, `1502..1507`, `416->631`) | **RELOCATED + `#339` Fsys** |
| 3 | `melanin_tone` | `0x002A` / `0x05AE2770` | *Rec Frame Rate* (live `cid=0x0023`, `0x01B5DADC` FPS hijack/crash + `set()=0`) | `0x028F` / `0x05AB4688` | `646` / `0x06EF` | `0x01A9 r[38..45]` (`0x059A0708`, `1488..1495`, `416->646`) | **RELOCATED + `set()=1` fix** |
| 4 | `face_af_burst` | `0x0054` / `0x05AEE810` | *S&Q Rec Frame Rate* (live `cid=0x004B`, `scr1=0x00D4`, `+0xBC=0x004D`) | `0x0291` / `0x05AB8850` | `648` / `0x06F1` | `0x01A9 r[0..5]` (`0x0599EBB8`, `1450..1455`, `416->648`) | **RELOCATED** |
| 5 | `bt_a2dp_mon` | `0x00FC` / `0x05A19850` | *Shoot Mode* (`scr=(0x00D4,0x00D4) scr7036_0009`, T2G03[9]) | `0x0294` / `0x05ACAB68` | `651` / `0x06F4` | `0x01A9 r[6..11]` (`0x0599F008`, `1456..1461`, `416->651`) | **RELOCATED** |
| 6 | `bt_earbud_mic` | `0x01A7` / `0x05AE6118` | *Pre-Capture Shutter Rel* (live Movie parent `cid=0x01A5 vis=(0,1)`, hijacked) | `0x02A4` / `0x05ACAF28` | `664` / `0x06FE` | `0x01A9 r[18..23]` (`0x0599F8A8`, `1468..1473`, `416->664`) | **RELOCATED** |
| 7 | `field_triggers` | `0x007F` / `0x05AA7F30` | *Time-lapse Rec Frame Rate* (live `cid=0x0078`, `+0xBC=0x0079`, custom `cond`) | `0x03FA` / `0x05A87090` | `1005` / `0x07CB` | `0x01A9 r[24..29]` (`0x0599FCF8`, `1474..1479`, `416->1005`) | **RELOCATED** |
| 8 | `vintage_lens` | `0x01BD` / `0x05A3C0F8` | *ND Filter* (`scr=(0x00D4,0x00D4) scr7036_0009`, T3G00[16]) | `0x0440` / `0x05A87150` | `1075` / `0x07FF` | `0x01A9 r[30..37]` (`0x059A0148`, `1480..1487`, `416->1075`) | **RELOCATED + `#339` Fsys** |
| 9 | `raw_video` | `0x0221` / `0x059D9FE8` | *View Mode* (`scr=0x011F s_025_008_43` custom Playback screen, T5G00[3]) | `0x0296` / `0x05A9E208` | `653` / `0x06F6` | `0x01A9 r[12..17]` (`0x0599F458`, `1462..1467`, `416->653`) | **RELOCATED + `#339` Fsys** |
| 10 | `anamorphic_ibis` | `0x040C` / `0x05ADE018` | *Drive Mode Dial* (special-cased in `appFw.so`) | `0x040D` / `0x05ADE0D8` | `1024` / `0x07D8` | `0x05F7 r[26..32]` (`0x05A0A668`, `5227..5233`, `1513->1024`) | **RELOCATED** |
| 11 | `qr_labs` | `0x026A` / `0x05AE0B18` | **PASS** — native `scr=(0x02E1,0x04B7)`, dead `cid=0x266 (0,0)` | `0x026A` (kept) | `609` / `0x06D9` | Native (updated `QRLB_PEER_WGAL_LEAF_VA` -> `0x05AE4AD0`) | **PEER PTR SYNCED** |
| 12 | `af_pro_tune` | `0x00A1` / `0x05A28368` | **PASS** — native `scr=(0x02E1,0x04B7)`, dead `cid=0x0A0 (0,0)` | `0x00A1` (kept) | — | Untouched (already clean) | **CLEAN** |
| 13 | `usb_audio_mic` | `0x0269` / `0x05AE9680` | **PASS** — native `scr=(0x02E1,0x04B7)`, dead `cid=0x266 (0,0)` | `0x0269` (kept) | — | Untouched (already clean) | **CLEAN** |
| 14 | `srt_stream` | `0x040B` / `0x05AE4950` | **PASS** — native `scr=(0x02E1,0x04B7)`, dead `cid=0x40A (0,0)` | `0x040B` (kept) | — | Untouched (already clean) | **CLEAN** |

---

## 4. Verified Ver. `2.01` `libInfraFsys.so` MBR-SDHC/SDXC `"/dev/mmcaa"` Fix (`#339`, `#341`)

Applied identically across all **4 Frontier SD modules** (`wifi_gallery`, `apple_live_photo`, `raw_video`, `vintage_lens`):

1. **14-Path Removable MMC/MS Probe Order (`"/dev/mmcaa"` First!):** Real-silicon MBR SDHC/SDXC cards mount as partition device **`"/dev/mmcaa"`** (`dev_idx 14`), NOT raw unpartitioned `"/dev/mmca"`. All 4 modules now probe:
   `"/dev/mmcaa"`, `"/dev/mmca"`, `"/dev/mmcab"`, `"/dev/mmcac"`, `"/dev/mmcad"`, `"/dev/mmcba"`, `"/dev/mmcb"`, `"/dev/mmcbb"`, `"/dev/mmcbc"`, `"/dev/mmcbd"`, `"/dev/mmcca"`, `"/dev/mmcc"`, `"/dev/mssdadp0"`, `"/dev/mssdadp1"`.
2. **Optional `Fsys_GetMountDrives`:** No longer gates `fsys_avail` if `Fsys_GetMountDrives` returns `NULL`; validates drive letter against `mount_mask` when present.
3. **Guarded Ver. `2.01` `appFw.so` PLT Fallbacks:** Every required `Fsys_*` call falls back to its verified Ver. `2.01` `appFw.so` PLT stub (`Fsys_FindFirst=0x0165d610`, `Fsys_GetDriveLetter=0x0165d660`, `Fsys_Remove=0x0165da00`, `Fsys_Write=0x0165db20`, `Fsys_Read=0x0165dcc0`, `Fsys_Mkdir=0x0165e080`, `Fsys_Open=0x0165e3f0`, `Fsys_Seek=0x0165e460`, `Fsys_FindNext=0x0165f550`, `Fsys_Rename=0x0165f880`, `Fsys_Close=0x0165fa20`), runtime-guarded by checking `*(u32 *)(H.base + plt_off + 12) == 0xD61F0220` (`br x17`).
4. **Secondary `appFw + 0x07E5D0F8` Live-Mount Slot Cross-Check (0-NAND Fail-Closed):** If all 14 direct probes return `0`, scans the 3 live mount slots (`stride 0x70`, `dev` at `+0x04`, `drv` at `+0x19`), strictly requiring `*_fsys_is_removable_dev(sdev)` (blocks `/dev/nflash*` / NAND 100%) AND confirming `Fsys_GetDriveLetter(sdev) == sdrv`.
5. **Unit Test Coverage:** Added explicit MBR `/dev/mmcaa` (1st-probe hit), optional `Fsys_GetMountDrives == NULL`, and `/dev/nflasha*` NAND-rejection tests across all 4 C unit test suites.

---

## 5. Cinema Lab Integration (`Tab 0 G04: "Cinema Lab: Frontier"`)

Updated `cinema_lab_c2_v1` (L19/L20) and `cinema_lab_label_c2_v1` (L36/L37/L38) to add a dedicated 5th My Menu group:
- **Location:** `Tab 0 G04 @ 0x051E0460` (`0x051E0460..0x051E0740` verified 100% zero in stock Ver. `2.01`, 0 `.rela.dyn` entries).
- **Group ID:** `gid = 67` (verified unused across all 8 stock tabs; G00=62, G01=63, Tab1G00=64, G02=65, G03=66, G04=67).
- **Header Label:** 6th slot in `cinema_lab_block.c` labelizer (`"Cinema Lab: Frontier"`).
- **Activation:** `TAB0_NGROUPS_VA` (`0x051DF8D8`) `1 -> 5` (flipped atomically last by L37 `cinema_lab_label_c2_v1`, restored `5 -> 1` on L38/L20 putback).
- **Capacity & Auto-Hide:** 14 Frontier leaves (`<= 18` hard cap, well below Sony `x24` 20-item array limit). Because every Frontier leaf has stock `en9 == 0`, Sony's group builder (`appFw.so 0x01B5AF14: cbz w8`) automatically hides G04 with **zero blank rows** when Frontier opt-ins are OFF, and surfaces every installed Frontier module automatically when ON!

---

## 6. Verification Gate Summary

| Gate | Result |
|---|---|
| **Ubuntu GCC `-O2 -Wall -Wextra -Werror -DHOST_TEST=1`** | **12/12 PASS** (`wifi_gallery` 158, `apple_live_photo` 222, `raw_video` 220, `vintage_lens` 68, `melanin_tone` 227, `face_af_burst` 302, `bt_a2dp_mon` 66, `bt_earbud_mic` 3694, `field_triggers` 144, `anamorphic_ibis` 60, `qr_labs` 77, `cinema_lab` 68 = **5,306 assertions, 0 failures, 0 warnings**) |
| **WSL2 QEMU AArch64 (`cortex-a53`) Unit Tests** | **11/11 AArch64 suites PASS** (incl. `wifi_gallery` live TCP loopback HTTP 158/158, `bt_earbud_mic` live cave exec, `raw_video` NEON SIMD 220/220) |
| **`aarch64-macos` Mach-O `-O2 -Wall -Wextra -Werror` Gate** | **12/12 PASS** (valid 64-bit Mach-O `.o` `cffaedfe`, `#ifndef HOST_TEST` ELF section guards & `__linux__` guards verified) |
| **`c2_level_run --selftest`** | **40/40 staged `.so` PASS (`36/36` each)**, all `<= 65,520 B`, `0` ABS64/RELATIVE relocs, `0` ADRP/LSE/FP-arith, `0` Section 1B ptrs |
| **Global Collision Audit (`tools/audit_all_collisions.py`)** | **73/73 Mode Profiles PASS**, **61/61 `expected_pb_*.h` PIC-ptr clean**, 100% real-firmware stock match, `0` collisions, `0` `.rela.dyn` overlaps |
| **Layer-1 QEMU Coexistence — Profile A (Flagship 68-step, Frontier OFF)** | **PASS:** `all_ok=True`, `menu_walker=ok`, `leaks=0/962`, `Tab 0 G04 = 0/14` visible (auto-hidden, 0 blank rows!), clean L38/L20 putback |
| **Layer-1 QEMU Coexistence — Profile B (MAX Frontier 86-step, 13/14 ON)** | **PASS:** `all_ok=True`, `menu_walker=ok`, `leaks=0/962`, `Tab 0 G04 = 13/14` visible, `frontier_cbs = 13/13` PASS, clean putback |
| **Layer-1 QEMU Coexistence — Profile C (MAX Frontier + RAW Video, 14/14 ON)** | **PASS:** `all_ok=True`, `menu_walker=ok`, `leaks=0/962`, `Tab 0 G04 = 14/14` visible, `frontier_cbs = 14/14` PASS, clean putback |

---

## 7. Wave 40 Staged `.so` SHA-256 Manifest (40 Files, All `<= 65,520 B`)

| Module | File | Size (B) | SHA-256 |
|---|---|---:|---|
| `cinema_lab` | `libJit_c2_level19_cinema_lab_c2_v1.so` | 16,440 | `0e66eaafdea12a371c1f12f4052340442cddb4571053fdfcc88594c4394e6ce1` |
| `cinema_lab` | `libJit_c2_level20_cinema_lab_c2_v1.so` | 16,456 | `5ce143b62ce99744ab5397923ac230dd3db2f580f545f355e835b9f2de92e9cc` |
| `cinema_lab` | `libJit_c2_level36_cinema_lab_label_c2_v1.so` | 11,464 | `6d27b743b7c6ce096c8a735927946597aeb83075dc114285dc9307c0dfb43a06` |
| `cinema_lab` | `libJit_c2_level37_cinema_lab_label_c2_v1.so` | 13,560 | `f1a01ff2ba946ddbeefa9c726e08893b83f8890b0e8faf7089e42961cb147a7f` |
| `cinema_lab` | `libJit_c2_level38_cinema_lab_label_c2_v1.so` | 13,120 | `fa52eb359783df9ed2b782ae82334747b17dd0bcc433ba4273063c50b28a3bcb` |
| `wifi_gallery` | `libJit_c2_level36_wifi_gallery_c2_v1.so` | 55,648 | `537c029972d560051664c64e8538a8cf803d364525d0089249df2f1370b48928` |
| `wifi_gallery` | `libJit_c2_level37_wifi_gallery_c2_v1.so` | 57,512 | `b96eb23a4eebf260e59550e48fb5404a4a72e1d68706d42299017b7edcb9b803` |
| `wifi_gallery` | `libJit_c2_level38_wifi_gallery_c2_v1.so` | 57,280 | `b9f4388e12481c04b621ed0a49bc06b3ac415ffc10736b29a03a7f84374f46a3` |
| `apple_live_photo` | `libJit_c2_level36_apple_live_photo_c2_v1.so` | 45,824 | `860b84d6a7540b155a88e21dd807b4c07733b446bf887dc872984241934ac3c1` |
| `apple_live_photo` | `libJit_c2_level37_apple_live_photo_c2_v1.so` | 47,656 | `f6e88fdf6e000b93896ba8eee5876733febee9da36e791ddf3a0d3c84a674289` |
| `apple_live_photo` | `libJit_c2_level38_apple_live_photo_c2_v1.so` | 47,456 | `4eca5498490955d9ba1041ecc28ff398df7d80bca8c89b4eeb7941963db9a567` |
| `melanin_tone` | `libJit_c2_level36_melanin_tone_c2_v1.so` | 38,080 | `c71494ecf8e54b8e6648c4794158a9cdd534e87296be4369b94edc9cd1c3e2dd` |
| `melanin_tone` | `libJit_c2_level37_melanin_tone_c2_v1.so` | 39,912 | `0f7199b2740817514af5b64272a7d54d4349987ba453afbf6aedf1871170234c` |
| `melanin_tone` | `libJit_c2_level38_melanin_tone_c2_v1.so` | 39,712 | `197de9fbaad0d92282dac2b642c3ab824197fbc0b32b9e2e824d63b01deda8f8` |
| `face_af_burst` | `libJit_c2_level36_face_af_burst_c2_v1.so` | 23,888 | `0bc722534aa092df4a0946b398a9ff7c42c18a001fa15efc19f924c0231fdde1` |
| `face_af_burst` | `libJit_c2_level37_face_af_burst_c2_v1.so` | 25,720 | `e64b6ae125f6197cb78c767084335be0540ba0a6b240b8dd196b86be33278da6` |
| `face_af_burst` | `libJit_c2_level38_face_af_burst_c2_v1.so` | 25,520 | `844a396d0859eebbb1d99120b7b0edc77ef9a05f640ea62c492d9426ddf9957e` |
| `bt_a2dp_mon` | `libJit_c2_level36_bt_a2dp_mon_c2_v1.so` | 21,968 | `e9c921992130157d955e9233be0f8f5c7134eba0002ad4d00c5b84624619602b` |
| `bt_a2dp_mon` | `libJit_c2_level37_bt_a2dp_mon_c2_v1.so` | 23,800 | `5523c61fc805fff15faf408e4bb9cc1a158f710bb8b3a9070e936493a99b942f` |
| `bt_a2dp_mon` | `libJit_c2_level38_bt_a2dp_mon_c2_v1.so` | 23,600 | `49427e943b73c316fc80cd9b4d8ae2134edcfe446047d2c47b6aeb8bce815ee3` |
| `bt_earbud_mic` | `libJit_c2_level36_bt_earbud_mic_c2_v1.so` | 34,832 | `2b4aa7f25e36faf75074bcb27bf88be4f6376b3998235bfbe9114d1cb4d3e119` |
| `bt_earbud_mic` | `libJit_c2_level37_bt_earbud_mic_c2_v1.so` | 36,664 | `e6a62b2a30c761c3927c1475b2a87a8238dacc579da8c9020d8b0d3f4f83c83b` |
| `bt_earbud_mic` | `libJit_c2_level38_bt_earbud_mic_c2_v1.so` | 36,464 | `2a9effe09186973fd46d07817d026bbd17ce8aaccfcbedee3ac014dd0a1d1af8` |
| `field_triggers` | `libJit_c2_level36_field_triggers_c2_v1.so` | 24,752 | `2d8c3777fb95f35805a4c99f32c7e754ab4d1d1f1c2fa0db705395de7ad7eb8d` |
| `field_triggers` | `libJit_c2_level37_field_triggers_c2_v1.so` | 26,584 | `4d425a0f479cdb594cfd6e5965096d47cf5ad8f73620126994ee551f5b2316a5` |
| `field_triggers` | `libJit_c2_level38_field_triggers_c2_v1.so` | 26,384 | `ff7a6ee00f4bc61f899286591077e55e3f1850f88c0be0323590650227599805` |
| `vintage_lens` | `libJit_c2_level36_vintage_lens_c2_v1.so` | 27,856 | `1b574fbfd95f37431b5aa9b7690d3eb3a91121caefe095fe306bbb41a9464455` |
| `vintage_lens` | `libJit_c2_level37_vintage_lens_c2_v1.so` | 29,688 | `e55d0b0cabbd3e4649716003b8af8b4e63cbe399a650caeff11363a060a699c2` |
| `vintage_lens` | `libJit_c2_level38_vintage_lens_c2_v1.so` | 29,488 | `3e4aff92dc4ce03f803b376499aee8ee8eef7513734ad2acbfff0399ad864ac3` |
| `raw_video` | `libJit_c2_level16_raw_video_cp_c2_v1.so` | 11,840 | `e891684669fdc08266e8110122f832fe4e353acd0ac3d3c024b7f555ae1ec579` |
| `raw_video` | `libJit_c2_level17_raw_video_cp_c2_v1.so` | 11,808 | `1e6560e83c0aa1c5c74e1f7f81499227dd2160b2f36b399ac62c80a7737b2885` |
| `raw_video` | `libJit_c2_level36_raw_video_c2_v1.so` | 32,688 | `24ea51801b4bc9662aa867de6cd84633f91470c63467c68572f0b288c86858c9` |
| `raw_video` | `libJit_c2_level37_raw_video_c2_v1.so` | 34,520 | `ebfb0ea75f4021d606ad1d4e779e156191f4fd333ae9d4afbb81f37a6341425a` |
| `raw_video` | `libJit_c2_level38_raw_video_c2_v1.so` | 34,320 | `0bb7094d28b5d925e3a23922ac191c90c055ff32f7537830a9fe6db4458e2bb2` |
| `anamorphic_ibis` | `libJit_c2_level36_anamorphic_ibis_c2_v1.so` | 25,720 | `6b83dc20f0e7b047e2e15e153c7a392b3c8cc87096c15858a8805e50fae1f53a` |
| `anamorphic_ibis` | `libJit_c2_level37_anamorphic_ibis_c2_v1.so` | 27,584 | `6ef27615cf28f65de9b6648ecd77c98ae701f86d006bad87897b7602fcb0c677` |
| `anamorphic_ibis` | `libJit_c2_level38_anamorphic_ibis_c2_v1.so` | 27,352 | `7b89431771a3d3ba3e6a886653ed3b1b6ad326f97df6e72d25dd9a4f3634b1b7` |
| `qr_labs` | `libJit_c2_level36_qr_labs_c2_v1.so` | 44,568 | `9cc50580784463f3dbda21db04d70e24b10dbafd61a74b2ab4cff6557ff12ed6` |
| `qr_labs` | `libJit_c2_level37_qr_labs_c2_v1.so` | 46,400 | `3d2c2807749c556d14976d040a447d3b9e5f3676ca972dc1ba761c2644051b26` |
| `qr_labs` | `libJit_c2_level38_qr_labs_c2_v1.so` | 46,192 | `f6442ec8ff64126443094bfbcf2e643626edce6623b2f594f1b370ef2b4c3111` |
