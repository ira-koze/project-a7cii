# Wave 32 Silicon Upgrade — Dual-Geometry `1080p 3:2` Open Gate (`95.54%-FF` NTSC `119.88p` / `100.00%-FF` PAL `100p`)

**Module:** `og1080_120p_cp_c2_v1` (v2 Dual-Geometry, Levels `16`/`17`, `cpapp-b.bin`)  
**Paired File Module:** `og1080_120p_file_c2_v1` (Levels `19`/`20`, `av-cam.bin` + `libmpr.so` — **`0` changes required**, identical `1920×1280` output across `fr ∈ {8, 9}`)  
**Target Hardware:** Sony ILCE-7CM2 (a7C II), Official Firmware Ver. `2.01` (`IMX710` + `CXD90057` BIONZ XR + `Imola2`)  
**Safety Policy:** 100% volatile RAM-only (`0` NAND/NVRAM writes, `0` `.rodata` writes, `0` paid commercial license touches, `0` HMAX overclock, `0` edits to `cp_wake_heal_lab_c2_v1`).

---

## 1. Executive Summary & Upgrade Delta (Wave 29 -> Wave 32)

Wave 29 shipped `og1080_120p_cp_c2_v1` v1 with a single `91.43%-FF` (`1.094×` crop, `2134×1422 -> 1920×1280`) coupled V-ROI geometry shared across both NTSC `119.88p` and PAL `100p`.

Wave 32 upgrades `og1080_120p_cp_c2_v1` to **Dual-Geometry Live Dispatch** keyed on Sony's live PAL/NTSC flag (`orig_dp[0x0c] & 1`, fallback `imx[0x667] & 1`), unlocking **ZERO-HMAX-overclock, strict `0E/0W` Oracle-verified** sensor framing on both regions:

| Parameter | Wave 29 v1 (Single-Geom `A4`) | Wave 32 v2 NTSC `119.88p` (`A1-ZAF65-STK`) | Wave 32 v2 PAL `100.00p` (`PAL-100FF`) |
| :--- | :---: | :---: | :---: |
| **Native Mode Slot** | `0x0ae0` (`idx=11`, Single-Core) | `0x0ae0` (`idx=11`, Single-Core) | `0x0ae0` (`idx=11`, Single-Core) |
| **IMX710 Readout Mode** | `MODE_SEL=0x09` (11-bit 3×3, 8L) | `MODE_SEL=0x09` (11-bit 3×3, 8L) | `MODE_SEL=0x09` (11-bit 3×3, 8L) |
| **Full-Frame Coverage** | `91.43%-FF` (`1.094×`) | **`95.54%-FF` (`1.047×`)** (`+4.11%-FF`) | **`100.00%-FF` (`1.000×`)** (`+8.57%-FF`) |
| **Sensor Active -> LRC/VENC** | `2134×1422 -> 1920×1280` | **`2230×1486 -> 1920×1280`** | **`2334×1554 -> 1920×1280`** |
| **V-ROI Mode (`r0005`)** | `0x05` (Image + Coupled ZAF) | `0x05` (Image + Decoupled Stock `0x5021` ZAF) | **`0x00` (NO-ROI — Stock `0x5020` Col 3 + 8L)** |
| **Image V-ROI (`r0006_07`, `r0008_09`)** | `275`, `717` | `179` (`%6=5, %4=3`), `749` (`2×749=1498`) | `0`, `0` (Disabled / Full 3×3 Frame) |
| **ZAF V-ROI (`r000e, r0010, r0019`)** | `(4, 45, 55)` (`zaf_h=89`) | **`(16, 33, 43)` (`zaf_h=65`, `67.0%` V-PDAF)** | **`(0, 0, 59)` (`zaf_h=97`, `100.0%` V-PDAF)** |
| **HMAX / VMAX (`72 MHz` MCLK)** | Stock `357.5 / 1680` (NTSC) | **100% Stock `357.500 / 1680`** (0% OC) | **100% Stock `356.4356 / 2020`** (0% OC) |
| **Live SLVS-EC Readout (`S3`, `vtot`)** | `1582`, `1583` | **`1622`**, **`1623`** | **`1722`**, **`1723`** |
| **Readout Time / Frame Budget** | `7.855 / 8.342 ms` | **`8.054 / 8.342 ms`** (**`+0.288 ms / +58L`**) | **`8.525 / 10.000 ms`** (**`+1.475 ms / +298L`**) |
| **`ZAF_ALT / VMAX_eff`** | `1647 / 1680` (`+33L`) | **`1663 / 1680` (`+17L`)** | **`1795 / 2020` (`+225L`)** |
| **RDC 64-px Pipeline (`w_pipe`)** | `2176` (`34×64`) | **`2304` (`36×64`, `dw=-64`)** | **`2368` (`37×64`, `dw=0`)** |
| **LRC Scale (`h_scale, v_scale`)** | `0x11c9`, `0x11c6` | **`0x1295`**, **`0x1293`** | **`0x1373`**, **`0x136d`** |
| **ZPD_OPB (`0x00117464`)** | `2` (Active) / `4` (Stock) | **`2`** (Active) / `4` (Stock) | **`2`** (Active) / `4` (Stock) |
| **Oracle + Invariants A–P** | `PASS (0E/0W)` | **`PASS (0E/0W)`** | **`PASS (0E/0W)`** |

### Why Both Geometries Clear `0E/0W` Without Any HMAX Overclock
1. **PAL `100p` (`PAL-100FF`):** At `100.000 fps` (`10.000 ms` frame budget, stock `H=356.4356`, `V=2020`), full NO-ROI `2334×1554` (`r0005=0x00`, `zaf_h=97`, `S3=1722`, `vtot=1723`) completes readout in `8.525 ms` with **`+1.475 ms` (`+298` lines)** of positive readout margin and `ZAF_ALT = 1795 / 2020` (`+225` lines margin). It uses verbatim Stock `0x5020` column 3 with only the 3-byte 8-lane SLVS-EC switch (`r0111=0x00, r0652=0x03, r07d9=0x00`).
2. **NTSC `119.88p` (`A1-ZAF65-STK`):** For single-core `MODE_SEL=0x09`, `S3 = zaf_h + h_in + 53` and `ZAF_ALT = 2 * zaf_h + h_in + 29`. Every `-1` step in `r0010` (`Δzaf_h = -2`) recovers `2` lines on `S3` and `4` lines on `ZAF_ALT`. Applying Sony's own verbatim Stock `0x5021` (`MSEL=0x09`, col 11) ZAF triple `(r000e=16, r0010=33, r0019=43, zaf_h=65, 67.0% V-PDAF)` clears `ZAF_ALT = 1663 <= 1680` (`+17L`) and `T_ro = 8.054 ms <= 8.342 ms` (`+0.288 ms / +58L`) at **`95.54%-FF` (`2230×1486`)** while keeping **100% stock `0x0ae0` `H=357.5, V=1680`**.

---

## 2. CP Memory Map & `cp_wake_heal_lab_c2_v1` 100% Coverage Architecture

Every static word lives strictly inside existing compiled `cp_wake_heal_lab_c2_v1` coverage (`WH_LAB_HOOKS[48]` + `WH_LAB_SCAN_REGIONS[5]`), requiring **ZERO edits or rebuilds** of `cp_wake_heal_lab_c2_v1`. All runtime-unpacked CamCore buffers are relocated strictly inside `0x00118000..0x0011A8E0` (within `0x00117D80..0x0011CEFF`, skipped by the Wake-Heal snapshot scanner).

| CP Address Range | Size | Purpose | `cp_wake_heal_lab` Region |
| :--- | :---: | :--- | :--- |
| `0x00C2F400 .. 0x00C2FBC4` | **`1,988 B`** (`444 B` free / `2,432 B`) | ARMv7-R Thumb-2 Dual-Geometry Driver (`776` insns + `2 B` align) | `WH_LAB_SCAN_REGIONS[0]` (`0x00C2F3E0..0x00C2FF00`) |
| `0x00C2FF00 .. 0x00C2FF3F` | `64 B` | **UNTOUCHED** (`0` writes — Wake-Heal I-cache cold stub) | Reserved |
| `0x00117000 .. 0x00117004` | `4 B` | `OG12_ADDR_REG` (`0x4F473132` `'OG12'`, Force-OFF `0x46460000`) | `WH_LAB_SCAN_REGIONS[2]` (`0x00117000..0x00117380`) |
| `0x00117040 .. 0x00117048` | `8 B` | `OG12_ADDR_CFG` (`kind=10, ngeom=2, idx=11, dual=1`) | `WH_LAB_SCAN_REGIONS[2]` |
| `0x00117140 .. 0x001171E0` | `160 B` | `struct og12_drv_state` (tags `{1=stock, 2=NTSC, 3=PAL}`, DFE, shadow_dp) | `WH_LAB_SCAN_REGIONS[2]` |
| `0x00117200 .. 0x00117284` | `132 B` | `SPI_NTSC` (`129 B` `A1-ZAF65-STK` + `3 B` pad) | `WH_LAB_SCAN_REGIONS[2]` |
| `0x00117284 .. 0x00117308` | `132 B` | `SPI_PAL` (`129 B` `PAL-100FF` + `3 B` pad) | `WH_LAB_SCAN_REGIONS[2]` |
| `0x00117380 .. 0x001173BF` | `64 B` | **UNTOUCHED** (`0` writes — Wake-Heal hardware receipt) | Skipped by Wake-Heal |
| `0x00117400 .. 0x001174F8` | `248 B` | Relocated RW `ZPD_OPB` (`31 × 8 B`, `[12]+4 = 0x00117464`) | `WH_LAB_SCAN_REGIONS[3]` (`0x00117400..0x00117D80`) |
| `0x00117500 .. 0x00117560` | `96 B` | `OG12_ADDR_JOBS` (`6 × 16 B`: 3 NTSC + 3 PAL unpack jobs) | `WH_LAB_SCAN_REGIONS[3]` |
| `0x00117580 .. 0x001176D0` | `336 B` | `BUNDLE_NTSC` (`264 B` row bundle + `72 B` shadow_tmpl) | `WH_LAB_SCAN_REGIONS[3]` |
| `0x001176D0 .. 0x00117820` | `336 B` | `BUNDLE_PAL` (`264 B` row bundle + `72 B` shadow_tmpl) | `WH_LAB_SCAN_REGIONS[3]` |
| `0x00118000 .. 0x00118170` | `368 B` | Runtime `rec_ae0` (`0x170 B`, lazily built via `0x0039c469`) | **Skipped (`0x00117D80..0x0011CEFF`)** |
| `0x00118400 .. 0x001194E0` | `4,320 B` | Runtime `CC_NTSC` (`HEAD` 3000 B @ `+0x000`, `ZAF_N/A` 1248 B @ `+0xC00`) | **Skipped (`0x00117D80..0x0011CEFF`)** |
| `0x00119800 .. 0x0011A8E0` | `4,320 B` | Runtime `CC_PAL` (`HEAD` 3000 B @ `+0x000`, `ZAF_N/A` 1248 B @ `+0xC00`) | **Skipped (`0x00117D80..0x0011CEFF`)** |
| `0x0011CF00 .. 0x0011E178` | `4,728 B` | Static word-pair delta streams (`6` deltas: `NTSC/PAL × {HEAD, ZN, ZA}`) | `WH_LAB_SCAN_REGIONS[4]` (`0x0011CF00..0x00123000`) |
| `0x01A533B4 .. 0x01A533B7` | `4 B` | **UNTOUCHED** (`0` writes — stock `0` preserved forever) | N/A |

### Dual-Geometry Live State Machine (`tag ∈ {1=Stock, 2=NTSC, 3=PAL}`)
- `og12_want_tag(st, orig_dp)` returns `1` on Force-OFF (`0x46460000`), `2` on NTSC (`is_pal == 0`), or `3` on PAL (`is_pal == 1`).
- Every active transition (`1↔2`, `1↔3`, `2↔3`) triggers `og12_is_col_changed(11, 11) == 1`, reloads the exact SPI column (`SPI_NTSC` or `SPI_PAL`), pulses `0x01210F4A = 1` for 4 VD ticks (`nocache_ticks = 4`) to flush cached CamCore descriptors, executes a clean SLVS-EC hold -> restart cycle via `og12_slvsec_hold`/`og12_slvsec_restart`, and rebuilds `rec_ae0` with the matching `exp_h` (`1486` NTSC / `1554` PAL).
- Stage-2 hooks (`SyncRCCalc @ 0x004d442c`, `Aspect @ 0x004d4db6`, `YC Pool 0x295 @ 0x004be75c`) remain strictly gated to `Fr ∈ {5, 6}`, `size_enum >= 4` (HD), non-S&Q/TL, and `og12_reg_enabled()`, outputting `1920×1280` (`3:2`) and driving `OG_MODE_REG_CP (0x00115780) = 0x4F470001` for `evffill_c2_v1`.

---

## 3. Compiled Artifacts & SHA-256 Pins

| Artifact | Size | Free Headroom (`<= 65,520 B`) | `DT_SONAME` / `DT_NEEDED` | SHA-256 |
| :--- | :---: | :---: | :--- | :--- |
| `libJit_c2_level16_og1080_120p_cp_c2_v1.so` | `34,736 B` | `30,784 B` | `libJit.so` / `libsencore.so` | `41331df9c74477812baf4fa7433c14ada2c9fc76fdc9339cb936ffccd9d2d378` |
| `libJit_c2_level17_og1080_120p_cp_c2_v1.so` | `34,704 B` | `30,816 B` | `libJit.so` / `libsencore.so` | `5a629e91c2488a3e421634738562e2d229d02c5c4f550a3edaa60eb06000acb1` |
| `libJit_c2_level19_og1080_120p_file_c2_v1.so` *(unchanged)* | `12,712 B` | `52,808 B` | `libJit.so` / `[]` | `9f3d019fadffbd05c446080aa99c86d3551606a082ddd8f1bfeea85637ad3fc6` |
| `libJit_c2_level20_og1080_120p_file_c2_v1.so` *(unchanged)* | `12,728 B` | `52,792 B` | `libJit.so` / `[]` | `2363b3b3248d9c4797bba57e8e25f176b7f3f51bb5e25bcb0efb6b7ef86139db` |

---

## 4. 5-Stage Silicon Verification Results (`ALL 5 STAGES PASS`)

Executed via `tools/tests/verify_og1080_120p_dual_geom.py`:

| Stage | Verification Scope | Exact Measured Result |
| :---: | :--- | :--- |
| **Stage 1** | Unmodified `cp_oracle.py` + All 16 Silicon Invariants **A–P** | **`8/8 PASS (0E/0W)`**: NTSC `A1-ZAF65-STK` (`2230×1486->1920×1280`, `T_ro=8.054/8.342 ms`, `+0.288 ms/+58L`, `ZAF_ALT=1663/1680`), PAL `PAL-100FF` (`2334×1554->1920×1280`, `r0005=0x00`, `T_ro=8.525/10.000 ms`, `+1.475 ms/+298L`, `ZAF_ALT=1795/2020`), Force-OFF NTSC & PAL (`100%` stock `2334×1314`), Peer Isolation (`0x0b20`, `0x0880`, `0x0821`, `0x0b21` `100%` stock). |
| **Stage 2** | Concrete ARMv7-R Simulator (`ARMv7RStrictITSim`) | **`0` errors**: live `NTSC -> PAL -> NTSC` dual-geometry MainTick dispatch (`is_col_changed`, SPI reload, `nocache` 4-tick pulse & auto-clear, SLVS-EC hold/restart, CamCore head/ZAF swap), Force-OFF from both regions, Standby wake, `SyncRCCalc` (`480` combos), `Stage-2 Aspect` (`180` combos), `YC Pool 0x295` (`50` combos), `DfeCoreCtrl` NULL + NTSC + PAL, `0` forbidden writes. |
| **Stage 3** | Capstone Thumb-2 + ELF64 + Stock Parity + Wake-Heal + File-Layer | RX cave `0x00c2f400..0x00c2fbc4` (`1,988/2,432 B`, `444 B` free, `0` gaps, `0` VFP, `0` non-stack `ldrd`/`strd`); L16/L17 ELF64 `DT_SONAME=libJit.so`, `<= 65,520 B`, `0` LSE, `0` FP/SIMD, `0` NVRAM; `2,003/2,003` RAM words + `16/16` guards `100%` exact `cpapp-b.bin` stock match; **100.0% coverage verified directly against compiled `libJit_c2_level37_cp_wake_heal_lab_c2_v1.so`** (`34` hook words -> `19/64` spans, `1,969` cave/RW words -> `10/64` caves, `8,024/36,864 B` snapshot payload, bit-exact cold-wipe restore PASS, `0` Wake-Heal rebuilds); `og1080_120p_file_c2_v1` confirmed `0` changes needed. |
| **Stage 4** | `2 × 36/36` `c2_level_run --selftest` + CP Peer Collision Audit | L16 `36/36` PASS, L17 `36/36` PASS; **`0` overlaps** across all `8,012 B` vs all `9` co-resident CP peers (`dmmwb4688_c2_v1`, `evffill_c2_v1`, `af_spot_custom_cp_c2_v1`, `xpan_cp_c2_v1`, `focusmap_og_c2_v1`, `lcdfill_c2_v2`, `cineei_cp_c2_v1`, `cp_wake_heal_c2_v1`, `cp_wake_heal_pal_c2_v1`) and forbidden regions. |
| **Stage 5** | WSL2 Layer-1 QEMU Coexistence (`5`-Module Stack) | `og1080_120p_cp_c2_v1` v2 + `og1080_120p_file_c2_v1` + `evffill_c2_v1` + `af_spot_custom_cp_c2_v1` + `cp_wake_heal_lab_c2_v1`: **`all_ok=True`**, `reapply_all_ok=True`, **`wake_heal 1/1 OK`**, **`cp_diff=0 B`**, `appfw_text_restored=True`, `live_leaf_row_leaks=0`, `menu_list_bounds=OK`. |

---

## 5. Honest Bench Gate 3 Hardware Note

- **PAL `100p` (`PAL-100FF`, `100.00%-FF`):** Uses verbatim Stock `0x5020` NO-ROI (`r0005=0x00`) sensor framing with `+1.475 ms / +298L` margin and `100%` stock PAL `H=356.436, V=2020`. Zero V-ROI risk.
- **NTSC `119.88p` (`A1-ZAF65-STK`, `95.54%-FF`):** Uses `100%` stock `0x0ae0` `H=357.5, V=1680` (zero HMAX overclock) and verbatim Stock `0x5021` `MSEL=0x09` ZAF V-ROI `(16, 33, 43)` decoupled from Image V-ROI (`r0006_07=179`, `E_img=2`). Hardware Gate 3 bench test should confirm physical IMX710 silicon honors decoupled `r000e=16 > E_img=2` on `MODE_SEL=0x09` with live AF-C tracking (fallback coupled `A3` `93.49%-FF` remains available in the Wave 32 research proof if ever needed).
