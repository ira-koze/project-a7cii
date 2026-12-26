#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

typedef unsigned long long u64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

struct natv_bus;
static struct natv_bus *g_ps_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_ps_natv_bus_ptr)

#include "pixel_shift_block.c"

static struct natv_bus g_ps_natv_bus;

/* Synthetic Sony libstdc++ std::unordered_map & std::_Rb_tree nodes matching exact appFw.so offsets */
struct mock_map_node {
    u64 next;
    u64 sid;
    u32 typ;
    u32 bkid;
    u16 flg;
    u16 len;
    u32 pad;
    u64 shadow_ptr;
};
_Static_assert(offsetof(struct mock_map_node, sid) == 0x08u, "map sid offset");
_Static_assert(offsetof(struct mock_map_node, typ) == 0x10u, "map typ offset");
_Static_assert(offsetof(struct mock_map_node, flg) == 0x18u, "map flg offset");
_Static_assert(offsetof(struct mock_map_node, len) == 0x1au, "map len offset");

struct mock_map_hdr {
    u64 buckets;
    u64 bucket_cnt;
    u64 head;
    u64 elem_cnt;
};

struct mock_rb_node {
    u64 color;
    u64 parent;
    u64 left;
    u64 right;
    u32 bkid;
    u32 pad0;
    u32 sid;
    u32 pad1;
    u32 pad2;
    u32 pad3;
    u16 pad4;
    u8  valid;
    u8  active;
    u8  tail[28];
};
_Static_assert(offsetof(struct mock_rb_node, left)   == 0x10u, "rb left offset");
_Static_assert(offsetof(struct mock_rb_node, right)  == 0x18u, "rb right offset");
_Static_assert(offsetof(struct mock_rb_node, sid)    == 0x28u, "rb sid offset");
_Static_assert(offsetof(struct mock_rb_node, valid)  == 0x3au, "rb valid offset");
_Static_assert(offsetof(struct mock_rb_node, active) == 0x3bu, "rb active offset");

struct mock_rb_tree {
    u64 pad0;
    u64 hdr_color;
    u64 root;
    u64 leftmost;
    u64 rightmost;
    u64 count;
};

struct data g_ps_host_data;
static struct ux_toast_bus g_ux_bus;
static int g_uxmb_enabled = 0;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return g_uxmb_enabled ? &g_ux_bus : NULL;
}
static u32 g_sysmode      = 2u; /* Stills */
static u32 g_rec_stat     = 0u; /* Standby */
static u32 g_exp_mode     = 4u; /* Manual (Ver. 2.01 SID 0xf8a: 0=AUTO, 1=P, 2=A, 3=S, 4=M) */
static u32 g_shut_type    = 1u; /* Electronic Shutter (0=Mech, 1=Elec, 2='-') */
static u32 g_silent_mode  = 1u; /* Silent Off (0=On, 1=Off) */
static u32 g_file_fmt     = 0u; /* RAW (0=RAW, 1=RAW+JPG, 2=RAW+HEIF, 3=JPG, 4=HEIF) */
static u32 g_drive_mode   = 0u; /* Single Shooting */
static u32 g_flash_mode   = 2u; /* Factory default Fill-flash with NO external flash mounted! */
static u32 g_flash_stat   = 0u; /* 0=No external flash mounted, 1=External flash attached/ready */
static u32 g_ps_cur_val   = 0u; /* Live RAM [0x07E6F070] (SID 0x5db: 0=Off, 1=4-shot, 2=16-shot) */
static u32 g_ps_int4      = 0u; /* 4-Shot interval 0..8 */
static u32 g_ps_int16     = 0u; /* 16-Shot interval 0..8 */
static u32 g_ps_f76       = 0u; /* SID 0xf76 0..1 */
static int g_cave_active  = 1;  /* 0x02e90554 -> 0x01655bc0 RX cave active */
static u32 g_native_avail = 0u;
static u32 g_native_sets  = 0u;
static u32 g_native_comms = 0u;
static u32 g_sub4_comms   = 0u;
static u32 g_sub16_comms  = 0u;
static u32 g_last_n_val   = 99u;
static u32 g_last_n_alias = 0u;
static u32 g_toast_cnt    = 0u;
static char g_last_toast[64];

static struct mock_map_hdr  g_maps[2];
static struct mock_map_node g_map_nodes[2][8]; /* 5 PS sids + 3 unrelated bystander sids */
static struct mock_rb_tree  g_trees[4];
static struct mock_rb_node  g_rb_nodes[4][7];  /* 5 PS sids + 2 unrelated bystander sids */

static const u32 ALL_MAP_SIDS[8] = { 0x05dau, 0x05dbu, 0x05dcu, 0x05ddu, 0x05deu, 0x08a8u, 0x08a9u, 0x08aau };
static const u32 ALL_RB_SIDS[7]  = { 0x05dau, 0x05dbu, 0x05dcu, 0x05ddu, 0x08a8u, 0x08a9u, 0x08aau };

static void init_mock_structures(void) {
    memset(g_maps, 0, sizeof(g_maps));
    memset(g_map_nodes, 0, sizeof(g_map_nodes));
    memset(g_trees, 0, sizeof(g_trees));
    memset(g_rb_nodes, 0, sizeof(g_rb_nodes));

    for (u32 m = 0u; m < 2u; m++) {
        for (u32 i = 0u; i < 8u; i++) {
            /* Inject non-zero upper-32-bit heap padding to verify u32 key load (matches appFw.so 0x02e31e48)! */
            g_map_nodes[m][i].sid  = ((u64)(0xDEADBEE0u + i) << 32) | (u64)ALL_MAP_SIDS[i];
            g_map_nodes[m][i].typ  = 3u;
            g_map_nodes[m][i].bkid = 0x1000u + m * 0x100u + i;
            g_map_nodes[m][i].flg  = 0u;
            g_map_nodes[m][i].len  = 1u;
            g_map_nodes[m][i].next = (i + 1u < 8u) ? (u64)(uintptr_t)&g_map_nodes[m][i + 1u] : 0UL;
        }
        g_maps[m].head     = (u64)(uintptr_t)&g_map_nodes[m][0];
        g_maps[m].elem_cnt = 8u;
    }

    /* Balanced 7-node binary tree: root=3, left=1(0,2), right=5(4,6) */
    for (u32 t = 0u; t < 4u; t++) {
        for (u32 i = 0u; i < 7u; i++) {
            g_rb_nodes[t][i].bkid   = 0x2000u + t * 0x100u + i;
            g_rb_nodes[t][i].sid    = ALL_RB_SIDS[i];
            g_rb_nodes[t][i].valid  = 1u;
            g_rb_nodes[t][i].active = 1u;
        }
        g_rb_nodes[t][3].left  = (u64)(uintptr_t)&g_rb_nodes[t][1];
        g_rb_nodes[t][3].right = (u64)(uintptr_t)&g_rb_nodes[t][5];
        g_rb_nodes[t][1].left  = (u64)(uintptr_t)&g_rb_nodes[t][0];
        g_rb_nodes[t][1].right = (u64)(uintptr_t)&g_rb_nodes[t][2];
        g_rb_nodes[t][5].left  = (u64)(uintptr_t)&g_rb_nodes[t][4];
        g_rb_nodes[t][5].right = (u64)(uintptr_t)&g_rb_nodes[t][6];
        g_trees[t].root  = (u64)(uintptr_t)&g_rb_nodes[t][3];
        g_trees[t].count = 7u;
    }
}

u32  host_read_sysmode(void)       { return g_sysmode; }
u32  host_read_rec_status(void)    { return g_rec_stat; }
u32  host_read_exp_mode(void)      { return g_exp_mode; }
u32  host_read_shut_type(void)     { return g_shut_type; }
u32  host_read_silent_mode(void)   { return g_silent_mode; }
u32  host_read_file_fmt(void)      { return g_file_fmt; }
u32  host_read_drive_mode(void)    { return g_drive_mode; }
u32  host_read_flash_mode(void)    { return g_flash_mode; }
u32  host_read_flash_stat(void)    { return g_flash_stat; }
u32  host_read_ps_cur_val(void)    { return g_ps_cur_val; }
u32  host_sanitize_trinity_regs(void) {
    u32 c = 0u;
    if (g_ps_int4  > 8u) { g_ps_int4  = 0u; c++; }
    if (g_ps_int16 > 8u) { g_ps_int16 = 0u; c++; }
    if (g_ps_f76   > 1u) { g_ps_f76   = 0u; c++; }
    g_ps_host_data.sanitized_cnt += c;
    return c;
}
int  host_verify_enqueue_cave_active(void) { return g_cave_active; }
u64  host_get_map_addr(u32 idx)    { return (u64)(uintptr_t)&g_maps[idx]; }
u64  host_get_tree_addr(u32 idx)   { return (u64)(uintptr_t)&g_trees[idx]; }
u32  host_call_native_avail(u32 *rb, u32 *cv) {
    if (rb) *rb = 0x00000000u;
    if (cv) *cv = (g_last_n_val == 99u) ? 0u : g_last_n_val;
    return g_native_avail;
}
int host_call_native_set(u32 val) {
    g_native_sets++;
    g_last_n_val = val;
    return 1;
}
int host_call_native_commit(u32 alias, u32 *out_ret) {
    g_native_comms++;
    g_last_n_alias = alias;
    if (alias == PS_ALIAS_4SHOT)       g_ps_cur_val = 1u;
    else if (alias == PS_ALIAS_16SHOT) g_ps_cur_val = 2u;
    else if (alias == PS_ALIAS_OFF)    g_ps_cur_val = 0u;
    if (out_ret) *out_ret = 1u;
    return 1;
}
int host_call_native_sub4_commit(u32 sub_alias, u32 *out_ret) {
    g_sub4_comms++;
    g_ps_int4 = sub_alias - PS_SUB4_ALIAS_MIN;
    if (out_ret) *out_ret = 1u;
    return 1;
}
int host_call_native_sub16_commit(u32 sub_alias, u32 *out_ret) {
    g_sub16_comms++;
    g_ps_int16 = sub_alias - PS_SUB16_ALIAS_MIN;
    if (out_ret) *out_ret = 1u;
    return 1;
}
void host_post_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)accent; (void)dur_ms;
    g_toast_cnt++;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
}

/* Exact simulation of backup.ko:Backup_nread_multi (0x002688: cbz len[i], end_of_list)
 * invoked by read_backup_multi_save (0x02e8cb70) & read_backup_multi_mr (0x02e8cd7c) on Suspend-to-RAM resume! */
static u32 sim_backup_nread_multi(const struct mock_map_hdr *hdr) {
    u32 read_cnt = 0u;
    u64 n = hdr->head;
    while (n != 0UL) {
        const struct mock_map_node *nd = (const struct mock_map_node *)(uintptr_t)n;
        if (nd->bkid == 0u || nd->len == 0u) break; /* backup.ko 0x002684 / 0x00268c early terminator! */
        read_cnt++;
        n = nd->next;
    }
    return read_cnt;
}

int main(void) {
    /* 1. Happy path: ps_cond() verifies 0x02e90554 cave + keeps 10/10 map entries INTACT (len==1!)
     *    + neutralizes 20/20 RB-tree entries (valid=0, active=0), bystanders untouched! */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_cave_active = 1;
    assert(ps_cond() == 1u);
    assert(g_ps_host_data.neuter_ok == 1u && g_ps_host_data.neuter_err == PS_ERR_OK);
    assert(g_ps_host_data.map_zeroed == 10u && g_ps_host_data.tree_zeroed == 20u);

    /* Wave 32.3 Suspend-to-RAM Regression Guard:
     * EVERY node in BOTH Backup hash maps MUST preserve stock len == 1 so Backup_nread_multi reads 8/8! */
    for (u32 m = 0u; m < 2u; m++) {
        for (u32 i = 0u; i < 8u; i++) {
            assert(g_map_nodes[m][i].len == 1u);
        }
        assert(sim_backup_nread_multi(&g_maps[m]) == 8u);
    }
    for (u32 t = 0u; t < 4u; t++) {
        for (u32 i = 0u; i < 7u; i++) {
            u8 want = is_ps_sid(g_rb_nodes[t][i].sid) ? 0u : 1u;
            assert(g_rb_nodes[t][i].valid == want && g_rb_nodes[t][i].active == want);
        }
    }

    /* 1b. Fail-closed proof on missing/unpatched 0x02e90554 RX cave! */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_cave_active = 0;
    assert(ps_avail() == 1u);
    assert(g_ps_host_data.neuter_ok == 0u && g_ps_host_data.neuter_err == PS_ERR_PROLOGUE);
    ps_set(1u);
    assert(g_native_sets == 0u && g_ps_host_data.refused == 1u);
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == 0u && g_ps_host_data.refused == 2u);
    /* Re-arm cave -> recovers cleanly */
    g_cave_active = 1;
    assert(ps_cond() == 1u && g_ps_host_data.neuter_ok == 1u && g_ps_host_data.neuter_err == PS_ERR_OK);

    /* 2. Availability (Wave 35 Un-Grey Fix): enabled (0) in Stills (sm=2, rec=0) EVEN WHEN Sony's
     *    stock ILCE-7CM2 inhibit byte returns 1, while strictly greyed out in Movie (sm=3), Playback (sm=4), or REC! */
    g_sysmode = 2u; g_rec_stat = 0u; g_native_avail = 0u;
    assert(ps_avail() == 0u);
    g_native_avail = 1u; /* Simulate real-silicon Sony ILCE-7CM2 false inhibit lockout */
    assert(ps_avail() == 0u && g_ps_host_data.orig_avail_leaf == 1u);
    g_native_avail = 0u;
    g_sysmode = 3u;
    assert(ps_avail() == 1u);
    /* Movie mode commit refuses cleanly and hints USE STILLS MODE */
    u32 comms_mv = g_native_comms;
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == comms_mv);
    assert(strstr(g_last_toast, "USE STILLS MODE") != NULL);
    g_sysmode = 4u; assert(ps_avail() == 1u);
    g_sysmode = 2u; g_rec_stat = 1u; assert(ps_avail() == 1u);
    g_rec_stat = 0u;

    /* 3. Set & Commit delegate cleanly once neuter_ok == 1 and fire legacy fallback toasts when UXMB absent */
    g_uxmb_enabled = 0;
    ps_set(1u);
    assert(g_native_sets == 1u && g_last_n_val == 1u);
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u && g_native_comms == 1u && g_last_n_alias == PS_ALIAS_4SHOT);
    assert(strcmp(g_last_toast, "PIXEL SHIFT * 4-SHOT (0 NVRAM SAFE)") == 0);
    assert(ps_commit(PS_ALIAS_16SHOT) == 1u && g_native_comms == 2u && g_last_n_alias == PS_ALIAS_16SHOT);
    assert(strcmp(g_last_toast, "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 0);
    assert(ps_commit(PS_ALIAS_OFF) == 1u && g_native_comms == 3u && g_last_n_alias == PS_ALIAS_OFF);
    assert(strcmp(g_last_toast, "PIXEL SHIFT * OFF") == 0);

    /* 4. Fail-closed proof: if a map entry is missing -> neuter_ok == 0, ps_avail() == 1, non-Off set/commit REFUSED, Off STILL allowed! */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_map_nodes[1][5].sid = 0x9999u; /* remove 0x8a8 from MR map -> only 9/10 found! */
    u32 sets_before = g_native_sets, comms_before = g_native_comms;
    assert(ps_avail() == 1u);
    assert(g_ps_host_data.neuter_ok == 0u && g_ps_host_data.neuter_err == PS_ERR_MAP_COUNT);
    ps_set(1u);
    assert(g_native_sets == sets_before && g_ps_host_data.refused == 1u);
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == comms_before && g_ps_host_data.refused == 2u);
    assert(strstr(g_last_toast, "NVRAM Guard") != NULL);
    /* Turning OFF (0 / 992) MUST still be allowed even if guard tripped! */
    ps_set(0u);
    assert(g_native_sets == sets_before + 1u);
    assert(ps_commit(PS_ALIAS_OFF) == 1u && g_native_comms == comms_before + 1u);

    /* 4b. Fail-closed proof: if any PS hash-map node had len != 1 -> PS_ERR_MAP_BADLEN! */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_map_nodes[0][1].len = 0u;
    assert(ps_avail() == 1u && g_ps_host_data.neuter_ok == 0u && g_ps_host_data.neuter_err == PS_ERR_MAP_BADLEN);
    assert(sim_backup_nread_multi(&g_maps[0]) < 8u); /* confirms why len==0 would have broken Suspend-to-RAM! */
    g_map_nodes[0][1].len = 1u;
    assert(ps_avail() == 0u && g_ps_host_data.neuter_ok == 1u);

    /* 5. Recovery after missing entry restored (fail-closed lock was released for retry!) */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_map_nodes[1][5].sid = 0x9999u;
    assert(ps_avail() == 1u && g_ps_host_data.neuter_ok == 0u);
    g_map_nodes[1][5].sid = 0x08a8u;
    assert(ps_avail() == 0u && g_ps_host_data.neuter_ok == 1u && g_ps_host_data.map_zeroed == 10u && g_ps_host_data.tree_zeroed == 20u);

    /* 6. Fail-closed on RB-tree mismatch (only 19/20 found) */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    init_mock_structures();
    g_rb_nodes[2][4].sid = 0x7777u; /* remove 0x8a8 from tree2 -> 19/20 */
    assert(ps_avail() == 1u && g_ps_host_data.neuter_ok == 0u && g_ps_host_data.neuter_err == PS_ERR_TREE_COUNT);

    /* 7. Wave 23 UXMB v1 Toast Bus proof (16-shot, 4-shot, Off + direct ux_post_toast_bus!) */
    memset(&g_ps_host_data, 0, sizeof(g_ps_host_data));
    memset(&g_ux_bus, 0, sizeof(g_ux_bus));
    init_mock_structures();
    g_sysmode = 2u; g_rec_stat = 0u; g_native_avail = 0u;
    g_uxmb_enabled = 1;
    u32 legacy_before = g_toast_cnt;

    assert(ps_commit(PS_ALIAS_16SHOT) == 1u);
    assert(g_toast_cnt == legacy_before); /* Legacy mailbox NOT invoked when UXMB succeeded! */
    assert(g_ps_host_data.toast_sent == 1u);
    assert(g_ux_bus.magic == UXMB_MAGIC && g_ux_bus.version == UXMB_VERSION && g_ux_bus.write_seq == 1u);
    assert(g_ux_bus.slots[0].source_id == UX_SRC_PSHIFT && g_ux_bus.slots[0].prio == UX_PRIO_ACTION);
    assert(g_ux_bus.slots[0].accent == UX_ACCENT_CYAN && g_ux_bus.slots[0].dur_ms == 1500u);
    assert(g_ux_bus.slots[0].flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG));
    assert(strcmp(g_ux_bus.slots[0].text, "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 0);

    assert(ps_commit(PS_ALIAS_4SHOT) == 1u);
    assert(g_ux_bus.write_seq == 2u && g_ux_bus.slots[0].accent == UX_ACCENT_CYAN);
    assert(strcmp(g_ux_bus.slots[0].text, "PIXEL SHIFT * 4-SHOT (0 NVRAM SAFE)") == 0);

    assert(ps_commit(PS_ALIAS_OFF) == 1u);
    assert(g_ux_bus.write_seq == 3u && g_ux_bus.slots[0].accent == UX_ACCENT_SLATE);
    assert(strcmp(g_ux_bus.slots[0].text, "PIXEL SHIFT * OFF") == 0);

    /* Direct ux_post_toast_bus check */
    struct ux_toast_bus direct_bus;
    memset(&direct_bus, 0, sizeof(direct_bus));
    assert(ux_post_toast_bus(&direct_bus, UX_SRC_PSHIFT, UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u,
                             UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG,
                             "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 1);
    assert(direct_bus.magic == UXMB_MAGIC && direct_bus.write_seq == 1u);
    assert(strcmp(direct_bus.slots[0].text, "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 0);

    /* 8. Wave 38 / Wave 40 Real-Silicon Ver. 2.01 Prerequisite Guards (CP CaptureManager.cpp:2082 & appFw 0x3538160!) */
    g_uxmb_enabled = 0;
    g_sysmode = 2u; g_rec_stat = 0u; g_exp_mode = 4u; g_shut_type = 1u; g_silent_mode = 1u;
    g_file_fmt = 0u; g_drive_mode = 0u; g_flash_mode = 2u; g_flash_stat = 0u;
    g_ps_int4 = 0u; g_ps_int16 = 0u; g_ps_f76 = 0u;

    /* 8a. Mechanical shutter + Silent Mode OFF -> BLOCKED with actionable E-SHUTTER / SILENT toast! */
    g_shut_type = 0u; g_silent_mode = 1u;
    u32 c0 = g_native_comms, s0 = g_native_sets;
    ps_set(1u);
    assert(g_native_sets == s0 && (g_ps_host_data.prereq_mask & PS_PREQ_ESHUTTER));
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == c0);
    assert(strstr(g_last_toast, "SET E-SHUTTER / SILENT") != NULL);
    /* Turning OFF (992 / 0) MUST STILL SUCCEED even with Mechanical shutter! */
    ps_set(0u);
    assert(g_native_sets == s0 + 1u);
    assert(ps_commit(PS_ALIAS_OFF) == 1u && g_native_comms == c0 + 1u);
    /* Silent Mode ON (0) satisfies E-Shutter requirement even when Shutter Type == Mech (0) or Auto (2)! */
    g_silent_mode = 0u;
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u && g_native_comms == c0 + 2u && g_ps_host_data.cur_val == 1u);
    g_shut_type = 1u; g_silent_mode = 1u;

    /* 8b. JPEG-only (3) / HEIF-only (4) -> BLOCKED with SET RAW / RAW+JPG toast; RAW+HEIF (2) ALLOWED! */
    g_file_fmt = 3u; c0 = g_native_comms;
    assert(ps_commit(PS_ALIAS_16SHOT) == 0u && g_native_comms == c0 && (g_ps_host_data.prereq_mask & PS_PREQ_RAW));
    assert(strstr(g_last_toast, "SET RAW / RAW+JPG") != NULL);
    g_file_fmt = 2u; /* RAW+HEIF */
    assert(ps_commit(PS_ALIAS_16SHOT) == 1u && g_native_comms == c0 + 1u && g_ps_host_data.cur_val == 2u);
    g_file_fmt = 0u;

    /* 8c. Continuous / Bracket Drive Mode (1..12) -> BLOCKED with SET SINGLE DRIVE toast! */
    g_drive_mode = 1u; c0 = g_native_comms;
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == c0 && (g_ps_host_data.prereq_mask & PS_PREQ_SINGLE_DRIVE));
    assert(strstr(g_last_toast, "SET SINGLE DRIVE") != NULL);
    g_drive_mode = 0u;

    /* 8d. Ver. 2.01 SID 0xf8a (0x07E825F0) ExposureMode: 0=AUTO, 1=P, 2=A, 3=S, 4=M, 5+=SCN/Movie/S&Q! */
    /* Manual (4), P (1), A (2), S (3) ALL ALLOWED; AUTO (0), SCN (6), Movie (12) BLOCKED! */
    for (u32 m_ok = 1u; m_ok <= 4u; m_ok++) {
        g_exp_mode = m_ok; c0 = g_native_comms;
        assert(ps_commit(PS_ALIAS_4SHOT) == 1u && g_native_comms == c0 + 1u && g_ps_cur_val == 1u);
    }
    const u32 bad_modes[3] = { 0u /* STILL_AUTO */, 6u /* SCN */, 12u /* MOVIE_AUTO */ };
    for (u32 bi = 0u; bi < 3u; bi++) {
        g_exp_mode = bad_modes[bi]; c0 = g_native_comms;
        assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == c0 && (g_ps_host_data.prereq_mask & PS_PREQ_PASM));
        assert(strstr(g_last_toast, "SET P/A/S/M MODE") != NULL);
    }
    g_exp_mode = 4u; /* Manual (M) */

    /* 8e. Flash: ILCE-7CM2 defaults Fill-flash (2) with NO hotshoe flash (flash_stat==0) -> ALLOWED!
     * Only BLOCK when an external flash IS attached (flash_stat != 0) AND FlashMode != 0 (Flash Off)! */
    g_flash_mode = 2u; g_flash_stat = 0u; c0 = g_native_comms;
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u && g_native_comms == c0 + 1u);
    g_flash_stat = 1u; c0 = g_native_comms;
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == c0 && (g_ps_host_data.prereq_mask & PS_PREQ_FLASH_OFF));
    assert(strstr(g_last_toast, "TURN FLASH OFF") != NULL);
    g_flash_mode = 0u; /* Flash Off with hotshoe mounted -> ALLOWED! */
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u && g_native_comms == c0 + 1u);
    g_flash_mode = 2u; g_flash_stat = 0u;

    /* 8e2. Wave 40: Interval sub-row commit (4 Shots -> Shortest / 16 Shots -> 1s) ALSO arms SID 0x5db! */
    g_ps_cur_val = 0u; c0 = g_native_comms;
    assert(ps_sub4_commit(PS_SUB4_ALIAS_MIN + 1u) == 1u && g_ps_int4 == 1u && g_ps_cur_val == 1u && g_native_comms == c0 + 1u);
    assert(ps_sub16_commit(PS_SUB16_ALIAS_MIN + 2u) == 1u && g_ps_int16 == 2u && g_ps_cur_val == 2u && g_native_comms == c0 + 2u);
    assert(ps_sub4_commit(0x100u) == 0u && ps_sub16_commit(0x1AEu) == 0u);

    /* 8f. Prologue mismatch fail-closed (PS_READ_FAIL -> PS_PREQ_PROLOGUE_FAIL)! */
    g_exp_mode = PS_READ_FAIL; c0 = g_native_comms;
    assert(ps_commit(PS_ALIAS_4SHOT) == 0u && g_native_comms == c0 && (g_ps_host_data.prereq_mask & PS_PREQ_PROLOGUE_FAIL));
    assert(strstr(g_last_toast, "FW GUARD BLOCKED") != NULL);
    g_exp_mode = 4u;

    /* 8g. Invalid alias (!= 992/993/994) & invalid val (> 2) -> REFUSED (prevents 0x1b6eb2c == -1 assert abort!) */
    c0 = g_native_comms; s0 = g_native_sets;
    ps_set(3u);
    assert(g_native_sets == s0);
    assert(ps_commit(999u) == 0u && g_native_comms == c0);

    /* 8h. Out-of-range SID 0x8a8 (>8), 0x8a9 (>8), 0xf76 (>1) -> SANITIZED to 0 before native commit! */
    g_ps_int4 = 0xFFu; g_ps_int16 = 99u; g_ps_f76 = 7u;
    u32 san0 = g_ps_host_data.sanitized_cnt;
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u);
    assert(g_ps_int4 == 0u && g_ps_int16 == 0u && g_ps_f76 == 0u);
    assert(g_ps_host_data.sanitized_cnt == san0 + 3u);

    /* 9. Wave 41: NATV corner pill ("PSHIFT 4-SHOT" / "PSHIFT 16-SHOT") on parent & sub-interval commits + Off clear! */
    memset(&g_ps_natv_bus, 0, sizeof(g_ps_natv_bus));
    g_ps_natv_bus_ptr = &g_ps_natv_bus;
    g_sysmode = 2u; g_rec_stat = 0u; g_exp_mode = 4u; g_shut_type = 1u; g_silent_mode = 1u;
    g_file_fmt = 0u; g_drive_mode = 0u; g_flash_mode = 2u; g_flash_stat = 0u;
    assert(ps_commit(PS_ALIAS_4SHOT) == 1u);
    assert(g_ps_natv_bus.pills[0].seq > 0u && g_ps_natv_bus.pills[0].src_id == NATV_SRC_PSHIFT);
    assert(strcmp(g_ps_natv_bus.pills[0].text, "PSHIFT 4-SHOT") == 0);
    /* Sub-interval commit while already 4-shot re-publishes PSHIFT 4-SHOT cleanly */
    assert(ps_sub4_commit(PS_SUB4_ALIAS_MIN + 2u) == 1u);
    assert(strcmp(g_ps_natv_bus.pills[0].text, "PSHIFT 4-SHOT") == 0);
    /* Sub-interval 16-shot arms 16-shot and publishes PSHIFT 16-SHOT */
    assert(ps_sub16_commit(PS_SUB16_ALIAS_MIN + 1u) == 1u);
    assert(strcmp(g_ps_natv_bus.pills[0].text, "PSHIFT 16-SHOT") == 0);
    /* Sub-interval 16-shot while already 16-shot retains PSHIFT 16-SHOT */
    assert(ps_sub16_commit(PS_SUB16_ALIAS_MIN + 3u) == 1u);
    assert(strcmp(g_ps_natv_bus.pills[0].text, "PSHIFT 16-SHOT") == 0);
    /* Row 0 Off (alias 992) clears corner pill cleanly */
    assert(ps_commit(PS_ALIAS_OFF) == 1u);
    assert(g_ps_natv_bus.pills[0].seq == 0u && g_ps_natv_bus.card.seq == 0u);

    printf("ALL PIXEL_SHIFT v1 UNIT TESTS PASSED (ok=%u, map=%u, tree=%u, legacy_toasts=%u, uxmb_seq=%u, san=%u)!\n",
           g_ps_host_data.ok_cnt, g_ps_host_data.map_zeroed, g_ps_host_data.tree_zeroed,
           g_toast_cnt, g_ux_bus.write_seq, g_ps_host_data.sanitized_cnt);
    return 0;
}
