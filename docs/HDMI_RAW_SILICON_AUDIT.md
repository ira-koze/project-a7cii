# Wave 49 Track 49A (`w49-hdmi-raw`) — Definitive Silicon & Firmware Forensic Audit: 16-Bit ProRes RAW / BRAW Over HDMI (`didx=0x044a`)

**Target Hardware:** Sony ILCE-7CM2 (a7C II) — Sony CXD90057 / CXD90058 (BIONZ XR ARMv7-R CP RTOS + AArch64 Cortex-A53 Linux AP) + Sony IMX710 (33 MP Exmor R CMOS), Firmware Ver. `2.01`  
**Audited Binaries (SHA-256 Verified):**
- `nflasha8_unpacked/cpapp-b.bin` (`18,090,880 B`, ARMv7-R Thumb-2, **actual load base `CP_BASE = 0x00108000`**, VA `0x00108000..0x01248B80`, entry stub `e59f1004 e2811004 e1a0f001 0010800c`, SHA-256 `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428`)
- `nflasha15_unpacked/lib/appFw.so` (`99,960,744 B`, AArch64 `ET_DYN`, `PT_LOAD[0] 0x0..0x51a6cff`, `PT_LOAD[1] VA 0x51b7718..0x5f63fb8`, SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`)
- `nflasha15_unpacked/scenario/CAMERA_SCN_EXTERNAL_RAW_RECORD.so` (AArch64 `ET_DYN`, `.text` `0x670..0x788`)
- `nflasha8_unpacked/DmmCfg.bin` (`43,508 B`, SHA-256 `d3466cee62fd86d927236a2c6c37dd633f76cdc181b4ad07a9863696aab76660`)

**Policy:** 100% honest instruction-level forensics — **zero snake oil**, zero NAND/NVRAM/BKID writes, zero fabricated features.

---

## 1. Executive Verdict

| Question | Definitive Ver. `2.01` Forensic Verdict |
|---|---|
| **Is 16-Bit ProRes RAW / BRAW Over HDMI (`didx=0x044a`, `0x05ae4a10`) silicon/firmware-viable on ILCE-7CM2 Ver. `2.01`?** | **NO — HARD 6-LAYER ARCHITECTURAL NO-GO (NO `hdmi_raw_c2_v1` MODULE SHIPPED).** |
| **Is the physical micro-HDMI Type-D / Synopsys HDMI 2.0 TX PHY the blocker?** | **NO.** The Synopsys DesignWare `DWC_hdmi_tx` core (`0xF1280000`) already has compiled 12-bit 4:2:2 (`TX_INVID0=0x12`, `VP_REMAP=0x2`, `CSC_CFG=0`) register tables up to `DCI4K 60Hz YCC422 12Bit` (`17.82 Gbps`), Sony OUI `0x080046` VSIF scripting, arbitrary 24-byte `FC_VSDPAYLOAD0..23`, and EDID `support_raw` parsing. |
| **Are the low-level CP Bayer DMA (`setAif_RawOut`) and VPH `RawPin` drivers stubbed (`bx lr`)?** | **NO — they are compiled & unstubbed!** `CamCore::setAif_RawOut @ 0x0012d660` and `VDF::DevHdmiCmdUpdateRawPin @ 0x006d7b00 -> 0x001f9a7c` (3840-px 12-bit 4:2:2 Bayer packer) are genuinely compiled into `cpapp-b.bin`. |
| **Then WHY is 16-Bit ProRes RAW / BRAW Over HDMI blocked?** | **Six independent upstream/control walls kill it simultaneously:** (1) `CAMERA_SCN_EXTERNAL_RAW_RECORD.so` `scenario_run @ 0x780` is a 2-insn `mov w0, #-1; ret` stub; (2) `sequence_start_movie_recording_raw_only @ 0x03487f3c` calls compiled-out `str wzr, [x1]; ret` stubs (`0x0352d5a4`/`0x0352d5b4`) and `hdmi_init/set_resolution[_qfhd]` hardcode `raw = 6` (`NOT_SET`); (3) `PID_SET_RAW_EXTERNAL_OUTPUT` (`0x4092`) is **completely absent** from `cpapp-b.bin`'s Cetus PID table (`0x010fb604` jumps `0x4091 -> 0x4093`); (4) `VDF::VdfDisplayCmdSetRawOut @ 0x006c9376` gates on `.rodata` `*(u32*)0x010f54c4 == 0x07` (bit 4 `0x10 == 0`) **AND (NEW WAVE 49 PROOF) `DevHdmiFactory @ 0x006d98e8..0x006d9c80` never registers receiver command `0xf010` (`DevHdmiCmdSetRawOut` does not exist anywhere in `cpapp-b.bin`!)**; (5) `SyncRawOut_Enable @ 0x00b2d612` has **`0` callers and `0` pointer refs** across all `18.09 MB` (`SyncRawOut_prep/send` always exit immediately), while `DmmCfg.bin` has `0` Movie RawOut pools and IMX710 has `0` Movie RAW modes; (6) Atomos/Blackmagic ProRes RAW/BRAW ingest requires a proprietary Sony OUI `0x080046` RAW VSIF handshake absent from `DevHdmi`. |
| **Does `appFw.so` `0x044a` (`RAW Output`) dispatch a live RAW IPC to CP without touching `0x044b`?** | **NO.** Leaf `0x05ae4a10` (`0x044a`) is cleanly disjoint from `0x05af3ea8` (`0x044b`, owned by `motion_lab_c2_v1`) and has live setting `0x807` getter/setter/commit callbacks (`fn78`/`fn80`/`fn88`), **but** it is menu-disabled (`+0x50=0`), its model gate (`0x01881340 -> 0x02d464e4`) has `0` callers, its downstream `set_raw_output()` immediately overwrites `raw=6` via `hdmi_set_resolution_qfhd`, `CAMERA_SCN_EXTERNAL_RAW_RECORD.so` returns `-1`, and CP has no `PID 0x4092` handler. |
| **Are any alternative real HDMI silicon upgrades (4K 10-bit 4:2:2, Rec.2020, HLG, Clean HDMI, 12-bit) missing/unlockable?** | **NO HIDDEN GATES REMAIN.** 4K 24/25/30/50/60p **10-bit 4:2:2** (`0x0449`), **Clean HDMI** (`0x0450`), **SMPTE TC** (`0x044d`), **REC Control** (`0x044e`), and **BT.2020 / HLG HDR** (`PP10` + `DevHdmiCmdSetOutputColorimetryPolicy 0xf035` + `FC_DRM_UP`) are **ALREADY 100% STOCK-ENABLED** in Ver. `2.01`. Forcing 12-bit 4:2:2 over HDMI without a 12-bit baseband producer (CamCore L2 caps at 10-bit 4:2:2) would only zero-pad 2 LSBs (snake oil). |

---

## 2. Complete Function-by-Function Disassembly Audit (`cpapp-b.bin`, `CP_BASE = 0x00108000`)

> **Important Base Address Note:** `cpapp-b.bin` is a flat ARMv7-R binary linked at **`CP_BASE = 0x00108000`** (`VA = file_offset + 0x00108000`), proven by the 4-word entry vector at file offset `0x0`: `ldr r1, [pc, #4]; add r1, r1, #4; mov pc, r1; .word 0x0010800c`.

### 2.1 Master Function Audit Matrix

| Requested Symbol / Component | Exact Ver. `2.01` VA | Compiled? | Live/Reachable on ILCE-7CM2? | Exact Disassembly Verdict |
|---|---|---:|---:|---|
| **`SendVDF_SetRawOut`** | `0x001b94ec..0x001b9778` | YES | Called (`9` BL sites), **DEAD END** | Sends VDF msg `0x01222001` to mailbox `0x9059000e`. Most callers hardcode `on=0` (`0x1b358e`, `0x1b360a`, `0x1b38dc`, `0x1b4522`, `0x1be0b4`); dynamic callers (`0x1b29ae`, `0x1b483a`) read `0x006a3e28 -> *(u32*)(0x010efa3c+8)` (initialized `0x0`). Target `VdfDisplayCmdSetRawOut` unconditionally drops it. |
| **`N3VDF22VdfDisplayCmdSetRawOutE`** | Vtable `0x00d24918`, `exec @ 0x006c91ec -> 0x006c935c` | YES | **GATED OFF (`0x010f54c4 & 0x10 == 0`)** | Calls `0x006e5a88()` -> loads `.rodata` `*(u32*)0x010f54c4 = 0x00000007`; `tst.w r0, #0x10; beq #0x6c9400` immediately skips sending `0xf010` to `0x9059000e`. |
| **`DevHdmiCmdSetRawOut` (`0xf010` receiver)** | **ABSENT** | **NO** | **DOES NOT EXIST** | Exhaustive scan of all `18.09 MB` + all `39` classes in `DevHdmiFactory @ 0x006d98e8..0x006d9c80` proves `0xf010` exists ONLY at sender `0x006c93aa`. **No receiver class is compiled into `cpapp-b.bin`!** |
| **`SyncRawOut.cpp`** (`prep` / `send` / `Enable`) | `0x004d54a8` / `0x004d56cc` / `0x00b2d612` | YES | **UNREACHABLE DEAD CODE (`0` callers of `Enable`)** | `0x004d54a8` (caller `0x004d2c56`) exits if `*(u32*)0x01a6a0f4 == 0`; `0x004d56cc` (caller `0x004de588`) exits if `!= 2`. Sole enabler `0x00b2d612` has **`0` BL callers and `0` u32 refs** in the entire binary! |
| **`CamCore::setAif_RawOut`** | `0x0012d660..0x0012d990` (vtable `0x00d53e60+0x80`) | YES | **LIVE HW DRIVER** (no stock Movie producer) | Unstubbed. Programs `CAM0/CAM1 L0 RawOut` AIF `aif_id=30/31` (`0xF3411380`/`0xF3511380` + `RdcL0`) via `0x0077e4ca -> 0x00265078 -> pbl_aif_set_func`. Already exploited by Wave 34 `raw_video_cp_c2_v1` for internal SD `.MLV` capture. |
| **`N3VDF22DevHdmiCmdUpdateRawPinE`** | Vtable `0x00d26a5c`, `exec @ 0x006d7b00`, packer `0x001f9a7c` | YES | Registered (`cmd 0x0503`), **NO PRODUCER** | Unstubbed! `0x001f9a7c` packs 16-bit Bayer into `3840 × ceil(w*h/5760)` 12-bit 4:2:2 container (`desc+0x34=2` CSC-bypass, `desc+0x68=5` HDMI RawPin) -> `0x006e0e38 -> 0x00bc1376 -> VPH cmd 0x22` (`0xF42AE000`). Never fed because `SyncRawOut` is dead. |
| **`movRawOutputMode`** | Log descriptors `0x00430ba2`, `0x004359a2`, `0x00438024` | Metadata only | Never armed (`PID 0x4092` absent) | Registers diagnostic telemetry field names (`[I] movRawOutputMode`, `<CAM>`, `<LV>`) at struct offsets `+0x1fc` and `+0x5a0`. No AP->CP PID writes it. |
| **`b_RawOutputOn`** | Log descriptors `0x0043b8b6`, `0x0043eabc`, `0x00440754` | Metadata only | Never armed (`PID 0x4092` absent) | Registers diagnostic telemetry field `[I] b_RawOutputOn` at struct offsets `+0x5d` and `+0xc19` (between `b_IsFirstVd` and `uc_24pOn`). |
| **`PID_SET_RAW_EXTERNAL_OUTPUT` (`0x4092`)** | **ABSENT** (`0x010fb604` = `0x4091`, `0x010fb618` = `0x4093`) | **NO** | **COMPLETELY OMITTED** | Missing from the 348-entry Cetus PID table (`0x010faba0..0x010fc6d0`) and absent across all `0x010f0000..0x01120000` tables. |
| **`ConvertRawOutBit` / `ConvertRawOutbit`** | `0x0047bd38` (`5` callers) / `0x004fec80` (`1` caller `0x00b2f9b8`) | YES | Utility LUT only | Both validate `LINK_OUT_BIT < 9` against bitmask `0x1ef` and return LUT `[3, 2, 1, 0, 3, 3, 2, 1, 0]` (`0x0047bda0` / `0x004fecac`). |
| **`GetAdjRawOutOffset`** | `0x0049f860..0x0049f9e4`, `0x00b19544..0x00b195f6` | YES | Gated (`[r4+0x6198] & 2 == 0`) | Reads offset tables `0x00e76ee4` / `0x00e76ef0` (or debug override `0x01a533a4+0x50..59`) and calls `SetRawOutputFrameOffset`. Zeroes outputs whenever bit 1 of `[r4+0x6198]` is clear. |
| **`SetRawOutputFrameOffset`** | `0x0047babc..0x0047baf6` (`2` callers) | YES | Only via `GetAdjRawOutOffset` | Logs entry/exit via `0x0047a7c0` and forwards `(m_24, off_x, off_y)` to `0x00773d3a`. |
| **`VDF::VdfInputCmdSetRawMode`** | Vtable `0x00d24c48`, `exec @ 0x006ca3c6` (`cmd 0x0324`) | YES | Input-side stub/helper | Stores 1 byte via `vtable+0x354`, invokes `0x006c5640`, replies `0x1326` with `0`. Does not activate HDMI TX RawOut. |

### 2.2 Smoking-Gun Disassembly Excerpts (`cpapp-b.bin`)

#### A. `VDF::VdfDisplayCmdSetRawOut` Capability Bit Gate (`0x006c935c..0x006c9406`) & Missing `0xf010` Receiver
```asm
; cpapp-b.bin @ 0x006c9372 (called from VdfDisplayCmdSetRawOut::exec @ 0x006c91ec)
0x006c9372: bl      #0x6e5a22
0x006c9376: bl      #0x6e5a88        ; returns *(u32*)0x010f54c4 == 0x00000007 (.rodata!)
0x006c937a: tst.w   r0, #0x10        ; bit 4 (0x10) = RawOut hardware capability
0x006c937e: beq     #0x6c9400        ; ALWAYS TAKEN ON ILCE-7CM2 -> immediate no-op return!
...
0x006c93a6: strh.w  r0, [sp, #8]     ; msg_type = 0x2001
0x006c93aa: movw    r0, #0xf010      ; sub_cmd  = 0xf010 (ONLY occurrence of 0xf010 in all 18.09 MB!)
0x006c93ae: strh.w  r0, [sp, #0xa]
...
0x006c93ee: movs    r0, #0xe
0x006c93f2: movt    r0, #0x9059      ; dest mailbox = 0x9059000e (VDF DevHdmi)
0x006c93fc: bl      #0x201864        ; dispatch IPC (unreachable; AND DevHdmi has NO 0xf010 handler!)

; cpapp-b.bin @ 0x006e5a88 (VDF capability table @ 0x010f5488)
0x006e5a88: movw    r0, #0x5488
0x006e5a8c: movt    r0, #0x10f       ; r0 = 0x010f5488
0x006e5a90: ldr     r0, [r0, #0x3c]  ; *(u32*)0x010f54c4 = 0x00000007 (bit 4 == 0)
0x006e5a92: bx      lr
```
Inspecting all **39** command classes instantiated by `DevHdmiFactory @ 0x006d98e8..0x006d9c80` confirms `DevHdmi` registers: `0x0500` (`UpdateYuvPin`), `0x0502` (`TemporaryImageOsdMutePin`), `0x0503` (`UpdateRawPin`), `0xf002`, `0xf018..0xf01a`, `0xf01c`, `0xf021..0xf028`, `0xf02b`, `0xf030..0xf031`, `0xf033` (`SetTimeCode`), `0xf034`, `0xf035` (`SetOutputColorimetryPolicy`), `0xf036..0xf03c`, `0xf039` (`SetLineValidBitWidth`), `0xf03f`, `0xf042..0xf046`, `0xf048`, `0xf04a` — **`0xf010` (`DevHdmiCmdSetRawOut`) is completely absent.**

#### B. `SyncRawOut.cpp` Dead-Code State Gate (`0x004d54a8`, `0x004d56cc`, `0x00b2d612`)
```asm
; SyncRawOut_prep @ 0x004d54a8 (sole caller: 0x004d2c56)
0x004d54b2: movw    r0, #0xa0f4
0x004d54b6: movt    r0, #0x1a6       ; r0 = 0x01a6a0f4 (SyncRawOut state)
0x004d54ba: ldr     r1, [r0]
0x004d54bc: cmp     r1, #0
0x004d54be: beq.w   #0x4d5682        ; ALWAYS TAKEN -> immediate return!

; SyncRawOut_send @ 0x004d56cc (sole caller: 0x004de588)
0x004d56dc: movw    r0, #0xa0f4
0x004d56e0: movt    r0, #0x1a6
0x004d56e4: ldr     r0, [r0]
0x004d56e6: cmp     r0, #2
0x004d56e8: bne.w   #0x4d5830        ; ALWAYS TAKEN -> resets 0x0172fd48 and exits!

; SyncRawOut_Enable @ 0x00b2d612 (SOLE writer setting 0x01a6a0f4 = 1 -> 0 BL callers, 0 ptr refs!)
0x00b2d612: cmp     r0, #1
0x00b2d614: bne     #0xb2d626
0x00b2d616: movw    r0, #0xa0f4
0x00b2d61a: movt    r0, #0x1a6
0x00b2d61e: ldr     r0, [r0]
0x00b2d620: cbnz    r0, #0xb2d632
0x00b2d622: movs    r0, #1
0x00b2d628: str     r0, [r1]         ; NEVER EXECUTED anywhere in Ver. 2.01!
```

#### C. `Cetus PID` Table Omission (`0x010fb604..0x010fb618`)
```text
0x010fb604: PID = 0x00004091 (PID_SET_FACE_SELECT)         handler = 0x00357fa1
0x010fb618: PID = 0x00004093 (PID_SET_PUSH_AUTO_IRIS_MODE) handler = 0x00357fe9
-- PID 0x00004092 (PID_SET_RAW_EXTERNAL_OUTPUT) IS COMPLETELY ABSENT FROM cpapp-b.bin --
```

#### D. What IS Compiled & Real Inside `cpapp-b.bin` (Hardware Layer)
1. **`VDF::DevHdmiCmdUpdateRawPin @ 0x006d7b00 -> 0x001f9a7c` (16-bit Bayer -> 3840-px 12-bit 4:2:2 Packer):**
   ```asm
   0x001f9b00: ldrh    r0, [r6, #0x22]       ; raw_h
   0x001f9b02: ldrh    r1, [r6, #0x20]       ; raw_w
   0x001f9b04: ldrd    r2, r3, [r6, #8]      ; 64-bit Bayer DMA physical address
   0x001f9b08: muls    r0, r1, r0            ; raw_w * raw_h
   0x001f9b0a: movw    r1, #0x67ff
   0x001f9b12: mov.w   r2, #0xf00            ; container width = 3840 px
   0x001f9b18: movt    r1, #1                ; r1 = 0x167ff = 92159 (= 3840*24 - 1)
   0x001f9b20: add.w   r0, r1, r0, lsl #4    ; raw_w*raw_h*16 + 92159
   0x001f9b24: movw    r1, #0x5b06
   0x001f9b28: lsrs    r0, r0, #0xb          ; / 2048
   0x001f9b2a: movt    r1, #0x5b0            ; magic / 45 -> total / 92160
   0x001f9b2e: umull   r1, r0, r0, r1        ; container height = ceil(raw_w * raw_h / 5760)
   ...
   0x001f9b42: movs    r1, #2                ; desc+0x34 = 2 (16-bit RAW / CSC-bypass format)
   0x001f9b98: movs    r1, #5                ; desc+0x68 = 5 (HDMI RawPin VPH pipe)
   0x001f9bd8: bl      #0x6e0e38             ; -> 0x00bc1376 -> VPH cmd 0x22 (0xF42AE000)
   ```
2. **Synopsys `DWC_hdmi_tx` Driver (`0xF1280000`, `/dev/hdmi` ioctl `0x00593f98`, LUT `0x00ea4bb4`):**
   - `SET_RESO` (`ioctl 0xc0044805 @ 0x00590c58 -> 0x00c0b7f0 -> 0x00ea4bb4`) validates `reso <= 8`, `aspect <= 1`, `signal <= 7`, `mode <= 2`, `ctrlselect < 3`.
   - The 648-entry LUT (`8 signals × 9 resos × 3 pe × 3 bw`) populates **10 native 12-bit 4:2:2 modes** (`QFHD` & `DCI4K` @ `24/25/30/50/60 Hz YCC422 12Bit`, `0x00ff31ee..0x00ff3550`, `TX_INVID0=0x12`, `VP_REMAP=0x2`, `CSC_CFG=0`), **0 RAW16/Bayer modes**, and **0 RAW16 packetizer ioctls** across all 23 `/dev/hdmi` ioctls (`0xc0044801..0xc0044817`).
   - `FC_VSDIEEEID0..2` + `FC_VSDPAYLOAD0..23` (`0x011f1a38..0x011f1a70`) already support Sony IEEE OUI `0x080046` (`46 00 08`, `FC_VSDSIZE=0x1A`) and ioctl `0xc0044810` (`IOCTL CMD VSIF`, `HdmiCtrlImpl::setVSIF @ 0x0022c40e`), and EDID parsing reads `support_vsvdb_sony`, `support_raw_sink_vender`, and `support_raw` (`0x005912c8..0x005912f4`, `0x00c04fce..0x00c04fe2`).
   - However, `DmmCfg.bin` (`43,508 B`) has `0` Movie `RawOut` DMA pools, the 30-entry IMX710 mode table (`0x00de99d4`) has `0` `cls=0` Movie RAW modes, and `DevHdmi` has no `0xf010` RAW output state machine or Atomos/Blackmagic RAW VSIF generator.

---

## 3. Complete `appFw.so` & Scenario Audit (`didx=0x044a`, `0x05ae4a10`)

### 3.1 Leaf `0x05ae4a10` (`didx=0x044a`, `RAW Output`, Setting `0x807`) Anatomy

Comparing `0x05ae4a10` (`0x044a`) directly against live sibling HDMI leaves (`0x0447..0x0450`) and `0x044b` (`0x05af3ea8`, owned by `motion_lab_c2_v1` — inspected read-only):

| Field / Offset | `0x044a` `RAW Output` (`0x05ae4a10`) | `0x044b` `RAW Output Setting` (`0x05af3ea8`, RO) | `0x0450` `HDMI Info Display` (`0x05aea780`, Live) |
|---|---|---|---|
| Parent submenu `+0x14` | `0x0439` (HDMI Output Settings) | `0x0439` | `0x0439` |
| Shooting mode masks `+0x2c..+0x4c` | Partially cleared (`0x0` in still/auto slots) | Partially cleared | `0x00010001` across all active slots |
| Menu enabled flag `+0x50` | **`0x00000000` (DISABLED)** | `0x00000000` (disabled) | `0x00000001` (ACTIVE) |
| Row count `+0x54` & ptr `+0x58` | **`2` rows** @ `0x05a55820` (`alias 0x0d2f` & `0x0d30`) | `7` rows @ `0x05a91be0` | `2` rows @ `0x05a83bc0` |
| Setting ID `+0x64` / Event `+0x68` | `sid = 0x0807`, `evt = 0x3e46` | `sid = 0x0808`, `evt = 0x4946` | `sid = 0x080d`, `evt = 0x3af9` |
| `fn70` (cond) | `0x01bf20e0` (`mov w0, #1; ret`) | `0x01bf20e0` | `0x01bf20e0` |
| `fn78` (get) | `0x01ba17a0` (reads `0x0286d040`) | `0x01b9d944` | `0x01ba1180` |
| `fn80` (set) | `0x01c14db4` (updates setting `0x807`) | `0x01c14ea8` | `0x01c1536c` |
| `fn88` (commit) | `0x01c2af2c` -> `0x0257af70` -> `0x0257aeb0` (event `0x3e46`) | **`0x00000000` (NULL)** | `0x01c2af6c` |
| Row `avail` callbacks (`+0x98`) | Row 0: `0x01ba1768` (`0x0286d054[+0x15]`) <br> Row 1: `0x01ba1730` (`0x0286d054[+0x16]`) | Stock disabled | Active |

**Isolation Answer:** Leaf `0x05ae4a10` (`0x044a`) is **100% memory-disjoint** from `0x05af3ea8` (`0x044b`, `motion_lab_c2_v1`) and remains a clean, untouched 2-row dead donor leaf (`0x05a55820`, `0x05a558d8`) for any future non-RAW module. **However, unhiding `0x044a` alone cannot enable HDMI RAW** because every downstream AP & CP consumer is compiled out or gated off:

### 3.2 AP Downstream Dead Ends (`appFw.so` & `CAMERA_SCN_EXTERNAL_RAW_RECORD.so`)

1. **`CAMERA_SCN_EXTERNAL_RAW_RECORD.so` (`scenario_run @ 0x780`) — Compiled-Out `-1` Stub:**
   ```asm
   ; nflasha15_unpacked/scenario/CAMERA_SCN_EXTERNAL_RAW_RECORD.so (.text @ 0x780, size = 8 B)
   0x00000780 <scenario_run>:
     mov     w0, #-1
     ret
   ```
2. **`sequence_start_movie_recording_raw_only @ 0x03487f3c` (`0` BL callers):**
   - Calls `0x0352d5a4` and `0x0352d5b4` — **both are compiled-out `str wzr, [x1]; ret` stubs**.
3. **Model Capability Gate (`model_data_utility.cpp @ 0x02d464e4`):**
   - Evaluates hardcoded model bitmasks (`deny = 0x37fe0fff` vs `allow = 0x0801f000`). Both wrappers (`0x01881340` and `0x018813a8`) have **`0` BL callers** in `appFw.so`.
4. **HAITA & Remote Event Strings (Dead Metadata Only):**
   - `EVENT_REMOTE_MOVIE_HDMI_OUTPUT_SETTINGS_W_DIALOG_RAW_OUTPUT` (`0x04f8054d`, plus `_RAW_OUTPUT_FRAME_RATE` @ `0x04f80589`) has **`0` ADRP+ADD code references** (static table descriptors `0x00c4fb08` / `0x0585f998` only).
   - All 7 `FUNC_raw_output_framerate_restriction_{notset,60p,50p,30p,25p,24p,24_00p}_for_haita` (`0x04cd7c6b..0x04cd7da6`) have **`0` ADRP+ADD code references** (static HAITA descriptor table `0x00b810c0` / `0x05805200` only).
5. **AP -> CP `Infra_HDMI` Resolution IPC (`0x909a015a`, `MSG_PARAM_SET_RESOLUTION`):**
   - All three resolution writers (`hdmi_init_resolution @ 0x034f3f64`, `hdmi_set_resolution @ 0x034f4098`, `hdmi_set_resolution_qfhd @ 0x034f443c`) unconditionally execute **`mov w0/w2, #6` (`HDMI::FORMAT::NOT_SET`)** into the `raw` format byte (`[x3, #0xd8c]` / `[x29, #0x6c]`) transmitted to `HDMI::ApiHandler::handle_set_resolution @ 0x0023048a`.
   - Even `sequence_change_hdmi_resolution::set_raw_output() @ 0x03068630` (caller `0x03069e78`) calls `0x034c79d8 -> 0x034f4eb0` (`0x2500/0x010a`, `raw=4`) and then immediately invokes `0x034c78d8 -> 0x034f4410` (`hdmi_set_resolution_qfhd`, which resets `raw=6`!) while asserting fatally (`0x035aa4b4`) on any non-zero IPC error.
   - `hdmi_set_resolution_raw @ 0x034c7918 -> 0x034f4b34` sends `0x2500/0x010a` (`0x909a015a`), which cannot activate Bayer output without `PID 0x4092`, `VDF` capability bit `0x10`, `DevHdmiCmdSetRawOut` (`0xf010`), `SyncRawOut_Enable`, and a Movie `RawOut` DMA producer.

---

## 4. Audit of Related Real HDMI Silicon Upgrades (Zero-Snake-Oil Check)

Before closing Track 49A with no binary module, every candidate alternative HDMI enhancement was audited directly against `appFw.so` (`0x0447..0x0450`) and `cpapp-b.bin` (`VDF`, `VPH`, `HDMI::ApiHandler`, `DWC_hdmi_tx`):

| Candidate HDMI Feature | Ver. `2.01` Binary Status | Viable Unlock? | Exact Ver. `2.01` Proof |
|---|---|---|---|
| **4K 24/25/30/50/60p 10-Bit 4:2:2 HDMI Output** | **ALREADY 100% STOCK-ENABLED** | **No patch needed** | `appFw.so` leaf `0x0449` (`0x05af5678`, rows `0..4` active: `VAL_setting_hdmi_4k_output_setting_*_10BIT`) drives `TX_INVID0=0x16`, `VP_REMAP=0x1` (`YCC422 10Bit`). |
| **Clean HDMI Feed (OSD Off)** | **ALREADY 100% STOCK-ENABLED** | **No patch needed** | Leaf `0x0450` (`0x05aea780`, `sid=0x080d`, `mode_masks=0x10001`) -> `set_output_pin_osd_param @ 0x034effe0` cleanly suppresses OSD overlay `0x1b56`. |
| **HDMI SMPTE Timecode & REC Control** | **ALREADY 100% STOCK-ENABLED** | **No patch needed** | Leaves `0x044d` (`0x05aece70`, `hdmi_set_tc_output @ 0x034ec870 -> DevHdmiCmdSetTimeCode @ 0x006dadd8`) and `0x044e` (`0x05ae6658`) are active in stock Ver. `2.01`. |
| **Rec.2020 / BT.2020 Colorimetry & HLG HDR InfoFrame** | **ALREADY 100% STOCK-ENABLED** | **No patch needed** | Picture Profile (`PP10` HLG + `BT.2020`) natively drives `DevHdmiCmdSetOutputColorimetryPolicy @ 0x006dad58` (`cmd 0xf035 -> 0x006e1364 -> VPH 0x00bc1be4`) and `HDMI::GammaData` (`FC_DRM_UP 0x1100..0x1120`, `FC_AVICONF*`). |
| **4K 12-Bit 4:2:2 Non-RAW HDMI** | **WIRE ONLY — 10-BIT UPSTREAM CAP** | **NO-GO (Snake Oil)** | Although `DWC_hdmi_tx` (`0x00ea4bb4`) and `DevHdmiCmdSetLineValidBitWidth @ 0x006dacd0 -> 0x001f98ac -> 0x006e0ef4 -> 0x00bc1d98` support `bw=2` (12-bit), `CamCore L2` / `VFXMIX` / `DISPOUT` YUV baseband caps at **10-bit 4:2:2** (`0` 12-bit YUV DMA producer exists on CXD90057). Forcing 12-bit transport would only zero-pad 2 LSBs with zero real bit-depth gain. |
| **DCI 4K (`4096×2160`) 17:9 HDMI** | **DISABLED IN AP & VDF RASTER** | **NO-GO** | `0x0448`/`0x0449` disable DCI 4K / `24.00p` rows (`row[5..13]` on `0x0449`, `row[1,3,6..10]` on `0x0448`); ILCE-7CM2's Movie pipeline (`SyncRCCalc` / `VDF`) produces `3840×2160` QFHD (and pillarboxes `3:2` Open Gate inside CTA-861 `16:9` via `convert_vdf_aspect @ 0x034e3d3c`), not a native `4096`-wide DCI raster. |
| **Open 12-Bit Capture Card Custom HDMI RAW (DeckLink/Magewell)** | **PHASE-2 R&D ONLY (NOT ATOMOS/BRAW)** | **DEFERRED (Depends on Path A Silicon Bring-Up)** | Requires (1) live-silicon proof of Wave 34 Path A (`raw_video_cp_c2_v1`, `aif_id=30` concurrent with OTF LiveView), (2) a custom CP `RawPin` (`0x001f9a7c`) ring feeder + `0x010f54c4` bypass + custom `FC_VSDPAYLOAD` VSIF, and (3) a true 12-bit desktop capture card (Atomos Ninja V / BM Video Assist reject non-Sony RAW VSIFs). Shipping blind without live Path A silicon validation would violate safety & zero-snake-oil standards. |

---

## 5. Practical Real-Silicon RAW & External Recording Paths Already Available

1. **External Real-Time 4K 24p/30p/60p Cinema Recording (100% Stock Ver. `2.01`):**
   - `HDMI Resolution (0x0447) = 2160p`, `4K Color Depth (0x0449) = 4:2:2 10bit`, `Time Code Output (0x044d) = On`, `REC Control (0x044e) = On`, `HDMI Info. Display (0x0450) = Off` -> feeds lossless 10-bit 4:2:2 S-Log3 / S-Gamut3.Cine (or HLG BT.2020) ProRes 422 HQ / DNxHR HQX to Atomos Ninja V / Blackmagic Video Assist with frame-accurate SMPTE TC & REC trigger.
2. **In-Camera 14-Bit Linear Bayer CinemaDNG 1.4 (`raw_stack_c2_v1` v2 + `tools/cinema_dng_packager.py`):**
   - Already built and verified using IMX710's native 14-bit linear Bayer Stills pipeline (`0xa000`/`0xa030`) with 31 strictly sorted CinemaDNG 1.4 tags + SMPTE BCD timecodes.
3. **Continuous 24p Internal Bayer RAW Video (`raw_video_cp_c2_v1` + `raw_video_c2_v1`, Wave 34 Path A `--lab-raw-video`):**
   - Already built and Oracle/QEMU-verified exploiting the exact live `CamCore::setAif_RawOut` (`0x0012d660`, `aif_id=30 @ 0xF3411380`) + `/dev/pcidma` + `libInfraFsys.so` path for unlimited SDXC `.MLV` -> CinemaDNG 1.4 capture.

---

## 6. Final Track 49A Decision & Resource Disposition

- **Verdict:** **HONEST NO-GO FOR `hdmi_raw_c2_v1`.** No fake menu unhide, no zero-padded 12-bit wrapper, and no untested CP HDMI RAW cave is shipped.
- **Exclusive Resources Returned Unused (0 Collisions):**
  - Donor leaf `0x05ae4a10` (`didx=0x044a`, `RAW Output`, 2 rows `0x05a55820`/`0x05a558d8`) — untouched and free for future modules.
  - CP scratchpad `0x00115a00..0x00115a3f` — untouched and free.
  - `NATV_SRC` ID `61u` — unused and free.
- **Deliverable Written:** `docs/HDMI_RAW_SILICON_AUDIT.md` (LF `\n`, `0` CRLF, `0` NAND/NVRAM/BKID writes, `0` edits to any shared or peer files).
