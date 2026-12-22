#include "play57proxy_v2.h"

#ifdef HOST_TEST
typedef uint32_t __attribute__((aligned(1))) u32_u;
typedef uint64_t __attribute__((aligned(1))) u64_u;

static inline uint32_t rd_be32(const uint8_t *p) { return __builtin_bswap32(*(const u32_u *)p); }

static uint32_t scan_moov_chunk(const uint8_t *buf, uint32_t n) {
    for (uint32_t i = 4U; i + 32U <= n; i++) {
        const uint8_t *q = buf + i;
        uint32_t fcc = *(const u32_u *)q;
        if (fcc != 0x31637661U && fcc != 0x31637668U && fcc != 0x31766568U) continue; /* avc1, hvc1, hev1 */
        if (rd_be32(q - 4U) - 86U >= 8192U) continue;
        if (*(const u64_u *)(q + 4U) != 0x0100000000000000ULL) continue;
        uint32_t wh = rd_be32(q + 0x1cU);
        uint32_t w  = wh >> 16;
        uint32_t h  = wh & 0xffffU;
        if (((w - 320U) | (h - 240U)) < 8192U)
            return (((fcc >> 3) & 1U) << 28) | (h << 14) | w;
    }
    return 0U;
}

uint32_t mp4_probe_video(const char *path) {
    uint64_t fh = 0;
    if (!path || mpr_fsys_open(path, &fh, 1) != 0)
        return 0U;

    uint32_t res = 0U;
    uint64_t off = 0, cur = 0;
    uint8_t  buf[2084]; /* 2048 B chunk + 36 B carry overlap (4x fewer SD reads) */

    for (int box = 32; box--; ) {
        if (mpr_fsys_seek(fh, (int64_t)off, 0, &cur) != 0) break;
        int r = mpr_fsys_read(fh, buf, 16U);
        if (r < 8) break;

        uint64_t sz = rd_be32(buf);
        uint32_t hl = 8U;
        if (sz == 1U) {
            if (r < 16) break;
            sz = __builtin_bswap64(*(const u64_u *)(buf + 8));
            hl = 16U;
        }
        if (sz != 0U && sz < hl) break;

        if (*(const u32_u *)(buf + 4) == 0x766f6f6dU) { /* 'moov' */
            uint32_t left = (sz == 0U || sz - hl > 262144ULL) ? 262144U : (uint32_t)(sz - hl);
            if (mpr_fsys_seek(fh, (int64_t)(off + hl), 0, &cur) != 0) break;
            uint32_t carry = 0U;
            while (left) {
                uint32_t want = left > 2048U ? 2048U : left;
                int got = mpr_fsys_read(fh, buf + carry, want);
                if (got <= 0) break;
                uint32_t tot = carry + (uint32_t)got;
                if ((res = scan_moov_chunk(buf, tot)) != 0U) break;
                left -= (uint32_t)got;
                carry = tot > 36U ? 36U : tot;
                for (uint32_t k = 0U; k < carry; k++) buf[k] = buf[tot - carry + k];
            }
            break;
        }

        if (sz == 0U || off + sz <= off) break;
        off += sz;
    }

    mpr_fsys_close(fh);
    return res;
}

int derive_proxy_path(const char *s, uint64_t len64, char *out, uint32_t cap, char digit) {
    if (!s || !out || len64 < 12ULL || len64 + 8ULL >= cap)
        return 0;
    const char *stem_e = s + len64 - 4U;
    if (stem_e[0] != '.' || stem_e[3] != '4')
        return 0;

    for (const char *p = stem_e - 7U; p >= s; p--) {
        if (p[0] == '/' && p[5] == '/' &&
            (*(const u32_u *)(p + 1) & ~0x20202020U) == 0x50494c43U) {
            char *d = out;
            const char *q = s;
            while (q < p) *d++ = *q++;
            *(u32_u *)d = 0x4255532fU;
            d[4] = '/';
            d += 5;
            q = p + 6;
            while (q < stem_e) *d++ = *q++;
            *(u32_u *)d = 0x2e003053U | ((uint32_t)(uint8_t)digit << 16);
            *(u32_u *)(d + 4) = 0x0034504dU;
            return 1;
        }
    }
    return 0;
}
#endif

void og_proxy_redirect(pb_start_param_t *p) {
    uint32_t pb_aspect = PB_ASPECT_16_9;
    if (!p->main_path.ptr || p->main_path.len < 8U)
        goto pub;

    uint32_t info   = mp4_probe_video(p->main_path.ptr);
    uint32_t main_w = MP4_PROBE_W(info);
    uint32_t main_h = MP4_PROBE_H(info);

    if (main_w && main_h) {
        uint32_t w10 = main_w * 10U;
        if (w10 <= main_h * 14U)      pb_aspect = PB_ASPECT_4_3;
        else if (w10 <= main_h * 16U) pb_aspect = PB_ASPECT_3_2;
        else if (w10 >= main_h * 22U) pb_aspect = PB_ASPECT_24_1;
        else if (w10 >= main_h * 19U) pb_aspect = PB_ASPECT_2_1;
    }

    if (main_w <= 4096U)
        goto pub;

    char derived[264];
    const char *px = (const char *)0;
    for (int step = 0; step < 3; step++) {
        const char *cand = (const char *)0;
        if (step == 0) {
            if (p->has_proxy && p->proxy_path.len)
                cand = p->proxy_path.ptr;
        } else if (derive_proxy_path(p->main_path.ptr, p->main_path.len, derived,
                                     sizeof(derived), (char)('5' - 2 * step))) {
            cand = derived;
        }
        if (cand) {
            info = mp4_probe_video(cand);
            if (info && MP4_PROBE_W(info) <= 4096U) {
                px = cand;
                break;
            }
        }
    }

    if (!px) {
        pb_aspect  = PB_ASPECT_16_9;
        derived[0] = '\0';
        px         = derived;
        info       = 2U << 28;
    }

    mpr_str_assign_cstr(&p->main_path, px);
    derived[0] = '\0';
    mpr_str_assign_cstr(&p->nrt_xml, derived);
    p->has_proxy   = 0U;
    p->video_codec = MP4_PROBE_CODEC(info);
    p->gop_struct  = 0U;

pub:
    mpr_publish_pb_aspect(pb_aspect);
}

#ifdef HOST_TEST
uint32_t reopen_calc_fmt(const pb_start_param_t *p) {
    if (p->video_codec == 0U)
        return p->gop_struct == 1U ? 0x14U : 5U;
    if (p->video_codec == 1U)
        return 0xfU;
    return 0U;
}

static void reopen_mark_if_diff(mp_reopen_state_t *st, const pb_start_param_t *p, uint32_t flag) {
    uint32_t new_fmt = reopen_calc_fmt(p);
    st->reopen_flag = (st->open_fmt != 0U && new_fmt != st->open_fmt) ? flag : 0U;
    st->reopen_open_pending = 0U;
}

void reopen_on_getpb(mp_reopen_state_t *st, pb_start_param_t *p) {
    og_proxy_redirect(p);
    reopen_mark_if_diff(st, p, 1U);
}

void reopen_on_chg(mp_reopen_state_t *st, pb_start_param_t *p, uint32_t mp_state) {
    og_proxy_redirect(p);
    if (mp_state <= 8U && (((1U << mp_state) & 0x134U) != 0U))
        reopen_mark_if_diff(st, p, 2U);
}

void reopen_on_decopen_ok(mp_reopen_state_t *st, uint32_t fmt) {
    st->open_fmt = fmt;
    st->reopen_flag = 0U;
}

uint32_t reopen_on_decstop(const mp_reopen_state_t *st, uint32_t computed_fmt) {
    return st->open_fmt != 0U ? st->open_fmt : computed_fmt;
}

uint32_t reopen_on_decclose_fmt(mp_reopen_state_t *st, uint32_t computed_fmt) {
    uint32_t fmt = st->open_fmt != 0U ? st->open_fmt : computed_fmt;
    st->open_fmt = 0U;
    st->reopen_open_pending = 0U;
    return fmt;
}

void reopen_on_decclose_aspect(const mp_reopen_state_t *st) {
    if (st->reopen_flag == 0U)
        mpr_publish_pb_aspect(PB_ASPECT_16_9);
}

int reopen_on_playpb_needs_stop(const mp_reopen_state_t *st) {
    return st->reopen_flag != 0U ? 1 : 0;
}

int reopen_on_decstop_cmp_route_close(mp_reopen_state_t *st, uint32_t mp_state) {
    if (mp_state <= 8U && (((1U << mp_state) & 0x36U) != 0U))
        return st->reopen_flag != 0U ? 1 : 0;
    if (mp_state == 8U && st->reopen_flag != 0U) {
        st->mp_state = 1U;
        return 1;
    }
    st->reopen_flag = 0U;
    st->reopen_open_pending = 0U;
    return (mp_state <= 8U && (((1U << mp_state) & 0x1c0U) != 0U)) ? 1 : 0;
}

int reopen_on_playstop_cmp(mp_reopen_state_t *st, int (*dec_open_fn)(void),
                           void (*cb_fn)(uint32_t, uint32_t), void (*int_stop_fn)(void)) {
    uint32_t old = st->reopen_flag;
    if (old == 0U)
        return -1; /* stock SendMovieReaderStart */
    st->reopen_flag = 0U;
    st->reopen_open_pending = old;
    int err = dec_open_fn();
    if (err == 0)
        return 0;
    st->reopen_open_pending = 0U;
    mpr_publish_pb_aspect(PB_ASPECT_16_9);
    st->sb_change_contents = 0U;
    cb_fn(old == 2U ? 3U : 0U, 2U);
    int_stop_fn();
    return err;
}

int reopen_on_decopen_cmp_starts_reader(mp_reopen_state_t *st, uint32_t *io_mp_state) {
    uint32_t pend = st->reopen_open_pending;
    if (pend == 0U)
        return (*io_mp_state == 1U) ? 1 : 0;
    st->reopen_open_pending = 0U;
    if (*io_mp_state == 1U)
        return 1;
    if (*io_mp_state <= 8U && (((1U << *io_mp_state) & 0x134U) != 0U)) {
        *io_mp_state = 1U;
        st->mp_state = 1U;
        return 1;
    }
    return 0;
}
#endif
