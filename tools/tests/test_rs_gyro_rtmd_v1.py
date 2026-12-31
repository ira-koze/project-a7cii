#!/usr/bin/env python3
"""Host & Binary Verification Suite for Wave 46/49 `rs_gyro_rtmd_cp_c2_v1` (ILCE-7CM2 Ver. 2.01).

Verifies:
  1. Pure-C host execution of `tools/src/rs_gyro_rtmd_drv.c` (`-DRS_GYRO_HOST_TEST -O2 -Wall -Wextra -Werror`):
     - Always-ON Open Gate RTMD vertical geometry fix (27/32->1/1, 27/16->2/1, stock ratios bit-exact)
     - Active EIS Q16 crop ratio override ('RSG0' stock, 'RSG1'/'RSG2' minimal crop 1.04x/1.06x,
       'RSG3'/'RSG4' Horizon Lock safe crop 1.32x/1.46x, non-Active 0/65535 untouched)
     - Active EIS Q12 zoom override (non-Active Off/Standard untouched, Active RSG1/2 down-clamp,
       Active RSG3/4 up-lift when > 0x1000, combined with Clear Image Zoom)
     - SetStblzMargin cap floor (OFF stock, RSG1/2 >= 0x0100, RSG3/4 >= 0x0300)
     - Minimax-centered strip-0 anchor ('RSG1'..'RSG4', INT32 boundary saturation)
     - Wave 49 Hardware Horizon Lock:
       * 1 kHz 6-axis IMU gravity atan2(-ay, -az) accuracy (< 0.05 deg on [-20..+20 deg]), CW/CCW sign,
         vertical-pitch linear fade (41.7..66.3 deg), inverted/uninit guard
       * 6-axis Q8 IIR complementary fusion + Sony HPF gyro + sanity bound
       * C1 soft-knee saturation clamp (exact 1:1 <= knee, strictly < max_cdeg for all +/-180 deg)
       * Q13 (1-cos, +-sin) accuracy (<= 2 LSB) & exact Sony 0x00a9f80c sign convention
       * Zero-black-corner 9x9 mesh & corner-coordinate geometry proof on 16:9 (3840x2160) & 3:2 OG (7008x4672)
  2. Real compiled ARMv7 Thumb-2 machine-code execution of ALL 6 trampolines (`0x00606f00..0x006071bc`)
     INCLUDING end-to-end execution of `tramp_horizon_roll_warp` tail-branching straight into Sony's
     real Ver. 2.01 `0x00a9f92a..0x00a9f98a` 9x9 mesh loop in `cpapp-b.bin`, verifying bit-exact
     121+121 `int16_t` mesh outputs, exact SP & callee-saved register restoration, safe ordering, and
     stock-byte truth!
  3. L16/L17 ELF64/DT_SONAME/dynsym/LSE/size audit, 0 peer CP collisions, dual-kit SHA-256 parity,
     and PYC_COUNT == 0.
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

import capstone

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
BUILDERS_DIR = TOOLS_DIR / "builders"
if str(BUILDERS_DIR) not in sys.path:
    sys.path.insert(0, str(BUILDERS_DIR))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

DESIGN = "rs_gyro_rtmd_cp_c2_v1"
CP_BASE = 0x00108000
RS_GYRO_CTRL_REG = 0x00115980
RS_HLOCK_FILT_REG = 0x00115984
RS_IMU_ACCEL_ADDR = 0x0171B900
RS_GYRO_OFF = 0x52534730
RS_GYRO_104 = 0x52534731
RS_GYRO_106 = 0x52534732
RS_GYRO_HL10 = 0x52534733
RS_GYRO_HL15 = 0x52534734
SSDBG_ENTRY_VA = 0x00606EDC
DRV_RX_BASE = 0x00606F00
DRV_RX_LIMIT = 0x006071C0

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
ALLOWED_L16_UNDEF = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}

HOST_HARNESS_C = r"""
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>

#define RS_GYRO_HOST_TEST 1
#include "rs_gyro_rtmd_drv.c"

static int checks = 0;
#define CHECK(cond, msg) do { \
    checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        return 1; \
    } \
} while (0)

static void build_grid(int32_t W, int32_t H, int qx, int qy, int32_t gx[9], int32_t gy[9])
{
    int32_t sx = (W << qx) / 8;
    int32_t sy = (H << qy) / 8;
    for (int i = 0; i < 9; i++) {
        gx[i] = (i - 4) * sx;
        gy[i] = (i - 4) * sy;
    }
}

int main(void)
{
    /* 1. Always-ON Open Gate RTMD Vertical Geometry Fix */
    CHECK(rs_host_rtmd_og_fix(4672u, 27u, 32u) == 4672u, "Full-Res 3:2 OG 27/32 -> 1/1 (4672)");
    CHECK(rs_host_rtmd_og_fix(2328u, 27u, 16u) == 4656u, "Gate 2G 60p 3:2 OG 27/16 -> 2/1 (4656)");
    CHECK(rs_host_rtmd_og_fix(3942u,  1u,  1u) == 3942u, "Stock 16:9 4K 24p/30p 1/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(2628u,  1u,  1u) == 2628u, "Stock APS-C 4K 60p 1/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(1972u,  2u,  1u) == 3944u, "Gate 2G / Low-RS 4K 2/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(1314u,  3u,  1u) == 3942u, "Low-RS HD 3/1 passthrough");
    CHECK(rs_host_rtmd_og_fix(4672u, 27u, 64u) == (4672u * 27u) / 64u, "Non-OG 27/64 stock formula");
    CHECK(rs_host_rtmd_og_fix(2328u, 27u,  8u) == (2328u * 27u) /  8u, "Non-OG 27/8 stock formula");

    /* 2. Active EIS Q16 Reciprocal Crop Ratio Override (RSG0..RSG4) */
    uint32_t off_regs[] = { 0u, RS_GYRO_OFF, 0x52534735u, 0x46460001u, 0x4C525331u, 0xFFFFFFFFu };
    for (size_t i = 0; i < sizeof(off_regs) / sizeof(off_regs[0]); i++) {
        uint32_t r = off_regs[i];
        CHECK(rs_host_eis_crop_ratio(59578u, r) == 59578u, "OFF/garbage reg preserves 1.10x crop");
        CHECK(rs_host_eis_crop_ratio(50412u, r) == 50412u, "OFF/garbage reg preserves 1.30x crop");
        CHECK(rs_host_eis_crop_ratio(65535u, r) == 65535u, "OFF/garbage reg preserves 1.00x");
        CHECK(rs_host_eis_crop_ratio(0u,     r) == 0u,     "OFF/garbage reg preserves 0");
    }
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.10x -> 1.04x");
    CHECK(rs_host_eis_crop_ratio(57996u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.13x -> 1.04x");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_104) == 63015u, "RSG1 lifts 1.30x -> 1.04x");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_104) == 65535u, "RSG1 never crops 1.00x");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_104) == 0u,     "RSG1 never alters 0");
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_106) == 61826u, "RSG2 lifts 1.10x -> 1.06x");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_106) == 61826u, "RSG2 lifts 1.30x -> 1.06x");
    CHECK(rs_host_eis_crop_ratio(63015u, RS_GYRO_106) == 63015u, "RSG2 never worsens 1.04x");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_106) == 65535u, "RSG2 never crops 1.00x");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_106) == 0u,     "RSG2 never alters 0");
    /* Horizon Lock 'RSG3' (1.32x=49648) & 'RSG4' (1.46x=44888) clamp DOWN for Active, preserve non-Active */
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_HL10) == 49648u, "RSG3 clamps 1.10x -> 1.32x (49648)");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_HL10) == 49648u, "RSG3 clamps 1.30x -> 1.32x (49648)");
    CHECK(rs_host_eis_crop_ratio(48000u, RS_GYRO_HL10) == 48000u, "RSG3 preserves tighter DynActive");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_HL10) == 65535u, "RSG3 never crops SS Off/Std 1.00x (65535)");
    CHECK(rs_host_eis_crop_ratio(65536u, RS_GYRO_HL10) == 65536u, "RSG3 never crops SS Off/Std 1.00x (65536)");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_HL10) == 0u,     "RSG3 never alters 0");
    CHECK(rs_host_eis_crop_ratio(59578u, RS_GYRO_HL15) == 44888u, "RSG4 clamps 1.10x -> 1.46x (44888)");
    CHECK(rs_host_eis_crop_ratio(50412u, RS_GYRO_HL15) == 44888u, "RSG4 clamps 1.30x -> 1.46x (44888)");
    CHECK(rs_host_eis_crop_ratio(42000u, RS_GYRO_HL15) == 42000u, "RSG4 preserves tighter crop");
    CHECK(rs_host_eis_crop_ratio(65535u, RS_GYRO_HL15) == 65535u, "RSG4 never crops SS Off/Std 1.00x");
    CHECK(rs_host_eis_crop_ratio(0u,     RS_GYRO_HL15) == 0u,     "RSG4 never alters 0");

    /* 3. Active EIS Q12 Zoom Override */
    for (uint32_t m = 0u; m <= 5u; m++) {
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_OFF) == 0x1199u, "OFF reg preserves Q12 zoom");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, 0u)          == 0x1199u, "0 reg preserves Q12 zoom");
    }
    for (uint32_t r = RS_GYRO_104; r <= RS_GYRO_HL15; r++) {
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, 0u, r) == 0x1000u, "SS Off stays 1.000x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, 1u, r) == 0x1000u, "SS Standard stays 1.000x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 0u, r) == 0x1199u, "SS Off ignores RSG");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 1u, r) == 0x1199u, "SS Standard ignores RSG");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, 5u, r) == 0x1199u, "Invalid SS ignores RSG");
    }
    for (uint32_t m = 2u; m <= 4u; m++) {
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_104)  == 0x10A4u, "Active RSG1 clamps 1.10x -> 1.04x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_106)  == 0x10F6u, "Active RSG2 clamps 1.10x -> 1.06x");
        CHECK(rs_host_eis_zoom_q12(0x2000u, 0x1199u, m, RS_GYRO_104)  == 0x2148u, "Active RSG1 + 2.0x CIZ");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, m, RS_GYRO_104)  == 0x1000u, "Active RSG1 never increases 1.00x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x10A4u, m, RS_GYRO_106)  == 0x10A4u, "Active RSG2 never increases 1.04x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_HL10) == 0x151Fu, "Active RSG3 lifts 1.10x -> 1.32x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x14CCu, m, RS_GYRO_HL10) == 0x151Fu, "Active RSG3 lifts 1.30x -> 1.32x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1600u, m, RS_GYRO_HL10) == 0x1600u, "Active RSG3 preserves > 1.32x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, m, RS_GYRO_HL10) == 0x1000u, "Active RSG3 skips 1.00x bypass");
        CHECK(rs_host_eis_zoom_q12(0x2000u, 0x1199u, m, RS_GYRO_HL10) == 0x2A3Eu, "Active RSG3 + 2.0x CIZ");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1199u, m, RS_GYRO_HL15) == 0x175Cu, "Active RSG4 lifts 1.10x -> 1.46x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1600u, m, RS_GYRO_HL15) == 0x175Cu, "Active RSG4 lifts 1.375x -> 1.46x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1800u, m, RS_GYRO_HL15) == 0x1800u, "Active RSG4 preserves > 1.46x");
        CHECK(rs_host_eis_zoom_q12(0x1000u, 0x1000u, m, RS_GYRO_HL15) == 0x1000u, "Active RSG4 skips 1.00x bypass");
        CHECK(rs_host_eis_zoom_q12(0x2000u, 0x1199u, m, RS_GYRO_HL15) == 0x2EB8u, "Active RSG4 + 2.0x CIZ");
    }

    /* 4. SetStblzMargin Cap Floor */
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_OFF)  == 0x0040u, "Margin floor stock in OFF");
    CHECK(rs_host_margin_floor(0x0040u, 0u)           == 0x0040u, "Margin floor stock in 0");
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_104)  == 0x0100u, "Margin floor lifts 0x40 -> 0x100 in RSG1");
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_106)  == 0x0100u, "Margin floor lifts 0x40 -> 0x100 in RSG2");
    CHECK(rs_host_margin_floor(0x0180u, RS_GYRO_104)  == 0x0180u, "Margin floor preserves >= 0x100 in RSG1");
    CHECK(rs_host_margin_floor(0x0040u, RS_GYRO_HL10) == 0x0300u, "Margin floor lifts 0x40 -> 0x300 in RSG3");
    CHECK(rs_host_margin_floor(0x0200u, RS_GYRO_HL15) == 0x0300u, "Margin floor lifts 0x200 -> 0x300 in RSG4");
    CHECK(rs_host_margin_floor(0x0380u, RS_GYRO_HL15) == 0x0380u, "Margin floor preserves >= 0x300 in RSG4");

    /* 5. Minimax-Centered Strip-0 Frame Shift ('RSG1'..'RSG4') */
    int32_t out_p = 0, out_y = 0;
    const int32_t lin_p[9] = { 1000, 1010, 1020, 1030, 1040, 1050, 1060, 1070, 1080 };
    const int32_t rev_y[9] = { -500, -520, -540, -560, -580, -600, -620, -640, -660 };
    for (size_t i = 0; i < sizeof(off_regs) / sizeof(off_regs[0]); i++) {
        rs_host_centered_strip0(off_regs[i], lin_p, rev_y, &out_p, &out_y);
        CHECK(out_p == 1000 && out_y == -500, "OFF/garbage reg returns raw strip 0");
    }
    for (uint32_t m = RS_GYRO_104; m <= RS_GYRO_HL15; m++) {
        rs_host_centered_strip0(m, lin_p, rev_y, &out_p, &out_y);
        CHECK(out_p == -40 && out_y == 80, "RSG1..RSG4 minimax centers linear/reverse pan");
    }
    const int32_t sin_p[9] = { 500, 520, 535, 540, 535, 520, 500, 480, 470 };
    const int32_t const_y[9] = { 50000, 50000, 50000, 50000, 50000, 50000, 50000, 50000, 50000 };
    rs_host_centered_strip0(RS_GYRO_HL10, sin_p, const_y, &out_p, &out_y);
    CHECK(out_p == -5 && out_y == 0, "Horizon Lock cancels translation wander & halves tremor");
    const int32_t ext_hi[9] = { INT32_MAX, 0, 0, 0, 0, 0, 0, 0, INT32_MIN };
    const int32_t ext_lo[9] = { INT32_MIN, 0, 0, 0, 0, 0, 0, 0, INT32_MAX };
    rs_host_centered_strip0(RS_GYRO_104, ext_hi, ext_lo, &out_p, &out_y);
    CHECK(out_p == INT32_MAX && out_y == (INT32_MIN + 1), "INT32 saturation overflow-free");

    /* 6. Wave 49 Hardware Horizon Lock: Gravity atan2(-ay, -az) Accuracy, Sign & Pitch Fade */
    for (int deg = -20; deg <= 20; deg++) {
        double rad = (double)deg * 3.14159265358979323846 / 180.0;
        /* CW tilt +deg -> ay = -g*sin(deg), az = -g*cos(deg) */
        int32_t ay = (int32_t)llround(-8192.0 * sin(rad));
        int32_t az = (int32_t)llround(-8192.0 * cos(rad));
        int32_t got = rs_imu_grav_roll_cdeg(0, ay, az);
        int32_t err = abs(got - deg * 100);
        CHECK(err <= 5, "IMU gravity atan2 error <= 0.05 deg across [-20..+20 deg]");
        if (deg > 0) CHECK(got > 0, "CW tilt produces positive roll_cdeg");
        if (deg < 0) CHECK(got < 0, "CCW tilt produces negative roll_cdeg");
    }
    CHECK(rs_imu_grav_roll_cdeg(0, 0, 0) == 0, "Uninit IMU (0,0,0) -> 0");
    CHECK(rs_imu_grav_roll_cdeg(0, -4000, 8192) == 0, "Inverted camera (az=+8192) -> 0");
    CHECK(rs_imu_grav_roll_cdeg(0, -4000, -2048) == 0, "Near-90d portrait (az=-2048) -> 0");
    {
        /* Pitch fade test: roll = +10 deg; at |ax|=5452 full, at 6476 exact 50%, at 7500 exact 0 */
        int32_t ay = -1423, az = -8067; /* +10.0 deg */
        int32_t g0 = rs_imu_grav_roll_cdeg(0, ay, az);
        int32_t g_edge = rs_imu_grav_roll_cdeg(5452, ay, az);
        int32_t g_mid = rs_imu_grav_roll_cdeg(6476, ay, az);
        int32_t g_mid_neg = rs_imu_grav_roll_cdeg(-6476, ay, az);
        int32_t g_top = rs_imu_grav_roll_cdeg(7500, ay, az);
        CHECK(g0 == g_edge && abs(g0 - 1000) <= 5, "Full roll below 41.7 deg pitch");
        CHECK(abs(g_mid - g0 / 2) <= 2 && g_mid == g_mid_neg, "Linear 50% pitch fade symmetric +-ax");
        CHECK(g_top == 0 && rs_imu_grav_roll_cdeg(-8192, ay, az) == 0, "Zero roll at >=66.3 deg pitch");
    }

    /* 7. C1 Soft-Knee Clamp & Q13 (c1, sb) Accuracy */
    int32_t max_list[] = { RS_HL_MAX_169_10, RS_HL_MAX_32_10, RS_HL_MAX_169_15, RS_HL_MAX_32_15 };
    for (size_t i = 0; i < 4; i++) {
        int32_t mx = max_list[i];
        int32_t knee = mx - RS_HL_KNEE_HEAD;
        int32_t prev = 0;
        for (int32_t r = 0; r <= 18000; r += 25) {
            int32_t c = rs_hlock_soft_clamp(r, mx);
            int32_t cn = rs_hlock_soft_clamp(-r, mx);
            CHECK(cn == -c, "Soft-knee clamp strictly odd");
            if (r <= knee) CHECK(c == r, "Exact 1:1 lock below knee");
            CHECK(c >= prev && c < mx, "Soft-knee monotonic and strictly < max_cdeg");
            prev = c;
        }
    }
    for (int32_t cdeg = -1850; cdeg <= 1850; cdeg += 25) {
        int32_t c1 = 0, sb = 0;
        rs_q13_c1_sb(cdeg, &c1, &sb);
        double rad = (double)cdeg * 3.14159265358979323846 / 18000.0;
        int32_t exp_c1 = (int32_t)llround((1.0 - cos(fabs(rad))) * 8192.0);
        int32_t exp_sb = (int32_t)llround(-sin(rad) * 8192.0);
        CHECK(abs(c1 - exp_c1) <= 2, "Q13 c1=(1-cos)*8192 error <= 2 LSB across [-18.5..+18.5 deg]");
        CHECK(abs(sb - exp_sb) <= 2, "Q13 sb=-sin*8192 error <= 2 LSB & exact Sony sign");
    }

    /* 8. Full Zero-Black-Corner 9x9 Mesh & Corner Geometry Proof (16:9 3840x2160 & 3:2 OG 7008x4672) */
    struct { uint16_t w, h; int qx, qy; uint32_t mode_reg; double z_crop; int32_t exp_knee; } cases[] = {
        { 3840u, 2160u, 2, 2, RS_GYRO_HL10, 1.32,  900 },
        { 7008u, 4672u, 1, 1, RS_GYRO_HL10, 1.32, 1100 },
        { 3840u, 2160u, 2, 2, RS_GYRO_HL15, 1.46, 1400 },
        { 7008u, 4672u, 1, 1, RS_GYRO_HL15, 1.46, 1700 },
    };
    for (size_t ci = 0; ci < 4; ci++) {
        uint8_t ctx[0x48];
        memset(ctx, 0, sizeof(ctx));
        ctx[4] = 1u; /* Active EIS enable_roll_warp = 1 */
        *(uint16_t *)(ctx + 0x24) = cases[ci].w;
        *(uint16_t *)(ctx + 0x26) = cases[ci].h;
        int32_t gx[9], gy[9];
        build_grid(cases[ci].w, cases[ci].h, cases[ci].qx, cases[ci].qy, gx, gy);
        double half_w = (double)gx[8];
        double half_h = (double)gy[8];

        /* Verify stock passthrough in RSG0/RSG1/RSG2 + ctx[4]==0 no-op */
        int16_t mx[121], my[121];
        memset(mx, 0, sizeof(mx));
        memset(my, 0, sizeof(my));
        int32_t f_noop = 0;
        CHECK(rs_host_horizon_roll_warp(RS_GYRO_OFF, ctx, gx, gy, mx, my, 0, -2000, -7900, &f_noop) == 0, "RSG0 stock passthrough");
        CHECK(rs_host_horizon_roll_warp(RS_GYRO_104, ctx, gx, gy, mx, my, 0, -2000, -7900, &f_noop) == 0, "RSG1 stock passthrough");
        CHECK(rs_host_horizon_roll_warp(RS_GYRO_106, ctx, gx, gy, mx, my, 0, -2000, -7900, &f_noop) == 0, "RSG2 stock passthrough");
        CHECK(f_noop == 0 && mx[12] == 0 && my[12] == 0, "Passthrough leaves mesh & filter untouched");
        ctx[4] = 0u;
        CHECK(rs_host_horizon_roll_warp(cases[ci].mode_reg, ctx, gx, gy, mx, my, 0, -2000, -7900, &f_noop) == 1, "ctx[4]==0 handled");
        CHECK(f_noop == 0 && mx[12] == 0 && my[12] == 0, "ctx[4]==0 (SS Off/Std) applies 0 roll");
        ctx[4] = 1u;

        /* Sweep extreme tilt angles -45..+45 deg and verify 0 BLACK CORNERS! */
        for (int deg = -45; deg <= 45; deg += 3) {
            double rad = (double)deg * 3.14159265358979323846 / 180.0;
            int32_t ay = (int32_t)llround(-8192.0 * sin(rad));
            int32_t az = (int32_t)llround(-8192.0 * cos(rad));
            int32_t filt = 0x70000000; /* stray value -> must auto-reset on frame 0! */
            for (int f = 0; f < 90; f++) {
                memset(mx, 0, sizeof(mx));
                memset(my, 0, sizeof(my));
                CHECK(rs_host_horizon_roll_warp(cases[ci].mode_reg, ctx, gx, gy, mx, my, 0, ay, az, &filt) == 1, "HL active");
            }
            /* Check all 4 rotated corners (r in {0,8}, c in {0,8}) stay strictly inside Z*half_w, Z*half_h! */
            int rc[2] = { 0, 8 };
            for (int ri = 0; ri < 2; ri++) {
                for (int ci2 = 0; ci2 < 2; ci2++) {
                    int r = rc[ri], c = rc[ci2];
                    int idx = 12 + r * 11 + c;
                    double xin = (double)gx[c] - (double)mx[idx];
                    double yin = (double)gy[r] - (double)my[idx];
                    CHECK(fabs(xin) <= cases[ci].z_crop * half_w * 0.995, "Corner X strictly inside crop (0 black border)");
                    CHECK(fabs(yin) <= cases[ci].z_crop * half_h * 0.995, "Corner Y strictly inside crop (0 black border)");
                }
            }
            /* For in-range angles (<= knee), verify right-mid point (r=4, c=8) rotates to exact -deg! */
            if (abs(deg) > 0 && abs(deg) * 100 <= cases[ci].exp_knee) {
                int idx_rm = 12 + 4 * 11 + 8;
                double xin = (double)gx[8] - (double)mx[idx_rm];
                double yin = (double)gy[4] - (double)my[idx_rm];
                double meas_deg = atan2(-yin, xin) * 180.0 / 3.14159265358979323846;
                CHECK(fabs(meas_deg - (double)deg) < 0.25, "Leveled horizon angle matches IMU roll within 0.25 deg");
            }
        }
    }

    printf("HOST_C_OK checks=%d\n", checks);
    return 0;
}
"""


def test_1_host_c_driver() -> None:
    work = _paths.work_dir("test_rs_gyro_rtmd_v1")
    src = work / "_tmp_host_test.c"
    exe = _paths.host_exe(work / "_tmp_host_test")
    src.write_text(HOST_HARNESS_C, encoding="utf-8", newline="\n")
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    try:
        r = subprocess.run(
            [str(_paths.PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             f"-I{_paths.SRC_DIR}", str(src), "-lm", "-o", str(exe)],
            capture_output=True, text=True, env=env,
        )
        assert r.returncode == 0, f"Host C compile failed:\n{r.stdout}\n{r.stderr}"
        run_r = subprocess.run([str(exe)], capture_output=True, text=True, env=env)
        assert run_r.returncode == 0, f"Host C test failed:\n{run_r.stdout}\n{run_r.stderr}"
        assert "HOST_C_OK" in run_r.stdout, f"Unexpected host output: {run_r.stdout}"
        print(f"  [TEST 1] Pure-C Host Driver & Zero-Black-Corner Geometry Suite: PASS ({run_r.stdout.strip()})")
    finally:
        src.unlink(missing_ok=True)
        exe.unlink(missing_ok=True)


def parse_expected_words(hdr_path: Path) -> tuple[list[tuple[int, bytes, bytes]], list[tuple[int, bytes]]]:
    txt = hdr_path.read_text(encoding="utf-8")
    wm = re.search(r"static\s+const\s+struct\s+ram_word\s+ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    assert wm, f"ram_words not found in {hdr_path}"
    words = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}", wm.group(1)):
        va = int(m.group(1), 16)
        ob = bytes(int(x.strip(), 0) for x in m.group(2).split(","))
        nb = bytes(int(x.strip(), 0) for x in m.group(3).split(","))
        words.append((va, ob, nb))
    gm = re.search(r"static\s+const\s+struct\s+ram_guard\s+ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    assert gm, f"ram_guards not found in {hdr_path}"
    guards = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*\}", gm.group(1)):
        ga, gl = int(m.group(1), 16), int(m.group(2), 0)
        gb = bytes(int(x.strip(), 0) for x in m.group(3).split(","))[:gl]
        guards.append((ga, gb))
    return words, guards


class Thumb2Sim:
    """Exact ARMv7-R Thumb-2 interpreter over Capstone instructions.
    Executes BOTH our compiled RX cave (0x00606f00..0x006071bc) AND Sony's real
    Ver. 2.01 9x9 mesh loop (0x00a9f92a..0x00a9f98a) straight from cpapp-b.bin!"""

    REG_MAP = {
        "r0": 0, "r1": 1, "r2": 2, "r3": 3, "r4": 4, "r5": 5, "r6": 6, "r7": 7,
        "r8": 8, "r9": 9, "sb": 9, "r10": 10, "sl": 10, "r11": 11, "fp": 11,
        "r12": 12, "ip": 12, "sp": 13, "lr": 14, "pc": 15,
    }
    CONDS = ("eq", "ne", "cs", "hs", "cc", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le")

    def __init__(self, code_ranges: list[tuple[int, bytes]]) -> None:
        md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
        self.insns: dict[int, capstone.CsInsn] = {}
        for base, blob in code_ranges:
            for ins in md.disasm(blob, base):
                self.insns[ins.address] = ins
        self.mem: dict[int, int] = {}
        self.r = [0] * 16
        self.N = self.Z = self.C = self.V = False
        self.it_q: list[str] = []

    def w8(self, a: int, v: int) -> None:
        self.mem[a & 0xFFFFFFFF] = v & 0xFF

    def r8(self, a: int) -> int:
        return self.mem.get(a & 0xFFFFFFFF, 0)

    def w16(self, a: int, v: int) -> None:
        self.w8(a, v & 0xFF)
        self.w8(a + 1, (v >> 8) & 0xFF)

    def r16(self, a: int) -> int:
        return self.r8(a) | (self.r8(a + 1) << 8)

    def w32(self, a: int, v: int) -> None:
        for k in range(4):
            self.w8(a + k, (v >> (8 * k)) & 0xFF)

    def r32(self, a: int) -> int:
        return sum(self.r8(a + k) << (8 * k) for k in range(4))

    @staticmethod
    def s32(v: int) -> int:
        v &= 0xFFFFFFFF
        return v - 0x100000000 if (v & 0x80000000) else v

    @staticmethod
    def s16(v: int) -> int:
        v &= 0xFFFF
        return v - 0x10000 if (v & 0x8000) else v

    def cond_ok(self, c: str) -> bool:
        if c == "eq": return self.Z
        if c == "ne": return not self.Z
        if c in ("cs", "hs"): return self.C
        if c in ("cc", "lo"): return not self.C
        if c == "mi": return self.N
        if c == "pl": return not self.N
        if c == "vs": return self.V
        if c == "vc": return not self.V
        if c == "hi": return self.C and not self.Z
        if c == "ls": return (not self.C) or self.Z
        if c == "ge": return self.N == self.V
        if c == "lt": return self.N != self.V
        if c == "gt": return (not self.Z) and (self.N == self.V)
        if c == "le": return self.Z or (self.N != self.V)
        raise AssertionError(f"Unknown cond {c}")

    def inv_cond(self, c: str) -> str:
        pairs = {
            "eq": "ne", "ne": "eq", "hs": "lo", "lo": "hs", "cs": "cc", "cc": "cs",
            "mi": "pl", "pl": "mi", "vs": "vc", "vc": "vs", "hi": "ls", "ls": "hi",
            "ge": "lt", "lt": "ge", "gt": "le", "le": "gt",
        }
        return pairs[c]

    def set_nz(self, v: int) -> None:
        v &= 0xFFFFFFFF
        self.N = bool(v & 0x80000000)
        self.Z = v == 0

    def set_sub_flags(self, a: int, b: int) -> int:
        a &= 0xFFFFFFFF
        b &= 0xFFFFFFFF
        res = (a - b) & 0xFFFFFFFF
        self.set_nz(res)
        self.C = a >= b
        sa, sb, sr = self.s32(a), self.s32(b), self.s32(res)
        self.V = ((sa >= 0) != (sb >= 0)) and ((sa >= 0) != (sr >= 0))
        return res

    def set_add_flags(self, a: int, b: int) -> int:
        a &= 0xFFFFFFFF
        b &= 0xFFFFFFFF
        tot = a + b
        res = tot & 0xFFFFFFFF
        self.set_nz(res)
        self.C = tot > 0xFFFFFFFF
        sa, sb, sr = self.s32(a), self.s32(b), self.s32(res)
        self.V = ((sa >= 0) == (sb >= 0)) and ((sa >= 0) != (sr >= 0))
        return res

    def parse_reg(self, s: str) -> int:
        return self.REG_MAP[s.strip()]

    def parse_val(self, s: str) -> int:
        s = s.strip()
        if s.startswith("#"):
            return int(s[1:], 0) & 0xFFFFFFFF
        return self.r[self.parse_reg(s)]

    def parse_shifted(self, ops: list[str], idx: int) -> int:
        val = self.parse_val(ops[idx])
        if idx + 1 < len(ops):
            sh = ops[idx + 1].strip()
            parts = sh.split()
            kind, amt = parts[0], int(parts[1][1:], 0)
            if kind == "lsl":
                return (val << amt) & 0xFFFFFFFF
            if kind == "lsr":
                return (val & 0xFFFFFFFF) >> amt
            if kind == "asr":
                return (self.s32(val) >> amt) & 0xFFFFFFFF
            raise AssertionError(f"Unknown shift {sh}")
        return val

    def parse_mem(self, mem_s: str) -> tuple[int, int | None, int | None]:
        m = mem_s.strip()
        # Post-indexed: [r0], #4
        if "]," in m:
            inner, post = m.split("],", 1)
            rn = self.parse_reg(inner[1:])
            off = int(post.strip()[1:], 0)
            return self.r[rn], rn, (self.r[rn] + off) & 0xFFFFFFFF
        assert m.startswith("[") and m.endswith("]"), f"Bad mem {m}"
        parts = [x.strip() for x in m[1:-1].split(",")]
        base = self.r[self.parse_reg(parts[0])]
        if len(parts) == 1:
            return base, None, None
        if len(parts) == 2:
            if parts[1].startswith("#"):
                return (base + int(parts[1][1:], 0)) & 0xFFFFFFFF, None, None
            return (base + self.r[self.parse_reg(parts[1])]) & 0xFFFFFFFF, None, None
        if len(parts) == 3:
            idx_v = self.r[self.parse_reg(parts[1])]
            sh = parts[2].split()
            assert sh[0] == "lsl"
            return (base + (idx_v << int(sh[1][1:], 0))) & 0xFFFFFFFF, None, None
        raise AssertionError(f"Bad mem {m}")

    def run(self, start_va: int, stop_vas: set[int], hooks: dict[int, callable] | None = None, max_steps: int = 20000) -> int:
        pc = start_va & ~1
        hooks = hooks or {}
        for _ in range(max_steps):
            if pc in stop_vas:
                return pc
            if pc in hooks:
                pc = hooks[pc](self) & ~1
                continue
            ins = self.insns[pc]
            m_raw = ins.mnemonic
            op = ins.op_str
            next_pc = pc + ins.size

            # Handle IT blocks
            if m_raw.startswith("it") and all(ch in "te" for ch in m_raw[1:]):
                cond = op.strip()
                inv = self.inv_cond(cond)
                self.it_q = [cond if ch == "t" else inv for ch in m_raw[1:]]
                pc = next_pc
                continue

            in_it = bool(self.it_q)
            if in_it:
                it_cond = self.it_q.pop(0)
                if not self.cond_ok(it_cond):
                    pc = next_pc
                    continue

            # Strip .w suffix and IT condition suffix
            m = m_raw[:-2] if m_raw.endswith(".w") else m_raw
            if in_it:
                for c in self.CONDS:
                    if m.endswith(c) and m not in ("cmp", "cmn", "mov", "mvn", "mul", "mls", "mla", "ldr", "str"):
                        cand = m[:-len(c)]
                        if cand in ("mov", "movw", "rsb", "lsl", "udiv", "add", "sub", "pop", "asr"):
                            m = cand
                            break

            # Split operands respecting brackets/braces
            if m in ("push", "pop"):
                assert op.startswith("{") and op.endswith("}")
                rlist = [self.parse_reg(x) for x in op[1:-1].split(",")]
                if m == "push":
                    self.r[13] = (self.r[13] - 4 * len(rlist)) & 0xFFFFFFFF
                    for i, rn in enumerate(rlist):
                        self.w32(self.r[13] + 4 * i, self.r[rn])
                else:
                    ret_pc = None
                    for i, rn in enumerate(rlist):
                        val = self.r32(self.r[13] + 4 * i)
                        if rn == 15:
                            ret_pc = val & ~1
                        else:
                            self.r[rn] = val
                    self.r[13] = (self.r[13] + 4 * len(rlist)) & 0xFFFFFFFF
                    if ret_pc is not None:
                        pc = ret_pc
                        continue
            elif m == "bx":
                pc = self.r[self.parse_reg(op)] & ~1
                continue
            elif m == "b":
                pc = int(op[1:], 16)
                continue
            elif m == "bl":
                self.r[14] = next_pc | 1
                pc = int(op[1:], 16)
                continue
            elif m.startswith("b") and m[1:] in self.CONDS:
                if self.cond_ok(m[1:]):
                    pc = int(op[1:], 16)
                    continue
            elif m in ("cbz", "cbnz"):
                rn_s, tgt_s = [x.strip() for x in op.split(",")]
                v = self.r[self.parse_reg(rn_s)]
                if (m == "cbz" and v == 0) or (m == "cbnz" and v != 0):
                    pc = int(tgt_s[1:], 16)
                    continue
            elif m in ("mov", "movs", "movw"):
                rd_s, src_s = [x.strip() for x in op.split(",")]
                val = self.parse_val(src_s)
                self.r[self.parse_reg(rd_s)] = val
                if m == "movs" and not in_it:
                    self.set_nz(val)
            elif m == "movt":
                rd_s, imm_s = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(rd_s)
                self.r[rd] = (self.r[rd] & 0xFFFF) | ((int(imm_s[1:], 0) & 0xFFFF) << 16)
            elif m == "cmp":
                ops = [x.strip() for x in op.split(",")]
                self.set_sub_flags(self.r[self.parse_reg(ops[0])], self.parse_shifted(ops, 1))
            elif m in ("add", "adds"):
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                if len(ops) == 2:
                    a, b = self.r[rd], self.parse_val(ops[1])
                else:
                    a, b = self.r[self.parse_reg(ops[1])], self.parse_shifted(ops, 2)
                if m == "adds" and not in_it:
                    self.r[rd] = self.set_add_flags(a, b)
                else:
                    self.r[rd] = (a + b) & 0xFFFFFFFF
            elif m in ("sub", "subs"):
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                if len(ops) == 2:
                    a, b = self.r[rd], self.parse_val(ops[1])
                else:
                    a, b = self.r[self.parse_reg(ops[1])], self.parse_shifted(ops, 2)
                if m == "subs" and not in_it:
                    self.r[rd] = self.set_sub_flags(a, b)
                else:
                    self.r[rd] = (a - b) & 0xFFFFFFFF
            elif m in ("rsb", "rsbs"):
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                a, b = self.r[self.parse_reg(ops[1])], self.parse_val(ops[2])
                if m == "rsbs" and not in_it:
                    self.r[rd] = self.set_sub_flags(b, a)
                else:
                    self.r[rd] = (b - a) & 0xFFFFFFFF
            elif m == "qsub":
                ops = [x.strip() for x in op.split(",")]
                diff = self.s32(self.r[self.parse_reg(ops[1])]) - self.s32(self.r[self.parse_reg(ops[2])])
                diff = max(-0x80000000, min(0x7FFFFFFF, diff))
                self.r[self.parse_reg(ops[0])] = diff & 0xFFFFFFFF
            elif m in ("lsl", "lsls", "lsr", "lsrs", "asr", "asrs"):
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                src = self.r[self.parse_reg(ops[1])]
                sh = self.parse_val(ops[2]) & 31
                if m.startswith("lsl"):
                    res = (src << sh) & 0xFFFFFFFF
                elif m.startswith("lsr"):
                    res = (src & 0xFFFFFFFF) >> sh
                else:
                    res = (self.s32(src) >> sh) & 0xFFFFFFFF
                self.r[rd] = res
                if m.endswith("s") and not in_it:
                    self.set_nz(res)
            elif m in ("mul", "muls"):
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                res = (self.r[self.parse_reg(ops[1])] * self.r[self.parse_reg(ops[2])]) & 0xFFFFFFFF
                self.r[rd] = res
                if m == "muls" and not in_it:
                    self.set_nz(res)
            elif m == "mla":
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                self.r[rd] = (self.r[self.parse_reg(ops[1])] * self.r[self.parse_reg(ops[2])] + self.r[self.parse_reg(ops[3])]) & 0xFFFFFFFF
            elif m == "mls":
                ops = [x.strip() for x in op.split(",")]
                rd = self.parse_reg(ops[0])
                self.r[rd] = (self.r[self.parse_reg(ops[3])] - self.r[self.parse_reg(ops[1])] * self.r[self.parse_reg(ops[2])]) & 0xFFFFFFFF
            elif m == "udiv":
                ops = [x.strip() for x in op.split(",")]
                a, b = self.r[self.parse_reg(ops[1])], self.r[self.parse_reg(ops[2])]
                self.r[self.parse_reg(ops[0])] = (a // b) if b else 0
            elif m in ("and", "eor"):
                ops = [x.strip() for x in op.split(",")]
                a, b = self.r[self.parse_reg(ops[1])], self.r[self.parse_reg(ops[2])]
                self.r[self.parse_reg(ops[0])] = (a & b) if m == "and" else (a ^ b)
            elif m in ("ldr", "ldrb", "ldrh", "ldrsh"):
                rd_s, mem_s = [x.strip() for x in op.split(",", 1)]
                addr, wb_rn, wb_val = self.parse_mem(mem_s)
                if m == "ldr":
                    v = self.r32(addr)
                elif m == "ldrb":
                    v = self.r8(addr)
                elif m == "ldrh":
                    v = self.r16(addr)
                else:
                    v = self.s16(self.r16(addr)) & 0xFFFFFFFF
                self.r[self.parse_reg(rd_s)] = v
                if wb_rn is not None:
                    self.r[wb_rn] = wb_val
            elif m in ("str", "strb", "strh"):
                rd_s, mem_s = [x.strip() for x in op.split(",", 1)]
                addr, wb_rn, wb_val = self.parse_mem(mem_s)
                v = self.r[self.parse_reg(rd_s)]
                if m == "str":
                    self.w32(addr, v)
                elif m == "strb":
                    self.w8(addr, v)
                else:
                    self.w16(addr, v)
                if wb_rn is not None:
                    self.r[wb_rn] = wb_val
            else:
                raise AssertionError(f"Unhandled Thumb-2 insn @ 0x{pc:08x}: {m_raw} {op}")
            pc = next_pc
        raise AssertionError(f"Thumb2Sim hit step limit at 0x{pc:08x}")


def ref_horizon_mesh(mode: int, ctx_en: int, w: int, h: int, stock_roll: int,
                     gx: list[int], gy: list[int], ax: int, ay: int, az: int, filt_in: int) -> tuple[list[int], list[int], int]:
    """Pure Python reference of the exact integer Horizon Lock + Sony 0x00a9f92a 9x9 loop."""
    mx = [0] * 121
    my = [0] * 121
    if ctx_en == 0:
        return mx, my, filt_in
    v = -az
    aax = abs(ax)
    if v <= 2048 or aax >= 7500:
        grav = 0
    else:
        u = -ay
        au = abs(u)
        t = 4096 if au >= v else ((au << 12) // v)
        t2 = (t * t) >> 12
        mag = (t * (5730 - ((t2 * 1780) >> 12))) >> 12
        grav = -mag if u < 0 else mag
        if aax > 5452:
            grav = (grav * (7500 - aax)) >> 11
    filt = filt_in
    if ((filt + 0x100000) & 0xFFFFFFFF) > 0x200000:
        filt = 0
    filt = filt + (((grav << 8) - filt) >> 4)
    fused = (filt >> 8) + stock_roll
    is_wide = (w * 2) > (h * 3)
    knee = (900 if is_wide else 1100) if mode == 0 else (1400 if is_wide else 1700)
    a = abs(fused)
    if a > knee:
        ex = a - knee
        a = knee + (150 * ex) // (150 + ex)
    if a == 0:
        return mx, my, filt
    x = (a * 2928 + 1024) >> 11
    x2 = (x * x) >> 13
    c1 = (x2 * 4067) >> 13
    s = x - ((((x * x2) >> 13) * 10923) >> 16)
    r8 = -c1
    sb = s if fused < 0 else -s
    for r in range(9):
        for c in range(9):
            idx = 12 + r * 11 + c
            ox, oy = mx[idx], my[idx]
            xc = gx[c] - ox
            yc = gy[r] - oy
            dx = ((xc * r8 - yc * sb) & 0xFFFFFFFF) >> 13
            dy = ((xc * sb + yc * r8) & 0xFFFFFFFF) >> 13
            mx[idx] = Thumb2Sim.s16((ox - dx) & 0xFFFF)
            my[idx] = Thumb2Sim.s16((oy - dy) & 0xFFFF)
    return mx, my, filt


def test_2_compiled_thumb2_and_ordering() -> None:
    hdr_path = _paths.HELPER_DIR / f"expected_words_{DESIGN}.h"
    json_path = _paths.DESIGNS_DIR / f"{DESIGN}.json"
    assert hdr_path.is_file() and json_path.is_file(), "Run build_rs_gyro_rtmd_v1.py first!"
    cp = _paths.CPAPP.read_bytes()
    words, guards = parse_expected_words(hdr_path)
    doc = json.loads(json_path.read_text(encoding="utf-8"))
    syms = {k: int(v, 16) for k, v in doc["symbols"].items()}

    # 1. Verify EVERY stock byte & guard against real Ver. 2.01 cpapp-b.bin
    for va, ob, nb in words:
        assert cp[va - CP_BASE : va - CP_BASE + 4] == ob, f"Stock mismatch @ 0x{va:08x}"
        assert ob != nb, f"No-op word @ 0x{va:08x}"
    for ga, gb in guards:
        assert cp[ga - CP_BASE : ga - CP_BASE + len(gb)] == gb, f"Guard mismatch @ 0x{ga:08x}"
        for va, _, _ in words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps word 0x{va:08x}"

    # 2. Strict safe ordering: ALL cave/stub/mailbox words precede ALL branch-hook words!
    def is_pre_hook(va: int) -> bool:
        return (SSDBG_ENTRY_VA <= va < DRV_RX_LIMIT) or (va == RS_GYRO_CTRL_REG)

    seen_hook = False
    for va, _, _ in words:
        if is_pre_hook(va):
            assert not seen_hook, f"Ordering violation: pre-hook word 0x{va:08x} appears AFTER a branch hook!"
        else:
            seen_hook = True
    assert seen_hook, "No branch hooks found!"

    # 3. Verify RS_GYRO_CTRL_REG initializes 0x00000000 -> 'RSG0'
    mb = [x for x in words if x[0] == RS_GYRO_CTRL_REG]
    assert len(mb) == 1 and mb[0][1] == b"\x00\x00\x00\x00" and mb[0][2] == struct.pack("<I", RS_GYRO_OFF)

    # 4. Reconstruct patched CP image & verify ARM32 stub + Thumb-2 cave + all 9 hooks
    patched = bytearray(cp)
    for va, _, nb in words:
        patched[va - CP_BASE : va - CP_BASE + 4] = nb

    mda = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    stub_ins = list(mda.disasm(bytes(patched[SSDBG_ENTRY_VA - CP_BASE : SSDBG_ENTRY_VA - CP_BASE + 8]), SSDBG_ENTRY_VA))
    assert [(i.mnemonic, i.op_str) for i in stub_ins] == [("mov", "r0, #0"), ("bx", "lr")]

    cave_end = max(va + 4 for va, _, _ in words if DRV_RX_BASE <= va < DRV_RX_LIMIT)
    assert cave_end <= DRV_RX_LIMIT
    cave_bytes = bytes(patched[DRV_RX_BASE - CP_BASE : cave_end - CP_BASE])
    stock_9x9_bytes = bytes(cp[0x00A9F92A - CP_BASE : 0x00A9F98C - CP_BASE])

    mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    cave_insns = list(mdt.disasm(cave_bytes, DRV_RX_BASE))
    assert sum(i.size for i in cave_insns) == len(cave_bytes)
    assert not [i for i in cave_insns if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
    assert not [i for i in cave_insns if "#0xb884" in i.op_str or "#0x870c" in i.op_str]

    expected_hooks = [
        (0x0013DFF6, 6, "b.w", syms["tramp_rtmd_og_fix"]),
        (0x0013EA86, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x0013EB0C, 8, "b.w", syms["tramp_eis_zoom_q12"]),
        (0x0013F312, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x0013FC02, 4, "bl",  syms["tramp_eis_crop_ratio"]),
        (0x00A9CD0A, 4, "bl",  syms["tramp_horizon_roll_warp"]),
        (0x00AA28AA, 4, "bl",  syms["tramp_centered_strip0"]),
        (0x00AA2A1A, 4, "bl",  syms["tramp_centered_strip0"]),
        (0x00B397B6, 8, "b.w", syms["tramp_stblz_margin_floor"]),
    ]
    for hva, hlen, exp_m, exp_t in expected_hooks:
        ins = list(mdt.disasm(bytes(patched[hva - CP_BASE : hva - CP_BASE + hlen]), hva))
        assert ins[0].mnemonic == exp_m and ins[0].op_str == f"#0x{exp_t:x}", (
            f"Hook @ 0x{hva:08x} mismatch: {ins[0].mnemonic} {ins[0].op_str}"
        )

    # 5. Live compiled ARMv7 Thumb-2 execution across ALL 6 trampolines + stock 0x00a9f92a 9x9 loop!
    RET_SENTINEL = 0xDEADC0DE
    sim_count = 0

    def new_sim() -> Thumb2Sim:
        s = Thumb2Sim([(DRV_RX_BASE, cave_bytes), (0x00A9F92A, stock_9x9_bytes)])
        s.r[13] = 0x20004000
        s.r[14] = RET_SENTINEL | 1
        return s

    # 5A. tramp_rtmd_og_fix
    for r0, r3, r4, exp_sb in [
        (4672, 32, 27, 4672), (2328, 16, 27, 4656), (3942, 1, 1, 3942),
        (1972, 1, 2, 3944), (4672, 64, 27, (4672 * 27) // 64),
    ]:
        s = new_sim()
        s.r[0], s.r[3], s.r[4] = r0, r3, r4
        end = s.run(syms["tramp_rtmd_og_fix"], {0x0013DFFC})
        assert end == 0x0013DFFC and s.r[9] == exp_sb
        sim_count += 1

    # 5B. tramp_eis_crop_ratio (calls rs_read_mode_r4)
    for reg, orig, exp in [
        (RS_GYRO_OFF, 59578, 59578), (RS_GYRO_104, 59578, 63015), (RS_GYRO_106, 59578, 61826),
        (RS_GYRO_HL10, 59578, 49648), (RS_GYRO_HL10, 48000, 48000), (RS_GYRO_HL10, 65535, 65535),
        (RS_GYRO_HL15, 59578, 44888), (RS_GYRO_HL15, 42000, 42000), (RS_GYRO_HL15, 0, 0),
    ]:
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        def fake_stock_crop(st: Thumb2Sim, val: int = orig) -> int:
            st.r[0] = val
            return st.r[14]
        end = s.run(syms["tramp_eis_crop_ratio"], {RET_SENTINEL}, {0x00B38A7C: fake_stock_crop})
        assert end == RET_SENTINEL and s.r[0] == exp and s.r[13] == 0x20004000
        sim_count += 1

    # 5C. tramp_eis_zoom_q12 (calls rs_read_mode_r4)
    for reg, ss_m, base_z, eis_z, exp in [
        (RS_GYRO_OFF, 2, 0x1000, 0x1199, 0x1199),
        (RS_GYRO_104, 2, 0x1000, 0x1199, 0x10A4),
        (RS_GYRO_106, 3, 0x1000, 0x1199, 0x10F6),
        (RS_GYRO_HL10, 2, 0x1000, 0x1199, 0x151F),
        (RS_GYRO_HL10, 1, 0x1000, 0x1199, 0x1199),  # SS Standard untouched
        (RS_GYRO_HL10, 2, 0x1000, 0x1000, 0x1000),  # 1.00x bypass untouched
        (RS_GYRO_HL15, 4, 0x2000, 0x1199, 0x2EB8),  # DynActive + 2.0x CIZ
    ]:
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        s.r[0], s.r[1], s.r[2] = base_z, 0xABCD, eis_z
        s.r[10], s.r[11] = 0x20008000, 0x20009000
        s.w32(0x20008014, ss_m)
        end = s.run(syms["tramp_eis_zoom_q12"], {0x0013EB14})
        assert end == 0x0013EB14 and s.r[0] == exp and s.r32(0x2000906C) == exp and s.r[1] == 0xABCD and s.r[13] == 0x20004000
        sim_count += 1

    # 5D. tramp_stblz_margin_floor (calls rs_read_mode_r4)
    for reg, raw_cap, exp_cap in [
        (RS_GYRO_OFF, 0x40, 0x40), (RS_GYRO_104, 0x40, 0x100), (RS_GYRO_106, 0x40, 0x100),
        (RS_GYRO_HL10, 0x40, 0x300), (RS_GYRO_HL15, 0x200, 0x300), (RS_GYRO_HL15, 0x380, 0x380),
    ]:
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        s.r[6], s.r[3] = 0x2000A000, 100
        s.w16(0x2000A044, raw_cap)
        end = s.run(syms["tramp_stblz_margin_floor"], {0x00B397BE})
        assert end == 0x00B397BE and s.r[6] == exp_cap and s.r[5] == exp_cap * 100 and s.r[13] == 0x20004000
        sim_count += 1

    # 5E. tramp_centered_strip0 (calls rs_read_mode_r4 AND rs_minimax_center_strip0 with ARMv7 qsub!)
    for reg, expect_stock in [
        (0, True), (RS_GYRO_OFF, True), (RS_GYRO_104, False), (RS_GYRO_106, False),
        (RS_GYRO_HL10, False), (RS_GYRO_HL15, False), (0x52534735, True),
    ]:
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        s.r[0], s.r[1], s.r[2] = 7, 0x2000B000, 0x2000B004
        def fake_9strip(st: Thumb2Sim) -> int:
            for k, val in enumerate([1000, 1010, 1020, 1030, 1040, 1050, 1060, 1070, 1080]):
                st.w32(st.r[1] + 4 * k, val)
            for k, val in enumerate([0x7FFFFFFF, 0, 0, 0, 0, 0, 0, 0, 0x80000000]):
                st.w32(st.r[2] + 4 * k, val)
            return st.r[14]
        end = s.run(syms["tramp_centered_strip0"], {RET_SENTINEL, 0x00AA1C7E}, {0x00AA1D62: fake_9strip})
        if expect_stock:
            assert end == 0x00AA1C7E and s.r[0] == 7 and s.r[1] == 0x2000B000 and s.r[2] == 0x2000B004 and s.r[13] == 0x20004000
        else:
            assert end == RET_SENTINEL and Thumb2Sim.s32(s.r32(0x2000B000)) == -40 and Thumb2Sim.s32(s.r32(0x2000B004)) == 0x7FFFFFFF and s.r[13] == 0x20004000
        sim_count += 1

    # 5F. tramp_horizon_roll_warp END-TO-END INTO REAL STOCK cpapp-b.bin 0x00a9f92a..0x00a9f98a!
    # First test 100% stock passthrough for RSG0 / RSG1 / RSG2 / 0
    for reg in (0, RS_GYRO_OFF, RS_GYRO_104, RS_GYRO_106, 0x52534735):
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        saved_callee = [0x44440004, 0x55550005, 0x66660006, 0x77770007, 0x88880008, 0x99990009, 0xAAAA000A, 0xBBBB000B]
        for idx_r, v in enumerate(saved_callee, start=4):
            s.r[idx_r] = v
        s.r[0], s.r[1], s.r[2], s.r[3] = 0x20010000, 0x20010100, 0x20010200, 0x20010300
        s.w32(s.r[13], 0x20010500)  # 5th arg mesh_y
        end = s.run(syms["tramp_horizon_roll_warp"], {0x00A9F80C})
        assert end == 0x00A9F80C and s.r[13] == 0x20004000 and [s.r[k] for k in range(4, 12)] == saved_callee
        assert s.r[0] == 0x20010000 and s.r[1] == 0x20010100 and s.r[2] == 0x20010200 and s.r[3] == 0x20010300
        sim_count += 1

    # Now execute ACTUAL compiled Thumb-2 tramp_horizon_roll_warp -> Sony 0x00a9f92a..0x00a9f98a!
    hl_cases = [
        # (reg, ctx_en, W, H, qx, qy, stock_roll, ax, ay, az, filt_in)
        (RS_GYRO_HL10, 1, 3840, 2160, 2, 2,   0,    0, -1281, -8091,  900 << 8),   # 16:9 +9d CW
        (RS_GYRO_HL10, 1, 7008, 4672, 1, 1, -50,    0,  1563, -8042, -1100 << 8),  # 3:2 OG -11d CCW
        (RS_GYRO_HL15, 1, 3840, 2160, 2, 2, 120,    0, -4699, -6711,  3500 << 8),  # 16:9 +35d extreme CW (soft clamped!)
        (RS_GYRO_HL15, 1, 7008, 4672, 1, 1, -80,    0,  5266, -6275, -4000 << 8),  # 3:2 OG -40d extreme CCW
        (RS_GYRO_HL15, 1, 3840, 2160, 2, 2,   0, 6476, -1423, -8067,  500 << 8),   # 50% pitch fade
        (RS_GYRO_HL10, 1, 3840, 2160, 2, 2,   0,    0, -2000,  8192,  800 << 8),   # inverted camera
        (RS_GYRO_HL10, 0, 3840, 2160, 2, 2,   0,    0, -1423, -8067,  800 << 8),   # ctx[4]==0 (SS Off/Std)
        (RS_GYRO_HL15, 1, 3840, 2160, 2, 2,   0,    0, -1423, -8067,  0x70000000), # stray filt auto-reset
    ]
    for reg, ctx_en, w, h, qx, qy, sroll, ax, ay, az, filt_in in hl_cases:
        s = new_sim()
        s.w32(RS_GYRO_CTRL_REG, reg)
        s.w32(RS_HLOCK_FILT_REG, filt_in & 0xFFFFFFFF)
        s.w16(RS_IMU_ACCEL_ADDR + 0, ax & 0xFFFF)
        s.w16(RS_IMU_ACCEL_ADDR + 2, ay & 0xFFFF)
        s.w16(RS_IMU_ACCEL_ADDR + 4, az & 0xFFFF)
        CTX_A, GX_A, GY_A, MX_A, MY_A = 0x20010000, 0x20010100, 0x20010200, 0x20010300, 0x20010500
        s.w8(CTX_A + 4, ctx_en)
        s.w16(CTX_A + 0x24, w)
        s.w16(CTX_A + 0x26, h)
        s.w16(CTX_A + 0x3E, sroll & 0xFFFF)
        sx, sy = (w << qx) // 8, (h << qy) // 8
        gx = [(i - 4) * sx for i in range(9)]
        gy = [(i - 4) * sy for i in range(9)]
        for i in range(9):
            s.w32(GX_A + 4 * i, gx[i] & 0xFFFFFFFF)
            s.w32(GY_A + 4 * i, gy[i] & 0xFFFFFFFF)
        for i in range(121):
            s.w16(MX_A + 2 * i, 0)
            s.w16(MY_A + 2 * i, 0)
        saved_callee = [0x11110004, 0x22220005, 0x33330006, 0x44440007, 0x55550008, 0x66660009, 0x7777000A, 0x8888000B]
        for idx_r, v in enumerate(saved_callee, start=4):
            s.r[idx_r] = v
        s.r[0], s.r[1], s.r[2], s.r[3] = CTX_A, GX_A, GY_A, MX_A
        s.w32(s.r[13], MY_A)  # 5th arg [sp + 0] = mesh_y!
        end = s.run(syms["tramp_horizon_roll_warp"], {RET_SENTINEL})
        assert end == RET_SENTINEL, f"Did not return to caller: 0x{end:08x}"
        assert s.r[13] == 0x20004000, f"SP corrupted: 0x{s.r[13]:08x}"
        assert [s.r[k] for k in range(4, 12)] == saved_callee, "Callee-saved regs corrupted after stock 0x00a9f98a epilogue!"

        exp_mx, exp_my, exp_filt = ref_horizon_mesh(reg - RS_GYRO_HL10, ctx_en, w, h, sroll, gx, gy, ax, ay, az, filt_in)
        got_filt = Thumb2Sim.s32(s.r32(RS_HLOCK_FILT_REG))
        assert got_filt == exp_filt, f"filt mismatch: got {got_filt} != exp {exp_filt}"
        got_mx = [Thumb2Sim.s16(s.r16(MX_A + 2 * i)) for i in range(121)]
        got_my = [Thumb2Sim.s16(s.r16(MY_A + 2 * i)) for i in range(121)]
        assert got_mx == exp_mx, f"mesh_x mismatch on case {(hex(reg), ctx_en, w, h, ax, ay, az)}"
        assert got_my == exp_my, f"mesh_y mismatch on case {(hex(reg), ctx_en, w, h, ax, ay, az)}"
        sim_count += 1

    print(f"  [TEST 2] Compiled Thumb-2 Machine-Code (+ Stock 0x00a9f92a 9x9 Loop!), Ordering & Stock-Byte Truth: PASS "
          f"(cave 0x{DRV_RX_BASE:08x}..0x{cave_end:08x} = {cave_end - DRV_RX_BASE} B, 9/9 hooks, {sim_count}/{sim_count} live ARMv7 sims)")


def audit_so_binary(so_path: Path) -> str:
    buf = so_path.read_bytes()
    assert len(buf) <= 65520, f"{so_path.name} too large: {len(buf)} B"
    assert buf[:4] == b"\x7fELF" and buf[4] == 2 and buf[5] == 1
    e_type, e_machine = struct.unpack_from("<HH", buf, 0x10)
    assert e_type == 3 and e_machine == 183
    e_phoff, e_shoff = struct.unpack_from("<QQ", buf, 0x20)
    e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", buf, 0x36)
    loads, dyn_off, dyn_sz = [], 0, 0
    for i in range(e_phnum):
        pt, pf, po, pv, _, pfsz, _, _ = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
        if pt == 1:
            loads.append((pf, po, pv, pfsz))
        elif pt == 2:
            dyn_off, dyn_sz = po, pfsz
    def v2o(va: int) -> int:
        for _, po, pv, pf in loads:
            if pv <= va < pv + pf:
                return po + (va - pv)
        raise KeyError(hex(va))
    dt = {}
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", buf, off)
        if tag == 0:
            break
        dt.setdefault(tag, val)
    st = v2o(dt[5]) + dt[14]
    assert buf[st : buf.index(b"\x00", st)] == b"libJit.so"
    if e_shoff and e_shnum:
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_ent = struct.unpack_from("<IIQQQQIIQQ", buf, sh)
            if sh_type == 11:
                st_off = struct.unpack_from("<Q", buf, e_shoff + sh_link * e_shent + 24)[0]
                for o in range(sh_off, sh_off + sh_sz, sh_ent):
                    sn, _, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", buf, o)
                    if sn and shndx == 0:
                        nm = buf[st_off + sn : buf.index(b"\x00", st_off + sn)].decode("ascii", "ignore")
                        assert nm in ALLOWED_L16_UNDEF, f"Unexpected undef dynsym {nm} in {so_path.name}"
    md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    for pf, po, pv, pfsz in loads:
        if pf & 1:
            for ins in md64.disasm(buf[po : po + pfsz], pv):
                assert not ins.mnemonic.startswith(LSE_PREFIXES), f"LSE insn {ins.mnemonic} in {so_path.name}"
    return hashlib.sha256(buf).hexdigest()


def test_3_artifacts_collisions_parity_pyc() -> None:
    kits = [
        _paths.MOD_ROOT / "a7cii-open-gate-test",
        _paths.MOD_ROOT / "a7cii-open-gate-kit-v1",
    ]
    present = [k for k in kits if (k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check").is_dir()]
    assert present, "No kit directories found!"

    digests_per_kit: list[dict[str, str]] = []
    for k in present:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        h_p = ct6 / "helper" / f"expected_words_{DESIGN}.h"
        j_p = k / "windows" / "tools" / "modding" / "designs" / f"{DESIGN}.json"
        l16_p = ct6 / "helper_c2" / f"libJit_c2_level16_{DESIGN}.so"
        l17_p = ct6 / "helper_c2" / f"libJit_c2_level17_{DESIGN}.so"
        for p in (h_p, j_p, l16_p, l17_p):
            assert p.is_file(), f"Missing deployed artifact: {p}"
        d = {
            "hdr": hashlib.sha256(h_p.read_bytes()).hexdigest(),
            "json": hashlib.sha256(j_p.read_bytes()).hexdigest(),
            "l16": audit_so_binary(l16_p),
            "l17": audit_so_binary(l17_p),
        }
        digests_per_kit.append(d)

    for d in digests_per_kit[1:]:
        assert d == digests_per_kit[0], f"Dual-kit SHA-256 mismatch: {d} != {digests_per_kit[0]}"

    our_h = present[0] / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper" / f"expected_words_{DESIGN}.h"
    our_words, our_guards = parse_expected_words(our_h)
    our_w = {va + k for va, _, _ in our_words for k in range(4)}
    our_g = {ga + k for ga, gb in our_guards for k in range(len(gb))}
    peers_checked = set()
    for k in present:
        hlp = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
        for ph in sorted(hlp.glob("expected_words_*.h")):
            if ph.name == our_h.name or ph.name in peers_checked:
                continue
            pw, pg = parse_expected_words(ph)
            p_w = {va + b for va, _, _ in pw for b in range(4)}
            p_g = {ga + b for ga, gb in pg for b in range(len(gb))}
            assert not (our_w & p_w), f"Write collision with {ph.name}"
            assert not ((our_w & p_g) | (our_g & p_w)), f"Guard clash with {ph.name}"
            peers_checked.add(ph.name)

    for must in ("expected_words_og_multi_cp_w15_c2_v1.h", "expected_words_evffill_c2_v1.h",
                 "expected_words_xpan_cp_c2_v1.h", "expected_words_low_rs_cp_c2_v1.h"):
        assert must in peers_checked, f"Expected peer header {must} not found in collision audit!"

    pycs = []
    for root in [_paths.REPO_ROOT, *present]:
        for p in root.rglob("*.pyc"):
            parts = set(p.parts)
            if ".venv" in parts or ".git" in parts:
                continue
            pycs.append(str(p))
    assert not pycs, f"Forbidden .pyc files found: {pycs[:5]}"

    print(f"  [TEST 3] ELF64/LSE/DYNSYM Audit, 0 Collisions ({len(peers_checked)} CP peers incl. Flagship+Lab), "
          f"Dual-Kit Parity ({len(present)} kits), PYC_COUNT==0: PASS")


def main() -> None:
    print(f"=== Host & Binary Test Suite: {DESIGN} ===")
    test_1_host_c_driver()
    test_2_compiled_thumb2_and_ordering()
    test_3_artifacts_collisions_parity_pyc()
    print(f"ALL TESTS PASS (3/3 suites) for {DESIGN}!")


if __name__ == "__main__":
    main()
