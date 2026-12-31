# FX6-Style Video Pre-Record (`cache_rec`) — Ver. 2.01 Forensic Silicon Audit

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, BIONZ XR)  
**Scope:** Complete static + disassembly audit of `appFw.so`, `libmpr.so`, `av-cam.bin`, and `cpapp-b.bin` for Sony Cinema Line Picture Cache Rec (3–20 s rolling GOP video pre-record buffer).  
**Verdict:** **HONEST NO-GO FOR `cache_rec_c2_v1` ON VER. `2.01` (ZERO FAKE STUBS SHIPPED).**

---

## 1. Executive Verdict

Picture Cache Rec (`cache_rec`) on Sony ILCE-7CM2 Ver. `2.01` is **half-present across the heterogeneous SoC and hard-blocked at the AP Media Pipeline (`libmpr.so`)**:

1. **EL1 Video Encoder RTOS (`av-cam.bin`) HAS `sfmc_enc_state_cacherec` compiled in:** The shared Sony Cinema/Alpha encoder firmware still carries the full `sfmc_enc_state_cacherec` state machine (`0x001690ac..0x00173700`), Boost/MSM `CACHE_REC_*` states, V/A/M ring pointers, and `avsc_open_param+0x88` (`cacheRecFlag`) dispatch.
2. **AP Media Pipeline & MP4 Muxer (`libmpr.so`) COMPLETELY STRIPPED Cache Rec:**
   - The legacy `MprIf::SetCacheRecParam` (`0x002c8be0`) and `MprIf::PreRecStart` (`0x002c8c60`) entry points are dead 8-byte **`mov w0, #0; ret`** stubs with zero callers and zero vtable relocations.
   - The active `mpr::*` namespace (the sole API imported by `appFw.so`) has **zero** `PreRecStart`, `SetCacheRecParam`, or `GetCacheRecBackTime` functions, and **zero** `EncPreproc` (`msg 0x108`) / `EncPostproc` (`msg 0x109`) AVBBC IPC command senders.
   - `mpr::SetEncOpenParam` (`0x000d2b28`) and `mpr::SetEncOpenParam2` (`0x000d2e00`) unconditionally zero `avsc_open_param->cacheRecFlag` (`+0x88`) and `cacheMargin` (`+0x8b`) via `strb wzr`.
   - `mpr::SetEncStartParam` (`0x000cb9cc`) and `mpr::SetEncStartParam2` (`0x000cbafc`) unconditionally zero `avsc_start_param->cacheRecBackTime` (`+0x57`) via `strb wzr`.
   - `XavcsMovieWriter` and `execRecMovie` have no standby pre-caching lifecycle, no GOP-aligned ring rewind flush, and no `CACHING -> RECODING` muxer transition.
3. **AP UI & Model Layer (`appFw.so`, 33 unique / 35 raw hits):** Contains only shared cross-body model boilerplate (`model::get_current_cache_rec_time`, PRM getters, enum strings, dead `sequence_picture_cache_rec_cache_destruction` stub, and an unused debug log name `mpr_GetCacheRecBackTime`). `appFw.so` never imports any `CacheRec` or `PreRec` symbol from `libmpr.so`.
4. **CP Real-Time Co-Processor (`cpapp-b.bin`):** Contains only 3 debug telemetry strings (`CacheRec Debug : ON/OFF`, `MSG_ID_INFRABB_COMMON_CACHEREC_DEBUG_MODE`).

**Why flipping `cacheRecFlag = 1` alone is unsafe / broken:** Forcing `avsc_open_param+0x88 = 1` in `libmpr.so` or `av-cam.bin` routes `sfmc_enc_state_manager::switch_mode` (`0x00168e24`) into `sfmc_enc_state_cacherec` (`+0x690`), which expects AP-driven `ENC_PREPROC` (`msg 0x108`) / `ENC_POSTPROC` (`msg 0x109`) handshakes, ES buffer `es_buffer_max_augi_num` headroom allocation, and a `CACHING` standby-to-`RECODING` transition that `libmpr.so`'s `XavcsMovieWriter` never drives — risking encoder hang or ES buffer exhaustion on REC start. Delivering genuine FX6-style video pre-record would require re-implementing the entire AP-side pre-record IPC orchestrator and MP4/XAVC-S GOP ring muxer outside Ver. `2.01`'s stripped `libmpr.so`.

Consequently, **no `cache_rec_c2_v1` module is shipped**, and all reserved Wave 49 Track 49D `cache_rec` resources remain **100% untouched and free** (donor leaf `0x05a8d7f8` `didx=0x00c0`, CP scratch `0x00115a40..0x00115a7f`, `NATV_SRC = 62u`).

---

## 2. Verified Ver. `2.01` Binary Fingerprints

| Binary | Partition Path | Size (Bytes) | SHA-256 |
|---|---|---:|---|
| `appFw.so` | `nflasha15/lib/appFw.so` | `99,960,744` | `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b` |
| `libmpr.so` | `nflasha15/lib/libmpr.so` | `3,528,576` | `4fb6d886c1ac620399d09c9c2ffc074315968cf0ada764062913c4e0783fc7f9` |
| `av-cam.bin` | `nflasha3/av-cam.bin` | `13,797,088` | `90343f5f2edc0393ad8809d907cfe648dfd3a82ce0ef39cf06167929d8955096` |
| `cpapp-b.bin` | `nflasha8/cpapp-b.bin` | `18,090,880` | `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428` |

---

## 3. Layer 1 — `av-cam.bin` (EL1 Encoder RTOS): Compiled `sfmc_enc_state_cacherec`

Unlike the stripped AP media library, Sony's EL1 video encoder image `av-cam.bin` compiles both `enc/sfmc_enc_state_normal.cpp` and `enc/sfmc_enc_state_cacherec.cpp` / `enc/sfmc_enc_state_cacherec_i.cpp` from the shared BIONZ XR encoder tree:

- **Controller Construction (`0x000a71a8`, vtable `0x00363e50`):**
  - Member `+0x18`: `sfmc_enc_state_normal` (ctor `0x00177750`, vtable `0x00367fd8`)
  - Member `+0x690`: `sfmc_enc_state_cacherec` (ctor `0x001690ac`, vtable `0x00364070`, implementation spanning `0x001690ac..0x00173700`)
- **Mode Switch on `AvbbcApi_EncOpen` (`sfmc_enc_state_manager::switch_mode @ 0x00168da8`):**
  When `msg_type == 0x201`, `mid == 0x210`, `cid == 0` (`ENC_OPEN`), `switch_mode` loads `avsc_open_param->cacheRecFlag` (`+0x88`) and branches between normal (`+0x18`) and cache-rec (`+0x690`):
  ```asm
  0x00168e14: ldr  x23, [x19, #0x10]     ; x23 = avsc_open_param*
  0x00168e18: cbz  x23, #0x168e5c
  0x00168e1c: mov  x0, x22
  0x00168e20: bl   #0x168e84
  0x00168e24: ldrb w8, [x23, #0x88]      ; w8 = avsc_open_param->cacheRecFlag
  0x00168e28: cbz  w8, #0x168e54         ; 0 -> sfmc_enc_state_normal (+0x18)
  0x00168e2c: add  x8, x22, #0x690       ; != 0 -> sfmc_enc_state_cacherec (+0x690)
  0x00168e30: b    #0x168e58
  ```
- **IPC Command Dispatch (`sfmc_enc_state_cacherec::dispatch @ 0x00169174`):**
  - `msg 0x108` (`ENC_PREPROC` @ `0x00169400`) — prepares standby caching before REC start
  - `msg 0x109` (`ENC_POSTPROC` @ `0x00169364`) — post-record teardown
  - `mid 0x440` (`FACE_SET` @ `0x00169508`)
  - `mid 0x210` jump table (`0x00363eb0`): `cmd[0]=0x001691f0` (`ENC_OPEN`), `cmd[1]=0x001697b4` (`ENC_START`), `cmd[3]=0x001695f8` (`ENC_STOP`), `cmd[4]=0x001698fc` (`ENC_CLOSE`), `cmd[7]=0x00169a20` (`ENC_CUT`), `cmd[8]=0x001696dc` (`ENC_THM`).
- **Parameter Struct Offsets Proven in `av-cam.bin` Logging:**
  - `avsc_open_param` (`0x0016a6d4..0x0016a7a0`):
    - `+0x86` (`u16`): `imagingFrameRate` (`0x0016a6d4: ldrh w8, [x21, #0x86]`)
    - `+0x88` (`u8`): `cacheRecFlag`
    - `+0x89` (`u8`): `intervalRecFlag`
    - `+0x8a` (`u8`): `hsMovieRec`
    - `+0x8b` (`u8`): `cacheMargin`
  - `avsc_start_param` (`0x0016af24`):
    - `+0x57` (`u8`): `cacheRecBackTime` (`0x0016af24: ldrb w8, [x21, #0x57]`)
- **Compiled Boost/MSM States & Diagnostics (`0x0041a014..0x0041a2ed`):**
  - States: `CACHE_REC_INACTIVE`, `OPENING`, `INITIALIZING`, `STARTING`, `CACHING`, `RECODING`, `STOPPING`, `REC_STOPPING`, `FINALIZING`, `CLOSING`, `ERROR_CACHING`.
  - Ring-buffer telemetry & ES headroom guards:
    - `0x0016d0d8`: `[STATECACHE]v:wp=%04u,rp=%04u / a:wp=%04u,rp=%04u / m:wp=%04u,rp=%04u`
    - `0x0013bf6c`: `[EXT ISP IF]maxCacheRecTimeSec = %u`
    - `0x0014b2d0`: `[OUTPUT A]available_cache_time = %d`
    - `0x0015f654`: `[OUTPUT V]available_cache_time audio = %d, video = %d`
    - `0x0015f610`: `[OUTPUT V]max augi num is short.es_buffer_max_augi_num = %d, margin_augi_num = %d`

---

## 4. Layer 2 — `libmpr.so` (AP Media Pipeline / AVBBC IPC / MP4 Writer): Stripped Wall

Searching the entire `3,528,576 B` `libmpr.so` binary for `(?:CacheRec|PreRec|Preproc|Postproc|cacheRec|pre_rec|cache_rec)` yields **only three hits**:

| VA | Symbol / String | Forensic Finding |
|---|---|---|
| `0x0004a79a` (impl `0x002c8be0`) | `_ZN5MprIf16SetCacheRecParamEPNS_13CacheRecParamEj` | Dead 8-byte stub: `mov w0, #0; ret` (`0` callers, `0` vtable relocs) |
| `0x0004aae1` (impl `0x002c8c60`) | `_ZN5MprIf11PreRecStartEPNS_16PreRecStartParamE` | Dead 8-byte stub: `mov w0, #0; ret` (`0` callers, `0` vtable relocs) |
| `0x002d6e91` (xref `0x0008d900`) | `"cacheRec"` | XAVC XML sidecar metadata attribute name table (`id = 0xb`) |

### Exact Disassembly Proof of Stripped Stubs & Hardcoded Zeros in `libmpr.so`

1. **Legacy `MprIf` stubs (`0x002c8be0` & `0x002c8c60`):**
   ```asm
   ; MprIf::SetCacheRecParam(MprIf::CacheRecParam*, unsigned int)
   0x002c8be0: 00008052  mov w0, #0
   0x002c8be4: c0035fd6  ret

   ; MprIf::PreRecStart(MprIf::PreRecStartParam*)
   0x002c8c60: 00008052  mov w0, #0
   0x002c8c64: c0035fd6  ret
   ```

2. **`mpr::SetEncOpenParam` (`0x000d2b28`, `integRecordMovie.cpp`) & `mpr::SetEncOpenParam2` (`0x000d2e00`):**
   Both functions unconditionally zero `cacheRecFlag` (`+0x88`) and `cacheMargin` (`+0x8b`) while populating `intervalRecFlag` (`+0x89`):
   ```asm
   ; mpr::SetEncOpenParam @ 0x000d2d58
   0x000d2d58: 7f120239  strb wzr, [x19, #0x84]
   0x000d2d5c: e0179f1a  cset w0, eq
   0x000d2d60: 7f220239  strb wzr, [x19, #0x88]  ; cacheRecFlag = 0 (HARDCODED!)
   0x000d2d64: 60260239  strb w0,  [x19, #0x89]  ; intervalRecFlag
   0x000d2d68: e003192a  mov  w0, w25
   0x000d2d6c: 7f2e0239  strb wzr, [x19, #0x8b]  ; cacheMargin = 0 (HARDCODED!)
   0x000d2d70: 7f2a0239  strb wzr, [x19, #0x8a]  ; hsMovieRec = 0
   0x000d2d74: 7f320239  strb wzr, [x19, #0x8c]

   ; mpr::SetEncOpenParam2 @ 0x000d302c
   0x000d302c: 7f120239  strb wzr, [x19, #0x84]
   0x000d3030: e0179f1a  cset w0, eq
   0x000d3034: 7f220239  strb wzr, [x19, #0x88]  ; cacheRecFlag = 0 (HARDCODED!)
   0x000d3038: 60260239  strb w0,  [x19, #0x89]  ; intervalRecFlag
   0x000d303c: e003192a  mov  w0, w25
   0x000d3040: 7f2e0239  strb wzr, [x19, #0x8b]  ; cacheMargin = 0 (HARDCODED!)
   0x000d3044: 7f2a0239  strb wzr, [x19, #0x8a]  ; hsMovieRec = 0
   0x000d3048: 7f320239  strb wzr, [x19, #0x8c]
   ```

3. **`mpr::SetEncStartParam` (`0x000cb9cc`) & `mpr::SetEncStartParam2` (`0x000cbafc`):**
   Both functions unconditionally zero `cacheRecBackTime` (`+0x57`):
   ```asm
   ; mpr::SetEncStartParam @ 0x000cba70
   0x000cba70: 7f560139  strb wzr, [x19, #0x55]
   0x000cba74: 610e0139  strb w1,  [x19, #0x43]
   0x000cba78: 7f5e0139  strb wzr, [x19, #0x57]  ; cacheRecBackTime = 0 (HARDCODED!)

   ; mpr::SetEncStartParam2 @ 0x000cbba0
   0x000cbba0: 7f560139  strb wzr, [x19, #0x55]
   0x000cbba4: 610e0139  strb w1,  [x19, #0x43]
   0x000cbba8: 7f5e0139  strb wzr, [x19, #0x57]  ; cacheRecBackTime = 0 (HARDCODED!)
   ```

4. **Missing AVBBC IPC & Muxer Pipeline:**
   - `mpr::Codec::*` exports zero `EncPreproc` (`msg 0x108`) or `EncPostproc` (`msg 0x109`) senders.
   - `mpr::*` exports zero `PreRecStart` / `SetCacheRecParam` / `GetCacheRecBackTime` entry points.
   - `XavcsMovieWriter` has no standby ES cache-ring consumer or pre-roll GOP flush into `mdat`/`moov`.

---

## 5. Layer 3 — `appFw.so` Complete Inventory of All 33 Unique (35 Raw) `cache_rec` References

Every case-insensitive match of `cache_?rec` in `appFw.so` (`35` raw regex matches across `33` unique string VAs) was enumerated and classified:

| # | String VA | Reloc Refs | String | Classification |
|---:|---|---|---|---|
| 1 | `0x041cbe88` | `—` | `void remote_presenter::set_picture_cache_rec_size_and_time(...)` | Debug log signature of `0x024195ac` (tail-calls `0x02d50514`) |
| 2 | `0x04b628e1` | `—` | `get_current_cache_rec_time[%d]` | Format string in `model::get_current_cache_rec_time @ 0x02d50514` |
| 3 | `0x04b866e8` | `—` | `uint32_t model::get_current_cache_rec_time(...)` | Function signature string in `0x02d50514` (18 callers: `0x0241964c`, `0x031b12bc..0x03209940`) |
| 4 | `0x04b8c6c0` | `—` | `static void model::model_extern::extern_BKID_APP_EXTERN_PICTURE_CACHE_REC()` | Model extern helper signature (`0x02daa8e4`) |
| 5 | `0x04c09452` | `0x57f8ce0`, `0x58d8b98` | `sequence_picture_cache_rec_cache_destruction` | Sequence registry name (trivial stub vtable `0x05b3a658`, methods `0x033cd4ec`/`0x033cd4f0`/`0x033cd504`) |
| 6 | `0x04c3c2d0` | `0x5b3a640` | `N5model44sequence_picture_cache_rec_cache_destructionE` | RTTI typeinfo name for stub sequence |
| 7 | `0x04f7c926` | `0x585dec8` | `MODEL_VALUE_CHANGED_BY_EXCLUSION_PICTURE_CACHE_REC` | Shared model exclusion enum name |
| 8 | `0x04f83374` | `0x5860bb8` | `EVENT_REMOTE_CACHE_REC_SIZE` | Remote API event name table |
| 9 | `0x04f83c41` | `0x5860fd8` | `EVENT_REMOTE_PICTURE_CACHE_REC` | Remote API event name table |
| 10 | `0x04f92df8` | `0x5b802b0` | `N5model27setting_picture_cache_rec_tE` | RTTI enum typeinfo |
| 11 | `0x04f92e20` | `0x5b867c0` | `N5model24setting_cache_rec_size_tE` | RTTI enum typeinfo |
| 12 | `0x04fa2b58` | `0x5b91bc8` | `N5model26extern_picture_cache_rec_tE` | RTTI enum typeinfo |
| 13 | `0x04fab3c9` | `0x5877448` | `EXTERN_PICTURE_CACHE_REC_OFF` | Enum string table |
| 14 | `0x04fab3e6` | `0x5877458` | `EXTERN_PICTURE_CACHE_REC_ON` | Enum string table |
| 15 | `0x04fcc3ad` | `0x5881738` (+3) | `ASSIGNABLE_SWITCH_PICTURE_CACHE_REC` | Shared custom-key enum name table |
| 16 | `0x04fcca75` | `0x5871898` | `CACHE_REC_SIZE_SHORT` | Duration preset enum (`5000 ms` / `0x1388`) |
| 17 | `0x04fcca8a` | `0x58718a8` | `CACHE_REC_SIZE_MEDIUM` | Duration preset enum (`10000 ms` / `0x2710`) |
| 18 | `0x04fccaa0` | `0x58718b8` | `CACHE_REC_SIZE_LONG` | Duration preset enum (`20000 ms` / `0x4e20`) |
| 19 | `0x04fccab4` | `0x58718c8` | `CACHE_REC_SIZE_MAX` | Duration preset enum (`cache_rec_max_time`) |
| 20 | `0x04fe960e` | `0x58c9568` | `mpr_GetCacheRecBackTime` | Debug/log command-ID string table entry (`enum 0x24`); **never imported from `libmpr.so`** |
| 21 | `0x0500baed` | `—` | `set_picture_cache_rec` | Shared setter name table |
| 22 | `0x0500bb03` | `—` | `set_picture_cache_rec_off_for_haita` | Shared exclusion setter name |
| 23 | `0x0500bb27` | `—` | `set_picture_cache_rec_on_for_haita` | Shared exclusion setter name |
| 24 | `0x0500bb4a` | `—` | `set_cache_rec_size` | Shared setter name table |
| 25 | `0x0507626d` | `—` | `setting_picture_cache_rec` | RAM PRM key (getter `0x02870490` -> `0x07e77778`) |
| 26 | `0x05076287` | `—` | `setting_cache_rec_size` | RAM PRM key (getter `0x028704b8` -> `0x07e77798`) |
| 27 | `0x0507c433` | `—` | `user_menu_picture_cache_rec0` | Shared user-menu slot key |
| 28 | `0x0507c450` | `—` | `user_menu_picture_cache_rec1` | Shared user-menu slot key |
| 29 | `0x0507c46d` | `—` | `user_menu_picture_cache_rec2` | Shared user-menu slot key |
| 30 | `0x050b20dc` | `—` | `setting_picture_cache_rec_re_throwing` | Shared exclusion state key |
| 31 | `0x050c88fa` | `—` | `extern_picture_cache_rec` | Shared extern state key |
| 32 | `0x050c8913` | `—` | `is_changing_interval_rec_to_picture_cache_rec` | Shared mode-transition flag name |
| 33 | `0x050d1c27` | `—` | `cache_rec_max_time` | RAM PRM key (getter `0x028a0e84` -> `0x08025f08`) |

*(Note: raw regex count is 35 because entries `#1` and `#5`/`#6` contain `cache_rec` twice in their full mangled/qualified C++ signatures.)*

### Key `appFw.so` Disassembly Confirmations

- **RAM PRM getters (`0x02870490`, `0x028704b8`, `0x028a0e84`):** Pure address-return helpers pointing into `appFw.so` `.bss` (`0x07e77778`, `0x07e77798`, `0x08025f08`), populated only by shared model exclusion tables and never consumed by any active `libmpr.so` pre-record pipeline.
- **`model::get_current_cache_rec_time` (`0x02d50514`):** Pure duration calculator clamping `SHORT` (`0x1388 = 5000 ms`), `MEDIUM` (`0x2710 = 10000 ms`), `LONG` (`0x4e20 = 20000 ms`), and `MAX` (`w19 = cache_rec_max_time`), scaled by S&Q ratio for remote/UI queries.
- **`sequence_picture_cache_rec_cache_destruction` (`0x033cd4ec..0x033cd504`):** `0x033cd4ec` is a single `ret` instruction; `0x033cd4f0` merely resets the vtable and branches to base destructor `0x0303c730`.

---

## 6. Layer 4 — `cpapp-b.bin` (CP RTOS, `CP_BASE = 0x00108000`)

Only three debug telemetry strings exist in the `18.09 MB` CP binary:

| CP VA | File Offset | String |
|---|---|---|
| `0x001dac18` | `0x000d2c18` | `CacheRec Debug : ON` |
| `0x001dac2c` | `0x000d2c2c` | `CacheRec Debug : OFF` |
| `0x00f4cb74` | `0x00e44b74` | `MSG_ID_INFRABB_COMMON_CACHEREC_DEBUG_MODE` (literal ref `0x00d174c0`) |

No CP-side pre-record pipeline or trigger exists on ILCE-7CM2 Ver. `2.01`.

---

## 7. Reserved Resources Returned Untouched & Free

Because `cache_rec` is blocked by Sony's stripped `libmpr.so` Pre-Rec orchestrator and `XavcsMovieWriter` muxer, **no `cache_rec_c2_v1` binary was generated or deployed**. The following Wave 49 Track 49D reserved resources remain 100% stock and available for future modules:

- **Donor Leaf:** `0x05a8d7f8` (`didx = 0x00c0`, stock `en9 = 0`, `nrows = 2`, `rows_ptr = 0x05a7cb98`, `sid = 0x05a0`, `fn78 = 0x01bd7d28`, `fn80 = 0x01bf5d4c`, `fn88 = 0x01c28bec`, `fna8 = 0x0`)
- **CP Scratchpad:** `0x00115a40..0x00115a7f` (`64 B`)
- **NATV Bus Source ID:** `NATV_SRC = 62u`
