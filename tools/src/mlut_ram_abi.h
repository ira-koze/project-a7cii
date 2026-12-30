/*
 * mlut_ram_abi.h — Shared Volatile-RAM ABI for Wave 27 Hardware 3D-MLUT v4 (`mlut_ram_c2_v1`, L36/37/38)
 *                  Spectral Print-Film & Cinema Monitoring 20^3 Hardware IPSX Engine
 *                  (11 Zero-USB Pure-Integer Fixed-Point Procedural LUTs + 16-Slot USB/SD .cube RAM Pool)
 *                  100% binary-compatible with:
 *                    - Wave 15 mlut_usb_uploader.so (`MLUT_ABI_VERSION == 1`, `mlut_ram_pool` 0xBD000 B)
 *                    - Wave 23A xpan_stills_c2_v1 (`e_avail == 0x40`, `dw[8]` 0..22 HUD pill, +0x50 toast, UXMB)
 *                    - Wave 23B/26 scope_osd_c2_v1 v4.1 (`MLSP` v1 peer bus @ +0x0600, IDs 0/1/5/6)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * 100% Volatile RAM-only:
 *   - 0 writes to /usr/data/lut (NAND flash)
 *   - 0 NVRAM / Backup_write calls
 *   - 0 cpapp-b.bin patches
 *   - 0 paid Sony license bypasses
 *   - 0 float / 0 FP registers / 0 libm in PIC block (-mgeneral-regs-only)
 */
#ifndef MLUT_RAM_ABI_H
#define MLUT_RAM_ABI_H

#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
typedef unsigned int       u32;
typedef int                i32;
typedef unsigned short     u16;
typedef unsigned char      u8;

#define MLUT_HDR_MAGIC          0x52544C4Du  /* 'MLTR' */
#define MLUT_POOL_MAGIC         0x50544C4Du  /* 'MLTP' */
#define MLUT_USB_MAGIC          0x554C4D57u  /* 'WMLU' */
#define MLUT_ABI_VERSION        1u           /* preserved for 100% Wave 15 USB uploader compatibility */

#define MLUT_MAX_SLOTS          16u
#define MLUT_NROWS              27u          /* ALL 27 native contiguous iconless rows of donor leaf 0x059eca18! */

/* 27 Native Menu Row Mapping (0..26, aliases 2590..2616 @ 0x059d5f78):
 *   0      : Off (Stock)
 *   1      : S-709
 *   2      : EL Zone S-Log3      (builtin 0, Tier A MLSP)
 *   3      : ARRI False Color    (builtin 1, Tier A MLSP)
 *   4      : Kodak 2383 D65      (builtin 2, Upgraded Subtractive CMY Spectral Print)
 *   5      : ARRI Reveal 709     (builtin 3, Upgraded Neutral Cine 709)
 *   6      : Kodak Tri-X 400     (builtin 4, Upgraded Silver-Gelatin B&W)
 *   7      : Fujifilm 3513DI     (builtin 8, Subtractive CMY Fuji Print)
 *   8      : CineStill 800T      (builtin 9, Tungsten Night Shoulder Print)
 *   9      : 2383 D55 [Next]     (Dynamic Print/DP Bank: cycles Kodak 2383 D55 [7] <-> Mono Clip Check [10])
 *   10..25 : RAM #1 .. RAM #16   (16 USB/SD .cube volatile RAM slots, dynamically renamed "#N:<Name>")
 *   26     : Import SD *.cube    (Read-only /mnt/sd/PRIVATE/SONY/PRO/LUT/ -> RAM pool)
 */
#define MLUT_ROW_OFF            0u
#define MLUT_ROW_S709           1u
#define MLUT_ROW_BUILTIN_BASE   2u
#define MLUT_ROW_DIRECT_BI_CNT  7u           /* rows 2..8 = 7 direct 1-click built-ins */
#define MLUT_ROW_BANK           9u           /* row 9 = 2-entry Print/DP Bank (2383 D55 <-> Mono Clip) */
#define MLUT_ROW_RAM_BASE       10u          /* rows 10..25 = RAM #1..#16 */
#define MLUT_ROW_SD_IMPORT      26u          /* row 26 = Import SD *.cube */
#define MLUT_ALIAS_BASE         2590u        /* native rows 2590..2616 @ 0x059d5f78 (27 contiguous) */

/* Legacy active_mode (dw[8]) encoding for xpan_stills_c2_v1 HUD pill backwards compatibility */
#define MLUT_HUD_RAM_BASE       7u           /* xpan_stills renders dw[8] in 7..22 as "LUT1".."LUT16" */

/* Procedural Built-in IDs (0..10; IDs 0, 1, 5, 6 are frozen for scope_osd_c2_v1 v4.1 MLSP Tier A!) */
#define MLUT_BUILTIN_ELZONE        0u  /* Tier A MLSP + Row 2: Ed Lachman 15-stop S-Log3 scale */
#define MLUT_BUILTIN_ARRIFC        1u  /* Tier A MLSP + Row 3: ARRI IRE False Color */
#define MLUT_BUILTIN_KODAK2383     2u  /* Row 4: Upgraded Kodak 2383 D65 Subtractive CMY Print */
#define MLUT_BUILTIN_CLEAN709      3u  /* Row 5: ARRI Reveal-Style Neutral Cine 709 */
#define MLUT_BUILTIN_TRIXBW        4u  /* Row 6: Kodak Tri-X 400 Panchromatic B&W Print */
#define MLUT_BUILTIN_IRESPEC       5u  /* Tier A MLSP: 11-Band Stepped IRE Spectrum */
#define MLUT_BUILTIN_ASTRORED      6u  /* Tier A MLSP: 650 nm Scotopic Night Red (8000/8000 G==0 && B==0) */
#define MLUT_BUILTIN_KODAK2383_D55 7u  /* Row 9 Bank[0]: Kodak 2383 D55 Warm Cinema Print */
#define MLUT_BUILTIN_FUJI3513      8u  /* Row 7: Fujifilm 3513DI Subtractive CMY Print */
#define MLUT_BUILTIN_CS800T        9u  /* Row 8: CineStill 800T Tungsten Night Shoulder */
#define MLUT_BUILTIN_MONO_CLIP     10u /* Row 9 Bank[1]: Monochrome Exposure + >94% Crimson / <3% Cobalt */

#define MLUT_NBUILTINS             5u  /* legacy count alias */
#define MLUT_NBUILTINS_V3          7u  /* v3 count alias */
#define MLUT_NBUILTINS_V4          11u /* total procedural 20^3 IPSX hardware LUTs in v4 */
#define MLUT_BANK_COUNT            2u  /* Row 9 Print/DP Bank entries: [0]=2383 D55, [1]=Mono Clip Check */

/* Wave 23B Tier A Peer Coordination ABI (fixed offset inside 4 KB mlut_data page; keeps mlut_hdr 64B unchanged!) */
#define MLUT_SCOPE_PEER_MAGIC   0x50534C4Du  /* 'MLSP' */
#define MLUT_SCOPE_PEER_OFF     0x0600u
#define MLUT_SCOPE_CMD_QUERY    0u
#define MLUT_SCOPE_CMD_ENTER    1u
#define MLUT_SCOPE_CMD_RESTORE  2u

/* Wave 45.2 External Peer LUT Slot (e.g., melanin_tone_c2_v1 slot 14) @ +0x0680 (100% ABI-preserving!) */
#define MLUT_EXT_PEER_MAGIC     0x58544C4Du  /* 'MLTX' */
#define MLUT_EXT_PEER_OFF       0x0680u

/* Verified Ver. 2.01 LogShooting & EmbedLUT volatile RAM getters (safety guards for Tier A!)
 * Binary-proven Ver. 2.01 VAL_setting_embed_lut_file_*:
 *   0 = EMBED_LUT_FILE_ON, 1 = EMBED_LUT_FILE_OFF, 2 = EMBED_LUT_FILE_INVALID! */
#define MLUT_FN_LOG_SHOOT_VAL   0x0286725CUL /* -> 0x07E6E478: 0=Off, 1=FlexISO, 2=CineEIQuick, 3=CineEI */
#define MLUT_OFF_LOG_SHOOT_VAL  0x07E6E478UL
#define MLUT_FN_EMBED_LUT_VAL   0x028672ACUL /* -> 0x07E6E4C0: 0=ON, 1=OFF (ONLY safe state!), 2=INVALID */
#define MLUT_OFF_EMBED_LUT_VAL  0x07E6E4C0UL
#define MLUT_EMBED_LUT_ON       0u           /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_ON */
#define MLUT_EMBED_LUT_OFF      1u           /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_OFF */
#define MLUT_EMBED_LUT_INVALID  2u           /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_INVALID */

#define MLUT_IPSX_BIN_SIZE      0xBC00u      /* 48,128 B */
#define MLUT_IPSX_MMAP_SIZE     0xC000u      /* 49,152 B (12 pages, page-aligned volatile mmap) */
#define MLUT_IPSX_SRAM_SIZE     0xBB80u      /* 48,000 B (3 x 8 x 1000 u16) */
#define MLUT_IPSX_REG_OFF       0xBB80u
#define MLUT_IPSX_REG_SIZE      0x007Cu      /* 124 B (31 u32) */
#define MLUT_DMM_POOL_ID        0x062Au      /* Sony MLUT DMM pool ID (0x3020f90 / 0x3088d70) */
#define MLUT_SLOT_NONE          0xFFFFFFFFu

/* Toast accents matching xpan_stills_c2_v1 v2 shared mailbox ABI */
#define MLUT_ACCENT_GOLD        0u
#define MLUT_ACCENT_TEAL        1u
#define MLUT_ACCENT_CYAN        2u
#define MLUT_ACCENT_WARN        3u

#define MLUT_TOAST_NORM_MS      1800u
#define MLUT_TOAST_WARN_MS      2400u

/* Error codes stored in struct mlut_data::err (dw[6]) */
#define MLUT_ERR_OK             0u
#define MLUT_ERR_BADARG         1u
#define MLUT_ERR_EMPTY_SLOT     2u
#define MLUT_ERR_POOL_ALLOC     3u
#define MLUT_ERR_DMM_ALLOC      4u
#define MLUT_ERR_DMM_COPY       5u
#define MLUT_ERR_IPC            6u
#define MLUT_ERR_SD_OPEN        7u
#define MLUT_ERR_SD_EMPTY       8u
#define MLUT_ERR_GUARD          9u
#define MLUT_ERR_BADMODE        10u

/* USB uploader payload flags */
#define MLUT_USB_FLAG_GO        (1u << 0)    /* immediately DMA + activate via PID 0x4155 */
#define MLUT_USB_FLAG_DISP_ON   (1u << 1)    /* also ensure Display LUT = 1 (On) in RAM */

/* Sony Ver. 2.01 appFw.so exact MLUT / Menu / Property / Toast addresses */
#define MLUT_LEAF_VA            0x059ECA18UL /* donor leaf (didx=0x263, grp=602, sid=0x6d3) */
#define MLUT_ROWS_VA            0x059D5F78UL /* 27 native contiguous iconless rows (stride 0xb8) */
#define MLUT_ROW_STRIDE         0xB8UL
#define MLUT_CK_PTR_VA          0x0595E098UL /* R_AARCH64_RELATIVE -> 0x01b2e238 (0x021600b9 handler) */
#define MLUT_CK_SLOT_VA         0x03E52650UL /* CK group 14 slot[2] (0x198 -> 0x263) */

#define MLUT_FN_DLSYM           0x0165E810UL
#define MLUT_FN_SYSMODE         0x0285F040UL
#define MLUT_OFF_SYSMODE        0x07E5D428UL
#define MLUT_FN_IS_BIN_TBL      0x02887B48UL
#define MLUT_OFF_IS_BIN_TBL     0x07EDA3A8UL

#define MLUT_FN_MEM_ALLOC       0x03020F70UL /* lut_memory_alloc() */
#define MLUT_FN_COPY_TO_DMM     0x030210C8UL /* lut_copy_to_dmm(const struct appfw_lut_buf *) */
#define MLUT_FN_LOAD_USER       0x03021228UL /* load_user_lut(u32 user_idx, struct appfw_lut_buf *out) */
#define MLUT_FN_REMOVE_BIN      0x03021338UL /* lut_remove_bin(u32 user_idx) */
#define MLUT_FN_IPC_SET_APPLY   0x034CFA08UL /* Cetus PID 0x4154 (set_apply_lut -> 0x353806c -> 0x352c578) */
#define MLUT_FN_IPC_SET_BASEPIC 0x034CFA48UL /* Cetus PID 0x4157 (set_base_picture_setting -> 0x3537fd0 -> 0x352c5dc) */
#define MLUT_FN_IPC_SET_USER    0x034CFAC8UL /* PID 0x4155 wrapper -> 0x3537eac -> 0x352c85c */
#define MLUT_FN_MPR_SET_DISP    0x034C6398UL /* MPR 0x200d/0x0163 (video_set_disp_lut -> 0x34ebabc) */
#define MLUT_FN_MPR_SET_VFX     0x034C6418UL /* SetVfxMlutParam (0x92840747) -> 0x34ebb84 */
#define MLUT_FN_SEQ_NEXT_ID     0x0352D794UL /* volatile monotonic IPC seq_id counter (0x05ef3fe0) */

#define MLUT_PTR_DMM_SLOT0      0x05B70DF8UL /* *ptr + 4 == handle0 (checked by 0x30210c8) */
#define MLUT_PTR_DMM_SLOT1      0x05BBDEB8UL /* *ptr + 4 == dmm_handle passed to PID 0x4155 & SetVfxMlutParam */
#define MLUT_GOT_PLT_MPR        0x05BC25B0UL /* PLT 0x165fb50 GOT slot (unlinked file val 0x0165cfd0) */
#define MLUT_GOT_PLT_IPC        0x05BC2570UL /* PLT 0x165fad0 GOT slot (unlinked file val 0x0165cfd0) */
#define MLUT_PLT0_UNLINKED      0x0165CFD0UL

/* Pure-RAM Display LUT (PRM_setting_apply_lut, sid=0x07e7, en9=1, didx=0x0420) & Select LUT (0x066e) — 0 NVRAM!
 * Binary-proven Ver. 2.01 VAL_setting_apply_lut_*: 0 = APPLY_LUT_ON, 1 = APPLY_LUT_OFF! */
#define MLUT_PROP_DISP_LUT_ID   0x07E7u
#define MLUT_FN_DISP_LUT_VAL    0x0286CB40UL
#define MLUT_OFF_DISP_LUT_VAL   0x07E73340UL
#define MLUT_OFF_DISP_LUT_SHAD  0x07E73350UL
#define MLUT_OFF_DISP_LUT_INH   0x07E7335CUL
#define MLUT_DISP_LUT_ON        0u           /* VAL_setting_apply_lut_APPLY_LUT_ON */
#define MLUT_DISP_LUT_OFF       1u           /* VAL_setting_apply_lut_APPLY_LUT_OFF */

#define MLUT_PROP_SEL_LUT_ID    0x066Eu
#define MLUT_FN_SEL_LUT_VAL     0x028696C4UL
#define MLUT_OFF_SEL_LUT_VAL    0x07E70620UL
#define MLUT_OFF_SEL_LUT_SHAD   0x07E70630UL
#define MLUT_OFF_SEL_LUT_INH    0x07E7063CUL

/* Verified Ver. 2.01 volatile RAM getters used by PID 0x4157, PID 0x4154 & video_set_disp_lut */
#define MLUT_FN_GAMUT_VAL       0x02867284UL /* -> 0x07E6E4A0 (shadow 0x07E6E4A8): 0=SGamut3.Cine, 1=SGamut3, 2=Invalid */
#define MLUT_OFF_GAMUT_VAL      0x07E6E4A0UL
#define MLUT_OFF_GAMUT_CUR      0x07E6E4A8UL
#define MLUT_FN_PP_VAL          0x0286969CUL /* -> 0x07E705F0: 0=Off, 1..11=PP1..11, 12..15=PPLUT1..4 */
#define MLUT_OFF_PP_VAL         0x07E705F0UL
#define MLUT_FN_GEN_MODE_VAL    0x02879804UL /* -> 0x07E81AF0: 0=Still, 1=Movie */
#define MLUT_OFF_GEN_MODE_VAL   0x07E81AF0UL
#define MLUT_FN_SUB_MODE_VAL    0x0287A9F8UL /* -> 0x07E82AE8: sub-mode for video_set_disp_lut */
#define MLUT_OFF_SUB_MODE_VAL   0x07E82AE8UL
#define MLUT_FN_DISP_X2C_VAL    0x0286CFC8UL /* -> 0x07E73770: sid=0x0804 w5 for PID 0x4154 */
#define MLUT_OFF_DISP_X2C_VAL   0x07E73770UL
#define MLUT_FN_CINE_MODE_VAL   0x02868C24UL /* -> 0x07E6FB60: 0=ON, 1=OFF (en9=0 on a7C II) */
#define MLUT_OFF_CINE_MODE_VAL  0x07E6FB60UL
#define MLUT_FN_CINE_LOOK_VAL   0x0286DCE8UL /* -> 0x07E74CE0: 0..21 */
#define MLUT_OFF_CINE_LOOK_VAL  0x07E74CE0UL
#define MLUT_FN_USER_EXIST_TBL  0x0288E2D8UL /* -> 0x07EE92D0: u32[16] is_exist_user_lut (slot 0..15) */
#define MLUT_OFF_USER_EXIST_TBL 0x07EE92D0UL
#define MLUT_FN_USER_INSIG_TBL  0x0288E328UL /* -> 0x07EEB468: u32[16] user_lut_input_signal (slot 0..15) */
#define MLUT_OFF_USER_INSIG_TBL 0x07EEB468UL

#define MLUT_FN_PROP_NOTIFY1    0x02506FF0UL
#define MLUT_FN_PROP_NOTIFY2    0x02506218UL
#define MLUT_OFF_PROP_OBSMAP    0x05BA9ED0UL
#define MLUT_OFF_PROP_READY1    0x07E4E608UL
#define MLUT_OFF_PROP_READY2    0x07E4E5E8UL
#define MLUT_OFF_PROP_BUCKETS   0x07E4E688UL

/* xpan_stills redraw wakeup (verified Ver. 2.01) */
#define MLUT_FN_DRAW_STATE_B    0x01E4C4DCUL
#define MLUT_GOT_DRAW_STATE_B   0x05B884E0UL
#define MLUT_OFF_DRAW_STATE_B   0x05C1EFE0UL

/* libObj.so ResourceManager::makeText (verified Ver. 2.01) */
#define MLUT_LIBOBJ_INST        0x00174F78UL
#define MLUT_LIBOBJ_MKTEXT      0x0012459CUL
#define MLUT_LIBOBJ_IMPL        0x002EC9B8UL

/* Exact Sony appFw.so ABI structs (verified from Ver. 2.01 disassembly) */
struct appfw_lut_buf {
    u32 size;       /* +0x00: 0xBC00 (48,128 B) */
    u32 pad;        /* +0x04 */
    u8 *ptr;        /* +0x08: pointer to 48,128 B IPSX binary */
};

/* Input struct for appFw.so 0x34cfac8 -> 0x3537eac (PID 0x4155, 96 B wire packet) */
struct appfw_set_user_lut_in {
    u32 user_idx;       /* +0x00 -> wire[0x04..0x07] */
    u32 pool_id;        /* +0x04 -> wire[0x08..0x0b] (0x62a) */
    u32 dmm_handle;     /* +0x08 -> wire[0x0c..0x0f] (or 0xffffffff if 0) */
    u32 l3d_off;        /* +0x0c -> wire[0x10..0x13] (0 when is_ipsx_bin=1) */
    u32 l3d_size;       /* +0x10 -> wire[0x14..0x17] (0xbb80) */
    u32 reg_off;        /* +0x14 -> wire[0x18..0x1b] (0xbb80) */
    u32 reg_size;       /* +0x18 -> wire[0x1c..0x1f] (0x7c) */
    char name[64];      /* +0x1c..+0x5b -> wire[0x20..0x5e] (63 B strncpy + NUL) */
    u8   is_ipsx_bin;   /* +0x5c (1 for IPSX hardware binary) */
    u8   pad[3];        /* +0x5d..0x5f */
};

/* Input struct for appFw.so 0x34c6418 -> 0x34ebb84 (SetVfxMlutParam 0x92840747) */
struct appfw_set_vfx_mlut_in {
    u32 select_lut;     /* +0x00: 0=S-709, 1=709(800%), 2=709tone, 3..18=User 1..16 */
    u32 dmm_handle;     /* +0x04: *(u32*)(*(u64*)(base + 0x5bbdeb8) + 4) */
    u32 l3d_off;        /* +0x08: 0 */
    u32 zero_pad;       /* +0x0c: 0 */
    u32 l3d_size;       /* +0x10: 0xbb80 */
    u32 reg_off;        /* +0x14: 0xbb80 */
    u32 reg_size;       /* +0x18: 0x7c */
};

/* Input struct for appFw.so 0x34cfa48 -> 0x3537fd0 -> 0x352c5dc (Cetus PID 0x4157 set_base_picture_setting) */
struct appfw_set_base_pic_in {
    u32 select_lut;        /* +0x00 -> w0: 0=S709, 1=R709, 2=SLog3, 3..18=User1..16 */
    u32 is_exist_user_lut; /* +0x04 -> w1: 1 = User LUT exists (pkt[8]=0x0a), 0 = none */
    u32 seq_id;            /* +0x08 -> pkt[4..7]: monotonic id from 0x352d794 */
    u32 picture_profile;   /* +0x0c -> w5: 0=Off, 1..11=PP1..11, 12..15=PPLUT1..4 */
    u32 log_shooting;      /* +0x10 -> w2: 0=Off, 1=FlexISO, 2=CineEIQuick, 3=CineEI (CLAMPED <=3!) */
    u32 pad_14;            /* +0x14 */
    u32 input_signal;      /* +0x18 -> w3: 0=S-Gamut3/S-Log3, 1=S-Gamut3.Cine/S-Log3 */
    u32 gamut;             /* +0x1c -> w4: 0=S-Gamut3.Cine, 1=S-Gamut3 */
    u32 pad_20;            /* +0x20 */
    u32 gen_shoot_mode;    /* +0x24 -> w6: 0=Still, 1=Movie */
    u32 cine_mode;         /* +0x28 -> w7: 0=ON, 1=OFF */
    u32 cine_look;         /* +0x2c -> [sp]: 0..21 */
    u32 pad_30;            /* +0x30 */
};

/* Input struct for appFw.so 0x34cfa08 -> 0x353806c -> 0x352c578 (Cetus PID 0x4154 set_apply_lut) */
struct appfw_set_apply_lut_in {
    u32 seq_id;            /* +0x00 -> pkt[4..7]: monotonic id from 0x352d794 */
    u32 picture_profile;   /* +0x04 -> w0: 0=Off, 1..15 */
    u32 apply_lut;         /* +0x08 -> w1: 0=APPLY_LUT_ON, 1=APPLY_LUT_OFF */
    u32 disp_x2c;          /* +0x0c -> w5: live *(u32*)(base + 0x07E73770) */
    u32 gen_shoot_mode;    /* +0x10 -> w4: 0=Still, 1=Movie */
    u32 cine_mode;         /* +0x14 -> w2: 0=ON, 1=OFF */
    u32 cine_look;         /* +0x18 -> w3: 0..21 */
};

/* Input struct for appFw.so 0x34c6398 -> 0x34ebabc (MPR 0x200d/0x0163 video_set_disp_lut) */
struct appfw_video_set_disp_lut_in {
    u32 apply_lut;         /* +0x00: 0=APPLY_LUT_ON, 1=APPLY_LUT_OFF */
    u32 gen_shoot_mode;    /* +0x04: 0=Still, 1=Movie */
    u32 sysmode;           /* +0x08: 3=Movie, 5=S&Q/MR */
    u32 sub_mode;          /* +0x0c: live *(u32*)(base + 0x07E82AE8) */
};

/* 64-byte PIC block header at pb_block + 0x00 (xpan_stills v2 compatible: e_avail@+0x18, e_cond@+0x30) */
struct mlut_hdr {
    u32 magic;            /* +0x00: MLUT_HDR_MAGIC ('MLTR') */
    u32 version;          /* +0x04: 1 */
    u64 base;             /* +0x08: appFw.so load base (written by Level 37 loader) */
    u64 data;             /* +0x10: 4 KB anonymous RW data page (written by Level 37 loader) */
    u32 e_avail;          /* +0x18: 0x40 (pinned .text.1avail) */
    u32 e_get;            /* +0x1c */
    u32 e_set;            /* +0x20 */
    u32 e_commit;         /* +0x24: ENTER-to-commit callback (LEAF_VA + 0x88) */
    u32 e_ck_cycle;       /* +0x28: Custom Key 0x021600b9 handler */
    u32 e_activate_slot;  /* +0x2c: u32 (*)(u32 slot_idx, u32 ensure_disp_on) */
    u32 e_cond;           /* +0x30: matches xpan_stills resolve_peer_dw() */
    u32 e_hook_load;      /* +0x34: RX cave -> mlut_hook_load */
    u32 e_hook_exist;     /* +0x38: RX cave -> mlut_hook_exist */
    u32 e_hook_isbin;     /* +0x3c: RX cave -> mlut_hook_isbin */
};

/* Volatile anonymous mmap RAM pool (0xBD000 = 774,144 B; 100% ABI-identical to Wave 15 USB uploader!) */
struct mlut_ram_pool {
    u32 magic;                              /* +0x0000: MLUT_POOL_MAGIC ('MLTP') */
    u32 version;                            /* +0x0004: 1 */
    u32 valid_mask;                         /* +0x0008: bit i = slot i (0..15) valid */
    u32 active_slot;                        /* +0x000c: 0..15 or MLUT_SLOT_NONE */
    u32 upload_count;                       /* +0x0010 */
    u32 pad0;                               /* +0x0014 */
    u8  is_bin_overlay[MLUT_MAX_SLOTS];     /* +0x0018..+0x0027 */
    u8  pad1[24];                           /* +0x0028..+0x003f */
    char names[MLUT_MAX_SLOTS][64];         /* +0x0040..+0x043f */
    u8  pad2[0xBC0];                        /* +0x0440..+0x0fff */
    u8  slots[MLUT_MAX_SLOTS][MLUT_IPSX_BIN_SIZE]; /* +0x1000..+0xbcfff (770,048 B) */
};

/* 4 KB RW anonymous data page (H.data) — dw[0..5] readcheck.c + dw[6..19] telemetry + +0x50 toast mailbox */
struct mlut_data {
    /* +0x00..+0x17: standard readcheck.c Level 36/37/38 summary words */
    u32 staged, gets, commits, last, label, label_id;
    /* +0x18..+0x4f: extended Level 36 telemetry (-DPB_DATA_WORDS=20)
     * NOTE: active_mode (dw[8] @ +0x20) ALWAYS publishes the xpan_stills_c2_v1 HUD-compatible code
     *       (0=Off, 1=S-709, 2=ELZ, 3=ARRI FC, 4=2383/Print, 5=C709, 6=TRI-X/Mono, 7..22=RAM #1..#16)! */
    u32 err, last_sm, active_mode, valid_mask;
    u32 ok_cnt, fail_cnt, hook_load_hits, hook_fallback_hits;
    u32 ck_cycles, sd_imports, busy, ipc_err;
    u64 pool_ptr; /* +0x48: struct mlut_ram_pool * (allocated lazily via anonymous mmap) */
    /* +0x50..+0x7f: shared 60 fps OSD Toast Mailbox (polled by xpan_stills_c2_v1 v2) */
    u32 toast_seq;
    u32 toast_accent;
    u32 toast_dur_ms;
    char toast_text[36];
    /* +0x80..+0x97: Wave 15 compatible internal state (label_dirty_mask pinned at +0x90!) */
    u64 libobj_base;
    u32 wakeup_calls;
    u32 pool_alloc_fails;
    u32 label_dirty_mask;
    u32 ipc_seq_ctr;
    /* +0x98..: label storage & Wave 27 v4 procedural 3D MLUT volatile state */
    u64 rec_fixed[2u * (1u + MLUT_NROWS)];     /* 1 leaf + 27 initial rows = 56 u64 = 448 B */
    u64 rec_dyn[MLUT_MAX_SLOTS][2u];           /* 16 dynamic RAM slot label records = 256 B */
    char dyn_label_txt[MLUT_MAX_SLOTS][24];    /* persistent strings for ResourceManager::makeText = 384 B */
    u64 builtin_ptr;                           /* 48 KB (0xC000) lazily-mmapped procedural IPSX buffer */
    u32 builtin_cached_id;                     /* 0=none, 1..11=cached builtin_idx+1 inside builtin_ptr */
    u32 builtin_active_id;                     /* 0=none, 1..11=currently active hardware built-in */
    u32 builtin_hw_idx;                        /* hardware user_idx (0..15) bound while built-in active */
    u32 builtin_synth_cnt;                     /* telemetry: total procedural LUT syntheses performed */
    u8  is_bin_overlay_bi[MLUT_MAX_SLOTS];     /* fallback overlay when pool==NULL & built-in active */
    /* Wave 27 v4: 27-row active cursor + dynamic Print/DP Bank state (Row 9: 2383 D55 <-> Mono Clip) */
    u32 active_row;                            /* 0..26 menu row cursor returned by mlut_get() */
    u32 bank_idx;                              /* 0=Kodak 2383 D55 (id 7), 1=Mono Clip Check (id 10) */
    u64 rec_bank[2u];                          /* dynamic ResourceManager::makeText record for Row 9 */
    char bank_label_txt[24];                   /* persistent string for Row 9 dynamic bank label */
    /* Pad cleanly to exact fixed peer offset +0x0600 inside 4 KB RW data page */
    u8  _scope_peer_pad[MLUT_SCOPE_PEER_OFF - 0x0530u];
    /* +0x0600..: Wave 23B Tier A Zero-Lag 60fps Scope <-> MLUT Peer State (magic='MLSP') */
    struct {
        u32 magic;                  /* MLUT_SCOPE_PEER_MAGIC ('MLSP') */
        u32 version;                /* 1 */
        u64 override_fn_va;         /* runtime VA of mlut_scope_override(cmd, builtin_id) */
        u32 override_active;        /* 1 while scope_osd owns the IPSX HW MLUT */
        u32 override_builtin_id;    /* active scope built-in ID (0, 1, 5, 6) or 0xFFFFFFFF */
        u32 saved_valid;
        u32 saved_active_mode;
        u32 saved_disp_lut;
        u32 saved_sel_lut;
        u32 saved_builtin_id;
        u32 saved_ram_slot;
        u32 enter_ok_cnt;
        u32 enter_fail_cnt;
        u32 restore_cnt;
        u32 embed_guard_blocks;
        u32 log_guard_blocks;
    } scope_peer;
    /* Pad cleanly to +0x0680 for external peer LUT registration (melanin_tone_c2_v1) */
    u8  _ext_peer_pad[MLUT_EXT_PEER_OFF - (MLUT_SCOPE_PEER_OFF + 0x48u)];
    struct {
        u32 magic;                  /* MLUT_EXT_PEER_MAGIC ('MLTX') */
        u32 active;                 /* 1 while external peer owns hw_idx */
        u32 hw_idx;                 /* 0..15 (14 for melanin_tone_c2_v1) */
        u32 pad;
        u64 ipsx_ptr;               /* peer's 48,128 B IPSX buffer VA */
    } ext_peer;
};

/* Patchable payload embedded in libJit_mlut_usb_template.so (.rodata, 48,256 B) */
struct mlut_usb_payload {
    u32 magic;                                 /* +0x00: MLUT_USB_MAGIC ('WMLU') */
    u32 version;                               /* +0x04: 1 */
    u32 slot_idx;                              /* +0x08: 0..15 (CLI --slot 1..16 minus 1) */
    u32 flags;                                 /* +0x0c: MLUT_USB_FLAG_* */
    u32 payload_crc32;                         /* +0x10: IEEE CRC32 over name[64] + ipsx_bin[0xbc00] */
    u32 pad[3];                                /* +0x14..+0x1f */
    char name[64];                             /* +0x20..+0x5f: null-terminated display name (max 63 chars) */
    u8   ipsx_bin[MLUT_IPSX_BIN_SIZE];         /* +0x60..+0xbc5f: compiled 48,128 B IPSX hardware binary */
    u8   tail_pad[32];                         /* +0xbc60..+0xbc7f: pad to 64 B multiple (48,256 B) */
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(sizeof(struct appfw_lut_buf) == 16u, "appfw_lut_buf size");
_Static_assert(sizeof(struct appfw_set_user_lut_in) == 0x60u, "appfw_set_user_lut_in size");
_Static_assert(__builtin_offsetof(struct appfw_set_user_lut_in, name) == 0x1cu, "name offset");
_Static_assert(__builtin_offsetof(struct appfw_set_user_lut_in, is_ipsx_bin) == 0x5cu, "is_ipsx_bin offset");
_Static_assert(sizeof(struct appfw_set_vfx_mlut_in) == 0x1cu, "appfw_set_vfx_mlut_in size");
_Static_assert(sizeof(struct appfw_set_base_pic_in) == 0x34u, "appfw_set_base_pic_in size");
_Static_assert(__builtin_offsetof(struct appfw_set_base_pic_in, gen_shoot_mode) == 0x24u, "gen_shoot_mode offset");
_Static_assert(__builtin_offsetof(struct appfw_set_base_pic_in, cine_look) == 0x2cu, "cine_look offset");
_Static_assert(sizeof(struct appfw_set_apply_lut_in) == 0x1cu, "appfw_set_apply_lut_in size");
_Static_assert(__builtin_offsetof(struct appfw_set_apply_lut_in, apply_lut) == 0x08u, "apply_lut offset");
_Static_assert(sizeof(struct appfw_video_set_disp_lut_in) == 0x10u, "appfw_video_set_disp_lut_in size");
_Static_assert(sizeof(struct mlut_hdr) == 0x40u, "mlut_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct mlut_hdr, e_avail) == 0x18u, "e_avail at +0x18 for xpan_stills");
_Static_assert(__builtin_offsetof(struct mlut_hdr, e_cond) == 0x30u, "e_cond at +0x30 for xpan_stills");
_Static_assert(__builtin_offsetof(struct mlut_hdr, e_hook_load) == 0x34u, "e_hook_load at +0x34");
_Static_assert(__builtin_offsetof(struct mlut_hdr, e_hook_exist) == 0x38u, "e_hook_exist at +0x38");
_Static_assert(__builtin_offsetof(struct mlut_hdr, e_hook_isbin) == 0x3cu, "e_hook_isbin at +0x3c");
_Static_assert(__builtin_offsetof(struct mlut_ram_pool, slots) == 0x1000u, "slots page-aligned");
_Static_assert(sizeof(struct mlut_ram_pool) == 0xBD000u, "mlut_ram_pool exact size (Wave 15 ABI)");
_Static_assert(__builtin_offsetof(struct mlut_data, pool_ptr) == 0x48u, "pool_ptr at +0x48");
_Static_assert(__builtin_offsetof(struct mlut_data, toast_seq) == 0x50u, "toast_seq at +0x50");
_Static_assert(__builtin_offsetof(struct mlut_data, toast_accent) == 0x54u, "toast_accent at +0x54");
_Static_assert(__builtin_offsetof(struct mlut_data, toast_dur_ms) == 0x58u, "toast_dur_ms at +0x58");
_Static_assert(__builtin_offsetof(struct mlut_data, toast_text) == 0x5cu, "toast_text at +0x5c");
_Static_assert(__builtin_offsetof(struct mlut_data, label_dirty_mask) == 0x90u, "label_dirty_mask at +0x90 (Wave 15 USB ABI)");
_Static_assert(__builtin_offsetof(struct mlut_data, scope_peer) == MLUT_SCOPE_PEER_OFF, "scope_peer pinned at +0x0600");
_Static_assert(__builtin_offsetof(struct mlut_data, ext_peer) == MLUT_EXT_PEER_OFF, "ext_peer pinned at +0x0680");
_Static_assert(sizeof(struct mlut_data) <= 4096u, "mlut_data must fit in 4KB anonymous RW page");
_Static_assert(sizeof(struct mlut_usb_payload) == 48256u, "mlut_usb_payload exact size");

#endif /* MLUT_RAM_ABI_H */
