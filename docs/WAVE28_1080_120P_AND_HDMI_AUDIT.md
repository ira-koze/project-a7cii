# Wave 28: IMX710 `1080p 3:2 @ 119.88p` Silicon Limit Breaker & `16-bit HDMI RAW` Forensic Audit

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, IMX710 + BIONZ XR ARMv7-R CP + AArch64 AP + Imola2 VENC)  
**Scope:** Strictly volatile RAM-only (`0` NAND/NVRAM writes, `0` paid commercial license touches — strictly upgrades FREE stock XAVC S HD 120p/100p).  
**Status:**
1. **`1080p 3:2 @ 119.88p NTSC & 100p PAL` (`--lab-og1080-120p`):** **BREAKTHROUGH — "No-Go" OVERTURNED.** Two distinct IMX710 readout paths (`A4` 3x3 V-ROI `91.4%` FF and `B1-SC` 2x2 V-ROI `62.5%` FF) achieved **strict `0E/0W` PASS** across all 16 Concrete Oracle Invariants A–P and `0` raw `cp_oracle.py` violations at **100% stock `0x0ae0` HMAX/VMAX (`H=357.5, V=1680`)**. Primary winner **`A4`** has been built and 5-stage verified as `og1080_120p_cp_c2_v1` (L16/L17) + `og1080_120p_file_c2_v1` (L19/L20).
2. **`16-bit HDMI RAW (0x44a/0x44b/0x44c)`:** **CONFIRMED HARD 5-LAYER ARCHITECTURAL NO-GO** (instruction-, table-, ioctl-, and DMM-proven across `appFw.so`, `cpapp-b.bin`, `DmmCfg.bin`, and `av-cam.bin`).
3. **HDMI Clean-Feed (`0x0450`), Timecode Output (`0x044d`), & REC Control (`0x044e`):** **ALREADY 100% STOCK-ENABLED ON VER. `2.01`** (no hidden firmware gate to unlock; CTA-861 wire aspect cleanly pillarboxes 3:2 / letterboxes 2.40:1 inside 16:9 10-bit 4:2:2 clean HDMI output).

---

## 1. Objective 1 — Challenging `1080p 3:2 @ 119.88p NTSC` with Concrete ARMv7-R Silicon Oracle

### 1.1 Why Full `3x3` NO-ROI Previously Failed (`-173 us` / `-35L`)
Full `3x3` 11-bit (`MODE_SEL=0x09`, `r0005=0x00`, `2334x1554`) produces `S3 = 1722` readout lines (`vtot = 1723`, `ZAF_ALT = 1795`):
- At stock `0x0ae0` timing (`H = 357.5`, `V = 1680`, `8.342 ms` frame budget): `T_ro = 8.550 ms` (**`-0.209 ms / -42L` overflow**, `ZAF_ALT = 1795 > 1680`).
- Even at the 11-bit HMAX floor (`H = 356.017`, `V = 1687`): `T_ro = 8.515 ms` (**`-0.173 ms / -35L` overflow**, `ZAF_ALT = 1795 > 1687`).

### 1.2 Stock Ver. `2.01` Hardware Precedents Exploited
Direct disassembly and table inspection of unmodified Ver. `2.01` `cpapp-b.bin` established two stock hardware mechanisms:
1. **`MODE_SEL=0x09` Native V-ROI (`r0005=0x05`):** Stock `0x5021` (`idx=20`, `col=11`) differs from full `0x5020` (`col=3`) **only** on the 8 V-ROI SPI rows (`r0005..r0019`), proving IMX710 `3x3` 11-bit readout supports block V-ROI natively. Across all 4 stock `3x3` modes (`0x5020`, `0x0ae0`, `0x5021`, `0x0ae1`), vertical framing obeys the exact law:
   - `crop_y + v_m + act_h/2 == 781`, `za4 = 3*crop_y + 1`, `r0006_07 = za4 + 76`.
   - When `crop_y % 4 == 2`, `r0006_07 % 6 == 5` (3x3 Bayer parity), `r0006_07 % 4 == 3` (Invariant A), and `r0006_07 - 48*r000e == 83` (exact match to stock `0x5004`/`0x0ae1`/`scope120p`).
2. **Single-Core `IIF_CAM_A +0x33c` Pre-Pipeline Center H-Crop:** Stock `0x0ae1` (`0x00D59F40`) vs stock `0x0ae0` (`0x00D59388`) uses an exact multiple-of-64 width shift (`dw = -768`) via `IIF_CAM_A +0x33c` so `w_pipe` stays 64-px aligned (RDC `EncType=6` requirement).
   - **Negative proof (LRC-only H-crop impossible):** Attempting to crop `3504 -> 2190` in LRC (`+0x788`) requires `x_in_start = 669` -> `l788_q12 = 0x29d120 >> 0xFFFF` (exceeds hardware 16-bit phase register). Pre-pipeline `IIF_CAM_A +0x33c` H-crop is therefore mathematically mandatory.

### 1.3 Complete 10-Case Concrete Silicon Oracle Matrix (`verify_1080_120p_oracle.py`)

Evaluated by `tools/builders/verify_1080_120p_oracle.py` against unmodified Ver. `2.01` `cpapp-b.bin` via `cp_oracle.py` + all 16 Invariants A–P:

| ID | Candidate Description | MSEL / `r0005` | Active -> LRC | `H_avg` / `V_eff` | `S3` / `T_ro` (ms) | Budget Margin | `ZAF_ALT` / `V_eff` | `w_pipe` | Oracle Verdict |
|---|---|---:|---|---:|---:|---:|---:|---:|---|
| `S0` | Stock `0x0ae0` 16:9 FHD 119.88p baseline | `0x13` / `0x04` | `2334x1314 -> 1920x1080` | `357.500` / `1680` | `1466` / `7.279` | `+1.063 ms (+214L)` | `1523 / 1680` | `2368` | **PASS (0E/0W)** |
| `F1` | Prior No-Go Full `3x3` NO-ROI @ Stock H | `0x09` / `0x00` | `2334x1554 -> 1920x1280` | `357.500` / `1680` | `1722` / `8.550` | `-0.209 ms (-42L)` | `1795 / 1680` | `2368` | FAIL (2E/1W) |
| `F2` | Prior No-Go Full `3x3` NO-ROI @ Floor H | `0x09` / `0x00` | `2334x1554 -> 1920x1280` | `356.017` / `1687` | `1722` / `8.515` | `-0.173 ms (-35L)` | `1795 / 1687` | `2368` | FAIL (2E/1W) |
| `A1` | Cand A `3x3` V-ROI `E=2` (`95.5%` FF) @ Floor H | `0x09` / `0x05` | `2230x1486 -> 1920x1280` | `356.017` / `1687` | `1650` / `8.159` | `+0.183 ms (+37L)` | `1719 / 1687` | `2304` | WARN (0E/1W) |
| `A2` | Cand A `3x3` V-ROI `E=3` (`93.5%` FF) @ Stock H | `0x09` / `0x05` | `2182x1454 -> 1920x1280` | `357.500` / `1680` | `1616` / `8.024` | `+0.318 ms (+64L)` | `1683 / 1680` | `2240` | WARN (0E/1W) |
| `A3` | Cand A `3x3` V-ROI `E=3` (`93.5%` FF) @ Floor H | `0x09` / `0x05` | `2182x1454 -> 1920x1280` | `356.017` / `1687` | `1616` / `7.991` | `+0.351 ms (+71L)` | `1683 / 1687` | `2240` | PASS (0E/0W) |
| **`A4`** | **WINNER: Cand A `3x3` V-ROI `E=4` (`91.4%` FF = `1.094x`) @ 100% STOCK `0x0ae0` H/V (NTSC)** | **`0x09` / `0x05`** | **`2134x1422 -> 1920x1280`** | **`357.500` / `1680`** | **`1582` / `7.855`** | **`+0.487 ms (+98L)`** | **`1647 / 1680`** | **`2176`** | **PASS (0E/0W)** |
| **`A4P`** | **WINNER PAL: Cand A `3x3` V-ROI `E=4` (`91.4%` FF) @ 100% STOCK `0x0ae0` PAL 100p** | **`0x09` / `0x05`** | **`2134x1422 -> 1920x1280`** | **`356.436` / `2020`** | **`1582` / `7.832`** | **`+2.168 ms (+438L)`** | **`1647 / 2020`** | **`2176`** | **PASS (0E/0W)** |
| `B1-SC` | Secondary: Cand B `2x2` V-ROI 1460 SC `0x0ae0` (`62.5%` FF = `1.60x`, exact `scope120p` SPI) NTSC | `0x08` / `0x05` | `2190x1460 -> 1920x1280` | `357.500` / `1680` | `1602` / `7.954` | `+0.387 ms (+78L)` | `1637 / 1680` | `2240` | **PASS (0E/0W)** |
| `B1-P` | Secondary PAL: Cand B `2x2` V-ROI 1460 SC `0x0ae0` (`62.5%` FF) PAL 100p | `0x08` / `0x05` | `2190x1460 -> 1920x1280` | `356.436` / `2020` | `1602` / `7.931` | `+2.069 ms (+418L)` | `1637 / 2020` | `2240` | **PASS (0E/0W)** |

**Why Candidate `A4` was selected as the Primary Build Winner over `B1-SC`:**
- **`91.4%` Full-Frame field of view (`1.094x` crop)** vs `62.5%` FF (`1.60x` APS-C crop) on `B1-SC`.
- **Larger readout margin (`+0.487 ms / +98L` vs `+0.387 ms / +78L`)** at **100% stock `0x0ae0` `H=357.5, V=1680` (ZERO HMAX overclock)** and `+33L` `ZAF_ALT` margin (`1647 < 1680`).
- Preserves stock `0x0ae0` `v_ob=10`, `h_ob_l=4`, `3x3 tbl_b`, and `ro[5]=6`, operating natively in Single-Core (`side==3`, ZERO Dual-Core split-EE, ZERO `0x0b21` redirect, ZERO ZIT edits).
- **Honest Physical Bench Caveat:** Like `scope120p` and `scope30p_12b`, `A4` uses IMX710 `r0005=0x05` V-ROI (`r0006/07=275`, `r0008/09=717`, `r000e=4`, `r0010=45`, `r0019=55`, matching stock `0x5021` precedent). Software Oracle + ARMv7-R + Layer-1 QEMU verification is 100% `0E/0W` PASS; final Gate 3 live camera bench confirmation on physical IMX710 silicon remains required before promoting out of opt-in lab status.

### 1.4 Imola2 VENC (`av-cam.bin`) Headroom & Exclusivity
- `1920x1280 @ 119.88p = 294.62 MP/s` vs verified stock 1-core Imola2 ceiling **`497.17 MP/s`** (`idx=3`, `3840x2160@59.94p`, `c38=0`, `c3c=1`, `esram=0x1680`, AVC L5.2 `0x34`) -> **`+40.7%` 1-core headroom**.
- All **4 FREE stock XAVC S HD 120p/100p descriptors** (`f0=0x04`, `f4=0`, `f8 in {6, 8}`, `idx=10..13`, keys `0x32..0x35`, `poff=0x3aa51c..0x3aa81c`) are **100% exclusive** and 1-core (`esram=0xb40` untouched). Only height (`1080 -> 1280`), AVC level (`0x33` L5.1 -> `0x34` L5.2 on `f8==6` since `9,600 MB * 119.88 = 1,150,848 MB/s > L5.1 983,040`), and `convert_ext_isp_clip_size` slot `0x38f734 -> {1920, 1280, 26}` are modified.

---

## 2. Built Module Architecture & 5-Stage Verification (`og1080_120p_c2_v1`)

### 2.1 Memory & Hook Summary
- **`og1080_120p_cp_c2_v1` (L16/L17, `cpapp-b.bin`, `1,307` RAM words):**
  - Thumb-2 RX cave: `0x00c2f400..0x00c2facc` (**`1,740 B / 2,432 B`**, `692 B` free; strictly `< af_spot_custom_cp @ 0x00c2fd98` and `< evffill @ 0x00c2fe30`).
  - RW Boot RAM: `0x00117000..0x00121230` (Control register `0x00117000`, ON=`0x4F473132` `'OG12'`, OFF=`0x46460000`, `cfg.kind=10`; ZPD_OPB relocated to RW `0x00117400`, `0` `.rodata` writes).
  - 13 core IMX710/CamCore/DfeCoreCtrl hooks (targeting `0x0ae0` `idx=11` ONLY) + 3 Stage-2 Video Pipeline hooks: `SyncRCCalc @ 0x004d442c` (`1920x1280` for `Fr in {5,6}`, `sz>=4`, non-S&Q/TL), `Stage-2 Aspect @ 0x004d4db6` (`(16,9)->(3,2)` & Active-IS `H -> (H*32+13)/27`), and `YC DMM Pool @ 0x004be75c` (upgrades `0x4fa` -> native HD `0x295` `12x8 MiB` pool for 120p/100p safety).
- **`og1080_120p_file_c2_v1` (L19/L20, `av-cam.bin` + `libmpr.so`):**
  - `libmpr.so` PIC AArch64 cave: `0x2e4700..0x2e48d0` (**`464 B`**, `115` insns, `0` ADRP/ADR, `0` LSE, `0` FP/SIMD, stock `elst` preserved), 4 hooks (`0x11e3b4`, `0x0d2cbc`, `0x0d2f9c`, `0x21f2f8`), rewriting ONLY HD main stream at `fr in {10 (100p PAL), 11 (119.88p NTSC)}`, `sq_mode==0`, `is_sub==0` -> `1920x1280`.
  - `av-cam.bin`: `23` total entries (`4` guards + `19` writes across `0x38f734` and the 4 exclusive FREE XAVC S HD 120p/100p descriptors).

### 2.2 Complete 5-Stage Verification Results

| Stage | Suite | Result | Verified Metrics |
|---|---|---|---|
| **Stage 1** | `CPConstraintOracle` + Invariants A–P | **PASS (8/8, 0E/0W)** | Active NTSC 119.88p (`7.855/8.342 ms`, `+0.487 ms`, `ZAF_A=1647/1680`), Active PAL 100p (`7.832/10.000 ms`, `+2.168 ms`, `ZAF_A=1647/2020`), Force-OFF NTSC/PAL (`100%` stock `2334x1314`), Isolation `0x0b20`/`0x0880`/`0x0821`/`0x0b21` (`100%` stock) |
| **Stage 2** | Concrete ARMv7-R (`ARMv7RStrictITSim`) | **PASS (0 errors)** | MainTick SLVS-EC hold/restart, live ON<->OFF toggle, standby wake, 4-tick nocache auto-clear, `is_col_changed`, `SyncRCCalc` (`480` cases), `Stage-2 Aspect` (`180` cases), `YC Pool 0x295` (`50` cases), `DfeCoreCtrl` NULL safety |
| **Stage 3** | Host + WSL2 QEMU AArch64 `libmpr.so` & `av-cam.bin` Audit | **PASS (0 errors)** | Host `29,568` track + `1,792` enc checks (`31,360` total) PASS; QEMU AArch64 `31,360` checks PASS; `av_sites=23`, `lm_sites=40`, `100%` stock parity, `0` `.rela.dyn` overlaps |
| **Stage 4** | Collisions + ELF/Capstone + Selftest | **PASS (0 overlaps, 4x 36/36)** | `0` overlaps vs `11` co-resident CP peers & `10` co-resident MP peers; all 4 `.so` `<= 26,384 B`, `DT_SONAME=libJit.so`, `0` LSE, `0` FP/SIMD regs, `0` NVRAM, `0` paid commercial license strings, `4x 36/36` `c2_level_run --selftest` PASS |
| **Stage 5** | WSL2 Layer-1 QEMU Apply -> Re-Apply -> Put-Back | **PASS (`cp_diff=0`)** | `all_ok=True`, `cp_diff_bytes=0` |

---

## 3. Objective 2 — Deep Disassembly Forensic Audit: `16-bit HDMI RAW (0x44a/0x44b)` & HDMI Clean-Feed

### 3.1 Five-Layer Forensic Proof That `16-bit HDMI RAW` Is Absent on ILCE-7CM2 (Ver. `2.01`)

| Layer | Binary & Exact Address(es) | Instruction / Table Proof |
|---|---|---|
| **1. AP Menu UI** | `appFw.so` master table `0x051c5718` (`w14=0x0439`) | Leaves `0x044a` ("RAW Output", `leaf=0x05ae4a10`, Setting `0x807`), `0x044b` ("RAW Output Setting", `leaf=0x05af3ea8`, Setting `0x808`), and `0x044c` ("Color Gamut for RAW Output", `leaf=0x05af47a8`, Setting `0x809`) are compiled disabled (`+0x2c..+0x3c` shooting-mode masks cleared); `0x044b` and `0x044c` have **`fn88 = 0x00000000` (NULL commit)**. |
| **2. AP Model Capability Gate** | `appFw.so` `0x01881340`, `0x018813a8`, `0x02d464e4` (`model_data_utility.cpp`) | `0x02d464e4` evaluates a hardcoded model bitmask (`deny=0x37fe0fff` vs `allow=0x0801f000`). Full-`.text` BL caller scan confirms **`0` direct BL callers** to both `0x01881340` and `0x018813a8` (compiled/stripped out on ILCE-7CM2). |
| **3. AP -> CP IPC Hardcode** | `appFw.so` `Infra_HDMI`: `0x034f3f64` (`hdmi_init_resolution`), `0x034f4098` (`hdmi_set_resolution`), `0x034f443c` (`hdmi_set_resolution_qfhd`) | `MSG_PARAM_SET_RESOLUTION` (`0x2500/0x0101` -> CP service `0x909a015a`) transmits 6 format bytes `[hd, sd, qfhd, uhd, raw, other]` (mirrored at `0x05ef3d8a..0x05ef3d90`, `raw = 0x05ef3d8c`). **ALL 3 writers unconditionally execute `mov w2/w0, #6` (`HDMI::FORMAT::NOT_SET`)** into the `raw` byte (`strb w2, [x3, #0xd8c]` / `strb w0, [x29, #0x6c]`). `appFw.so` never sends a valid RAW format to CP. |
| **4. CP `/dev/hdmi` TX Driver & Mode LUT** | `cpapp-b.bin`: `fops @ 0x00cfed28` -> `ioctl @ 0x00593f98` (`0x909b07f4` handler `0x0059466c`) -> `SET_RESO (0xc0044805) @ 0x00590c58` -> mode lookup `0x00c0b7f0` -> `.rodata` LUT `0x00ea4bb4` | `0x0022d4ec` clamps `aspect` to `{0, 1}` (4:3 / 16:9), `pixel_encoding` to `{0, 1, 2}`, `bit_width` to `{0 (8b), 1 (10b), 2 (12b)}`. `0x00590c6a..0x00590c8a` rejects (`-EINVAL`) any `reso > 8`, `aspect > 1`, `signal > 7`, `mode > 2`, `ctrlselect >= 3`. The 648-slot HDMI TX LUT (`0x00ea4bb4`: `8 signals x 9 resos x 3 enc x 3 bw`) contains **only** standard CTA/DCI modes (`max ID = 0x60`): `pe=0` (`bw=0`: 28, `bw=1`: 28, `bw=2`: 12 up to DCI4K/QFHD 60p 12b 4:2:2), `pe=1` (`0/216` slots), `pe=2` (`bw=0`: 11 YCC420 8b, `bw=1/2`: `0`). The `hdmitx` format string table (`0x00ff2f10..0x00ff3700`) has **`0` RAW16/Bayer entries**, and all 23 `/dev/hdmi` ioctls (`0xc0044801..0xc0044817`) have **`0` RAW16 Bayer packetizer ioctls**. |
| **5. CP `CamCore` / `DmmCfg.bin` / `IMX710`** | `cpapp-b.bin`: `0x00491ee8 -> 0x00492032`, `0x004920ae -> 0x004920ca`, `0x00492af0`, `0x004e2fec`, `0x00de99d4`; `DmmCfg.bin` (`43,508 B`) | Although shared BIONZ XR RTOS scaffolding (`VDF::VdfDisplayCmdSetRawOut @ 0x006c91ec`, `VDF::DevHdmiCmdUpdateRawPin @ 0x006d7b00`, EDID `support_raw @ 0x00c04fd2..0x00c04fe2`, `ConvertRawOutbit @ 0x004fec80`) is inherited from higher-tier bodies (FX3/a7S III/a1), ILCE-7CM2 has **`0` Movie RAW Output modes** in the 30-entry IMX710 mode table (`0x00de99d4`: only 10 standard YC `cls=0` video modes), **`0` RAW-out / HDMI-RAW pool descriptors** in `DmmCfg.bin`, explicit NULL aborts (`"FW: p_raw_out_dmm_info NULL err"` @ `0x00492032`, `"FW: p_read_param->p_raw_out_dmm_info_dfe == NULL"` @ `0x004920ca`, `"FW: p_camlv_raw_out_dmm_info NULL err"` @ `0x00492af0`), and `"FW: DualRec RawOut with L0 Memout is not implemented."` (`0x004e2fec`). `av-cam.bin` contains only YCbCr/Audio HDMI monitor entries (`0` RAW16 entries). |

**Conclusion on `16-bit HDMI RAW`:** Simply unhiding menus `0x044a`/`0x044b` cannot enable 16-bit HDMI RAW on ILCE-7CM2; the AP IPC layer, CP `/dev/hdmi` mode LUT, `DmmCfg.bin` DMA pool allocation, and IMX710 Movie RAW sensor modes are all absent in Ver. `2.01`. No fraudulent "HDMI RAW unlock" patch is produced.

### 3.2 Audit of HDMI Clean-Feed, Timecode, REC Control & Open Gate / CinemaScope HDMI Output
Direct disassembly of `appFw.so` submenu `0x0439` and CP VDF confirms **all three cinema HDMI monitor/recorder features are ALREADY 100% stock-enabled on Ver. `2.01`**:
- **HDMI Clean-Feed (`HDMI Info. Display = Off`):** Leaf `0x0450` (`leaf=0x05aea780`, Setting `0x80d`, `mode_masks=0x10001`, `22` callers) -> `extern_BKID_APP_EXTERN_HDMI_OUTPUT_SUPER @ 0x02da0628` (`0x0286d16c`, `86` callers) + `set_output_pin_osd_param @ 0x034effe0` cleanly suppresses OSD overlay `0x1b56`.
- **HDMI Timecode Output:** Leaf `0x044d` (`leaf=0x05aece70`, Setting `0x80a`, `mode_masks=0x10001`, `11` callers) -> `hdmi_set_tc_output @ 0x034ec870` -> CP `VDF::DevHdmiCmdSetTimeCode::exec @ 0x006dadd8`.
- **HDMI REC Control:** Leaf `0x044e` (`leaf=0x05ae6658`, Setting `0x80b`, `mode_masks=0x10001`, `13` callers).
- **Open Gate 3:2 & CinemaScope 2.40:1 HDMI Output Behavior:** CTA-861 HDMI 2.0 wire transport (`0x0022d4fc`, `0x00590c74`) strictly outputs standard `16:9` (`aspect=1`) or `4:3` (`aspect=0`) rasters (up to `4K 60p 10-bit 4:2:2`). `convert_vdf_aspect @ 0x034e3d3c` (jump table `0x04c66b50`) maps `{0->2 (3:2), 1->0 (16:9), 2->1 (4:3), 3->4 (1:1)}`, so VDF cleanly pillarboxes 3:2 Open Gate and letterboxes 2.40:1 CinemaScope inside standard 16:9 10-bit 4:2:2 clean HDMI output with Timecode and REC Control intact. **Zero hidden Ver. `2.01` HDMI gates remain to patch.**

---

## 4. Verified Module Pin SHA-256 Summary (`tools/builders/build_og1080_120p_v1.py`)

| Module | Level | Size (B) | SHA-256 |
|---|---:|---:|---|
| `og1080_120p_cp_c2_v1` | L16 | `26,384` | `9ef39749db9b3186ce8bdadecfa6fb06de344b2de34d25f76201a9e23a562b12` |
| `og1080_120p_cp_c2_v1` | L17 | `26,352` | `9d6ccecc77fec259053fbd34bb44b79b9ca68df232ee0f80531c826984ae6520` |
| `og1080_120p_file_c2_v1` | L19 | `12,712` | `6ba0472c6091adc0f4dfa9dd7d2c1e386153a05968d6fcb40791fb6aa82dd77c` |
| `og1080_120p_file_c2_v1` | L20 | `12,728` | `fd4cb693c16b92e763808e9d00c2fc4ffddb14dc22a6819ae192c8b0edc726d9` |
