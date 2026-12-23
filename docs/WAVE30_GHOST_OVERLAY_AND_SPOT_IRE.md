# Wave 30 Track 2 — Continuity Ghost / Onion-Skin Overlay, Split-Wipe Compare, Edge-Diff Alignment & Live Spot IRE / Stop Meter (`ghost_overlay_c2_v1`)

> **Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, `appFw.so`, ARMv8.0-A Cortex-A53)  
> **Suite Placement:** `Cinema Lab: Tools` (`Tab 0 G02`) Slot `#15` of `18` (`Ghost & Spot IRE`)  
> **Lifecycle Levels:** `Level 36` (read-only Check), `Level 37` (volatile RAM Apply), `Level 38` (full Put-Back)  
> **Safety Boundary:** `0 B` AP RX cave · `0 B` CP RX cave · `0` `libObj` vtable hooks · `0` NVRAM writes · `0` NAND writes · `0` paid commercial licenses · `100%` Read-Only LiveView DMA (`dir == 0`)

---

## 1. Overview & Industry-First Capabilities

`ghost_overlay_c2_v1` brings four external-monitor cinema tools natively into the a7C II's EVF and rear LCD in volatile RAM:

| Row | Alias | Label | Behavior |
|----:|------:|-------|----------|
| `0` | `2751` | `Off` | **Pure-stock rule:** `0 px` written to OSD, worker exits cleanly, lazy scratch unmapped (`mmap_live == 0`). |
| `1` | `2748` | `Grab Ref Frame` | Captures live PRC L1 `320×H` UYVY LiveView frame (`100%` RO DMA) into bounded `< 1.15 MB` anonymous `SYS_mmap` scratch; **Menu-safe** (defers grab via Ver. `2.01` `ScreenManager` `0x075B1BB0` until Menu closes); exports optional `/DCIM/105REF/REF_NNNN.PPM` (`0` M4ROOT touches); posts UXMB v1 toast (`UX_SRC_GHOST = 26`) `"REF FRAME LOCKED"`. |
| `2` | `2749` | `Onion Skin 30%` | Real-time ARM64 NEON integer `30%` Reference Frame alpha-blend (`4.5/15` Bayer-dithered RGBA4444) composited strictly **Porter-Duff UNDER** Sony HUD & Frame Guides (`0` extra pixel DMAs once locked!). |
| `3` | `2740` | `Onion Skin 50%` | Real-time ARM64 NEON integer `50%` precision match-cut & stop-motion alignment overlay (`7.5/15` exact Bayer mean). |
| `4` | `2741` | `Split Wipe 50/50` | Left half (`x = 0..318`) = 100% opaque locked Reference Frame, center 2 px (`x = 319..320`) = crisp warm gold hairline divider (`0xFFCA` RGBA4444), right half (`x = 321..639`) = transparent live camera view. |
| `5` | `2742` | `Edge Diff Match` | Real-time ARM64 NEON `uabd` (`|Live_Y - Ref_Y|`) alignment heatmap (`deadzone = 6`). Aligned regions turn **100% pure black (`0x000F`)**; shifted edges glow warm amber (`Live > Ref`) and electric cyan (`Ref > Live`) for instant tripod-bump recovery & VFX plate matching. |
| `6` | `2743` | `Spot IRE + Stop` | Real-time center `16×16` ARM64 NEON luma/RGB spot meter displaying exact **IRE (`0..109%`)**, **S-Log3 Stop delta (`-4.0..+5.0 EV` vs 41% middle grey via pure fixed-point LUT, `0` FP arithmetic)**, and highlight clip flag (`CLIP!` when mean or peak `>= 94% IRE`) in a crisp native `640×480` bottom-center HUD pill (`y = 396..417`, `0 px` overlap with Sony bottom bar `y >= 432`) + `32×32` corner-bracket center reticle. |

---

## 2. Exclusive Ver. `2.01` Dead Donor Leaf & 7 Contiguous Dead Iconless Rows

Verified directly against real unpacked Ver. `2.01` `appFw.so` (`1,425` leaves @ `0x51C1858`, `112` containers @ `0x51B50C8`):

- **Donor Leaf:** `LEAF_VA = 0x05AB8C10` (`didx = 0x02A5`, `grp = 665`, `sid = 0x06FF`, `scr = (0x02E1, 0x04B7)`, `stmv = (1, 1)`, stock `en9 = 0`, `f90 = 0`, stock `nrows = 4`, stock `rows_va = 0x05A8B2D0`).
- **Parent Container:** `cid = 0x0297` (`0x05A823F0`), `vis4c == 0` AND `vis4e == 0` (**100% dead**).
- **7 Contiguous 100% Dead-Owner Iconless Rows (`0x05A8B0A8..0x05A8B4F8`, stride `0xB8`):**
  - `aliases = [2751, 2748, 2749, 2740, 2741, 2742, 2743]`
  - Stock owners: ONLY dead sibling leaves `0x02A8` (`0x05AD0970`, `en9 = 0`), `0x02A7` (`0x05AD0A30`, `en9 = 0`), and `0x02A5` (`0x05AB8C10`, `en9 = 0`) — all inside dead container `0x0297`.
  - Every row has `ic0c == 0xFFFFFFFF`, `ic48 == 0xFFFFFFFFFFFFFFFF`, `stmv == (1, 1)`, `en9 == 0`, **`0` live-leaf owners**, and **`0` overlaps** with all 131 peer `appFw.so` headers (including Wave 29's `0x05AB4B08` rows `4734..4741`).
- **Relocated Pointer & RB-Tree Rebinds:**
  - `LEAF_VA + 0x58` (`0x05AB8C68`): repointed via `clab_rel_ptrs[1]` (`0x05A8B2D0 -> 0x05A8B0A8`).
  - `0x07602F70` RB-tree rebinds (3 entries): `2751 (668 -> 665)`, `2748 (667 -> 665)`, `2749 (667 -> 665)` (`2740..2743` already belong to `grp = 665`).

---

## 3. Architecture, Zero-Collision Peer Hook & Safety Invariants

### Zero Hook Collision (`0` `libObj` Vtable Hooks, `0 B` RX Cave)
`xpan_stills_c2_v1` owns the single `drawFramebuffer` hook and `scope_osd_c2_v1` owns `libObj` `ops[+0x20]/[+0xC8]`. Following the Wave 24–29 peer-compositor architecture (`film_fx_live`, `digital_slate`, `astro_macro_lab`, `raw_stack`), `ghost_overlay_c2_v1` installs **`0` `libObj` hooks** and **`0 B` RX caves**, exposing the standardized 6-argument OffBitmap compositor via `LEAF_VA + 0xA8`:

```c
#define PEER_GHOST_LEAF_VA   0x05AB8C10UL
#define PEER_GHOST_MAGIC     0x54534847u /* 'GHST' */
#define PEER_GHOST_VERSION   1u
#define PEER_GHOST_E_AVAIL   0x40u       /* hdr.e_avail @ +0x18 (h32[6]) */
/* hdr.e_hook @ +0x34 (h32[13]) -> offset 0x2F48 in pb_block:
 * u32 ghost_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm);
 */
```

- **Probe protocol (`dst_virt == NULL`):** Returns `1` iff overlay is active (or `clear_ticks > 0` for clean 2-FB double-buffered wipe), `0` when OFF (`0 px` touched).
- **Yield protocol:** Automatically yields full-field overlays (`Modes 1..5`) whenever `scope_osd`'s `scope_dmm_yield` (`DMYL`) is raised OR full-field Scopes (`FC=4`, `IRE=5`, `ELZ=9`, `AstroRed=10`) are active, while keeping the compact Spot IRE HUD (`Mode 6`) non-overlapping and safe.
- **100% Read-Only LiveView DMA:** `ghost_cp_read_ro()` / `ghost_prc_read_chunk_ro()` hard-enforce `dir == 0` (`CP -> Main DRAM bounce`) on every `sen_dma_transfer` call (verified statically by Capstone disassembly audit). Never mutates Sony's LiveView sensor buffer.
- **Bounded Lazy Scratch (`< 1.5 MB`):** `sizeof(ghost_scratch_t) == 1,144,832 B` (`~1.09 MiB`) allocated via anonymous `SYS_mmap` only when active and guaranteed unmapped (`mmap_live == 0`) on `Off` or Level 38 Put-Back.
- **Pure Integer ARM64 NEON + Zero-SIMD Loader:**
  - `pb_block` (`21,488 B`, `4,884` insns): `43` integer NEON vector ops (`addv`, `bsl`, `ld2`, `ld4`, `uabd`, `uadalp`, `uaddw`, `uaddw2`, `umaxv`, `uminv`, `umull`, `uqsub`), `0` FP-arith, `0` `ADRP`, `0` LSE, `0` `svc`/`bl`/`blr` in `ghost_get()`.
  - `L36/37/38` loaders compiled with `-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only`: **`0` FP/SIMD registers (`v/q/d/s/h/b`)** in `.text`, `0` `pwrite64` in `L36`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` undef dynsyms, all `<= 65,520 B`.

---

## 4. Exact Wiring Contract for `w30-integrator`

1. **`cinema_lab_c2_v1` (`Tab 0 G02`, `Cinema Lab: Tools` Slot `#15` of `18`):**
   ```python
   ("Ghost & Spot IRE", 0x02A5, 0x05AB8C10),
   ```
2. **UXMB v1 Toast Bus (`ux_toast_bus.h`):**
   ```c
   #define UX_SRC_GHOST 26u
   ```
3. **`xpan_stills_c2_v1` Peer Compositor Dispatch (`probe_peer_ghost()`):**
   - Probe `*(u64 *)(appfw_base + 0x05AB8C10UL + 0xA8UL)`, mask `& ~0xFFFUL`, verify `h32[0] == 0x54534847u` (`'GHST'`), `h32[1] == 1u`, `h64[1] == appfw_base`, `h32[6] == 0x40u`, and `blk + 0x40 == fn_va`, then read `e_hook = h32[13]` (`blk + e_hook`).
   - Invoke `e_hook(dst_virt, bmp_w, bmp_h, rowpx, fmt, sm)` in the Porter-Duff UNDER peer chain (alongside `film_fx_live`, `digital_slate`, `astro_macro_lab`, `raw_stack`).
4. **Suite CLI / Studio Hub Toggle (`--no-ghost-overlay`):**
   - Design name: `ghost_overlay_c2_v1` (Levels `36` / `37` / `38`), default-ON in `Cinema Lab`.

---

## 5. Verification Summary & Staged Binary SHA-256 Pins

| Artifact | Size | SHA-256 |
|----------|-----:|---------|
| `helper_c2/libJit_c2_level36_ghost_overlay_c2_v1.so` | `32,600 B` | `9583d98d06953cdab5e11c7f5e041d350da98ae7dd4171f7acde5ed9e555870d` |
| `helper_c2/libJit_c2_level37_ghost_overlay_c2_v1.so` | `34,848 B` | `d79334af74a603e267953a06a77eb95b52c0f2690442101183b66d7627245868` |
| `helper_c2/libJit_c2_level38_ghost_overlay_c2_v1.so` | `34,784 B` | `403217479ab1c0c9d0d12ef162ba92125c7224b1a6f87fb477b3e1a79d60612f` |
| `pb_block` (`ghost_overlay_block.c` + `ghost_overlay_neon.c`) | `21,488 B` | `cc794ea27315a25cd032c812aaa8ce6d7b4897d090704fc957161484f0c3b005` |

### All Verification Gates Passed
- **Host x86_64 C Unit Tests (`test_ghost_overlay_v1.c`):** **`148/148` PASS** (`GHOST_USE_NEON=0`, `scratch=1,144,832 B < 1.5 MB`).
- **WSL2 QEMU `aarch64` Cortex-A53 Real NEON SIMD C Tests:** **`148/148` PASS** (`GHOST_USE_NEON=1`, bit-exact parity vs scalar reference across all 7 modes, S-Log3 41% IRE `0.0 ST` / 0% `-4.0 ST` / 94% `+5.0 ST CLIP!`, ScreenManager Menu-safe deferral, `DMYL` yield, `0 px` pure-stock OFF rule, `mmap_live == 0`).
- **Independent Visual/Math Outside Judge (`verify_ghost_overlay.py`, QEMU AArch64 NEON):** **`all_ok = true`, `neon_active = true`**, verified 6 real ARM64 NEON PNG renders (`renders/{onion50,split_wipe,edge_diff_aligned,edge_diff_shifted,spot_ire_hud,spot_ire_clip}.png`) + `REF_0001.PPM` (`P6 320x180 255`, `172,815 B`):
  - `Onion 50%`: exact Bayer mean alpha `7.5/15` (`50.0%`), `0 px` outside viewport.
  - `Split Wipe 50/50`: left `100%` opaque, center 2 px exact `0xFFCA` warm gold, right `100%` transparent.
  - `Edge Diff Match`: aligned `0` non-black px (`SAD = 0`); shifted `SAD = 1,032,920`, `8,792` divergent px, `16,744` amber + `16,744` cyan edge px.
  - `Spot IRE + Stop HUD`: `SPOT 41 IRE · 0.0 ST` (`clip=0`, `200` crisp `0xFFFF` white glyph px, `3,142` pill px, `109` reticle px, `0 px` Sony bottom-bar overlap `y >= 432`); highlight clip `SPOT 95 IRE · +5.0 ST CLIP!` (`clip=1`).
- **`c2_level_run --selftest`:** **`3× 36/36` PASS** (`L36`, `L37`, `L38`).
- **Cross-Module Collision & Static Live-Leaf Anti-Leak Audits:** **`0` overlaps** across `131` peer `appFw.so` headers; standalone global `audit_all_collisions.py`: **ALL `48` mode profiles PASS (`0` collisions, `0` `.rela.dyn` overlaps, `0` live-leaf leaks)**.
- **WSL2 Layer-1 QEMU Full Coexistence Smoke (`8` modules: `cinema_lab` + `xpan_cp` + `scope_osd` + `film_fx_live` + `frame_guides` + `xpan_stills` + `ghost_overlay_c2_v1` + `cinema_lab_label`):**
  - `all_ok = True` (`apply 8/8 ok+reapply`, `check36 6/6 ok`, `putback 8/8 ok`, `appfw_text_restored = True`, `cp_diff_bytes = 0 B`).
  - `pb_callbacks = 8/8 PASS` (`0x5ab8c10 didx=0x2a5: ok=True, nrows=7, trans=7/7, leaf_title_runtime=True, row_runtime_labels=7`).
  - `menu_walker.ok = True` (`1,425` leaves, `5,837` rows, `0` errs), `menu_list_bounds.ok = True` (`max_tab0 = 14`, `0` errs), `live_leaf_row_leaks.ok = True` (`0` leaks, `0` errs).
