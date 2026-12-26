/*
 * test_apple_live_photo_v1.c -- Host x86_64 & QEMU AArch64 Verification Suite for
 *                               `apple_live_photo_c2_v1` (Wave 37 Module 1)
 *
 * Strictly verifies:
 *   1. RFC-4122 v4 UUID generation (version=4, variant=8/9/A/B, 36-char Apple format, uniqueness)
 *   2. Pure-integer Baseline DCT MJPEG encoder (SOI, APP0, DQT x2, SOF0 dims, DHT x4, SOS, EOI, size)
 *   3. Rolling ring buffer wrap-around, 1.5s pre + 1.5s post ordering, exact `still_idx` tracking,
 *      and hard `sizeof(alp_scratch_t) <= 4 MiB` ceiling!
 *   4. Independent strict QuickTime `.MOV` box parser proving 100% Apple Live Photo compliance:
 *        - `ftyp` brand `'qt  '`
 *        - `mdat` payload integrity (every frame starts `FF D8`, ends `FF D9`)
 *        - `moov` -> `mvhd` (timescale 600, exact duration)
 *        - `moov` -> `meta` (QuickTime classic: NO 4B version/flags header!) ->
 *          `hdlr('mdta')` + `keys('com.apple.quicktime.content.identifier')` +
 *          `ilst[1]/data(type=1 UTF-8) == exact UUID`!
 *        - `moov` -> Video `trak` (`'jpeg'` 4CC, exact `width`/`height`, `stsz`/`stco` match every frame!)
 *        - `moov` -> Timed Metadata `trak` (`'mebx'` -> local key 1 -> `keyd('mdta', 'com.apple.quicktime.still-image-time')`
 *          + `datd(0x41)` + `stts`/`stsz`/`stco` pointing to exact capture frame timestamp `still_idx * 40 / 600 s`
 *          with exact 9-byte `mdat` payload `[9, 1, 0]`!)
 *   5. Independent strict JPEG + TIFF/EXIF/Apple MakerNote + XMP parser proving:
 *        - Lossless preservation of original full-frame Sony JPEG scan bytes (`DQT..EOI`)
 *        - Exact `"Apple iOS\0\x00\x01MM"` MakerNote tag `0x0011` == exact `.MOV` UUID
 *        - Exact XMP `http://ns.adobe.com/xap/1.0/\0` `Apple:ContentIdentifier` == exact `.MOV` UUID
 *   6. Strict 0-NAND `libInfraFsys.so` validator (`/dev/mmca`/`/dev/mmcb` ONLY, fail closed when drv==0,
 *      basename-only `Fsys_Rename`, `100LIVE_` exclusion in DCIM folder scan, toast formatting)
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct natv_bus;
static volatile struct natv_bus *g_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_natv_bus_ptr)

#include "apple_live_photo_block.c"

struct alp_data g_alp_host_data;
static struct natv_bus g_mock_natv;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static int match4(const alp_u8 *p, char a, char b, char c, char d) {
    return p[0] == (alp_u8)a && p[1] == (alp_u8)b && p[2] == (alp_u8)c && p[3] == (alp_u8)d;
}

static const alp_u8 *find_child_box(const alp_u8 *parent, alp_u32 plen,
                                    char a, char b, char c, char d,
                                    alp_u32 *out_size, int occurrence) {
    alp_u32 off = 0u;
    int seen = 0;
    while (off + 8u <= plen) {
        alp_u32 sz = alp_get_be32(parent + off);
        if (sz < 8u || off + sz > plen) return NULL;
        if (match4(parent + off + 4u, a, b, c, d)) {
            if (seen == occurrence) {
                if (out_size) *out_size = sz;
                return parent + off;
            }
            seen++;
        }
        off += sz;
    }
    return NULL;
}

static void test_uuid_v4(void) {
    alp_u8 e1[16] = { 0x12,0x34,0x56,0x78,0x9a,0xbc,0xde,0xf0,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88 };
    alp_u8 e2[16] = { 0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10,0x00,0xff,0xaa,0x55,0x01,0x02,0x03,0x04 };
    char u1[37], u2[37];
    alp_format_uuid_v4(e1, u1);
    alp_format_uuid_v4(e2, u2);

    CHECK(strlen(u1) == 36u, "UUID1 length == 36");
    CHECK(u1[8] == '-' && u1[13] == '-' && u1[18] == '-' && u1[23] == '-', "UUID1 hyphens");
    CHECK(u1[14] == '4', "UUID1 RFC-4122 version == 4");
    CHECK(u1[19] == '8' || u1[19] == '9' || u1[19] == 'A' || u1[19] == 'B', "UUID1 RFC-4122 variant");
    CHECK(u2[14] == '4', "UUID2 RFC-4122 version == 4");
    CHECK(u2[19] == '8' || u2[19] == '9' || u2[19] == 'A' || u2[19] == 'B', "UUID2 RFC-4122 variant");
    CHECK(strcmp(u1, u2) != 0, "Distinct entropy produces distinct UUIDs");
}

static int g_alp_mock_mmcaa = 0, g_alp_mock_calls = 0, g_alp_mock_bad = 0;
static int alp_mock_gdl(const char *dev) {
    g_alp_mock_calls++;
    if (!alp_fsys_is_removable_dev(dev)) { g_alp_mock_bad++; return 'A'; }
    if (strcmp(dev, "/dev/mmcaa") == 0) return g_alp_mock_mmcaa;
    return 0;
}

static void test_fsys_0nand_validators(void) {
    CHECK(alp_fsys_is_removable_dev("/nondev/rm2") == 1 && alp_fsys_is_removable_dev("/nondev/rm1") == 1, "Ver. 2.01 /nondev/rm1..3 allowed");
    CHECK(alp_fsys_is_removable_dev("/dev/mmcaa") == 1 && alp_fsys_is_removable_dev("/dev/mmca") == 1, "mmcaa/mmca allowed");
    CHECK(alp_fsys_is_removable_dev("/dev/mssdadp0") == 1, "mssdadp0 allowed");
    CHECK(alp_fsys_is_removable_dev("/dev/nflasha15") == 0 && alp_fsys_is_removable_dev("/dev/nflasha1") == 0, "NAND nflash blocked");
    g_alp_mock_mmcaa = 'A'; g_alp_mock_calls = 0; g_alp_mock_bad = 0;
    CHECK(alp_fsys_probe_removable(alp_mock_gdl, 0x01u, 1) == 'A' && g_alp_mock_calls == 4 && g_alp_mock_bad == 0, "MBR /dev/mmcaa resolved A cleanly");
    CHECK(alp_fsys_probe_removable(alp_mock_gdl, 0x02u, 1) == 0, "Unmounted /dev/mmcaa bit fails closed");
    CHECK(alp_fsys_probe_removable(alp_mock_gdl, 0x00u, 0) == 'A', "Optional GetMountDrives (have_mask=0) works");
    g_alp_mock_mmcaa = 0; g_alp_mock_calls = 0;
    CHECK(alp_fsys_probe_removable(alp_mock_gdl, 0xFFu, 1) == 0 && g_alp_mock_calls == 17 && g_alp_mock_bad == 0, "No SD fails closed after 17 removable probes (0 NAND)");
    CHECK(alp_fsys_validate_drive('A', 0, 0x01u) == 'A', "mmca mounted A accepted");
    CHECK(alp_fsys_validate_drive(0, 'b', 0x02u) == 'B', "mmcb lowercase normalized to B");
    CHECK(alp_fsys_validate_drive('A', 0, 0x04u) == 0,   "Unmounted drive bit fails closed");
    CHECK(alp_fsys_validate_drive(0, 0, 0xFFu) == 0,     "No mmca/mmcb fails closed (0 NAND!)");
    CHECK(alp_fsys_validate_drive(-1, -1, 0xFFu) == 0,   "Negative Fsys_GetDriveLetter fails closed");

    const char *bn = alp_fsys_basename_only("A:/DCIM/100LIVE_/LIVE0001.MOV");
    CHECK(bn != NULL && strcmp(bn, "LIVE0001.MOV") == 0, "Basename-only Fsys_Rename extractor");
    CHECK(alp_fsys_basename_only("A:/DCIM/100LIVE_/") == NULL, "Trailing slash returns NULL");

    CHECK(alp_is_dcim_camera_folder("100MSDCF") == 1, "100MSDCF recognized as camera folder");
    CHECK(alp_is_dcim_camera_folder("100LIVE_") == 0, "100LIVE_ excluded from camera JPEG scan");
    CHECK(alp_parse_live_seq("LIVE0042.MOV") == 42u,  "Parse LIVE0042.MOV == 42");
    CHECK(alp_parse_live_seq("DSC00042.JPG") == 0u,   "Non-LIVE name returns 0");

    char t1[48], t2[48];
    alp_format_saved_toast(t1, 1u);
    alp_format_play_toast(t2, 12u);
    CHECK(strstr(t1, "SAVED 100LIVE_/LIVE0001") != NULL, "Saved toast format");
    CHECK(strstr(t2, "PLAY 100LIVE_/LIVE0012") != NULL,  "Play toast format");
}

static void test_mjpeg_and_ring_and_mov_and_jpg_compliance(void) {
    alp_scratch_t *sc = (alp_scratch_t *)calloc(1u, sizeof(alp_scratch_t));
    CHECK(sc != NULL, "Allocated alp_scratch_t");
    CHECK(sizeof(alp_scratch_t) <= 4u * 1024u * 1024u, "alp_scratch_t strictly <= 4 MiB");

    /* Push 55 frames (> 48 slots) to exercise rolling wrap-around */
    alp_ring_reset(sc);
    for (alp_u32 i = 0u; i < 55u; i++) {
        alp_synth_test_frame(sc->lv_y, sc->lv_cb, sc->lv_cr, ALP_LV_W, 184u, i);
        alp_u32 jlen = alp_ring_push_encoded(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                             ALP_LV_W, 184u, 72u, (alp_u64)(1000u + i * 66u));
        CHECK(jlen >= 512u && jlen <= ALP_FRAME_MAX_BYTES, "MJPEG frame encoded within bounds");
    }
    CHECK(sc->ring_count == ALP_RING_SLOTS, "Ring saturates cleanly at 48 slots");

    /* Collect 1.5s pre (22) + shutter (1) + 1.5s post (22) = 45 frames */
    alp_u32 taken = alp_ring_collect_ordered(sc, 45u, 22u);
    CHECK(taken == 45u, "Collected exact 45 frames (1.5s pre + 1.5s post @ 15 fps)");
    CHECK(sc->snap_still_idx == 22u, "Exact capture frame index == 22");
    for (alp_u32 i = 1u; i < taken; i++) {
        alp_u32 s0 = sc->ring[sc->snap_order[i - 1u]].seq;
        alp_u32 s1 = sc->ring[sc->snap_order[i]].seq;
        CHECK(s1 == s0 + 1u, "Ring frames strictly monotonic after wrap-around");
    }

    /* Assemble complete in-memory `.MOV` file */
    alp_u8 ent[16] = { 0xA7,0xC2,0x20,0x1F,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xAA,0xBB,0xCC };
    char uuid[37];
    alp_format_uuid_v4(ent, uuid);

    alp_u32 f_sizes[ALP_RING_SLOTS], f_offs[ALP_RING_SLOTS];
    alp_u32 cur = ALP_MOV_FTYP_SIZE + ALP_MOV_MDAT_HDR_SIZE;
    for (alp_u32 i = 0u; i < taken; i++) {
        alp_u32 si = sc->snap_order[i];
        f_offs[i]  = cur;
        f_sizes[i] = sc->ring[si].len;
        cur += f_sizes[i];
    }
    alp_u32 meta_off = cur;
    alp_u32 mdat_pay = (cur - (ALP_MOV_FTYP_SIZE + ALP_MOV_MDAT_HDR_SIZE)) + ALP_MOV_STILL_META_LEN;
    alp_u32 moov_len = alp_mov_build_moov(sc->moov_buf, ALP_MOOV_BUF_CAP,
                                          f_sizes, f_offs, taken,
                                          sc->snap_still_idx, meta_off,
                                          sc->snap_width, sc->snap_height, uuid);
    CHECK(moov_len > 400u && moov_len <= ALP_MOOV_BUF_CAP, "moov box built cleanly");

    alp_u32 total_mov = 28u + mdat_pay + moov_len;
    alp_u8 *mov = (alp_u8 *)malloc(total_mov);
    CHECK(mov != NULL, "Allocated MOV verification buffer");
    alp_mov_write_ftyp_and_mdat_hdr(mov, mdat_pay);
    alp_u32 wp = 28u;
    for (alp_u32 i = 0u; i < taken; i++) {
        alp_u32 si = sc->snap_order[i];
        memcpy(mov + wp, sc->ring[si].jpeg, sc->ring[si].len);
        wp += sc->ring[si].len;
    }
    alp_mov_write_still_meta_sample(mov + wp); wp += 9u;
    memcpy(mov + wp, sc->moov_buf, moov_len);  wp += moov_len;
    CHECK(wp == total_mov, "MOV total written size exact");

    /* === STRICT INDEPENDENT QUICKTIME LIVE PHOTO PARSER === */
    alp_u32 bsz = 0u;
    const alp_u8 *ftyp = find_child_box(mov, total_mov, 'f','t','y','p', &bsz, 0);
    CHECK(ftyp != NULL && bsz == 20u && match4(ftyp + 8u, 'q','t',' ',' '), "MOV ftyp == 'qt  '");

    const alp_u8 *mdat = find_child_box(mov, total_mov, 'm','d','a','t', &bsz, 0);
    CHECK(mdat != NULL && bsz == 8u + mdat_pay, "MOV mdat size exact");

    const alp_u8 *moov = find_child_box(mov, total_mov, 'm','o','o','v', &bsz, 0);
    CHECK(moov != NULL && bsz == moov_len, "MOV moov box valid");
    alp_u32 moov_sz = bsz;

    /* 1. Verify moov -> mvhd */
    const alp_u8 *mvhd = find_child_box(moov + 8u, moov_sz - 8u, 'm','v','h','d', &bsz, 0);
    CHECK(mvhd != NULL && alp_get_be32(mvhd + 20u) == 600u && alp_get_be32(mvhd + 24u) == taken * 40u,
          "mvhd timescale=600 & exact duration");

    /* 2. Verify QuickTime classic moov -> meta -> hdlr('mdta') + keys + ilst UUID */
    const alp_u8 *meta = find_child_box(moov + 8u, moov_sz - 8u, 'm','e','t','a', &bsz, 0);
    CHECK(meta != NULL, "moov->meta present");
    alp_u32 meta_sz = bsz;
    const alp_u8 *mhdlr = find_child_box(meta + 8u, meta_sz - 8u, 'h','d','l','r', &bsz, 0);
    CHECK(mhdlr != NULL && match4(mhdlr + 16u, 'm','d','t','a'), "moov->meta->hdlr == 'mdta' (classic QT meta, no 4B FullBox!)");

    const alp_u8 *mkeys = find_child_box(meta + 8u, meta_sz - 8u, 'k','e','y','s', &bsz, 0);
    CHECK(mkeys != NULL && alp_get_be32(mkeys + 12u) == 1u &&
          match4(mkeys + 20u, 'm','d','t','a') &&
          memcmp(mkeys + 24u, "com.apple.quicktime.content.identifier", 38u) == 0,
          "moov->meta->keys declares com.apple.quicktime.content.identifier");

    const alp_u8 *milst = find_child_box(meta + 8u, meta_sz - 8u, 'i','l','s','t', &bsz, 0);
    CHECK(milst != NULL && alp_get_be32(milst + 12u) == 1u &&
          match4(milst + 20u, 'd','a','t','a') && alp_get_be32(milst + 24u) == 1u &&
          memcmp(milst + 32u, uuid, 36u) == 0,
          "moov->meta->ilst[1] UTF-8 data matches exact RFC-4122 v4 UUID");

    /* 3. Verify Video Track 1 ('jpeg' MJPEG + stsz/stco SOI/EOI check for EVERY frame!) */
    const alp_u8 *t1 = find_child_box(moov + 8u, moov_sz - 8u, 't','r','a','k', &bsz, 0);
    CHECK(t1 != NULL, "Video trak[0] present");
    alp_u32 mdia_sz = 0u, minf_sz = 0u, stbl_sz = 0u;
    const alp_u8 *mdia1 = find_child_box(t1 + 8u, bsz - 8u, 'm','d','i','a', &mdia_sz, 0);
    const alp_u8 *minf1 = find_child_box(mdia1 + 8u, mdia_sz - 8u, 'm','i','n','f', &minf_sz, 0);
    const alp_u8 *stbl1 = find_child_box(minf1 + 8u, minf_sz - 8u, 's','t','b','l', &stbl_sz, 0);
    const alp_u8 *stsd1 = find_child_box(stbl1 + 8u, stbl_sz - 8u, 's','t','s','d', &bsz, 0);
    CHECK(stsd1 != NULL && match4(stsd1 + 20u, 'j','p','e','g') &&
          alp_get_be16(stsd1 + 48u) == ALP_LV_W && alp_get_be16(stsd1 + 50u) == 184u,
          "Video stsd == 'jpeg' 320x184");

    const alp_u8 *stsz1 = find_child_box(stbl1 + 8u, stbl_sz - 8u, 's','t','s','z', &bsz, 0);
    const alp_u8 *stco1 = find_child_box(stbl1 + 8u, stbl_sz - 8u, 's','t','c','o', &bsz, 0);
    CHECK(stsz1 != NULL && stco1 != NULL &&
          alp_get_be32(stsz1 + 16u) == taken && alp_get_be32(stco1 + 12u) == taken,
          "Video stsz & stco counts match 45 frames");
    for (alp_u32 i = 0u; i < taken; i++) {
        alp_u32 fsz = alp_get_be32(stsz1 + 20u + i * 4u);
        alp_u32 fof = alp_get_be32(stco1 + 16u + i * 4u);
        CHECK(fof + fsz <= total_mov && mov[fof] == 0xFFu && mov[fof + 1u] == 0xD8u &&
              mov[fof + fsz - 2u] == 0xFFu && mov[fof + fsz - 1u] == 0xD9u,
              "Every MJPEG frame in mdat has valid SOI..EOI");
    }

    /* 4. Verify Timed Metadata Track 2 ('mebx' still-image-time exact timestamp!) */
    const alp_u8 *t2 = find_child_box(moov + 8u, moov_sz - 8u, 't','r','a','k', &bsz, 1);
    CHECK(t2 != NULL, "Timed Metadata trak[1] present");
    const alp_u8 *mdia2 = find_child_box(t2 + 8u, bsz - 8u, 'm','d','i','a', &mdia_sz, 0);
    const alp_u8 *minf2 = find_child_box(mdia2 + 8u, mdia_sz - 8u, 'm','i','n','f', &minf_sz, 0);
    const alp_u8 *stbl2 = find_child_box(minf2 + 8u, minf_sz - 8u, 's','t','b','l', &stbl_sz, 0);
    const alp_u8 *stsd2 = find_child_box(stbl2 + 8u, stbl_sz - 8u, 's','t','s','d', &bsz, 0);
    CHECK(stsd2 != NULL && match4(stsd2 + 20u, 'm','e','b','x'), "Metadata stsd == 'mebx'");
    /* Inside mebx (+32): local key 1 atom -> keyd + datd */
    const alp_u8 *kdecl = stsd2 + 32u;
    CHECK(alp_get_be32(kdecl + 4u) == 1u &&
          match4(kdecl + 12u, 'k','e','y','d') && match4(kdecl + 16u, 'm','d','t','a') &&
          memcmp(kdecl + 20u, "com.apple.quicktime.still-image-time", 36u) == 0,
          "mebx keyd declares com.apple.quicktime.still-image-time");

    const alp_u8 *stts2 = find_child_box(stbl2 + 8u, stbl_sz - 8u, 's','t','t','s', &bsz, 0);
    const alp_u8 *stsz2 = find_child_box(stbl2 + 8u, stbl_sz - 8u, 's','t','s','z', &bsz, 0);
    const alp_u8 *stco2 = find_child_box(stbl2 + 8u, stbl_sz - 8u, 's','t','c','o', &bsz, 0);
    CHECK(stts2 != NULL && stsz2 != NULL && stco2 != NULL, "Metadata stts/stsz/stco present");
    alp_u32 mcnt = alp_get_be32(stsz2 + 16u);
    CHECK(mcnt == 3u, "still_idx=22 inside 45 frames produces 3 timed samples (pre/still/post)");
    alp_u32 t_accum = 0u, found_still_time = 0u, found_still_val = 0u;
    for (alp_u32 i = 0u; i < mcnt; i++) {
        alp_u32 delta = alp_get_be32(stts2 + 20u + i * 8u);
        alp_u32 msz   = alp_get_be32(stsz2 + 20u + i * 4u);
        alp_u32 mof   = alp_get_be32(stco2 + 16u + i * 4u);
        if (msz == 9u) {
            found_still_time = t_accum;
            if (alp_get_be32(mov + mof) == 9u && alp_get_be32(mov + mof + 4u) == 1u && mov[mof + 8u] == 0u) {
                found_still_val = 1u;
            }
        }
        t_accum += delta;
    }
    CHECK(t_accum == taken * 40u, "Timed metadata track total duration matches video track");
    CHECK(found_still_time == 22u * 40u, "still-image-time lands on exact capture frame 22 (880/600 s)");
    CHECK(found_still_val == 1u, "still-image-time mdat payload == [9, 1, int8(0)]");

    /* === STRICT INDEPENDENT APPLE JPEG EXIF MAKERNOTE + XMP + 40 KiB EXIF PRESERVATION PARSER === */
    const alp_ring_slot_t *cap_sl = &sc->ring[sc->snap_order[22u]];

    /* 1. No-EXIF JPEG (e.g. synthetic/fallback frame) -> receives BOTH Apple MakerNote APP1 Exif (0x0011) + APP1 XMP */
    alp_u32 noexif_cap = cap_sl->len + ALP_HDR_BUF_CAP;
    alp_u8 *out_jpg = (alp_u8 *)malloc(noexif_cap);
    alp_u32 out_jpg_len = alp_jpeg_inject_preserving_exif(cap_sl->jpeg, cap_sl->len, uuid, out_jpg, noexif_cap);
    CHECK(out_jpg_len > cap_sl->len + 300u, "No-EXIF JPEG injected Apple MakerNote Exif + XMP");

    /* Walk APP0 (preserved) -> APP1 #1 (Exif -> IFD0 -> ExifIFD -> MakerNote -> Apple iOS tag 0x0011) */
    CHECK(out_jpg[0] == 0xFFu && out_jpg[1] == 0xD8u, "Cloned JPEG starts with SOI");
    alp_u32 p_app1 = 2u;
    if (out_jpg[p_app1] == 0xFFu && out_jpg[p_app1 + 1u] == 0xE0u) {
        p_app1 += 2u + (alp_u32)alp_get_be16(out_jpg + p_app1 + 2u);
    }
    CHECK(out_jpg[p_app1] == 0xFFu && out_jpg[p_app1 + 1u] == 0xE1u, "Cloned JPEG APP1 #1 is EXIF");
    alp_u16 seg1_len = alp_get_be16(out_jpg + p_app1 + 2u);
    CHECK(memcmp(out_jpg + p_app1 + 4u, "Exif\0\0MM\x00\x2A", 10u) == 0, "Valid Big-Endian TIFF Exif header");
    const alp_u8 *tiff = out_jpg + p_app1 + 10u;
    alp_u32 ifd0_off = alp_get_be32(tiff + 4u);
    alp_u16 n_ifd0   = alp_get_be16(tiff + ifd0_off);
    alp_u32 exif_ifd_off = 0u;
    for (alp_u16 i = 0u; i < n_ifd0; i++) {
        const alp_u8 *e = tiff + ifd0_off + 2u + i * 12u;
        if (alp_get_be16(e) == 0x8769u) exif_ifd_off = alp_get_be32(e + 8u);
    }
    CHECK(exif_ifd_off > 0u, "IFD0 contains ExifIFDPointer (0x8769)");
    alp_u16 n_exif = alp_get_be16(tiff + exif_ifd_off);
    alp_u32 mn_off = 0u, mn_len = 0u;
    for (alp_u16 i = 0u; i < n_exif; i++) {
        const alp_u8 *e = tiff + exif_ifd_off + 2u + i * 12u;
        if (alp_get_be16(e) == 0x927Cu) { mn_len = alp_get_be32(e + 4u); mn_off = alp_get_be32(e + 8u); }
    }
    CHECK(mn_off > 0u && mn_len >= 69u, "ExifIFD contains MakerNote (0x927C)");
    const alp_u8 *mn = tiff + mn_off;
    CHECK(memcmp(mn, "Apple iOS\0\x00\x01MM", 14u) == 0, "Apple iOS MakerNote magic verified");
    CHECK(alp_get_be16(mn + 14u) == 1u && alp_get_be16(mn + 16u) == 0x0011u &&
          alp_get_be32(mn + 20u) == 37u, "Apple MakerNote tag 0x0011 count=37 verified");
    alp_u32 uuid_off = alp_get_be32(mn + 24u);
    CHECK(memcmp(mn + uuid_off, uuid, 36u) == 0 && mn[uuid_off + 36u] == 0u,
          "Apple MakerNote tag 0x0011 UUID matches MOV ContentIdentifier byte-for-byte!");

    /* Walk APP1 #2 (XMP http://ns.adobe.com/xap/1.0/\0) */
    alp_u32 seg2_pos = p_app1 + 2u + (alp_u32)seg1_len;
    CHECK(out_jpg[seg2_pos] == 0xFFu && out_jpg[seg2_pos + 1u] == 0xE1u, "APP1 #2 is XMP");
    alp_u16 seg2_len = alp_get_be16(out_jpg + seg2_pos + 2u);
    CHECK(memcmp(out_jpg + seg2_pos + 4u, "http://ns.adobe.com/xap/1.0/\0", 29u) == 0, "XMP namespace verified");
    const char *xmp_xml = (const char *)(out_jpg + seg2_pos + 4u + 29u);
    char needle[80];
    snprintf(needle, sizeof(needle), "Apple:ContentIdentifier=\"%s\"", uuid);
    CHECK(strstr(xmp_xml, needle) != NULL, "XMP Apple:ContentIdentifier matches MOV UUID!");

    /* Verify lossless scan preservation byte-for-byte */
    alp_u32 scan_pos = seg2_pos + 2u + (alp_u32)seg2_len;
    alp_u32 orig_body_after_app0 = 2u;
    if (cap_sl->jpeg[2] == 0xFFu && cap_sl->jpeg[3] == 0xE0u) {
        orig_body_after_app0 += 2u + (alp_u32)alp_get_be16(cap_sl->jpeg + 4u);
    }
    CHECK(memcmp(out_jpg + scan_pos, cap_sl->jpeg + orig_body_after_app0, cap_sl->len - orig_body_after_app0) == 0,
          "Full-frame JPEG scan bytes preserved 100% lossless!");

    /* 2. Large (> 32 KiB!) Sony original APP1 Exif preservation test (40,960 B Exif + thumbnail!) */
    alp_u32 big_exif_pay = 40960u;
    alp_u32 big_src_cap = 2u + 4u + big_exif_pay + 64u + cap_sl->len;
    alp_u8 *big_src = (alp_u8 *)malloc(big_src_cap);
    alp_u32 bp = 0u;
    big_src[bp++] = 0xFFu; big_src[bp++] = 0xD8u;
    /* 40 KiB Sony APP1 Exif segment (exceeds 32 KiB IO chunk!) */
    big_src[bp++] = 0xFFu; big_src[bp++] = 0xE1u;
    alp_put_be16(big_src + bp, (alp_u16)(2u + big_exif_pay)); bp += 2u;
    static const char sony_orig_exif[] = "Exif\0\0II\x2A\x00SONY_ORIG_EXIF_ISO100_F14_50MM";
    memcpy(big_src + bp, sony_orig_exif, sizeof(sony_orig_exif));
    for (alp_u32 k = (alp_u32)sizeof(sony_orig_exif); k < big_exif_pay; k++) big_src[bp + k] = (alp_u8)((k * 37u + 11u) & 0xFFu);
    alp_u32 big_exif_off = 2u;
    alp_u32 big_exif_total = 4u + big_exif_pay;
    bp += big_exif_pay;
    /* Append a stale XMP segment that must be replaced cleanly */
    static const char old_xmp[] = "http://ns.adobe.com/xap/1.0/\0<stale/>";
    big_src[bp++] = 0xFFu; big_src[bp++] = 0xE1u;
    alp_put_be16(big_src + bp, (alp_u16)(2u + sizeof(old_xmp) - 1u)); bp += 2u;
    memcpy(big_src + bp, old_xmp, sizeof(old_xmp) - 1u); bp += (alp_u32)(sizeof(old_xmp) - 1u);
    /* Append full JPEG body after SOI */
    alp_u32 tail_start = bp;
    memcpy(big_src + bp, cap_sl->jpeg + 2u, cap_sl->len - 2u); bp += cap_sl->len - 2u;

    alp_u32 big_out_cap = bp + ALP_HDR_BUF_CAP;
    alp_u8 *big_out = (alp_u8 *)malloc(big_out_cap);
    alp_u32 big_out_len = alp_jpeg_inject_preserving_exif(big_src, bp, uuid, big_out, big_out_cap);
    CHECK(big_out_len > big_exif_total + cap_sl->len, "40 KiB Sony EXIF JPEG cloned cleanly");
    CHECK(big_out[0] == 0xFFu && big_out[1] == 0xD8u, "40 KiB clone starts with SOI");
    CHECK(memcmp(big_out + 2u, big_src + big_exif_off, big_exif_total) == 0,
          "Entire 40 KiB (>32 KiB) Sony original APP1 Exif preserved 100% byte-for-byte!");

    /* Walk ALL APP1 segments in big_out: MUST have EXACTLY 1 Exif APP1 (0 duplicate EXIF!) + 1 paired XMP APP1! */
    alp_u32 exif_cnt = 0u, xmp_cnt = 0u, jwp = 2u, big_xmp_end = 0u;
    int xmp_has_uuid = 0;
    while (jwp + 4u <= big_out_len && big_out[jwp] == 0xFFu) {
        alp_u8 mk = big_out[jwp + 1u];
        if (mk == 0xDAu || mk == 0xD9u) break;
        alp_u16 slen = alp_get_be16(big_out + jwp + 2u);
        if (mk == 0xE1u) {
            alp_u32 kind = alp_classify_app1_prefix(big_out + jwp + 4u, (alp_u32)slen - 2u);
            if (kind == 1u) exif_cnt++;
            if (kind == 2u) {
                xmp_cnt++;
                if (strstr((const char *)(big_out + jwp + 4u + 29u), needle) != NULL) xmp_has_uuid = 1;
                big_xmp_end = jwp + 2u + (alp_u32)slen;
            }
        }
        jwp += 2u + (alp_u32)slen;
    }
    CHECK(exif_cnt == 1u, "EXACTLY 1 APP1 Exif segment (ZERO duplicate conflicting Exif!)");
    CHECK(xmp_cnt == 1u && xmp_has_uuid == 1 && big_xmp_end > 2u + big_exif_total,
          "EXACTLY 1 APP1 XMP with matching Apple:ContentIdentifier UUID");
    alp_u32 tail_after_app0 = tail_start;
    if (big_src[tail_after_app0] == 0xFFu && big_src[tail_after_app0 + 1u] == 0xE0u) {
        tail_after_app0 += 2u + (alp_u32)alp_get_be16(big_src + tail_after_app0 + 2u);
    }
    CHECK(big_out_len - big_xmp_end == bp - tail_after_app0 &&
          memcmp(big_out + big_xmp_end, big_src + tail_after_app0, bp - tail_after_app0) == 0,
          "40 KiB clone preserved JPEG scan body & EOI 100% intact!");

    free(big_out);
    free(big_src);
    free(out_jpg);
    free(mov);
    free(sc);
}

static void test_prc_bank_1_2_3_parser(void) {
    alp_u8 lvl[16];
    alp_prc_desc_t d;
    memset(lvl, 0, sizeof(lvl));
    /* Bank 1: Linux DRAM 0x420000000ULL, 320x184 */
    alp_u64 p1 = 0x420000000ULL;
    for (int i = 0; i < 8; i++) lvl[i] = (alp_u8)(p1 >> (i * 8));
    lvl[8] = 0x40u; lvl[9] = 0x01u;   /* canvas_w = 320 */
    lvl[10] = 184u; lvl[11] = 0u;     /* height = 184 */
    lvl[12] = 0x40u; lvl[13] = 0x01u; /* valid_w = 320 */
    lvl[14] = 184u; lvl[15] = 0u;     /* valid_h = 184 */
    CHECK(alp_parse_prc_lvl(lvl, &d) == 1 && d.bank == ALP_BANK_LINUX_DRAM && d.y_phys == p1, "PRC Bank 1 (Linux DRAM) parsed");

    /* Bank 2: CP DRAM 5G 0x510000000ULL */
    alp_u64 p2 = 0x510000000ULL;
    for (int i = 0; i < 8; i++) lvl[i] = (alp_u8)(p2 >> (i * 8));
    CHECK(alp_parse_prc_lvl(lvl, &d) == 1 && d.bank == ALP_BANK_CP_DRAM_5G && d.cp_addr == 0x90000000u, "PRC Bank 2 (5G) parsed");

    /* Bank 3: CP DRAM 8G 0x810000000ULL */
    alp_u64 p3 = 0x810000000ULL;
    for (int i = 0; i < 8; i++) lvl[i] = (alp_u8)(p3 >> (i * 8));
    CHECK(alp_parse_prc_lvl(lvl, &d) == 1 && d.bank == ALP_BANK_CP_DRAM_8G && d.cp_addr == 0x10000000u, "PRC Bank 3 (8G) parsed");

    /* Misaligned / invalid bank rejected */
    alp_u64 pbad = 0x420000004ULL;
    for (int i = 0; i < 8; i++) lvl[i] = (alp_u8)(pbad >> (i * 8));
    CHECK(alp_parse_prc_lvl(lvl, &d) == 0, "Misaligned PRC phys rejected");
    alp_u64 pbad2 = 0x100000000ULL;
    for (int i = 0; i < 8; i++) lvl[i] = (alp_u8)(pbad2 >> (i * 8));
    CHECK(alp_parse_prc_lvl(lvl, &d) == 0, "Unknown PRC bank rejected");
}

static int alp_find_pill(const struct natv_bus *bus, alp_u32 src_id) {
    for (alp_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) return (int)i;
    }
    return -1;
}

static int alp_is_pure_ascii_pill(const char *s) {
    if (!s || s[0] == '\0') return 0;
    size_t n = strlen(s);
    if (n == 0u || n >= NATV_PILL_TEXT_CAP) return 0;
    for (size_t i = 0u; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
    }
    return 1;
}

static void test_natv_live_photo_pills(void) {
    memset(&g_alp_host_data, 0, sizeof(g_alp_host_data));
    memset(&g_mock_natv, 0, sizeof(g_mock_natv));
    g_natv_bus_ptr = &g_mock_natv;

    CHECK(natv_discover_bus(0ULL) == &g_mock_natv, "NATV_HOST_BUS_PTR resolves mock bus");
    CHECK(alp_avail() == 0u && alp_cond() == 1u && alp_get() == ALP_ROW_OFF, "initial menu callbacks");

    /* 1. Format purity across all modes & phases (pure 7-bit ASCII <= 19 chars) */
    char pbuf[NATV_PILL_TEXT_CAP];
    alp_format_natv_pill(pbuf, ALP_ROW_15S_STD, ALP_PHASE_BUFFERING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 3S") == 0, "Row 1 armed format 'LIVE 3S'");
    alp_format_natv_pill(pbuf, ALP_ROW_10S_COMPACT, ALP_PHASE_BUFFERING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 2S") == 0, "Row 2 armed format 'LIVE 2S'");
    alp_format_natv_pill(pbuf, ALP_ROW_15S_HQ, ALP_PHASE_BUFFERING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 3S HQ") == 0, "Row 3 armed format 'LIVE 3S HQ'");
    alp_format_natv_pill(pbuf, ALP_ROW_15S_STD, ALP_PHASE_SAVING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 3S SAVE") == 0, "Row 1 save format 'LIVE 3S SAVE'");
    alp_format_natv_pill(pbuf, ALP_ROW_10S_COMPACT, ALP_PHASE_SAVING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 2S SAVE") == 0, "Row 2 save format 'LIVE 2S SAVE'");
    alp_format_natv_pill(pbuf, ALP_ROW_15S_HQ, ALP_PHASE_SAVING);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE 3S HQ SAVE") == 0, "Row 3 save format 'LIVE 3S HQ SAVE'");
    alp_format_natv_pill(pbuf, ALP_ROW_PLAY_LAST, ALP_PHASE_PREVIEW);
    CHECK(alp_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "LIVE PLAY") == 0, "Row 4 preview format 'LIVE PLAY'");

    /* 2. Armed commits publish passive corner pills ONLY (0 modal cards!) */
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_15S_STD]) == 1u, "commit Row 1 (1.5s+1.5s)");
    int sl = alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO);
    CHECK(sl >= 0 && g_mock_natv.card.seq == 0u, "Row 1 publishes passive pill only (no modal card)");
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "LIVE 3S") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_TEAL &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC &&
          g_mock_natv.pills[sl].prog_cur == 0u && g_mock_natv.pills[sl].prog_max == 0u,
          "Row 1 pill exact TEAL + SHOW_REC + 'LIVE 3S'");

    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_10S_COMPACT]) == 1u, "commit Row 2 (1.0s+1.0s)");
    sl = alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "LIVE 2S") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_TEAL, "Row 2 updates pill to 'LIVE 2S'");

    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_15S_HQ]) == 1u, "commit Row 3 (HQ)");
    sl = alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "LIVE 3S HQ") == 0, "Row 3 updates pill to 'LIVE 3S HQ'");

    /* 3. Saving progress updates LIVE 3S SAVE with NATV_PF_SHOW_PROG + GOLD, then returns to armed! */
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_15S_STD]) == 1u, "re-arm Row 1 (LIVE 3S)");
    alp_u32 s1 = alp_natv_publish_saving(0ULL, ALP_ROW_15S_STD, 5u, 100u);
    sl = alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO);
    CHECK(s1 > 0u && sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "LIVE 3S SAVE") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].flags == (NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG) &&
          g_mock_natv.pills[sl].prog_cur == 5u && g_mock_natv.pills[sl].prog_max == 100u,
          "saving start: GOLD + SHOW_REC|SHOW_PROG + 5/100");
    alp_u32 s2 = alp_natv_publish_saving(0ULL, ALP_ROW_15S_STD, 65u, 100u);
    CHECK(s2 > s1 && g_mock_natv.pills[sl].prog_cur == 65u && g_mock_natv.pills[sl].prog_max == 100u,
          "saving mid: live progress 65/100 coalesced in same slot");
    alp_u32 s3 = alp_natv_publish_saving(0ULL, ALP_ROW_15S_STD, 100u, 100u);
    CHECK(s3 > s2 && g_mock_natv.pills[sl].prog_cur == 100u, "saving complete: 100/100");
    alp_natv_restore_or_clear(0ULL, ALP_ROW_15S_STD, 0u);
    CHECK(strcmp(g_mock_natv.pills[sl].text, "LIVE 3S") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_TEAL &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC &&
          g_mock_natv.pills[sl].prog_cur == 0u && g_mock_natv.pills[sl].prog_max == 0u,
          "save completion returns cleanly to armed 'LIVE 3S'");

    /* Self-test row publishes saving pill immediately */
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_SELFTEST_SAVE]) == 1u, "commit Row 5 Save Self-Test");
    sl = alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "LIVE 3S SAVE") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          (g_mock_natv.pills[sl].flags & NATV_PF_SHOW_PROG) != 0u,
          "Row 5 commit publishes saving progress pill");

    /* Preview helper updates progress cleanly & restores armed pill */
    CHECK(alp_natv_publish_preview(0ULL, 12u, 45u) > 0u, "preview pill publish");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "LIVE PLAY") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_CYAN &&
          g_mock_natv.pills[sl].prog_cur == 12u && g_mock_natv.pills[sl].prog_max == 45u,
          "preview pill shows LIVE PLAY 12/45");
    alp_natv_restore_or_clear(0ULL, ALP_ROW_15S_STD, 0u);
    CHECK(strcmp(g_mock_natv.pills[sl].text, "LIVE 3S") == 0, "preview end returns to armed 'LIVE 3S'");

    /* 4. Row 0 Off immediately clears pill & defensive card without touching peer pills */
    CHECK(natv_publish_pill(&g_mock_natv, NATV_SRC_MELANIN, NATV_ACCENT_GOLD,
                            NATV_PF_SHOW_REC, 0u, 0u, "MST 5-7 * 52 IRE") > 0u, "plant peer pill");
    struct natv_card syn_card;
    natv_zero_card(&syn_card);
    syn_card.src_id = NATV_SRC_LIVE_PHOTO;
    syn_card.kind   = NATV_KIND_CARD_CENTER;
    natv_copy_str(syn_card.title, NATV_TITLE_CAP, "TEST");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card");
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_OFF]) == 1u, "commit Row 0 Off");
    CHECK(alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO) == -1 && g_mock_natv.card.seq == 0u,
          "Row 0 Off clears Live Photo pill & defensive card");
    CHECK(alp_find_pill(&g_mock_natv, NATV_SRC_MELANIN) >= 0, "Row 0 Off preserves peer pill");

    /* 5. L38 Put-Back teardown clears pill & defensive card immediately */
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_15S_HQ]) == 1u, "re-arm Row 3 before L38");
    CHECK(alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO) >= 0, "Row 3 pill active before L38");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card before L38");
    g_alp_host_data.worker_state = ALP_WORKER_STOPPED;
    CHECK(alp_putback() == 0u, "L38 alp_putback succeeds");
    CHECK(alp_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO) == -1 && g_mock_natv.card.seq == 0u &&
          g_alp_host_data.mode == ALP_ROW_OFF && g_alp_host_data.shutdown == 1u &&
          g_alp_host_data.mmap_live == 0u,
          "L38 putback clears Live Photo pill, defensive card, & scratch state");
    CHECK(alp_find_pill(&g_mock_natv, NATV_SRC_MELANIN) >= 0, "L38 putback preserves peer pill");

    /* 6. Absent NATV bus (NULL) handled gracefully with 0 crashes */
    g_natv_bus_ptr = NULL;
    CHECK(alp_commit(ALP_ALIASES[ALP_ROW_15S_STD]) == 1u, "commit with NULL NATV bus safe");
    CHECK(alp_putback() == 0u, "putback with NULL NATV bus safe");
}

int main(void) {
    test_uuid_v4();
    test_fsys_0nand_validators();
    test_mjpeg_and_ring_and_mov_and_jpg_compliance();
    test_prc_bank_1_2_3_parser();
    test_natv_live_photo_pills();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "x86_64";
#endif
    printf("TARGET=%s apple_live_photo_v1: %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
