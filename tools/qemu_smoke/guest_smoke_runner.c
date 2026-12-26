/*
 * guest_smoke_runner.c — Layer 1 Live AArch64 Process & Callback Smoke-Test Guest
 *
 * Compiled to static AArch64 ELF (aarch64-linux-musl) and executed inside WSL2
 * Ubuntu under `unshare -Ur -m` + `chroot` + `qemu-aarch64-static`.
 *
 * Inside the ephemeral chroot:
 *   - `/proc` is bind-mounted from the real Linux kernel (`/proc/self/maps` and
 *     `/proc/self/mem` work 100% natively, including `pwrite64` to RELRO/RX pages!).
 *   - `/dev/mem` is a 20 GiB sparse file holding `av-cam.bin` at `0x401000000`
 *     and the DMM PCIe bounce buffer at `0x47e67b000`.
 *   - `/cp_ram.bin` holds the 40.8 MiB stock Ver. 2.01 Coprocessor RAM image
 *     (`[0x00108000 .. 0x02800000)`).
 *   - `/usr/lib/{appFw.so,libmpr.so,libObj.so,libsencore.so}` are mapped at their
 *     exact camera `PT_LOAD` segments with `R_AARCH64_RELATIVE` relocations and
 *     `PT_GNU_RELRO` applied, plus both `appFw.so` Red-Black trees (`0x7602f70`
 *     5,424 nodes and `0x7603030` 576 nodes) and `libObj.so` `impl`/`ops_ptr`.
 *
 * Phases executed on real AArch64 machine code:
 *   1. APPLY: Loads and executes every step's `libJit_c2_level*.so` `DT_INIT_ARRAY`
 *      constructor, asserting `"DONE"` in `/tmp_wbshd/readcheck_result.txt`, plus
 *      optional idempotent re-apply (`"NOTHING TO DO"`).
 *   2. CALLBACKS & RX CAVE HOOKS:
 *      - Installs post-8-word-prologue HAL trampolines (preserving all 8 prologue
 *        guard words in `libObj.so` and `libsencore.so`!).
 *      - Auto-discovers every patched Level 37 leaf across all 1,425 `appFw.so`
 *        `leaf_index` entries and executes `cond()`, `avail()` (Stills/Movie/Playback),
 *        `get()`, `set(i)` + `get()==i` + `commit(alias)` across all `0..nrows-1`
 *        options, returning to `initial_idx`, and verifies `0x01xxxxxx` runtime
 *        label synthesis + `libObj ops` (`is_dirty`/`preswap`) hooks.
 *      - Auto-discovers and executes all patched `appFw.so` `st_accessor` RX cave
 *        hooks and direct-ADRP getter RX cave hooks in Stills (2) and Movie (3).
 *      - Restores temporary HAL trampolines word-for-word.
 *   3. DUMP_APPFW: Snapshots post-apply `appFw.so` segments + RB-tree state for
 *      `appfw_menu_walker.py`.
 *   4. CHECK36: Runs every companion Level 36 `.so`, asserting `verdict: APPLIED`.
 *   5. PUTBACK: Runs reverse-order Put-Back `.so` constructors (38/20/17/14/6),
 *      asserting `"DONE"` and verifying clean stock restoration.
 */
#define _GNU_SOURCE
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint64_t g_appfw_base = 0ULL;
static uint64_t g_libobj_base = 0ULL;
static uint64_t g_libmpr_base = 0ULL;
static uint64_t g_sencore_base = 0ULL;

#define APPFW_BASE      g_appfw_base
#define LIBOBJ_BASE     g_libobj_base
#define LIBMPR_BASE     g_libmpr_base
#define LIBSENCORE_BASE g_sencore_base

#define CP_LO           0x00108000ULL
#define CP_HI           0x02800000ULL
#define CP_SPAN         (CP_HI - CP_LO)

#define DMM_PHYS_ADDR   0x47e67b080ULL
#define DMM_HANDLE_MAGIC 0x00001920U
#define AVCAM_PHYS_ADDR 0x401000000ULL

#define RESULT_PATH     "/tmp_wbshd/readcheck_result.txt"

/* appFw.so Ver. 2.01 offsets */
#define APPFW_DLSYM_GOT     0x5bc1c10ULL
#define APPFW_SYSMODE_VAR   0x7e5d428ULL
#define APPFW_LEAF_INDEX    0x51c1858ULL
#define APPFW_LEAF_COUNT    1425U
#define APPFW_CONT_INDEX    0x51df1c8ULL
#define APPFW_CONT_COUNT    112U
#define APPFW_RBTREE_OPT    0x7602f70ULL
#define APPFW_RBTREE_EVT    0x7603030ULL
#define APPFW_OPT_PAIRS_OFF 0x3dd2960ULL
#define APPFW_OPT_PAIRS_CNT 5424U
#define APPFW_EVT_PAIRS_OFF 0x3de02e8ULL
#define APPFW_EVT_PAIRS_CNT 576U

/* libmpr.so Ver. 2.01 offsets (Wave 12 Playback Aspect Bridge + SetDecCloseParam hook) */
#define LIBMPR_PB_BRIDGE_OFF    0x459f10ULL
#define LIBMPR_PB_BRIDGE_MAGIC  0x5042415350454354ULL
#define LIBMPR_DECCLOSE_HOOK    0x102b7cULL
#define CP_DSQ_REG              0x001157c0ULL
#define CP_PB_ASPECT_REG        0x001157d0ULL

/* libObj.so Ver. 2.01 offsets */
#define LIBOBJ_INST_OFF     0x174f78ULL
#define LIBOBJ_MKTEXT_OFF   0x12459cULL
#define LIBOBJ_IMPL_OFF     0x2ec9b8ULL
#define LIBOBJ_OPS_PTR_OFF  0x2ec900ULL
#define LIBOBJ_IS_DIRTY_OFF 0x159c28ULL
#define LIBOBJ_PRESWAP_OFF  0x159d80ULL

/* libsencore.so Ver. 2.01 offsets */
#define LIBSC_HELPER_A840   0x0a840ULL
#define LIBSC_ALLOC_OFF     0x0eda0ULL
#define LIBSC_FREE_OFF      0x0efa4ULL
#define LIBSC_CCACHE_OFF    0x13b9cULL
#define LIBSC_XFER_OFF      0x13d90ULL

static uint64_t page_dn(uint64_t v) { return v & ~0xfffULL; }
static uint64_t page_up(uint64_t v) { return (v + 0xfffULL) & ~0xfffULL; }

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static uint8_t *g_cp_ram = NULL;
static int g_devmem_fd = -1;
static uint32_t g_dmm_alloc_calls = 0;
static uint32_t g_dmm_free_calls = 0;
static uint32_t g_dma_read_calls = 0;
static uint32_t g_dma_write_calls = 0;
static uint32_t g_ccache_calls = 0;
static uint32_t g_mktext_seq = 0x100U;

/* Fake libObj structures in BSS */
static uint64_t g_fake_libobj_impl[16];
static uint64_t g_fake_libobj_table[16];
static uint64_t g_fake_libobj_ops[64];

/* ========================================================================
 * Red-Black Tree Builder (exact libstdc++ std::_Rb_tree AArch64 ABI)
 * ======================================================================== */
struct rb_node {
    uint32_t color; /* 0 = red, 1 = black */
    uint32_t pad;
    uint64_t parent;
    uint64_t left;
    uint64_t right;
    int32_t  key;
    int32_t  val;
};

struct rb_container {
    uint64_t key_comp;
    struct {
        uint32_t color;
        uint32_t pad;
        uint64_t parent; /* root */
        uint64_t left;   /* leftmost */
        uint64_t right;  /* rightmost */
    } hdr;
    uint64_t count;
};

struct kv_pair {
    int32_t key;
    int32_t val;
    uint32_t seq;
};

static struct rb_node g_opt_nodes[APPFW_OPT_PAIRS_CNT];
static struct rb_node g_evt_nodes[APPFW_EVT_PAIRS_CNT];

static int cmp_kv_pair(const void *a, const void *b) {
    const struct kv_pair *pa = (const struct kv_pair *)a;
    const struct kv_pair *pb = (const struct kv_pair *)b;
    if (pa->key < pb->key) return -1;
    if (pa->key > pb->key) return 1;
    if (pa->seq < pb->seq) return -1;
    if (pa->seq > pb->seq) return 1;
    return 0;
}

static uint64_t build_balanced_subtree(
    const struct kv_pair *arr, int lo, int hi, int depth, int max_black_depth,
    struct rb_node *pool, uint32_t *alloc_idx, uint64_t parent_va)
{
    if (lo > hi) return 0ULL;
    int mid = lo + (hi - lo) / 2;
    uint32_t idx = (*alloc_idx)++;
    struct rb_node *n = &pool[idx];
    uint64_t self_va = (uint64_t)(uintptr_t)n;
    n->color = (depth >= max_black_depth) ? 0U : 1U; /* deepest incomplete level red, upper levels black */
    n->pad = 0U;
    n->parent = parent_va;
    n->key = arr[mid].key;
    n->val = arr[mid].val;
    n->left = build_balanced_subtree(arr, lo, mid - 1, depth + 1, max_black_depth, pool, alloc_idx, self_va);
    n->right = build_balanced_subtree(arr, mid + 1, hi, depth + 1, max_black_depth, pool, alloc_idx, self_va);
    return self_va;
}

/* Note: for std::multimap with duplicate keys, pb_tree traverses left iff target_key < node->key,
 * and right iff target_key >= node->key! So in a BST with duplicate keys, any equal key in the
 * LEFT subtree would violate (left_key < node_key). Therefore, when building from sorted pairs,
 * if arr[mid].key == arr[mid-1].key, we move `mid` left to the FIRST occurrence of that key so
 * equal keys ALWAYS sit in the RIGHT subtree (`>=`)! */
static uint64_t build_multimap_subtree(
    const struct kv_pair *arr, int lo, int hi, int depth, int max_black_depth,
    struct rb_node *pool, uint32_t *alloc_idx, uint64_t parent_va)
{
    if (lo > hi) return 0ULL;
    int mid = lo + (hi - lo) / 2;
    while (mid > lo && arr[mid - 1].key == arr[mid].key) {
        mid--;
    }
    uint32_t idx = (*alloc_idx)++;
    struct rb_node *n = &pool[idx];
    uint64_t self_va = (uint64_t)(uintptr_t)n;
    n->color = (depth >= max_black_depth) ? 0U : 1U;
    n->pad = 0U;
    n->parent = parent_va;
    n->key = arr[mid].key;
    n->val = arr[mid].val;
    n->left = build_multimap_subtree(arr, lo, mid - 1, depth + 1, max_black_depth, pool, alloc_idx, self_va);
    n->right = build_multimap_subtree(arr, mid + 1, hi, depth + 1, max_black_depth, pool, alloc_idx, self_va);
    return self_va;
}

static void init_appfw_rbtree(uint64_t container_va, uint64_t pairs_va, uint32_t count,
                              struct rb_node *pool, int unique_keys)
{
    struct kv_pair *tmp = (struct kv_pair *)malloc(sizeof(struct kv_pair) * count);
    if (!tmp) {
        fprintf(stderr, "FATAL: malloc kv_pair failed\n");
        exit(2);
    }
    const int32_t *raw = (const int32_t *)(uintptr_t)pairs_va;
    for (uint32_t i = 0; i < count; i++) {
        tmp[i].key = raw[2U * i];
        tmp[i].val = raw[2U * i + 1U];
        tmp[i].seq = i;
    }
    qsort(tmp, count, sizeof(struct kv_pair), cmp_kv_pair);
    uint32_t final_cnt = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (unique_keys && final_cnt > 0 && tmp[final_cnt - 1U].key == tmp[i].key) {
            continue;
        }
        tmp[final_cnt++] = tmp[i];
    }

    int max_bdepth = 0;
    for (uint32_t n = final_cnt; n > 1U; n >>= 1U) max_bdepth++;

    struct rb_container *c = (struct rb_container *)(uintptr_t)container_va;
    memset(c, 0, sizeof(*c));
    memset(pool, 0, sizeof(struct rb_node) * count);
    uint64_t hdr_va = (uint64_t)(uintptr_t)&c->hdr;
    uint32_t alloc_idx = 0;
    uint64_t root = unique_keys
        ? build_balanced_subtree(tmp, 0, (int)final_cnt - 1, 0, max_bdepth, pool, &alloc_idx, hdr_va)
        : build_multimap_subtree(tmp, 0, (int)final_cnt - 1, 0, max_bdepth, pool, &alloc_idx, hdr_va);

    uint64_t leftmost = root;
    while (leftmost && ((struct rb_node *)(uintptr_t)leftmost)->left)
        leftmost = ((struct rb_node *)(uintptr_t)leftmost)->left;
    uint64_t rightmost = root;
    while (rightmost && ((struct rb_node *)(uintptr_t)rightmost)->right)
        rightmost = ((struct rb_node *)(uintptr_t)rightmost)->right;

    c->hdr.color = 0U;
    c->hdr.parent = root;
    c->hdr.left = leftmost ? leftmost : hdr_va;
    c->hdr.right = rightmost ? rightmost : hdr_va;
    c->count = final_cnt;
    free(tmp);
}

/* ========================================================================
 * Guest HAL Implementations (DMM, PCIe CP DMA, libObj mktext, dlsym)
 * ======================================================================== */
uint64_t guest_dmm_alloc(uint32_t size, uint32_t *handle_out) {
    (void)size;
    g_dmm_alloc_calls++;
    if (handle_out) *handle_out = DMM_HANDLE_MAGIC;
    return DMM_PHYS_ADDR;
}

uint64_t guest_dmm_free(uint32_t handle) {
    (void)handle;
    g_dmm_free_calls++;
    return 0ULL;
}

int guest_sen_ccache(int dir, uint64_t addr, uint32_t size) {
    (void)dir;
    if (addr < CP_LO || addr + size > CP_HI) return -1;
    g_ccache_calls++;
    return 0;
}

uint32_t guest_sen_dma_transfer(uint32_t dir, uint64_t src, uint64_t dst, uint32_t size) {
    if (size == 0 || (size & 63U) != 0 || size > 65536U) return 1U;
    if (dir == 0U) {
        /* CP (src) -> Main DRAM bounce buffer (dst in /dev/mem) */
        if ((src & 63ULL) != 0 || src < CP_LO || src + size > CP_HI) return 2U;
        ssize_t w = pwrite(g_devmem_fd, g_cp_ram + (src - CP_LO), size, (off_t)dst);
        if (w != (ssize_t)size) return 3U;
        g_dma_read_calls++;
        return 0U;
    } else if (dir == 1U) {
        /* Main DRAM bounce buffer (src in /dev/mem) -> CP (dst) */
        if ((dst & 63ULL) != 0 || dst < CP_LO || dst + size > CP_HI) return 4U;
        uint8_t tmp[4096];
        uint32_t off = 0U;
        while (off < size) {
            uint32_t chunk = (size - off > sizeof(tmp)) ? (uint32_t)sizeof(tmp) : (size - off);
            ssize_t r = pread(g_devmem_fd, tmp, chunk, (off_t)(src + off));
            if (r != (ssize_t)chunk) return 5U;
            memcpy(g_cp_ram + (dst - CP_LO) + off, tmp, chunk);
            off += chunk;
        }
        g_dma_write_calls++;
        return 0U;
    }
    return 6U;
}

static volatile size_t g_mktext_last_len = 0U;

int guest_hal_mktext(void *table, const char *text, uint64_t *rec_ptr) {
    if (table != (void *)g_fake_libobj_table) {
        fprintf(stderr,
                "FATAL: guest_hal_mktext (0x12459C) rejected invalid table pointer %p "
                "(expected %p = *(LIBOBJ_IMPL + 0x20); ResourceManagerImpl*=%p)!\n",
                table, (void *)g_fake_libobj_table, (void *)g_fake_libobj_impl);
        fflush(stderr);
        exit(3);
    }
    uintptr_t text_addr = (uintptr_t)text;
    if (text_addr < 0x10000ULL) {
        fprintf(stderr,
                "FATAL: guest_hal_mktext (0x12459C) rejected unrelocated/low text pointer 0x%lx (< 0x10000)!\n",
                (unsigned long)text_addr);
        fflush(stderr);
        exit(3);
    }
    /* Dereference text via strlen() exactly like real libObj.so mktext (0x12459C)
     * so any unrelocated offset (e.g. 0x1f32) or unmapped pointer fails smoke immediately! */
    size_t slen = strlen(text);
    g_mktext_last_len = slen;
    if (slen > 256U) {
        fprintf(stderr,
                "FATAL: guest_hal_mktext (0x12459C) rejected absurd text length=%zu (ptr=0x%lx)!\n",
                slen, (unsigned long)text_addr);
        fflush(stderr);
        exit(3);
    }
    uint32_t id = 0x01000000U | (++g_mktext_seq & 0x00ffffffU);
    if (rec_ptr) {
        rec_ptr[0] = (uint64_t)text_addr;
        rec_ptr[1] = id;
    }
    return (int)id;
}

static void *guest_mock_dlsym(void *handle, const char *name) {
    (void)handle;
    if (!name) return NULL;
    if (strcmp(name, "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv") == 0)
        return (void *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_INST_OFF);
    if (strcmp(name, "_Z9dmm_allocjPj") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_ALLOC_OFF);
    if (strcmp(name, "_Z8dmm_freej") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_FREE_OFF);
    if (strcmp(name, "sen_dma_transfer") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_XFER_OFF);
    if (strcmp(name, "_Z20sen_control_cache_cpimj") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_CCACHE_OFF);
    return NULL;
}

/* Post-8-word-prologue (+0x20) naked assembly stubs preserving exact stack frames */
extern void stub_libobj_mktext(void);
extern void stub_sc_alloc(void);
extern void stub_sc_free(void);
extern void stub_sc_ccache(void);
extern void stub_sc_xfer(void);

__asm__(
    ".text\n"
    ".global stub_libobj_mktext\n"
    ".type stub_libobj_mktext, %function\n"
    "stub_libobj_mktext:\n"
    "  mov x0, x20\n"
    "  mov x1, x21\n"
    "  mov x2, x22\n"
    "  bl guest_hal_mktext\n"
    "  ldp x19, x20, [sp, #0x10]\n"
    "  ldp x21, x22, [sp, #0x20]\n"
    "  ldp x29, x30, [sp], #0x50\n"
    "  ret\n"

    ".global stub_sc_alloc\n"
    ".type stub_sc_alloc, %function\n"
    "stub_sc_alloc:\n"
    "  mov w0, w19\n"
    "  mov x1, x22\n"
    "  bl guest_dmm_alloc\n"
    "  ldp x19, x20, [sp, #0x10]\n"
    "  ldp x21, x22, [sp, #0x20]\n"
    "  ldp x29, x30, [sp], #0x80\n"
    "  ret\n"

    ".global stub_sc_free\n"
    ".type stub_sc_free, %function\n"
    "stub_sc_free:\n"
    "  mov w0, w19\n"
    "  bl guest_dmm_free\n"
    "  ldr x19, [sp, #0x10]\n"
    "  ldp x29, x30, [sp], #0x40\n"
    "  ret\n"

    ".global stub_sc_ccache\n"
    ".type stub_sc_ccache, %function\n"
    "stub_sc_ccache:\n"
    "  mov w0, w22\n"
    "  mov x1, x21\n"
    "  bl guest_sen_ccache\n"
    "  ldp x21, x22, [sp, #0x20]\n"
    "  ldp x29, x30, [sp], #0x40\n"
    "  ret\n"

    ".global stub_sc_xfer\n"
    ".type stub_sc_xfer, %function\n"
    "stub_sc_xfer:\n"
    "  mov x1, x25\n"
    "  bl guest_sen_dma_transfer\n"
    "  ldp x19, x20, [sp, #0x10]\n"
    "  ldp x21, x22, [sp, #0x20]\n"
    "  ldr x25, [sp, #0x40]\n"
    "  ldp x29, x30, [sp], #0xa0\n"
    "  ret\n"
);

/* ========================================================================
 * Temporary Callback-Window HAL Patching (via /proc/self/mem, 100% Reversible)
 * ======================================================================== */
struct saved_patch {
    uint64_t va;
    uint32_t len;
    uint8_t  orig[16];
};

static struct saved_patch g_hal_patches[32];
static uint32_t g_num_hal_patches = 0;

static void pmem_write_exact(int pm_fd, uint64_t va, const void *src, size_t n) {
    if (pwrite(pm_fd, src, n, (off_t)va) != (ssize_t)n) {
        fprintf(stderr, "FATAL: pwrite(/proc/self/mem, %#llx, %zu) failed: %s\n",
                (unsigned long long)va, n, strerror(errno));
        exit(2);
    }
    __builtin___clear_cache((char *)(uintptr_t)va, (char *)(uintptr_t)(va + n));
}

static void add_hal_patch(int pm_fd, uint64_t va, const void *repl, uint32_t len) {
    if (g_num_hal_patches >= 32U || len > 16U) {
        fprintf(stderr, "FATAL: hal patch overflow\n");
        exit(2);
    }
    struct saved_patch *sp = &g_hal_patches[g_num_hal_patches++];
    sp->va = va;
    sp->len = len;
    memcpy(sp->orig, (const void *)(uintptr_t)va, len);
    pmem_write_exact(pm_fd, va, repl, len);
}

static void add_hal_abs_jump(int pm_fd, uint64_t va, void (*target)(void)) {
    uint32_t seq[4];
    uint64_t fn = (uint64_t)(uintptr_t)target;
    seq[0] = 0x58000050U; /* ldr x16, #8 */
    seq[1] = 0xd61f0200U; /* br  x16     */
    seq[2] = (uint32_t)(fn & 0xffffffffULL);
    seq[3] = (uint32_t)(fn >> 32U);
    add_hal_patch(pm_fd, va, seq, 16U);
}

static void install_callback_hal_trampolines(void) {
    int pm_fd = open("/proc/self/mem", O_RDWR);
    if (pm_fd < 0) {
        fprintf(stderr, "FATAL: open /proc/self/mem failed\n");
        exit(2);
    }
    g_num_hal_patches = 0;

    static const uint32_t insn_ret = 0xd65f03c0U;
    static const uint32_t insn_mov0_ret[2] = { 0x52800000U, 0xd65f03c0U };
    static const uint32_t insn_mov1_ret[2] = { 0x52800020U, 0xd65f03c0U };

    /* 1. appFw.so VDF layout subcalls & dsqmenu stock getter lock/unlock subcalls */
    add_hal_patch(pm_fd, APPFW_BASE + 0x3683324ULL, insn_mov0_ret, 8U);
    add_hal_patch(pm_fd, APPFW_BASE + 0x34f132cULL, insn_mov0_ret, 8U);
    add_hal_patch(pm_fd, APPFW_BASE + 0x36833e4ULL, insn_mov0_ret, 8U);
    add_hal_patch(pm_fd, APPFW_BASE + 0x2e06cc0ULL, &insn_ret, 4U);
    add_hal_patch(pm_fd, APPFW_BASE + 0x2e068ccULL, &insn_ret, 4U);

    /* 2. libObj.so mktext (+0x20 preserves 8-word G_MKTEXT[0..7]!) + stock is_dirty/preswap */
    add_hal_abs_jump(pm_fd, LIBOBJ_BASE + LIBOBJ_MKTEXT_OFF + 0x20ULL, stub_libobj_mktext);
    add_hal_patch(pm_fd, LIBOBJ_BASE + LIBOBJ_IS_DIRTY_OFF, insn_mov0_ret, 8U);
    add_hal_patch(pm_fd, LIBOBJ_BASE + LIBOBJ_PRESWAP_OFF, &insn_ret, 4U);

    /* 3. libsencore.so (+0x20 preserves all 8-word guards G_SC_* / G_DMM_* / G_DMA_XFER!) */
    add_hal_patch(pm_fd, LIBSENCORE_BASE + LIBSC_HELPER_A840, insn_mov1_ret, 8U);
    add_hal_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_ALLOC_OFF + 0x20ULL, stub_sc_alloc);
    add_hal_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_FREE_OFF + 0x20ULL, stub_sc_free);
    add_hal_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_CCACHE_OFF + 0x20ULL, stub_sc_ccache);
    add_hal_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_XFER_OFF + 0x20ULL, stub_sc_xfer);

    close(pm_fd);
}

static void restore_callback_hal_trampolines(void) {
    int pm_fd = open("/proc/self/mem", O_RDWR);
    if (pm_fd < 0) {
        fprintf(stderr, "FATAL: open /proc/self/mem failed\n");
        exit(2);
    }
    while (g_num_hal_patches > 0U) {
        const struct saved_patch *sp = &g_hal_patches[--g_num_hal_patches];
        pmem_write_exact(pm_fd, sp->va, sp->orig, sp->len);
    }
    close(pm_fd);
}

/* ========================================================================
 * Exact Camera ELF64 Loader (maps real files so /proc/self/maps is authentic)
 * ======================================================================== */
struct cam_lib {
    const char *path;
    uint64_t    base;
    uint64_t    load0_filesz;
    uint64_t    load1_vaddr;
    uint64_t    load1_filesz;
    uint64_t    load1_memsz;
    uint64_t    relro_vaddr;
    uint64_t    relro_memsz;
};

static void map_camera_elf(struct cam_lib *lib) {
    int fd = open(lib->path, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "FATAL: open(%s) failed: %s\n", lib->path, strerror(errno));
        exit(2);
    }
    Elf64_Ehdr eh;
    if (pread(fd, &eh, sizeof(eh), 0) != (ssize_t)sizeof(eh) ||
        memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0) {
        fprintf(stderr, "FATAL: invalid ELF %s\n", lib->path);
        exit(2);
    }
    Elf64_Phdr phs[32];
    if (eh.e_phnum > 32 ||
        pread(fd, phs, sizeof(Elf64_Phdr) * eh.e_phnum, (off_t)eh.e_phoff) !=
            (ssize_t)(sizeof(Elf64_Phdr) * eh.e_phnum)) {
        fprintf(stderr, "FATAL: read phdrs failed %s\n", lib->path);
        exit(2);
    }

    int n_load = 0;
    Elf64_Phdr dyn_ph;
    int has_dyn = 0, has_relro = 0;
    Elf64_Phdr relro_ph;
    memset(&dyn_ph, 0, sizeof(dyn_ph));
    memset(&relro_ph, 0, sizeof(relro_ph));

    uint64_t max_mend = 0;
    for (uint16_t i = 0; i < eh.e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            uint64_t end = page_up(phs[i].p_vaddr + phs[i].p_memsz);
            if (end > max_mend) max_mend = end;
        }
    }
    void *reserved = mmap(NULL, max_mend, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserved == MAP_FAILED) {
        fprintf(stderr, "FATAL: reserve %s (%#llx) failed: %s\n",
                lib->path, (unsigned long long)max_mend, strerror(errno));
        exit(2);
    }
    lib->base = (uint64_t)(uintptr_t)reserved;

    for (uint16_t i = 0; i < eh.e_phnum; i++) {
        const Elf64_Phdr *p = &phs[i];
        if (p->p_type == PT_LOAD) {
            if (n_load == 0) {
                uint64_t len = page_up(p->p_filesz);
                void *m = mmap((void *)(uintptr_t)lib->base, len, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_FIXED, fd, 0);
                if (m == MAP_FAILED) {
                    fprintf(stderr, "FATAL: mmap LOAD0 %s failed: %s\n", lib->path, strerror(errno));
                    exit(2);
                }
                lib->load0_filesz = p->p_filesz;
            } else if (n_load == 1) {
                uint64_t v_lo = page_dn(p->p_vaddr);
                uint64_t f_lo = page_dn(p->p_offset);
                uint64_t v_fend = p->p_vaddr + p->p_filesz;
                uint64_t v_fpage = page_up(v_fend);
                uint64_t v_mend = page_up(p->p_vaddr + p->p_memsz);
                void *m = mmap((void *)(uintptr_t)(lib->base + v_lo), v_fpage - v_lo,
                               PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, (off_t)f_lo);
                if (m == MAP_FAILED) {
                    fprintf(stderr, "FATAL: mmap LOAD1 %s failed: %s\n", lib->path, strerror(errno));
                    exit(2);
                }
                if (v_fpage > v_fend) {
                    memset((void *)(uintptr_t)(lib->base + v_fend), 0, v_fpage - v_fend);
                }
                if (v_mend > v_fpage) {
                    void *mb = mmap((void *)(uintptr_t)(lib->base + v_fpage), v_mend - v_fpage,
                                    PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
                    if (mb == MAP_FAILED) {
                        fprintf(stderr, "FATAL: mmap BSS %s failed: %s\n", lib->path, strerror(errno));
                        exit(2);
                    }
                }
                lib->load1_vaddr = p->p_vaddr;
                lib->load1_filesz = p->p_filesz;
                lib->load1_memsz = p->p_memsz;
            }
            n_load++;
        } else if (p->p_type == PT_DYNAMIC) {
            dyn_ph = *p;
            has_dyn = 1;
        } else if (p->p_type == PT_GNU_RELRO) {
            relro_ph = *p;
            has_relro = 1;
        }
    }
    close(fd);

    /* Apply R_AARCH64_RELATIVE relocations before freezing RELRO */
    if (has_dyn) {
        const Elf64_Dyn *dyn = (const Elf64_Dyn *)(uintptr_t)(lib->base + dyn_ph.p_vaddr);
        uint64_t rela_va = 0, rela_sz = 0;
        for (size_t i = 0; dyn[i].d_tag != DT_NULL; i++) {
            if (dyn[i].d_tag == DT_RELA) rela_va = dyn[i].d_un.d_ptr;
            else if (dyn[i].d_tag == DT_RELASZ) rela_sz = dyn[i].d_un.d_val;
        }
        if (rela_va && rela_sz) {
            const Elf64_Rela *r = (const Elf64_Rela *)(uintptr_t)(lib->base + rela_va);
            size_t cnt = rela_sz / sizeof(Elf64_Rela);
            for (size_t i = 0; i < cnt; i++) {
                if (ELF64_R_TYPE(r[i].r_info) == R_AARCH64_RELATIVE) {
                    uint64_t *slot = (uint64_t *)(uintptr_t)(lib->base + r[i].r_offset);
                    *slot = lib->base + (uint64_t)r[i].r_addend;
                }
            }
        }
    }

    if (lib->load0_filesz) {
        uint64_t len0 = page_up(lib->load0_filesz);
        if (mprotect((void *)(uintptr_t)lib->base, len0, PROT_READ | PROT_EXEC) != 0) {
            fprintf(stderr, "FATAL: mprotect LOAD0 RX %s failed: %s\n", lib->path, strerror(errno));
            exit(2);
        }
        __builtin___clear_cache((char *)(uintptr_t)lib->base, (char *)(uintptr_t)(lib->base + len0));
    }

    if (has_relro) {
        uint64_t r_lo = page_dn(relro_ph.p_vaddr);
        uint64_t r_hi = page_up(relro_ph.p_vaddr + relro_ph.p_memsz);
        if (mprotect((void *)(uintptr_t)(lib->base + r_lo), r_hi - r_lo, PROT_READ) != 0) {
            fprintf(stderr, "FATAL: mprotect RELRO %s failed: %s\n", lib->path, strerror(errno));
            exit(2);
        }
        lib->relro_vaddr = r_lo;
        lib->relro_memsz = r_hi - r_lo;
    }
}

/* ========================================================================
 * Freestanding libJit.so Loader & DT_INIT_ARRAY Executor
 * ======================================================================== */
static uint64_t resolve_jit_import(const char *name) {
    if (strcmp(name, "_Z9dmm_allocjPj") == 0)
        return (uint64_t)(uintptr_t)&guest_dmm_alloc;
    if (strcmp(name, "_Z8dmm_freej") == 0)
        return (uint64_t)(uintptr_t)&guest_dmm_free;
    if (strcmp(name, "sen_dma_transfer") == 0)
        return (uint64_t)(uintptr_t)&guest_sen_dma_transfer;
    if (strcmp(name, "_Z20sen_control_cache_cpimj") == 0)
        return (uint64_t)(uintptr_t)&guest_sen_ccache;
    void *p = guest_mock_dlsym(NULL, name);
    if (p) return (uint64_t)(uintptr_t)p;
    fprintf(stderr, "FATAL: unresolved libJit.so import: %s\n", name);
    exit(2);
}

static int run_libjit_so(const char *so_path, char *result_buf, size_t result_cap, double *out_ms) {
    unlink(RESULT_PATH);
    int fd = open(so_path, O_RDONLY);
    if (fd < 0) {
        snprintf(result_buf, result_cap, "OPEN_FAILED: %s", strerror(errno));
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) {
        close(fd);
        snprintf(result_buf, result_cap, "STAT_FAILED");
        return -1;
    }
    uint8_t *file_img = (uint8_t *)malloc((size_t)st.st_size);
    if (!file_img || read(fd, file_img, (size_t)st.st_size) != st.st_size) {
        close(fd);
        free(file_img);
        snprintf(result_buf, result_cap, "READ_FAILED");
        return -1;
    }
    close(fd);

    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)file_img;
    const Elf64_Phdr *phs = (const Elf64_Phdr *)(file_img + eh->e_phoff);
    uint64_t max_end = 0;
    const Elf64_Phdr *dyn_ph = NULL;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            uint64_t end = page_up(phs[i].p_vaddr + phs[i].p_memsz);
            if (end > max_end) max_end = end;
        } else if (phs[i].p_type == PT_DYNAMIC) {
            dyn_ph = &phs[i];
        }
    }
    if (!max_end || !dyn_ph) {
        free(file_img);
        snprintf(result_buf, result_cap, "BAD_PHDRS");
        return -1;
    }

    uint8_t *base = (uint8_t *)mmap(NULL, max_end, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        free(file_img);
        snprintf(result_buf, result_cap, "MMAP_FAILED");
        return -1;
    }
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD && phs[i].p_filesz > 0) {
            memcpy(base + phs[i].p_vaddr, file_img + phs[i].p_offset, phs[i].p_filesz);
        }
    }

    const Elf64_Dyn *dyn = (const Elf64_Dyn *)(base + dyn_ph->p_vaddr);
    uint64_t rela_off = 0, rela_sz = 0, jmprel_off = 0, jmprel_sz = 0;
    uint64_t symtab_off = 0, strtab_off = 0;
    uint64_t init_fn_off = 0, init_arr_off = 0, init_arr_sz = 0;
    for (size_t i = 0; dyn[i].d_tag != DT_NULL; i++) {
        switch (dyn[i].d_tag) {
            case DT_RELA:         rela_off = dyn[i].d_un.d_ptr; break;
            case DT_RELASZ:       rela_sz = dyn[i].d_un.d_val; break;
            case DT_JMPREL:       jmprel_off = dyn[i].d_un.d_ptr; break;
            case DT_PLTRELSZ:     jmprel_sz = dyn[i].d_un.d_val; break;
            case DT_SYMTAB:       symtab_off = dyn[i].d_un.d_ptr; break;
            case DT_STRTAB:       strtab_off = dyn[i].d_un.d_ptr; break;
            case DT_INIT:         init_fn_off = dyn[i].d_un.d_ptr; break;
            case DT_INIT_ARRAY:   init_arr_off = dyn[i].d_un.d_ptr; break;
            case DT_INIT_ARRAYSZ: init_arr_sz = dyn[i].d_un.d_val; break;
            default: break;
        }
    }

    const Elf64_Sym *syms = symtab_off ? (const Elf64_Sym *)(base + symtab_off) : NULL;
    const char *strs = strtab_off ? (const char *)(base + strtab_off) : NULL;

    for (int pass = 0; pass < 2; pass++) {
        uint64_t roff = (pass == 0) ? rela_off : jmprel_off;
        uint64_t rsz  = (pass == 0) ? rela_sz  : jmprel_sz;
        if (!roff || !rsz) continue;
        const Elf64_Rela *rel = (const Elf64_Rela *)(base + roff);
        size_t cnt = rsz / sizeof(Elf64_Rela);
        for (size_t i = 0; i < cnt; i++) {
            uint32_t type = ELF64_R_TYPE(rel[i].r_info);
            uint32_t sidx = ELF64_R_SYM(rel[i].r_info);
            uint64_t *slot = (uint64_t *)(base + rel[i].r_offset);
            if (type == R_AARCH64_RELATIVE) {
                *slot = (uint64_t)(uintptr_t)base + (uint64_t)rel[i].r_addend;
            } else if (type == R_AARCH64_JUMP_SLOT || type == R_AARCH64_GLOB_DAT || type == R_AARCH64_ABS64) {
                uint64_t target = 0;
                if (syms && sidx != 0) {
                    if (syms[sidx].st_shndx != SHN_UNDEF) {
                        target = (uint64_t)(uintptr_t)base + syms[sidx].st_value;
                    } else if (strs) {
                        target = resolve_jit_import(strs + syms[sidx].st_name);
                    }
                }
                *slot = target + (uint64_t)rel[i].r_addend;
            }
        }
    }

    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            uint64_t lo = page_dn(phs[i].p_vaddr);
            uint64_t hi = page_up(phs[i].p_vaddr + phs[i].p_memsz);
            int prot = 0;
            if (phs[i].p_flags & PF_R) prot |= PROT_READ;
            if (phs[i].p_flags & PF_W) prot |= PROT_WRITE;
            if (phs[i].p_flags & PF_X) prot |= PROT_EXEC;
            mprotect(base + lo, hi - lo, prot);
        }
    }
    __builtin___clear_cache((char *)base, (char *)(base + max_end));
    free(file_img);

    double t0 = now_ms();
    if (init_fn_off) {
        void (*fn)(void) = (void (*)(void))(uintptr_t)(base + init_fn_off);
        fn();
    }
    if (init_arr_off && init_arr_sz) {
        void (**arr)(void) = (void (**)(void))(uintptr_t)(base + init_arr_off);
        size_t cnt = init_arr_sz / sizeof(void *);
        for (size_t i = 0; i < cnt; i++) {
            if (arr[i] && (uintptr_t)arr[i] != (uintptr_t)-1) {
                arr[i]();
            }
        }
    }
    *out_ms = now_ms() - t0;
    munmap(base, max_end);

    result_buf[0] = '\0';
    int rfd = open(RESULT_PATH, O_RDONLY);
    if (rfd < 0) {
        snprintf(result_buf, result_cap, "NO_RESULT_FILE");
        return -1;
    }
    ssize_t got = read(rfd, result_buf, result_cap - 1U);
    close(rfd);
    if (got < 0) got = 0;
    result_buf[got] = '\0';
    return 0;
}

/* ========================================================================
 * JSON Escaping Helper
 * ======================================================================== */
static void json_print_str(FILE *out, const char *s) {
    fputc('"', out);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', out); fputc((int)c, out); }
        else if (c == '\n') fputs("\\n", out);
        else if (c == '\r') fputs("\\r", out);
        else if (c == '\t') fputs("\\t", out);
        else if (c < 0x20U) fprintf(out, "\\u%04x", c);
        else fputc((int)c, out);
    }
    fputc('"', out);
}

static const char *verdict_line(const char *txt, char *line_out, size_t cap) {
    const char *best = "";
    const char *p = txt;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0) {
            if (memmem(p, len, "DONE:", 5) || memmem(p, len, "NOTHING TO DO", 13) ||
                memmem(p, len, "verdict:", 8) || memmem(p, len, "!!", 2)) {
                size_t clen = len < cap - 1U ? len : cap - 1U;
                memcpy(line_out, p, clen);
                line_out[clen] = '\0';
                best = line_out;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return best;
}

/* Exact CT6 ct6_level1_run.py header + completion-offset sentinel check */
static int ct6_result_wire_ok(const char *txt, int level) {
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "readcheck 1 level %d\neuid ", level);
    size_t hlen = strlen(hdr);
    if (strncmp(txt, hdr, hlen) != 0) return 0;
    const char *p = txt + hlen;
    if (*p < '0' || *p > '9') return 0;
    while (*p >= '0' && *p <= '9') p++;
    if (*p != '\n') return 0;
    size_t total = strlen(txt);
    if (total < 44 || txt[total - 1] != '\n') return 0;
    const char *lead = "== done, bytes written before this line: ";
    size_t llen = strlen(lead);
    const char *last_nl = txt + total - 2;
    while (last_nl > txt && *last_nl != '\n') last_nl--;
    const char *line = (*last_nl == '\n') ? (last_nl + 1) : txt;
    if (strncmp(line, lead, llen) != 0) return 0;
    const char *num = line + llen;
    if (*num < '0' || *num > '9') return 0;
    unsigned long long got_off = 0;
    while (*num >= '0' && *num <= '9') {
        got_off = got_off * 10ULL + (unsigned long long)(*num - '0');
        num++;
    }
    if (*num != '\n' || (size_t)(num - txt + 1) != total) return 0;
    return got_off == (unsigned long long)((line + llen) - txt);
}

/* ========================================================================
 * Leaf & RX Cave Hook Auto-Discovery Snapshots
 * ======================================================================== */
struct leaf_snap {
    uint32_t didx;
    uint64_t leaf_va;
    uint64_t cond_fn;
    uint64_t get_fn;
    uint64_t set_fn;
    uint64_t commit_fn;
    uint64_t avail_fn;
};

static struct leaf_snap g_stock_leaves[APPFW_LEAF_COUNT];

static void snapshot_stock_leaves(void) {
    const uint8_t *idx_base = (const uint8_t *)(uintptr_t)(APPFW_BASE + APPFW_LEAF_INDEX);
    for (uint32_t i = 0; i < APPFW_LEAF_COUNT; i++) {
        uint32_t didx = *(const uint32_t *)(idx_base + i * 16U);
        uint64_t lva  = *(const uint64_t *)(idx_base + i * 16U + 8U);
        g_stock_leaves[i].didx = didx;
        g_stock_leaves[i].leaf_va = lva;
        g_stock_leaves[i].cond_fn   = *(const uint64_t *)(uintptr_t)(lva + 0x70ULL);
        g_stock_leaves[i].get_fn    = *(const uint64_t *)(uintptr_t)(lva + 0x78ULL);
        g_stock_leaves[i].set_fn    = *(const uint64_t *)(uintptr_t)(lva + 0x80ULL);
        g_stock_leaves[i].commit_fn = *(const uint64_t *)(uintptr_t)(lva + 0x88ULL);
        g_stock_leaves[i].avail_fn  = *(const uint64_t *)(uintptr_t)(lva + 0xa8ULL);
    }
}

static int is_outside_appfw(uint64_t ptr) {
    /* Valid Level 37 anonymous mmap pb_block addresses live above 4 GiB (>= 0x100000000)
     * and outside appFw.so's reservation; small < 4 GiB numbers are unrelocated file VAs. */
    return ptr >= 0x100000000ULL && (ptr < APPFW_BASE || ptr >= APPFW_BASE + 0x98a2000ULL);
}

static void call_decclose_hook(uint64_t fn_addr, uint64_t sentinel_x1, uint32_t *out_w0, uint64_t *out_x1) {
    register uint64_t r0 __asm__("x0") = 0ULL;
    register uint64_t r1 __asm__("x1") = sentinel_x1;
    register uint64_t r16 __asm__("x16") = fn_addr;
    __asm__ volatile(
        "blr %[fn]"
        : "+r"(r0), "+r"(r1), [fn] "+r"(r16)
        :
        : "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11",
          "x12", "x13", "x14", "x15", "x17", "x18", "x30", "cc", "memory",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
          "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
          "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"
    );
    *out_w0 = (uint32_t)r0;
    *out_x1 = r1;
}

/* ========================================================================
 * Plan Parser & Main Execution Pipeline
 * ======================================================================== */
struct plan_step {
    char kind[16];
    int  level;
    char design[96];
    char path[384];
};

#define MAX_STEPS 320
static struct plan_step g_steps[MAX_STEPS];
static uint32_t g_nsteps = 0;

int main(int argc, char **argv) {
    const char *plan_path = (argc > 1) ? argv[1] : "/smoke_plan.txt";
    const char *report_path = (argc > 2) ? argv[2] : "/smoke_report.json";
    double t_total0 = now_ms();

    /* 1. Open /dev/mem and map /cp_ram.bin */
    g_devmem_fd = open("/dev/mem", O_RDWR);
    if (g_devmem_fd < 0) {
        fprintf(stderr, "FATAL: open(/dev/mem) failed: %s\n", strerror(errno));
        return 2;
    }
    int cp_fd = open("/cp_ram.bin", O_RDONLY);
    if (cp_fd < 0) {
        fprintf(stderr, "FATAL: open(/cp_ram.bin) failed: %s\n", strerror(errno));
        return 2;
    }
    g_cp_ram = (uint8_t *)mmap(NULL, CP_SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE, cp_fd, 0);
    close(cp_fd);
    if (g_cp_ram == MAP_FAILED) {
        fprintf(stderr, "FATAL: mmap(/cp_ram.bin) failed: %s\n", strerror(errno));
        return 2;
    }
    /* Keep stock CP RAM copy for post-putback byte-exact comparison */
    uint8_t *cp_stock_copy = (uint8_t *)malloc(CP_SPAN);
    if (!cp_stock_copy) return 2;
    memcpy(cp_stock_copy, g_cp_ram, CP_SPAN);

    /* 2. Map all 4 camera libraries in ASLR-safe contiguous reservations */
    struct cam_lib appfw_lib   = { "/usr/lib/appFw.so",      0, 0, 0, 0, 0, 0, 0 };
    struct cam_lib libobj_lib  = { "/usr/lib/libObj.so",     0, 0, 0, 0, 0, 0, 0 };
    struct cam_lib libmpr_lib  = { "/usr/lib/libmpr.so",     0, 0, 0, 0, 0, 0, 0 };
    struct cam_lib sencore_lib = { "/usr/lib/libsencore.so", 0, 0, 0, 0, 0, 0, 0 };
    map_camera_elf(&appfw_lib);   g_appfw_base   = appfw_lib.base;
    map_camera_elf(&libobj_lib);  g_libobj_base  = libobj_lib.base;
    map_camera_elf(&libmpr_lib);  g_libmpr_base  = libmpr_lib.base;
    map_camera_elf(&sencore_lib); g_sencore_base = sencore_lib.base;

    /* Snapshot stock appFw.so .text (0x165f000..0x3ca0000) to auto-discover RX hooks later */
    const uint64_t text_off = 0x165f000ULL;
    const uint64_t text_len = 0x3ca0000ULL - text_off;
    uint8_t *stock_appfw_text = (uint8_t *)malloc(text_len);
    if (!stock_appfw_text) return 2;
    memcpy(stock_appfw_text, (const void *)(uintptr_t)(APPFW_BASE + text_off), text_len);

    /* 3. Initialize appFw.so RB-trees, system mode (2=Stills), dlsym GOT, and libObj globals */
    init_appfw_rbtree(APPFW_BASE + APPFW_RBTREE_OPT, APPFW_BASE + APPFW_OPT_PAIRS_OFF,
                      APPFW_OPT_PAIRS_CNT, g_opt_nodes, 1);
    init_appfw_rbtree(APPFW_BASE + APPFW_RBTREE_EVT, APPFW_BASE + APPFW_EVT_PAIRS_OFF,
                      APPFW_EVT_PAIRS_CNT, g_evt_nodes, 0);

    *(uint64_t *)(uintptr_t)(APPFW_BASE + APPFW_DLSYM_GOT) = (uint64_t)(uintptr_t)&guest_mock_dlsym;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U; /* Stills */

    g_fake_libobj_impl[0x20 / 8] = (uint64_t)(uintptr_t)g_fake_libobj_table;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_IMPL_OFF) = (uint64_t)(uintptr_t)g_fake_libobj_impl;

    g_fake_libobj_ops[0x20 / 8] = LIBOBJ_BASE + LIBOBJ_IS_DIRTY_OFF;
    g_fake_libobj_ops[0xc8 / 8] = LIBOBJ_BASE + LIBOBJ_PRESWAP_OFF;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_OPS_PTR_OFF) = (uint64_t)(uintptr_t)g_fake_libobj_ops;

    snapshot_stock_leaves();

    /* 4. Parse /smoke_plan.txt */
    FILE *pf = fopen(plan_path, "r");
    if (!pf) {
        fprintf(stderr, "FATAL: fopen(%s) failed: %s\n", plan_path, strerror(errno));
        return 2;
    }
    char dump_appfw_path[384] = "";
    int test_reapply = 1;
    char line[640];
    while (fgets(line, sizeof(line), pf)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        if (l == 0 || line[0] == '#') continue;
        if (strncmp(line, "DUMP_APPFW ", 11) == 0) {
            snprintf(dump_appfw_path, sizeof(dump_appfw_path), "%s", line + 11);
            continue;
        }
        if (strncmp(line, "REAPPLY ", 8) == 0) {
            test_reapply = atoi(line + 8);
            continue;
        }
        if (g_nsteps >= MAX_STEPS) {
            fprintf(stderr, "FATAL: too many steps in plan\n");
            return 2;
        }
        struct plan_step *st = &g_steps[g_nsteps];
        if (sscanf(line, "%15s %d %95s %383s", st->kind, &st->level, st->design, st->path) == 4) {
            g_nsteps++;
        }
    }
    fclose(pf);

    FILE *rf = fopen(report_path, "w");
    if (!rf) {
        fprintf(stderr, "FATAL: fopen(%s) failed\n", report_path);
        return 2;
    }
    setvbuf(rf, NULL, _IONBF, 0);

    int all_ok = 1;
    uint32_t wake_heal_tested = 0U;
    uint32_t wake_heal_ok = 0U;
    uint32_t pixel_shift_tested = 0U;
    uint32_t pixel_shift_ok = 0U;
    static char res_txt[262144];
    char vline[512];

    fprintf(rf, "{\n  \"apply_steps\": [\n");
    int first_apply = 1;
    for (uint32_t i = 0; i < g_nsteps; i++) {
        const struct plan_step *st = &g_steps[i];
        if (strcmp(st->kind, "APPLY") != 0) continue;
        double ms = 0.0, re_ms = 0.0;
        int rc = run_libjit_so(st->path, res_txt, sizeof(res_txt), &ms);
        int ok = (rc == 0) && ct6_result_wire_ok(res_txt, st->level) && (strstr(res_txt, "DONE:") != NULL) && (strstr(res_txt, "NOT DONE") == NULL);
        char apply_v[512];
        snprintf(apply_v, sizeof(apply_v), "%s", verdict_line(res_txt, vline, sizeof(vline)));

        int re_ok = 1;
        char re_v[512] = "SKIPPED";
        if (ok && test_reapply) {
            int rc2 = run_libjit_so(st->path, res_txt, sizeof(res_txt), &re_ms);
            /* Note: Level 37 readcheck.c counts FILE-state label slots (kind==2 in pb_ds) before
             * ensure_labels() runs and idempotently reports DONE (reusing existing pb_block_at),
             * whereas Levels 5/13/16/19 and scope_osd_loader report NOTHING TO DO. */
            if (st->level == 37) {
                re_ok = (rc2 == 0) && ct6_result_wire_ok(res_txt, st->level) &&
                        ((strstr(res_txt, "NOTHING TO DO") != NULL) ||
                         ((strstr(res_txt, "DONE:") != NULL) && (strstr(res_txt, "NOT DONE") == NULL)));
            } else {
                re_ok = (rc2 == 0) && ct6_result_wire_ok(res_txt, st->level) && (strstr(res_txt, "NOTHING TO DO") != NULL);
            }
            snprintf(re_v, sizeof(re_v), "%s", verdict_line(res_txt, vline, sizeof(vline)));
        }
        if (!ok || !re_ok) all_ok = 0;

        if (!first_apply) fprintf(rf, ",\n");
        first_apply = 0;
        fprintf(rf, "    {\"level\": %d, \"design\": ", st->level);
        json_print_str(rf, st->design);
        fprintf(rf, ", \"ok\": %s, \"reapply_ok\": %s, \"ms\": %.2f, \"reapply_ms\": %.2f, \"verdict\": ",
                ok ? "true" : "false", re_ok ? "true" : "false", ms, re_ms);
        json_print_str(rf, apply_v);
        fprintf(rf, ", \"reapply_verdict\": ");
        json_print_str(rf, re_v);
        fprintf(rf, "}");
    }
    fprintf(rf, "\n  ],\n");

    /* Ensure QEMU flushes all translated blocks across appFw.so & libmpr.so RX caves/text after /proc/self/mem patching */
    __builtin___clear_cache((char *)(uintptr_t)APPFW_BASE,
                            (char *)(uintptr_t)(APPFW_BASE + 0x3ca0000ULL));
    __builtin___clear_cache((char *)(uintptr_t)LIBMPR_BASE,
                            (char *)(uintptr_t)(LIBMPR_BASE + 0x2e5000ULL));

    /* ====================================================================
     * Phase 2A: Auto-Discover & Exercise ALL Patched Level 37 pb_block Leaves
     * ==================================================================== */
    install_callback_hal_trampolines();
    double t_cb0 = now_ms();

    /* Exercise any container with a pb_block-patched cond() callback (e.g., Wave 15 cinema_lab_label_c2_v1) */
    const uint8_t *cidx_base = (const uint8_t *)(uintptr_t)(APPFW_BASE + APPFW_CONT_INDEX);
    for (uint32_t ci = 0; ci < APPFW_CONT_COUNT; ci++) {
        uint64_t cva = *(const uint64_t *)(cidx_base + ci * 16U + 8U);
        if (cva < APPFW_BASE + 0x51b7000ULL || cva >= APPFW_BASE + 0x5f63fb8ULL) continue;
        uint64_t c_cond = *(const uint64_t *)(uintptr_t)(cva + 0x20ULL);
        if (is_outside_appfw(c_cond)) {
            uint32_t c_ret = ((uint32_t (*)(void))(uintptr_t)c_cond)();
            if (c_ret == 0U) all_ok = 0;
        }
    }

    fprintf(rf, "  \"pb_callbacks\": [\n");
    int first_pb = 1;
    uint32_t pb_leaves_tested = 0;
    uint32_t pb_commits_executed = 0;
    int has_dsqmenu = 0;
    const uint8_t *idx_base = (const uint8_t *)(uintptr_t)(APPFW_BASE + APPFW_LEAF_INDEX);

    for (uint32_t i = 0; i < APPFW_LEAF_COUNT; i++) {
        uint64_t lva = g_stock_leaves[i].leaf_va;
        uint32_t didx = *(const uint32_t *)(idx_base + i * 16U);
        uint64_t cur_cond   = *(const uint64_t *)(uintptr_t)(lva + 0x70ULL);
        uint64_t cur_get    = *(const uint64_t *)(uintptr_t)(lva + 0x78ULL);
        uint64_t cur_set    = *(const uint64_t *)(uintptr_t)(lva + 0x80ULL);
        uint64_t cur_commit = *(const uint64_t *)(uintptr_t)(lva + 0x88ULL);
        uint64_t cur_avail  = *(const uint64_t *)(uintptr_t)(lva + 0xa8ULL);

        /* Wave 21 Wake-Heal uses the dead donor leaf's +0xa8 slot as a
         * peer-discovery pointer to H at block+0, with the tick entry pinned
         * at block+0x40.  It is not a menu availability callback. */
        if (is_outside_appfw(cur_avail)) {
            uint64_t wh_hdr_va = cur_avail - 0x40ULL;
            uint32_t wh_magic = *(const uint32_t *)(uintptr_t)wh_hdr_va;
            if (wh_magic == 0x4c414857U || wh_magic == 0x50414857U) {
                wake_heal_tested++;
                uint32_t wh_version = *(const uint32_t *)(uintptr_t)(wh_hdr_va + 0x04ULL);
                uint64_t wh_base    = *(const uint64_t *)(uintptr_t)(wh_hdr_va + 0x08ULL);
                uint64_t wh_data    = *(const uint64_t *)(uintptr_t)(wh_hdr_va + 0x10ULL);
                uint32_t wh_tick_off = *(const uint32_t *)(uintptr_t)(wh_hdr_va + 0x18ULL);
                uint32_t wh_is_pal   = *(const uint32_t *)(uintptr_t)(wh_hdr_va + 0x1cULL);
                int wh_ok = (wh_version == 1U && wh_tick_off == 0x40U &&
                             wh_base == APPFW_BASE && is_outside_appfw(wh_data) &&
                             wh_is_pal <= 1U &&
                             wh_magic == (wh_is_pal ? 0x50414857U : 0x4c414857U));
                if (wh_ok) {
                    volatile uint32_t *wh_dw = (volatile uint32_t *)(uintptr_t)wh_data;
                    uint32_t (*wh_tick)(uint32_t) = (uint32_t (*)(uint32_t))(uintptr_t)cur_avail;
                    uint32_t wh_r0 = wh_tick(2U);
                    if (wh_r0 != 0U || wh_dw[0] != 1U || wh_dw[11] != 2U || wh_dw[23] != 1U) wh_ok = 0;
                    uint32_t wh_r1 = wh_tick(2U);
                    if (wh_r1 != 0U || wh_dw[0] != 2U) wh_ok = 0;
                }
                if (wh_ok) wake_heal_ok++;
                else all_ok = 0;
                continue;
            }
            /* Wave 21.3 / Wave 32.3: pixel_shift_c2_v1 (MID 0x130, MAGIC 'SHFT' = 0x54464853) — native Sony delegate
             * with Suspend-to-RAM-safe 0x02e90554 -> 0x01655bc0 RX enqueue-guard cave, READ-ONLY Backup map check
             * (0x8838b08/0x8854a40 len MUST stay 1!), and 4x RB-tree (0x88d9260/298/2d8/338) neutralizer! */
            if (wh_magic == 0x54464853U && didx == 0x130U) {
                pixel_shift_tested++;
                uint64_t ps_base = *(const uint64_t *)(uintptr_t)(wh_hdr_va + 0x08ULL);
                uint64_t ps_data = *(const uint64_t *)(uintptr_t)(wh_hdr_va + 0x10ULL);
                int ps_ok = (ps_base == APPFW_BASE && is_outside_appfw(ps_data));
                /* Populate synthetic Backup maps + 4x RB-trees in appFw.so .bss so real AArch64 ps_cond() executes end-to-end! */
                static struct { uint64_t next, sid; uint32_t typ, bkid; uint16_t flg, len; uint32_t pad; uint64_t ptr; } ps_mn[2][6];
                static struct { uint64_t c, p, l, r; uint32_t bkid, p0, sid, p1, p2, p3; uint16_t p4; uint8_t val, act, tail[28]; } ps_tn[4][6];
                static const uint32_t ps_sids[6] = { 0x5daU, 0x5dbU, 0x5dcU, 0x5ddU, 0x8a8U, 0x8a9U };
                static const uint64_t map_offs[2] = { 0x8838b08ULL, 0x8854a40ULL };
                static const uint64_t tree_offs[4] = { 0x88d9260ULL, 0x88d9298ULL, 0x88d92d8ULL, 0x88d9338ULL };
                memset(ps_mn, 0, sizeof(ps_mn));
                memset(ps_tn, 0, sizeof(ps_tn));
                for (int m = 0; m < 2; m++) {
                    for (int k = 0; k < 6; k++) {
                        ps_mn[m][k].sid = ps_sids[k]; ps_mn[m][k].typ = 3U; ps_mn[m][k].flg = 0U; ps_mn[m][k].len = 1U;
                        ps_mn[m][k].next = (k < 5) ? (uint64_t)(uintptr_t)&ps_mn[m][k + 1] : 0ULL;
                    }
                    *(uint64_t *)(uintptr_t)(APPFW_BASE + map_offs[m] + 0x10ULL) = (uint64_t)(uintptr_t)&ps_mn[m][0];
                }
                for (int t = 0; t < 4; t++) {
                    for (int k = 0; k < 6; k++) {
                        ps_tn[t][k].sid = ps_sids[k]; ps_tn[t][k].val = 1U; ps_tn[t][k].act = 1U;
                        if (k < 5) ps_tn[t][k].r = (uint64_t)(uintptr_t)&ps_tn[t][k + 1];
                    }
                    *(uint64_t *)(uintptr_t)(APPFW_BASE + tree_offs[t] + 0x10ULL) = (uint64_t)(uintptr_t)&ps_tn[t][0];
                }
                if (ps_ok) {
                    uint32_t (*fn_ps_cond)(void)  = (uint32_t (*)(void))(uintptr_t)cur_cond;
                    uint32_t (*fn_ps_avail)(void) = (uint32_t (*)(void))(uintptr_t)cur_avail;
                    volatile uint32_t *ps_dw = (volatile uint32_t *)(uintptr_t)ps_data;
                    uint32_t cr = fn_ps_cond();
                    if (cr != 1U || ps_dw[4] != 1U || ps_dw[5] != 0U || ps_dw[6] != 10U || ps_dw[7] != 20U) ps_ok = 0;
                    /* Wave 32.3 Suspend-to-RAM invariant: ALL 12/12 Backup hash-map nodes MUST keep stock len == 1! */
                    for (int m = 0; m < 2; m++) {
                        for (int k = 0; k < 6; k++) if (ps_mn[m][k].len != 1U) ps_ok = 0;
                    }
                    /* Exercise live AArch64 RX enqueue-guard cave (0x02e90554 -> 0x01655bc0): must drop all 5 PS SIDs cleanly! */
                    uint32_t enq_br = *(const uint32_t *)(uintptr_t)(APPFW_BASE + 0x02e90554ULL);
                    if ((enq_br & 0xfc000000U) != 0x14000000U) {
                        ps_ok = 0;
                    } else {
                        void (*fn_enq)(uint32_t, uint64_t) = (void (*)(uint32_t, uint64_t))(uintptr_t)(APPFW_BASE + 0x02e90554ULL);
                        for (int k = 1; k < 6; k++) {
                            fn_enq(ps_sids[k], 0ULL);
                        }
                    }
                    for (int t = 0; t < 4; t++) {
                        if (ps_tn[t][0].val != 1U || ps_tn[t][0].act != 1U) ps_ok = 0;
                        for (int k = 1; k < 6; k++) if (ps_tn[t][k].val != 0U || ps_tn[t][k].act != 0U) ps_ok = 0;
                    }
                    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U; /* Movie -> greyed out (1) */
                    if (fn_ps_avail() != 1U) ps_ok = 0;
                    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 4U; /* Playback -> greyed out (1) */
                    if (fn_ps_avail() != 1U) ps_ok = 0;
                    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
                    /* Verify MID 0x130 en9 + 3 rows + 18 sub-rows en9 == 1 */
                    if (*(const uint16_t *)(uintptr_t)(lva + 0x3eULL) != 1U) ps_ok = 0;
                    for (uint32_t r = 0; r < 3U; r++) {
                        if (*(const uint16_t *)(uintptr_t)(APPFW_BASE + 0x059f0810ULL + r * 0xb8ULL + 0x32ULL) != 1U) ps_ok = 0;
                    }
                    for (uint32_t s = 0; s < 9U; s++) {
                        if (*(const uint16_t *)(uintptr_t)(APPFW_BASE + 0x05a79f40ULL + s * 0x70ULL + 0x20ULL) != 1U) ps_ok = 0;
                        if (*(const uint16_t *)(uintptr_t)(APPFW_BASE + 0x05a83580ULL + s * 0x70ULL + 0x20ULL) != 1U) ps_ok = 0;
                    }
                }
                for (int m = 0; m < 2; m++) *(uint64_t *)(uintptr_t)(APPFW_BASE + map_offs[m] + 0x10ULL) = 0ULL;
                for (int t = 0; t < 4; t++) *(uint64_t *)(uintptr_t)(APPFW_BASE + tree_offs[t] + 0x10ULL) = 0ULL;
                if (ps_ok) pixel_shift_ok++;
                else all_ok = 0;
                continue;
            }
        }

        if (!is_outside_appfw(cur_get) && !is_outside_appfw(cur_commit) &&
            !is_outside_appfw(cur_set) && !is_outside_appfw(cur_avail)) {
            continue;
        }
        pb_leaves_tested++;
        if (didx == 0x421U) has_dsqmenu = 1;

        uint32_t nrows = *(const uint32_t *)(uintptr_t)(lva + 0x54ULL);
        uint64_t rows_va = *(const uint64_t *)(uintptr_t)(lva + 0x58ULL);
        int leaf_ok = (nrows >= 1U && nrows <= 64U && rows_va != 0ULL &&
                       cur_get != 0ULL && cur_set != 0ULL && cur_commit != 0ULL);

        uint32_t (*fn_cond)(void)         = (uint32_t (*)(void))(uintptr_t)cur_cond;
        uint32_t (*fn_get)(void)          = (uint32_t (*)(void))(uintptr_t)cur_get;
        void     (*fn_set)(uint32_t)      = (void (*)(uint32_t))(uintptr_t)cur_set;
        uint32_t (*fn_commit)(uint32_t)   = (uint32_t (*)(uint32_t))(uintptr_t)cur_commit;
        uint32_t (*fn_avail)(void)        = (uint32_t (*)(void))(uintptr_t)cur_avail;

        uint32_t cond_ret = 1U;
        if (is_outside_appfw(cur_cond)) {
            cond_ret = fn_cond();
            if (cond_ret == 0U) leaf_ok = 0;
        }

        /* Test avail() across Stills (2), Movie (3), Playback (4) ONLY if patched outside appFw! */
        uint32_t avail_stills = 0U, avail_movie = 0U, avail_pb = 0U;
        if (is_outside_appfw(cur_avail)) {
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
            avail_stills = fn_avail();
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
            avail_movie = fn_avail();
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 4U;
            avail_pb = fn_avail();
        }
        /* Pick active mode where leaf is enabled (prefer Stills=2, else Movie=3) */
        uint32_t active_sm = (avail_stills == 0U) ? 2U : ((avail_movie == 0U) ? 3U : 2U);
        *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = active_sm;

        int32_t  aliases[64];
        uint32_t raw_vals[64];
        uint32_t row_sids[64];
        uint32_t row_labels_rt = 0U;
        uint32_t leaf_sid = *(const uint32_t *)(uintptr_t)(lva + 0x64ULL);
        for (uint32_t r = 0; r < nrows && r < 64U; r++) {
            uint64_t rva = rows_va + (uint64_t)r * 0xb8ULL;
            aliases[r]  = *(const int32_t *)(uintptr_t)(rva + 0x00ULL);
            raw_vals[r] = *(const uint32_t *)(uintptr_t)(rva + 0x60ULL);
            row_sids[r] = *(const uint32_t *)(uintptr_t)(rva + 0x64ULL);
            if (row_sids[r] != leaf_sid) leaf_ok = 0;
            uint64_t r_cond = *(const uint64_t *)(uintptr_t)(rva + 0x58ULL);
            uint64_t r_inh  = *(const uint64_t *)(uintptr_t)(rva + 0x98ULL);
            if (is_outside_appfw(r_cond)) {
                (void)((uint32_t (*)(void))(uintptr_t)r_cond)();
            }
            if (is_outside_appfw(r_inh)) {
                (void)((uint32_t (*)(void))(uintptr_t)r_inh)();
            }
        }

        uint32_t init_raw = leaf_ok ? fn_get() : 0xffffffffU;
        int init_row = -1;
        for (uint32_t r = 0; r < nrows; r++) {
            if (raw_vals[r] == init_raw) { init_row = (int)r; break; }
        }
        if (init_row < 0) leaf_ok = 0;

        /* Also verify refusal in disallowed mode when Stills-only (e.g. og_menu in Movie mode) */
        int mode_guard_ok = 1;
        if (leaf_ok && avail_stills == 0U && avail_movie != 0U) {
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
            uint32_t test_idx = (nrows > 1U && init_row == 0) ? 1U : 0U;
            uint32_t bad_c = fn_commit((uint32_t)aliases[test_idx]);
            if (bad_c != 0U || fn_get() != init_raw) {
                mode_guard_ok = 0;
                /* Restore init_raw before running active_sm transition tests */
                *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = active_sm;
                fn_set(init_raw);
                (void)fn_commit((uint32_t)aliases[init_row]);
            }
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = active_sm;
        }

        /* Wave 33.0: ddx_badpixel_c2_v1 (didx=0x2a3) reads live CP defect DB0/DB1 via PCIe DMA;
         * static unbooted cpapp-b.bin has BSS=0 at 0x01871A08 (so DDX fails closed!). Seed a
         * minimal realistic Ver. 2.01 DB0/DB1 fixture inside g_cp_ram for live AArch64 DMA+projection
         * verification, then restore exact stock g_cp_ram bytes right after returning to Off! */
        uint8_t *ddx_bak_db0 = NULL, *ddx_bak_db1 = NULL, *ddx_bak_p0 = NULL, *ddx_bak_p1 = NULL;
        uint32_t ddx_bak_valid = 0U;
        uint8_t  ddx_bak_dis = 0U;
        uint16_t ddx_bak_gen = 0U;
        if (leaf_ok && didx == 0x2a3U) {
            const uint32_t db_sz = 0x20F0U;
            const uint32_t p_sz  = 0x2000U;
            const uint32_t p0_va = 0x02000000U;
            const uint32_t p1_va = 0x01F59A30U;
            ddx_bak_db0 = (uint8_t *)malloc(db_sz);
            ddx_bak_db1 = (uint8_t *)malloc(db_sz);
            ddx_bak_p0  = (uint8_t *)malloc(p_sz);
            ddx_bak_p1  = (uint8_t *)malloc(p_sz);
            if (ddx_bak_db0 && ddx_bak_db1 && ddx_bak_p0 && ddx_bak_p1) {
                memcpy(&ddx_bak_valid, g_cp_ram + (0x01871A08U - CP_LO), 4U);
                ddx_bak_dis = g_cp_ram[0x01B04715U - CP_LO];
                memcpy(&ddx_bak_gen,   g_cp_ram + (0x01AA9F8EU - CP_LO), 2U);
                memcpy(ddx_bak_db0,    g_cp_ram + (0x01871D28U - CP_LO), db_sz);
                memcpy(ddx_bak_db1,    g_cp_ram + (0x01873E18U - CP_LO), db_sz);
                memcpy(ddx_bak_p0,     g_cp_ram + (p0_va - CP_LO), p_sz);
                memcpy(ddx_bak_p1,     g_cp_ram + (p1_va - CP_LO), p_sz);

                uint8_t *db0 = g_cp_ram + (0x01871D28U - CP_LO);
                uint8_t *db1 = g_cp_ram + (0x01873E18U - CP_LO);
                uint8_t *p0  = g_cp_ram + (p0_va - CP_LO);
                uint8_t *p1  = g_cp_ram + (p1_va - CP_LO);
                memset(db0, 0, db_sz);
                memset(db1, 0, db_sz);
                memset(p0,  0, p_sz);
                memset(p1,  0, p_sz);

                /* DB0 (Factory): 3 entries (0=master 0x8000, 1=pipe L, 2=pipe R), 5 keys */
                *(uint32_t *)(db0 + 0x0000U) = 0x00D00000U; /* vtable */
                *(uint32_t *)(db0 + 0x0004U) = 0x00020000U; /* pool_cap_bytes */
                *(uint32_t *)(db0 + 0x0008U) = p0_va;       /* pool_base_va */
                *(uint32_t *)(db0 + 0x0010U) = 3U;          /* num_entries */
                *(uint32_t *)(db0 + 0x0014U) = 5U;          /* num_keys */
                /* keys @ +0x0018 (8 B each: u32 drive_mode, u8 flags, u8 pad, u16 entry_idx) */
                const uint32_t k_dm[5]  = { 0x8000U, 0x08C0U, 0x08C0U, 0x0821U, 0x0821U };
                const uint8_t  k_flg[5] = { 0x00U,   0x01U,   0x02U,   0x01U,   0x02U   };
                const uint16_t k_idx[5] = { 0U,      1U,      2U,      1U,      2U      };
                for (uint32_t k = 0; k < 5U; k++) {
                    uint8_t *ke = db0 + 0x0018U + k * 8U;
                    *(uint32_t *)(ke + 0U) = k_dm[k];
                    *(uint8_t  *)(ke + 4U) = k_flg[k];
                    *(uint16_t *)(ke + 6U) = k_idx[k];
                }
                /* spans @ +0x0978 (8 B each: u32 off, u32 sz) */
                *(uint32_t *)(db0 + 0x0978U + 0U) = 0U;   *(uint32_t *)(db0 + 0x0978U + 4U)  = 16U;
                *(uint32_t *)(db0 + 0x0978U + 8U) = 64U;  *(uint32_t *)(db0 + 0x0978U + 12U) = 8U;
                *(uint32_t *)(db0 + 0x0978U + 16U) = 128U;*(uint32_t *)(db0 + 0x0978U + 20U) = 8U;
                /* attr[0] @ +0x12D8 (12 B): flags=0x02 uncropped, x0=0, y0=0, w=7032, h=4688, conv_mode=1 */
                *(uint8_t  *)(db0 + 0x12D8U + 0U)  = 0x02U;
                *(uint16_t *)(db0 + 0x12D8U + 6U)  = 7032U;
                *(uint16_t *)(db0 + 0x12D8U + 8U)  = 4688U;
                *(uint8_t  *)(db0 + 0x12D8U + 10U) = 1U;
                *(uint32_t *)(db0 + 0x20E8U) = 1U; /* db_state != 2 */
                *(uint8_t  *)(db0 + 0x20ECU) = 0U; /* is_user_db = 0 */
                /* Master pool0 words: 2 valid pixels + 2 sentinels */
                *(uint32_t *)(p0 + 0U)   = ((100U & 0x3FFFU) << 16) | (((400U >> 2) & 0xFFFU) << 4) | 1U;
                *(uint32_t *)(p0 + 4U)   = ((2200U & 0x3FFFU) << 16) | (((5000U >> 2) & 0xFFFU) << 4) | 2U;
                *(uint32_t *)(p0 + 8U)   = 0x3FFEFFE0U;
                *(uint32_t *)(p0 + 12U)  = 0x3FFEFFE0U;
                *(uint32_t *)(p0 + 64U)  = 0x3FFEFFE0U; *(uint32_t *)(p0 + 68U)  = 0x3FFEFFE0U;
                *(uint32_t *)(p0 + 128U) = 0x3FFEFFE0U; *(uint32_t *)(p0 + 132U) = 0x3FFEFFE0U;

                /* DB1 (User): 1 empty master entry */
                *(uint32_t *)(db1 + 0x0000U) = 0x00D00000U;
                *(uint32_t *)(db1 + 0x0004U) = 0x00010000U;
                *(uint32_t *)(db1 + 0x0008U) = p1_va;
                *(uint32_t *)(db1 + 0x0010U) = 1U;
                *(uint32_t *)(db1 + 0x0014U) = 1U;
                *(uint32_t *)(db1 + 0x0018U) = 0x8000U;
                *(uint32_t *)(db1 + 0x0978U + 0U) = 0U;
                *(uint32_t *)(db1 + 0x0978U + 4U) = 8U;
                *(uint8_t  *)(db1 + 0x12D8U + 0U) = 0x02U;
                *(uint16_t *)(db1 + 0x12D8U + 6U) = 7032U;
                *(uint16_t *)(db1 + 0x12D8U + 8U) = 4688U;
                *(uint8_t  *)(db1 + 0x12D8U + 10U) = 1U;
                *(uint32_t *)(db1 + 0x20E8U) = 1U;
                *(uint8_t  *)(db1 + 0x20ECU) = 1U; /* is_user_db = 1 */
                *(uint32_t *)(p1 + 0U) = 0x3FFEFFE0U;
                *(uint32_t *)(p1 + 4U) = 0x3FFEFFE0U;

                uint32_t one = 1U;
                uint16_t gen0 = 5U;
                memcpy(g_cp_ram + (0x01871A08U - CP_LO), &one, 4U);
                g_cp_ram[0x01B04715U - CP_LO] = 0U;
                memcpy(g_cp_ram + (0x01AA9F8EU - CP_LO), &gen0, 2U);
            }
        }

        /* Exercise full option cycle 0 .. nrows-1 (via exact row+0x60 raw_val & row+0x00 alias) and restore init_row */
        uint32_t transitions_ok = 0U;
        if (leaf_ok) {
            for (uint32_t r = 0; r < nrows; r++) {
                uint32_t want_raw = raw_vals[r];
                uint32_t g_prev = fn_get();
                fn_set(want_raw);
                uint32_t g_staged = fn_get();
                uint32_t c_ret = fn_commit((uint32_t)aliases[r]);
                uint32_t g_after = fn_get();
                pb_commits_executed++;
                /* Wave 16.1: ff60p_menu (didx=0x441) intentionally refuses 3:2/2.4:1 (raw>=2) when CP driver num_profiles < 3! */
                int expect_refuse = (didx == 0x441U && want_raw >= 2U && g_cp_ram[0x00117043U - CP_LO] < 3U);
                /* Wave 24: stills_fx (didx=0x144) rows 9 (Stock Grain +) & 10 (Clean Copy) are non-destructive action toggles that preserve active mode! */
                int expect_preserve = (didx == 0x144U && want_raw >= 9U);
                /* Wave 32.2: cinema_textures (didx=0x454) row 5 ("Restore Stock Now") resets active mode back to row 0 ("Stock (Off)")! */
                int expect_reset_zero = (didx == 0x454U && want_raw == 5U);
                if (expect_refuse) {
                    if (g_staged == want_raw && c_ret == 0U && g_after == g_prev) {
                        transitions_ok++;
                    } else {
                        leaf_ok = 0;
                    }
                } else if (expect_preserve) {
                    if (g_staged == want_raw && c_ret != 0U && g_after == g_prev) {
                        transitions_ok++;
                    } else {
                        leaf_ok = 0;
                    }
                } else if (expect_reset_zero) {
                    if (g_staged == want_raw && c_ret != 0U && g_after == 0U) {
                        transitions_ok++;
                    } else {
                        leaf_ok = 0;
                    }
                } else if (g_staged == want_raw && c_ret != 0U && g_after == want_raw) {
                    transitions_ok++;
                } else {
                    leaf_ok = 0;
                }
            }
            /* Test libObj ops hooks if active while leaf is on non-zero mode (e.g. scope_osd) */
            if (g_fake_libobj_ops[0x20 / 8] != LIBOBJ_BASE + LIBOBJ_IS_DIRTY_OFF && nrows > 1U) {
                fn_set(raw_vals[1]);
                (void)fn_commit((uint32_t)aliases[1]);
                *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
                uint32_t dirty = ((uint32_t (*)(void))(uintptr_t)g_fake_libobj_ops[0x20 / 8])();
                ((void (*)(void))(uintptr_t)g_fake_libobj_ops[0xc8 / 8])();
                (void)dirty;
                *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = active_sm;
            }
            /* Restore initial option so Put-Back prerequisites hold */
            fn_set(init_raw);
            uint32_t restore_c = fn_commit((uint32_t)aliases[init_row]);
            pb_commits_executed++;
            if (restore_c == 0U || fn_get() != init_raw) {
                leaf_ok = 0;
            }
        }
        if (ddx_bak_db0) {
            const uint32_t db_sz = 0x20F0U;
            const uint32_t p_sz  = 0x2000U;
            /* Confirm DDX cleanly restored stock DB0 num_entries==3 on return to Off! */
            if (*(const uint32_t *)(g_cp_ram + (0x01871D28U - CP_LO) + 0x0010U) != 3U) {
                leaf_ok = 0;
            }
            memcpy(g_cp_ram + (0x01871A08U - CP_LO), &ddx_bak_valid, 4U);
            g_cp_ram[0x01B04715U - CP_LO] = ddx_bak_dis;
            memcpy(g_cp_ram + (0x01AA9F8EU - CP_LO), &ddx_bak_gen, 2U);
            memcpy(g_cp_ram + (0x01871D28U - CP_LO), ddx_bak_db0, db_sz);
            memcpy(g_cp_ram + (0x01873E18U - CP_LO), ddx_bak_db1, db_sz);
            memcpy(g_cp_ram + (0x02000000U - CP_LO), ddx_bak_p0, p_sz);
            memcpy(g_cp_ram + (0x01F59A30U - CP_LO), ddx_bak_p1, p_sz);
            free(ddx_bak_db0); free(ddx_bak_db1); free(ddx_bak_p0); free(ddx_bak_p1);
        }
        *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;

        uint32_t leaf_title_id = *(const uint32_t *)(uintptr_t)(lva + 0x00ULL);
        /* Count runtime 0x01xxxxxx labels synthesized into appFw.so RELRO option_index rows */
        const uint8_t *opt_idx_base = (const uint8_t *)(uintptr_t)(APPFW_BASE + 0x51c7168ULL);
        for (uint32_t r = 0; r < nrows && r < 64U; r++) {
            uint64_t rva = rows_va + (uint64_t)r * 0xb8ULL;
            if (is_outside_appfw(rows_va)) {
                /* Lookup stock RELRO row VA in option_index (5,424 entries sorted/indexed by alias) */
                for (uint32_t oi = 0; oi < APPFW_OPT_PAIRS_CNT; oi++) {
                    int32_t o_alias = *(const int32_t *)(opt_idx_base + oi * 16U);
                    if (o_alias == aliases[r]) {
                        rva = *(const uint64_t *)(opt_idx_base + oi * 16U + 8U);
                        break;
                    }
                }
            }
            uint32_t lbl = *(const uint32_t *)(uintptr_t)(rva + 0x08ULL);
            if ((lbl >> 24U) == 1U) row_labels_rt++;
        }

        if (!mode_guard_ok) leaf_ok = 0;
        if (!leaf_ok) all_ok = 0;
        if (!first_pb) fprintf(rf, ",\n");
        first_pb = 0;
        fprintf(rf, "    {\"didx\": \"0x%03x\", \"leaf_va\": \"0x%llx\", \"sid\": \"0x%x\", \"nrows\": %u, \"initial_raw\": %u, "
                    "\"avail_stills\": %u, \"avail_movie\": %u, \"avail_playback\": %u, "
                    "\"transitions_ok\": %u, \"mode_guard_ok\": %s, \"leaf_title_runtime\": %s, \"row_runtime_labels\": %u, \"aliases\": [",
                didx, (unsigned long long)(lva - APPFW_BASE), leaf_sid, nrows, init_raw,
                avail_stills, avail_movie, avail_pb, transitions_ok,
                mode_guard_ok ? "true" : "false",
                ((leaf_title_id >> 24U) == 1U) ? "true" : "false",
                row_labels_rt);
        for (uint32_t r = 0; r < nrows && r < 64U; r++) {
            if (r > 0U) fprintf(rf, ", ");
            fprintf(rf, "%d", aliases[r]);
        }
        fprintf(rf, "], \"raw_vals\": [");
        for (uint32_t r = 0; r < nrows && r < 64U; r++) {
            if (r > 0U) fprintf(rf, ", ");
            fprintf(rf, "%u", raw_vals[r]);
        }
        fprintf(rf, "], \"ok\": %s}", leaf_ok ? "true" : "false");
    }
    fprintf(rf, "\n  ],\n");

    /* ====================================================================
     * Phase 2B: Auto-Discover & Execute Patched appFw.so RX Cave Hooks
     * ==================================================================== */
    uint32_t st_hooks_run = 0U, st_hooks_ok = 0U;
    uint32_t getter_hooks_run = 0U, getter_hooks_ok = 0U;
    const uint8_t *cur_text = (const uint8_t *)(uintptr_t)(APPFW_BASE + text_off);

    for (uint64_t off = 24ULL; off + 8ULL < text_len; off += 4ULL) {
        uint32_t old_w = *(const uint32_t *)(stock_appfw_text + off);
        uint32_t new_w = *(const uint32_t *)(cur_text + off);
        if (old_w == new_w) continue;
        if ((new_w & 0xfc000000U) != 0x14000000U) continue; /* unconditional `b #cave` */

        /* Pattern 1: st_accessor tail-call hook (stock had `ret`, preceded by `adrp x0` right after `ret`) */
        if (old_w == 0xd65f03c0U) {
            uint64_t entry_off = 0;
            for (uint64_t back = 8ULL; back <= 20ULL; back += 4ULL) {
                uint32_t prev_ret = *(const uint32_t *)(stock_appfw_text + off - back - 4ULL);
                uint32_t cand_adrp = *(const uint32_t *)(cur_text + off - back);
                if (prev_ret == 0xd65f03c0U && (cand_adrp & 0x9f00001fU) == 0x90000000U) {
                    entry_off = text_off + off - back;
                    break;
                }
            }
            if (entry_off) {
                void *(*fn_st)(void) = (void *(*)(void))(uintptr_t)(APPFW_BASE + entry_off);
                st_hooks_run++;
                *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
                uint64_t p2 = (uint64_t)(uintptr_t)fn_st();
                *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
                uint64_t p3 = (uint64_t)(uintptr_t)fn_st();
                if (p2 >= APPFW_BASE && p2 < APPFW_BASE + 0x98a2000ULL &&
                    p3 >= APPFW_BASE && p3 < APPFW_BASE + 0x98a2000ULL) {
                    st_hooks_ok++;
                } else {
                    all_ok = 0;
                }
                continue;
            }
        }
        /* Pattern 2: st_accessor direct-entry hook (e.g. 0x28a9fbc: stock `adrp x0` right after `ret`) */
        if ((old_w & 0x9f00001fU) == 0x90000000U &&
            *(const uint32_t *)(stock_appfw_text + off - 4ULL) == 0xd65f03c0U &&
            (*(const uint32_t *)(stock_appfw_text + off + 4ULL) & 0xff8003ffU) == 0x91000000U) {
            void *(*fn_st)(void) = (void *(*)(void))(uintptr_t)(APPFW_BASE + text_off + off);
            st_hooks_run++;
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
            uint64_t p2 = (uint64_t)(uintptr_t)fn_st();
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
            uint64_t p3 = (uint64_t)(uintptr_t)fn_st();
            if (p2 >= APPFW_BASE && p2 < APPFW_BASE + 0x98a2000ULL &&
                p3 >= APPFW_BASE && p3 < APPFW_BASE + 0x98a2000ULL) {
                st_hooks_ok++;
            } else {
                all_ok = 0;
            }
            continue;
        }
        /* Pattern 3: 3-insn direct-ADRP `.set`/`.act` getter (`ret | adrp x0 | ldr w0 -> b cave | ret`) */
        if (*(const uint32_t *)(stock_appfw_text + off + 4ULL) == 0xd65f03c0U &&
            *(const uint32_t *)(stock_appfw_text + off - 8ULL) == 0xd65f03c0U &&
            (*(const uint32_t *)(cur_text + off - 4ULL) & 0x9f00001fU) == 0x90000000U) {
            uint32_t (*fn_g)(void) = (uint32_t (*)(void))(uintptr_t)(APPFW_BASE + text_off + off - 4ULL);
            getter_hooks_run++;
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
            (void)fn_g();
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 3U;
            (void)fn_g();
            getter_hooks_ok++;
        }
    }
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;

    /* ====================================================================
     * Phase 2C: Wave 12 Playback Aspect Bridge (`play57proxy_c2_v2` -> `dsqmenu_c2_v2` @ 0x459f10)
     * ==================================================================== */
    int pb_bridge_present = 0;
    int pb_bridge_decclose = 0;
    int pb_bridge_ok = 1;
    uint32_t cp_pb_final = 0U;
    if (has_dsqmenu) {
        const volatile uint64_t *br = (const volatile uint64_t *)(uintptr_t)(LIBMPR_BASE + LIBMPR_PB_BRIDGE_OFF);
        uint64_t br_magic = br[0];
        uint64_t br_fn    = br[1];
        if (br_magic == LIBMPR_PB_BRIDGE_MAGIC && is_outside_appfw(br_fn)) {
            pb_bridge_present = 1;
            uint32_t (*fn_pb)(uint32_t) = (uint32_t (*)(uint32_t))(uintptr_t)br_fn;
            volatile uint32_t *cp_dsq = (volatile uint32_t *)(g_cp_ram + (CP_DSQ_REG - CP_LO));
            volatile uint32_t *cp_pb  = (volatile uint32_t *)(g_cp_ram + (CP_PB_ASPECT_REG - CP_LO));

            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 4U; /* Playback mode */
            if (*cp_dsq != 0U || *cp_pb != 0U) pb_bridge_ok = 0;
            if (fn_pb(0x5042050cU) != 1U || *cp_pb != 0x5042050cU || *cp_dsq != 0U) pb_bridge_ok = 0;
            if (fn_pb(0x50420203U) != 1U || *cp_pb != 0x50420203U || *cp_dsq != 0U) pb_bridge_ok = 0;

            uint32_t dc_w = *(const uint32_t *)(uintptr_t)(LIBMPR_BASE + LIBMPR_DECCLOSE_HOOK);
            if ((dc_w & 0xfc000000U) == 0x94000000U) {
                int32_t imm26 = (int32_t)(dc_w & 0x03ffffffU);
                if (imm26 & 0x02000000) imm26 |= (int32_t)0xfc000000U;
                uint64_t target_off = LIBMPR_DECCLOSE_HOOK + (uint64_t)((int64_t)imm26 * 4LL);
                if ((target_off >= 0x2e4ac0ULL && target_off < 0x2e5000ULL) ||
                    (target_off >= 0x09be00ULL && target_off < 0x09c340ULL)) {
                    pb_bridge_decclose = 1;
                    if (fn_pb(0x5042050cU) != 1U || *cp_pb != 0x5042050cU) pb_bridge_ok = 0;
                    uint32_t ret_w0 = 0U;
                    uint64_t ret_x1 = 0ULL;
                    const uint64_t sentinel_x1 = 0x123456789abcdef0ULL;
                    call_decclose_hook(LIBMPR_BASE + target_off, sentinel_x1, &ret_w0, &ret_x1);
                    if (ret_w0 != 0x420U || ret_x1 != sentinel_x1 || *cp_pb != 0x50420000U || *cp_dsq != 0U) {
                        pb_bridge_ok = 0;
                    }
                }
            }
            if (!pb_bridge_decclose) {
                if (fn_pb(0x50420000U) != 1U || *cp_pb != 0x50420000U || *cp_dsq != 0U) pb_bridge_ok = 0;
            }
            cp_pb_final = *cp_pb;
            *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR) = 2U;
        } else {
            pb_bridge_ok = 0;
        }
        if (!pb_bridge_ok) all_ok = 0;
    }

    double cb_ms = now_ms() - t_cb0;

    restore_callback_hal_trampolines();

    fprintf(rf, "  \"rx_cave_hooks\": {\"st_accessor_run\": %u, \"st_accessor_ok\": %u, "
                "\"direct_getters_run\": %u, \"direct_getters_ok\": %u, \"callback_phase_ms\": %.2f},\n",
            st_hooks_run, st_hooks_ok, getter_hooks_run, getter_hooks_ok, cb_ms);
    fprintf(rf, "  \"pb_aspect_bridge\": {\"expected\": %s, \"present\": %s, \"decclose_tested\": %s, \"ok\": %s, \"cp_pb_final\": \"0x%08x\"},\n",
            has_dsqmenu ? "true" : "false", pb_bridge_present ? "true" : "false",
            pb_bridge_decclose ? "true" : "false", pb_bridge_ok ? "true" : "false", cp_pb_final);
    fprintf(rf, "  \"wake_heal\": {\"blocks_tested\": %u, \"blocks_ok\": %u},\n",
            wake_heal_tested, wake_heal_ok);
    fprintf(rf, "  \"pixel_shift\": {\"blocks_tested\": %u, \"blocks_ok\": %u},\n",
            pixel_shift_tested, pixel_shift_ok);

    /* ====================================================================
     * Phase 3: Optional Post-Apply appFw.so Memory Dump for Menu/Tree Walker
     * ==================================================================== */
    if (dump_appfw_path[0] != '\0') {
        int dfd = open(dump_appfw_path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
        if (dfd >= 0) {
            /* Write reconstructed post-patch appFw.so file image (LOAD0 at foff 0, LOAD1 at foff 0x51a7000)
             * PLUS append RB-tree (key, val) tables at the end for exact RB-tree parity check! */
            (void)pwrite(dfd, (const void *)(uintptr_t)APPFW_BASE, 0x51a6cffULL, 0);
            (void)pwrite(dfd, (const void *)(uintptr_t)(APPFW_BASE + 0x51b7000ULL), 0x0dacfb8ULL, 0x51a7000ULL);
            close(dfd);
        }

        char tree_path[416];
        snprintf(tree_path, sizeof(tree_path), "%s.trees.bin", dump_appfw_path);
        int tfd = open(tree_path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
        if (tfd >= 0) {
            uint32_t hdr[2] = { APPFW_OPT_PAIRS_CNT, APPFW_EVT_PAIRS_CNT };
            (void)write(tfd, hdr, sizeof(hdr));
            for (uint32_t i = 0; i < APPFW_OPT_PAIRS_CNT; i++) {
                int32_t kv[2] = { g_opt_nodes[i].key, g_opt_nodes[i].val };
                (void)write(tfd, kv, sizeof(kv));
            }
            for (uint32_t i = 0; i < APPFW_EVT_PAIRS_CNT; i++) {
                int32_t kv[2] = { g_evt_nodes[i].key, g_evt_nodes[i].val };
                (void)write(tfd, kv, sizeof(kv));
            }
            close(tfd);
        }
    }

    /* ====================================================================
     * Phase 4: Level 36 Live Read-Only Verification (`verdict: APPLIED`)
     * ==================================================================== */
    fprintf(rf, "  \"check36_steps\": [\n");
    int first_c36 = 1;
    for (uint32_t i = 0; i < g_nsteps; i++) {
        const struct plan_step *st = &g_steps[i];
        if (strcmp(st->kind, "CHECK36") != 0) continue;
        double ms = 0.0;
        int rc = run_libjit_so(st->path, res_txt, sizeof(res_txt), &ms);
        int ok = (rc == 0) && ct6_result_wire_ok(res_txt, st->level) && (strstr(res_txt, "verdict: APPLIED") != NULL);
        if (!ok) all_ok = 0;
        if (!first_c36) fprintf(rf, ",\n");
        first_c36 = 0;
        fprintf(rf, "    {\"level\": %d, \"design\": ", st->level);
        json_print_str(rf, st->design);
        fprintf(rf, ", \"ok\": %s, \"ms\": %.2f, \"verdict\": ", ok ? "true" : "false", ms);
        json_print_str(rf, verdict_line(res_txt, vline, sizeof(vline)));
        fprintf(rf, "}");
    }
    fprintf(rf, "\n  ],\n");

    /* ====================================================================
     * Phase 5: Reverse-Order Put-Back Verification (Levels 38, 20, 17, 14, 6)
     * ==================================================================== */
    fprintf(rf, "  \"putback_steps\": [\n");
    int first_pb_step = 1;
    uint32_t n_putback = 0, n_putback_ok = 0;
    for (uint32_t i = 0; i < g_nsteps; i++) {
        const struct plan_step *st = &g_steps[i];
        if (strcmp(st->kind, "PUTBACK") != 0) continue;
        n_putback++;
        double ms = 0.0;
        int rc = run_libjit_so(st->path, res_txt, sizeof(res_txt), &ms);
        int ok = (rc == 0) && ct6_result_wire_ok(res_txt, st->level) && (strstr(res_txt, "DONE:") != NULL) && (strstr(res_txt, "NOT DONE") == NULL);
        if (ok) n_putback_ok++;
        else all_ok = 0;
        if (!first_pb_step) fprintf(rf, ",\n");
        first_pb_step = 0;
        fprintf(rf, "    {\"level\": %d, \"design\": ", st->level);
        json_print_str(rf, st->design);
        fprintf(rf, ", \"ok\": %s, \"ms\": %.2f, \"verdict\": ", ok ? "true" : "false", ms);
        json_print_str(rf, verdict_line(res_txt, vline, sizeof(vline)));
        fprintf(rf, "}");
    }
    fprintf(rf, "\n  ],\n");

    /* Check whether appFw .text and static CP RAM returned to stock. A few live selector
     * registers are intentionally owned by menu callbacks and excluded only when their
     * writer is present and the retained value is one of that writer's documented states. */
    int appfw_text_restored = (n_putback > 0)
        ? (memcmp(stock_appfw_text, (const void *)(uintptr_t)(APPFW_BASE + text_off), text_len) == 0)
        : 1;
    uint32_t cp_diff_bytes = 0;
    uint64_t cp_diff_addr[16];
    uint8_t cp_diff_stock[16];
    uint8_t cp_diff_now[16];
    uint32_t cp_diff_recorded = 0;
    if (n_putback > 0) {
        int ff60p_menu_present = 0;
        for (uint32_t i = 0; i < g_nsteps; i++) {
            const struct plan_step *st = &g_steps[i];
            if (strcmp(st->kind, "APPLY") == 0 && strcmp(st->design, "ff60p_menu_c2_v1") == 0) {
                ff60p_menu_present = 1;
                break;
            }
        }
        uint32_t ff60_reg_now = *(const uint32_t *)(g_cp_ram + (0x00117000ULL - CP_LO));
        int ff60_live_mode = ff60p_menu_present &&
            (ff60_reg_now == 0x00000000U || ff60_reg_now == 0x46460000U ||
             ff60_reg_now == 0x46460001U || ff60_reg_now == 0x46460002U ||
             ff60_reg_now == 0x46460003U);
        uint32_t pb_reg_now = *(const uint32_t *)(g_cp_ram + (CP_PB_ASPECT_REG - CP_LO));
        int pb_reg_neutral = pb_bridge_present && (pb_reg_now == 0x50420000U);
        int fr_cc_inv = (g_cp_ram[0x02006b54ULL - CP_LO] == 0xffU && g_cp_ram[0x02006b55ULL - CP_LO] == 0xffU);
        int fr_gm_inv = (*(const uint32_t *)(g_cp_ram + (0x0206e5a0ULL - CP_LO)) == 0x000000feU);
        for (size_t k = 0; k < CP_SPAN; k++) {
            uint64_t cpa = CP_LO + k;
            if (cpa >= 0x00115780ULL && cpa < 0x00115784ULL) continue; /* volatile RAM OG mode register */
            if (pb_reg_neutral && cpa >= CP_PB_ASPECT_REG && cpa < CP_PB_ASPECT_REG + 4ULL) continue; /* volatile PB 16:9 neutral reg */
            if (ff60_live_mode && cpa >= 0x00117000ULL && cpa < 0x00117004ULL) continue; /* volatile FF 60p live mode selector */
            if (fr_cc_inv && cpa >= 0x02006b54ULL && cpa < 0x02006b56ULL) continue; /* Wave 19 Film Rolls ColorSwitch live-cache invalidation sentinel */
            if (fr_gm_inv && cpa >= 0x0206e5a0ULL && cpa < 0x0206e5a4ULL) continue; /* Wave 19 Film Rolls GamDirty live-cache invalidation sentinel */
            if (g_cp_ram[k] != cp_stock_copy[k]) {
                if (cp_diff_recorded < 16U) {
                    cp_diff_addr[cp_diff_recorded] = cpa;
                    cp_diff_stock[cp_diff_recorded] = cp_stock_copy[k];
                    cp_diff_now[cp_diff_recorded] = g_cp_ram[k];
                    cp_diff_recorded++;
                }
                cp_diff_bytes++;
            }
        }
        if (!appfw_text_restored || cp_diff_bytes != 0U || g_dmm_alloc_calls != g_dmm_free_calls) {
            all_ok = 0;
        }
    }

    double total_ms = now_ms() - t_total0;
    fprintf(rf, "  \"appfw_base\": \"0x%llx\",\n", (unsigned long long)APPFW_BASE);
    fprintf(rf, "  \"hal_stats\": {\"dmm_alloc\": %u, \"dmm_free\": %u, \"dma_read\": %u, \"dma_write\": %u, "
                "\"ccache\": %u, \"mktext_labels\": %u, \"pb_leaves_tested\": %u, \"pb_commits_executed\": %u},\n",
            g_dmm_alloc_calls, g_dmm_free_calls, g_dma_read_calls, g_dma_write_calls,
            g_ccache_calls, g_mktext_seq - 0x100U, pb_leaves_tested, pb_commits_executed);
    fprintf(rf, "  \"putback_clean\": {\"steps\": %u, \"steps_ok\": %u, \"appfw_text_restored\": %s, \"cp_diff_bytes\": %u, \"cp_diffs\": [",
            n_putback, n_putback_ok, appfw_text_restored ? "true" : "false", cp_diff_bytes);
    for (uint32_t i = 0; i < cp_diff_recorded; i++) {
        fprintf(rf, "%s{\"addr\": \"0x%08llx\", \"stock\": %u, \"now\": %u}",
                i ? ", " : "", (unsigned long long)cp_diff_addr[i], cp_diff_stock[i], cp_diff_now[i]);
    }
    fprintf(rf, "]},\n");
    fprintf(rf, "  \"all_ok\": %s,\n  \"total_guest_ms\": %.2f\n}\n",
            all_ok ? "true" : "false", total_ms);
    fclose(rf);

    free(stock_appfw_text);
    free(cp_stock_copy);
    close(g_devmem_fd);
    return all_ok ? 0 : 1;
}
