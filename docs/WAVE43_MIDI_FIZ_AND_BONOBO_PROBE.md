# Wave 43 Track 4: Zero-Motor USB-C MIDI / HID Cinema FIZ Deck (`midi_fiz_c2_v1`) & Read-Only Bonobo BIS / Pixel Shift Silicon Probe (`--bonobo-probe`)

**Target Hardware / Firmware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`appFw.so` SHA-256 `2ea02f7e...`, `libObj.so` SHA-256 `c0897d72...`, `cpapp-b.bin` base `0x00108000`, Linux `4.9.337-scel+ SMP preempt mod_unload aarch64`).  
**Scope:** 100% Volatile RAM-only (`0` NAND, `0` NVRAM, `0` `/tmp/`, `0` `LICENSE_TYPE_*`, `0 B` AP/CP RX caves). Cold boot restores 100% stock Sony firmware.

---

## Deliverable 1: Zero-Motor USB-C MIDI / HID Cinema FIZ Deck (`midi_fiz_c2_v1`)

Opt-in Cinema Lab Frontier module (`--midi-fiz`, `Tab 0 G04 #17` under `Cinema Lab: Frontier`) enabling smooth, velocity-damped **motorless E-mount Focus Pull, Iris, ISO, Shutter, White Balance, Film Recipes, Scopes, A-B Hard Stops, and REC Trigger** from any standard `$25` USB-C MIDI knob controller, Behringer X-Touch Mini, or jog wheel plugged straight into the camera's USB-C port.

### 1.1 Ver. 2.01 Signed Kernel Module Dependency Chain (13 `.ko`, `0 rmmod`)
Sony Ver. `2.01` already ships all required signed USB-MIDI and HID kernel modules under `/usr/kmod/` (verified from ELF `.modinfo` in `nflasha15_unpacked/kmod/`, all `vermagic=4.9.337-scel+ SMP preempt mod_unload aarch64`). Loaded on demand via `SYS_finit_module` (`nr = 273`, skipping modules already present in `/proc/modules`, never calling `rmmod`):

1. `xhci-hcd.ko` (`xhci_hcd`)
2. `xhci-plat-hcd.ko` (`xhci_plat_hcd`)
3. `soundcore.ko` (`soundcore`)
4. `snd.ko` (`snd`)
5. `snd-timer.ko` (`snd_timer`)
6. `snd-seq-device.ko` (`snd_seq_device`)
7. `snd-rawmidi.ko` (`snd_rawmidi`)
8. `snd-usbmidi-lib.ko` (`snd_usbmidi_lib`)
9. `snd-pcm.ko` (`snd_pcm`)
10. `snd-hwdep.ko` (`snd_hwdep`)
11. `snd-usb-audio.ko` (`snd_usb_audio`)
12. `input.ko` (`input`)
13. `usbhid.ko` (`usbhid`)

### 1.2 Exclusive Ver. 2.01 Donor Leaf & Orphan Row Allocation (0 Collisions, 0 Leaks)
Gold Wave 40 Radio-List Archetype (`0 B` AP/CP RX cave):

| Resource | Ver. 2.01 Value | Verification |
|---|---|---|
| Donor Leaf `didx` / `VA` | `0x0319` @ `0x05A3C4B8` | `en9 = 0 -> 1`, `scr = (0x02E1, 0x04B7)`, `stmv = [1, 1]`, `cond = 0x01BF20E0`, `sub_link = 0x0B81`, relocated stock `commit (+0x88) == 0x01C2A9EC` (`grp=780`, `sid=0x0730`), `0` Tab 0..7 refs, all container parents `vis4c == 0 && vis4e == 0` |
| Group ID / SID | `grp = 624` (`0x3DF8D40`), `sid = 0x06E6` | Audited in `audit_dead_donor_leaf` |
| Orphan Rows | `0x01A9 r[64..69]`, `ROW_BASE_VA = 0x059A19B8` | `6` rows (`0xB8 B` each), aliases `[1514..1519]`, RB-tree `416 -> 624`, `0` shared rows across all 1,425 leaves |
| `NATV` Source ID | `NATV_SRC_MIDI_FIZ = 59u` | Defined in `tools/src/natv_card_bus.h` |
| Peer HUD Magic | `'MFIZ'` (`0x5A49464D`) @ `H.data + 0x0200` | 64-byte lock-free telemetry block |

### 1.3 Six Radio-List Rows & `NATV` v1 UI Surfaces
- **Row 0 (`1514`) — `Off`:** Stops worker cleanly, closes `/dev/snd/midiC*D*` rawmidi FD (`midi_fd_open == 0`), unmaps scratch (`mmap_live == 0`), clears `NATV` card/strip & pill, leaves kmods safely idle (`0 rmmod`).
- **Row 1 (`1515`) — `Probe USB-C MIDI` (100% Read-Only):** Opens detected `/dev/snd/midiC*D0` non-blocking (`O_RDONLY | O_NONBLOCK`) and displays detected device path + live incoming MIDI status/CC/Note/PitchBend values on `NATV_KIND_CARD_CENTER`. **Zero camera motor or exposure writes.**
- **Row 2 (`1516`) — `Focus + Iris FIZ`:** Maps CC1 / 14-bit PitchBend -> velocity-damped E-mount Focus Pull (`PID 0x4020`), CC2 -> Aperture/Iris Dial (`PID 0x40AE`), CC3 -> volatile ISO (`PID 0x4029`), Note 60 / CC64 -> REC Toggle (Movie OSAL `0x1C` / Stills S2 `PID 0x4038`/`0x4039`). Publishes persistent corner pill `"MIDI FIZ * ACTIVE"`.
- **Row 3 (`1517`) — `Cinema 8-Knob Map`:** Full 8-knob cinema mapping (CC1 Focus, CC2 Iris, CC3 ISO, CC4 Shutter `PID 0x401C`, CC5 WB Kelvin `PID 0x4006`, CC6 Film Recipes `FRCP`, CC7 Scopes `SCOP`, CC8/Note 60 REC Toggle). Every CC, Note, channel, invert flag, and focus damping gain is overrideable via `/PRIVATE/CINEMALAB/MIDI.CFG`.
- **Row 4 (`1518`) — `FIZ + A-B Hard Stops`:** Reads live Focus Rack `FCRK` A and B marks + E-mount lens position (`PID 0x414D`) and strictly soft-clamps incoming Focus CC / PitchBend targets inside `[min(A, B) .. max(A, B)]` (`0` overshoot steps), rendered live on `NATV_KIND_STRIP_BOTTOM` with `NATV_F_RULER_MODE` (`meter_l` = Mark A, `meter_aux` = live Focus position, `meter_r` = Mark B).
- **Row 5 (`1519`) — `Live CC Monitor` (100% Read-Only):** Live `NATV_KIND_STRIP_BOTTOM` bar meter + channel/CC/value readout (`0` camera writes); pressing `[MENU]` minimizes cleanly to the `"MIDI CC * MON"` corner pill.

### 1.4 Verified Ver. 2.01 Camera IPC & Hardware Interfaces
All call sites are protected by Ver. `2.01` instruction prologue verification before invocation:
- **Focus Position / Lens ID (`PID 0x414D` @ `0x034CF548`)** & **Focus Pull Step (`PID 0x4020` @ `0x034CF348`):** Bounded `step in 1..64`, `dir 0=Far / 1=Near`, pure-integer Q8 velocity-damped cinema focus curve (`mfiz_focus_tick`).
- **Aperture / Iris Dial (`PID 0x40AE` @ `0x034CC108` -> `0x03544B08`, `sequence_set_iris_dial`):** 1-click aperture dial stepping `{ u32 seq_hdr, u32 pad4, u32 dir }`.
- **Shutter Speed Step (`PID 0x401C` @ `0x034CD208`):** Relative shutter click stepping `{ u32 seq_hdr, u32 steps, u32 dir }`.
- **Volatile ISO (`PID 0x4029` @ `0x034CD088`):** Syncs volatile ISO index (`5..35`, ISO 50..51200) + all 13 companion PRMs + observer notify/flush (`0` NVRAM).
- **Volatile White Balance Kelvin (`PID 0x4006` @ `0x034CCE88`):** Mode `11` (`Color Temp`), `2500..9900 K` in `100 K` steps (`0` NVRAM).
- **Peer Commits:** Film Recipes `FRCP` (`0x05A534F0`, aliases `3244..3253`) & Scopes `SCOP` (`0x05A196D0`, 5-step aliases `{3166, 3167, 4734, 1542, 4735}`).
- **REC Trigger:** Movie REC via OSAL `0x1C` tact pulse (`0x01660060` / `0x0165EAD0` / `0x01660350`), Stills S2 press/release via `PID 0x4038` (`0x034D1588`) / `PID 0x4039` (`0x034D15C8`).
- **Strict 0-NAND SD Config Loader:** Reads optional `<drv>:/PRIVATE/CINEMALAB/MIDI.CFG` exclusively via Ver. `2.01` `libInfraFsys.so` (`Fsys_GetMountDrives`, `Fsys_GetDriveLetter`, `Fsys_Open`, `Fsys_Read`, `Fsys_Close`), validating removable SD block devices (`/dev/mmcaa..mmccd`, `/dev/mmca..mmcc`, `/dev/mssdadp0..1`) + slot table `0x07E5D0F8`, failing closed if `drv == 0` or `libInfraFsys.so` is partial. Supported keys:
  - `CHANNEL=0..16` (`0` = omni)
  - `CC_FOCUS`, `CC_IRIS`, `CC_ISO`, `CC_SHUTTER`, `CC_WB`, `CC_RECIPE`, `CC_SCOPE`, `CC_REC` (`0..127`)
  - `NOTE_REC=0..127`
  - `FOCUS_GAIN=1..16`, `FOCUS_DEADZONE=0..8`, `INVERT_FOCUS=0|1`, `INVERT_IRIS=0|1`, `USE_PITCHBEND=0|1`

### 1.5 Build Artifacts & Verification Summary (`midi_fiz_c2_v1`)
Staged under `.build_work/build_midi_fiz_v1/`:

| Artifact | Size | Free Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `libJit_c2_level36_midi_fiz_c2_v1.so` (L36 Read-Only Check) | `39,912 B` | `25,608 B` | `d7b04766b1b14a4b57fd94bbc50160d5d5d4e847a13db0ad8f1c33d2351922c1` |
| `libJit_c2_level37_midi_fiz_c2_v1.so` (L37 Apply) | `41,896 B` | `23,624 B` | `600930252df8e4a496adf84bd2b31b47d772757d8d753ae7e1e75ef23e67f2dd` |
| `libJit_c2_level38_midi_fiz_c2_v1.so` (L38 Put-Back) | `41,568 B` | `23,952 B` | `92c4ed1a03676c9cc4cde1404c5305b1f92bac9d9ead8c5698a300e1fda1eb12` |

- **PIC Block Audit:** `28,848 B` total (`code=0x40..0x61d8`, `rows_off=0x6c60`), `0` `R_AARCH64_ABS64/RELATIVE` across `322` relocs, `0` ADRP, `0` ARMv8.1 LSE, `0` FP/SIMD insns/regs, `0` NVRAM, `0` `/tmp/`, `0` `LICENSE_TYPE_*`, `0` Section 1B internal ASCII pointers, `0` `pwrite64` in L36, lock-free `mfiz_get()`, `0` collisions across 116 existing `appFw.so` headers.
- **C Unit Tests (`tools/tests/test_midi_fiz_v1.c`):**
  - Host Zig CC (`-Wall -Wextra -Werror`): **207/207 PASS**
  - Ubuntu WSL GCC (`-Wall -Wextra -Werror`): **207/207 PASS**
  - WSL2 QEMU AArch64 Cortex-A53: **207/207 PASS**
  - Apple Silicon Mach-O (`test_macos_macho_compile.py --static-only` + `ziglang cc -target aarch64-macos -c -Werror`): **PASS**
- **Kit & Layer-1 QEMU Gates:**
  - `c2_level_run --selftest`: **36/36 x 3 PASS** (L36, L37, L38)
  - Solo Layer-1 QEMU Smoke + Menu Walker: **`all_ok=True`**, `menu_walker ok`, `live_leaf_leaks=0/962`, `didx=0x0319` `transitions=6/6`, `labels=6/6`, clean L38 putback (`appfw_text_restored=True`, `cp_diff_bytes=0`).

---

## Deliverable 2: Read-Only Bonobo BIS / Pixel Shift Live Silicon Probe (`--bonobo-probe`)

### 2.1 Instruction-Exact `cpapp-b.bin` Proof: Why Turning Pixel Shift ON Physically Snaps the Sensor Upward
The user physically observed the a7C II image sensor visibly jump/shift upward the instant Pixel Shift was toggled ON — even before half-pressing or firing the shutter. Disassembly of Ver. `2.01` `cpapp-b.bin` (`CP_BASE = 0x00108000`) proves the exact end-to-end execution chain on the coprocessor:

1. **AP -> CP Pixel Shift Mode Toggle (`SET_TRINITY_MODE @ 0x00359E88`):**
   ```asm
   0x00359e88: ldrb   r1, [r0, #8]          ; incoming Pixel Shift (TRINITY) mode from AP
   0x00359e8a: movw   r0, #0xa720
   0x00359e8e: movt   r0, #0x165            ; r0 = 0x0165A720
   0x00359e92: str.w  r1, [r0, #0x180]      ; *(u32*)0x0165A8A0 = TRINITY mode
   ```
2. **CamCore State Propagation (`0x00329C0E`) & BIS Parameter Builder (`0x0033E214..0x0033E316`):**
   - `0x00329c0e..0x00329c18` loads `*(u8*)0x01AD4630` (TRINITY active/shot state) into `[fp, #0x261]`.
   - `0x0033e2c6..0x0033e316` checks `[r5, #0x574]` and `[r5, #0x261]`, reads `*(u8*)0x01AD4682` (`1 -> r6=1`, `2 -> r6=0`), and stores into `[r4, #0xD5]` & `[r4, #2]` (with override from `*(u8*)0x01AA44CF` at `0x0033e2fe..0x0033e30c`), populating the live BIS control packet at `0x0171AA38`.
   - In parallel, `0x00AB44AA..0x00AB44C0` copies `*(u8*)0x01B1B78A` into `*(u8*)(0x0171AA38 + 0x6F)` (the live PSMS flag `pkt[+0x6F]`), and `0x00AB43EC..0x00AB4434` loads `0x01A09F2C` (`BKID 0x000f0028` Cartesian Mode 1 override `+0x0A/+0x0C/+0x0E/+0x10`) into `[0x0171AA38 + 0x8A/8C/8E]`.
3. **BIS DSP Operating Mode Selector (`0x00AA867C..0x00AA869A` & `0x00AA87FC..0x00AA8814` -> `*(u8*)0x01B1AFF6`):**
   ```asm
   0x00aa867c: bl     #0xaa975c             ; read pkt[+0x6F] (PSMS active flag at 0x0171AA38+0x6F)
   0x00aa8680: cbz    r0, #0xaa8686         ; if pkt[+0x6F] == 0, check centering nibble
   0x00aa8682: movs   r0, #4                ; MODE 4 = PSMS (Pixel Shift Multi Shooting)
   0x00aa8684: b      #0xaa8692
   0x00aa8686: bl     #0xaa93e4             ; read *(u8*)(0x0171AA38 + 2) & 0xF0
   0x00aa868a: cmp    r0, #0x20             ; centering request?
   0x00aa868c: bne.w  #0xaa87fc             ; secondary centering gate (0x00aa87fc..0x00aa8814 -> bne 0xaa8690)
   0x00aa8690: movs   r0, #6                ; MODE 6 = ACTIVE CENTERING
   0x00aa8692: movw   r1, #0xaff6
   0x00aa8696: movt   r1, #0x1b1            ; r1 = 0x01B1AFF6
   0x00aa869a: strb   r0, [r1]              ; commit live BIS DSP mode (4 or 6)
   ```
4. **PSMS 3-Coil Hall Target Generator (`0x00AA8830..0x00AA8940` -> `0x01A05E40`):**
   - Reads shot index `*(u32*)(0x0171AB20 + 0x0C)` via `bl #0xaa9898` (`0x00aa8830`), computes `(dy, dx) in {0..3}` (`r5`, `r8`), loads per-unit signed `i8` 3-coil Hall gains from `BKID 0x000f0025` at `0x01A0962C + 0x70/71/72` (`Y_L`, `Y_R`, `X`), multiplies (`smulbb`), shifts left by `*(u8*)(0x01A059F8 + 0x8D)` or default `<< 13` (`0x00aa8910..0x00aa8930`), stores `Target0/1/2` to `0x01A05E40 + 0/4/8`, and writes coordinate space `Mode = 2` at `0x01A05E4C` (`0x00aa893c: movs r0, #2; strb r0, [r1, #0xc]`).
5. **40-Byte Bonobo `0x39` SPI Command Packet (`0x00418D96..0x00418E0A` -> `0x0171A7F0` via `0x00AA836C`):**
   ```asm
   0x00418d9a: movs   r1, #0x39 ; strb r1, [r0]       ; pkt[+0x00] = 0x39 Bonobo SPI opcode
   0x00418da2: movs   r4, #8    ; strb r4, [r0, #1/2] ; pkt[+0x01..+0x02] = 0x08, 0x08
   0x00418db0: ldrb   r4, [r0, #0xc] -> [0x0171A7F3]  ; pkt[+0x03] = Coord Mode (1=Cartesian, 2=3-Coil)
   0x00418dbc..0x00418dda -> [0x0171A7F4..0x0171A7FF] ; pkt[+0x04..+0x0F] = Target0, Target1, Target2
   0x00418ddc..0x00418de6 -> [0x0171A800]             ; pkt[+0x10] = *(u8*)0x01B1AFF5 (subctrl)
   0x00418de8..0x00418df2 -> [0x0171A801]             ; pkt[+0x11] = *(u8*)0x01B1AFF6 (DSP mode: 1/2=IS, 4=PSMS, 6=Centering)
   0x00418df4..0x00418dfe -> [0x0171A802..0x0171A803] ; pkt[+0x12..+0x13] = *(u16*)0x01AC293A
   0x00418e00..0x00418e0a -> [0x0171A804]             ; pkt[+0x14] = *(u8*)0x01B1B64C
   ```
6. **Physical Mechanism:** When SteadyShot is OFF/idle, the sensor stage rests downward against its mechanical gravity stop below the optical axis. The instant Pixel Shift is toggled ON, `cpapp-b.bin` immediately commands Bonobo DSP **`Mode 6` (Active Centering via `0x00AA8690`)** / **`Mode 4` (PSMS via `0x00AA8682`)** inside the `0x39` SPI packet (`0x0171A7F0`), energizing the `Y_L` & `Y_R` vertical voice coils to visibly snap/lift the sensor upward to `(0, 0)` optical center. Whether a live retail a7C II holds non-zero per-unit factory NVRAM Hall gains at `0x01A0962C+0x70..+0x72` (unlike the `00 00 00` placeholder in generic `CX89700_ALLLANG.bin`) is answered directly and non-destructively by `--bonobo-probe`.

### 2.2 Read-Only `--bonobo-probe` Tooling (`tools/dump_wave10_telemetry.py`)
Added `--bonobo-probe` and `--bonobo-file <path>` to `tools/dump_wave10_telemetry.py` using a freestanding `6,512 B` read-only AArch64 helper (`libJit_c2_level36_bonobo_probe_c2_v1.so`, staged in `.build_work/bonobo_probe/`, `DT_SONAME=libJit.so`, `0 DT_NEEDED`, `0 pwrite64`, `0 PROT_WRITE`, `0 O_RDWR` on `/dev/mem`, `0` LSE, `0` FP/SIMD, strictly `sen_dma_transfer(0, ...)` direction 0 only, guarded by 4-word Ver. `2.01` `libsencore.so` prologues):

| Page | CP Address | Decoded Registers |
|---|---|---|
| 1/7 | `0x01A08000` | `0x01A0850C`: `BKID 0x000f0001` backend selector (`0x0066` = Bonobo DSP) |
| 2/7 | `0x01A09000` | `0x01A0962C+0x70..+0x73`: live `BKID 0x000f0025` `Y_L/Y_R/X` signed `i8` Hall gains + `0x01A09F2C`: `BKID 0x000f0028` Cartesian Mode 1 override (`+0x0A/+0x0C/+0x0E/+0x10`) |
| 3/7 | `0x01A05000` | `0x01A05E40`: `Target0/1/2` (`i32`) + `Mode` (`1/2`) + `0x01A059F8+0x8D` PSMS shift |
| 4/7 | `0x01B1A000` | `0x01B1AFF5/6/8`: sub-control, live BIS DSP operating mode (`1/2=IS`, `4=PSMS`, `6=Centering`), centering trigger |
| 5/7 | `0x0171A000` | `0x0171A7F0`: live 40-byte Bonobo `0x39` SPI packet + `0x0171AA38` (`+0x02`, `+0x6F`, `+0x8A/8C/8E`) + `0x0171AB20+0x0C` PSMS shot index |
| 6/7 | `0x0165A000` | `0x0165A8A0`: `TRINITY` Pixel Shift mode |
| 7/7 | `0x01AD4000` | `0x01AD4630` & `0x01AD4682`: `TRINITY` active/shot state & BIS builder override |

**Usage (zero USB writes):**
```powershell
# Offline self-test (synthetic retail & stock Bonobo packets + RO .so audit + simulated camera)
python -B tools/dump_wave10_telemetry.py --bonobo-probe --selftest

# Dry-run plan (no USB)
python -B tools/dump_wave10_telemetry.py --bonobo-probe

# Live 100% read-only probe on camera (0 RAM writes, 0 IBIS writes)
python -B tools/dump_wave10_telemetry.py --bonobo-probe --go

# Decode a saved capture offline
python -B tools/dump_wave10_telemetry.py --bonobo-file <path/to/bonobo_probe_c2_v1_readcheck_result.txt>
```

**Verification Results:**
- `tools/dump_wave10_telemetry.py --bonobo-probe --selftest`: **PASS** (`6,512 B` `.so`, `SHA256=604c007d548fda3b...`, 0 writes Capstone-audited, 3 synthetic cases + simulated camera 1/1 PASS).
- `tools/dump_wave10_telemetry.py --selftest`: **PASS** (**53/53** existing Level 36 telemetry libraries + `midi_fiz_c2_v1` decoder + Bonobo BIS/PSMS probe 100% PASS).
