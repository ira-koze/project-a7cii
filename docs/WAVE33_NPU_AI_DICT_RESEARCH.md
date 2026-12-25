# Wave 33 — ILCE-7CM2 (Ver. 2.01) AI Processing Unit (`Adam` NPU) & `libAiDictionary.so` Technical Deep Dive

> **Scope & Safety:** 100% clean-room binary analysis of Sony ILCE-7CM2 (a7C II) Firmware Ver. `2.01` (`libAiDictionary.so`, `default.nab`, `*.rsc`, `adam_app.bin`, `cpapp-b.bin`, and `CAMERA_SCN_FACE_REC_DATA.so`). All custom model loading paths documented below operate strictly in **volatile tmpfs RAM (`/tmp_ai_dict/`)** with **0 NAND writes**, **0 `nflasha22` modifications**, **0 NVRAM touches**, and **0 paid license mutations**.

---

## 1. Executive Summary & Historic Findings

Sony's dedicated "AI Processing Unit" on the ILCE-7CM2 (codename **`Adam`**) is NOT a proprietary unprogrammable black box. Direct disassembly of Ver. `2.01` firmware proves four foundational facts:

1. **Silicon & Runtime Identified:** `adam_app.bin` (`474,500 B`, load base `0x0FE10000`, SRAM/MMIO windows `0x0FE02080` / `0x10015000` / `0x10028000`) runs the **VeriSilicon VIP-Nano / VIP9000 (`gckvip`) NPU driver** (`adam_app.bin +0x6A364`: `VPMN`, `drv_init`, `drv_exit`, `int_handler`, `tm_callback`, `gckvip_os_get_time`, `gckvip_os_flush_cache`). Every subject-recognition neural network on the camera is a standard **VeriSilicon Network Binary Graph (`VPMN` / `NBG` v1.0.13 & v1.0.15)** compiled for **`hw_target = 0xD4`** (`2` NN cores, `1 MiB` AXI SRAM, `2 MiB` VIP SRAM).
2. **`default.nab` (`39,121,168 B`) Is Completely Unencrypted & 100% Byte-Exact Parsed:** All **17 neural network slots** inside `/usr/data/ai_dict/default/default.nab` (`0x0254F110` bytes) are stored in plaintext `NA\0\0` + `VPMN` format — including Sony's Human Pose estimator (`416x288x3 -> 19 keypoints + 40 PAF channels`), Animal/Bird Eye Detector (`aed_03_00_05_rc2_NHWC`, `128x128x3`), Insect/Car-Train/Airplane multi-scale detectors (`320x320x3`, 21 FPN output heads), and **Sony's VIP Face Re-ID ResNet (`Slot 15`: `sfr_tf_resnet_454-80-160-320-512-nose_NHWC`, `64x64x3 INT8 -> 512-dim FP16 L2-normalized embedding`)**.
3. **ZERO Cryptographic Signature / Integrity Verification on the Unpacked `NA\0\0` / `VPMN` Load Path:** Disassembly of `cpapp-b.bin` **`Adam::NetworkBinaryParserArchive` (`0x0063896E..0x006389DE`)** proves that once `libAiDictionary.so` stages a plaintext `.nab` file in volatile tmpfs `/tmp_ai_dict/` and signals `AdamSeq` via **OSAL `0x92F00962` (`cmd = 2`, 104 bytes)**, the CP parser verifies **only structural header equality** (`magic == 'NA\0\0'`, `version == 1`, `num_slots != 0`, fixed table offsets/entry sizes) and performs **zero RSA/ECDSA signature verification, zero HMAC, zero SHA-256, and zero CRC** on the `VPMN` weights or command stream!
4. **Built-In CP `AutoRecog` Engine vs AP Switcher:** `cpapp-b.bin` ships Sony's compiled `Camera::FC::AutoRecog::*` subsystem (`AutoRecogModeManager` @ `0x01505098`, `AutoRecogDetectionTargetReplacer` @ `0x00804DA6`, `AutoRecogMultiFrame*`, `AutoRecogAfOverlapChecker`), while `appFw.so` exposes mutex-wrapped **`PID_SET_DETECTION_TARGET_MODE` (`0x4103` @ `0x034CC188 -> 0x03544A80`, enum map `0x03524E28`)** for instant volatile RAM switching across all 6 AI Processing Unit subjects (implemented in our verified Wave 33 module **`auto_recog_c2_v1`** with S1/AF-ON half-press power saving and anti-flicker hysteresis).

---

## 2. Firmware Components & Storage Layout (Ver. `2.01`)

| Component | Firmware Location | Size / Base | Role |
|---|---|---|---|
| **`libAiDictionary.so`** | `nflasha15:/lib/libAiDictionary.so` | `68,888 B` (unstripped ARM64 ELF) | AP dictionary lifecycle controller (`AiDicController`, `AiDicFileManager`), SKD user-dict decryptor (`0x008E14`), and OSAL `0x92F00962` IPC sender to CP `AdamSeq` |
| **Default AI Dictionary** | `nflasha15:/data/ai_dict/default/default.nab` | `39,121,168 B` (`0x254F110`) | Plaintext `NA\0\0` container holding all **17** VeriSilicon `VPMN` NBG models |
| **Category Manifests** | `nflasha15:/data/ai_dict/default/AAAAAA*.rsc` | 10 JSON manifests (`1..10`) | Maps recognition categories (`0..7`) & feature modes to `default.nab` slot IDs (`1..17`) |
| **User AI Dict Partition** | `/dev/nflasha22` mounted at `/usr/data/ai_dict/usr/` | Dedicated NAND partition | Stores encrypted user/update `.nab`/`.dov` dictionaries (NEVER written by volatile mods!) |
| **Volatile Staging tmpfs** | `/tmp_ai_dict/` | Volatile Linux RAM tmpfs | Plaintext staging directory read by CP `AdamSeq` after AP sends OSAL `0x92F00962` |
| **Adam NPU Firmware** | `nflasha3:/adam_app.bin` | `474,500 B` (`0x0FE10000`) | VeriSilicon `gckvip` NPU firmware executing `VPMN` graphs on `hw_target = 0xD4` |
| **CP Adam Sequencer** | `nflasha8:/cpapp-b.bin` | `0x0015C45C`, `0x0015E1B0`, `0x0063896E..0x00639466` | Parses `NA\0\0` headers, allocates NPU work/IO/coeff buffers, dispatches inference |
| **Face Recognition Data** | `CAMERA_SCN_FACE_REC_DATA.so` + `sabin/fdn_*.bin` | `103,316 B` (`fdn_{front,side}_dict.bin`) | Registered VIP Face enrollment (`setting/facerec_.bin`) paired with Slot 15 (`512`-dim L2 ResNet) |

---

## 3. Exact Byte-for-Byte `default.nab` (`NA\0\0`) Binary Specification

Verified directly against Ver. `2.01` `/data/ai_dict/default/default.nab` (`39,121,168 B = 0x254F110`) and `cpapp-b.bin` `Adam::NetworkBinaryParserArchive` (`0x0063896E..0x006389DE`):

### 3.1 Global Header (`0x000..0x02F`, 48 bytes, little-endian)

| Offset | Type | Ver. `2.01` Value | Field | Parser Check (`cpapp:0x0063896E..0x006389DE`) |
|---|---|---|---|---|
| `+0x00` | `char[4]` | `"NA\0\0"` (`0x0000414E`) | `magic` | Exact match required |
| `+0x04` | `u32` | `0x0000004D` | `hdr_id` | Format/model revision tag |
| `+0x08` | `u32` | `0x00000001` | `version` | Must equal `1` |
| `+0x0C` | `u32` | `0x00000011` (`17`) | `num_slots` | Must be `!= 0` |
| `+0x10` | `u32` | `0x00000030` | `id_list_off` | Must equal `0x30` |
| `+0x14` | `u32` | `0x00000080` | `id_list_sz` | Must equal `0x80` |
| `+0x18` | `u32` | `0x000000B0` | `slot_tbl_off` | Must equal `0xB0` |
| `+0x1C` | `u32` | `0x00000020` | `slot_ent_sz` | Must equal `0x20` (32 B) |
| `+0x20` | `u32` | `0x000002D0` | `ext_tbl_off` | Must equal `0xB0 + 32 * num_slots` |
| `+0x24` | `u32` | `0x00000020` | `ext_ent_sz` | Must equal `0x20` (32 B) |
| `+0x28` | `u32` | `0x000004F0` | `payload_off` | Must equal `0xB0 + 64 * num_slots` |
| `+0x2C` | `u32` | `0x00000000` | `reserved` | Zero |

### 3.2 ID List (`0x030..0x0AF`, 128 bytes) & Slot Tables (`0x0B0..0x4EF`)

- **ID List (`0x030..0x0AF`):** `u32 count = 10` followed by `u32 ids[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}` (matching the 10 `.rsc` manifests `AAAAAAI.rsc` .. `AAAAACQ.rsc`), zero-padded to 128 bytes.
- **Table 1 — Slot Descriptors (`0x0B0..0x2CF`, `num_slots × 32 B`):**
  ```c
  struct na_slot_entry {
      uint32_t slot_id;     /* 1..17 */
      uint32_t work_ram_sz; /* NPU scratch working buffer size in bytes */
      uint32_t io_ram_sz;   /* NPU input/output tensor buffer size in bytes */
      uint32_t payload_sz;  /* exact VPMN NBG payload size (aligned to 0x20) */
      uint32_t align;       /* 0x00000020 (32-byte alignment) */
      uint32_t reserved[3]; /* 0, 0, 0 */
  };
  ```
- **Table 2 — Extended Metadata (`0x2D0..0x4EF`, `num_slots × 32 B`):** All zeroes in stock `default.nab`.
- **Contiguous Payload Stream (`0x4F0..0x254F110`):**
  - Each slot `i` begins with a **32-byte slot sub-header** followed immediately by **`payload_sz` bytes** of raw VeriSilicon `VPMN` binary graph.
  - Exact size invariant verified across all 17 slots:
    ```text
    0x4F0 + 17 * 0x20 + sum(payload_sz[1..17]) == 0x254F110 == 39,121,168 bytes (EXACT)
    ```

### 3.3 VeriSilicon `VPMN` (NBG) Internal Header Layout

Every slot's payload begins with standard VeriSilicon `VPMN` (`gckvip_bin_fixed_header_t`):

| Offset | Size | Field | Observed Ver. `2.01` Values |
|---|---|---|---|
| `+0x00` | `4 B` | `magic` | `"VPMN"` (`0x4E4D5056`) |
| `+0x04` | `4 B` | `version` | `0x0001000D` (NBG v1.0.13) or `0x0001000F` (NBG v1.0.15) |
| `+0x08` | `4 B` | `hw_target` | **`0x000000D4`** (all 17 slots — Adam VIP9000/VIP-Nano silicon ID) |
| `+0x0C` | `64 B` | `network_name` | ASCII string (e.g., `sfr_tf_resnet_454-80-160-320-512-nose_NHWC`) |
| `+0x4C` | `16 B` | `layer_cnt, op_cnt, in_cnt, out_cnt` | `4 × u32` graph dimensions |
| `+0x16C` | `12 B` | `axi_sram_sz, pad, vip_sram_sz` | `0x00100000` (**1 MiB AXI SRAM**), `0x00200000` (**2 MiB VIP SRAM**) |
| `+0x178` | `48 B` | `input_tbl, output_tbl, layer_tbl, op_tbl, coeff_hdr_tbl, coeff_data` | `6 × {u32 offset, u32 size}` section table (116-byte I/O tensor entries!) |

---

## 4. Complete 17-Slot ILCE-7CM2 Ver. `2.01` NPU Model Inventory

| Slot | File Offset | `work_ram` | `io_ram` | `payload_sz` | `coeff_sz` | NBG Ver | Layers / Ops | Input Tensor(s) | Output Tensor(s) | Network Name / Function (`.rsc` Map) |
|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|
| **1** | `0x00004F0` | `516,096` | `158,592` | `1,254,528` | `1,089,664` | `1.0.13` | `152 / 421` | `(512,336,3,1)` | `(64,42,40,1)`, `(64,42,19,1)` | `sony_net_opt_NHWC` — High-res Human Pose/Keypoint detector |
| **2** | `0x0132990` | `24,576` | `64` | `129,088` | `116,544` | `1.0.13` | `15 / 28` | `(64,128,3,1)` | `(64,)` | `reid_NHWC` — Body Re-ID feature extractor (64-dim) |
| **3** | `0x01521F0` | `64` | `4,096` | `401,152` | `300,800` | `1.0.13` | `272 / 274` | `16 × (64,)` | `64 × (1,)` | `reidpost_NHWC` — Re-ID pairwise similarity head |
| **4** | `0x01B4110` | `150,528` | `64` | `2,272,128` | `2,214,784` | `1.0.15` | `66 / 73` | `(224,224,3,1)` | `(13,1)` | `tfl107_t58_e70_q58_d53_c0_NHWC` — Scene/Auto-framing classifier |
| **5** | `0x03DECB0` | `230,400` | `57,600` | `2,546,112` | `2,468,288` | `1.0.15` | `78 / 138` | `(320,180,3,1)` + `(320,180,1,1)` | `(320,180,1,1)` | `model_NCHW` — Segmentation / temporal mask (`AAAAAAQ.rsc`, cat=0) |
| **6** | `0x064C690` | `230,400` | `57,600` | `2,574,720` | `2,500,736` | `1.0.13` | `77 / 199` | `(320,180,3,1)` + `(320,180,1,1)` | `(320,180,1,1)` | `model_NCHW` — Alternate segmentation mask (`AAAAAAQ.rsc`) |
| **7** | `0x08C1030` | `49,152` | `3,264` | `1,808,960` | `1,756,224` | `1.0.15` | `46 / 91` | `(128,128,3,1)` | `(3,1)`, `(32,32,3,1)`, `(3,1)`, `(3,1)` | `aed_03_00_05_rc2_NHWC` — **Animal/Bird Eye Detector** (`slot1=7`) |
| **8** | `0x0A7AA90` | `307,200` | `128,768` | `3,978,368` | `3,881,088` | `1.0.15` | `87 / 162` | `(320,320,3,1)` | `21` FPN heads `(40/20/10,30)` + `(1,1,6,1)` | **Animal / Bird / Animal-Bird Detector** (`AAAAABI/Q/Y`, cat=2/3/4) |
| **9** | `0x0E45F30` | `307,200` | `614,976` | `4,103,936` | `4,005,120` | `1.0.15` | `91 / 160` | `(320,320,3,1)` | `21` FPN heads `(80/40/20/10,42)` | **Insect Detector** (`AAAAACA.rsc`, cat=6, `slot1=9`) |
| **10** | `0x122FE50` | `307,200` | `410,240` | `4,027,968` | `3,919,936` | `1.0.15` | `97 / 184` | `(320,320,3,1)` | `21` FPN heads `(80/40/20/10,18)` | **Airplane Detector** (`AAAAACI.rsc`, cat=7, `slot2=10`) |
| **11** | `0x16074B0` | `307,200` | `614,976` | `4,009,280` | `3,912,000` | `1.0.15` | `90 / 159` | `(320,320,3,1)` | `21` FPN heads `(80/40/20/10,42)` | **Car / Train Detector** (`AAAAACQ.rsc`, cat=5, `slot1=11`) |
| **12** | `0x19DA210` | `359,424` | `110,448` | `1,302,912` | `1,114,496` | `1.0.15` | `139 / 271` | `(416,288,3,1)` | `(52,36,40,1)`, `(52,36,19,1)` | `model.ckpt-1590000_416x288_NHWC` — **Human Upright Pose** (cat=1) |
| **13** | `0x1B183B0` | `359,424` | `110,448` | `1,294,336` | `1,113,856` | `1.0.15` | `139 / 260` | `(288,416,3,1)` | `(36,52,40,1)`, `(36,52,19,1)` | `model.ckpt-1590000_416x288_r_NHWC` — **Human Vertical/Rotated** |
| **14** | `0x1C543D0` | `6,144` | `64` | `131,840` | `114,176` | `1.0.15` | `16 / 27` | `(32,64,3,1)` | `(64,)` | `tflite_djd5-U-resnet7-32_64-esch_lw_quan_max23_NHWC` — Head/Face Quality |
| **15** | `0x1C746F0` | `12,288` | `512` | `1,377,792` | `1,314,560` | `1.0.15` | `71 / 89` | `(64,64,3,1)` `INT8` (`zp=-127`) | **`(512, 1)` `FP16`** (`L2Normalize`) | **`sfr_tf_resnet_454-80-160-320-512-nose_NHWC` — VIP Face Re-ID** |
| **16** | `0x1DC4D10` | `307,200` | `410,240` | `3,933,056` | `3,834,240` | `1.0.15` | `91 / 160` | `(320,320,3,1)` | `21` FPN heads `(80/40/20/10,18)` | **Airplane Secondary/Refined** (`AAAAACI.rsc`, `slot3=16`) |
| **17** | `0x21850B0` | `307,200` | `614,976` | `3,973,184` | `3,874,368` | `1.0.15` | `91 / 160` | `(320,320,3,1)` | `21` FPN heads `(80/40/20/10,42)` | **Car / Train Secondary/Refined** (`AAAAACQ.rsc`, `slot2=17`) |

---

## 5. Verification Chain & Volatile RAM Load Architecture

### 5.1 Disassembly Proof: `libAiDictionary.so` -> `cpapp-b.bin` -> `adam_app.bin`

1. **User-Partition Decryption (NAND Path Only):**
   - `libAiDictionary.so:0x008E14` (`decryptNaFile`) reads encrypted `.nab`/`.dov` update bundles from `/usr/data/ai_dict/usr/` (`/dev/nflasha22`) and passes 1024-byte chunks over Sony's SKD OSAL service (`0x025906BE` at `0x008564`/`0x0085F8`), writing the decrypted plaintext `NA\0\0` file into **volatile tmpfs `/tmp_ai_dict/`**.
2. **AP -> CP Dictionary Load IPC (`procDefaultDicLoadCmp`, `0x006E08`):**
   - `libAiDictionary.so` sends a **104-byte OSAL message** to destination **`0x92F00962`** (source `0x830A097D`):
     ```c
     struct adam_dic_load_msg {
         uint32_t cmd;       /* 1 = unload/reset, 2 = load .nab archive from path */
         uint32_t dict_id;   /* 2 = active AI dictionary */
         char     path[96];  /* NUL-terminated path, e.g. "/tmp_ai_dict/custom.nab" */
     };
     ```
3. **CP Parser Verification (`cpapp-b.bin:0x0063896E..0x006389DE` — `Adam::NetworkBinaryParserArchive`):**
   - `cpapp-b.bin` `AdamSeq` (`0x0015E1B0 -> 0x0015C45C -> 0x00639466`) reads the `.nab` file at `path` directly from AP/shared tmpfs and runs `NetworkBinaryParserArchive::ParseHeader()`:
     - Checks `magic == 0x0000414E` (`"NA\0\0"`).
     - Checks `version == 1` and `num_slots != 0`.
     - Checks `id_list_off == 0x30`, `id_list_sz == 0x80`, `slot_tbl_off == 0xB0`, `slot_ent_sz == 0x20`, `ext_tbl_off == 0xB0 + 32*n`, `ext_ent_sz == 0x20`, `payload_off == 0xB0 + 64*n`.
     - Returns `0` (`VALID`). **Zero cryptographic signature, zero MAC, zero hash, and zero CRC verification exist anywhere in `cpapp-b.bin` or `adam_app.bin`!**

### 5.2 Volatile RAM Custom Model Load Hook (0 NAND, 0 `nflasha22`, 0 SKD)

Because `AdamSeq` accepts any path under volatile tmpfs `/tmp_ai_dict/` via OSAL `0x92F00962` (`cmd = 2`) without requiring SKD decryption or NAND flashing:

1. Build a modified `custom.nab` on the SD card (`/mnt/sd/PRIVATE/CINEMALAB/custom.nab`) or in RAM, keeping the exact 17-slot header layout and replacing a target slot (e.g., Slot 9 Insect `320x320x3` or Slot 15 VIP Face `64x64x3`) with a custom VeriSilicon `VPMN` compiled for `hw_target = 0xD4` with **matching input/output tensor shapes and quantization parameters** so CP's fixed C++ post-processor (`AutoRecogAedPostProcess`, `XedEstimateRegionCalculator`, FPN decoder) parses detections without modification.
2. Copy `custom.nab` into volatile `/tmp_ai_dict/custom.nab` (Linux tmpfs — automatically vanishes on power-off; **0 NAND writes**).
3. Dispatch the 104-byte OSAL `0x92F00962` `cmd = 2` load message from AP (`libAiDictionary.so` IPC path) pointing to `"/tmp_ai_dict/custom.nab"`.
4. To restore stock models at any time (or on Level 38 Put-Back), send `OSAL 0x92F00962` `cmd = 2` with `"/usr/data/ai_dict/default/default.nab"` and unlink `/tmp_ai_dict/custom.nab`.

---

## 6. End-to-End Custom NPU Training & Export Pipeline

Because the user has unconstrained training compute, two clean-room custom AI pipelines are directly actionable on ILCE-7CM2 Ver. `2.01`:

### 6.1 Custom Subject Detector Pipeline (Drop-In Slot Replacement, e.g., Custom Motorsport / Drone / Wildlife)

1. **Architecture & Training (PyTorch / TensorFlow):**
   - Match the target slot's exact input/output tensor contract from Section 4 so CP's post-processing requires zero firmware patches:
     - **Option A (Multi-Scale Object Detector — Slot 8/9/10/11):** Input `320×320×3` NHWC RGB, 4-stride FPN (`80×80`, `40×40`, `20×20`, `10×10`) matching the slot's anchor channel layout (`18`, `30`, or `42` channels per scale).
     - **Option B (Keypoint / Eye Refinement — Slot 7 `AED`):** Input `128×128×3` NHWC RGB -> `32×32×3` heatmap + 3-element eye coordinate/confidence heads.
     - **Option C (Pose / Skeleton — Slot 12/13):** Input `416×288×3` NHWC RGB -> stride-8 `(52,36,19)` keypoint heatmaps + `(52,36,40)` Part Affinity Fields (OpenPose-style).
   - Export to ONNX or TFLite (`int8` QAT or post-training calibration with representative camera ISP YUV->RGB frames, input zero-point `-127` / `0xFFFFFF81`).
2. **Compilation to VeriSilicon `VPMN` NBG (`hw_target = 0xD4`):**
   - Compile with **VeriSilicon Acuity Toolkit (`pegasus`)** / `ovxgenerator`:
     - Target hardware: **`VIP9000 / VIP-Nano hw_target = 0xD4`** (`axi_sram = 1 MiB`, `vip_sram = 2 MiB`, `2` NN cores, NBG format `v1.0.15` = `0x0001000F`).
     - Verify `work_ram_sz` and `io_ram_sz` stay within the stock slot's DMM allocation budget (e.g., `<= 307,200 B` work RAM and `<= 614,976 B` IO RAM for Slot 9/11).
3. **Packing & Volatile Verification:**
   - Splice the compiled `VPMN` binary into a `NA\0\0` archive (`32 B` aligned, updating `slot_tbl[i].payload_sz`, `work_ram_sz`, `io_ram_sz`).
   - Stage into `/tmp_ai_dict/custom.nab` and trigger volatile reload via OSAL `0x92F00962`.

### 6.2 Custom VIP Face Re-ID Pipeline (Slot 15 + `CAMERA_SCN_FACE_REC_DATA.so`)

Sony's VIP Face Priority on ILCE-7CM2 combines two clean components:

1. **NPU Embedding Backbone (Slot 15 — `sfr_tf_resnet_454-80-160-320-512-nose_NHWC`):**
   - `64×64×3` NHWC INT8 cropped face input (`zp = -127`) -> `71` layers / `89` ops (`1.31 MB` quantized ResNet weights) -> **`512`-dimensional FP16 L2-normalized embedding** (`L2NormalizeLayer`, `uid_30000_out_0`).
   - Because `default.nab` is plaintext, the stock Slot 15 weights can be inspected directly OR swapped in volatile `/tmp_ai_dict/` with a higher-accuracy ArcFace / AdaFace `64×64×3 -> 512-dim` ResNet trained on the user's subjects (same `INT8 -> 512-dim FP16` contract, `<= 12 KB` work RAM / `512 B` IO RAM).
2. **Registered VIP Gallery (`CAMERA_SCN_FACE_REC_DATA.so`):**
   - Stores registered face templates in `setting/facerec_.bin` alongside `sabin/fdn_{front,side}_dict.bin` (`103,316 B`).
   - Matching runs cosine similarity between Slot 15's live L2-normalized 512-dim vector and the registered gallery entries — enabling multi-angle / custom-trained VIP face templates to be loaded in volatile RAM without modifying camera flash.

---

## 7. Built-In CP `AutoRecog` Engine vs Wave 33 `auto_recog_c2_v1`

Disassembly of `cpapp-b.bin` revealed that Sony's firmware binary for ILCE-7CM2 Ver. `2.01` already contains compiled `Camera::FC::AutoRecog` classes (`AutoRecogModeManager` @ `0x01505098`, `AutoRecogDetectionTargetReplacer` @ `0x00804DA6`, `0x0029BF64..0x0029C70C` `"[AUTORECOG] ** SingleRecog->AutoRecog!! **"`), alongside the active Cetus handler `PID 0x4103` (`cpapp:0x0035A2F4`, writing `[0x0165A720 + 0xBF4]`).

- On stock ILCE-7CM2, `AutoRecogModeManager` checks its runtime feature gate (`[0x01505098 + 4]` and `0x00806BB8` / `0x00822FB4`), while the camera's UI exposes only the 6 discrete targets (`Human`, `Animal/Bird`, `Animal`, `Bird`, `Insect`, `Car/Train`, `Airplane`).
- Our verified Wave 33 module **`auto_recog_c2_v1`** (`0 B` AP RX cave, `0 B` CP RX cave, `0` NVRAM, `0` NAND) delivers immediate, deterministic, power-saving **Auto 6-Subject Recognition Switching** directly through Ver. `2.01`'s proven mutex-wrapped `PID_SET_DETECTION_TARGET_MODE` (`appFw.so:0x034CC188 -> 0x03544A80`) with **S1 / AF-ON Half-Press Only Power-Saving Mode**, **anti-flicker lock hysteresis**, **Playback/REC safety yield**, and **exact restoration** of the user's original subject setting on `"Off"` and Level 38 Put-Back.
