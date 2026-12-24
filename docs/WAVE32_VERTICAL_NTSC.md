# Wave 32 Community Parity Module — `vertical_ntsc_c2_v1`

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, `appFw.so` SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`)  
**Architecture:** Freestanding AArch64 Level 36/37/38 Volatile RAM Module (`DT_SONAME=libJit.so`, `0 B` AP RX cave, `0 B` CP RX cave, `0` NAND writes, `0` NVRAM writes, `0` paid commercial licenses, `0%` brick risk).

---

## 1. Native Vertical Display Orientation (`Setup -> Display Option -> Vertical Display`)

### Verified Ver. `2.01` Firmware Layout
- **Sole ILCE-7CM2 (`PP`) Leaf:** `0x05A19A90` (`didx=0x0418`, `grp=1035=0x040B`, `sid=0x07E3`, title UXC `0x02008C86` `"Vertical Display"`, `nrows=2`, `rows=0x059C0F68`).
- **Parent Menu Group:** **Tab 7 G06** (`0x051F3870`, `gid=54`, UXC `0x02006045` `"Display Option"`, `n_items=9`):
  - Stock visible (`en9 == 1`) children: **`7`** (`vis_stills=7`, `vis_movie=7`)
  - Post-unhide visible (`en9 == 1`) children: **`8`** (`vis_stills=8`, `vis_movie=8`, strictly `<= 18` cap and `<= 20` Sony `x24` list limit!)
- **Alternate-Model Duplicate Leaf Untouched:** `0x05A28AE8` (`didx=0x041C`, Tab 7 G07 `0x051F3B50`, `gid=55`, `0` stock visible items) is **never modified** (`en9` stays `0`) — zero duplicate menu entries or leaks.
- **Native Rows (`0x059C0F68`, `0x059C1020`):**
  - Row 0 (`0x059C0F68`): `alias=3148` (`0x0C4C`), `idx60=0` (`VERTICAL_DISPLAY_ON`), `en9 @ 0x059C0F9A`
  - Row 1 (`0x059C1020`): `alias=3149` (`0x0C4D`), `idx60=1` (`VERTICAL_DISPLAY_OFF`), `en9 @ 0x059C1052`

### Volatile RAM Callback Engine (`pb_block`, `1,088 B`, `248` insns)
All 5 PT_GNU_RELRO callbacks on `0x05A19A90` (`+0x70 cond`, `+0x78 get`, `+0x80 set`, `+0x88 commit`, `+0xA8 avail`) are redirected to an anonymous RX `mmap` PIC block (`0` ADRP, `0` LSE, `0` FP/SIMD regs, lock-free `vntsc_get()`):
- **Volatile `.bss` State Only:** Updates `appfw + 0x07E732B8` (getter `0x0286CAA0`, 20 live consumers including `0x01E4C5E4`), mirror `appfw + 0x07E732C0`, and aligned shadow pointer `*(0x07E732C0 + 0x08)` **without** calling Sony's NVRAM persistence journal.
- **Guarded Live Screen-Orientation Refresh:** Invokes `appfw + 0x02506218(0x07E3)` (`notify_sid -> 0x02506054(0x07E3, 1)`) strictly after validating prologues and Sony's two observer-registry ready bytes (`0x07E4E608 && 0x07E4E5E8`), refreshing live orientation on physical cameras while safely deferring in minimal QEMU stubs.
- **TC/U-Bit Mutual Exclusion Guard (`0x0064FD`):** Reads `appfw + 0x07E732D8` (`setting_tc_ub_disp_setting`, `sid=0x07E4`, getter `0x0286CAC8`: `0=Counter`, `1=TC`, `2=U-Bit`). When `TC` or `U-Bit` is active, `vntsc_avail()` returns `1` (greyed out) and updates meta avail bytes `+0x14/+0x15=1, +0x16=0`; `vntsc_commit(ON)` safely refuses and forces `OFF` (`1`) while `commit(OFF)` always succeeds.
- **Zero-Collision Dynamic `en9` Ownership:** Static `pb_ds` guards touch only invariant leaf/row fields (strictly disjoint from `sleeper_pack_c2_v1` and `big6_pro_c2_v1`). On Level 37 Apply, the loader flips `en9: 0 -> 1` on `0x05A19ACE`/`0x059C0F9A`/`0x059C1052` ONLY if currently `0` and records ownership in `owned_en9_mask`; Level 38 Put-Back restores ONLY owned bits. Thus `vertical_ntsc_c2_v1` works both **standalone** (full unhide + restore to `0`) AND **coexisting with `sleeper_pack_c2_v1` + `big6_pro_c2_v1`** (`0` collisions across all `162` peer `appFw.so` headers!).

---

## 2. Skip `"Running on NTSC."` / `"Running on PAL."` Wake-Resume Popup

### Verified Ver. `2.01` `REP_BOOT` (`0x02060DCC`) Branch Patches (`0 B` RX Cave)
- **Site A (`0x020617A4`, Normal Path):** `0x540007C1` (`b.ne #0x206189c`) -> `0x1400003E` (`b #0x206189c`), guarded by `0x0206179C` (`8 B`).
- **Site B (`0x02061D08`, Suspend-to-RAM Wake / Power-Switch Resume Path):** `0x54000641` (`b.ne #0x2061dd0`) -> `0x14000032` (`b #0x2061dd0`), guarded by `0x02061CF8` (`16 B`).
- Both writes execute with `dc cvau` + `dsb ish` + `ic ivau` + `dsb ish; isb` I-cache maintenance and bit-exact Level 38 Put-Back restoration.
- **Honest Cold-Boot Scope Boundary:** Because `REP_BOOT` executes during cold battery-insertion boot *before* USB volatile RAM modules are loaded, this volatile RAM patch suppresses the `"Running on NTSC."` / `"Running on PAL."` popup on **every Suspend-to-RAM wake and power-switch cycle** (preserved all day by `911 ms` Wake-Heal) while keeping signed NAND and NVRAM 100% factory stock (`0%` brick risk).

---

## 3. Staged Binaries & 5-Stage Verification Summary

| Artifact | Size | SHA-256 |
|---|---:|---|
| `libJit_c2_level36_vertical_ntsc_c2_v1.so` | `9,360 B` | `f214f5e5c73efc469d9b4289023bd76b53822008a834a393f32b9f7d39aab84f` |
| `libJit_c2_level37_vertical_ntsc_c2_v1.so` | `11,880 B` | `1c7c010a4dc5a8577339675d6fd74dffb14ab1a3d0d12994c846e2b6f108c071` |
| `libJit_c2_level38_vertical_ntsc_c2_v1.so` | `11,360 B` | `60efda6b7463f00154c6074e1cf6b4c973863339d1a0fa28adef2e8ba561383d` |
| `pb_block` (AArch64 PIC, `248` insns) | `1,088 B` | `62d4c69f6ab2009e07fcf9da0b91fb9e3c7fafe274a33a32163a636f2f83617d` |

1. **Unit Tests (`-O2 -Wall -Wextra -Werror`):** `72/72` PASS on Windows Host x86_64, `72/72` PASS on WSL2 Native GCC x86_64, `72/72` PASS on WSL2 `qemu-aarch64-static` Cortex-A53.
2. **ELF / Capstone ISA / Clean-Room Audit:** `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef dynsyms, `<= 11,880 B` (`<= 65,520 B`), `0` ADRP, `0` LSE, `0` FP/SIMD regs, `0` `pwrite64` in L36, `0` NVRAM addresses/strings, `0` clean-room leaks.
3. **Collision & Static Anti-Leak Audit:** `0` collisions across `162` peer `appFw.so` headers (`$KIT` + `$TEST` + Wave 31/32 staged modules including `w32_build_hw_ctrl` & `w32_build_rawstack_v3`), `0` firmware stock mismatches, `0` static live-leaf row leaks.
4. **Protocol Selftest (`c2_level_run --selftest`):** `3 × 36/36` PASS (L36/L37/L38).
5. **WSL2 Layer-1 QEMU Coexistence:**
   - **Wave 32 Stack** (`vertical_ntsc_c2_v1` + `cinema_lab` + `xpan_cp` + `xpan_stills` + `session_snap` + `lang_unlock` + `hw_cinema_ctrl` + `cinema_lab_label`): `all_ok=True`, `reapply_all_ok=True`, `pb_callbacks=6/6` (`0x5a19a90` `didx=0x418` `2/2`), `menu_walker=True` (`1425` leaves, `5865` rows, `0` errs), `bounds_ok=True`, `leaks_ok=True`, `appfw_restored=True`, `cp_diff=0 B`.
   - **Sleeper + Big6 Coexistence Stack** (`sleeper_pack_c2_v1` + `big6_pro_c2_v1` + `vertical_ntsc_c2_v1`): `all_ok=True`, `reapply_all_ok=True`, `appfw_restored=True`, `leaks_ok=True`, `bounds_ok=True`.
