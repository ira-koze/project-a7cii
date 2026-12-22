#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "cinema_hud_pro.h"

struct getter_case {
    const char *name;
    uint32_t g_va;
    uint32_t exp_off;
    uint32_t n_words;
    uint32_t words[6];
};

static const struct getter_case CASES[] = {
    { "zoom_focal_length_current", 0x28805a8u, 0x7eaf728u, 5u, { 0x9002ae80u, 0x91136000u, 0x91417c00u, 0x91094000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "zoom_focal_length_current_35mm", 0x28805d0u, 0x7eaf748u, 5u, { 0x9002ae80u, 0x91136000u, 0x91417c00u, 0x9109c000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "aperture_fno", 0x286432cu, 0x7e69db8u, 5u, { 0x9002af60u, 0x91136000u, 0x91406400u, 0x91238000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "aperture_fno_min", 0x2864354u, 0x7e69dd0u, 5u, { 0x9002af60u, 0x91136000u, 0x91406400u, 0x9123e000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "aperture_fno_max", 0x286437cu, 0x7e69de8u, 5u, { 0x9002af60u, 0x91136000u, 0x91406400u, 0x91244000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "cine_iris_t_f", 0x2896338u, 0x7f03288u, 5u, { 0xd002adc0u, 0x91136000u, 0x9142c800u, 0x9136c000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "focus_distance_mm", 0x287a8b8u, 0x7e829d8u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x91140000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "focus_position_currnet", 0x287a890u, 0x7e829b8u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x91138000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "focus_position_max", 0x287a868u, 0x7e82998u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x91130000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "follow_focus_cur", 0x2899238u, 0x7f410b0u, 5u, { 0xf002ada0u, 0x91136000u, 0x9143c000u, 0x912f6000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "imager_temperature", 0x287ae30u, 0x7e82e90u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x9126e000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "board_temperature", 0x287ae58u, 0x7e82eb0u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x91276000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_temperature_state_box", 0x286cf78u, 0x7e73728u, 5u, { 0x9002af20u, 0x91136000u, 0x91408c00u, 0x91094000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_temperature_state_battery", 0x286cfa0u, 0x7e73750u, 5u, { 0x9002af20u, 0x91136000u, 0x91408c00u, 0x9109e000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "temp_warn_main_board", 0x285fb58u, 0x7e5df90u, 5u, { 0xb002af80u, 0xd29b5701u, 0x91136000u, 0x8b010000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "heat_countdown_sec", 0x285fb80u, 0x7e5dfb8u, 5u, { 0xb002af80u, 0xd29b5c01u, 0x91136000u, 0x8b010000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "battery_remain", 0x28783e0u, 0x7e80a50u, 5u, { 0x9002aec0u, 0x91136000u, 0x9140c000u, 0x9115e000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "battery_voltage", 0x2864ee4u, 0x7e6b790u, 5u, { 0x9002af60u, 0x91136000u, 0x91406c00u, 0x910ae000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "dcin_voltage", 0x2864e1cu, 0x7e6b6e8u, 5u, { 0x9002af60u, 0x91136000u, 0x91406c00u, 0x91084000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "angle_of_camera_body_roll", 0x287a570u, 0x7e82720u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x91092000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "angle_of_camera_body_pitch", 0x287a598u, 0x7e82758u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x910a0000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "angle_of_camera_body_pitch_y", 0x287a5c0u, 0x7e82778u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x910a8000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "angle_of_camera_body_pitch_z", 0x287a5e8u, 0x7e82798u, 5u, { 0xd002aea0u, 0x91136000u, 0x9140c800u, 0x910b0000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_disp_mode_still_shoot_mon", 0x286f8b4u, 0x7e76d70u, 5u, { 0xb002af00u, 0x91136000u, 0x91409800u, 0x91226000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_disp_mode_movie_shoot_mon", 0x286f9ccu, 0x7e76e50u, 5u, { 0xb002af00u, 0x91136000u, 0x91409800u, 0x9125e000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_disp_mode_still_shoot_evf", 0x2875cf8u, 0x7e7c508u, 5u, { 0xf002aec0u, 0x91136000u, 0x9140b000u, 0x9100c000u, 0xd65f03c0u, 0xd65f03c0u } },
    { "PRM_disp_mode_movie_shoot_evf", 0x2875d20u, 0x7e7c528u, 5u, { 0xf002aec0u, 0x91136000u, 0x9140b000u, 0x91014000u, 0xd65f03c0u, 0xd65f03c0u } },
};

typedef void *(*getter_fn)(void);

int main(void) {
    /* Reserve 132 MB contiguous virtual window so exact appFw relative offsets match Ver. 2.01! */
    const size_t ARENA = 0x08000000u; /* 128 MB covers 0x0000000..0x7ffffff */
    uint8_t *base = (uint8_t *)mmap(NULL, ARENA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap reserve"); return 2; }

    /* Commit RWX getter text range (0x2850000..0x28a0000) & RW model_data (0x7e50000..0x7f50000) */
    if (mprotect(base + 0x2850000u, 0x00050000u, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        perror("mprotect text"); return 3;
    }
    if (mprotect(base + 0x7e50000u, 0x00100000u, PROT_READ | PROT_WRITE) != 0) {
        perror("mprotect data"); return 4;
    }

    int pass = 0, fail = 0;
    size_t n = sizeof(CASES) / sizeof(CASES[0]);
    for (size_t i = 0; i < n; i++) {
        uint32_t *dst = (uint32_t *)(base + CASES[i].g_va);
        for (uint32_t k = 0; k < CASES[i].n_words; k++) dst[k] = CASES[i].words[k];
        __builtin___clear_cache((char *)dst, (char *)(dst + CASES[i].n_words));

        getter_fn fn = (getter_fn)(base + CASES[i].g_va);
        uint8_t *ret = (uint8_t *)fn();
        uint64_t got_off = (uint64_t)(ret - base);
        if (got_off == CASES[i].exp_off) {
            pass++;
        } else {
            fail++;
            fprintf(stderr, "FAIL %s: got 0x%llx != 0x%x\n",
                    CASES[i].name, (unsigned long long)got_off, CASES[i].exp_off);
        }
    }

    /* Populate live telemetry through the returned getter pointers and verify chp_sample_from_appfw! */
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_FOCAL_MM))()      = 35u;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_FOCAL_35MM))()    = 35u;
    *(uint16_t *)((getter_fn)(base + CHP_GETTER_APERTURE_FNO))()  = 14u;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_FOCUS_DIST_MM))() = 2500;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_IMAGER_TEMP_C))() = 44;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_BOARD_TEMP_C))()  = 51;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_BATT_REMAIN))()   = 77;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_BATT_VOLT_MV))()  = 7740u;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_LEVEL_ROLL))()    = -2;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_LEVEL_PITCH))()   = 1;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_DISP_MOVIE_MON))()= CHP_DISP_ALL_INFO;
    *(uint32_t *)(base + CHP_OFF_SYSMODE)                         = 3u;
    *(uint32_t *)(base + CHP_OFF_DISPLAY_OUT)                     = 1u;
    *(uint32_t *)(base + CHP_OFF_APSC_MODE)                       = 0u;

    struct chp_telemetry t;
    chp_sample_from_appfw(base, 3u, &t);
    if (t.focal_mm == 35u && t.aperture_x10 == 14u && t.focus_dist_mm == 2500u &&
        t.imager_temp_c == 44 && t.board_temp_c == 51 && t.batt_pct == 77 &&
        t.batt_mv == 7740u && t.roll_deg == -2 && t.pitch_deg == 1 &&
        t.disp_mode == CHP_DISP_ALL_INFO && chp_should_render(&t) == 1) {
        pass++;
    } else {
        fail++;
        fprintf(stderr, "FAIL chp_sample_from_appfw mismatch!\n");
    }

    /* Verify DISP = No Disp. Info suppression end-to-end through getter pointer! */
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_DISP_MOVIE_MON))() = CHP_DISP_NO_INFO;
    chp_sample_from_appfw(base, 3u, &t);
    if (t.disp_mode == CHP_DISP_NO_INFO && chp_should_render(&t) == 0) {
        pass++;
    } else {
        fail++;
        fprintf(stderr, "FAIL DISP=NO_INFO end-to-end suppression!\n");
    }

    printf("appFw Ver. 2.01 QEMU AArch64 getter execution: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
