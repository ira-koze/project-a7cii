#ifndef PLAY57PROXY_V2_H
#define PLAY57PROXY_V2_H

#include <stdint.h>

typedef struct {
    char    *ptr;
    uint64_t len;
    uint8_t  sso[16];
} pb_std_string_t; /* 0x20 bytes, libstdc++ __cxx11::basic_string<char> */

typedef struct {
    pb_std_string_t main_path;   /* +0x00 */
    uint8_t         has_proxy;   /* +0x20 */
    uint8_t         pad21[7];    /* +0x21..+0x27 (verified unused padding in libmpr.so) */
    pb_std_string_t proxy_path;  /* +0x28 */
    pb_std_string_t nrt_xml;     /* +0x48 */
    uint32_t        unk68;       /* +0x68 */
    uint32_t        unk6c;       /* +0x6c */
    uint32_t        video_codec; /* +0x70: 0=AVC, 1=HEVC, 2=invalid (clean SendCodecDecOpen reject) */
    uint32_t        gop_struct;  /* +0x74: 0=Long, 1=Intra */
    uint32_t        frame_rate;  /* +0x78 */
} pb_start_param_t;

extern int   mpr_fsys_stat(const char *path, void *stat_buf);
extern int   mpr_fsys_open(const char *path, uint64_t *out_handle, int mode);
extern int   mpr_fsys_seek(uint64_t handle, int64_t offset, int whence, uint64_t *out_pos);
extern int   mpr_fsys_read(uint64_t handle, void *buf, uint32_t count);
extern int   mpr_fsys_close(uint64_t handle);
extern void  mpr_str_assign(pb_std_string_t *dst, const pb_std_string_t *src);
extern void *mpr_str_assign_cstr(pb_std_string_t *dst, const char *s);
extern void  mpr_publish_pb_aspect(uint32_t pb_word);

/* Packed mp4_probe_video return:
 *   0 on failure, else ((codec & 1) << 28) | ((height & 0x3fff) << 14) | (width & 0x3fff)
 *   where codec: 0=AVC, 1=HEVC; width/height in 320..8511. */
#define MP4_PROBE_W(v)     ((v) & 0x3fffU)
#define MP4_PROBE_H(v)     (((v) >> 14) & 0x3fffU)
#define MP4_PROBE_CODEC(v) ((v) >> 28)

#define PB_ASPECT_16_9     0x50420000U
#define PB_ASPECT_3_2      0x50420203U
#define PB_ASPECT_4_3      0x50420304U
#define PB_ASPECT_2_1      0x50420102U
#define PB_ASPECT_24_1     0x5042050cU

uint32_t mp4_probe_video(const char *path);
int      derive_proxy_path(const char *main_path, uint64_t len, char *out, uint32_t out_cap, char digit);
void     og_proxy_redirect(pb_start_param_t *p);

#ifdef HOST_TEST
/* Wave 14.1 Cross-Codec Reopen state machine mirror (matches play57proxy_v2_reopen.S) */
typedef struct {
    uint32_t open_fmt;            /* 0=closed, 5=AVC Long, 0x14=AVC Intra, 0xf=HEVC */
    uint32_t reopen_flag;         /* 0=none, 1=ProcInPlayPbStart, 2=ChangeContents */
    uint32_t reopen_open_pending; /* 0=cold open, 1/2=reopen DecOpen in flight -> Start(0) */
    uint32_t mp_state;            /* libmpr MoviePlayer::s_state (0..8) */
    uint8_t  sb_change_contents;  /* libmpr MoviePlayer::sb_changeContents */
} mp_reopen_state_t;

uint32_t reopen_calc_fmt(const pb_start_param_t *p);
void     reopen_on_getpb(mp_reopen_state_t *st, pb_start_param_t *p);
void     reopen_on_chg(mp_reopen_state_t *st, pb_start_param_t *p, uint32_t mp_state);
void     reopen_on_decopen_ok(mp_reopen_state_t *st, uint32_t fmt);
uint32_t reopen_on_decstop(const mp_reopen_state_t *st, uint32_t computed_fmt);
uint32_t reopen_on_decclose_fmt(mp_reopen_state_t *st, uint32_t computed_fmt);
void     reopen_on_decclose_aspect(const mp_reopen_state_t *st);
int      reopen_on_playpb_needs_stop(const mp_reopen_state_t *st);
int      reopen_on_decstop_cmp_route_close(mp_reopen_state_t *st, uint32_t mp_state);
int      reopen_on_playstop_cmp(mp_reopen_state_t *st, int (*dec_open_fn)(void),
                                void (*cb_fn)(uint32_t, uint32_t), void (*int_stop_fn)(void));
int      reopen_on_decopen_cmp_starts_reader(mp_reopen_state_t *st, uint32_t *io_mp_state);
#endif

#endif
