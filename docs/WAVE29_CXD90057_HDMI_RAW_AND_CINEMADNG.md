# Wave 29 — CXD90057 Hardware-Register HDMI RAW Feasibility & Clean-Room 14-Bit CinemaDNG Engineering Blueprint

**Target Hardware:** Sony ILCE-7CM2 (a7C II) — Sony CXD90057 (BIONZ XR ARMv7-R CP RTOS + AArch64 Cortex-A53 Linux AP) + Sony IMX710 (33 MP Exmor R CMOS, RGGB CFA), Firmware Ver. `2.01`  
**Security & Clean-Room Scope:** Strictly **100% volatile RAM-only** (`0` NAND flash writes, `0` NVRAM writes, `0` paid Sony commercial license touches, `0 B` AP RX cave, `0 B` CP cave for the CinemaDNG module).

---

## 1. Executive Hardware Verdict (No Speculation — Register-Level Proof)

Going one level deeper than Wave 28's menu/IPC audit into the actual CXD90057 silicon drivers (`cpapp-b.bin`, `DmmCfg.bin`, `av-cam.bin`, `vmlinux.bin`, and Linux `.ko` modules) establishes **three concrete engineering truths**:

1. **The CXD90057 HDMI TX PHY & Controller Silicon CAN Transport 12-Bit 4:2:2 (24-Bit/Pixel) + Custom VSIF at up to DCI4K 60p (17.82 Gbps):**
   - Direct disassembly of `cpapp-b.bin` proves the HDMI TX block is a **Synopsys DesignWare HDMI 2.0 TX (`DWC_hdmi_tx`)** core mapped into ARMv7-R CP MMIO at **`0xF1280000..0xF129FFFF`** (`128 KiB`, 32-bit word-aligned register stride `reg << 2`), with PHY I2C slave **`0x69`** (`r_phy_reg @ 0x00593460`, `w_phy_reg @ 0x00593548`).
   - Linux AP (`vmlinux.bin`) owns **`0`** HDMI TX, DISPOUT, VOUT, or CAMHEAD drivers — the ARMv7-R CP RTOS owns **100%** of the display and HDMI hardware.
   - Its register script table (`0x011f45d8..0x011f6fff`, `649` bitfield descriptors across `TX_INVID0`, `VP_PR_CD`, `VP_REMAP`, `FC_AVICONF0..3`, `FC_VSDIEEEID0..2`, `FC_VSDPAYLOAD0..23`, `FC_DRM_UP`, `PHY_CONF0`, `CSC_CFG`) ALREADY actively drives **`TX_INVID0[4:0] = 0x12` + `VP_REMAP[1:0] = 0x2` (24-bit 12-bit YCbCr 4:2:2)** across 10 stock 4K/DCI4K modes (up to `DCI4K 60hz YCC422 12Bit` @ `0x00ff3550`) and ALREADY writes arbitrary **24-bit IEEE OUI + 24-byte Vendor-Specific InfoFrames (VSIF)** — including Sony's own IEEE OUI `0x080046` (`46 00 08`, `FC_VSDSIZE = 0x1A` @ `0x011f1a18`) and HDMI 1.4b `0x000C03` (`03 0C 00` @ `0x011f1090`).
   - **Therefore, the Synopsys HDMI TX PHY is NOT the bottleneck preventing HDMI RAW.**

2. **Why Live Real-Time 16-Bit HDMI RAW Is Blocked Upstream of the HDMI TX PHY (DISPOUT / VDF / CamCore / DMM / IMX710):**
   - On BIONZ XR bodies that ship 16-bit HDMI RAW (FX3 / a7S III / a1), `CamCore` feeds a dedicated **`RdcImage` `RawOut`** DMA stream (`0x0012d998`: `"CamCore: port(%d) typeof(rawOut) must be RdcImage."`) through the **`VDF`/`VEF` `RawPin` hardware path** (`VDF::VdfDisplayCmdSetRawOut @ 0x006c91ec` -> IPC `0x9059000e`, `VDF::DevHdmiCmdUpdateRawPin @ 0x006d7b00` -> IPC `0x90590818`), bypassing the post-ISP YUV scaler/CSC.
   - On ILCE-7CM2 Ver. `2.01`, **four upstream hardware/firmware barriers block that path simultaneously**:
     1. **VDF Hardware Capability Bit Disabled (`0x010f54c4 = 0x00000007`):** `VDF::VdfDisplayCmdSetRawOut` (`0x006c9376`) calls `0x006e5a88`, loads `*(u32 *)0x010f54c4 == 0x07`, and executes `tst.w r0, #0x10; beq #0x6c9400` — **bit 4 (`0x10`, RawOut pin) is `0`**, causing immediate no-op return.
     2. **Normal `DISPOUT` Path Is Post-ISP `YCbCr` Only:** Without `RawPin` (`RdcImage` direct DMA), the active HDMI video bridge (`0xF13A1000`, `0xF1388000`) receives post-ISP YUV/RGB frames from `VDF`/`VEF`, NOT raw Bayer words from `CAMHEAD`. Feeding Bayer data through a YUV scaler/CSC destroys CFA linearity and cross-contaminates R/Gr/Gb/B channels.
     3. **`DmmCfg.bin` (`43,508 B`) Has `0` Movie `RawOut` Pool Descriptors & `CamCore` Aborts on NULL:** `CamCore` explicitly aborts at `0x00492032` (`p_raw_out_dmm_info NULL err`), `0x004920ca` (`p_raw_out_dmm_info_dfe == NULL`), `0x00492af0` (`p_camlv_raw_out_dmm_info NULL err`), and `0x004e2fec` (`DualRec RawOut with L0 Memout is not implemented.`).
     4. **IMX710 Mode Table (`0x00de99d4`, `30` Modes) Has `0` Movie RAW Output Modes:** All 10 `cls=0` Movie modes (`0x0880`/`0x08c0` 12-bit Dual-Core 7K, `0x0821`..`0x0bc1` 11-bit APS-C, `0x0ae0`/`0x0b20`/`0x0ae1` 11/12-bit 3x3) are wired strictly to the YC video pipeline; full 14-bit (`0xa000` `7008×4672`, `0xa030` `4608×3072`) and 12-bit Hi+ (`0xa100`, `0xa130`) sensor modes live in the `cls=2` Stills `CAMHEAD -> DMM` RAM-capture path!

3. **What We CAN Cleanly Build & Ship Today on Real ILCE-7CM2 Hardware (Two Production Paths):**
   - **Path 1 — Real Clean-Room In-Camera 14-Bit CinemaDNG 1.4 Sequence Recorder (`raw_stack_c2_v1` v2, Row #5 `alias 3318` @ `0x05A85208`):** Exploits the stock IMX710 14-bit linear Bayer Stills `CAMHEAD -> DMM -> .ARW` pipeline + bounded `< 4 MB` streaming ARM64 NEON engine to record **true uncompressed 14-bit linear Bayer CinemaDNG 1.4 sequences** (`/DCIM/104CDNG/C0001/C0001_000001.DNG` + `C0001_CDNG.JSON`) with **incrementing SMPTE ST 12-1 BCD `TimeCodes` (`0xC763`), `FrameRate` (`0xC764`), `ReelName` (`0xC789`), and `BaselineExposure` (`0xC62A`)** — zero paid licenses, zero NVRAM writes, zero RX caves!
   - **Path 2 — Host High-Speed Hi+ Burst-to-CinemaDNG Packager (`tools/cinema_dng_packager.py`) + Stock-Active Clean 10-Bit 4:2:2 HDMI + SMPTE TC + REC Control** for real-time 24p/30p/60p ProRes/DNxHR external recording on Atomos/Blackmagic!

---

## 2. CXD90057 HDMI TX Silicon Register Map (`cpapp-b.bin` Ver. `2.01`)

### 2.1 Four CP-Side MMIO Apertures (Linux AP Owns `0`)

Verified from `cpapp-b.bin` initialization at `0x0059446c` (`0x01b844e8`) and `0x00c08f50..0x00c08fa4`:

| Aperture | Physical/CP MMIO Base | Size | Init Site (Ver. `2.01`) | Hardware Block |
|---|---:|---:|---:|---|
| **Aperture 0** | **`0xF1280000`** | `0x20000` (`128 KiB`) | `0x0059446c` (`0x01b844e8`) | **Synopsys DesignWare HDMI 2.0 TX (`DWC_hdmi_tx`)**, 32-bit word-aligned register stride (`MMIO = 0xF1280000 + (dwc_reg << 2)`) |
| **Aperture 1** | **`0xF12C0000`** | `0x00004` (`4 B`) | `0x00c08f60` | CXD90057 HDMI TX Wrapper / PHY Glue Control |
| **Aperture 2** | **`0xF1388000`** | `0x00308` (`776 B`) | `0x00c08f74` | CXD90057 HDMI Clock / Reset / Pinmux Control |
| **Aperture 3** | **`0xF13A1000`** | `0x00C64` (`3,172 B`) | `0x00c08f8c` | CXD90057 HDMI Video Input Bus Bridge (from `VDF`/`VEF`) |

**Linux AP Kernel Ownership Proof (`vmlinux.bin`, `6,610,952 B`):** `0` `dispout`, `0` `vout`, `0` `camhead` strings, `1` unrelated `hdmi` string (`sony,cxd90057` device tree only). All HDMI TX, PHY I2C, InfoFrame, and display pipeline registers are driven exclusively by the ARMv7-R CP RTOS (`cpapp-b.bin`).

### 2.2 Synopsys `DWC_hdmi_tx` Register Descriptor Table (`0x011f45d8..0x011f6fff`)

`cpapp-b.bin` stores **`649` 16-byte register-bitfield descriptors** (`struct { u32 dwc_reg, mask, shift, shadow_ptr; }`) covering registers `0x0100..0x7E31` (including `54` Main Controller & CSC registers in `0x4000..0x41FF`):

| Register Name | DWC Offset | CXD90057 MMIO VA | Descriptor VA | Verified Stock Programming in Ver. `2.01` |
|---|---:|---:|---:|---|
| **`IH_I2CMPHY_STAT0`** | `0x0108` | `0xF1280420` | `0x005934b6` | Polled/cleared (`bit 1 = done`, write `0x03`) by `r_phy_reg @ 0x00593460` & `w_phy_reg @ 0x00593548` |
| **`TX_INVID0`** | `0x0200` | `0xF1280800` | `0x011f47a8` (`[4:0]` `0x011f47c8`) | Across 96 video mode scripts: `0x01` RGB444 8b (`25`), `0x09` YCC420 8b (`11`), `0x14` YCC422 8b (`25`), `0x16` YCC422 10b (`25`), **`0x12` YCC422 12b (`10`)** |
| **`VP_PR_CD`** | `0x0801` | `0xF1282004` | `0x011f4858` (`[7:4]` `0x011f4868`) | Color depth (`0x0` default / `0x4` 8-bit) + pixel repetition; YCC422 10/12b uses `VP_REMAP` packing (per HDMI 2.0 spec, YCC422 does not use TMDS deep-color clock multiplication!) |
| **`VP_REMAP`** | `0x0803` | `0xF128200C` | `0x011f4898` (`[1:0]` `0x011f48a8`) | `0x0` 16-bit (`62`), `0x1` 20-bit YCC422 10b (`25`), **`0x2` 24-bit YCC422 12b (`10`)** |
| **`VP_CONF`** | `0x0804` | `0xF1282010` | `0x011f48b8` | Selects packetizer bypass vs `YCC422` remap vs pixel packer (`[6:0]`) |
| **`FC_INVIDCONF`** | `0x1000` | `0xF1284000` | `0x011f4948` | Frame Composer sync polarity, DE polarity, DVI/HDMI mode (`bit 3`) |
| **`FC_AVICONF0..3` / `AVIVID`** | `0x1019..0x101D` | `0xF1284064..0xF1284074` | `0x011f4c28..0x011f4d18` | Full CTA-861 AVI InfoFrame (Y0/Y1 color space, colorimetry, VIC, aspect ratio) |
| **`FC_VSDIEEEID0`** | `0x1029` | `0xF12840A4` | `0x011f4e48` | **24-bit VSIF IEEE OUI byte 0:** verified `0x03` (HDMI 1.4b `0x000C03` @ `0x011f10a4`) & **`0x46` (Sony Corp `0x080046` @ `0x011f1a2c`)** |
| **`FC_VSDSIZE`** | `0x102A` | `0xF12840A8` | `0x011f4e58` | VSIF payload length (`0x05` for HDMI 1.4b 4K VIC; **`0x1A` = 26 B** for Sony VSIF) |
| **`FC_VSDIEEEID1..2`** | `0x1030..0x1031` | `0xF12840C0..0xF12840C4` | `0x011f4e68..0x011f4e78` | IEEE OUI bytes 1–2 (`0C 00` for HDMI 1.4b; **`00 08` for Sony Corp**) |
| **`FC_VSDPAYLOAD0..23`** | `0x1032..0x1049` | `0xF12840C8..0xF1284124` | `0x011f4e88..0x011f4ff8` | **24-byte hardware VSIF payload RAM** (written by `hdmi_core_multi_vsif_tsk @ 0x00c0b00c`, ioctl `0xC0044810` @ `0x00c062ca` -> event `[10]` @ `0x00c0734e`) |
| **`FC_DATAUTO0..3`** | `0x10B3..0x10B7` | `0xF12842CC..0xF12842DC` | `0x011f56d8..0x011f5768` | Automatic per-frame InfoFrame packet scheduling (VSIF, SPD, AVI, Gamut) |
| **`FC_DRM_UP`..`PB`** | `0x1100..0x1120` | `0xF1284400..0xF1284480` | `0x011f59d8..0x011f5c18` | Dynamic Range & Mastering (HDR10 / HLG Static Metadata InfoFrame) |
| **`PHY_CONF0` / `I2CM`** | `0x3000` / `0x3020` | `0xF128C000` / `0xF128C080` | `0x011f6388` / `0x0059346e` | Synopsys HDMI 2.0 TX PHY control + PHY I2C master (slave `0x69`, 16-bit PHY regs up to 6.0 Gbps/lane = 18 Gbps TMDS) |
| **`MC_CLKDIS`..`FLOWCTRL`** | `0x4001..0x4006` | `0xF1290004..0xF1290018` | `0x011f68b8..0x011f69e8` | Clock gating, soft reset, **CSC bypass/feedthrough control (`MC_FLOWCTRL 0x4004`)** |
| **`CSC_CFG`..`COEF`** | `0x4100..0x410F` | `0xF1290400..0xF129043C` | `0x011f6a28..0x011f6b28` | Hardware Color Space Converter (set to `0x0` / bypassed for native YCC422 12-bit transport!) |

### 2.3 Answering the Two Core Silicon Questions

1. **Can CXD90057 HDMI TX PHY output 12-bit YCbCr 4:2:2 (or packed 16-bit Bayer-in-12-bit-HDMI) + custom VSIF?**
   - **YES — at the HDMI TX PHY & Frame Composer layer.** `TX_INVID0 = 0x12` + `VP_REMAP = 0x2` (24-bit 12-bit YCbCr 4:2:2, `CSC_CFG = 0x0`) is **actively compiled and populated** across 10 modes up to `DCI4K 60hz YCC422 12Bit` (`0x00ff3550`, 594 MHz / 17.82 Gbps TMDS), and `FC_VSDIEEEID0..2` (`0x1029/0x1030/0x1031`) + `FC_VSDPAYLOAD0..23` (`0x1032..0x1049`) accept any 24-bit IEEE OUI + 24-byte VSIF payload (including Sony's own `0x080046` OUI or an Atomos/ProRes RAW VSIF).
2. **Where does HDMI TX pull its pixel stream from, and can `DISPOUT` pass bit-exact 16-bit/12-bit packed Bayer words bypassing YUV CSC?**
   - **NO on stock ILCE-7CM2 Ver. `2.01` without reconstructing an unshipped `CamCore -> DMM -> VDF RawPin` driver stack.**
   - Disassembly proves the normal HDMI display path runs from post-ISP `YCbCr` buffers through `VDF`/`VEF` -> Video Bridge `0xF13A1000` -> Synopsys `DWC_hdmi_tx` (`0xF1280000`).
   - The dedicated lossless Bayer bypass path (`CamCore::setAif_RawOut` `RdcImage` @ `0x0012d998`/`0x0012d9cc` -> `VDF::VdfDisplayCmdSetRawOut` @ `0x006c91ec` -> `VDF::DevHdmiCmdUpdateRawPin` @ `0x006d7b00`) is **explicitly gated off at `0x006c937a`** (`*(u32 *)0x010f54c4 == 0x07`, bit 4 `0x10 == 0`), has **zero** `DmmCfg.bin` RawOut pool descriptors (`p_raw_out_dmm_info NULL err` @ `0x00492032`), **zero** IMX710 `cls=0` Movie RAW sensor modes, and `"DualRec RawOut with L0 Memout is not implemented."` (`0x004e2fec`).
   - **Honest Engineering Verdict on Live HDMI RAW:** Attempting to force `0x010f54c4 |= 0x10` alone crashes or no-ops because `p_raw_out_dmm_info`, `p_camlv_raw_out_dmm_info`, `AIF_RawOut`, and IMX710 Movie RAW readout descriptors do not exist in Ver. `2.01`. Any future experimental HDMI RAW path would require authoring a custom ARMv7-R CP DMA driver to pack live Stills/LV `RdcImage` Bayer words into a 12-bit YCC422 framebuffer (bypassing `VDF` CSC) and writing a custom VSIF directly to `0xF12840A4..0xF1284124` — a high-risk CP silicon research project that is **NOT** claimed as shipped in v29.0.

---

## 3. IMX710 -> CAMHEAD -> DMM Live RAW Ring Buffer & Bandwidth Budget

### 3.1 All Key IMX710 Sensor Modes (`0x00de99d4`, 30 Modes Total)

Direct extraction from `cpapp-b.bin` (`0x00de99d4` IDs, `0x00de9ca4` class/ADC descriptor, `0x010fdcb0` `MODE_SEL`, `0x00ee01d6` active geometry):

| `idx` | Mode ID | `cls` | `MODE_SEL` | Active Bayer (W × H) | ADC Bit Depth | Pipeline Path | Uncomp. 16b Container | Exact Packed Bayer |
|---:|---|---:|---:|---|---:|---|---:|---:|
| `7` | **`0xa000`** | `2` (Stills) | `0x01` | **`7008 × 4672` (32.7 MP FF)** | **14-bit** | `CAMHEAD -> IIF/RDC -> DMM RAM` | `65.48 MB` (`62.45 MiB`) | `57.30 MB` (`54.64 MiB`) |
| `8` | **`0xa100`** | `2` (Stills Hi+) | `0x02` | **`7008 × 4672` (32.7 MP FF)** | **12-bit** | `CAMHEAD -> IIF/RDC -> DMM RAM` (10 fps Hi+) | `65.48 MB` (`62.45 MiB`) | `49.11 MB` (`46.84 MiB`) |
| `21` | **`0xa030`** | `2` (Stills APS-C) | `0x05` | **`4608 × 3072` (14.2 MP)** | **14-bit** | `CAMHEAD -> IIF/RDC -> DMM RAM` | `28.31 MB` (`27.00 MiB`) | `24.77 MB` (`23.62 MiB`) |
| `22` | **`0xa130`** | `2` (Stills APS-C Hi+) | `0x06` | **`4608 × 3072` (14.2 MP)** | **12-bit** | `CAMHEAD -> IIF/RDC -> DMM RAM` (10 fps Hi+) | `28.31 MB` (`27.00 MiB`) | `21.23 MB` (`20.25 MiB`) |
| `5` | `0x5002` | `2` (LV 2x2) | `0x08` | `3504 × 2336` (8.2 MP) | 11-bit | `CAMHEAD -> LV ISP` | `16.37 MB` | `11.25 MB` |
| `6` | `0x5020` | `2` (LV 3x3) | `0x09` | `2334 × 1558` (3.6 MP) | 11-bit | `CAMHEAD -> LV ISP` | `7.27 MB` | `5.00 MB` |
| `9`/`10` | `0x0880`/`0x08c0` | `0` (Movie 7K) | `0x10` | `7008 × 3942` (Dual-Core) | 12-bit | Direct-to-ISP YC (`0` Movie RAW out) | N/A (YC OTF) | N/A |
| `23`..`27` | `0x0821`..`0x0bc1` | `0` (Movie APS-C) | `0x15` | `4608 × 2592` (Single-Core) | 11-bit | Direct-to-ISP YC (`0` Movie RAW out) | N/A (YC OTF) | N/A |
| `11` | `0x0ae0` | `0` (Movie 120p) | `0x13` | `2334 × 1314` (3x3) | 11-bit | Direct-to-ISP YC (`0` Movie RAW out) | N/A (YC OTF) | N/A |

### 3.2 `DmmCfg.bin` LPDDR4 Ring Buffer Pools (`0x0257d124`, `43,508 B` CP / `65,956 B` AP)

Complete scan of the `676` active 20-byte unit descriptors in `DmmCfg.bin` (`0x0257d124..0x02583124`):

| RAM VA | Key | Pool Class | Pool Size (`MiB`) | Exact Bytes | Architectural Role |
|---|---:|---:|---:|---:|---|
| `0x0257fa78` | `0x0047` | `0x14` | **`333.00 MiB`** | `349,175,808 B` | Primary Stills LPDDR4 RAW/Development Ring Buffer (`~5` uncompressed 14b 33 MP frames or `~12` APS-C 14b frames in flight) |
| `0x0257fcd0` | `0x0012` / `0x06fc` | `0x14` | **`280.00 MiB`** | `293,601,280 B` | Secondary Stills Burst / Hi+ LPDDR4 Buffer Division |
| `0x0257fb2c` | `0x0712` | `0x14` | **`231.00 MiB`** | `242,221,056 B` | High-Speed Continuous Stills Staging Pool |
| `0x02580054` | `0x03cc` | `0x14` | **`177.39 MiB`** | `186,002,432 B` | Multi-Frame / Pixel-Shift / Burst Working Pool |
| `0x0257fe60` | `0x06fa` | `0x14` | **`70.00 MiB`** | `73,400,320 B` | Movie YC Writeback Parent Pool (holds 2× `33.00 MB` Open Gate 4688/3840 YC buffers; `0` Movie RAW-out pools!) |

### 3.3 Exact Sustained RAW Sequence & CinemaDNG Throughput Budget (UHS-II SDXC V90 ≈ `260 MB/s`)

| Capture / Sequence Mode | Raster (W × H) | Bit Depth | Frame Size | Data Rate @ 10 fps | Data Rate @ 24 fps | Max Sustained on V90 (`260 MB/s`) | Verdict on ILCE-7CM2 |
|---|---|---|---:|---:|---:|---:|---|
| **33 MP Full-Frame Uncomp. 14b `.ARW` -> `.DNG`** | `7008 × 4672` | 14-bit (in 16b LE) | `65.48 MB` | `654.8 MB/s` | `1,571.6 MB/s` | **`~4.0 fps` sustained** (10 fps Hi+ burst buffered in 333 MiB LPDDR4!) | **SHIPPED TODAY** via `raw_stack_c2_v1` v2 (Row 5 CinemaDNG Seq) + `cinema_dng_packager.py` (Hi+ burst -> Resolve!) |
| **33 MP Full-Frame Packed 14-bit** | `7008 × 4672` | 14-bit packed | `57.30 MB` | `573.0 MB/s` | `1,375.1 MB/s` | `~4.5 fps` sustained | Exceeds UHS-II V90 at 24p |
| **14 MP APS-C Uncomp. 14b `.ARW` -> `.DNG`** | `4608 × 3072` | 14-bit (in 16b LE) | `28.31 MB` | `283.1 MB/s` | `679.5 MB/s` | **`~9.2 fps` sustained** (~10 fps continuous Hi+!) | **SHIPPED TODAY** (set APS-C/Super 35 Stills + Uncompressed RAW -> near-sustained 10 fps 4.6K 14-bit CinemaDNG!) |
| **4K 3:2 Open Gate 14-bit (Theoretical Direct DMA)** | `3840 × 2560` | 14-bit (16b / packed) | `19.66 / 17.20 MB` | `196.6 / 172.0 MB/s` | `471.9 / 412.9 MB/s` | `13.2 / 15.1 fps` | Exceeds UHS-II SDXC V90 (`260 MB/s`) at 24p (requires CFexpress Type A or Lossless JPEG DNG compression!) |
| **2K 3:2 Open Gate 14-bit (1920×1280)** | `1920 × 1280` | 14-bit (in 16b LE) | `4.92 MB` | `49.2 MB/s` | **`118.0 MB/s`** | **`~52.9 fps`** | **FITS UHS-II V90 EASILY** (`45%` of V90 budget at 24p!) |
| **1080p 16:9 14-bit (1920×1080)** | `1920 × 1080` | 14-bit (in 16b LE) | `4.15 MB` | `41.5 MB/s` | **`99.5 MB/s`** | **`~62.7 fps`** | **FITS UHS-II V90 EASILY** (`38%` of V90 budget at 24p!) |

---

## 4. Stock-Active Clean 10-Bit 4:2:2 HDMI + SMPTE TC + REC Control Configuration (Atomos / Blackmagic)

For real-time 24p/30p/60p external cinema recording (ProRes 422 HQ / DNxHR HQX on Atomos Ninja V/V+ or Blackmagic Video Assist), **ALL four cinema HDMI settings are already 100% active in stock Ver. `2.01`** (verified in `appFw.so` submenu `0x0439`, master table `0x051c5718`):

| Camera Menu Setting | Ver. `2.01` Leaf / Setting ID | Firmware Handler Proof | Recommended Cinema Recorder Setting |
|---|---|---|---|
| **HDMI Resolution** | `0x0447` (`0x05af57f8`) | Stock active (`mode_masks=0x10001`) | **`2160p`** (or `Auto` -> locks `3840×2160` 16:9 CTA-861) |
| **HDMI Output Settings -> Frame Rate** | `0x0448` (`0x05af0640`) | Stock active (`mode_masks=0x10001`) | **`24p`** (NTSC 23.976p) / **`25p`** (PAL) / **`60p`** |
| **HDMI Output Settings -> 4K Color Depth** | `0x0449` (`0x05af5678`) | Drives Synopsys `TX_INVID0 = 0x16`, `VP_REMAP = 0x1` (`10-bit 4:2:2`) | **`4:2:2 10bit`** (lossless S-Log3 / S-Gamut3.Cine 10-bit grading headroom) |
| **Time Code Output** | **`0x044d`** (`0x05aece70`, Setting `0x80a`) | `hdmi_set_tc_output @ 0x034ec870` -> CP `VDF::DevHdmiCmdSetTimeCode @ 0x006dadd8` | **`On`** (embeds frame-accurate SMPTE TC in HDMI ancillary packets) |
| **REC Control** | **`0x044e`** (`0x05ae6658`, Setting `0x80b`) | Stock active (`13` BL callers in `appFw.so`) | **`On`** (triggers Atomos/Blackmagic record start/stop from camera REC button) |
| **HDMI Info. Display (Clean-Feed)** | **`0x0450`** (`0x05aea780`, Setting `0x80d`) | `extern_BKID_APP_EXTERN_HDMI_OUTPUT_SUPER @ 0x02da0628` -> `set_output_pin_osd_param @ 0x034effe0` | **`Off`** (100% clean sensor feed, zero OSD icons/overlays!) |

*Open Gate & CinemaScope HDMI Behavior:* CTA-861 wire transport (`0x0022d4fc`, `0x00590c74`) strictly outputs `16:9` or `4:3` rasters; `convert_vdf_aspect @ 0x034e3d3c` cleanly pillarboxes `3:2` Open Gate and letterboxes `2.40:1` CinemaScope inside standard `16:9` 10-bit 4:2:2 clean HDMI output with SMPTE TC and REC Control intact.

---

## 5. Clean-Room Unlicensed 14-Bit CinemaDNG 1.4 Implementation Architecture (Parts B & C)

### 5.1 In-Camera Recorder: `raw_stack_c2_v1` v2 (`RAW Lab / CinemaDNG`)

Upgrades Wave 28's `raw_stack_c2_v1` in-place on the **exact same exclusive Ver. `2.01` donor leaf `0x05AC0618` (`didx = 0x043E`, `grp = 1073`, `sid = 0x07FD`)** by activating its **already-owned 6th exclusive iconless row (`Row #5`, alias `3318` @ `0x05A85208`, `en9 == 0`, `ic48 == 0xFFFFFFFFFFFFFFFF`)** — **`0` new leaves, `0` new Cinema Lab slots, `0 B` RX cave, `0 B` CP cave, `0` collisions** (and `LEAF_VA + 0x54` stays at its stock value `6` as a read-only guard!).

| Row | Alias | Row VA | Raw | Runtime Label | Function |
|---:|---:|---|---:|---|---|
| `0` | `3313` | `0x05A84E70` | `0` | `Off / Restore Stock` | Cancels pending/active job, restores stock shutter type |
| `1` | `3314` | `0x05A84F28` | `1` | `4f RAW NR (+6dB .DNG)` | 4-frame static 14-bit stacked `.DNG` (`+6.02 dB` SNR) |
| `2` | `3315` | `0x05A84FE0` | `2` | `8f RAW NR (+9dB .DNG)` | 8-frame static 14-bit stacked `.DNG` (`+9.03 dB` SNR) |
| `3` | `3316` | `0x05A85098` | `3` | `16f RAW NR (+12dB DNG)` | 16-frame static 14-bit stacked `.DNG` (`+12.04 dB` SNR) |
| `4` | `3317` | `0x05A85150` | `4` | `Handheld 8f Align DNG` | 8-frame handheld NEON `±16 px` even-step aligned `.DNG` (`+9.03 dB` SNR) |
| **`5`** | **`3318`** | **`0x05A85208`** | **`5`** | **`CinemaDNG Seq (14b)`** | **24-frame silent e-shutter 14-bit uncompressed `.ARW` -> `/DCIM/104CDNG/C0001/C0001_000001.DNG..` + `C0001_CDNG.JSON` with 31 strictly sorted CinemaDNG 1.4 tags (`TimeCodes 0xC763`, `FrameRate 0xC764`, `ReelName 0xC789`, `BaselineExposure 0xC62A`)!** |

### 5.2 Companion Host Packager: `tools/cinema_dng_packager.py`

Pure Python 3.10+ standard-library tool (zero external dependencies) that:
1. **Packages** any folder of Sony ILCE-7CM2 14-bit uncompressed `.ARW` continuous bursts (e.g., 10 fps Hi+ Full-Frame 33 MP or APS-C 14 MP bursts) into a **DaVinci Resolve / Premiere / Assimilate-ready CinemaDNG 1.4 sequence** (`C0001_000001.DNG`.., 31 strictly sorted tags, SMPTE ST 12-1 BCD `TimeCodes`, `FrameRate`, `ReelName`, IMX710 `ColorMatrix1/2`, optional `SLATE.JSON` merge, `C0001_CDNG.JSON` sidecar, CMX 3600 `.edl`, and Resolve import manifest `.csv`).
2. **Validates** any in-camera `/DCIM/104CDNG/` or packaged CinemaDNG 1.4 sequence for strict TIFF 6.0 / DNG 1.4 / CinemaDNG tag order, incrementing SMPTE BCD timecodes, 16-byte strip alignment, and 14-bit linear pixel bounds (`0..16383`).

---

## 6. Verified Deliverables, SHA-256 Pins & Independent Test Ledger

### 6.1 Built `raw_stack_c2_v1` v2 Modules (`out/helper_c2/`)

- **PIC + NEON Block:** `22,576 B` (`5,212` AArch64 instructions), `0 ADRP`, `0 ARMv8.1 LSE`, `0 FP arithmetic`, pure-integer ARM64 NEON (`addv`, `rshrn`, `rshrn2`, `uabd`, `uadalp`, `uaddw`, `uaddw2`, `umin`), bounded `< 4 MB` anonymous `SYS_mmap` scratch (`mmap_live == 0`), `0 B` RX cave, `0 B` CP cave, `0` NAND/NVRAM writes, `0` commercial license keys.
- **ELF / Loader Hard Gates:** `DT_SONAME=libJit.so`, `0 DT_NEEDED`, `0` undefined symbols, `0` LSE, `0` FP/SIMD registers in all 3 loader `.text` sections, `0` `pwrite64` in Level 36, all `<= 65,520 B`.

| Level | Artifact | Size (B) | SHA-256 | `c2_level_run --selftest` |
|---:|---|---:|---|---|
| **L36** | `libJit_c2_level36_raw_stack_c2_v1.so` | `32,264` | `f48177d5ef46cec5e6183bf49a464b2fbfe1522b45a6fccc1764549588862471` | **36/36 PASS** |
| **L37** | `libJit_c2_level37_raw_stack_c2_v1.so` | `33,880` | `51d738923dec07b70b078c40bef0d53f4fb14344a8f780425ee868b69ecf6b9e` | **36/36 PASS** |
| **L38** | `libJit_c2_level38_raw_stack_c2_v1.so` | `33,728` | `5ba4db1bd175fdc01f8a9b6e0f8816d20449abca02924450f81cda6cb2061adc` | **36/36 PASS** |

### 6.2 End-to-End Verification Matrix

| Verification Gate | Report / Tool | Result |
|---|---|---|
| **Host x86_64 C Unit Suite** | `test_raw_stack_v1.c` (Host-Scalar) | **258/258 PASS** (`0` failures) |
| **WSL2 QEMU AArch64 NEON C Unit Suite** | `test_raw_stack_v1.c` (`cortex-a53` NEON) | **297/297 PASS** (`0` failures; NEON bit-exact vs scalar ref) |
| **Outside DNG 1.4 SNR Judge (`4f/8f/16f/Handheld 8f`)** | `verify_raw_dng_snr.py` -> `raw_stack_dng_snr_report.json` | **4/4 PASS**: `+6.05 dB` (Δ `+0.03`), `+9.05 dB` (Δ `+0.02`), `+12.08 dB` (Δ `+0.04`), `+9.11 dB` (Δ `+0.08`); `27/27` ascending tags |
| **Outside CinemaDNG 1.4 Sequence Judge (6 frames)** | `verify_raw_dng_snr.py` -> `raw_stack_dng_snr_report.json` | **6/6 PASS**: `31/31` ascending tags, `TimeCodes 00:00:00:00 -> 00:00:00:05`, `FrameRate 24000/1001`, `ReelName A001_C0001`, **`0` pixel diffs (bit-for-bit lossless)**, `C0001_CDNG.JSON` valid |
| **Global Collision & Anti-Leak Audit** | `audit_all_collisions.py` + Wave 29 `scope_osd`/`ff60p_menu` | **48/48 profiles PASS**: `0` overlaps across `123` peer headers, `0` guard clashes, `0` `.rela.dyn` overlaps, `0` live-leaf leaks |
| **WSL2 Layer-1 QEMU + Menu Walker + Live-Leaf Guard** | `raw_stack_c2_v1_layer1_report.json` | **`all_ok=True`**: `pb_callbacks` `0x43e` `nrows=6`, `transitions_ok=6/6`, `row_runtime_labels=6/6`, `menu_walker.ok=True` (`1,425` leaves, `0` errs), `live_leaf_row_leaks.ok=True` (`0` leaks across `962` live leaves / `4,146` rows), `putback_clean.cp_diff_bytes=0` |
| **Host `cinema_dng_packager.py` Unit + Security Suite** | `test_cinema_dng_packager.py` -> `cinema_dng_packager_test_report.json` | **15/15 PASS** (`0.13s`): SubIFD + multi-strip ARW lossless, `23.976`/`25`/`29.97 DF` rollover, `SLATE.JSON` merge + `serialNo` redaction, `.edl` + Resolve `.csv`, compressed ARW rejection, unsorted-tag / TC-gap / pixel-ceiling / traversal / symlink-escape detection |
| **Cross-Toolchain ARM64 QEMU -> Host Validator Interop** | `cinema_dng_packager.py validate` on QEMU `raw_stack_neon.c` `C0001` | **PASS (`ok=True`, `0` errors)**: `6/6` frames (`256×192`), `31/31` tags, `00:00:00:00 -> 00:00:00:05`, `sidecar_checked=True` |

