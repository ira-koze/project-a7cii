/*
 * dp_light_meter_core.c — Wave 32 Breakthrough #1:
 *                         In-Camera Dual-Spot Key-to-Fill Lighting Ratio Meter
 *                         + Live 123-deg Skin-Tone & LED Green/Magenta Tint Meter
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding C11 integer / Q16 fixed-point implementation:
 *   - 0 FP/SIMD instructions, 0 libc, 0 libm, 0 malloc, 0 mutable globals, 0 NVRAM.
 */
#include "dp_light_meter_core.h"

/* =========================================================================
 * 1. Exact IEEE-64-Derived Q16 & Q8 Read-Only Lookup Tables (0 FP at runtime)
 * ========================================================================= */

/* Sony S-Log3 8-bit video luma (16=0% IRE, 106=41.1% IRE, 235=100% IRE) -> Q16 EV
 * relative to exact 18% middle gray at 41.0% IRE (65536 = +1.0 EV, clamped [-8, +8] EV). */
static const int32_t k_dp_slog3_y8_ev_q16[256] = {
    -524288, -524288, -524288, -524288, -524288, -524288, -524288, -524288,
    -524288, -524288, -524288, -524288, -524288, -524288, -524288, -524288,
    -524288, -524288, -524288, -524288, -524288, -524288, -524288, -524288,
    -524288, -522474, -466900, -432132, -406768, -386789, -370304, -356272,
    -344055, -333238, -323532, -314730, -306679, -299259, -292380, -285967,
    -279962, -274316, -268988, -263681, -257523, -251540, -245719, -240044,
    -234504, -229088, -223788, -218594, -213498, -208495, -203577, -198738,
    -193975, -189281, -184653, -180086, -175578, -171124, -166721, -162367,
    -158059, -153794, -149570, -145386, -141237, -137124, -133044, -128996,
    -124978, -120988, -117025, -113088, -109176, -105288, -101421,  -97577,
     -93752,  -89948,  -86162,  -82393,  -78642,  -74907,  -71188,  -67484,
     -63794,  -60118,  -56455,  -52805,  -49167,  -45540,  -41925,  -38320,
     -34726,  -31141,  -27566,  -24000,  -20442,  -16893,  -13352,   -9819,
      -6293,   -2775,     737,    4242,    7741,   11233,   14720,   18201,
      21677,   25147,   28612,   32073,   35529,   38980,   42427,   45870,
      49308,   52743,   56174,   59602,   63026,   66447,   69864,   73278,
      76690,   80098,   83504,   86907,   90308,   93706,   97101,  100495,
     103886,  107275,  110661,  114046,  117429,  120810,  124190,  127567,
     130943,  134317,  137690,  141061,  144431,  147800,  151167,  154532,
     157897,  161260,  164622,  167983,  171343,  174702,  178060,  181417,
     184773,  188128,  191483,  194836,  198189,  201540,  204891,  208242,
     211591,  214940,  218289,  221636,  224983,  228330,  231676,  235021,
     238366,  241710,  245054,  248397,  251740,  255083,  258425,  261766,
     265107,  268448,  271789,  275129,  278468,  281808,  285147,  288486,
     291824,  295162,  298500,  301838,  305175,  308512,  311849,  315186,
     318522,  321858,  325194,  328530,  331866,  335201,  338536,  341871,
     345206,  348541,  351875,  355210,  358544,  361878,  365212,  368546,
     371879,  375213,  378546,  381880,  385213,  388546,  391879,  395212,
     398545,  401878,  405210,  408543,  411875,  415208,  418540,  421872,
     425204,  428536,  431868,  435200,  438532,  441864,  445196,  448527,
     451859,  455191,  458522,  461854,  465185,  468516,  471848,  475179,
     478510,  481842,  485173,  488504,  491835,  495166,  498497,  501828
};

/* ITU-R BT.709 8-bit video luma -> Q16 EV relative to 18% middle gray at 45.0% IRE. */
static const int32_t k_dp_rec709_y8_ev_q16[256] = {
    -524288, -524288, -524288, -524288, -524288, -524288, -524288, -524288,
    -524288, -524288, -524288, -524288, -524288, -524288, -524288, -524288,
    -524288, -505910, -440374, -402038, -374838, -353740, -336502, -321927,
    -309302, -298166, -288204, -279193, -270966, -263398, -256391, -249868,
    -243766, -238034, -232913, -227684, -222582, -217600, -212734, -207979,
    -203328, -198778, -194325, -189964, -185692, -181504, -177399, -173372,
    -169422, -165544, -161736, -157996, -154321, -150710, -147160, -143668,
    -140234, -136855, -133529, -130256, -127032, -123857, -120730, -117648,
    -114611, -111617, -108665, -105755, -102883, -100051,  -97256,  -94498,
     -91776,  -89088,  -86435,  -83814,  -81226,  -78670,  -76144,  -73648,
     -71181,  -68743,  -66333,  -63950,  -61594,  -59264,  -56960,  -54681,
     -52426,  -50195,  -47988,  -45803,  -43641,  -41501,  -39383,  -37285,
     -35209,  -33152,  -31116,  -29099,  -27102,  -25123,  -23163,  -21220,
     -19296,  -17389,  -15499,  -13626,  -11770,   -9930,   -8106,   -6297,
      -4504,   -2726,    -963,     785,    2519,    4238,    5944,    7636,
       9315,   10980,   12632,   14271,   15897,   17511,   19113,   20703,
      22280,   23846,   25400,   26943,   28475,   29995,   31505,   33004,
      34492,   35970,   37437,   38894,   40342,   41779,   43206,   44624,
      46033,   47432,   48822,   50202,   51574,   52937,   54291,   55636,
      56973,   58301,   59621,   60933,   62236,   63532,   64819,   66099,
      67371,   68635,   69892,   71141,   72383,   73618,   74845,   76066,
      77279,   78485,   79684,   80877,   82063,   83242,   84415,   85581,
      86740,   87894,   89041,   90181,   91316,   92445,   93567,   94684,
      95794,   96899,   97998,   99091,  100179,  101261,  102337,  103408,
     104474,  105534,  106589,  107639,  108683,  109722,  110756,  111785,
     112809,  113828,  114842,  115852,  116856,  117856,  118851,  119841,
     120826,  121807,  122784,  123756,  124723,  125686,  126645,  127599,
     128549,  129495,  130436,  131373,  132306,  133235,  134160,  135081,
     135998,  136911,  137819,  138724,  139625,  140523,  141416,  142306,
     143191,  144074,  144952,  145827,  146698,  147566,  148430,  149290,
     150147,  151000,  151850,  152697,  153540,  154380,  155217,  156050,
     156880,  157706,  158530,  159350,  160167,  160980,  161791,  162365
};

/* Exact Q16 2^(i/256) table for i = 0..256 (max ratio error < 0.0002 up to 16:1). */
static const uint32_t k_dp_pow2_frac_q16[257] = {
      65536u,   65714u,   65892u,   66071u,   66250u,   66429u,   66609u,   66790u,
      66971u,   67153u,   67335u,   67517u,   67700u,   67884u,   68068u,   68252u,
      68438u,   68623u,   68809u,   68996u,   69183u,   69370u,   69558u,   69747u,
      69936u,   70126u,   70316u,   70507u,   70698u,   70889u,   71082u,   71274u,
      71468u,   71661u,   71856u,   72050u,   72246u,   72442u,   72638u,   72835u,
      73032u,   73230u,   73429u,   73628u,   73828u,   74028u,   74229u,   74430u,
      74632u,   74834u,   75037u,   75240u,   75444u,   75649u,   75854u,   76060u,
      76266u,   76473u,   76680u,   76888u,   77096u,   77305u,   77515u,   77725u,
      77936u,   78147u,   78359u,   78572u,   78785u,   78998u,   79212u,   79427u,
      79642u,   79858u,   80075u,   80292u,   80510u,   80728u,   80947u,   81166u,
      81386u,   81607u,   81828u,   82050u,   82273u,   82496u,   82719u,   82944u,
      83169u,   83394u,   83620u,   83847u,   84074u,   84302u,   84531u,   84760u,
      84990u,   85220u,   85451u,   85683u,   85915u,   86148u,   86382u,   86616u,
      86851u,   87086u,   87322u,   87559u,   87796u,   88034u,   88273u,   88513u,
      88752u,   88993u,   89234u,   89476u,   89719u,   89962u,   90206u,   90451u,
      90696u,   90942u,   91188u,   91436u,   91684u,   91932u,   92181u,   92431u,
      92682u,   92933u,   93185u,   93438u,   93691u,   93945u,   94200u,   94455u,
      94711u,   94968u,   95226u,   95484u,   95743u,   96002u,   96263u,   96524u,
      96785u,   97048u,   97311u,   97575u,   97839u,   98104u,   98370u,   98637u,
      98905u,   99173u,   99442u,   99711u,   99982u,  100253u,  100524u,  100797u,
     101070u,  101344u,  101619u,  101895u,  102171u,  102448u,  102726u,  103004u,
     103283u,  103564u,  103844u,  104126u,  104408u,  104691u,  104975u,  105260u,
     105545u,  105831u,  106118u,  106406u,  106694u,  106984u,  107274u,  107565u,
     107856u,  108149u,  108442u,  108736u,  109031u,  109326u,  109623u,  109920u,
     110218u,  110517u,  110816u,  111117u,  111418u,  111720u,  112023u,  112327u,
     112631u,  112937u,  113243u,  113550u,  113858u,  114167u,  114476u,  114787u,
     115098u,  115410u,  115723u,  116036u,  116351u,  116667u,  116983u,  117300u,
     117618u,  117937u,  118257u,  118577u,  118899u,  119221u,  119544u,  119869u,
     120194u,  120519u,  120846u,  121174u,  121502u,  121832u,  122162u,  122493u,
     122825u,  123158u,  123492u,  123827u,  124163u,  124500u,  124837u,  125176u,
     125515u,  125855u,  126197u,  126539u,  126882u,  127226u,  127571u,  127917u,
     128263u,  128611u,  128960u,  129310u,  129660u,  130012u,  130364u,  130718u,
     131072u
};

/* Exact Q8 tenths-of-degree atan(i/256) table for i = 0..256 (0.0..45.0 deg, err < 0.001 deg). */
static const uint32_t k_dp_atan_deg10_q8[257] = {
          0u,     573u,    1146u,    1719u,    2292u,    2864u,    3437u,    4010u,
       4582u,    5154u,    5727u,    6299u,    6870u,    7442u,    8013u,    8585u,
       9155u,    9726u,   10296u,   10866u,   11436u,   12005u,   12574u,   13143u,
      13711u,   14279u,   14846u,   15413u,   15979u,   16545u,   17111u,   17676u,
      18240u,   18804u,   19367u,   19930u,   20492u,   21054u,   21615u,   22175u,
      22734u,   23293u,   23852u,   24409u,   24966u,   25522u,   26078u,   26632u,
      27186u,   27739u,   28292u,   28843u,   29394u,   29944u,   30493u,   31041u,
      31588u,   32134u,   32680u,   33224u,   33768u,   34311u,   34852u,   35393u,
      35933u,   36472u,   37009u,   37546u,   38082u,   38616u,   39150u,   39683u,
      40214u,   40745u,   41274u,   41802u,   42329u,   42855u,   43380u,   43904u,
      44426u,   44948u,   45468u,   45987u,   46505u,   47022u,   47537u,   48051u,
      48564u,   49076u,   49587u,   50096u,   50604u,   51111u,   51616u,   52121u,
      52623u,   53125u,   53626u,   54125u,   54622u,   55119u,   55614u,   56108u,
      56600u,   57091u,   57581u,   58070u,   58557u,   59042u,   59527u,   60010u,
      60491u,   60971u,   61450u,   61928u,   62404u,   62878u,   63352u,   63824u,
      64294u,   64763u,   65231u,   65697u,   66162u,   66625u,   67087u,   67547u,
      68007u,   68464u,   68920u,   69375u,   69829u,   70280u,   70731u,   71180u,
      71627u,   72074u,   72518u,   72961u,   73403u,   73844u,   74282u,   74720u,
      75156u,   75590u,   76023u,   76455u,   76885u,   77314u,   77741u,   78167u,
      78591u,   79014u,   79436u,   79856u,   80274u,   80691u,   81107u,   81521u,
      81934u,   82345u,   82755u,   83163u,   83570u,   83976u,   84380u,   84783u,
      85184u,   85583u,   85982u,   86379u,   86774u,   87168u,   87561u,   87952u,
      88342u,   88730u,   89117u,   89503u,   89887u,   90269u,   90651u,   91031u,
      91409u,   91786u,   92162u,   92536u,   92909u,   93281u,   93651u,   94020u,
      94387u,   94753u,   95118u,   95481u,   95843u,   96203u,   96562u,   96920u,
      97277u,   97632u,   97986u,   98338u,   98689u,   99039u,   99387u,   99734u,
     100080u,  100425u,  100768u,  101110u,  101450u,  101789u,  102127u,  102464u,
     102799u,  103133u,  103466u,  103798u,  104128u,  104457u,  104784u,  105111u,
     105436u,  105760u,  106082u,  106404u,  106724u,  107043u,  107361u,  107677u,
     107992u,  108306u,  108619u,  108930u,  109241u,  109550u,  109858u,  110165u,
     110470u,  110774u,  111078u,  111380u,  111680u,  111980u,  112279u,  112576u,
     112872u,  113167u,  113461u,  113754u,  114045u,  114336u,  114625u,  114913u,
     115200u
};

/* =========================================================================
 * 2. Pure Freestanding String Helpers (0 libc)
 * ========================================================================= */
static uint32_t dp_app_ch(char *dst, uint32_t pos, uint32_t cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static uint32_t dp_app_str(char *dst, uint32_t pos, uint32_t cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static uint32_t dp_app_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v) {
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) return dp_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = dp_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static uint32_t dp_app_fixed1(char *dst, uint32_t pos, uint32_t cap, int32_t val_x10, int force_plus) {
    uint32_t mag;
    if (val_x10 < 0) {
        pos = dp_app_ch(dst, pos, cap, '-');
        mag = (uint32_t)(-(val_x10 + 1)) + 1u;
    } else {
        if (force_plus) pos = dp_app_ch(dst, pos, cap, '+');
        mag = (uint32_t)val_x10;
    }
    pos = dp_app_u32(dst, pos, cap, mag / 10u);
    pos = dp_app_ch(dst, pos, cap, '.');
    pos = dp_app_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

static int32_t dp_round_div_s64(int64_t num, int64_t den) {
    if (den <= 0) return 0;
    if (num >= 0) return (int32_t)((num + (den >> 1)) / den);
    return (int32_t)((num - (den >> 1)) / den);
}

/* =========================================================================
 * 3. Fixed-Point Math Primitives (isqrt, atan2, IRE, EV, pow2)
 * ========================================================================= */
uint32_t dp_isqrt_u32(uint32_t x) {
    uint32_t op = x;
    uint32_t res = 0u;
    uint32_t one = 1u << 30u;
    while (one > op) one >>= 2u;
    while (one != 0u) {
        if (op >= res + one) {
            op -= res + one;
            res = (res >> 1u) + one;
        } else {
            res >>= 1u;
        }
        one >>= 2u;
    }
    /* Round to nearest integer if remainder > res */
    if (op > res) res++;
    return res;
}

int32_t dp_atan2_deg_x10(int32_t y, int32_t x) {
    if (x == 0 && y == 0) return 0;
    uint32_t ax = (x < 0) ? ((uint32_t)(-(x + 1)) + 1u) : (uint32_t)x;
    uint32_t ay = (y < 0) ? ((uint32_t)(-(y + 1)) + 1u) : (uint32_t)y;

    uint32_t hi = (ax >= ay) ? ax : ay;
    uint32_t lo = (ax >= ay) ? ay : ax;
    /* Ratio lo/hi in Q16 [0..65536] */
    uint32_t r_q16 = (uint32_t)((((uint64_t)lo << 16u) + ((uint64_t)hi >> 1u)) / (uint64_t)hi);
    uint32_t ang_q8;
    if (r_q16 >= 65536u) {
        ang_q8 = k_dp_atan_deg10_q8[256];
    } else {
        uint32_t idx = r_q16 >> 8u;
        uint32_t rem = r_q16 & 0xFFu;
        uint32_t a0 = k_dp_atan_deg10_q8[idx];
        uint32_t a1 = k_dp_atan_deg10_q8[idx + 1u];
        ang_q8 = a0 + (((a1 - a0) * rem + 128u) >> 8u);
    }

    int32_t deg10 = (int32_t)((ang_q8 + 128u) >> 8u); /* 0..450 */
    if (ay > ax) deg10 = 900 - deg10;                 /* 450..900 */
    if (x < 0)   deg10 = 1800 - deg10;                /* 900..1800 */
    if (y < 0)   deg10 = -deg10;                      /* -1800..0 */
    return deg10;
}

uint32_t dp_y8_q8_to_ire_x10(uint32_t y_q8) {
    const uint32_t black_q8 = 16u * 256u;
    if (y_q8 <= black_q8) return 0u;
    uint32_t num = (y_q8 - black_q8) * 1000u;
    uint32_t den = 219u * 256u;
    uint32_t ire10 = (num + (den >> 1u)) / den;
    if (ire10 > 1090u) ire10 = 1090u;
    return ire10;
}

int32_t dp_y8_q8_to_ev_q16(uint32_t y_q8, dp_gamma_t curve) {
    const int32_t *lut = (curve == DP_GAMMA_REC709) ? k_dp_rec709_y8_ev_q16 : k_dp_slog3_y8_ev_q16;
    if (y_q8 >= 255u * 256u) return lut[255];
    uint32_t yi = y_q8 >> 8u;
    uint32_t yf = y_q8 & 0xFFu;
    int32_t e0 = lut[yi];
    int32_t e1 = lut[yi + 1u];
    int64_t diff = (int64_t)e1 - (int64_t)e0;
    return e0 + dp_round_div_s64(diff * (int64_t)yf, 256);
}

int32_t dp_ire_x10_to_ev_q16(uint32_t ire_x10, dp_gamma_t curve) {
    if (ire_x10 > 1090u) ire_x10 = 1090u;
    /* Exact inverse of IRE = (Y8 - 16) * 100 / 219 -> Y_q8 = 16*256 + ire_x10 * 219 * 256 / 1000 */
    uint32_t y_q8 = (16u * 256u) + ((ire_x10 * 219u * 256u + 500u) / 1000u);
    if (y_q8 > 255u * 256u) y_q8 = 255u * 256u;
    return dp_y8_q8_to_ev_q16(y_q8, curve);
}

uint32_t dp_pow2_q16(int32_t ev_q16) {
    /* Clamp exponent to [-12.0 .. +12.0] EV so Q16 output fits cleanly in uint32_t */
    if (ev_q16 <= -12 * DP_METER_Q16_ONE) return 16u;
    if (ev_q16 >=  12 * DP_METER_Q16_ONE) return 4096u * (uint32_t)DP_METER_Q16_ONE;

    /* Floor division to split ev_q16 = ip * 65536 + fp with fp in [0..65535] */
    int32_t ip;
    uint32_t fp;
    if (ev_q16 >= 0) {
        ip = ev_q16 >> 16;
        fp = (uint32_t)(ev_q16 & 0xFFFF);
    } else {
        uint32_t mag = (uint32_t)(-ev_q16);
        uint32_t f_rem = mag & 0xFFFFu;
        if (f_rem == 0u) {
            ip = -(int32_t)(mag >> 16u);
            fp = 0u;
        } else {
            ip = -(int32_t)((mag >> 16u) + 1u);
            fp = 65536u - f_rem;
        }
    }

    uint32_t idx = fp >> 8u;
    uint32_t rem = fp & 0xFFu;
    uint32_t b0 = k_dp_pow2_frac_q16[idx];
    uint32_t b1 = k_dp_pow2_frac_q16[idx + 1u];
    uint32_t base_q16 = b0 + (((b1 - b0) * rem + 128u) >> 8u);

    if (ip >= 0) {
        return base_q16 << (uint32_t)ip;
    }
    uint32_t sh = (uint32_t)(-ip);
    uint32_t rnd = 1u << (sh - 1u);
    return (base_q16 + rnd) >> sh;
}

/* =========================================================================
 * 4. 16x16 UYVY8 Patch Sampler (Exact Median & Q8 Mean)
 * ========================================================================= */
static uint32_t dp_hist_median_q8(const uint16_t hist[256], uint32_t total_samples) {
    /* Exact median of even sample count N: average of rank (N/2 - 1) and (N/2), scaled to Q8 */
    uint32_t r0 = (total_samples >> 1u) - 1u;
    uint32_t r1 = total_samples >> 1u;
    uint32_t acc = 0u;
    uint32_t v0 = 0u, v1 = 0u;
    int got0 = 0, got1 = 0;
    for (uint32_t i = 0u; i < 256u; ++i) {
        acc += (uint32_t)hist[i];
        if (!got0 && acc > r0) { v0 = i; got0 = 1; }
        if (!got1 && acc > r1) { v1 = i; got1 = 1; break; }
    }
    return (v0 + v1) * 128u; /* ((v0 + v1) / 2.0) * 256 */
}

int dp_meter_sample_uyvy_patch(
    const uint8_t *uyvy, uint32_t src_w, uint32_t src_h, uint32_t stride,
    uint32_t cx, uint32_t cy, dp_gamma_t curve, uint32_t use_median,
    dp_spot_sample_t *out)
{
    if (!uyvy || !out || src_w < DP_METER_PATCH_SIZE || src_h < DP_METER_PATCH_SIZE ||
        stride < src_w * 2u) {
        return 0;
    }

    uint32_t half = DP_METER_PATCH_SIZE / 2u;
    uint32_t x0 = (cx > half) ? (cx - half) : 0u;
    uint32_t y0 = (cy > half) ? (cy - half) : 0u;
    if (x0 + DP_METER_PATCH_SIZE > src_w) x0 = src_w - DP_METER_PATCH_SIZE;
    if (y0 + DP_METER_PATCH_SIZE > src_h) y0 = src_h - DP_METER_PATCH_SIZE;
    x0 &= ~1u; /* Align strictly to UYVY macropixel [Cb, Y0, Cr, Y1] */

    uint16_t hist_y[256];
    uint16_t hist_cb[256];
    uint16_t hist_cr[256];
    for (uint32_t i = 0u; i < 256u; ++i) {
        hist_y[i]  = 0u;
        hist_cb[i] = 0u;
        hist_cr[i] = 0u;
    }

    uint32_t sum_y = 0u, sum_cb = 0u, sum_cr = 0u;
    uint32_t peak_y = 0u, min_y = 255u;

    for (uint32_t dy = 0u; dy < DP_METER_PATCH_SIZE; ++dy) {
        const uint8_t *row = uyvy + (y0 + dy) * stride + x0 * 2u;
        for (uint32_t dx = 0u; dx < DP_METER_PATCH_SIZE; dx += 2u) {
            uint32_t cb = row[dx * 2u + 0u];
            uint32_t y0v = row[dx * 2u + 1u];
            uint32_t cr = row[dx * 2u + 2u];
            uint32_t y1v = row[dx * 2u + 3u];

            sum_y  += y0v + y1v;
            sum_cb += cb;
            sum_cr += cr;

            hist_y[y0v]++;
            hist_y[y1v]++;
            hist_cb[cb]++;
            hist_cr[cr]++;

            if (y0v > peak_y) peak_y = y0v;
            if (y1v > peak_y) peak_y = y1v;
            if (y0v < min_y)  min_y  = y0v;
            if (y1v < min_y)  min_y  = y1v;
        }
    }

    /* 256 luma samples -> sum_y IS exact mean_y_q8; 128 chroma samples -> sum*2 IS exact mean_q8 */
    uint32_t mean_y_q8    = sum_y;
    uint32_t median_y_q8  = dp_hist_median_q8(hist_y, 256u);
    uint32_t mean_cb_q8   = sum_cb << 1u;
    uint32_t mean_cr_q8   = sum_cr << 1u;
    uint32_t median_cb_q8 = dp_hist_median_q8(hist_cb, 128u);
    uint32_t median_cr_q8 = dp_hist_median_q8(hist_cr, 128u);

    uint32_t eff_y_q8 = use_median ? median_y_q8 : mean_y_q8;
    uint32_t ire_x10  = dp_y8_q8_to_ire_x10(eff_y_q8);
    uint32_t peak_ire_x10 = dp_y8_q8_to_ire_x10(peak_y << 8u);
    int32_t  ev_q16   = dp_y8_q8_to_ev_q16(eff_y_q8, curve);
    int32_t  ev_x10   = dp_round_div_s64((int64_t)ev_q16 * 10, DP_METER_Q16_ONE);

    uint32_t clip_lim = (curve == DP_GAMMA_REC709)
                      ? DP_METER_REC709_CLIP_IRE_X10
                      : DP_METER_SLOG3_CLIP_IRE_X10;

    out->valid        = 1u;
    out->curve        = (uint32_t)curve;
    out->cx           = x0 + half;
    out->cy           = y0 + half;
    out->mean_y_q8    = mean_y_q8;
    out->median_y_q8  = median_y_q8;
    out->eff_y_q8     = eff_y_q8;
    out->mean_cb_q8   = mean_cb_q8;
    out->mean_cr_q8   = mean_cr_q8;
    out->median_cb_q8 = median_cb_q8;
    out->median_cr_q8 = median_cr_q8;
    out->peak_y       = peak_y;
    out->min_y        = min_y;
    out->ire_x10      = ire_x10;
    out->ire_pct      = (ire_x10 + 5u) / 10u;
    out->ev_q16       = ev_q16;
    out->ev_x10       = ev_x10;
    out->clip         = (ire_x10 >= clip_lim || peak_ire_x10 >= clip_lim) ? 1u : 0u;
    return 1;
}

/* =========================================================================
 * 5. Dual-Spot Key-to-Fill Lighting Ratio & EV Delta Engine
 * ========================================================================= */
int dp_meter_compute_ratio(
    const dp_spot_sample_t *spot_a, const dp_spot_sample_t *spot_b,
    dp_ratio_result_t *out)
{
    if (!spot_a || !spot_b || !out || !spot_a->valid || !spot_b->valid) {
        if (out) out->valid = 0u;
        return 0;
    }

    int32_t delta_q16 = spot_a->ev_q16 - spot_b->ev_q16;
    uint32_t key_is_a = (delta_q16 >= 0) ? 1u : 0u;
    uint32_t abs_ev_q16 = (delta_q16 >= 0) ? (uint32_t)delta_q16 : (uint32_t)(-delta_q16);

    uint32_t ratio_q16  = dp_pow2_q16((int32_t)abs_ev_q16);
    uint32_t ratio_x10  = (uint32_t)(((uint64_t)ratio_q16 * 10ULL + 32768ULL) >> 16u);
    uint32_t ratio_x100 = (uint32_t)(((uint64_t)ratio_q16 * 100ULL + 32768ULL) >> 16u);
    int32_t  delta_x10  = dp_round_div_s64((int64_t)delta_q16 * 10, DP_METER_Q16_ONE);

    out->valid        = 1u;
    out->key_is_a     = key_is_a;
    out->delta_ev_q16 = delta_q16;
    out->delta_ev_x10 = delta_x10;
    out->abs_ev_q16   = abs_ev_q16;
    out->ratio_q16    = ratio_q16;
    out->ratio_x10    = ratio_x10;
    out->ratio_x100   = ratio_x100;

    /* Format crisp cinema pill string: "KEY 58% * FILL 41% * 4.0:1 (+2.0 EV)" */
    uint32_t p = 0u;
    out->hud_text[0] = '\0';
    p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "KEY ");
    p = dp_app_u32(out->hud_text, p, sizeof(out->hud_text), spot_a->ire_pct);
    p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "% * FILL ");
    p = dp_app_u32(out->hud_text, p, sizeof(out->hud_text), spot_b->ire_pct);
    p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "% * ");
    p = dp_app_fixed1(out->hud_text, p, sizeof(out->hud_text), (int32_t)ratio_x10, 0);
    p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), ":1 (");
    p = dp_app_fixed1(out->hud_text, p, sizeof(out->hud_text), delta_x10, 1);
    p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), " EV)");
    return 1;
}

/* =========================================================================
 * 6. Live 123-deg Skin-Tone & LED Green/Magenta Tint Meter
 * ========================================================================= */
void dp_meter_analyze_skin_tint(int32_t cb_q8, int32_t cr_q8, dp_skin_tint_t *out) {
    if (!out) return;
    int32_t u_q8 = cb_q8 - (128 * DP_METER_Q8_ONE);
    int32_t v_q8 = cr_q8 - (128 * DP_METER_Q8_ONE);

    /* Project onto 123-deg I-line and perpendicular 213-deg Green(+)/Magenta(-) Q-axis */
    int64_t pi_num = (int64_t)u_q8 * (int64_t)DP_SKIN_COS123_Q15 +
                     (int64_t)v_q8 * (int64_t)DP_SKIN_SIN123_Q15;
    int64_t pq_num = (int64_t)u_q8 * (int64_t)DP_SKIN_Q_COS_Q15 +
                     (int64_t)v_q8 * (int64_t)DP_SKIN_Q_SIN_Q15;

    int32_t proj_i_q8 = dp_round_div_s64(pi_num, 32768);
    int32_t proj_q_q8 = dp_round_div_s64(pq_num, 32768);

    /* Chroma saturation magnitude sqrt(u^2 + v^2) in Q8 without overflow (max |u|,|v| <= 32768) */
    uint64_t mag2 = (uint64_t)((int64_t)u_q8 * (int64_t)u_q8 + (int64_t)v_q8 * (int64_t)v_q8);
    /* Shift down by 2 if > 2^31 to stay within uint32_t isqrt cleanly */
    uint32_t sat_q8;
    if (mag2 <= 0xFFFFFFFFULL) {
        sat_q8 = dp_isqrt_u32((uint32_t)mag2);
    } else {
        sat_q8 = dp_isqrt_u32((uint32_t)(mag2 >> 2u)) << 1u;
    }

    int32_t angle_err_x10 = dp_atan2_deg_x10(proj_q_q8, proj_i_q8);
    uint32_t tint_class;
    uint32_t gm_steps = 0u;

    if (sat_q8 < DP_SKIN_LOW_SAT_Q8) {
        tint_class = (uint32_t)DP_TINT_LOW_SAT;
        angle_err_x10 = 0;
    } else if (angle_err_x10 >= -DP_SKIN_OK_TOL_DEG_X10 &&
               angle_err_x10 <=  DP_SKIN_OK_TOL_DEG_X10) {
        tint_class = (uint32_t)DP_TINT_SKIN_OK;
    } else if (angle_err_x10 > DP_SKIN_OK_TOL_DEG_X10) {
        tint_class = (uint32_t)DP_TINT_SHIFT_GREEN;
        gm_steps = ((uint32_t)angle_err_x10 + (DP_SKIN_STEP_DEG_X10 >> 1u)) / DP_SKIN_STEP_DEG_X10;
        if (gm_steps < 1u) gm_steps = 1u;
        if (gm_steps > 9u) gm_steps = 9u;
    } else {
        tint_class = (uint32_t)DP_TINT_SHIFT_MAGENTA;
        uint32_t mag_deg = (uint32_t)(-angle_err_x10);
        gm_steps = (mag_deg + (DP_SKIN_STEP_DEG_X10 >> 1u)) / DP_SKIN_STEP_DEG_X10;
        if (gm_steps < 1u) gm_steps = 1u;
        if (gm_steps > 9u) gm_steps = 9u;
    }

    out->valid         = 1u;
    out->tint_class    = tint_class;
    out->u_q8          = u_q8;
    out->v_q8          = v_q8;
    out->proj_i_q8     = proj_i_q8;
    out->proj_q_q8     = proj_q_q8;
    out->sat_q8        = sat_q8;
    out->angle_err_x10 = angle_err_x10;
    out->gm_steps      = gm_steps;

    /* Format crisp skin-tone classification string ('`' = degree glyph in HUD 5x7 font) */
    uint32_t p = 0u;
    out->hud_text[0] = '\0';
    if (tint_class == (uint32_t)DP_TINT_LOW_SAT) {
        (void)dp_app_str(out->hud_text, p, sizeof(out->hud_text), "LOW SAT (NEUTRAL)");
    } else if (tint_class == (uint32_t)DP_TINT_SKIN_OK) {
        p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "SKIN OK (");
        p = dp_app_fixed1(out->hud_text, p, sizeof(out->hud_text), angle_err_x10, 1);
        (void)dp_app_str(out->hud_text, p, sizeof(out->hud_text), "`)");
    } else if (tint_class == (uint32_t)DP_TINT_SHIFT_GREEN) {
        p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "SHIFT GREEN -> +");
        p = dp_app_u32(out->hud_text, p, sizeof(out->hud_text), gm_steps);
        (void)dp_app_ch(out->hud_text, p, sizeof(out->hud_text), 'M');
    } else {
        p = dp_app_str(out->hud_text, p, sizeof(out->hud_text), "SHIFT MAGENTA -> +");
        p = dp_app_u32(out->hud_text, p, sizeof(out->hud_text), gm_steps);
        (void)dp_app_ch(out->hud_text, p, sizeof(out->hud_text), 'G');
    }
}

int dp_meter_update_live(
    dp_meter_state_t *st,
    const uint8_t *uyvy, uint32_t src_w, uint32_t src_h, uint32_t stride,
    uint32_t use_median)
{
    if (!st || !uyvy) return 0;
    dp_gamma_t curve = (st->curve == (uint32_t)DP_GAMMA_REC709) ? DP_GAMMA_REC709 : DP_GAMMA_SLOG3;
    if (!dp_meter_sample_uyvy_patch(uyvy, src_w, src_h, stride, src_w / 2u, src_h / 2u,
                                    curve, use_median, &st->live_spot)) {
        return 0;
    }
    int32_t cb_q8 = (int32_t)(use_median ? st->live_spot.median_cb_q8 : st->live_spot.mean_cb_q8);
    int32_t cr_q8 = (int32_t)(use_median ? st->live_spot.median_cr_q8 : st->live_spot.mean_cr_q8);
    dp_meter_analyze_skin_tint(cb_q8, cr_q8, &st->skin);
    if (st->spot_a.valid && st->spot_b.valid) {
        (void)dp_meter_compute_ratio(&st->spot_a, &st->spot_b, &st->ratio);
    }
    st->valid = 1u;
    return 1;
}

static void dp_copy_spot(dp_spot_sample_t *dst, const dp_spot_sample_t *src) {
    dst->valid        = src->valid;
    dst->curve        = src->curve;
    dst->cx           = src->cx;
    dst->cy           = src->cy;
    dst->mean_y_q8    = src->mean_y_q8;
    dst->median_y_q8  = src->median_y_q8;
    dst->eff_y_q8     = src->eff_y_q8;
    dst->mean_cb_q8   = src->mean_cb_q8;
    dst->mean_cr_q8   = src->mean_cr_q8;
    dst->median_cb_q8 = src->median_cb_q8;
    dst->median_cr_q8 = src->median_cr_q8;
    dst->peak_y       = src->peak_y;
    dst->min_y        = src->min_y;
    dst->ire_x10      = src->ire_x10;
    dst->ire_pct      = src->ire_pct;
    dst->ev_q16       = src->ev_q16;
    dst->ev_x10       = src->ev_x10;
    dst->clip         = src->clip;
}

void dp_meter_lock_spot_a(dp_meter_state_t *st) {
    if (!st || !st->live_spot.valid) return;
    dp_copy_spot(&st->spot_a, &st->live_spot);
    if (st->spot_b.valid) {
        (void)dp_meter_compute_ratio(&st->spot_a, &st->spot_b, &st->ratio);
    }
}

void dp_meter_lock_spot_b(dp_meter_state_t *st) {
    if (!st || !st->live_spot.valid) return;
    dp_copy_spot(&st->spot_b, &st->live_spot);
    if (st->spot_a.valid) {
        (void)dp_meter_compute_ratio(&st->spot_a, &st->spot_b, &st->ratio);
    }
}

/* =========================================================================
 * 7. Compact 5x7 Cinema Font & Porter-Duff UNDER Safe-Zone HUD Renderer
 * ========================================================================= */
static const uint8_t k_dp_font5x7[51][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /*  0: ' ' */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /*  1: '0' */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /*  2: '1' */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /*  3: '2' */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /*  4: '3' */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /*  5: '4' */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /*  6: '5' */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /*  7: '6' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /*  8: '7' */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /*  9: '8' */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 10: '9' */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 11: 'A' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* 12: 'B' */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* 13: 'C' */
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, /* 14: 'D' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* 15: 'E' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* 16: 'F' */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, /* 17: 'G' */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 18: 'H' */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 19: 'I' */
    { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C }, /* 20: 'J' */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* 21: 'K' */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* 22: 'L' */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* 23: 'M' */
    { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* 24: 'N' */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 25: 'O' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* 26: 'P' */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* 27: 'Q' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* 28: 'R' */
    { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* 29: 'S' */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 30: 'T' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 31: 'U' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* 32: 'V' */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, /* 33: 'W' */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* 34: 'X' */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* 35: 'Y' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* 36: 'Z' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 }, /* 37: '.' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }, /* 38: ':' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 39: '/' */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 40: '-' */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, /* 41: '+' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' middle dot */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 43: '%' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 44: '!' */
    { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }, /* 45: '(' */
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, /* 46: ')' */
    { 0x06, 0x09, 0x06, 0x00, 0x00, 0x00, 0x00 }, /* 47: '`' degree sign */
    { 0x00, 0x04, 0x02, 0x1F, 0x02, 0x04, 0x00 }, /* 48: '>' right arrow */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 49: '|' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }  /* 50: '_' */
};

static uint32_t dp_glyph_idx(char ch) {
    uint8_t c = (uint8_t)ch;
    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') return 1u + (uint32_t)(c - (uint8_t)'0');
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') return 11u + (uint32_t)(c - (uint8_t)'A');
    if (c >= (uint8_t)'a' && c <= (uint8_t)'z') return 11u + (uint32_t)(c - (uint8_t)'a');
    if (c == (uint8_t)'.') return 37u;
    if (c == (uint8_t)':') return 38u;
    if (c == (uint8_t)'/') return 39u;
    if (c == (uint8_t)'-') return 40u;
    if (c == (uint8_t)'+') return 41u;
    if (c == (uint8_t)'*' || c == 0xB7u) return 42u;
    if (c == (uint8_t)'%') return 43u;
    if (c == (uint8_t)'!') return 44u;
    if (c == (uint8_t)'(') return 45u;
    if (c == (uint8_t)')') return 46u;
    if (c == (uint8_t)'`' || c == 0xB0u) return 47u;
    if (c == (uint8_t)'>') return 48u;
    if (c == (uint8_t)'|') return 49u;
    if (c == (uint8_t)'_') return 50u;
    return 0u;
}

uint16_t dp_under_rgba4444(uint16_t dst_hud, uint16_t src_px) {
    uint32_t sa = (uint32_t)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    uint32_t da = (uint32_t)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* NEVER overwrite opaque Sony HUD pixels */

    uint32_t sr = (uint32_t)((src_px >> 12u) & 0xFu);
    uint32_t sg = (uint32_t)((src_px >>  8u) & 0xFu);
    uint32_t sb = (uint32_t)((src_px >>  4u) & 0xFu);
    uint32_t dr = (uint32_t)((dst_hud >> 12u) & 0xFu);
    uint32_t dg = (uint32_t)((dst_hud >>  8u) & 0xFu);
    uint32_t db = (uint32_t)((dst_hud >>  4u) & 0xFu);

    uint32_t inv_da = 15u - da;
    uint32_t w_dst  = da * 15u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src;
    if (denom == 0u) return 0u;
    uint32_t half = denom >> 1u;

    uint32_t or4 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og4 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob4 = (db * w_dst + sb * w_src + half) / denom;
    uint32_t oa4 = (denom + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (uint16_t)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

uint32_t dp_under_abgr8888(uint32_t dst_hud, uint16_t src_px) {
    uint32_t sa4 = (uint32_t)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    uint32_t da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;

    uint32_t sr = ((uint32_t)((src_px >> 12u) & 0xFu)) * 17u;
    uint32_t sg = ((uint32_t)((src_px >>  8u) & 0xFu)) * 17u;
    uint32_t sb = ((uint32_t)((src_px >>  4u) & 0xFu)) * 17u;
    uint32_t sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;

    uint32_t dr = dst_hud & 0xFFu;
    uint32_t dg = (dst_hud >> 8u)  & 0xFFu;
    uint32_t db = (dst_hud >> 16u) & 0xFFu;
    uint32_t inv_da = 255u - da;
    uint32_t w_dst  = da * 255u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src;
    if (denom == 0u) return 0u;
    uint32_t half = denom >> 1u;

    uint32_t or8 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og8 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob8 = (db * w_dst + sb * w_src + half) / denom;
    uint32_t oa8 = (denom + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static void dp_put_px_safe(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                           int32_t x, int32_t y, uint16_t px16) {
    if (x < 0 || y < 0 || (uint32_t)x >= bw || (uint32_t)y >= bh) return;
    /* Hard safe-zone guard: 0 px overlap on Sony top bar (y < 48) and bottom bar (y >= 432) */
    uint32_t top_lim = (bh >= 460u) ? DP_METER_SAFE_Y_MIN : 24u;
    uint32_t bot_lim = (bh >= 460u) ? (DP_METER_SAFE_Y_MAX + 1u) : (bh - 24u);
    if ((uint32_t)y < top_lim || (uint32_t)y >= bot_lim) return;

    if (fmt == 1u) {
        uint16_t *p = (uint16_t *)dst + (uint32_t)y * rowpx + (uint32_t)x;
        *p = dp_under_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        uint32_t *p = (uint32_t *)dst + (uint32_t)y * rowpx + (uint32_t)x;
        *p = dp_under_abgr8888(*p, px16);
    }
}

static void dp_draw_pill(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                         uint32_t py0, uint32_t pill_h, const char *text,
                         uint16_t accent16, uint16_t glass16, uint16_t text16) {
    if (!dst || !text || text[0] == '\0') return;
    uint8_t g_idx[80];
    uint32_t ng = 0u;
    while (text[ng] != '\0' && ng < 80u) {
        g_idx[ng] = (uint8_t)dp_glyph_idx(text[ng]);
        ng++;
    }
    if (ng == 0u) return;

    uint32_t text_w = ng * 6u - 1u;
    uint32_t pad_x  = 11u;
    uint32_t pill_w = text_w + 2u * pad_x;
    if (pill_w > bw - 16u) pill_w = bw - 16u;
    uint32_t px0 = (bw - pill_w) / 2u;
    uint32_t gx0 = px0 + pad_x;
    uint32_t gy0 = py0 + (pill_h - 7u) / 2u;

    for (uint32_t dy = 0u; dy < pill_h; ++dy) {
        uint32_t y = py0 + dy;
        for (uint32_t dx = 0u; dx < pill_w; ++dx) {
            if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) continue;
            uint32_t x = px0 + dx;
            int is_border = (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u);
            uint16_t col = is_border ? accent16 : glass16;
            if (!is_border && dx <= 3u) {
                col = accent16;
            } else if (!is_border && y >= gy0 && y < gy0 + 7u && x >= gx0) {
                uint32_t rx = x - gx0;
                uint32_t gi = rx / 6u;
                uint32_t gc = rx % 6u;
                if (gi < ng && gc < 5u) {
                    if ((k_dp_font5x7[g_idx[gi]][y - gy0] & (0x10u >> gc)) != 0u) {
                        col = text16;
                    }
                }
            }
            dp_put_px_safe(dst, bw, bh, rowpx, fmt, (int32_t)x, (int32_t)y, col);
        }
    }
}

static void dp_draw_glyph_at(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                             int32_t x0, int32_t y0, char ch, uint16_t col16) {
    uint32_t gi = dp_glyph_idx(ch);
    for (uint32_t r = 0u; r < 7u; ++r) {
        uint8_t bits = k_dp_font5x7[gi][r];
        for (uint32_t c = 0u; c < 5u; ++c) {
            if ((bits & (0x10u >> c)) != 0u) {
                dp_put_px_safe(dst, bw, bh, rowpx, fmt, x0 + (int32_t)c, y0 + (int32_t)r, col16);
            }
        }
    }
}

static uint16_t dp_tint_accent_rgba4444(uint32_t tint_class) {
    if (tint_class == (uint32_t)DP_TINT_SKIN_OK)       return 0x1ECFu; /* Emerald Green */
    if (tint_class == (uint32_t)DP_TINT_SHIFT_GREEN)   return 0xAF2Fu; /* Lime-Amber Warning */
    if (tint_class == (uint32_t)DP_TINT_SHIFT_MAGENTA) return 0xF4BFu; /* Magenta Warning */
    return 0x3CEFu;                                                     /* Cool Cyan Neutral */
}

/* Compact 88x84 mini 123-deg Skin-Tone & G/M Tint Vectorscope card in upper-right safe zone */
static void dp_draw_skin_gauge(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                               const dp_skin_tint_t *sk, uint16_t accent16) {
    if (!sk || !sk->valid || bw < 480u || bh < 320u) return;
    const int32_t card_w = 88;
    const int32_t card_h = 84;
    const int32_t x0 = (int32_t)bw - card_w - 16; /* x = 536..623 on 640x480 */
    const int32_t y0 = 56;                        /* strictly >= 48 safe band */
    const int32_t cx = x0 + 44;
    const int32_t cy = y0 + 46;
    const uint16_t glass16  = 0x111Cu;
    const uint16_t gold16   = 0xFB4Fu;
    const uint16_t ring16   = 0x566Cu;
    const uint16_t gm_ax16  = 0x455Au;
    const uint16_t white16  = 0xFFFFu;

    /* Live chroma dot coordinates (scale +-56 chroma codes -> +-30 px) */
    int32_t dot_dx = (sk->u_q8 * 30) / (56 * 256);
    int32_t dot_dy = -(sk->v_q8 * 30) / (56 * 256);
    if (dot_dx < -30) dot_dx = -30;
    if (dot_dx >  30) dot_dx =  30;
    if (dot_dy < -30) dot_dy = -30;
    if (dot_dy >  30) dot_dy =  30;

    static const char hdr[4] = { '1', '2', '3', '`' };

    for (int32_t dy = 0; dy < card_h; ++dy) {
        int32_t py = y0 + dy;
        for (int32_t dx = 0; dx < card_w; ++dx) {
            if ((dy == 0 || dy == card_h - 1) && (dx == 0 || dx == card_w - 1)) continue;
            int32_t px = x0 + dx;
            int is_border = (dy == 0 || dy == card_h - 1 || dx == 0 || dx == card_w - 1);
            uint16_t col = is_border ? accent16 : glass16;

            if (!is_border) {
                int32_t rx = px - cx;
                int32_t ry = py - cy;
                int32_t r2 = rx * rx + ry * ry;

                /* Header text "123`" at top-center of card (dy = 4..10) */
                if (dy >= 4 && dy < 11 && dx >= 32 && dx < 56) {
                    uint32_t gi = (uint32_t)(dx - 32) / 6u;
                    uint32_t gc = (uint32_t)(dx - 32) % 6u;
                    if (gi < 4u && gc < 5u) {
                        uint32_t idx = dp_glyph_idx(hdr[gi]);
                        if ((k_dp_font5x7[idx][(uint32_t)(dy - 4)] & (0x10u >> gc)) != 0u) {
                            col = gold16;
                        }
                    }
                }

                /* Outer scope circle (r = 30) & inner low-sat deadzone circle (r = 6) */
                if ((r2 >= 29 * 29 && r2 <= 31 * 31) || (r2 >= 5 * 5 && r2 <= 7 * 7 && (((px + py) & 1) == 0))) {
                    col = ring16;
                }

                /* Perpendicular Green/Magenta Q-axis (dotted, 213 deg / 33 deg) */
                if (r2 <= 29 * 29 && (((px ^ py) & 1) == 0)) {
                    int32_t q_cross = rx * 54 + ry * 84;
                    if (q_cross < 0) q_cross = -q_cross;
                    if (q_cross <= 44) col = gm_ax16;
                }

                /* 123-deg Skin-Tone I-Line (upper-left quadrant: rx <= 0, ry <= 0) */
                if (rx <= 0 && ry <= 0 && r2 <= 30 * 30) {
                    int32_t i_cross = rx * 84 - ry * 54;
                    if (i_cross < 0) i_cross = -i_cross;
                    if (i_cross <= 50) col = gold16;
                }

                /* Live chroma vector pip (5x5 cross + bright white core) */
                int32_t ddx = rx - dot_dx;
                int32_t ddy = ry - dot_dy;
                if (ddx < 0) ddx = -ddx;
                if (ddy < 0) ddy = -ddy;
                if (ddx <= 1 && ddy <= 1) {
                    col = white16;
                } else if ((ddx <= 3 && ddy == 0) || (ddy <= 3 && ddx == 0)) {
                    col = accent16;
                }
            }
            dp_put_px_safe(dst, bw, bh, rowpx, fmt, px, py, col);
        }
    }

    /* Tiny crisp G (lower-left) & M (upper-right) quadrant badges inside card */
    dp_draw_glyph_at(dst, bw, bh, rowpx, fmt, x0 + 6,  y0 + 70, 'G', 0x3EFDu);
    dp_draw_glyph_at(dst, bw, bh, rowpx, fmt, x0 + 76, y0 + 16, 'M', 0xF5CFu);
}

void dp_meter_draw_hud_offbmp(
    void *dst_virt, uint32_t bmp_w, uint32_t bmp_h, uint32_t rowpx, uint32_t fmt,
    const dp_meter_state_t *st)
{
    if (!dst_virt || !st || !st->valid || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) {
        return;
    }

    uint16_t skin_accent = dp_tint_accent_rgba4444(st->skin.tint_class);
    uint16_t key_accent  = (st->live_spot.clip) ? 0xF35Fu : 0xFA2Fu; /* Crimson on clip, warm gold nominal */
    uint16_t glass16     = 0x111Cu;
    uint16_t shadow16    = 0x000Bu;
    uint16_t text16      = 0xFFFFu;

    /* 1. Center 32x32 corner-bracket spot reticle matching 16x16 PRC L1 spot box */
    int32_t cx = (int32_t)(bmp_w / 2u);
    int32_t cy = (int32_t)(bmp_h / 2u);
    int32_t rx0 = cx - 16, rx1 = cx + 15;
    int32_t ry0 = cy - 16, ry1 = cy + 15;
    const int32_t arm = 8;

    for (int32_t k = 0; k < arm; ++k) {
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry0 - 1, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry0,     key_accent);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 - 1, ry0 + k, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0,     ry0 + k, key_accent);

        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry0 - 1, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry0,     key_accent);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 + 1, ry0 + k, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1,     ry0 + k, key_accent);

        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry1 + 1, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry1,     key_accent);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 - 1, ry1 - k, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0,     ry1 - k, key_accent);

        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry1 + 1, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry1,     key_accent);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 + 1, ry1 - k, shadow16);
        dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1,     ry1 - k, key_accent);
    }
    /* Tiny 3x3 center pip */
    dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx,     cy,     text16);
    dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx - 1, cy,     key_accent);
    dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + 1, cy,     key_accent);
    dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx,     cy - 1, key_accent);
    dp_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx,     cy + 1, key_accent);

    /* 2. Optional compact 123-deg Skin-Tone & LED Tint Vectorscope Gauge (y = 56..139) */
    if (st->show_vector && st->skin.valid) {
        dp_draw_skin_gauge(dst_virt, bmp_w, bmp_h, rowpx, fmt, &st->skin, skin_accent);
    }

    /* 3. Upper Pill (y = 356..379): Dual-Spot Key/Fill Ratio OR Live Spot IRE/EV */
    char top_line[80];
    uint32_t tp = 0u;
    top_line[0] = '\0';
    tp = dp_app_str(top_line, tp, sizeof(top_line),
                    (st->curve == (uint32_t)DP_GAMMA_REC709) ? "709 * " : "SLOG3 * ");
    if (st->ratio.valid) {
        (void)dp_app_str(top_line, tp, sizeof(top_line), st->ratio.hud_text);
    } else if (st->live_spot.valid) {
        tp = dp_app_str(top_line, tp, sizeof(top_line), "SPOT ");
        tp = dp_app_u32(top_line, tp, sizeof(top_line), st->live_spot.ire_pct);
        tp = dp_app_str(top_line, tp, sizeof(top_line), "% IRE * ");
        tp = dp_app_fixed1(top_line, tp, sizeof(top_line), st->live_spot.ev_x10, 1);
        tp = dp_app_str(top_line, tp, sizeof(top_line), " EV");
        if (st->live_spot.clip) {
            (void)dp_app_str(top_line, tp, sizeof(top_line), " CLIP!");
        }
    }
    uint32_t top_py0 = (bmp_h >= 460u) ? 356u : (bmp_h - 76u);
    if (top_line[0] != '\0') {
        dp_draw_pill(dst_virt, bmp_w, bmp_h, rowpx, fmt, top_py0, 24u, top_line,
                     key_accent, glass16, text16);
    }

    /* 4. Lower Pill (y = 392..415, clean 12 px gap below upper pill, 16 px above Sony bottom bar!) */
    if (st->skin.valid) {
        char bot_line[64];
        uint32_t bp = 0u;
        bot_line[0] = '\0';
        bp = dp_app_str(bot_line, bp, sizeof(bot_line), "123` ");
        (void)dp_app_str(bot_line, bp, sizeof(bot_line), st->skin.hud_text);
        uint32_t bot_py0 = (bmp_h >= 460u) ? 392u : (bmp_h - 48u);
        dp_draw_pill(dst_virt, bmp_w, bmp_h, rowpx, fmt, bot_py0, 24u, bot_line,
                     skin_accent, glass16, text16);
    }
}
