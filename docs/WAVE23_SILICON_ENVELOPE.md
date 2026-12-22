# Wave 23 — IMX710 Positive-Margin Open Gate & CinemaScope Silicon Envelope

**Target Hardware:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, `CXD90057` BIONZ XR + `IMX710` `7008×4672` CMOS, `MCLK = 72.0 MHz`)  
**Verification Suite:** [`verify_wave23_envelope.py`](verify_wave23_envelope.py) → [`wave23_envelope_results.json`](wave23_envelope_results.json) (backed by unmodified [`cp_oracle.py`](../wave19_cp_oracle/cp_oracle.py), concrete ARMv7-R/Thumb-2/VFPv3-D16 execution of `cpapp-b.bin`, `BuildRec (0x0039c468)`, `CetusSlvsecDriver (0x0039CD50)`, `ExlWrapper`, and Silicon Invariants **A through P**)  
**Status:** **28/28 concrete Oracle evaluations verified (`EXIT = 0`)** — 8 calibration baselines PASS, all positive-margin models PASS with `0` critical/invariant errors, and all legacy/physics-violating configurations FAIL on their exact predicted boundaries.

---

## Executive Summary & Strict Policy Boundary

- **100% Volatile RAM-Only & Offline:** All modeling and simulation execute strictly offline against unpacked Ver. `2.01` binaries (`cpapp-b.bin`, `av-cam.bin`, `DmmCfg.bin`). **Zero NAND/NVRAM writes, zero USB hardware calls, zero edits outside `wave23_silicon_envelope/`.**
- **Strictly Non-Licensed Scope:** Commercial Sony license-gated modes (4K 120p, DCI 4K 24p, `LICENSE_TYPE_*` workarounds) are **strictly excluded**.
- **Top Engineering Verdicts (Wave 23):**
  1. **`1080p 3:2 Open Gate` (`1920×1280`) at `50p / 59.94p / 100p PAL` — STRONG GO (Immediate Priority #1):** Single-Core 11-bit `3×3` `MODE_SEL=0x09` (`0x5020` col 3 switched to 8-lane on native `0x0b20`/`0x0ae0`, `r0005 = 0x00` NO-ROI) clears `50p` (`+11.48 ms`), `59.94p` (`+8.17 ms`), and `100p PAL` (`+1.48 ms`, `ZAF_ALT = 1795 < 2020`) with **0 errors, 0 warnings, 0 unknown V-ROI risk**, full Active IBIS support (`2160×1440` LRC), 1-core `esram = 0xb40` AVC L5.1 / HEVC L5.0 fit, and drop-in compatibility with already-deployed `avdec_og_c2_v2`, `play2560_c2_v2`, and `avcam_aspect_compat_c2_v1`. `119.88p NTSC` is concretely proven a **HARD SILICON NO-GO** even at absolute floor `H = 356` (`8.515 ms > 8.342 ms`, `-35 lines`).
  2. **Gate 3 Mode B — PAL 50p 12-bit Unbinned `2.40:1` CinemaScope (`7008×2784` / `7008×2688 -> 3840×1600`) — CONDITIONAL GO (Prefer 28-Block):** Our forensic audit caught **5 real silicon defects** in legacy Wave 15.1 `pal50_ff241_lab_c2_v1.json` (including disabled image V-ROI `r0005=0x04` and `tbl_b[8]=2` causing `25.000 fps` instead of `50.000 fps`). Reconciling `T_ro` shows that while `2 × ro[8] = 19.46 ms`, true full SLVS-EC transmitted height (`S3 = 2942`) takes **`19.946 ms`** (`+0.054 ms / +8 lines` razor margin; `ZAF_ALT = 2975 > 2950` overflows by `+25 lines`). Stepping down 1 ZAF block to **28-block (`7008×2688`, `92.1%`-FF)** cuts `T_ro(S3)` to **`19.281 ms`** (`+0.719 ms / +106 lines`, `ZAF_ALT = 2875 < 2950`, **0 errors & 0 warnings**). Both require Bench Gate 3 hardware confirmation that IMX710 accepts `r0005=0x05` image V-ROI on `MODE_SEL=0x02`/`0x10`.
  3. **`4K 3:2 Open Gate @ 29.97p NTSC` (`0x0880`, Addendum `#416`) — CONDITIONAL GO (R&D Only; Keep Stock 16:9 Default):** Concrete `BuildRec` + Oracle simulation proves tightening `0xdea154[9]` to `H = 490 + 2/7, V = 2450×2 = 4900` delivers exact `29.970030 fps (0.000 ppm)` with `+24 lines (+0.163 ms)` above `S3 = 4876` (`33.203 ms < 33.367 ms`) and stays `+0.47%` safer than `0xa100`'s `H = 488` rating (`SLVS-EC = 986.1 MP/s / 12.35 Gbps`). However, it hits **3 real operational limits**: **`ZAF_ALT = 4955 > VMAX = 4900` (`+55 lines` overflow)**, **`99.5%` active readout duty cycle** (`+42.1%` sensor throughput vs stock 16:9 30p on passive chassis), and **AVC L5.2 (`0x34`) / HEVC L5.1 (`0x99`) level bumps** (`1,150,849 MB/s > L5.1 983,040 MB/s`).

---

## 1. Deliverable 1 — Gate 3 Mode B: PAL 50p 12-Bit Unbinned `2.40:1` CinemaScope

### 1.1 Forensic Oracle Audit of Legacy Wave 15.1 `pal50_ff241_lab_c2_v1.json`

Running [`wave15_staging/w151_ff60p_fix/pal50_ff241_lab_c2_v1.json`](../wave15_staging/w151_ff60p_fix/pal50_ff241_lab_c2_v1.json) through `cp_oracle.py` + Invariants A–P caught **5 independent silicon defects** (7 error flags) that would have caused `SLVS-EC` stall, `25 fps` halving, or ZAF hang on hardware:

| # | Invariant | Legacy W15.1 Defect (Observed in Oracle) | Root Cause | Clean-Room Wave 23 Fix |
| --- | --- | --- | --- | --- |
| **1** | **Inv. A** *(CRITICAL)* | `IMX710_IMAGE_VROI_DISABLED`: `MSEL=0x10`, `actA=2800 != 3958`, `r0005=0x04`, `r0006..0009=0x00` | Copied stock col 6 (`0x0880`) and updated only ZAF V-ROI (`r000e/10/19`); image rows stayed at `3958` (exact Gate 2D RC #1) | Set `r0005 = 0x05`, `r0006_07 = 1055 (0x041F)` (`%4==3`), `r0008_09 = 1402 (0x057A)` obeying stock 6/6 law `2*r0008_09 == actA + vob2(2) + post(2)` (`2800+4=2804`) |
| **2** | **Timing** *(CRITICAL)* | `FPS_MISMATCH`: `actual = 25.000 fps` (`V_half = 2950`, `VMAX_eff = 5900 = 40.000 ms`) != `50.00 fps` | Copied `tbl_b[9]` (`0x0880`) leaving `tbl_b[8] = 2` (`vmult = 2`) while writing `pal_hv V = 2950` | Set **`tbl_b[8] = 1`** (`vmult = 1`): `BuildRec (0x0039c468)` concretely outputs `rec+0x130 hi = V_half = 1475`, `VMAX_eff = 2950 = 20.000000 ms = 50.000000 fps (0.000 ppm)` |
| **3** | **Inv. G** *(CRITICAL)* | `DUAL_CORE_MISSING_FROM_ZIT_TABLE: 0x0820` | Synthetic mode ID `0x0820` is absent from `cpapp-b.bin`'s 19-entry boot Dual-Core ZIT table (`0x00d99554`) | Alias native Dual-Core ZIT member **`0x0821` (`idx=23`)** (proven in Gate 2G); `CetusSlvsecDriver` outputs `slv_cfg = (0, 3, 0, 3, 0x20)` matching stock `0x0880`/`0xa100` |
| **4** | **Inv. C** *(CRITICAL)* | `ZAF_NORM_VTOT = 4125 != 2943` (`+1,182L`); `ZAF_ALT_VTOT = 4181 != 2975` (`+1,206L`) | Left stock `0x0880` ZAF tables untouched (exact Gate 2D RC #3) | Synthesize exact 156-word `3516w × 57r` (29-blk) / `55r` (28-blk) ZAF NORM & ALT synced to `head+0x2a0`, `+0x290`, `+0x2b4`, and 4 Video flags |
| **5** | **Inv. B** *(ERROR)* | `CAMNRV_698_ALIGN_L/R: +0x698 = 1405 != 1400` (ODD) | Legacy formula `h_mid/2 + 5 = 1405` broke Ver. `2.01` 9/9 Movie head law `(h_mid//2 + 7) & ~7` | Set `+0x698 / +0xa48 / +0xae8 / +0xb88 = 1400 (0x578)` (29-blk) / `1352 (0x548)` (28-blk), strictly `% 8 == 0` |

### 1.2 Exact `T_ro` Reconciliation (`19.46 ms` vs `19.95 ms`) & 29-Block vs 28-Block Comparison

Wave 15 documentation cited `T_ro = 19.46 ms` for the 29-block (`7008×2784`) configuration. `cp_oracle.py` reconciles the exact two definitions of readout duration at `H_avg = 488 + 8/59 = 488.1356` (`1H = 6.779661 µs`):

- **`2 × ro[8]` (Active+VOB core window, `ro[8] = h_in/2 + 22 = 1435`):** `2,870 rows × 6.779661 µs = 19.458 ms` (`19.46 ms`).
- **True Full SLVS-EC Transmitted Line Count (`S3 = w31c + 1` in `IIF_CAM_A`, including `57r` Stream-1 ZAF + `59` framing + `26` V-OB + `16` V-margin = `158` overhead lines):** `2784 + 158 = 2,942 rows` (`vtot = 2,943`) → **`T_ro(S3) = 19.946 ms < 20.000 ms`**.
  - This leaves only **`+8 lines` (`+0.054 ms = 54.2 µs`)** of vertical blanking (`99.7%` duty cycle) before `VMAX = 2950`, AND causes **`ZAF_ALT_VTOT = 2943 + 57 - 25 = 2975 > 2950` (`+25 lines` overflow)** if Sony's alternate dual-stream PDAF mode activates.
- **Recommended 28-Block Variant (`7008×2688`, `92.1%`-FF `2.40:1`, stock `0x0821` ZAF geometry `r000e=21, r0010=28, r0019=38, zaf_h=55`):**
  - `S3 = 2,844 rows` (`vtot = 2,845`) → **`T_ro(S3) = 19.281 ms`**, opening **`+106 lines` (`+0.719 ms`, `13×` more V-blanking margin)** AND keeping **`ZAF_ALT = 2875 < 2950` (`+75 lines / +0.508 ms` clear)** with **zero warnings**!

| Metric / Silicon Invariant | Legacy W15.1 (`0x0820`) | Clean-Room 29-Blk (`7008×2784`) | Clean-Room 28-Blk (`7008×2688`) | 29-Blk @ `59.94p` NTSC |
| --- | --- | --- | --- | --- |
| **Sensor Mode / ZIT Slot** | `0x0820` (**FAIL Inv. G**) | `0x0821` (`MSEL=0x02`/`0x10`) | `0x0821` (`MSEL=0x02`) | `0x0821` (`MSEL=0x02`) |
| **SPI V-ROI (`r0005`, `r0006_07`, `r0008_09`)** | `0x04`, `0`, `0` (**FAIL Inv. A**) | `0x05`, `1055 (0x41F)`, `1402 (0x57A)` | `0x05`, `1103 (0x44F)`, `1354 (0x54A)` | `0x05`, `1055`, `1402` |
| **ZAF Blocks (`r000e, r0010, r0019`, `zaf_h`)** | `(20, 29, 39)`, `57r` | `(20, 29, 39)`, `57r` | `(21, 28, 38)`, `55r` *(exact `0x0821`)* | `(20, 29, 39)`, `57r` |
| **Timing (`H_avg`, `VMAX_eff`, `V_half`, FPS)** | `488.136`, `5900`, `2950`, **`25.000`** | `488.136`, `2950`, `1475`, **`50.000`** | `488.136`, `2950`, `1475`, **`50.000`** | `488.000`, `2461`, `1230`, `59.952` |
| **`S3` / `vtot` / `2×ro[8]`** | `2942` / `2943` / `19.458 ms` | `2942` / `2943` / `19.458 ms` | `2844` / `2845` / `18.807 ms` | `2942` / `2943` / `19.452 ms` |
| **`T_ro(S3)` vs Frame Budget (`Margin`)** | `19.946 / 20.000 ms` | **`19.946 / 20.000 ms` (`+0.054 ms`, `+8L`)** | **`19.281 / 20.000 ms` (`+0.719 ms`, `+106L`)** | **`19.940 / 16.683 ms` (`-3.257 ms`, `-481L`)** |
| **Readout Duty Cycle** | `49.9%` *(broken 25p)* | `99.7%` *(razor V-blank)* | **`96.4%`** | `119.5%` *(overflow)* |
| **`ZAF_NORM` / `ZAF_ALT` vs `VMAX`** | `4125 / 4181` (**FAIL Inv. C**) | `2943 / 2975` (**WARN `+25L > 2950`**) | **`2845 / 2875 < 2950` (`+75L` OK)** | `2943 / 2975 > 2461` |
| **SLVS-EC BW (`Active` / `50p Avg` / `Gbps`)** | `978.2` / `975.5` / `12.40` | **`978.2` / `975.5 MP/s` / `12.40 Gbps`** | **`977.0` / `941.9 MP/s` / `12.40 Gbps`** | `978.4 MP/s` / `12.41 Gbps` |
| **LRC Output / Scale (`H`, `V`)** | `4336×1722` (`0x19dc`, `0x19de`) | `4336×1722` (`0x19dc`, `0x19de`) | `4336×1662` (`0x19dc`, `0x19e1`) | `4336×1722` |
| **LRC Margins (`marginR`, `marginV`)** | `+3.67 px`, `+2.86 px` | **`+3.67 px`, `+2.86 px`** | **`+3.67 px`, `+2.75 px`** | `+3.67 px`, `+2.86 px` |
| **Oracle Verdict (`A–P`)** | **FAIL (7 errors)** | **PASS (`0E`, 1 `ZAF_ALT` WARN)** | **PASS (`0E`, `0W`)** | **FAIL (`-481L`, `ro16 >= V/2`)** |

### 1.3 Complete Silicon Oracle Invariants A–P Checklist (Clean-Room Mode B)

- **Inv. A (SPI V-ROI):** PASS (`r0005=0x05`, `r0006_07 % 4 == 3`, `2*r0008_09 == actA + vob2(2) + post(2)`).
  > **Honest Bench Gate 3 Caveat:** Stock Ver. `2.01` `cpapp-b.bin` carries `r0005=0x05` columns on `MODE_SEL = 0x08/0x09/0x0b/0x15/0x18/0x03`, NOT on `0x02`/`0x10` (which are `124/129` bytes bit-identical in the SPI matrix). Physical Bench Gate 3 confirmation that IMX710 silicon honors `r0005=0x05` image V-ROI on `MODE_SEL=0x02` (or `0x10`) is mandatory; start Bench Gate 3 with the **28-block (`0E / 0W`)** profile.
- **Inv. B (Vertical Conservation & `CamNrv +0x698`):** PASS (`totA == h_in`, `vobA == 26`, `actA == h_mid`, `+0x49c == h_in/2`, `+0x590 == h_mid/4`, `+0x698 = 1400 / 1352`, strictly `% 8 == 0`).
- **Inv. C (`ExlWrapper` ZAF NORM & ALT):** PASS on both (`NORM == vtot`, `ALT == vtot + zaf_h - 25`, 4 Video flags matched); 28-block clears `ZAF_ALT <= VMAX` by `+75L`, whereas 29-block warns `ZAF_ALT = 2975 > 2950 (+25L)`.
- **Inv. D (Dual-Core LRC Seam & Margins):** PASS (`r788 = 0x5ae6 = 5.68 px >= 4.0 px`, `0 Q12` seam residual, `marginR = +3.67 px` identical to stock `0x0880`, `marginV = +2.86 / +2.75 px`, `Head_L` H-OB pad `= 0`).
- **Inv. E (`win1[9]` & `ro[8]` Hygiene):** PASS (`win1[9] = 20`, `ro[8] = 1435 / 1387 < V_half = 1475`).
- **Inv. F (Video LRC Header Legality):** PASS (`+0x270 = 1`, `+0x248 = 0x04`, `+0x24c = 0x00`).
- **Inv. G (Dual-Core ZIT Membership):** PASS (`0x0821` is a native 19-entry `0x00d99554` ZIT member).
- **Inv. H / I / K / L (H-OB/V-OB, Overlap, DMM, `CetusSlvsecDriver`):** PASS (`H-OB = 16`, `V-OB = 26 (cl=24)`, Dual-Core L/R overlap `= 736 px` [`L=[28..3843]`, `R=[3108..7059]`], `DmmCfg = 7.47 / 7.21 MP <= 10.57 MP` key `0x57f`, `slv_cfg = (0, 3, 0, 3, 0x20)`).
- **Inv. J (`IIF_CAM_B` Windows):** PASS (`+0x3e8`, `+0x3a8`, `+0x350` exact match to `w_pipe = 3520`).
- **Inv. M (8-Lane SLVS-EC):** PASS (`(r0111, r0652, r07d9) = (0x00, 0x03, 0x00)`, `978.2 MP/s <= 1,008 MP/s`, `12.40 Gbps <= 12.41 Gbps` stock `0xa100`).
- **Inv. O (RDC `EncType=6` 64-px Alignment):** PASS (exact stock `0x0880` horizontal geometry: `w_pipe = 3520 = 55×64`, `full_w = 7040 = 55×128`, `stride = 14080 B = 55×256`, `+0x6a0 = 0x3b0/0x3c0 (%16==0)`, `+0x6b0 = 0x760/0x780 (%32==0)`).
- **Inv. P (Optical Center & Bayer Parity):** PASS (`L[0x460] - R[0x460] == xr_r // 4`, `vm = 8` & `xm = 12` Bayer-even).
- **Imola2 VENC / Profile / Playback Compatibility (`3840×1600 @ 50p PAL`):**
  - Throughput: `3840 × 1600 × 50 = 307.20 MP/s` (**`-25.9%` lower** than stock 4K 50p `414.72 MP/s`; **`69.1%` headroom** under Imola2 2-core `994.33 MP/s`).
  - `av-cam.bin` 4K 50p (`f8 = 1`, `20` 100%-exclusive descriptors: 7 XAVC S `0x04`, 2 XAVC S-I `0x18`, 9 XAVC HS `0x0e`, 2 `0x11`): stock profiles are **already AVC Level 5.2 (`0x34`) and HEVC Level 5.1 (`0x99`)** (`esram = 0x1680`), requiring zero level bumps (only `hh: 1072 -> 800` on the 2 XAVC S-I descriptors).
  - Frame buffer: `8.79 MB/frame <= 29.40 MB` (`yc_unit 0x498`), and `3840×1600` is **already whitelisted** in deployed `avcam_aspect_compat_c2_v1` (`1600 % 32 == 0`) and `play2560_c2_v2`.

---

## 2. Board Addendum (`#416`) — `4K 3:2 Open Gate @ 29.97p NTSC` (`0x0880`) Oracle Audit

Per [`HONEST_NO_GOS_AND_LIMITS.md` line 61](../sony-a7cii-feature-research/docs/HONEST_NO_GOS_AND_LIMITS.md) and coordinator addendum `#416`, `verify_wave23_envelope.py` concretely executes `ogsq880_c2_v1` (`0x0880 -> col 5`, `7008×4672`, `MODE_SEL=0x02`, `r0005=0x00`, `S3=4876`, `vtot=4883`, `ro[8]=2382`, `ZAF` synced) through `BuildRec (0x0039c468)` + `cp_oracle.py` + Invariants A–P across three timing regimes:

| Parameter / Check | `25.00p PAL` (`0x0880` Live-Proven) | `29.97p NTSC` (Stock `0xdea154[9]`) | `29.97p NTSC` (**Tightened `0xdea154[9]`**) |
| --- | --- | --- | --- |
| **`HV` Tuple (`H`, `V`, `d1, den, num`, `vmult`)** | `(500, 2880, 0,0,0)`, `vmult=2` | `(500, 2400, +1,2,1)`, `vmult=2` | **`(490, 2450, +1,7,2)`, `vmult=2`** |
| **`H_avg` / `1H` / Margin vs `0xa100` `H=488`** | `500.000` / `6.944 µs` / `+2.46%` | `500.500` / `6.951 µs` / `+2.56%` | **`490.2857` / `6.810 µs` / `+0.47%` (`+2.29 clk`)** |
| **`VMAX_eff` / `BuildRec V_half` / Exact FPS** | `5760` / `2880` / `25.0000 fps` | `4800` / `2400` / `29.9700 fps` | **`4900` / `2450` / `29.970030 fps (0.000 ppm)`** |
| **`T_ro(S3=4876)` vs Frame Budget** | `33.861 / 40.000 ms` (`+6.139 ms`, `+884L`) | **`33.895 / 33.367 ms` (`-0.528 ms`, `-76L`)** | **`33.203 / 33.367 ms` (`+0.163 ms`, `+24L`)** |
| **Post-`vtot` (`4883`) Clearance / `ro[8]` vs `V_half`** | `+877L` / `2382 < 2880 (+498)` | `-83L` / `2382 < 2400 (+18)` | **`+17L (+116 µs)` / `2382 < 2450 (+68)`** |
| **SLVS-EC Active / Avg / Peak Line (`Gbps`)** | `966.9` / `818.5 MP/s` / `12.11 Gbps` | `966.0` / `981.3 MP/s` / `12.10 Gbps` | **`986.1` / `981.3 MP/s` / `12.35 Gbps <= 12.41`** |
| **Active Readout Duty Cycle (Thermal Load)** | `84.7%` | `101.6%` *(impossible)* | **`99.5%`** *(`+20.0%` vs 25p OG, `+42.1%` vs stock 30p 16:9)* |
| **`ZAF_NORM` / `ZAF_ALT` (`4883+97-25`) vs `VMAX`** | `4883 / 4955 < 5760` (`+805L` OK) | `4883 / 4955 > 4800` (`+155L` FAIL) | **`4883 / 4955 > 4900` (`+55L / +0.375 ms` OVERFLOW!)** |
| **LRC Margins (`4336×2438`, `marginR`, `marginV`)** | `+3.67 px`, `+1.87 px` (`64px = YES`) | `+3.67 px`, `+1.87 px` (`64px = YES`) | **`+3.67 px`, `+1.87 px` (`64px = YES`)** |
| **Imola2 VENC (`3840×2560`) & Headroom** | `245.76 MP/s` (`75.3%` headroom) | `294.62 MP/s` (`70.4%` headroom) | **`294.62 MP/s` (`70.4%` headroom, `-40.7%` vs 4K60)** |
| **Imola2 Codec Level Required (`MB/s` / `MP/s`)** | AVC `L5.1 (0x33)` / HEVC `L5.0 (0x96)` | AVC `L5.2 (0x34)` / HEVC `L5.1 (0x99)` | **AVC `L5.2 (0x34)` (`1.15M > 983k`) / HEVC `L5.1 (0x99)`** |
| **Oracle Verdict (`A–P`)** | **PASS (`0E`, `0W`) — LIVE** | **FAIL (`-76L` Overflow)** | **PASS (`0E`, 1 `ZAF_ALT` WARN) — CONDITIONAL R&D** |

### Concrete Imola2, TG & Thermal Findings for `4K 3:2 @ 29.97p NTSC`

1. **Imola2 VENC Has Generous Silicon Headroom — Only Profile Levels Need Bumping:** `294.62 MP/s` is `40.7%` below stock 4K 59.94p (`497.17 MP/s`) with **`70.4%` 2-core headroom** and `14.06 MB/frame <= 29.40 MB` (`yc_unit 0x498`). All **`23` stock 4K `29.97p` (`f8 = 2`) descriptors** in `av-cam.bin` (8 XAVC S, 4 XAVC S-I, 9 XAVC HS, 2 `0x11`) are `100%` exclusive (`excl=True`). However, unlike `23.98p` (`920,679 MB/s`) and `25p` (`960,000 MB/s`), `29.97p` emits **`1,150,849 MB/s`**, exceeding stock AVC Level 5.1 (`0x33`, max `983,040 MB/s`) by `+17.1%` and HEVC Level 5.0 (`0x96`, max `267.39 MP/s`) by `+10.2%`. Thus `av-cam.bin` MUST bump all `f8 = 2` AVC profiles `0x33 -> 0x34` (L5.2), HEVC profiles `0x96 -> 0x99` (L5.1), and XAVC S-I split height `hh: 1072 -> 1280` (`play2560_c2_v2` & `avdec_og_c2_v2` already accept `3840×2560` at L5.2/L5.1). *(Note: strict ITU-T `MaxFS` for `3840×2560 = 38,400 MBs` exceeds L5.x `36,864` by `+4.17%`, which Sony Imola2 permits as proven live on 24p/25p `ogfile2560`.)*
2. **Three Concrete Silicon/Thermal Risks Justifying "R&D Only" Status:**
   - **`ZAF_ALT` Unavoidably Overflows `VMAX`:** `ZAF_ALT = 4883 + 97 - 25 = 4955 > 4900` (`+55 lines / +0.375 ms`). Even pushing IMX710 to its absolute `H = 488` floor (`V = 4923`) leaves `ZAF_ALT` overflowing by `+32 lines`. Any low-light/AFC transition that triggers alternate ZAF readout will collide with `XVS`.
   - **TG / V-Blanking Jitter Window:** Only `24 lines` (`163.4 µs`) after `S3` (`17 lines / 115.8 µs` after `vtot = 4883`) remain for electronic shutter reset, IBIS/gyro latch, and TG register shadowing — vs `884 lines (6.14 ms)` at 25p PAL.
   - **Thermal Envelope on Passively Cooled Body:** Continuous `99.5%` sensor active duty cycle (`981.3 MP/s` average ADC/SLVS-EC flux) runs `+20.0%` hotter than 25p PAL Open Gate (`818.5 MP/s`, `84.7%` duty) and `+42.1%` hotter than stock 29.97p 16:9 (`690.6 MP/s` / `827.9 MP/s`, `84.6%` duty), requiring thermal soak testing before any non-experimental release.

---

## 3. Deliverable 2 — `1080p 3:2 Open Gate` at `50p / 59.94p / 100p PAL` (vs `119.88p NTSC` Floor)

### 3.1 Primary Sensor Architecture — Single-Core 11-Bit `3×3` `MODE_SEL=0x09` (`0x0b20` / `0x0ae0`)

Stock Ver. `2.01` already ships a full-frame `3:2` 11-bit `3×3` binned sensor mode **`0x5020` (col 3, `MODE_SEL=0x09`, `r0005=0x00` NO-ROI, `S3=1722`, `vtot=1723`, `zaf_h=97`)** used in LiveView. Switching its 3 SLVS-EC PHY registers to 8-lane `(r0111=0x00, r0652=0x03, r07d9=0x00)` on native Single-Core Video slots **`0x0b20` (`50p / 59.94p`, `idx=12`)** and **`0x0ae0` (`100p PAL`, `idx=11`)** produces a **100% stock-structural, zero-V-ROI-risk** pipeline:

- **Critical Video LRC Pre-Roll Discovery (`2334×1554` Active inside `1562` Mid Rows):** LiveView `0x5020` splits its `1562` active+margin rows as `v_m = 2 -> 2 + 1558 + 2` because its LRC uses `y_out_start = 0` (`+0x184 = (0, 2)`). By contrast, Video `0x0b20`/`0x0ae0` uses `y_out_start = 2` (`+0x184 = (2, 0)`, `lrc_h_in = lrc_h + 4`), requiring `v_m >= 3` top/bottom input tap rows (otherwise `v78c` goes negative at `1920×1280`!). Keeping the **exact same `1562`-row `0x5020` sensor readout (`S3 = 1722`, `vtot = 1723`, `zaf_h = 97` untouched)** while setting `win0[12..14] = (4, 1554, 4)` (`v_m = 4`, Bayer-even, `2334/1554 = 1.5019:1`, `0.13%` from `3:2`) preserves every downstream Video LRC filter tap identically to stock `0x0b20`/`0x0ae0` and yields strictly positive `v78c >= +1.57 px` and `marginV >= +2.65 px` across ALL three LRC geometries (`1920×1280`, `2160×1440` EIS, `2048×1360`).
- **Single-Core Pipeline & RDC `EncType=6` 64-px Alignment:** Zero horizontal edits from stock `0x0b20`/`0x0ae0`! `w_pipe_nrv = 2368 = 37 × 64` (strictly `<= 2944 px` Single-Core line-buffer cap at `0x007a3f6e`), `slv_cfg = (0, 3, 0, 3, 0x40)`, `zpd_opb = 2`, and verbatim stock `0x5020` ZAF (`0x00D6DF80` / `0x00D6E1F0`) + 4 Video flags (`0x074/78/80/84`).

### 3.2 Exact IMX710 11-Bit Readout Margins (`50p / 59.94p / 100p PAL` vs `119.88p NTSC` Floor)

At `S3 = 1,722` transmitted rows (`160` header/ZAF/V-OB + `1562` active+margin) and `MCLK = 72 MHz`, IMX710's absolute 11-bit silicon floor (`HMAX = 356`, `1H = 4.94444 µs`) dictates a hard minimum readout time of **`1722 × 356 / 72,000,000 = 8.5143 ms` (`~8.515 ms`, max `117.45 fps`)**:

| Frame Rate & Mode Slot | `H_avg` (`1H`) | `VMAX` (`V_half`) | `T_ro(S3=1722)` | Frame Budget | Readout Margin | Duty Cycle | `ZAF_ALT` (`1795`) vs `VMAX` | Concrete Oracle Verdict |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **`50.00p PAL` (`0x0b20`)** | `356.4356` (`4.950 µs`) | `4040` (`2020`) | **`8.525 ms`** | `20.000 ms` | **`+11.475 ms` (`+2,318L`)** | `42.6%` | `1795 < 4040` (`+2,245L`) | **PASS (`0E`, `0W`) — STRONG GO** |
| **`59.94p NTSC` (`0x0b20`)** | `356.0166` (`4.945 µs`) | `3374` (`1687`) | **`8.515 ms`** | `16.683 ms` | **`+8.169 ms` (`+1,652L`)** | `51.0%` | `1795 < 3374` (`+1,579L`) | **PASS (`0E`, `0W`) — STRONG GO** |
| **`100.00p PAL` (`0x0ae0`)** | `356.4356` (`4.950 µs`) | `2020` (`1010`) | **`8.525 ms`** | `10.000 ms` | **`+1.475 ms` (`+298L`)** | `85.2%` | **`1795 < 2020` (`+225L`)** | **PASS (`0E`, `0W`) — STRONG GO** |
| **`119.88p NTSC` (Stock `0x0ae0`)** | `357.5000` (`4.965 µs`) | `1680` (`840`) | **`8.550 ms`** | `8.342 ms` | **`-0.209 ms` (`-42L`)** | `102.5%` | `1795 > 1680` (`-115L`) | **FAIL — HARD SILICON NO-GO** |
| **`119.88p NTSC` (Floor `H=356`)** | `356.0167` (`4.945 µs`) | `1687` (`843`) | **`8.515 ms`** | `8.342 ms` | **`-0.173 ms` (`-35L`)** | `102.1%` | `1795 > 1687` (`-108L`) | **FAIL — HARD SILICON NO-GO** |

> **Secondary Oversampled Option (`50p` & `59.94p` ONLY):** Silicon-proven Gate 2G `P1A` Dual-Core `2×2` `MODE_SEL=0x08` (`3504×2328`, `S3=2510`, `T_ro = 12.41 / 12.43 ms`) can also feed `1920×1280` at `50p` (`+7.57 ms`) and `59.94p` (`+4.27 ms`) with `2.25×` sensor pixel oversampling (`657.3 MP/s`), but physically fails `100p PAL` (`12.43 ms > 10.00 ms`, `-2.42 ms`).

### 3.3 Geometry, LRC Margin & Imola2 Compatibility: `1920×1280` vs `2048×1360`

| Engineering Dimension | **`1920×1280` Direct** *(Winner)* | **`2160×1440` EIS -> `1920×1280`** *(Winner w/ Active IBIS)* | **`2048×1360` 2K-DCI 3:2** *(Conditional / High-Friction)* |
| --- | --- | --- | --- |
| **Exact Aspect / Macroblock Alignment** | Exact `3:2` (`1.5000:1`); `30×64 × 20×64` (`%64==0`) | Exact `3:2` (`1.125×` EIS overscan matching stock `0x0b20`) | `1.5059:1` (`+0.39%` off 3:2); **`1360 % 32 == 16 != 0`** |
| **LRC Scale (`H`, `V`) & Margins (`mR`, `mV`)** | `0x1373`, `0x136d`; **`+5.15 px`, `+2.65 px`** | `0x114a`, `0x1146`; **`+5.03 px`, `+2.93 px`** | `0x123c`, `0x1248`; **`+5.07 px`, `+2.83 px`** |
| **Sensor RDC6 `64px` / DMM (`<= 10.57 MP`)** | PASS (`2368 = 37×64`, `2.46 MP`) | PASS (`2368 = 37×64`, `3.11 MP`) | PASS (`2368 = 37×64`, `2.79 MP`) |
| **Imola2 VENC @ `50p / 59.94p / 100p PAL`** | `122.9` / `147.3` / **`245.76 MP/s`** (`< 248.58` 1-core max!) | `122.9` / `147.3` / **`245.76 MP/s`** | `139.3` / `167.0` / **`278.53 MP/s`** (`> 248.58` 1-core HD!) |
| **AVC Level (`MaxFS` / `MaxMBPS`)** | `L5.0` (`50/60p`), **`L5.1 (0x33)` @ `100p`** (`960k <= 983k`) | `L5.0` (`50/60p`), **`L5.1 (0x33)` @ `100p`** | `L5.0` (`50p`), `L5.1` (`60p`), **`L5.2 (0x34)` @ `100p`** (`1,088k > 983k`!) |
| **HEVC Level (`MaxLumaPS` / `MaxLumaSR`)** | **`L5.0 (0x96)` across ALL 3 rates** (`<= 267.4 MP/s`) | **`L5.0 (0x96)` across ALL 3 rates** | `L5.0` (`50/60p`), **`L5.1 (0x99)` @ `100p`** (`278.5 > 267.4 MP/s`!) |
| **Imola2 ESRAM Requirement (`1.5 × W`)** | **`0xb40` (`2880 B` — 100% stock HD)** | **`0xb40` (`2880 B` — 100% stock HD)** | **`0xc00` (`3072 B` — requires non-stock HD ESRAM bump)** |
| **`av-cam.bin` Exclusive Descriptors** | `50p`: 4 S + 3 S-I + 12 HEVC; `59.94p`: 4 S + 2 S-I + 12 HEVC; `100p`: **2 S (`lv=0x33`!) + 12 HEVC (`lv=0x96`!)** — 100% exclusive | Same (`100%` exclusive) | Same, plus requires `esram -> 0xc00` & `100p` level bumps |
| **`avcam_aspect_compat_c2_v1` / Playback** | **DROP-IN PASS** (`1280` whitelisted; `avdec_og_c2_v2` `0xbfe2f0`, `play2560_c2_v2`, `0x38f734` code 26 ALREADY LIVE!) | **DROP-IN PASS** | **REJECTED** (`1360 % 32 != 0` fails `tst w21, #0x1f` + absent from whitelist; needs new `libmpr`/`avdec` gates) |
| **Verdict** | **STRONG GO (Recommended Default)** | **STRONG GO (Recommended w/ Active IBIS)** | **CONDITIONAL GO (Only if DCI 2K width explicitly needed)** |

---

## 4. Deliverable 3 — Unified Positive-Margin Silicon Envelope Matrix (All Non-Licensed Modes)

Generated directly by [`verify_wave23_envelope.py`](verify_wave23_envelope.py) (`EXIT = 0`, full machine-readable dump in [`wave23_envelope_results.json`](wave23_envelope_results.json)). Every mode is strictly non-licensed, 100% volatile RAM-only, and checked against IMX710 `72 MHz` readout timing, SLVS-EC bandwidth (`<= 1,008 MP/s`), RDC `EncType=6` 64-px alignment, and Imola2 2-core headroom (`994.33 MP/s`).

| # | Candidate Non-Licensed Mode | Sensor Config (`MSEL`) | ADC / Core | Active Sensor | VENC Output | FPS | `S3` | `T_ro / Budget` (ms) | Margin | RO MP/s | `64px` | Imola2 Headroom | Imola2 `AVC/HEVC` | Oracle Status | Verdict |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | **FF 3:2 Open Gate 23.98p** (`4K/5.7K/6.9K`) | `0x08c0 -> col5` (`0x02`) | 12b / Dual | `7008×4672` | `3840×2560` | `23.98` | `4876` | `33.89 / 41.70` | `+7.81 ms` (`+1124L`) | `966.0` | YES | `76.3%` | `L5.1 / L5.0` | LIVE-PROVEN | **GO (LIVE)** |
| 2 | **FF 3:2 Open Gate 25p PAL** (`0x0880`) | `0x0880 -> col5` (`0x02`) | 12b / Dual | `7008×4672` | `3840×2560` | `25.00` | `4876` | `33.86 / 40.00` | `+6.14 ms` (`+884L`) | `966.9` | YES | `75.3%` | `L5.1 / L5.0` | PASS (`0E/0W`) | **GO (LIVE)** |
| 3 | **FF 3:2 Open Gate 29.97p** *(Stock `H=500.5`)* | `0x0880 -> col5` (`0x02`) | 12b / Dual | `7008×4672` | `3840×2560` | `29.97` | `4876` | `33.90 / 33.37` | `-0.53 ms` (`-76L`) | `966.0` | YES | `70.4%` | `L5.2 / L5.1` | FAIL (`2E`) | **NO-GO (Stock)** |
| 4 | **FF 3:2 Open Gate 29.97p** *(Tight `H=490+2/7`)* | `0x0880 Tight` (`0x02`) | 12b / Dual | `7008×4672` | `3840×2560` | `29.97` | `4876` | `33.20 / 33.37` | `+0.16 ms` (`+24L`) | `986.1` | YES | `70.4%` | `L5.2 / L5.1` | PASS (`0E`, `ZAF_ALT` W) | **CONDITIONAL GO (R&D)** |
| 5 | **Gate 3 Mode B 29-blk 50p PAL** *(95%-FF 2.40:1)* | `0x0821` 29-blk (`0x02`) | 12b / Dual | `7008×2784` | `3840×1600` | `50.00` | `2942` | `19.95 / 20.00` | `+0.05 ms` (`+8L`) | `978.2` | YES | `69.1%` | `L5.2 / L5.1` | PASS (`0E`, `ZAF_ALT` W) | **CONDITIONAL GO (Razor)** |
| 6 | **Gate 3 Mode B 28-blk 50p PAL** *(92%-FF 2.40:1)* | `0x0821` 28-blk (`0x02`) | 12b / Dual | `7008×2688` | `3840×1600` | `50.00` | `2844` | `19.28 / 20.00` | `+0.72 ms` (`+106L`) | `977.0` | YES | `69.1%` | `L5.2 / L5.1` | PASS (`0E/0W`) | **CONDITIONAL GO (Bench V-ROI)** |
| 7 | **Gate 3 Mode B 29-blk 59.94p NTSC** | `0x0821` 29-blk (`0x02`) | 12b / Dual | `7008×2784` | `3840×1600` | `59.94` | `2942` | `19.94 / 16.68` | `-3.26 ms` (`-481L`) | `978.4` | YES | `63.0%` | `L5.2 / L5.1` | FAIL (`3E`) | **HARD NO-GO** |
| 8 | **FF 3:2 Open Gate 59.94p** *(Gate 2G P1A)* | `0x0821` 2×2 8L (`0x08`) | 11b / Dual | `3504×2328` | `3840×2560` | `59.94` | `2510` | `12.41 / 16.68` | `+4.27 ms` (`+864L`) | `657.3` | YES | `40.7%` | `L6.0* / L5.2` | PASS (`0E/0W`) | **GO (SILICON-PROVEN)** |
| 9 | **FF 3:2 Open Gate 50p PAL** *(Gate 2G P1A)* | `0x0821` 2×2 8L (`0x08`) | 11b / Dual | `3504×2328` | `3840×2560` | `50.00` | `2510` | `12.43 / 20.00` | `+7.57 ms` (`+1530L`) | `656.5` | YES | `50.6%` | `L5.2 / L5.1` | PASS (`0E/0W`) | **GO (SILICON-PROVEN)** |
| 10 | **1080p 3:2 Oversampled 59.94p/50p** *(2×2 Dual)* | `0x0821` 2×2 8L (`0x08`) | 11b / Dual | `3504×2328` | `1920×1280` | `59.94` | `2510` | `12.41 / 16.68` | `+4.27 ms` (`+864L`) | `657.3` | YES | `85.2%` | `L5.0 / L5.0` | SILICON-PROVEN | **STRONG GO (2.25× Oversamp)** |
| 11 | **FF 3:2 Open Gate 100p PAL** *(2×2 Floor)* | `2×2` 8L (`0x08`) | 11b / Dual | `3504×2336` | `1920×1280` | `100.00` | `2510` | `12.43 / 10.00` | `-2.42 ms` (`-490L`) | `658.7` | YES | `75.3%` | `L5.1 / L5.0` | TIMING-FAIL | **HARD NO-GO** |
| 12 | **FF 2.40:1 CinemaScope 119.88p** *(W22 Free HD)* | `0x0b21` 31-blk (`0x08`) | 11b / Dual | `3504×1460` | `3840×1600` | `119.88` | `1602` | `7.95 / 8.34` | `+0.39 ms` (`+78L`) | `643.1` | YES | `25.9%` | `L6.0* / L5.2` | PASS (`0E/0W`) | **GO (ORACLE/QEMU)** |
| 13 | **FF 2.40:1 CinemaScope 100p PAL** *(W22 Free HD)* | `0x0b21` 31-blk (`0x08`) | 11b / Dual | `3504×1460` | `3840×1600` | `100.00` | `1602` | `7.93 / 10.00` | `+2.07 ms` (`+418L`) | `645.1` | YES | `38.2%` | `L6.0* / L5.2` | PASS (`0E/0W`) | **GO (ORACLE/QEMU)** |
| 14 | **S35 4K 2.40:1 59.94p/50p** *(Mode A Stock)* | `0x0821` S35 (`0x15`) | 11b / Dual | `4608×2592` | `3840×1600` | `59.94` | `2784` | `13.77 / 16.68` | `+2.92 ms` (`+590L`) | `867.6` | YES | `63.0%` | `L5.2 / L5.1` | LIVE-PROVEN | **GO (LIVE Mode A)** |
| 15 | **S35 4K 2.40:1 59.94p** *(40-blk V-ROI)* | `0x0821` 40-blk (`0x15`) | 11b / Dual | `4608×1920` | `3840×1600` | `59.94` | `2070` | `10.24 / 16.68` | `+6.44 ms` (`+1304L`) | `864.4` | YES | `63.0%` | `L5.2 / L5.1` | PASS (Math) | **GO (`+6.44 ms`)** |
| 16 | **S35 4K 2.40:1 100p PAL** *(40-blk V-ROI)* | `0x0821` 40-blk (`0x15`) | 11b / Dual | `4608×1920` | `3840×1600` | `100.00` | `2070` | `10.25 / 10.00` | `-0.25 ms` (`-50L`) | `863.4` | YES | `38.2%` | `L6.0* / L5.2` | TIMING-FAIL | **HARD NO-GO** |
| 17 | **1080p 3:2 OG 50p PAL** *(1920×1280 Direct)* | `0x0b20` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `1920×1280` | `50.00` | `1722` | `8.53 / 20.00` | `+11.48 ms` (`+2318L`) | `425.5` | YES | `87.6%` | `L5.0 / L5.0` | PASS (`0E/0W`) | **STRONG GO** |
| 18 | **1080p 3:2 OG 59.94p NTSC** *(1920×1280 Direct)* | `0x0b20` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `1920×1280` | `59.94` | `1722` | `8.52 / 16.68` | `+8.17 ms` (`+1652L`) | `426.0` | YES | `85.2%` | `L5.0 / L5.0` | PASS (`0E/0W`) | **STRONG GO** |
| 19 | **1080p 3:2 OG 100p PAL** *(1920×1280 Direct)* | `0x0ae0` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `1920×1280` | `100.00` | `1722` | `8.53 / 10.00` | `+1.48 ms` (`+298L`) | `425.5` | YES | `75.3%` | `L5.1 / L5.0` | PASS (`0E/0W`) | **STRONG GO** |
| 20 | **1080p 3:2 OG 50/60/100p** *(2160×1440 EIS)* | `0x0b20/0ae0` 3×3 (`0x09`) | 11b / Single | `2334×1554` | `1920×1280` | `100.00` | `1722` | `8.53 / 10.00` | `+1.48 ms` (`+298L`) | `425.5` | YES | `75.3%` | `L5.1 / L5.0` | PASS (`0E/0W`) | **STRONG GO (IBIS)** |
| 21 | **1080p 3:2 OG 50p/59.94p** *(2048×1360 2K)* | `0x0b20` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `2048×1360` | `50.00` | `1722` | `8.53 / 20.00` | `+11.48 ms` (`+2318L`) | `425.5` | YES | `86.0%` | `L5.0 / L5.0` | PASS (`0E/0W`) | **CONDITIONAL GO** |
| 22 | **1080p 3:2 OG 100p PAL** *(2048×1360 2K)* | `0x0ae0` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `2048×1360` | `100.00` | `1722` | `8.53 / 10.00` | `+1.48 ms` (`+298L`) | `425.5` | YES | `72.0%` | `L5.2 / L5.1` | PASS (`0E/0W`) | **CONDITIONAL GO (L5.2)** |
| 23 | **1080p 3:2 OG 119.88p NTSC** *(Floor `H=356`)* | `0x0ae0` 3×3 8L (`0x09`) | 11b / Single | `2334×1554` | `1920×1280` | `119.88` | `1722` | `8.52 / 8.34` | `-0.17 ms` (`-35L`) | `426.0` | YES | `70.4%` | `L5.2 / L5.1` | FAIL (`2E`) | **HARD NO-GO (8.515 ms Floor)** |
| 24 | **S35 1080p 3:2 OG 100p PAL** *(2×2 `0x5004`)* | `S35 2×2` 8L (`0x08`) | 11b / Single | `2304×1536` | `1920×1280` | `100.00` | `1702` | `8.43 / 10.00` | `+1.57 ms` (`+318L`) | `420.0` | YES | `75.3%` | `L5.1 / L5.0` | PASS (Math) | **GO (`+1.57 ms`; 120p NO-GO)** |

*\*Note on Rows 8, 12, 13, 16 (`AVC L6.0*` / `HEVC L5.2`): At `59.94p` (`3840×2560 = 2.30M MB/s`) and `100p/119.88p` (`3840×1600 = 2.40M–2.88M MB/s`), `MaxMBPS` exceeds AVC L5.2 (`2.07M MB/s`), whereas HEVC L5.2 (`0x9c`, `1,069.5 MP/s`) fits with `25.9–40.7%` Imola2 headroom — confirming why Wave 22 `Scope120p` and Gate 2G `P1A 59.94p` prioritize XAVC HS (HEVC).*

---

## 5. Recommended Wave 23+ Execution Order & Reproduction

1. **Tier 1 (Zero Silicon Risk, Drop-In Playback): `1080p 3:2 Open Gate` (`1920×1280` w/ `2160×1440` EIS) @ `50p / 59.94p / 100p PAL`** — Zero unknown SPI modes (`r0005=0x00`), `+1.48..+11.48 ms` positive margin, `ZAF_ALT` clear at `100p PAL`, 1-core `esram=0xb40`, and `avdec`/`play2560`/`avcam_aspect_compat` already live.
2. **Tier 2 (Bench Gate 3 Confirmation): PAL 50p 12-bit Unbinned `2.40:1` CinemaScope (`28-block 7008×2688` first, `29-block 7008×2784` second)** — Confirm `r0005=0x05` image V-ROI on `MODE_SEL=0x02` on hardware with the zero-warning `+0.72 ms / ZAF_ALT-clean` 28-block profile before evaluating the `+0.054 ms` 29-block envelope.
3. **Tier 3 (Experimental Thermal/ZAF Bench Only): `4K 3:2 @ 29.97p NTSC` (`0x0880` Tight `H=490+2/7, V=4900`)** — Keep `0x0880` NTSC at auto-safe stock `16:9` in the stable suite unless Bench confirms thermal stability at `99.5%` duty cycle and verifies ALT-ZAF suppression / absence of `XVS` collision.

### Offline Reproduction Command
```powershell
python -B wave23_silicon_envelope/verify_wave23_envelope.py
```
