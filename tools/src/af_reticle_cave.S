/*
 * af_reticle_cave.S — Wave 24 G1: Live AP AF Reticle & Touch-Bounds Hook
 *                     (`af_spot_custom_reticle_c2_v1`, Levels 18/19/20)
 * Placed strictly inside appFw.so free dead .rela.dyn cave 0x01655f00..0x01655f7f (116 B <= 128 B).
 * Strictly disjoint from evf_auto_debounce (0x01655e00..0x01655e93) and ALL 122+ existing headers!
 *
 * Hook @ 0x251c754 (`model::get_focus_area_frame_offset_osd` epilogue):
 *   Stock 0x251c754: ldp x29, x30, [sp], #0x90; ret
 *   Live state at 0x251c754:
 *     [x29, #0x78] = int *out_halfW
 *     x1           = int *out_halfH (also [x29, #0x70])
 *     [x29, #0x90] = int *out_size_idx (0=Spot S, 1=Spot M, 2=Spot L, 3+=non-Spot)
 *
 * Safety: 0 ADRP, 0 ARMv8.1 LSE, 100% fallback-safe if L37 absent/put-back, Spot-only (size_idx <= 2)!
 */
.text
.balign 4

.equ LEAF_AVAIL_DELTA, (0x05AC06D8 + 0xA8 - 0x01655F00)
.equ AFBX_MAGIC,       0x58424641   /* 'AFBX' */

.global tramp_af_reticle
tramp_af_reticle:
    adr     x16, .
    ldr     w17, lit_delta
    ldr     x16, [x16, x17]         /* *(u64*)(appfw_base + 0x05AC06D8 + 0xA8) */
    sub     x16, x16, #0x40
    tst     x16, #0xfff
    b.ne    .Ldone
    ldr     w17, [x16]              /* H.magic */
    ldr     w15, lit_magic
    cmp     w17, w15
    b.ne    .Ldone
    ldr     x16, [x16, #0x10]       /* H.data */
    ldr     w17, [x16, #0x18]       /* osd_active (0=Stock, 1=Custom) */
    cbz     w17, .Ldone
    ldr     x14, [x29, #0x90]       /* int *out_size_idx */
    cbz     x14, .Ldone
    ldr     w14, [x14]
    cmp     w14, #2                 /* Spot S(0), M(1), L(2) only! */
    b.hi    .Ldone
    ldr     x17, [x29, #0x78]       /* int *out_halfW */
    cbz     x17, .Ldone
    cbz     x1, .Ldone              /* guard NULL out_halfH* before any store! */
    ldr     w15, [x16, #0x1c]       /* osd_half_w */
    str     w15, [x17]
    ldr     w15, [x16, #0x20]       /* osd_half_h */
    str     w15, [x1]               /* x1 = out_halfH* */
.Ldone:
    ldp     x29, x30, [sp], #0x90   /* stock 0x251c754 */
    ret                             /* stock 0x251c758 */

lit_delta:
    .word   LEAF_AVAIL_DELTA
lit_magic:
    .word   AFBX_MAGIC
