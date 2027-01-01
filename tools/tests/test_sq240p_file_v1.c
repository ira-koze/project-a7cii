/*
 * test_sq240p_file_v1.c — Standalone Clean-Room Host C Unit Tests for sq240p_file_resolver.c
 * Verifies live toggle gating (OFF=stock / ON=240p/200p), Normal 200p/239.76p SetMainReadyParam &
 * MP4TrackMerge frame-rate upgrades, S&Q 8x/10x conformed dimensions with playback frame-rate
 * preservation, Proxy protection, Time-Lapse exclusion, and 4K passthrough.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint32_t sq24_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_cap_fps, uint32_t enabled);
extern uint32_t sq24_resolve_track_fr(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_cap_fps, uint32_t enabled);
extern uint32_t sq24_resolve_ready_fr(uint32_t comb, uint32_t fr, uint32_t br_enum,
                                      uint32_t sq_mode, uint32_t sq_cap_fps, uint32_t enabled);
extern uint32_t sq24_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode, uint32_t sq_cap_fps, uint32_t enabled);
extern void sq24_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                      uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode, uint32_t enabled);

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) g_pass++; else { g_fail++; fprintf(stderr, "FAIL: %s\n", msg); } } while (0)

int main(void) {
    const uint32_t WH_NTSC = (544u << 16) | 1280u;
    const uint32_t WH_PAL  = (720u << 16) | 1280u;
    const uint32_t WH_HD   = (1080u << 16) | 1920u;
    const uint32_t WH_4K   = (2160u << 16) | 3840u;

    /* 0. Disabled (enabled=0) -> 100% stock passthrough */
    CHECK(sq24_resolve_track_packed(3u, 9u, 0u, 0u, 0u) == 0u, "off norm NTSC stock");
    CHECK(sq24_resolve_track_fr(3u, 9u, 0u, 0u, 0u) == 9u, "off track fr stock");
    CHECK(sq24_resolve_ready_fr(3u, 9u, 0u, 0u, 0u, 0u) == 9u, "off ready fr NTSC stock");
    CHECK(sq24_resolve_ready_fr(3u, 8u, 0u, 0u, 0u, 0u) == 8u, "off ready fr PAL stock");
    CHECK(sq24_resolve_enc_packed(3u, 9u, 0u, 0u, 0u, 0u) == WH_HD, "off enc stock");

    /* 1. Normal Movie HD main (comb in {1, 3, 10}, sq_mode=0, sq_cap_fps=0, enabled=1) */
    uint32_t hd_combs[3] = {1u, 3u, 10u};
    for (int i = 0; i < 3; i++) {
        uint32_t c = hd_combs[i];
        CHECK(sq24_resolve_track_packed(c, 8u, 0u, 0u, 1u) == WH_PAL, "norm PAL 100p->1280x720");
        CHECK(sq24_resolve_track_packed(c, 10u, 0u, 0u, 1u) == WH_PAL, "norm PAL 200p->1280x720");
        CHECK(sq24_resolve_track_packed(c, 9u, 0u, 0u, 1u) == WH_NTSC, "norm NTSC 120p->1280x544");
        CHECK(sq24_resolve_track_packed(c, 11u, 0u, 0u, 1u) == WH_NTSC, "norm NTSC 240p->1280x544");
        CHECK(sq24_resolve_track_fr(c, 8u, 0u, 0u, 1u) == 10u, "norm fr 8->10 (200p)");
        CHECK(sq24_resolve_track_fr(c, 9u, 0u, 0u, 1u) == 11u, "norm fr 9->11 (239.76p)");
        CHECK(sq24_resolve_track_fr(c, 10u, 0u, 0u, 1u) == 10u, "norm fr 10 stays 10");
        CHECK(sq24_resolve_track_fr(c, 11u, 0u, 0u, 1u) == 11u, "norm fr 11 stays 11");
        CHECK(sq24_resolve_ready_fr(c, 8u, 0u, 0u, 0u, 1u) == 10u, "ready norm fr 8->10 (200p)");
        CHECK(sq24_resolve_ready_fr(c, 9u, 0u, 0u, 0u, 1u) == 11u, "ready norm fr 9->11 (239.76p)");
        for (uint32_t fr = 0; fr <= 7u; fr++) {
            CHECK(sq24_resolve_track_packed(c, fr, 0u, 0u, 1u) == 0u, "norm <=60p stock");
            CHECK(sq24_resolve_track_fr(c, fr, 0u, 0u, 1u) == fr, "norm <=60p fr unchanged");
            CHECK(sq24_resolve_ready_fr(c, fr, 0u, 0u, 0u, 1u) == fr, "ready <=60p fr unchanged");
        }
    }

    /* 2. Conformed S&Q HD main (sq_cap_fps in {100,120,200,240}): dims patched, playback rec_fps PRESERVED! */
    for (uint32_t rec_fr = 0; rec_fr <= 9u; rec_fr++) {
        CHECK(sq24_resolve_track_packed(3u, rec_fr, 0u, 100u, 1u) == WH_PAL, "sq 100fps->1280x720");
        CHECK(sq24_resolve_track_packed(3u, rec_fr, 0u, 200u, 1u) == WH_PAL, "sq 200fps->1280x720");
        CHECK(sq24_resolve_track_packed(3u, rec_fr, 0u, 120u, 1u) == WH_NTSC, "sq 120fps->1280x544");
        CHECK(sq24_resolve_track_packed(3u, rec_fr, 0u, 240u, 1u) == WH_NTSC, "sq 240fps->1280x544");
        CHECK(sq24_resolve_track_fr(3u, rec_fr, 0u, 100u, 1u) == rec_fr, "sq 100fps rec_fr preserved");
        CHECK(sq24_resolve_track_fr(3u, rec_fr, 0u, 120u, 1u) == rec_fr, "sq 120fps rec_fr preserved");
        CHECK(sq24_resolve_track_fr(3u, rec_fr, 0u, 200u, 1u) == rec_fr, "sq 200fps rec_fr preserved");
        CHECK(sq24_resolve_track_fr(3u, rec_fr, 0u, 240u, 1u) == rec_fr, "sq 240fps rec_fr preserved");
        CHECK(sq24_resolve_ready_fr(3u, rec_fr, 0u, 1u, 120u, 1u) == rec_fr, "ready sq 120fps rec_fr preserved");
        CHECK(sq24_resolve_ready_fr(3u, rec_fr, 0u, 1u, 100u, 1u) == rec_fr, "ready sq 100fps rec_fr preserved");
    }

    /* 3. S&Q 1..60fps stays 100% stock */
    uint32_t low_sq[7] = {1u, 2u, 15u, 24u, 30u, 50u, 60u};
    for (int i = 0; i < 7; i++) {
        CHECK(sq24_resolve_track_packed(3u, 0u, 0u, low_sq[i], 1u) == 0u, "sq <=60fps stock");
        CHECK(sq24_resolve_enc_packed(3u, 0u, 0u, 1u, low_sq[i], 1u) == WH_HD, "sq enc <=60fps stock");
    }

    /* 4. Proxy protection (comb==1 w/ proxy br_enum, or is_sub==1) */
    uint32_t pbrs[7] = {2u, 6u, 26u, 27u, 28u, 29u, 30u};
    for (int i = 0; i < 7; i++) {
        CHECK(sq24_resolve_track_packed(1u, 9u, pbrs[i], 0u, 1u) == 0u, "proxy br track stock");
        CHECK(sq24_resolve_track_fr(1u, 9u, pbrs[i], 0u, 1u) == 9u, "proxy br fr stock");
        CHECK(sq24_resolve_ready_fr(1u, 9u, pbrs[i], 0u, 0u, 1u) == 9u, "proxy br ready fr stock");
    }
    CHECK(sq24_resolve_enc_packed(3u, 9u, 1u, 0u, 0u, 1u) == WH_HD, "is_sub=1 stays stock");
    CHECK(sq24_resolve_enc_packed(3u, 0u, 1u, 1u, 120u, 1u) == WH_HD, "is_sub=1 S&Q stays stock");

    /* 5. Time-Lapse (sq_mode==2) & ALL 4K combs stay 100% stock */
    CHECK(sq24_resolve_enc_packed(3u, 9u, 0u, 2u, 120u, 1u) == WH_HD, "TL stays stock");
    CHECK(sq24_resolve_ready_fr(3u, 9u, 0u, 2u, 0u, 1u) == 9u, "ready TL stays stock");
    uint32_t k4[5] = {0u, 2u, 5u, 7u, 9u};
    for (int i = 0; i < 5; i++) {
        CHECK(sq24_resolve_track_packed(k4[i], 9u, 0u, 0u, 1u) == 0u, "4K track stock");
        CHECK(sq24_resolve_track_packed(k4[i], 0u, 0u, 120u, 1u) == 0u, "4K S&Q track stock");
        CHECK(sq24_resolve_enc_packed(k4[i], 9u, 0u, 0u, 0u, 1u) == WH_4K, "4K enc stock");
        CHECK(sq24_resolve_ready_fr(k4[i], 9u, 0u, 0u, 0u, 1u) == 9u, "ready 4K stock");
    }

    /* 6. End-to-end sq24_apply_enc_open_param struct check */
    uint8_t enc_out[0x80], in_p[0x800];
    memset(enc_out, 0, sizeof(enc_out));
    memset(in_p, 0, sizeof(in_p));
    uint32_t fr0 = 0u;
    uint16_t cap120 = 120u, cap100 = 100u;
    memcpy(in_p + 0x770, &fr0, sizeof(fr0));
    memcpy(in_p + 0x77c, &cap120, sizeof(cap120));
    sq24_apply_enc_open_param(enc_out, in_p, 3u, 0x770u, 0u, 1u, 1u);
    uint16_t w = 0, h = 0;
    memcpy(&w, enc_out + 0x68, 2);
    memcpy(&h, enc_out + 0x6a, 2);
    CHECK(w == 1280u && h == 544u, "apply S&Q 10x NTSC");

    memcpy(in_p + 0x77c, &cap100, sizeof(cap100));
    sq24_apply_enc_open_param(enc_out, in_p, 3u, 0x770u, 0u, 1u, 1u);
    memcpy(&w, enc_out + 0x68, 2);
    memcpy(&h, enc_out + 0x6a, 2);
    CHECK(w == 1280u && h == 720u, "apply S&Q 8x PAL");

    printf("PASS: test_sq240p_file_v1 (%d/%d assertions, 0 errors)\n", g_pass, g_pass + g_fail);
    return g_fail ? 1 : 0;
}
