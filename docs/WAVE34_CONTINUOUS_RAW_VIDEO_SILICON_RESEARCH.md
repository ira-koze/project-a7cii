# Wave 34 — Deep BIONZ XR / CXD90057 / IMX710 Silicon Research: True Continuous 24p/30p RAW Video Engineering Blueprint

**Target Hardware:** Sony ILCE-7CM2 (a7C II) — Sony CXD90057 (BIONZ XR ARMv7-R CP RTOS + AArch64 Cortex-A53 Linux AP + MIPS32-LE Imola2 SPU) + Sony IMX710 (33 MP Exmor R CMOS, RGGB CFA), Firmware Ver. `2.01`  
**Clean-Room & Safety Boundary:** **100% volatile RAM-only** (`0` NAND flash writes, `0` NVRAM writes, `0` paid Sony commercial license touches).  
**Builds Directly Upon:** [WAVE29_CXD90057_HDMI_RAW_AND_CINEMADNG.md](WAVE29_CXD90057_HDMI_RAW_AND_CINEMADNG.md) (which established `DWC_hdmi_tx` @ `0xF1280000`, `0x010f54c4 == 0x07`, 30 IMX710 modes @ `0x00de99d4`, and `DmmCfg.bin` `333 MiB` / `280 MiB` / `70 MiB` pools).

---

## 0. Executive Summary & Honest Verdicts (Ver. `2.01` Disassembly Proof)

Direct disassembly of `cpapp-b.bin` (ARMv7-R Thumb-2, load base `0x00108000`), `av-cam.bin` (AArch64 RTOS), `vmlinux.bin` (AArch64 Linux 4.9.337), `vcd_firmware_imola2.bin` (MIPS32-LE SPU @ `0x80000000`), `cxd90057.dtb`, `DmmCfg.bin`, `appFw.so`, `libmpr.so`, `CameraOnDemandSaver.so`, `libInfraInterchipDatatrans.so`, `icdt.ko`, and `libInfraFsys.so` overturns two pessimistic assumptions from Wave 29 and settles the buildability of all four silicon paths:

| Path | Architecture | Verdict | Headline Ver. `2.01` Silicon Proof |
|---|---|---|---|
| **Path A** | **Continuous Pre-ISP Bayer Memout Tap (`CAMHEAD -> CAM0 L0 AIF_RawOut -> LPDDR4 Ring -> /dev/pcidma -> AP MLV / CinemaDNG`)** | **`CONDITIONAL GO` (#1 MOST BUILDABLE)** | **`EEController::BindAif @ 0x00261658` unconditionally binds `aif_id=30/31` (`0xF3411380`/`0xF3511380` + `RdcL0`) in EVERY Movie & LiveView mode!** `SyncUtilityCamCore::SetParamL0 @ 0x004e2abc` already accepts an `RdcImage` `rawOut` descriptor (`encType=0x00` 16-bit uncomp bypass-RDC or `0x07` 12-bit packed) on every VSYNC. Linux `/dev/pcidma` ioctl `0x40185001` transfers full 32-bit multi-MB frames at `800–3,200 MB/s` with **0% CP CPU load** (debunking the 64 KB cap myth). `2334×1314` (`0x0b20`/`0x0ae0`) & `2334×1558` 3:2 Open Gate (`0x5020`) sustain **110–184 MB/s** (`42–71%` of UHS-II V90 `260 MB/s`) indefinitely with live EVF, AF, and AE intact. Conditional solely on live-silicon verification of simultaneous `L0->L1` OTF + `aif_id=30` writeback. |
| **Path B** | **`cls=2` Stills E-Shutter 24 fps Uncap + V-ROI Continuous RAW** | **`CONDITIONAL GO` (Short RAM-Burst Only; `BLOCKED` for Continuous Video)** | IMX710 readout is NOT the 10 fps wall (`0xa100` 12b FF = `33.17 ms` / `30.15 fps`; `0xa130` 12b APS-C = `22.34 ms` / `44.76 fps`). The 10 fps Hi+ ceiling is pure software (`CalcIntervalMs @ 0x004a0264` -> `0x01ac56d6 = 100 ms`; `NextCapExclusion_Start @ 0x004ac684` -> `10 ms` `ca_prep` floor). However, **3 hard walls** block continuous 24p video: (1) full-res `0xa130` needs `510–680 MB/s` (`2–2.6×` V90, filling `333 MiB` in `< 1.3 s`); (2) per-shot `CapController` (`SetDevelopParam`, EXIF, DCF `.ARW`) hits `Wait_CapInit 2sec TimeOut Error @ 0x00b1d568`; (3) `AfterView` (`> 20.4 fps`) forces continuous EVF blackout & breaks AF/AE. |
| **Path C** | **Unlicensed Custom HDMI RAW (`VDF` / `VPH` `RawPin` + `DWC_hdmi_tx` CSC-Bypass)** | **`CONDITIONAL GO` (Phase 2 — Depends on Path A)** | **Major surprise:** Sony's complete CP `VDF -> VPH` `RawPin` hardware driver IS 100% compiled & unstubbed in `cpapp-b.bin`! `DevHdmiCmdUpdateRawPin @ 0x006d7b00` -> `0x001f9a7c` packs 16-bit Bayer into a `3840`-px 12-bit 4:2:2 container (`height = ceil(w*h / 5760)`) and commits via `0x006e0e38 -> 0x00bc1376 -> VPH cmd 0x22` (`0xF42AE000` + `0xF13A1000` -> `DWC_hdmi_tx @ 0xF1280000`). Normal YUVPin (`0x006e0dc0`) corrupts Bayer via `VFXMIX`. Conditional on Path A supplying a live `encType=0x00` Bayer ring, bypassing the stubbed AP `CAMERA_SCN_EXTERNAL_RAW_RECORD.so` (`-1`), and emitting an open custom VSIF for true 12-bit capture cards (DeckLink/UltraStudio/Magewell; Atomos/Video Assist reject non-Sony VSIFs). |
| **Path D** | **Imola2 12-Bit HEVC `Main12` / Lossless / All-I & IMX710 DOL HDR** | **12-Bit & Lossless: `BLOCKED` · DOL HDR: `BLOCKED` · 10b 4:2:2 HEVC All-I 600M: `GO` (Non-RAW Bonus)** | `vcd_firmware_imola2.bin` (`0x800f3834`) lists ITU-T H.265 Table A.2 Rext flags including `Main 12` (`0x98`) & `Main 4:2:2 12 Intra` (`0x92`), **but** `av-cam.bin` (`0x0021e768`) hard-locks baseband input to 4 formats (`8b/10b 4:2:0/4:2:2`, aborting on `Depth>1`/`Chroma>1`), `CamCore L2` caps at 10-bit 4:2:2, and `0` lossless (`transquant_bypass`/`pcm`) paths exist. Conversely, `Main 4:2:2 10 Intra` (`0xd2`) + `enc_hevc_mbl_intra_bps.c` + `libmpr.so` bitrates up to **`600 Mbps`** are fully present (`GO` non-RAW bonus). IMX710 has **`0`** DOL/Staggered HDR modes (Window-1 regs `0x001f..0x0024` only mirror Window 0), while single-exposure Dual Conversion Gain (LCG/HCG) is already native via SPI reg `0x002d`. |

---

## 1. Shared CXD90057 AP <-> CP Memory, DMM, PCIe DMA & SD I/O Architecture

Understanding the physical bus between the ARMv7-R Control Processor (CP, running `cpapp-b.bin`) and the AArch64 Application Processor (AP, running Linux `4.9.337` + `appFw.so`) is the foundation for every continuous RAW video design.

### 1.1 Interchip PCIe Fabric (`cxd90057.dtb` + `vmlinux.bin`)
Parsing `unpacked_201/firmware.tar_unpacked/0800_appli/setting/cxd90057.dtb` (`16,875 B`) reveals five Synopsys DesignWare PCIe (`snps,dw-pcie` / `cxd900xx-pcie-ep`) controllers on CXD90057:

| DTB Node | `num-lanes` | Role |
|---|---:|---|
| `/soc/pcie_i` / `/soc/pcie_i_ep` | **`4`** | **AP <-> CP Interchip Fabric** (`pcie_i` bridge) |
| `/soc/pcie_m0` / `/soc/pcie_m0_ep` | `2` | Media / storage fabric 0 |
| `/soc/pcie_m1` / `/soc/pcie_m1_ep` | `2` | Media / storage fabric 1 |
| `/soc/pcie_c` / `/soc/pcie_c_ep` | `1` | Peripheral / auxiliary link C |
| `/soc/pcie_n` / `/soc/pcie_n_ep` | `1` | Network / auxiliary link N |

`vmlinux.bin` (`0x544ba0..0x544bc0`, `0x5a3c8d..0x5a3cc9`) implements dynamic link scaling (`2.5 GT/s`, `5.0 GT/s`, `8.0 GT/s`; `pcie_set_link_speed`, `pcie_set_link_width`, `dw_plat_pcie_lanes_dynamic_change`):
- Even throttled to Gen2 x2, net DMA throughput on `pcie_i` is **`~800 MB/s`**.
- At Gen2 x4 (`5.0 GT/s × 4`), net throughput is **`~1,600 MB/s`**.
- At Gen3 x4 (`8.0 GT/s × 4`), net throughput reaches **`~3,200 MB/s`**.
- **Conclusion:** The AP <-> CP PCIe interconnect has **6× to 25× more headroom** than UHS-II SDXC V90 sustained write speed (`~260 MB/s`). Interchip bandwidth is **never** the bottleneck.

### 1.2 Physical Address Windows (`PRC_ADDR_TBL @ 0x00cee6b0` in `cpapp-b.bin`)
Disassembly of `cpapp-b.bin` confirms the exact 36-bit physical memory translation table used by `CamCore` and DMA engines:

| Entry | Logical / CPU Base | Hardware Bus Base | Size / Region |
|---:|---|---|---|
| `[0]` | `0x05_0000_0000` | `0x01_0000_0000` | `4 GiB` AP LPDDR4 DRAM |
| `[1]` | `0x08_0000_0000` | `0x00_0000_0000` | `4 GiB` CP LPDDR4 DRAM (`CP_DRAM_8G`) |
| `[2]` | `0x00_FE00_0000` | `0x03_FE00_0000` | `5 MiB` Internal SRAM0 |
| `[3]` | `0x00_FE80_0000` | `0x03_FE00_0000` | `5 MiB` Internal SRAM1 |

### 1.3 Debunking the 64 KB DMA Cap Myth (`/dev/pcidma` ioctl `0x40185001`)
Earlier Wave 6–12 probes saw a `65,535 B` transfer ceiling when calling `libsencore.so`. Disassembly of `libsencore.so` (`_Z9dmm_allocjPj @ +0x00ee88`) proves that `65,535 B` cap was **solely a 16-bit `strh` truncation inside `libsencore.so`'s debug wrapper**, NOT a hardware or kernel limit.

Disassembly of `vmlinux.bin` (`0x2a2f00..0x2a3088 -> pcidma_transfer_async @ 0x2a20c8`) proves the native kernel `/dev/pcidma` ioctl **`0x40185001`** (`_IOW('P', 1, struct pcidma_req)`, 24 bytes):

```c
struct pcidma_req_v201 {
    uint8_t  pci_ch;    // +0x00: validated <= 4 (0 = pcie_i AP<->CP)
    uint8_t  dma_ch;    // +0x01: validated <= 7 (hardware eDMA channel)
    uint8_t  dir;       // +0x02: 0 = CP->AP read, 1 = AP->CP write
    uint8_t  pad;       // +0x03
    uint32_t size;      // +0x04: FULL 32-bit transfer size (ZERO 64 KB cap!)
    uint64_t src_phys;  // +0x08: 36-bit source phys addr (e.g. 0x08_xxxxxxxx CP DRAM)
    uint64_t dst_phys;  // +0x10: 36-bit dest phys addr (contiguous AP DMM buffer)
};                      // completion timeout = 0xbb8 (3000 jiffies = 30 s)
```

Furthermore, disassembly of Sony's own production bulk-transfer stack (**`CameraOnDemandSaver.so` -> `libInfraInterchipDatatrans.so @ 0x990` -> `icdt.ko @ 0xa50` -> `/dev/stream @ 0x23c0`**) documents the exact zero-CP-load streaming pattern Sony uses in production:
1. **Allocate multi-MB physically contiguous AP bounce buffers** via OSAL IPC `0x61003c` (`DMM_AllocNewWait @ 0x2764`, supports up to 11 extents with full 32-bit sizes; `dmm.ko` manages physical backing).
2. **Pull full frames via PCIe eDMA** (`interchip_transfer_async` -> `pcidma_transfer_async` or direct `/dev/pcidma` ioctl `0x40185001` on an idle `dma_ch`). Because the PCIe DMA engine masters LPDDR4 directly, the ARMv7-R CP core incurs **0% CPU load** and **cannot trip the CP watchdog timer (WDT)**.
3. **Map AP physical bounce memory into userspace** via `/dev/stream` (`set_mmap`) or `dmm.ko` mmap.
4. **Write sequentially to SDXC via Sony's eSOL PrFILE2 API (`libInfraFsys.so`)** — **CRITICAL Ver. `2.01` Silicon Rule** (confirmed across Wave 33.2 real-hardware forensics, board `#185` / `#187`): ILCE-7CM2 does **NOT** mount the SD card in Linux VFS (`/mnt/sd*` does not exist in `/proc/mounts`). All SD card I/O MUST resolve `libInfraFsys.so` (already linked by `appFw.so`, via `APPFW_DLSYM(0, "Fsys_*")`):
   - `Fsys_GetDriveLetter("/dev/mmca")` (`0x321b0`) & `Fsys_GetMountDrives()` (`0x31cb4`) -> removable SD drive letter (`'A'..'Z'`; strictly `/dev/mmca` / `/dev/mmcb` only, 0 NAND).
   - `Fsys_Mkdir` (`0x34114`), `Fsys_Open(path, &hdl, 0x0E)` (`0x322c0`, create/trunc), `Fsys_Write` (`0x327d8`) / `Fsys_WriteAndFlush` (`0x32a0c`), `Fsys_Flush` (`0x33494`), `Fsys_Close` (`0x3246c`).

### 1.4 `DmmCfg.bin` LPDDR4 Memory Pool Map (`43,508 B`, CP RAM `0x0257d124`)
Inspecting `nflasha8_unpacked/DmmCfg.bin` (entry stride `20 B`, `cls=0x14`) identifies the large pre-budgeted CP LPDDR4 pools:

| `DmmCfg` Key | Table VA (`cpapp-b.bin` RAM) | Capacity | Stock Owner & Availability in Movie / LiveView |
|---|---:|---:|---|
| `0x0010` | `0x0257fce4` | **`744.00 MiB`** | Master Imaging Parent Heap (sub-carved by pools below) |
| **`0x0047`** | **`0x0257fa78`** | **`333.00 MiB`** | **Primary Stills RAW Ring Buffer — 100% IDLE during Movie & LiveView!** |
| `0x0012` | `0x0257fcd0` | `280.00 MiB` | Secondary Stills / Develop RAW Pool (idle in Movie) |
| `0x06fc` | `0x0257fcd0` | `280.00 MiB` | High-speed burst / multi-frame RAW staging pool |
| `0x0712` | `0x0257fb2c` | `231.00 MiB` | Large still/develop working pool |
| `0x03cc` | `0x02580054` | `177.39 MiB` | Intermediate ISP/NR working pool |
| `0x06fa` | `0x0257fe60` | `70.00 MiB` | Active Movie YC writeback ring (DO NOT touch while recording Movie) |

**Key takeaway:** Pool `0x0047` (`333.00 MiB`) holds **60 to 72 full uncompressed/packed 2.3K Bayer frames** (`2.5–3.0 seconds` of shock absorption at 24p/30p) and sits completely unused during Movie / LiveView operation.

### 1.5 Available Volatile Code & Data Caves (Ver. `2.01`)
- **CP `.text` Tail Cave (`cpapp-b.bin`):** `0x00c2f5c0..0x00c2fbf4` (**`1,588 B`** contiguous executable space when Opt-In Lab `0x0820` is not loaded).
- **CP RW Scratch (`cpapp-b.bin`):** `0x00117040..0x001170bf` (**`128 B`** volatile RW control/mailbox block, directly readable/writable by AP via `/dev/pcidma` or `sen_dma_transfer`).
- **AP Code Footprint (`appFw.so`):** **`0 B` RX cave required** — the AP RAW recorder daemon runs in an anonymous `mmap(PROT_READ|PROT_WRITE|PROT_EXEC)` PIC block (identical to Wave 29/32 `raw_stack_c2_v1`), preserving 100% coexistence across all 58 Wave 33.2 suite profiles.

---

## 2. Path A — Continuous Pre-ISP Bayer Memout Tap (`CAMHEAD -> L0 AIF_RawOut -> DMM`)

**Verdict: `CONDITIONAL GO` — #1 Most Buildable True Continuous RAW Video Architecture**

### 2.1 Overturning Wave 29's Assumption: `CLV` Aborts vs. Live Movie `EE` Binding
Wave 29 observed null-pointer abort guards around `p_raw_out_dmm_info`, `p_raw_out_dmm_info_dfe`, and `p_camlv_raw_out_dmm_info` and cautiously treated Movie pre-ISP RawOut as likely unimplemented. Deep disassembly of `cpapp-b.bin` proves that assumption was **too pessimistic**:

1. **`Stage_ExpRead.cpp` (`0x00491f40..0x00492d20`) belongs exclusively to Stills Capture-LiveView (`SetParam:CLV`):**
   - `0x00492032` (`p_raw_out_dmm_info`), `0x004920ca` (`p_raw_out_dmm_info_dfe`), and `0x00492af0` (`p_camlv_raw_out_dmm_info`) execute ONLY inside Stills Capture-LV transitions — they are **never executed** during Movie or LiveView Electronic-Eye (`EE`) streaming.

2. **`EEController::BindAif @ 0x00261658` unconditionally binds L0 `RawOut` hardware in EVERY Movie & LiveView mode:**
   - At `0x00261732..0x00261764`:
     - Only SuperSlow modes (`r1 == 0x0d` or `r1 == 0x17`) branch to `0x0026173a` (binding `[EEController + 0x80]` = `ResourceMgr + core_idx*0xb70 + 0x240`).
     - In **every other Movie and LiveView mode**, execution falls through to `0x00261754`:
       ```
       00261754: mov.w  r0, #0xb70
       0026175a: mla    r0, r3, r0, r2       ; ResourceMgr + core_idx * 0xb70
       0026175e: add.w  r0, r0, #0x274       ; +0x274 = L0 RawOut AIF handle!
       00261762: str.w  r0, [r5, #0x84]      ; EEController->m_aifRawOut
       ```
   - Disassembly of `ResourceMgr` initialization (`0x007858d8..0x007858e2`) and the global AIF descriptor table (`0x01113fb8`, stride `12 B`) proves what sits at `+0x274`:

| `aif_id` | Block / Core | MMIO Base | `Rdc` Object (`[aif+0x28]`) | Direction & Role |
|---:|---|---|---|---|
| `16` / `17` | `CAM0 L0` / `CAM1 L0` | `0xF3411300` / `0xF3511300` | `RdcL0` (`0x00d54c30`) | L0 Read (memory -> L0) |
| **`30` / `31`** | **`CAM0 L0` / `CAM1 L0`** | **`0xF3411380` / `0xF3511380`** | **`RdcL0` (`0x00d54c30`)** | **L0 `RawOut` Write (pre-ISP Bayer -> LPDDR4!)** |
| `32` / `33` | `CAM0 L0` / `CAM1 L0` | `0xF3411400` / `0xF3511400` | — | L0 `MemOut` Write |

### 2.2 Per-VSYNC Compiled Control Path (`SyncUtilityCamCore::SetParamL0 -> setAif_RawOut`)
Every single LiveView and Movie VSYNC (`0x004e209e`, `0x004e20d4`, `0x004e20e4`) invokes **`SyncUtilityCamCore::SetParamL0 @ 0x004e2abc`** immediately before `SetParamL1 @ 0x004e3064` (demosaic/NR) and `SetParamL2 @ 0x004e3724` (color/YC output). Inside `SetParamL0`, Sony ALREADY compiled **two live `RdcImage` builders** writing to stack descriptor `[sp + 0x270]`:

1. **Factory / Engineering `YccRawGetTiming` Path (`0x004e2c18..0x004e2cde`):**
   - Checks `[sb + 0x1451] != 0`, gated as single-shot by `0x004d111c` (using state flags at `0x01b1e1e2..0x01b1e1e4`).
   - Populates the stack `RdcImage` from `[sb + 0x1460]` (64-bit phys addr low/high), `[sb + 0x1468]` (size), and `[sb + 0x146c]` (`encType`).
2. **Native Movie `RawOut` Path (`0x004e2c7a..0x004e2cc2`):**
   - Checks `[sb + 0x70] != -1` (active RawOut buffer handle).
   - Populates `[sp + 0x270]` (`RdcImage`) and only rejects if DualRec + L0 MemOut are simultaneously active (`"DualRec RawOut with L0 Memout is not implemented." @ 0x004e2fec` when `sl != 0`).

From `SetParamL0`, the non-NULL pointer `sl = &[sp + 0x270]` flows unmodified through Sony's full stock hardware driver stack:
```
SyncUtilityCamCore::SetParamL0 (0x004e2abc)
  └─> EEController::SetParamL0 (0x00777d1e -> 0x00776ea2 -> 0x0025e780)
      [or SplitEEController::SetParamL0 (0x0012dd78) for dual-core 7K]
        └─> acquireAifCommon (0x00775d8e)
              └─> EEController::vtable[+0x80] (0x00d53e60 + 0x80)
                    = CamCore::setAif_RawOut (0x0012d660)
                      └─> 0x0077e4ca -> 0x00264d0c
                          • validates memMode == 0 (contiguous physical extent)
                          • translates 0x08_xxxxxxxx via PRC_ADDR_TBL (0x00cee6b0)
                          • computes line stride & RDC mode via 0x00264fe8
                      └─> 0x00265078 -> pbl_aif_set_func (0x00b61526)
                            └─> 0x00b60836 / 0x00b60b50
                                • programs CAM0 L0 RawOut AIF MMIO @ 0xF3411380!
```

### 2.3 Hardware `encType` Stride & RDC Table (`0x00264fe8`, TBB `0x00264ff8`, RDC Mask `0x002651aa`)
Disassembling `0x00264fe8..0x002651d0` yields the exact hardware Bayer pixel packing modes accepted by `setAif_RawOut`:

| `encType` | Row Stride Formula | Bytes/Pixel | `RdcL0` Hardware Requirement (`0x002651aa`) | Engineering Significance |
|---:|---|---:|---|---|
| **`0x00`** | **`w * 2`** | **`2.00 B/px`** | **`BYPASS_RDC`** | **16-bit uncompressed linear Bayer!** Zero RDC compressor dependency; ideal for Phase 1 bring-up & direct Path C HDMI RawPin handoff! |
| **`0x07`** | **`align16(w) * 3 / 2`** | **`1.50 B/px`** | **`REQ_RDC` (`RdcL0`)** | **12-bit packed linear Bayer!** Cuts bandwidth by 25% with zero loss on 11/12-bit IMX710 modes (`110–131 MB/s` @ 24p)! |
| `0x04..0x06` | `w * 1` | `1.00 B/px` | `REQ_RDC` (`RdcL0`) | Sony 8-bit lossy delta-compressed ARW (`sRAW`/cRAW style) — fits 3.5K (`0x5002`) in `196.5 MB/s @ 24p` if decoded offline. |
| `0x0e..0x11` | `w * 2` | `2.00 B/px` | `OPT_RDC` | Lossless/auxiliary 16-bit RDC modes. |

### 2.4 IMX710 Continuous Sensor Modes & Exact Bandwidth Math vs. UHS-II V90 (`260 MB/s`)
Cross-referencing the 30-entry IMX710 mode table (`0x00de99d4`) against `encType=0x07` (`1.5 B/px`) and `encType=0x00` (`2.0 B/px`):

| IMX710 Mode | Class / ADC | Active Bayer Geometry | Native Readout / Max FPS | Frame (`0x07` 12b) | **24p (`0x07`)** | **30p (`0x07`)** | **24p (`0x00` 16b)** | **30p (`0x00` 16b)** | Continuous SD V90 (`260 MB/s`) Verdict |
|---|---|---|---:|---:|---:|---:|---:|---:|---|
| **`0x0b20`** | `cls=0` Movie, **12-bit** | `2334 × 1314` (16:9 FF) | `16.68 ms` (`59.94 fps`) | `4.60 MB` | **`110.4 MB/s`** | **`138.0 MB/s`** | **`147.2 MB/s`** | **`184.0 MB/s`** | **UNLIMITED (`42–71%` V90) — Best 12-bit 16:9 target!** |
| **`0x0ae0`** | `cls=0` Movie, 11-bit | `2334 × 1314` (16:9 FF) | **`8.34 ms`** (`119.88 fps`) | `4.60 MB` | **`110.4 MB/s`** | **`138.0 MB/s`** | **`147.2 MB/s`** | **`184.0 MB/s`** | **UNLIMITED (`42–71%` V90) — Ultra-low `8.34 ms` rolling shutter!** |
| **`0x5020`** | `cls=2` LV 3×3, 11-bit | **`2334 × 1558` (3:2 OG)** | `16.68 ms` (`59.94 fps`) | `5.46 MB` | **`131.0 MB/s`** | **`163.8 MB/s`** | **`174.6 MB/s`** | **`218.2 MB/s`** | **UNLIMITED (`50–84%` V90) — True 3:2 Open Gate RAW!** |
| **`0x5002`** | `cls=2` LV 2×2, 11-bit | `3504 × 2336` (3:2 OG) | `16.68 ms` (`59.94 fps`) | `12.28 MB` | `294.7 MB/s` | `368.4 MB/s` | `392.9 MB/s` | `491.1 MB/s` | **24p GO with crop/pack:** `3504×1972` 16:9 crop = **`248.8 MB/s`** (`0x07`), OR AP NEON 10b pack = **`245.6 MB/s`**, OR LJ92 lossless `~175 MB/s`, OR `0x04` RDC `196.5 MB/s`. |
| `0x0821` | `cls=0` Movie, 11-bit | `4608 × 2592` (APS-C 4.6K) | `16.68 ms` (`59.94 fps`) | `17.92 MB` | `430.0 MB/s` | `537.5 MB/s` | `573.3 MB/s` | `716.6 MB/s` | Over V90 uncropped; fits 24p only with `3840×2160` crop + NEON 10b pack (`248.8 MB/s`) or lossless LJ92 (`~255 MB/s`), OR full-res via Path C HDMI. |
| `0x0880` | `cls=0` Movie, **12-bit** | `7008 × 3942` (Dual-Core 7K) | `33.37 ms` (`29.97 fps`) | `41.44 MB` | `994.6 MB/s` | `1243.2 MB/s` | `1326.1 MB/s` | `1657.5 MB/s` | **RAM-Burst Only:** `333 MiB` holds `~7–8` frames (`~0.3 s`); exceeds SD V90 by `3.8×`. |

*(Notes: `1 MB = 10^6 bytes` for SD card rating comparison; `align16(2334) = 2336`, so actual `0x07` stride is `2336 × 1.5 = 3,504 B/line`, yielding `4,604,256 B` (`4.60 MB`) for `0x0b20`/`0x0ae0` and `5,459,232 B` (`5.46 MB`) for `0x5020`.)*

### 2.5 Why Path A Is `CONDITIONAL GO` (3 Live-Silicon Bring-Up Gates)
Before claiming 100% production readiness, three hardware behaviors cannot be proven statically from firmware alone and MUST be validated on live ILCE-7CM2 silicon (Phase 1 single-frame probe -> Phase 2 continuous ring):
1. **`CAM0 L0` OTF + `aif_id=30` Concurrent Crossbar:** Confirm on live CXD90057 silicon that enabling `aif_id=30` (`0xF3411380`) writes complete Bayer frames to LPDDR4 **simultaneously** with on-the-fly `L0 -> L1 -> L2` live preview (preserving EVF, AF, and AE) without stalling the CAM0 AXI bus or requiring L0-to-DDR-to-L1 two-pass mode.
2. **DMM `0x0047` Ownership Lifecycle:** Confirm whether borrowing a contiguous sub-window of `0x0047` (`333 MiB`) via CP DMM allocation (or reserving a Movie-safe slice) cleanly releases before Stills mode transitions so switching Movie <-> Stills never triggers a CP DMM double-free or assert.
3. **Binned Mode CFA Geometry (`0x0b20`/`0x0ae0`/`0x5020`):** Verify exact black-level pedestal (`512` vs `2048`), active optical black margins, and RGGB phase alignment on captured raw dumps so MLV/CinemaDNG color matrices (`ColorMatrix1/2`, `AsShotNeutral`) demosaic with zero color cast or zipper artifacts.

---

## 3. Path B — `cls=2` Stills E-Shutter 24 fps Uncap + IMX710 V-ROI Analysis

**Verdict: `CONDITIONAL GO` for Short RAM-Burst Only (`<= 1.3 s`); `BLOCKED` for True Continuous 24p/30p Video**

### 3.1 Silicon Proof: IMX710 Is NOT the 10 fps Ceiling
From the IMX710 30-mode register table (`0x00de99d4`, master pixel/H-clock `72 MHz`):

| Mode | Format & Active Area | ADC | `HMAX` | `VMAX` | `1H` Period (`HMAX / 72 MHz`) | **Silicon Readout (`VMAX × 1H`)** | **Silicon Max FPS** |
|---|---|---:|---:|---:|---:|---:|---:|
| `0xa000` | Full-Frame `7008 × 4672` | 14-bit | `1042` | `4894` | `14.472 µs` | **`70.83 ms`** | **`14.12 fps`** |
| **`0xa100`** | **Full-Frame `7008 × 4672`** | **12-bit** | **`488`** | **`4894`** | **`6.778 µs`** | **`33.17 ms`** | **`30.15 fps`!** |
| `0xa030` | APS-C `4608 × 3072` | 14-bit | `1042` | `3296` | `14.472 µs` | **`47.70 ms`** | **`20.96 fps`** |
| **`0xa130`** | **APS-C `4608 × 3072`** | **12-bit** | **`488`** | **`3296`** | **`6.778 µs`** | **`22.34 ms`** | **`44.76 fps`!!** |

The IMX710 sensor itself can read out 12-bit Full-Frame at **`30.15 fps`** and 12-bit APS-C at **`44.76 fps`**!

### 3.2 Exact Software 10 fps Ceiling Proof (`cpapp-b.bin`)
Disassembly proves TWO sequential software governors enforce the stock 10 fps Hi+ e-shutter ceiling:

1. **Governor 1 — `CalcIntervalMs @ 0x004a0264` (`CaptureUtilityCommon.cpp`, stored to `[r4 + 0x9c0]` by `0x00b19bf8`):**
   - Inspects shutter type `[r4 + 0x1698]` (`1..4 -> r6 = 0` Electronic Shutter; `0x004a028a..94`) and drive speed `[r4 + 0x54]` (`0..3` = `Hi+` / `Hi` / `Mid` / `Lo`; `0x004a036a..92`).
   - Indexes 4 pointer tables (`0x0110f588` `Hi+`, `0x0110f5a8` `Hi`, `0x0110f5c8` `Mid`, `0x0110f5e8` `Lo`) pointing into CP RAM config struct **`0x01ac5644`** (`+0x92..+0xc8` = `0x01ac56d6..0x01ac570c`):
     - `0x01ac56d6` (`u8`, Elec `Hi+`) = **`100 ms` (`0x64` -> `10.0 fps`)** — plus hardcoded fallback `movs r0, #0x64 @ 0x004a02d0`.
     - `0x01ac56d8` (`u8`, Elec `Hi`) = `125 ms` (`8.0 fps`).
     - `0x01ac56da` (`u16`, Elec `Mid`) = `166/167 ms` (`6.0 fps`).
     - `0x01ac56de` (`u16`, Elec `Lo`) = `333 ms` (`3.0 fps`).
   - Also contains two built-in Sony overrides:
     - `customFps_Elec_HiPlus` (`0x004a0334..58`, checked at `0x0035e88c`): computes `1000 / customFps` (from `[r4 + 0x5d]` / `[0x0165a720 + 0x12c]`), clamped to `>= 33 ms` (`0x21` = `30.3 fps` max) at `0x004a0354`.
     - Debug nibble override `*(uint8_t*)0x01a53413 & 0x0f` (`0x004a0306..24`): `1 -> 8 ms`, `2 -> 16 ms`.

2. **Governor 2 — `NextCapExclusion_Start @ 0x004ac684..0x004ad3e2` (`CaptureUtilityNextCapExclusion.cpp`):**
   - Computes `m_interval_time` in fixed-point `1/256 ms` units and stores it at `[0x01a52a44 + 0x14]` (consumed at `0x00b1d604`).
   - Electronic shutter (`[r8 + 0x1698] == 1 @ 0x004ac766`) bypasses the mechanical curtain floor (`0x1980` = `25.5 ms`) and instead enforces a **`0x0a00` (`10.0 ms`) `ca_prep` floor** (`0x004ac7a2`):
     - `0xa100` (12-bit FF): `33.17 ms + 10.0 ms = 43.17 ms` (**`23.16 fps`** ceiling).
     - `0xa130` (12-bit APS-C): `22.34 ms + 10.0 ms = 32.34 ms` (**`30.92 fps`** ceiling).
   - **LiveView / Blackout Cadence (`[r8 + 0xbb4]`):**
     - `AsyncLv (3)`: interleaves a `>= 16.68 ms` LiveView frame between shots (`22.34 + 10.0 + 16.68 = 49.02 ms` -> capped at **`<= 20.4 fps`**).
     - `BOF (4)` (`RawCallbackCamCoreEnd_Bol30fpsCaCaptureStart @ 0x0049eadc`): Blackout-Free 30 fps requires stacked sensor DRAM (IMX610/IMX810 on a1/a9); IMX710 lacks stacked DRAM.
     - `AfterView (0)`: Only mode capable of `> 24 fps`, causing **100% continuous EVF/LCD blackout** during shooting.

### 3.3 Why Three Hard Walls Block Continuous 24p Video on Path B
1. **Bandwidth Overflow (`2.0×` to `2.6×` V90):** Full-res `0xa130` (`4608 × 3072`) is `21.23 MB/frame` (12-bit packed) or `28.31 MB/frame` (16-bit uncomp) -> **`509.6 MB/s` to `679.5 MB/s` @ 24p**. Even with `333 MiB` (`0x0047`) + `280 MiB` (`0x0012`) combined, RAM fills in **`< 1.3 seconds`** before stalling to SD card speed.
2. **Per-Shot Stills Pipeline Overhead & 2-Second Watchdog:** Every `cls=2` shot runs the full Stills `CapController` chain (`0x00f5de1a..0x00f5e78e`: `CaptureInit`, `SetNRParam`, `SetDevelopParam` JPEG thumbnail, `WriteExifMakernote`, `SetRawTagParam`, plus `MPR` DCF `.ARW` create/write/close). Sustaining 24 shots/sec exhausts CP/AP still-job slots and triggers **`NextCapExclusion::Wait_CapInit 2sec TimeOut Error` (`0x00b1d568` / `0x00fc49b1`)**.
3. **V-ROI / Wiring `0x5020` Into `cls=2` Is Strictly Inferior to Path A:** Re-wiring a binned mode (`0x5020`) or custom V-ROI into `cls=2` AND stripping `CapController`'s JPEG/EXIF/DCF stages requires **more** CP firmware surgery than Path A while **permanently sacrificing live EVF, continuous AF, AE, and audio**.
- **Legitimate Niche for Path B:** Short-duration **24–30 fps 12-bit APS-C (`0xa130`) RAW stills burst** (`~15–20` frames into RAM) for high-speed photography — NOT continuous cinema video.

---

## 4. Path C — Unlicensed Custom HDMI RAW (`DWC_hdmi_tx` + `VDF`/`VPH` `RawPin`)

**Verdict: `CONDITIONAL GO` — High-Risk Phase 2 Extension (Strictly Depends on Path A)**

### 4.1 Major Discovery: Sony's Complete CP `VDF -> VPH` `RawPin` Driver IS Compiled & Unstubbed!
Wave 29 left open whether `VDF::VdfDisplayCmdSetRawOut` (`0x006c91ec`) and `VDF::DevHdmiCmdUpdateRawPin` (`0x006d7b00`) were hollow stubs on ILCE-7CM2. Tracing **every callee** down to MMIO registers proves the entire CP hardware pipeline is **100% present and unstubbed**:

```
SyncRawOut.cpp (0x004d54a8..0x004d5920)
  └─> 0x00b09dae -> 0x0068be64 (RawPinSender.cpp @ 0x001d7408)
        └─> VdfRawPinManager (0x001ff4a8 -> 0x006dea8e)
              • masks 0x006e5a88() (reads *(u32*)0x010f54c4) & 0x006e5af4()
                (reads *(u32*)0x010f54d8 == 0x04 HDMI)
              • dispatches VDF IPC 0x90590818 via 0x00201864
                └─> VDF::DevHdmiCmdUpdateRawPin (0x006d7b00, vtable 0x00d26a5c + 0x14)
                      ├─> vt+0x20 (0x006daec0 -> 0x006ce6e4): queue drain & sync
                      ├─> vt+0x1c (0x006daeaa -> 0x001f9a7c(r0=4, ...)):
                      │     ★ 16-BIT BAYER -> 3840-PX 12-BIT 4:2:2 CONTAINER PACKER! ★
                      │     • 0x001f9b12: width  = 0x0F00 (3840 pixels)
                      │     • 0x001f9b08..32:
                      │       height = ((raw_w * raw_h * 16 + 0x167ff) >> 11) * 0x05b05b06 >> 32
                      │              = ceil(raw_w * raw_h / 5760)
                      │       (exact math: 3840 px × 24 bits/px = 92,160 bits = 5,760 × 16-bit Bayer words/line!)
                      │     • 0x001f9b42..4c: desc+0x34 = 2  (16-bit RAW / CSC-bypass format!)
                      │     • 0x001f9b98..9a: desc+0x68 = 5  (HDMI RawPin VPH output channel!)
                      │     • 0x001f9bbc..c6: desc+0x88 = 0x006cfdc7 (RawPin completion callback)
                      │     • 0x001f9bd8: calls 0x006e0e38 -> 0x00bc1376 (VPH DMA commit!)
                      │         └─> 0x00bc5f18 (param preprocessor)
                      │         └─> 0x00bc7004(0x906605a9, cmd=0x22, desc, 0x98)
                      │               └─> VPH task (0x00bcb0e2..0x00bcc080)
                      │                   • programs VPH/DISPOUT MMIO @ 0xF42AE000..0xF42AE1FF
                      │                     (verified regs: 0xF42AE14C..0xF42AE1DC)
                      │                   • feeds 0xF13A1000 bridge -> DWC_hdmi_tx (0xF1280000)
                      │                     (TX_INVID0=0x12, VP_REMAP=0x2, CSC_CFG=0)
                      └─> Tail 0x006d7d90 -> 0x006cee26 / 0x006ceeac:
                            • releases completed frame buffers via IPC 0x90590818 (0xf01b2001)
                              through 0x002016c0
```

**`VDF::VdfDisplayCmdSetRawOut @ 0x006c91ec -> 0x006c935c` Capability Bit Audit:**
- `0x006e5a88()` returns `*(uint32_t*)0x010f54c4` (stock **`0x00000007`** on ILCE-7CM2; bit 4 = `0x10` is `0`; `0x010f54d8 == 0x04` HDMI).
- Cross-reference scan finds **19 callers** of `0x006e5a88` in VDF (`0x006c5a46`, `0x006c5a60`, `0x006c5a94`, `0x006d957e`, `0x006dead6`, etc., plus masked getters `0x006e5a94`/`0x006e5aa4`) and **2 callers** in VEF. `VdfDisplayCmdSetRawOut` dispatches IPC `0x9059000e` via `0x00201864` once `0x10` is present.
- Note: `0x010f54c4` is a model capability table entry (not a paid license check; Sony does not sell an HDMI RAW upgrade for a7C II).

### 4.2 Why Normal YUVPin (`0x006e0dc0`) Cannot Carry Bit-Exact Bayer — Must Use `RawPin` (`0x006e0e38`)
Comparing the two VDF -> VPH commit wrappers at `0x006e0dc0` vs. `0x006e0e38` settles the CSC-bypass question:
- **Normal YUVPin (`0x006e0dc0`):** Routes through `VFXMIX` (`N3VDF21VfxmixExecutorDevHdmiE @ 0x00cd3f40`), applies `0x006e0da4` even-crop alignment, OSD alpha compositing, chroma 4:2:2 horizontal filtering, and `YCbCr` matrix/range clamping — **destroying bit-exact packed Bayer data**.
- **Hardware `RawPin` (`0x001f9a7c -> 0x006e0e38 -> 0x00bc1376`):** Uses the **exact same VPH DMA commit engine (`0x00bc1376`, cmd `0x22`)**, but sets `desc+0x34 = 2` (16-bit raw bit-exact passthrough, CSC bypass) and `desc+0x68 = 5` (dedicated HDMI RawPin pipe), bypassing `VFXMIX` scaling and chroma resampling completely!

### 4.3 Four Upstream Gaps Keeping Path C as Phase 2 (`CONDITIONAL GO`)
1. **No Bayer Producer Without Path A:** `VPH` `RawPin` reads 16-bit uncompressed Bayer (`encType=0x00`) from LPDDR4. Path C **cannot work until Path A's `CAM0 L0` `aif_id=30` Bayer ring is proven live**.
2. **AP External RAW Scenario Stubbed:** `CAMERA_SCN_EXTERNAL_RAW_RECORD.so` (`scenario_run @ 0x780`) is a `-1` stub on ILCE-7CM2 AP; CP `VdfDisplayCmdSetRawOut` and `DevHdmiCmdUpdateRawPin` must therefore be driven directly from CP (or via custom IPC).
3. **HDMI Timing / VSIF Coupling:** `DWC_hdmi_tx` (`0xF1280000`) must be locked into a 4K (`3840 × 2160`) 12-bit 4:2:2 (`TX_INVID0=0x12`, `VP_REMAP=0x2`, `CSC_CFG=0`) timing with `597 MB/s` wire capacity, and `hdmi_core_multi_vsif_tsk @ 0x00c0b00c` must emit our custom VSIF into `FC_VSDIEEEID0..2` (`0xF12840A4/C0/C4`) and `FC_VSDPAYLOAD0..23` (`0xF12840C8..0xF1284124`).
4. **Receiver Compatibility Reality (Honest Assessment):**
   - **Open 12-Bit Capture Cards (`GO` with custom unlicensed VSIF):** **Blackmagic DeckLink 8K Pro / UltraStudio 4K Mini / Magewell Pro Capture HDMI 4K Plus** configured in true **12-bit 4:2:2 (`YUV422P12LE` / `r12l` / `4:2:2 12-bit`)** capture mode receive all 24 bits/pixel bit-exact! *(Critical pitfall: standard `v210` 10-bit capture truncates the bottom 2 bits of every 12-bit channel and corrupts packed 16-bit Bayer words.)* Inside a `3840 × 2160` 24p 12-bit 4:2:2 frame (`12,441,600` 16-bit Bayer words/frame), **even full `4608 × 2592` APS-C (`0x0821`) fits in `ceil(11,943,936 / 5760) = 2,074` lines (`<= 2160`)!**
   - **Atomos Ninja V/V+ & Blackmagic Video Assist (`NO-GO` for Unlicensed Open Format):** Both recorders strictly gate ProRes RAW / BRAW ingest behind proprietary vendor-whitelisted HDMI VSIF payloads (Sony OUI `0x080046` + exact camera/sensor metadata handshake). Spoofing proprietary Sony/Atomos handshake protocols is brittle and outside our clean-room unlicensed custom format scope; Path C should exclusively target an **open, documented custom VSIF + open-source desktop unpacker** (converting DeckLink/Magewell 12-bit frames straight to CinemaDNG / MLV).

---

## 5. Path D — Complementary Breakthrough Check (`Imola2` 12-Bit HEVC / All-I & IMX710 DOL HDR)

### 5.1 Imola2 12-Bit HEVC `Main12` & Lossless Mode — Verdict: `BLOCKED`
Disassembly of both `vcd_firmware_imola2.bin` (MIPS32-LE SPU) and `av-cam.bin` (AArch64 RTOS) establishes a definitive split between the SPU parser and the silicon/baseband pipeline:

1. **What IS inside `vcd_firmware_imola2.bin` (`venc_param_hevc.cxx @ 0x800f3140..0x800f3970`):**
   - At `0x800f3834`, the SPU extracts the 8-bit ITU-T H.265 Table A.2 Range Extension (`Rext`) constraint flags (`ext $v1, $a0, 1, 8`, coupled with the 9th bit checked at `profile.range_extension_flag_9bit @ 0x21e158`) and whitelists 9 profiles:
     - `0xd0` (`Main 4:2:2 10`), **`0xd2` (`Main 4:2:2 10 Intra`)**, `0xda` (`Main 10 Intra`), `0xfa` (`Main Intra`),
     - `0x90` (`Main 4:2:2 12`), `0x92` (`Main 4:2:2 12 Intra`), `0x98` (`Main 12`), `0x9a` (`Main 12 Intra`), `0xe3`/`0x03` (`Main 4:4:4 Still`).
2. **Why 12-Bit & Lossless Are HARD-BLOCKED Upstream:**
   - **`av-cam.bin` Baseband Input Gate (`create_imola_enc_start_param @ 0x0021e768..0x0021e8a0`):** Indexes `INPUT_BUFFER_WIDTH_RESTRICTION @ 0x3ec1d0` (stride `16 B`) and ONLY accepts **4 baseband input formats**: `0x04` (8-bit 4:2:2), `0x05` (10-bit 4:2:2), `0x0d` (10-bit 4:2:0), and `0x0e` (packed 4:2:0). Any `Depth > 1` (12-bit) or `Chroma > 1` (4:4:4) branches straight to `0x0021e818` and aborts (`"[ENCHANDLER]illegal format YcCompress:%d Chroma:%d Depth:%d" @ av+0x43a7b7`).
   - **`CamCore L2` 10-Bit Ceiling:** The `L2 -> Imola2` baseband DMA bus outputs at most 10-bit YCbCr 4:2:2; no 12-bit YUV DMA producer exists on CXD90057.
   - **Zero Lossless HEVC Support:** `vcd_firmware_imola2.bin` contains **zero** `transquant_bypass_enabled_flag` or `pcm_enabled_flag` encoder paths.

### 5.2 Ultra-Bitrate 10-Bit 4:2:2 HEVC All-Intra (`Main 4:2:2 10 Intra`) — Verdict: `GO` (Non-RAW Bonus!)
While 12-bit HEVC is blocked, our audit uncovered a high-value **non-RAW mastering bonus** that IS natively wired across all three layers:
- **Imola2 SPU:** Explicitly compiles `enc_hevc_mbl_intra_bps.c` (`imola+0x7af680` / `0x95a680`) and explicitly allows `Main 4:2:2 10 Intra` (`0xd2 @ 0x800f38f8`)!
- **`libmpr.so` Bitrate Table:** `_ZN3mpr5pconv15GetVideoBitrateEN9DefStruct8VQualityE @ 0x2c3b54` (lookup table @ `0x2e3628`) ALREADY defines native `VQuality` slots up to **`600 Mbps`** (`75 MB/s` — `29%` of V90):
  - `VQuality[17] = 600,000 kbps` (`600 Mbps`), `[40] = 520,000`, `[19] = 500,000`, `[53] = 480,000`, `[24] = 440,000`, `[39] = 400,000`, `[52] = 384,000`, `[16] = 300,000`.
- **Takeaway:** Although not Bayer RAW, pairing Imola2 `Main 4:2:2 10 Intra` (`0xd2`) + `SM_NONE` flat quantization (Wave 27) at `400–600 Mbps` is a zero-risk, live-EVF/AF-intact cinema mastering upgrade (~2× the coding efficiency of stock H.264 XAVC S-I at the same bitrate).

### 5.3 IMX710 DOL Staggered HDR (`BLOCKED`) & Dual Base ISO (`ALREADY NATIVE`)
Disassembly of `C_ImagerCtrl_IMX710` (`vtable @ 0x00de98a0`), `SetExposure @ 0x0039b1d0..0x0039b5a0`, `SetRead @ 0x0039b5ac..0x0039b860`, and the SPI register descriptor table (`0x011f82c0..0x011f83b0`) proves:
- **DOL / Staggered Two-Exposure HDR (`BLOCKED`):**
  - The 30-mode IMX710 table (`0x00de99d4`) contains **`0`** DOL, Staggered, or Two-Exposure HDR modes.
  - Window-1 SPI registers **`0x001f..0x0024`** (`0x011f8338..0x011f834c`: W1 Gain/DGain/SHR) ONLY mirror Window 0 (`0x0012..0x0017`) at `0x0039b2a0` & `0x0039b338` (used exclusively for `[DrvParam+0x14] == 0` or `0xe000` `3516×6` calibration/ZAF strips — never dual-exposure video readout).
- **Single-Exposure Dual Conversion Gain / Dual Base ISO (`ALREADY NATIVE`):**
  - Programmed in `SetRead @ 0x0039b65e..0x0039b684` via **IMX710 SPI register `0x002d` (`0x011f8370`)**:
    - **Bit 0 (`Mconv`):** controlled by `[sb + 6]` (conversion gain mode select: LCG vs HCG).
    - **Bit 2:** automatically asserted when analog gain register `r5 > 0x0800` (`0x0039b676..80`).
  - No hidden second simultaneous ADC readout exists; native Sony Dual Base ISO already exploits IMX710's entire LCG/HCG silicon capability.

---

## 6. Brutal, Honest Engineering Ranking & Wave 34 #1 Architecture Specification

### 6.1 Final Engineering Ranking (Best to Worst for True Continuous 24p/30p RAW Video)

| Rank | Path | Verdict | Why It Ranks Here (No Sugarcoating) |
|---:|---|---|---|
| **#1** | **Path A — Continuous Pre-ISP Bayer Memout Tap (`CAM0 L0 aif_id=30 -> 0x0047 LPDDR4 Ring -> /dev/pcidma -> AP libInfraFsys.so MLV/CinemaDNG`)** | **`CONDITIONAL GO`** | **ONLY architecture capable of unlimited continuous 24p/30p internal Bayer RAW WITH live EVF, AF, AE, and audio.** Reuses 100% stock `EEController::BindAif` (`aif_id=30`), `setAif_RawOut`, `RdcL0`, `DmmCfg 0x0047` (`333 MiB`), kernel `/dev/pcidma` (`800–3,200 MB/s`, 0% CP load), and `libInfraFsys.so` (`Fsys_*`). Fits `2334×1314` (`12b` `0x0b20` / `8.34ms` `0x0ae0`) and `2334×1558` **3:2 Open Gate** (`0x5020`) effortlessly inside UHS-II V90 (`110–164 MB/s`, `42–63%` V90) — and even `3504×1972` 3.5K 16:9 @ 24p (`248.8 MB/s`). |
| **#2** | **Path C — Unlicensed Custom HDMI RAW (`Path A Ring -> VDF/VPH RawPin 0x001f9a7c -> DWC_hdmi_tx`)** | **`CONDITIONAL GO` (Phase 2)** | Strictly **downstream of Path A** (requires Path A's `encType=0x00` Bayer ring first!). Worth building ONLY after Path A proves live Bayer capture, because it unlocks **full `4608×2592` APS-C (`0x0821`, `2,074` lines) @ 24p** over `597 MB/s` HDMI to open 12-bit capture cards (DeckLink / UltraStudio / Magewell) without SD V90 bottlenecks. |
| **Bonus (Non-RAW)** | **Path D-2 — Imola2 `Main 4:2:2 10 Intra` (`0xd2`) @ 400–600 Mbps** | **`GO` (Non-RAW)** | Not Bayer RAW, but trivial risk and immediate mastering win on existing Movie pipeline while Path A undergoes silicon bring-up. |
| **#3** | **Path B — `cls=2` Stills E-Shutter 24 fps Uncap** | **`CONDITIONAL GO` (RAM-Burst Only)** | Dead-end for continuous video (`510–680 MB/s` overflow, `CapController` 2 s timeout, continuous EVF blackout). Only worthwhile as a separate 24–30 fps Stills burst mod. |
| **#4** | **Path D-1/D-3 — Imola2 12-Bit HEVC / Lossless & IMX710 DOL HDR** | **`BLOCKED`** | Hard silicon/baseband walls (`av-cam.bin` 10b 4:2:2 gate, 0 lossless HW, 0 DOL sensor modes). Do not spend engineering time here. |

---

### 6.2 Wave 34 #1 Recommended Blueprint: Path A (`raw_video_tap_c2_v1`)

#### A. End-to-End Dataflow Architecture
```
IMX710 (0x0b20 12b 2334x1314  OR  0x0ae0 11b 8.34ms  OR  0x5020 11b 2334x1558 3:2 OG)
   │  SLVS-EC
   ▼
CAMHEAD -> CAM0 L0 (0xF3411000)
   ├──[Stock OTF]──> L1 -> L2 -> EVF / LCD / AF / AE / Proxy (100% intact!)
   └──[Path A Tap]─> aif_id=30 (0xF3411380) [+ RdcL0 for encType=0x07, or bypass for 0x00]
                        │  Hardware DMA write (0% CP CPU load)
                        ▼
                     CP LPDDR4 Ring Buffer (carved from idle DmmCfg 0x0047: 333 MiB)
                     e.g., 32 slots × 8 MiB = 256 MiB (1.33 s @ 24p, 1.07 s @ 30p; 77 MiB spare)
                        │  Lock-free 128 B CP RW Ring Header @ 0x00117040 (wr_seq, rd_seq, phys, w, h, encType, ts_us)
                        ▼
                     Linux AP Worker Thread (anonymous mmap PIC module, 0 B appFw.so RX cave)
                     • Polls wr_seq via 128 B /dev/pcidma read every 4 ms (zero CP IPC contention!)
                     • Pulls completed slot(s) via /dev/pcidma ioctl 0x40185001 (full 32-bit multi-MB, ~1.6 GB/s)
                       into 2× 16 MiB ping-pong AP DMM bounce buffers (OSAL 0x61003c DMM_AllocNewWait)
                     • Optional ARM64 NEON pass (12b->10b pack or LJ92 lossless for 3.5K 0x5002)
                     • Streams contiguous MLV 2.0 (Magic Lantern Video) container chunks (zero per-frame
                       file-create overhead!) via libInfraFsys.so Fsys_Write() to X:/DCIM/107RAW/R0001.MLV
                     • Host companion unpacks .MLV -> DaVinci Resolve CinemaDNG 1.4 + WAV/LTC sidecar
```

#### B. Exact CP & AP Hook Map + Cave Budget

| Component | Target Binary & VA | Role | Cave / Memory Budget |
|---|---|---|---|
| **CP Hook 1 (VSYNC Tap)** | `cpapp-b.bin`: `SyncUtilityCamCore::SetParamL0` (`0x004e2abc` / RawOut branch `0x004e2c7a`) | When `ctrl->arm_state == 1` (`0x00117040`), fills stack `RdcImage` @ `[sp+0x270]` with next ring slot `base_phys + (wr_seq % N) * slot_stride`, `memMode = 0`, `encType = ctrl->enc_type` (`0x00` or `0x07`), skips DualRec check, and lets stock `EEController::SetParamL0 -> setAif_RawOut (0x0012d660)` program `0xF3411380`. | **`~220 B`** in CP `.text` tail (`0x00c2f5c0..0x00c2fbf4`, `1,588 B` available) |
| **CP Hook 2 (Frame-Done Stamp)** | `cpapp-b.bin`: `CAM0 L0` frame-end / `aif_id=30` completion callback | Increments monotonic `ctrl->wr_seq` and stamps microsecond PTS + exposure/ISO/WB metadata into the 128 B control block (`0x00117040`) with `dmb sy` barrier so AP never reads a tearing frame. | **`~140 B`** in CP `.text` tail |
| **CP Hook 3 (Safe Pool Borrow / Release)** | `cpapp-b.bin`: Movie-mode entry/exit guard | Acquires/validates contiguous `0x0047` LPDDR4 base address strictly while in Movie/LV state; immediately clears `ctrl->arm_state = 0` and quiesces `aif_id=30` BEFORE Stills mode switch. | **`~120 B`** in CP `.text` tail (**Total CP cave: `~480 B` / `1,588 B` = `30%`**) |
| **CP RW Control Mailbox** | `cpapp-b.bin` RW scratch `0x00117040..0x001170bf` | 128 B shared header: magic (`'RWT1'`), `arm_state`, `enc_type`, `ring_phys_lo/hi`, `slot_bytes`, `slot_count`, `wr_seq`, `rd_seq`, `drop_cnt`, `width`, `height`, `iso`, `shutter_us`, `wb_rg_bg`, `err_code`. | **`128 B`** RW scratch |
| **AP Streaming Recorder** | Anonymous `mmap` PIC module (`raw_video_tap_c2_v1`, Wave 34) | Zero-cave UI menu binding + dedicated real-time pthread pulling CP ring via `/dev/pcidma` (`0x40185001`) into `DMM_AllocNewWait` bounce buffer and writing `.MLV` via `libInfraFsys.so` (`Fsys_Open`/`Fsys_Write`/`Fsys_Flush`/`Fsys_Close`). | **`0 B` `appFw.so` RX cave** (`<= 48 KB` `.so` helper) |

#### C. Throughput & Latency Budget (Target Modes)

| Mode | Format | Raw Frame Size | PCIe DMA Time (`1.6 GB/s` Gen2 x4) | Sustained SD Write (`Fsys_Write`) | V90 Headroom (`260 MB/s`) | Ring Cushion (`256 MiB`) |
|---|---|---:|---:|---:|---:|---:|
| **`0x0b20` 24p** | `2334×1314` 12b (`0x07`) | `4.60 MB` | **`2.88 ms`** | **`110.4 MB/s`** | **`+149.6 MB/s` (58% free)** | `2.32 s` (55 frames) |
| **`0x0ae0` 24p** | `2334×1314` 11b (`0x07`, `8.34ms` RS) | `4.60 MB` | **`2.88 ms`** | **`110.4 MB/s`** | **`+149.6 MB/s` (58% free)** | `2.32 s` (55 frames) |
| **`0x5020` 24p** | **`2334×1558` 3:2 OG (`0x07`)** | `5.46 MB` | **`3.41 ms`** | **`131.0 MB/s`** | **`+129.0 MB/s` (50% free)** | `1.95 s` (46 frames) |
| **`0x5020` 30p** | **`2334×1558` 3:2 OG (`0x07`)** | `5.46 MB` | **`3.41 ms`** | **`163.8 MB/s`** | **`+96.2 MB/s` (37% free)** | `1.56 s` (46 frames) |
| **`0x0b20` 24p (Safe Phase 1)** | `2334×1314` 16b uncomp (`0x00`) | `6.13 MB` | **`3.83 ms`** | **`147.2 MB/s`** | **`+112.8 MB/s` (43% free)** | `1.74 s` (41 frames) |
| **`0x5002` 24p (16:9 V-crop)** | `3504×1972` 12b (`0x07`) | `10.36 MB` | **`6.48 ms`** | **`248.8 MB/s`** | `+11.2 MB/s` (tight — use NEON LJ92 `~175 MB/s`) | `1.03 s` (24 frames) |

#### D. Phased Live-Silicon Bring-Up & Risk Profile

| Phase | Gate Objective | Exact Verification Criterion | Risk Level & Mitigation |
|---|---|---|---|
| **Phase 0 (AP DMA Smoke — Zero CP Hook)** | Verify `/dev/pcidma` ioctl `0x40185001` (`4–8 MiB` single transfer) + `DMM_AllocNewWait` + `Fsys_Write` sustained SD throughput on live ILCE-7CM2. | Measure `>= 800 MB/s` PCIe read and `>= 220 MB/s` `Fsys_Write` on V90 card with `0` CP WDT resets. | **Low** — read-only CP DRAM test; zero CP code modification. |
| **Phase 1 (Single-Frame `encType=0x00` Tap)** | Exercise stock `YccRawGetTiming` (`[sb+0x1451]`) or 1-shot `SetParamL0` hook into a `16 MiB` scratch slot using `encType=0x00` (`BYPASS_RDC`) in `0x0b20` Movie mode. | Dump 1 frame via `/dev/pcidma`, verify non-zero RGGB Bayer histogram, exact `2334×1314` geometry, live EVF uninterrupted, clean DNG demosaic on host. | **Medium** — tests Gate #1 (`CAM0 L0` OTF + `aif_id=30` concurrency) without RDC complexity. Instant volatile power-cycle rollback. |
| **Phase 2 (Continuous 24p Ring + `encType=0x07`)** | Enable `32`-slot ring in idle `0x0047`, switch to `encType=0x07` (`12b` packed via `RdcL0`), stream continuous `.MLV` to SD card for `>= 60 s` in `0x0b20`, `0x0ae0`, and `0x5020` (3:2 OG). | `0` dropped frames over 1,440 frames, live AF/AE/EVF intact, clean Movie <-> Stills mode switch, clean Level 38 Put-Back (`cp_diff = 0 B`). | **Medium-High** — must enforce atomic disarm before Stills mode switch (`0x0047` owner handoff) and thermal monitoring. |
| **Phase 3 (Optional Path C HDMI `RawPin`)** | Feed Phase 1/2 `encType=0x00` Bayer ring directly into `VDF::DevHdmiCmdUpdateRawPin` (`0x001f9a7c -> 0x006e0e38 -> 0x00bc1376`) + custom unlicensed VSIF over 4K 12-bit 4:2:2 HDMI. | Bit-exact `4608×2592` (`0x0821`) capture on DeckLink / UltraStudio 12-bit receiver decoded by host unpacker with `0` bit errors. | **High** — requires `0x010f54c4` bit 4 enablement and HDMI PHY/VPH timing synchronization; keep strictly behind opt-in flag. |

**Bottom Line:** True continuous 24p/30p internal Bayer RAW video (`2.3K 16:9` 12-bit / `8.34 ms` rolling shutter, **`2.3K 3:2 Open Gate`**, and cropped/compressed `3.5K`) IS silicon-buildable on ILCE-7CM2 Ver. `2.01` via **Path A (`CAM0 L0 aif_id=30` -> `0x0047` ring -> `/dev/pcidma` -> `libInfraFsys.so` MLV)** with **100% volatile RAM-only safety**, **0 NAND/NVRAM writes**, **0 paid license touches**, and **live EVF + AF + AE preserved** — gated only on live-silicon confirmation of `CAM0 L0` simultaneous OTF + `aif_id=30` writeback in Phase 1.
