# Wave 35 Feature B — 5.8K (`5760×2400`) 12-Bit Unbinned PAL 50p + Full-Frame 3.5K Oversampled 1080p 50p/59.94p (`--lab-58k-50p`)

> **Status:** Built (`og58k_50p_cp_c2_v1` [Levels `16`/`17`] + `og58k_50p_file_c2_v1` [Levels `19`/`20`]), verified **`0E/0W` across Invariants A–P** on the concrete ARMv7-R `cp_oracle.py` silicon simulator for **both** modes, verified on live ARMv7-R driver execution, Host x86_64 (`4,114/4,114`), WSL2 QEMU AArch64 (`4,114/4,114`), `c2_level_run --selftest` (`36/36 × 4`), Layer-1 QEMU Coexistence (`10/10` putback clean, `cp_diff=0 B`, reapply PASS), and global `audit_all_collisions.py`. Opt-in via `--lab-58k-50p` (default OFF; mutually exclusive with other `--lab-*` CP modes).
>
> **Safety Envelope:** 100% volatile RAM-only (`0` NAND writes, `0` NVRAM writes, `0` `appFw.so` patches, `0` paid Sony commercial licenses, `0x01A533B4 == 0` forever, `100%` covered by `cp_wake_heal_lab_c2_v1` `WH_LAB_HOOKS[65]` & `WH_LAB_SCAN_REGIONS[5]`, `0` VFP / non-stack `ldrd`/`strd` in Thumb-2 CP cave, `0` `ADRP`/`ADR` / ARMv8.1 LSE / FP/SIMD / `.data`/`.bss` in AArch64 `libmpr.so` cave, all `.so <= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`).

---

## 1. Honest Ver. `2.01` IMX710 Silicon Proof (`cpapp-b.bin`)

### 1.1 Reference Firmware Binaries

| Binary (Ver. `2.01`) | SHA-256 |
|---|---|
| `nflasha8_unpacked/cpapp-b.bin` | `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428` |
| `nflasha3_unpacked/av-cam.bin` | `90343f5f2edc0393ad8809d907cfe648dfd3a82ce0ef39cf06167929d8955096` |
| `nflasha15_unpacked/lib/libmpr.so` | `4fb6d886c1ac620399d09c9c2ffc074315968cf0ada764062913c4e0783fc7f9` |

### 1.2 Why `0x0882` and Full-Height `5760×3240 @ 50p` Are Physically Impossible on IMX710

Disassembly and table extraction of Ver. `2.01` `cpapp-b.bin` IMX710 mode table (`0x00DE99D4`, 30 entries) and SPI register matrix (`0x010FDCB0`, 129 rows × 18 columns) prove two hard physical boundaries:

1. **Mode ID `0x0882` does NOT exist in `cpapp-b.bin`:** The 30 stock IMX710 mode entries include `0x0880` (idx 9, 7K 12-bit Full-Frame 24/25/30p), `0x0821` (idx 23, Dual-Core 50/60p 4K), `0x0B20` (idx 25, Single-Core 3×3 1080p FF 50/60p), `0x0B21` (idx 26, Dual-Core 1080p APS-C 50/60p), and `0x5002` (idx 2, 3.5K 2×2 binned 11-bit). Across all 18 SPI columns, IMX710 only implements fixed hardware readout widths `{7008, 4608, 3504, 2334, 1556, 1534, 1024}` — there is no arbitrary horizontal ROI register.
2. **Full-height `5760×3240` exceeds the `20.000 ms` (`50.000p PAL`) silicon readout ceiling:**
   - **12-bit unbinned (`MSEL=0x02`, col 5, 7008w, 8-lane, `H=488.136`, `V=2950`, `72 MHz` `SenSlave` clock):** Reading `3240` active rows + `156` fixed IMX710 overhead rows = `3396` lines takes:
     $$T_{\text{ro}} = \frac{3396 \times 488.136}{72{,}000} = 23.031\text{ ms} > 20.000\text{ ms} \quad (-447\text{ lines overflow!})$$
   - **11-bit (`MSEL=0x03`, 7008w, 8-lane):** `3396` rows still requires `20.476 ms > 20.000 ms` AND pushes SLVS-EC link bandwidth to `12.789 Gbps > 12.41 Gbps` physical link limit!

### 1.3 Breakthrough Dual-Mode Silicon Solution (`0E/0W` Concrete Oracle!)

Instead of violating IMX710 readout physics, `--lab-58k-50p` unites TWO **100% silicon-legal, `0E/0W` Oracle-proven** modes inside a single `2,404 B` Thumb-2 CP driver:

| Parameter | Mode 1: **5.8K (`5760×2400`) 12-Bit Unbinned PAL 50p** | Mode 2: **Full-Frame 3.5K Oversampled 1080p 50p / 59.94p** |
|---|---|---|
| **CP Mode Slot & Gate** | `0x0821` (idx `23`), strictly **`is_pal == 1`** & non-S&Q (NTSC `59.94p` 4K stays 100% stock!) | `0x0B20 -> 0x0B21` (idx `26`) redirect via `0x00B29BDE` & `0x004C027E` (APS-C 1080p stays 100% stock!) |
| **IMX710 Sensor Readout** | `MSEL=0x02` (col 5, **12-bit unbinned**, 8-lane) + 27-block V-ROI (`r0005=0x05`, `r0006/07=1151`, `r0008/09=1330`, `r000e=22`, `r0010=27`, `r0019=37`, `zaf_h=53`), **`7008×2640`** active (`1.22×` H oversampling -> `5760`, `1.10×` V -> `2400`) | `MSEL=0x08` (`0x5002` col 2 + 8-lane, **100.00% Full-Frame `3504×2336` NO-ROI**, 2×2 V-binning `0x0202`), center 16:9 **`3504×1972`** (`1.825×` oversampling -> `1920×1080`) |
| **SenSlave Timing (`72 MHz`)** | `H = 488.136`, `V = 2950`, `vmult = 1` -> **`50.000000 fps`**, `S3 = 2794`, `vtot = 2795` | `59.94p`: `V = 3374`; `50.00p`: `V = 4040`, `vtot = 2511` |
| **Readout Time `T_ro` & Margin** | **`18.942 ms <= 19.2 ms < 20.000 ms`** (**`+1.058 ms / +156L`** margin!) | **`12.411 ms`** @ `59.94p` (**`+4.272 ms / +864L`**) / **`12.426 ms`** @ `50.00p` (**`+7.574 ms / +1530L`**) |
| **ZAF_ALT Margin** | **`2823 / 2950`** (`+127L` free) | **`2581 / 3374`** (`59.94p`) & **`2581 / 4040`** (`50.00p`) |
| **SLVS-EC Link Rate** | **`12.40 Gbps <= 12.41 Gbps`** | `<= 8.1 Gbps` (8-lane 3.5K) |
| **Stage-1 Dual-Core LRC** | `7008×2640 -> 5760×2400`, exact scale **`(0x1377, 0x119A)`** | `3504×1972 -> 2160×1214` EIS LRC (stock `x_out: 20 -> 6`, `dx=-28`, `r15c=1756`), exact scale **`(0x19F5, 0x19FD)`**, `mR = +15.48 px`, `mV = +167.89 px` -> stock `1920×1080` `10-bit 4:2:2` |
| **Imola2 2-Core VENC Load** | **`691.20 MP/s <= 994.33 MP/s`** (**`+30.5%` headroom!**) | **`124.29 MP/s`** @ `59.94p` / **`103.68 MP/s`** @ `50.00p` (stock `1920×1080` XAVC S / S-I HD) |
| **Concrete Oracle Verdict** | **`0E / 0W` Invariants A–P** (`+` dynamic DMM `0x43F` 30.82 MB) | **`0E / 0W` (`0` Oracle viols, `0` Invariant errs/warns)** at BOTH `59.94p` & `50.00p`! |

---

## 2. CP Architecture (`og58k_50p_cp_c2_v1`, Levels `16`/`17`)

### 2.1 Memory Map & `cp_wake_heal_lab_c2_v1` 100% Compatibility

- **Thumb-2 RX Cave:** `0x00C2F400..0x00C2FD64` (`2,404 B / 2,432 B`, `880` instructions, `0` VFP, `0` non-stack `ldrd`/`strd`; strictly `< af_spot_custom_cp @ 0x00C2FD98` and `evffill @ 0x00C2FE30`).
- **Static RW Control & Assets (strictly inside `WH_LAB_SCAN_REGIONS[5]`):**
  - `0x00117000`: Control register (`'P85K'` = `0x35384B50` ON / `0x46460000` Force-OFF).
  - `0x00117040..0x001172D0`: Config, runtime state, SPI cols (`58K` & `35K`), 8 CC/ZAF delta unpack jobs.
  - **`0x00117380..0x001173BF`: Strictly ZERO / RESERVED for `cp_wake_heal_lab_c2_v1` receipt!**
  - `0x00117400..0x00117848`: ZPD shadow table (`0x001174C4` for `0x0821` [`3`/`7`], `0x001174DC` for `0x0B21` [`2`/`7`]), 264 B row bundles, shadow templates, DFE structs, shadow DP scratch.
  - `0x00118000..0x0011BD50`: Runtime-unpacked `BuildRec` records & CC/ZAF tables (inside Wake-Heal scratch skip range `0x00118000..0x0011CEFF`).
  - `0x0011CF00..0x00122FFF`: Compact static CC/ZAF delta streams (`WH_LAB_SCAN_REGIONS[4]`).
- **Dynamic Scaler & YC Pool Promotion (Zero `GetInfo.cpp:1184` Risk):**
  - Hooks `0x0098B072` (`tramp_mode_commit`) to promote `fp = 3 -> 4` and switch DMM Row 241 (`0x446 -> 0x43F`, key `0x5F2`, `30.82 MB`) + Stream-0 YC pool (`0x01A531CC: 0x2D9 -> 0x43F`) ONLY while Mode 1 (`5.8K 50p PAL`) is active. **`0x01A533B4` remains stock `0` forever!**
  - Publishes `0x00115780 = 0x4F470005` (`12:5` CinemaScope framing) to `evffill_c2_v1` and rewrites Stage-2 Aspect `(16,9) -> (12,5)` at `0x004D4DB6`.
- **Hooks & Coexistence:**
  - All `24` CP hooks are **100% covered** by `cp_wake_heal_lab_c2_v1`'s `WH_LAB_HOOKS[65]`.
  - **`0` collisions** across all 6 always-on CP peers (`evffill_c2_v1`, `lcdfill_c2_v2`, `focusmap_og_c2_v1`, `xpan_cp_c2_v1`, `af_spot_custom_cp_c2_v1`, `cineei_cp_c2_v1`).

---

## 3. Recording & Container Architecture (`og58k_50p_file_c2_v1`, Levels `19`/`20`)

### 3.1 `av-cam.bin` 18 Exclusive PAL 50p 4K (`f8 == 1`) Profiles

- **A3-clip (`0x38F724`):** Unused `8192×4320` (code `3`) -> `5760×2400` (code `23`).
- **A0-unit (`0x39181C`):** Row 3 (`> 8,847,360 px`) -> silicon-proven 5.7K/6K block order `{0x477, 0x486, 0x474, 0x47A}`.
- **All 18 Exclusive PAL 50p 4K (`f8 == 1`, `f4 == 0`, `f0 in {0x04, 0x18, 0x0E}`) Descriptors:** Upgraded to `5760×2400` 2-Core `M=1` I/P, native `play57proxy_c2_v2` playback, HEVC Level 6.1 (`0xB7`) / 300 Mbps tier on `{0x3C321C, 0x3C4E1C, 0x3C4F1C}`, and **0-byte collision with `bitrate_4k_pro_c2_v1`** (explicitly skipping `+0x9E` on `0x3C591C`).
- **Mode 2 (`FF 3.5K 1080p 50p/59.94p`):** Requires **0** `av-cam.bin` changes — records natively through Sony's stock `1920×1080` 10-bit 4:2:2 XAVC S HD / XAVC S-I HD profiles!

### 3.2 `libmpr.so` AArch64 Resolver Cave (`0x2E4700..0x2E4960`)

- **Compiled Footprint:** `608 B` (`151` instructions, strictly `< play57proxy_c2_v2 @ 0x2E4AC0`), `0` `ADRP`/`ADR`, `0` ARMv8.1 LSE, `0` FP/SIMD, `0 B` `.data`/`.bss`/`.rodata`.
- **7 `libmpr.so` Hooks:**
  - `0x11E3B4` (`TrackSqModePass`): `ldr w2, [x21, #0x134]`
  - `0x0D2CBC` (`SetEncOpenParam`): `b #0x2e4700` -> `p58f_apply_enc_open_param` (`fr == 5 && sq_mode == 0 && is_sub == 0 && comb in {0,2,5,7,9}` -> `5760×2400`; HD `comb in {1,3,6,8,10}` -> stock `1920×1080`; all other `fr`/proxy/S&Q -> untouched stock!)
  - `0x0D2F9C` (`SetEncOpenParam2`): `b #0x2e4728`
  - `0x21F2F8` (`MP4TrackMerge`): `b #0x2e4750` -> `p58f_resolve_track_packed` (`5760×2400` strictly at `fr == 5, sq_mode == 0`)
  - `0x11E420` (`CondHevcElst`): `b #0x2e47a8` -> `p58f_resolve_elst` (`0` strictly for M=1 HEVC `comb in {5,7}` at `fr == 5, sq_mode == 0`)
  - `0x220868` (`StsdWidth5760`): `mov w1, #0x1680` (`5760`)
  - `0x22247C` (`ProfWidth5760`): `mov w0, #0x1680` (`5760`)

---

## 4. Build Artifacts & Verification Evidence

### 4.1 Staged Artifacts (`.build_work/build_og58k_50p_v1/`)

| Artifact | Size | Budget Headroom | SHA-256 |
|---|---:|---:|---|
| `helper_c2/libJit_c2_level16_og58k_50p_cp_c2_v1.so` | `49,568 B` | `15,952 B` free (`<= 65,520 B`) | `1aef2e022ca41050d9b8a607240ce98d3bc4e520c6c300e9c99ae11f44835767` |
| `helper_c2/libJit_c2_level17_og58k_50p_cp_c2_v1.so` | `49,536 B` | `15,984 B` free (`<= 65,520 B`) | `393d1657a05b86e3b7958d02c9255a0abdd0b7232b527a4e482ecce5f8f31f17` |
| `helper_c2/libJit_c2_level19_og58k_50p_file_c2_v1.so` | `19,368 B` | `46,152 B` free (`<= 65,520 B`) | `de64c19befa35f32a8f3f58e9192aae0f09d14b164319238ba32288a027d8b67` |
| `helper_c2/libJit_c2_level20_og58k_50p_file_c2_v1.so` | `19,376 B` | `46,144 B` free (`<= 65,520 B`) | `b3af680be0114fc432af16cac8a06a8854b11857843aaf1ed7a754b190d3e4a7` |
| `helper/expected_words_og58k_50p_cp_c2_v1.h` | CP words + 16 guards | `0` collisions across 6 always-on CP peers | Verified against real Ver. `2.01` `cpapp-b.bin` |
| `helper/expected_mp_og58k_50p_file_c2_v1.h` | 18 PAL 50p profiles + 7 `libmpr.so` hooks | `0` collisions with `bitrate_4k_pro` / `play57proxy` / `avdec_og` | Verified against real Ver. `2.01` `av-cam.bin` & `libmpr.so` |

### 4.2 Automated Verification Gates (ALL PASS)

- **`[ORACLE MODE 1]`:** `5.8K 50p PAL` -> **`0E/0W` Invariants A–P**, `T_ro = 18.942 ms` (`+1.058 ms / +156L`), `ZAF_ALT = 2823/2950`, `SLVS = 12.40 Gbps`, `Imola2 = 691.20 MP/s (+30.5%)`.
- **`[ORACLE MODE 2]`:** `FF 3.5K 1080p` -> **`0E/0W` (`0` Oracle viols, `0` Invariant errs/warns)** at BOTH `59.94p NTSC` (`T_ro = 12.411 ms`, `+4.272 ms / +864L`, `ZAF_ALT = 2581/3374`) and `50.00p PAL` (`T_ro = 12.426 ms`, `+7.574 ms / +1530L`, `ZAF_ALT = 2581/4040`), `scale = (0x19f5, 0x19fd)`, `mR = +15.48 px`, `mV = +167.89 px`.
- **`[ARMv7-R SIM]`:** Live unpack + real `BuildRec (0x0039C468)` + DFE + CC head/ZAF dispatch verified for Mode 1, Mode 2, NTSC/APS-C stock isolation, Force-OFF (`0x46460000`), and `0x01A533B4 == 0`.
- **`[WAKE-HEAL LAB]`:** `100%` hook coverage in `WH_LAB_HOOKS[65]` and `100%` static word coverage in `WH_LAB_SCAN_REGIONS[5]`.
- **`[HOST C TEST]`:** `zig cc -O2 -Wall -Wextra -Werror -std=gnu11 tools/tests/test_og58k_50p_file_v1.c` -> **`4,114 passed, 0 failed`** (`58k_enc=5 hd_ok=10 58k_trk=5 elst0=2`).
- **`[QEMU AArch64 TEST]`:** `aarch64-linux-musl -mcpu=cortex_a53 -static` under `qemu-aarch64-static -cpu cortex-a53` -> **`4,114 passed, 0 failed`**.
- **`[SELFTEST]`:** `c2_level_run --selftest` -> `og58k_50p_cp_c2_v1` L16/L17 & `og58k_50p_file_c2_v1` L19/L20: **`36/36 PASS`** each (`4× 36/36`).
- **`[LAYER-1 QEMU]`:** Real Ver. `2.01` coexistence smoke with `evffill_c2_v1`, `lcdfill_c2_v2`, `xpan_cp_c2_v1`, `af_spot_custom_cp_c2_v1`, `bitrate_4k_pro_c2_v1`, `play57proxy_c2_v2`, `avdec_og_c2_v2`, and `cp_wake_heal_lab_c2_v1` -> **`PASS (all_ok=True, putback=10/10, appfw_restored=True, cp_diff=0 B, reapply=PASS)`**.

---

## 5. Owned Source Files

- `tools/src/og58k_50p_file_resolver.c`
- `tools/builders/build_og58k_50p_v1.py`
- `tools/tests/test_og58k_50p_file_v1.c`
- `docs/WAVE35_58K_50P_AND_35K_HD_SILICON.md`
