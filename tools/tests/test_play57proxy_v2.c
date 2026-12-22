#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "play57proxy_v2.h"

/* --- Virtual Fsys mock for exhaustive host testing --- */
typedef struct {
    const char *path;
    uint8_t    *data;
    size_t      size;
} vfile_t;

static vfile_t g_files[16];
static int     g_nfiles = 0;

typedef struct {
    int    in_use;
    int    file_idx;
    size_t pos;
} vhandle_t;

static vhandle_t g_handles[8];
static int g_open_count  = 0;
static int g_close_count = 0;
static uint32_t g_max_read_chunk = 0; /* 0 = unlimited; >0 simulates partial Fsys_Read */
static uint32_t g_last_pb_aspect = 0xdeadbeefU;
static int      g_pb_calls = 0;

void mpr_publish_pb_aspect(uint32_t pb_word) {
    g_last_pb_aspect = pb_word;
    g_pb_calls++;
}

static void vfs_reset(void) {
    for (int i = 0; i < g_nfiles; i++) free(g_files[i].data);
    g_nfiles = 0;
    memset(g_handles, 0, sizeof(g_handles));
    g_open_count  = 0;
    g_close_count = 0;
    g_max_read_chunk = 0;
    g_last_pb_aspect = 0xdeadbeefU;
    g_pb_calls = 0;
}

static void wr_be16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static void wr_be64(uint8_t *p, uint64_t v) {
    wr_be32(p, (uint32_t)(v >> 32));
    wr_be32(p + 4, (uint32_t)v);
}

/* Build synthetic Sony-like MP4 with ftyp + mdat (optional 64-bit largesize) + moov -> VisualSampleEntry */
static void vfs_add_mp4(const char *path, uint32_t fcc, uint16_t w, uint16_t h,
                        int large_mdat, size_t mdat_pad, size_t moov_prefix_pad) {
    size_t ftyp_sz = 24;
    size_t mdat_hdr = large_mdat ? 16 : 8;
    size_t mdat_sz = mdat_hdr + mdat_pad;
    size_t entry_sz = 100;
    size_t moov_body = moov_prefix_pad + entry_sz + 32;
    size_t moov_sz = 8 + moov_body;
    size_t total = ftyp_sz + mdat_sz + moov_sz;
    uint8_t *buf = (uint8_t *)calloc(1, total);

    /* ftyp */
    wr_be32(buf + 0, (uint32_t)ftyp_sz);
    memcpy(buf + 4, "ftyp", 4);
    memcpy(buf + 8, "XAVC", 4);

    /* mdat */
    size_t o = ftyp_sz;
    if (large_mdat) {
        wr_be32(buf + o, 1);
        memcpy(buf + o + 4, "mdat", 4);
        wr_be64(buf + o + 8, (uint64_t)mdat_sz);
    } else {
        wr_be32(buf + o, (uint32_t)mdat_sz);
        memcpy(buf + o + 4, "mdat", 4);
    }
    o += mdat_sz;

    /* moov */
    wr_be32(buf + o, (uint32_t)moov_sz);
    memcpy(buf + o + 4, "moov", 4);
    o += 8;

    /* Fill moov prefix with non-zero noise plus a decoy 'avc1' without valid SampleEntry header */
    for (size_t i = 0; i < moov_prefix_pad; i++) buf[o + i] = (uint8_t)(0x41 + (i % 13));
    if (moov_prefix_pad >= 32) {
        memcpy(buf + o + 8, "avc1", 4); /* decoy: reserved bytes are non-zero! */
    }
    o += moov_prefix_pad;

    /* Real VisualSampleEntry */
    wr_be32(buf + o, (uint32_t)entry_sz);
    wr_be32(buf + o + 4, fcc);
    /* +8..+13 reserved[6] = 0 */
    wr_be16(buf + o + 14, 1); /* data_reference_index = 1 */
    /* +16..+31 pre_defined/reserved = 0 */
    wr_be16(buf + o + 0x20, w);
    wr_be16(buf + o + 0x22, h);

    g_files[g_nfiles].path = path;
    g_files[g_nfiles].data = buf;
    g_files[g_nfiles].size = total;
    g_nfiles++;
}

static int vfs_find(const char *path) {
    for (int i = 0; i < g_nfiles; i++)
        if (strcmp(g_files[i].path, path) == 0) return i;
    return -1;
}

int mpr_fsys_stat(const char *path, void *stat_buf) {
    (void)stat_buf;
    return vfs_find(path) >= 0 ? 0 : -1;
}

int mpr_fsys_open(const char *path, uint64_t *out_handle, int mode) {
    if (mode != 1) return -1;
    int idx = vfs_find(path);
    if (idx < 0) return -1;
    for (int i = 0; i < 8; i++) {
        if (!g_handles[i].in_use) {
            g_handles[i].in_use = 1;
            g_handles[i].file_idx = idx;
            g_handles[i].pos = 0;
            *out_handle = (uint64_t)(i + 1);
            g_open_count++;
            return 0;
        }
    }
    return -1;
}

int mpr_fsys_seek(uint64_t handle, int64_t offset, int whence, uint64_t *out_pos) {
    if (whence != 0 || handle == 0 || handle > 8) return -1;
    vhandle_t *h = &g_handles[handle - 1];
    if (!h->in_use || offset < 0 || (size_t)offset > g_files[h->file_idx].size) return -1;
    h->pos = (size_t)offset;
    if (out_pos) *out_pos = (uint64_t)h->pos;
    return 0;
}

int mpr_fsys_read(uint64_t handle, void *buf, uint32_t count) {
    if (handle == 0 || handle > 8) return -1;
    vhandle_t *h = &g_handles[handle - 1];
    if (!h->in_use) return -1;
    vfile_t *f = &g_files[h->file_idx];
    if (h->pos >= f->size) return 0;
    size_t avail = f->size - h->pos;
    size_t n = count < avail ? count : avail;
    if (g_max_read_chunk > 0 && n > g_max_read_chunk) n = g_max_read_chunk;
    memcpy(buf, f->data + h->pos, n);
    h->pos += n;
    return (int)n;
}

int mpr_fsys_close(uint64_t handle) {
    if (handle == 0 || handle > 8 || !g_handles[handle - 1].in_use) return -1;
    g_handles[handle - 1].in_use = 0;
    g_close_count++;
    return 0;
}

static char g_str_pool[8][300];
static int  g_str_slot = 0;

static void set_str(pb_std_string_t *s, const char *v) {
    char *dst = g_str_pool[g_str_slot++ & 7];
    strncpy(dst, v, 299);
    dst[299] = '\0';
    s->ptr = dst;
    s->len = strlen(dst);
}

void mpr_str_assign(pb_std_string_t *dst, const pb_std_string_t *src) {
    set_str(dst, src->ptr);
}

void *mpr_str_assign_cstr(pb_std_string_t *dst, const char *s) {
    set_str(dst, s);
    return dst;
}

static int g_fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); g_fails++; } \
} while (0)

static mp_reopen_state_t g_rst;
static pb_start_param_t *g_cur_p = NULL;
static uint32_t g_cb_evt = 0xffU, g_cb_status = 0xffU;
static int      g_cb_calls = 0, g_int_stop_calls = 0, g_dec_open_calls = 0;

static int mock_dec_open(void) {
    g_dec_open_calls++;
    uint32_t fmt = reopen_calc_fmt(g_cur_p);
    if (fmt == 0U) return 2;
    reopen_on_decopen_ok(&g_rst, fmt);
    return 0;
}
static void mock_mp_cb(uint32_t evt, uint32_t status) {
    g_cb_evt = evt;
    g_cb_status = status;
    g_cb_calls++;
}
static void mock_int_stop(void) { g_int_stop_calls++; }

static void reset_reopen_mocks(pb_start_param_t *p) {
    memset(&g_rst, 0, sizeof(g_rst));
    g_cur_p = p;
    g_cb_evt = 0xffU; g_cb_status = 0xffU;
    g_cb_calls = 0; g_int_stop_calls = 0; g_dec_open_calls = 0;
}

int main(void) {
    /* Test 1: 5.7K HEVC + hasProxy=1 (720p AVC proxy) -> redirects, AVC/Long, hasProxy=0 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0001.MP4", 0x68766331U, 5760, 3840, 1, 2000, 1008); /* straddles 1024B chunk! */
    vfs_add_mp4("a:/M4ROOT/SUB/C0001S03.MP4", 0x61766331U, 1280, 720, 0, 500, 64);
    pb_start_param_t p;
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0001.MP4");
    set_str(&p.proxy_path, "a:/M4ROOT/SUB/C0001S03.MP4");
    set_str(&p.nrt_xml, "a:/M4ROOT/CLIP/C0001M01.XML");
    p.has_proxy = 1;
    p.video_codec = 1; /* HEVC */
    p.gop_struct = 1;  /* Intra */
    p.frame_rate = 24;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C0001S03.MP4") == 0, "T1 main_path redirected");
    CHECK(p.has_proxy == 0, "T1 has_proxy cleared");
    CHECK(p.video_codec == 0, "T1 video_codec switched HEVC->AVC");
    CHECK(p.gop_struct == 0, "T1 gop_struct switched to Long");
    CHECK(p.nrt_xml.len == 0 && p.nrt_xml.ptr[0] == '\0', "T1 nrt_xml cleared on proxy redirect");
    CHECK(g_last_pb_aspect == PB_ASPECT_3_2 && g_pb_calls == 1, "T1 published 3:2 PB aspect");
    CHECK(g_open_count == g_close_count && g_open_count == 2, "T1 no fd leak");

    /* Test 2: 6.9K HEVC + hasProxy=0 fallback -> derives SUB/C0002S03.MP4 (1080p HEVC proxy!) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0002.MP4", 0x68766331U, 6912, 2880, 1, 4096, 1500);
    vfs_add_mp4("a:/M4ROOT/SUB/C0002S03.MP4", 0x68766331U, 1920, 1080, 0, 256, 48);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0002.MP4");
    p.has_proxy = 0;
    p.video_codec = 0;
    p.gop_struct = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C0002S03.MP4") == 0, "T2 derived S03 path");
    CHECK(p.has_proxy == 0, "T2 has_proxy stays 0");
    CHECK(p.video_codec == 1, "T2 HEVC proxy sets codec=1");
    CHECK(p.gop_struct == 0, "T2 gop=Long");
    CHECK(g_last_pb_aspect == PB_ASPECT_24_1, "T2 6.9K 2.4:1 published 2.4:1 PB aspect");
    CHECK(g_open_count == g_close_count, "T2 no fd leak");

    /* Test 3: 5.7K with S01.MP4 fallback (older Sony proxy naming) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0003.MP4", 0x61766331U, 5760, 3840, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C0003S01.MP4", 0x61766331U, 1280, 720, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0003.MP4");
    p.has_proxy = 0;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C0003S01.MP4") == 0, "T3 derived S01 fallback");
    CHECK(g_open_count == g_close_count, "T3 no fd leak");

    /* Test 4: 5.7K with NO proxy on card -> CLEAN REJECT (video_codec=2, main_path="", has_proxy=0)!
     * Prevents sending 5760x3840 to stock 4K av-cam.bin (which freezes without error!). */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0004.MP4", 0x68766331U, 5760, 3840, 0, 256, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0004.MP4");
    p.has_proxy = 1; /* stale DB flag pointing to deleted proxy */
    set_str(&p.proxy_path, "a:/M4ROOT/SUB/C0004S03.MP4");
    p.video_codec = 1;
    p.gop_struct = 1;
    og_proxy_redirect(&p);
    CHECK(p.video_codec == 2, "T4 no-proxy sets video_codec=2 (SendCodecDecOpen clean reject)");
    CHECK(strcmp(p.main_path.ptr, "") == 0 && p.main_path.len == 0, "T4 no-proxy clears main_path (ChangeContents safe)");
    CHECK(p.has_proxy == 0, "T4 no-proxy clears has_proxy");
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T4 no-proxy resets PB aspect to 16:9");
    CHECK(g_open_count == g_close_count && g_open_count == 1, "T4 only opened main, no fd leak");

    /* Test 5: 4K 3:2 (3840x2560) with proxy present -> MUST NOT redirect (native 4K 3:2 playback!) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0005.MP4", 0x68766331U, 3840, 2560, 0, 256, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C0005S03.MP4", 0x61766331U, 1280, 720, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0005.MP4");
    set_str(&p.proxy_path, "a:/M4ROOT/SUB/C0005S03.MP4");
    p.has_proxy = 1;
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C0005.MP4") == 0, "T5 4K 3:2 NOT redirected");
    CHECK(p.has_proxy == 1 && p.video_codec == 1, "T5 4K 3:2 untouched");
    CHECK(g_last_pb_aspect == PB_ASPECT_3_2, "T5 4K 3:2 published 3:2 PB aspect");
    CHECK(g_open_count == g_close_count && g_open_count == 1, "T5 proxy never opened");

    /* Test 6: 4K 16:9 (3840x2160) & FHD (1920x1080) -> untouched, publishes 16:9 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0006.MP4", 0x61766331U, 1920, 1080, 0, 64, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0006.MP4");
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C0006.MP4") == 0, "T6 FHD untouched");
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T6 FHD published 16:9 PB aspect");

    /* Test 7: Corrupt / zero-size / invalid moov box MP4 -> terminates cleanly without hang or crash */
    vfs_reset();
    uint8_t *bad = (uint8_t *)calloc(1, 64);
    wr_be32(bad, 4); /* invalid box size < 8 */
    memcpy(bad + 4, "moov", 4);
    g_files[0].path = "a:/M4ROOT/CLIP/BAD.MP4";
    g_files[0].data = bad;
    g_files[0].size = 64;
    g_nfiles = 1;
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/BAD.MP4");
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/BAD.MP4") == 0, "T7 corrupt box safe");
    CHECK(g_open_count == g_close_count, "T7 no fd leak");

    /* Test 8: Long Cinema Clip Naming path (> 160 chars, up to Sony's 255B limit) */
    vfs_reset();
    const char *long_main =
        "a:/PRIVATE/M4ROOT/CLIP/"
        "A001C0008_261205_R1AB_OPEN_GATE_57K_CINEMA_REEL_NAME_EXCEEDING_160_BYTES_0123456789_"
        "0123456789_0123456789_0123456789_0123456789_0123456789_0123456789.MP4";
    const char *long_sub =
        "a:/PRIVATE/M4ROOT/SUB/"
        "A001C0008_261205_R1AB_OPEN_GATE_57K_CINEMA_REEL_NAME_EXCEEDING_160_BYTES_0123456789_"
        "0123456789_0123456789_0123456789_0123456789_0123456789_0123456789S03.MP4";
    CHECK(strlen(long_main) > 170 && strlen(long_sub) < 260, "T8 long path length check");
    vfs_add_mp4(long_main, 0x68766331U, 5760, 3840, 0, 128, 64);
    vfs_add_mp4(long_sub,  0x61766331U, 1280,  720, 0, 128, 64);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, long_main);
    p.has_proxy = 0;
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, long_sub) == 0, "T8 long cinema path derived & redirected");
    CHECK(p.video_codec == 0 && p.gop_struct == 0, "T8 long path codec updated");
    CHECK(g_open_count == g_close_count, "T8 no fd leak");

    /* Test 9: Partial Fsys_Read (64-byte short reads) + exact worst-case 1024B boundary overlap */
    vfs_reset();
    g_max_read_chunk = 64; /* forces many short reads across moov & chunk boundaries! */
    vfs_add_mp4("a:/M4ROOT/CLIP/C0009.MP4", 0x68766331U, 5760, 3840, 1, 512, 988); /* exact 988B boundary! */
    vfs_add_mp4("a:/M4ROOT/SUB/C0009S03.MP4", 0x61766331U, 1280, 720, 0, 128, 992); /* exact 992B boundary! */
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0009.MP4");
    p.has_proxy = 0;
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C0009S03.MP4") == 0, "T9 partial-read + boundary redirect");
    CHECK(p.video_codec == 0, "T9 partial-read codec");
    CHECK(g_open_count == g_close_count, "T9 no fd leak");

    /* Test 10: Bogus >4K "proxy" file -> must NOT redirect to >4K file, rejects cleanly! */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0010.MP4", 0x68766331U, 5760, 3840, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C0010S03.MP4", 0x68766331U, 5760, 3840, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0010.MP4");
    set_str(&p.proxy_path, "a:/M4ROOT/SUB/C0010S03.MP4");
    p.has_proxy = 1;
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(p.video_codec == 2 && strcmp(p.main_path.ptr, "") == 0, "T10 >4K proxy cleanly rejected");
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T10 bogus proxy resets PB aspect to 16:9");
    CHECK(g_open_count == g_close_count, "T10 no fd leak");

    /* Test 11: 4K 2.4:1 (3840x1600) -> native playback (NOT redirected), publishes PB_ASPECT_24_1 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0011.MP4", 0x68766331U, 3840, 1600, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0011.MP4");
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C0011.MP4") == 0, "T11 4K 2.4:1 NOT redirected");
    CHECK(g_last_pb_aspect == PB_ASPECT_24_1, "T11 4K 2.4:1 published 2.4:1 PB aspect");
    CHECK(g_open_count == g_close_count && g_open_count == 1, "T11 no fd leak");

    /* Test 12: 5.7K 2.4:1 (5760x2400) + 1080p HEVC proxy -> redirected, nrt_xml cleared, PB_ASPECT_24_1 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0012.MP4", 0x68766331U, 5760, 2400, 1, 256, 64);
    vfs_add_mp4("a:/M4ROOT/SUB/C0012S03.MP4", 0x68766331U, 1920, 1080, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0012.MP4");
    set_str(&p.nrt_xml, "a:/M4ROOT/CLIP/C0012M01.XML");
    p.has_proxy = 0;
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C0012S03.MP4") == 0, "T12 5.7K 2.4:1 redirected");
    CHECK(p.nrt_xml.len == 0 && p.nrt_xml.ptr[0] == '\0', "T12 nrt_xml cleared");
    CHECK(p.video_codec == 1 && p.gop_struct == 0, "T12 HEVC proxy codec=1 Long");
    CHECK(g_last_pb_aspect == PB_ASPECT_24_1, "T12 5.7K 2.4:1 published 2.4:1 PB aspect");
    CHECK(g_open_count == g_close_count && g_open_count == 2, "T12 no fd leak");

    /* Test 13: 1080p 3:2 (1920x1280) -> native playback, publishes PB_ASPECT_3_2 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0013.MP4", 0x61766331U, 1920, 1280, 0, 64, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0013.MP4");
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C0013.MP4") == 0, "T13 1080p 3:2 untouched");
    CHECK(g_last_pb_aspect == PB_ASPECT_3_2, "T13 1080p 3:2 published 3:2 PB aspect");

    /* Test 14: 4K 16:9 (3840x2160) -> native playback, publishes PB_ASPECT_16_9 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C0014.MP4", 0x68766331U, 3840, 2160, 0, 64, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C0014.MP4");
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C0014.MP4") == 0, "T14 4K 16:9 untouched");
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T14 4K 16:9 published 16:9 PB aspect");

    /* Test 15: Full Wave 14 ChangeContents cross-codec sequence:
     * Cold 4K 2.4:1 HEVC (0xf) -> ChangeContents 5.7K 2.4:1 AVC proxy (5) -> ChangeContents 6.9K 2.4:1 AVC proxy (5, fast path!)
     * -> ChangeContents 4K 3:2 HEVC (0xf) -> normal PbStop (16:9 reset) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C4061.MP4", 0x68766331U, 3840, 1600, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4062.MP4", 0x68766331U, 5760, 2400, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4062S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4063.MP4", 0x68766331U, 6912, 2880, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4063S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4060.MP4", 0x68766331U, 3840, 2560, 0, 128, 32);
    memset(&p, 0, sizeof(p));
    reset_reopen_mocks(&p);
    /* 15a: Cold 4K 2.4:1 HEVC */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4061.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_getpb(&g_rst, &p);
    CHECK(g_rst.reopen_flag == 0 && g_last_pb_aspect == PB_ASPECT_24_1, "T15a cold 4K 2.4:1 no reopen");
    CHECK(mock_dec_open() == 0 && g_rst.open_fmt == 0xfU, "T15a DecOpen records HEVC 0xf");
    /* 15b: ChangeContents (state=2 PLAY) -> 5.7K 2.4:1 AVC proxy */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4062.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    g_rst.sb_change_contents = 1U;
    CHECK(p.video_codec == 0 && g_rst.reopen_flag == 2U, "T15b HEVC->AVC sets reopen_flag=2");
    CHECK(reopen_on_decstop(&g_rst, 5U) == 0xfU, "T15b DecStop uses old open_fmt=0xf (NOT new 5!)");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 1U) == 1, "T15b DecStopComplete routes to DecClose");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 0xfU && g_rst.open_fmt == 0U, "T15b DecClose uses 0xf and clears open_fmt");
    int pb_before = g_pb_calls;
    reopen_on_decclose_aspect(&g_rst);
    CHECK(g_pb_calls == pb_before, "T15b DecClose suppresses 16:9 aspect flicker during reopen");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 0, "T15b ProcInPlayStopCmp reopens AVC");
    CHECK(g_rst.open_fmt == 5U && g_rst.reopen_flag == 0U && g_cb_calls == 0, "T15b AVC 5 open, no error cb");
    /* 15c: ChangeContents (state=4 PAUSE) -> 6.9K 2.4:1 AVC proxy (SAME CODEC -> fast path!) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4063.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 4U);
    CHECK(p.video_codec == 0 && g_rst.reopen_flag == 0U, "T15c AVC->AVC fast path (reopen_flag=0)");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 1U) == 0, "T15c same-codec skips DecClose");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == -1, "T15c stock SendMovieReaderStart");
    /* 15d: ChangeContents (state=2 PLAY) -> 4K 3:2 HEVC (AVC->HEVC reopen!) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4060.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    CHECK(g_rst.reopen_flag == 2U && g_last_pb_aspect == PB_ASPECT_3_2, "T15d AVC->HEVC sets reopen_flag=2 & 3:2");
    CHECK(reopen_on_decstop(&g_rst, 0xfU) == 5U, "T15d DecStop closes old AVC 5");
    CHECK(reopen_on_decclose_fmt(&g_rst, 0xfU) == 5U && g_rst.open_fmt == 0U, "T15d DecClose closes old AVC 5");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 0 && g_rst.open_fmt == 0xfU, "T15d reopens HEVC 0xf");
    /* 15e: Normal PbStop (state=6) resets 16:9 */
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 6U) == 1, "T15e PbStop closes codec");
    CHECK(reopen_on_decclose_fmt(&g_rst, 0xfU) == 0xfU && g_rst.open_fmt == 0U, "T15e PbStop clears open_fmt");
    reopen_on_decclose_aspect(&g_rst);
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T15e PbStop resets 16:9 aspect");

    /* Test 16: ProcInPlayPbStart cross-codec (HEVC -> 5.7K AVC proxy) */
    reset_reopen_mocks(&p);
    g_rst.open_fmt = 0xfU;
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4062.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_getpb(&g_rst, &p);
    CHECK(g_rst.reopen_flag == 1U && reopen_on_playpb_needs_stop(&g_rst) == 1, "T16 ProcInPlayPbStart triggers DecStop + PREP");
    CHECK(reopen_on_decstop(&g_rst, 5U) == 0xfU, "T16 DecStop uses old HEVC 0xf");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 1U) == 1, "T16 routes to DecClose");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 0xfU && g_rst.open_fmt == 0U, "T16 DecClose closes HEVC 0xf");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 0 && g_rst.open_fmt == 5U, "T16 reopens AVC 5");

    /* Test 17: ChangeContents -> No-Proxy 6.9K (C4017) clean close + error cb(3,2) + IntStop(IDLE) + zero wedge */
    vfs_add_mp4("a:/M4ROOT/CLIP/C4017.MP4", 0x68766331U, 6912, 2880, 1, 128, 32);
    reset_reopen_mocks(&p);
    g_rst.open_fmt = 0xfU; g_rst.sb_change_contents = 1U;
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4017.MP4"); p.video_codec = 1; p.gop_struct = 0; p.has_proxy = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    CHECK(p.video_codec == 2U && g_rst.reopen_flag == 2U, "T17 No-Proxy sets video_codec=2 & reopen_flag=2");
    CHECK(reopen_on_decstop(&g_rst, 5U) == 0xfU, "T17 DecStop sends old HEVC 0xf (NOT stale 5!)");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 1U) == 1, "T17 routes to DecClose");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 0xfU && g_rst.open_fmt == 0U, "T17 DecClose closes old HEVC 0xf");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 2, "T17 DecOpen rejects cleanly with 2");
    CHECK(g_rst.open_fmt == 0U && g_rst.reopen_flag == 0U && g_rst.sb_change_contents == 0U, "T17 state cleanly reset");
    CHECK(g_cb_calls == 1 && g_cb_evt == 3U && g_cb_status == 2U && g_int_stop_calls == 1, "T17 fires CHANGE_CONTENTS_CMP(err=2) + IntStop");
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T17 aspect reset to 16:9");

    /* Test 18: ProcInPlayPbStart -> No-Proxy fires PB_START_CMP(0, 2) + IntStop */
    reset_reopen_mocks(&p);
    g_rst.open_fmt = 5U;
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4017.MP4"); p.video_codec = 1; p.gop_struct = 0; p.has_proxy = 0;
    reopen_on_getpb(&g_rst, &p);
    CHECK(g_rst.reopen_flag == 1U, "T18 ProcInPlayPbStart No-Proxy sets reopen_flag=1");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 5U && g_rst.open_fmt == 0U, "T18 closes old AVC 5");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 2, "T18 rejects cleanly");
    CHECK(g_cb_calls == 1 && g_cb_evt == 0U && g_cb_status == 2U && g_int_stop_calls == 1, "T18 fires PB_START_CMP(0, 2) + IntStop");

    /* Test 19: PbStop interrupting mid-reopen (state=6 in DecStopComplete) clears reopen_flag & resets 16:9 */
    reset_reopen_mocks(&p);
    g_rst.open_fmt = 0xfU; g_rst.reopen_flag = 2U; g_last_pb_aspect = PB_ASPECT_24_1;
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 6U) == 1 && g_rst.reopen_flag == 0U, "T19 PbStop clears reopen_flag");
    reopen_on_decclose_aspect(&g_rst);
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T19 PbStop mid-reopen still resets 16:9 aspect");

    /* Test 20: AVC Intra (0,1 -> 0x14, e.g. C4005) <-> AVC Long proxy (0,0 -> 5) triggers reopen */
    reset_reopen_mocks(&p);
    g_rst.open_fmt = 0x14U;
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4062.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    CHECK(g_rst.reopen_flag == 2U && reopen_on_decstop(&g_rst, 5U) == 0x14U, "T20 AVC Intra->Long triggers reopen & stops 0x14");
    /* Invalid ChangeContents state (state=0 IDLE) must NOT overwrite reopen_flag */
    g_rst.open_fmt = 0xfU; g_rst.reopen_flag = 0U;
    reopen_on_chg(&g_rst, &p, 0U);
    CHECK(g_rst.reopen_flag == 0U, "T20 ChangeContents in IDLE does not set reopen_flag");

    /* Test 21: Wave 14.1 RecvCallbackDecOpenComplete across ALL s_state values {0,1,2,4,5,6,7,8}
     * AND full live sequence C4067 -> C4068 -> C4069 -> C4071 -> C4073 -> C4075 -> C4017(No-Proxy) -> C4076! */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C4067.MP4", 0x68766331U, 3840, 2560, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4068.MP4", 0x68766331U, 3840, 1600, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4069.MP4", 0x68766331U, 5760, 3840, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4069S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4071.MP4", 0x68766331U, 5760, 2400, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4071S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4073.MP4", 0x68766331U, 6912, 2880, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4073S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4075.MP4", 0x68766331U, 3840, 1600, 0, 128, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4017.MP4", 0x68766331U, 6912, 2880, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C4076.MP4", 0x68766331U, 5760, 3840, 1, 128, 32);
    vfs_add_mp4("a:/M4ROOT/SUB/C4076S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    memset(&p, 0, sizeof(p));
    reset_reopen_mocks(&p);

    /* 21a: RecvCallbackDecOpenComplete state matrix (reopen_open_pending=2) */
    const uint32_t ok_states[5] = {1U, 2U, 4U, 5U, 8U};
    for (int i = 0; i < 5; i++) {
        uint32_t stv = ok_states[i];
        g_rst.reopen_open_pending = 2U;
        g_rst.mp_state = stv;
        CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &stv) == 1 && stv == 1U && g_rst.reopen_open_pending == 0U,
              "T21a DecOpenComplete promotes active/reopen state -> PREP & starts reader(0)");
    }
    const uint32_t stop_states[4] = {0U, 3U, 6U, 7U};
    for (int i = 0; i < 4; i++) {
        uint32_t stv = stop_states[i];
        g_rst.reopen_open_pending = 2U;
        CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &stv) == 0 && g_rst.reopen_open_pending == 0U,
              "T21a DecOpenComplete drops reader start when interrupted by IDLE/NEXT/STOP/INT_STOP");
    }
    /* Cold open (reopen_open_pending==0): ONLY state 1 starts reader */
    for (uint32_t s = 0; s <= 8; s++) {
        uint32_t stv = s;
        g_rst.reopen_open_pending = 0U;
        CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &stv) == (s == 1U ? 1 : 0),
              "T21a cold DecOpenComplete preserves 100% stock state==1 gate");
    }

    /* 21b: Full Wave 14.1 sequence C4067 -> C4068(EOF state=8!) -> C4069 -> C4071 -> C4073 -> C4075 -> C4017 -> C4076 */
    reset_reopen_mocks(&p);
    /* C4067 (cold IDLE -> HEVC 0xf) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4067.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_getpb(&g_rst, &p);
    CHECK(mock_dec_open() == 0 && g_rst.open_fmt == 0xfU && g_rst.reopen_open_pending == 0U, "T21b C4067 cold HEVC");
    uint32_t cur_st = 1U;
    CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &cur_st) == 1, "T21b C4067 DecOpenComplete");
    /* C4068 (same codec HEVC, fast path) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4068.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    CHECK(g_rst.reopen_flag == 0U && g_rst.open_fmt == 0xfU, "T21b C4068 same-codec HEVC");
    /* C4068 finishes -> state=8 (INTERNAL_PAUSE), ChangeContents -> C4069 (5.7K -> AVC proxy) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4069.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 8U);
    g_rst.sb_change_contents = 1U; g_rst.mp_state = 8U;
    CHECK(p.video_codec == 0U && g_rst.reopen_flag == 2U, "T21b C4069 from state=8 sets reopen_flag=2");
    CHECK(reopen_on_decstop(&g_rst, 5U) == 0xfU, "T21b C4069 DecStop uses old HEVC 0xf");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 8U) == 1 && g_rst.reopen_flag == 2U && g_rst.mp_state == 1U,
          "T21b DecStopComplete in state=8 preserves reopen_flag=2 & promotes to PREP!");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 0xfU && g_rst.open_fmt == 0U && g_rst.reopen_flag == 2U,
          "T21b C4069 DecClose closes HEVC 0xf");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 0, "T21b C4069 opens AVC 5");
    CHECK(g_rst.open_fmt == 5U && g_rst.reopen_open_pending == 2U, "T21b C4069 reopen_open_pending=2");
    cur_st = 2U; /* Simulate s_state still PLAY=2 at DecOpenComplete! */
    CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &cur_st) == 1 && cur_st == 1U && g_rst.reopen_open_pending == 0U,
          "T21b C4069 DecOpenComplete starts reader even if s_state==2!");
    /* C4071 & C4073 (AVC -> AVC same-codec fast path) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4071.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    CHECK(p.video_codec == 0U && g_rst.reopen_flag == 0U && g_last_pb_aspect == PB_ASPECT_24_1, "T21b C4071 same-codec AVC");
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4073.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 4U);
    CHECK(p.video_codec == 0U && g_rst.reopen_flag == 0U && g_last_pb_aspect == PB_ASPECT_24_1, "T21b C4073 same-codec AVC");
    /* C4075 (4K 2.4:1 HEVC -> AVC->HEVC cross-codec reopen!) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4075.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_chg(&g_rst, &p, 5U);
    CHECK(p.video_codec == 1U && g_rst.reopen_flag == 2U && reopen_on_decstop(&g_rst, 0xfU) == 5U, "T21b C4075 AVC->HEVC reopen");
    CHECK(reopen_on_decstop_cmp_route_close(&g_rst, 5U) == 1, "T21b C4075 DecStopComplete routes close");
    CHECK(reopen_on_decclose_fmt(&g_rst, 0xfU) == 5U && g_rst.open_fmt == 0U, "T21b C4075 DecClose closes AVC 5");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 0 && g_rst.open_fmt == 0xfU, "T21b C4075 opens HEVC");
    cur_st = 5U; /* Simulate s_state=5 FRAME at DecOpenComplete! */
    CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &cur_st) == 1 && cur_st == 1U, "T21b C4075 DecOpenComplete starts reader!");
    /* C4017 (No-Proxy 6.9K) -> clean reject -> IDLE */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4017.MP4"); p.video_codec = 1; p.gop_struct = 0; p.has_proxy = 0;
    reopen_on_chg(&g_rst, &p, 2U);
    g_rst.sb_change_contents = 1U;
    CHECK(p.video_codec == 2U && g_rst.reopen_flag == 2U, "T21b C4017 No-Proxy triggers reopen");
    CHECK(reopen_on_decclose_fmt(&g_rst, 5U) == 0xfU && g_rst.open_fmt == 0U, "T21b C4017 closes HEVC");
    CHECK(reopen_on_playstop_cmp(&g_rst, mock_dec_open, mock_mp_cb, mock_int_stop) == 2, "T21b C4017 clean reject");
    CHECK(g_rst.open_fmt == 0U && g_rst.reopen_flag == 0U && g_rst.reopen_open_pending == 0U && g_rst.sb_change_contents == 0U,
          "T21b C4017 clears all reopen state");
    /* C4076 (5.7K 3:2 -> cold IDLE after C4017!) */
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4076.MP4"); p.video_codec = 1; p.gop_struct = 0;
    reopen_on_getpb(&g_rst, &p);
    CHECK(p.video_codec == 0U && g_rst.reopen_flag == 0U && mock_dec_open() == 0 && g_rst.open_fmt == 5U, "T21b C4076 cold IDLE after No-Proxy!");
    cur_st = 1U;
    CHECK(reopen_on_decopen_cmp_starts_reader(&g_rst, &cur_st) == 1, "T21b C4076 cold DecOpenComplete passes!");

    /* Test 22 (Wave 23B P1-03): Exact aspect classification (4:3, 3:2, 16:9, 2.00:1, 2.40:1)
     * + 'hev1' FourCC (0x31766568) probing + 2048 B moov chunk straddling! */
    /* 22a: 5760x4320 (4:3 PAL Open Gate, hev1!) + 1280x720 proxy -> redirects & publishes PB_ASPECT_4_3 (0x50420304) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C4300.MP4", 0x68657631U, 5760, 4320, 1, 256, 2036); /* straddles 2048B boundary! */
    vfs_add_mp4("a:/M4ROOT/SUB/C4300S03.MP4", 0x68657631U, 1920, 1080, 0, 128, 64); /* hev1 proxy -> codec=1 */
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C4300.MP4");
    p.has_proxy = 0; p.video_codec = 0; p.gop_struct = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C4300S03.MP4") == 0, "T22a 5760x4320 4:3 redirected to S03");
    CHECK(p.video_codec == 1 && p.gop_struct == 0, "T22a hev1 proxy detected as HEVC (codec=1)");
    CHECK(g_last_pb_aspect == PB_ASPECT_4_3, "T22a 5760x4320 publishes PB_ASPECT_4_3 (0x50420304)");
    CHECK(g_open_count == g_close_count && g_open_count == 2, "T22a no fd leak");

    /* 22b: 5760x3840 (3:2 OG, hev1) -> PB_ASPECT_3_2 (0x50420203) */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C3200.MP4", 0x68657631U, 5760, 3840, 1, 128, 4092); /* multi-2048B chunk scan */
    vfs_add_mp4("a:/M4ROOT/SUB/C3200S03.MP4", 0x61766331U, 1280, 720, 0, 64, 32);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C3200.MP4");
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/SUB/C3200S03.MP4") == 0, "T22b 5760x3840 hev1 redirected");
    CHECK(g_last_pb_aspect == PB_ASPECT_3_2, "T22b 5760x3840 publishes PB_ASPECT_3_2 (0x50420203)");

    /* 22c: 3840x1920 (2.00:1 Univisium, hev1) -> native playback, PB_ASPECT_2_1 (0x50420102), NOT 2.40:1! */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C2000.MP4", 0x68657631U, 3840, 1920, 0, 128, 48);
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C2000.MP4");
    p.video_codec = 1;
    og_proxy_redirect(&p);
    CHECK(strcmp(p.main_path.ptr, "a:/M4ROOT/CLIP/C2000.MP4") == 0, "T22c 3840x1920 native (<=4096)");
    CHECK(g_last_pb_aspect == PB_ASPECT_2_1, "T22c 3840x1920 publishes PB_ASPECT_2_1 (0x50420102, NOT 2.40:1!)");

    /* 22d: 6912x2880 (2.40:1) & 3840x2160 (16:9) & direct mp4_probe_video on hev1 */
    vfs_reset();
    vfs_add_mp4("a:/M4ROOT/CLIP/C2400.MP4", 0x68657631U, 6912, 2880, 1, 128, 64);
    vfs_add_mp4("a:/M4ROOT/SUB/C2400S03.MP4", 0x68657631U, 1920, 1080, 0, 64, 32);
    vfs_add_mp4("a:/M4ROOT/CLIP/C1609.MP4", 0x68657631U, 3840, 2160, 0, 64, 32);
    uint32_t pr_hev1 = mp4_probe_video("a:/M4ROOT/CLIP/C2400.MP4");
    CHECK(MP4_PROBE_W(pr_hev1) == 6912U && MP4_PROBE_H(pr_hev1) == 2880U && MP4_PROBE_CODEC(pr_hev1) == 1U,
          "T22d mp4_probe_video decodes hev1 6912x2880 codec=1");
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C2400.MP4");
    og_proxy_redirect(&p);
    CHECK(g_last_pb_aspect == PB_ASPECT_24_1 && p.video_codec == 1U, "T22d 6912x2880 publishes PB_ASPECT_24_1");
    memset(&p, 0, sizeof(p));
    set_str(&p.main_path, "a:/M4ROOT/CLIP/C1609.MP4");
    og_proxy_redirect(&p);
    CHECK(g_last_pb_aspect == PB_ASPECT_16_9, "T22d 3840x2160 hev1 publishes PB_ASPECT_16_9");
    CHECK(g_open_count == g_close_count, "T22d no fd leak");

    vfs_reset();
    if (g_fails == 0) {
        printf("ALL PLAY57PROXY_V2 HOST UNIT TESTS PASSED (22/22 suites, 0 failures)!\n");
        return 0;
    }
    fprintf(stderr, "FAILED: %d assertions failed\n", g_fails);
    return 1;
}
