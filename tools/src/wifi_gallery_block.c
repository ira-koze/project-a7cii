/*
 * wifi_gallery_block.c — Wave 36: Direct On-Camera PIN-Gated 5 GHz Wi-Fi Browser
 *                        Gallery & Volatile RAM .cube LUT Uploader (`wifi_gallery_c2_v1`)
 *                        Level 37 Freestanding PIC Block (AArch64 Cortex-A53)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A23040 (didx=0x0238, grp=559, sid=0x06B5, Tab 5 Group 2 [Network],
 *                  stmv=(1,1), iconless, en9=0->1, nrows=16->6, 0 parent container leaks!)
 *   - Native Rows: 6 exclusive iconless rows 0x059EB598..0x059EB9E7 (aliases 2372..2377):
 *                    Row 0 (2372): "Off"
 *                    Row 1 (2373): "Start Gallery :8088"
 *                    Row 2 (2374): "Gallery + LUT Upload"
 *                    Row 3 (2375): "Rotate Session PIN"
 *                    Row 4 (2376): "Show PIN / IP"
 *                    Row 5 (2377): "Self-Test Loopback"
 *   - AP RX Cave : 0 B appFw.so RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - Security   : Fresh CSPRNG 6-digit PIN (getrandom / /dev/urandom), constant-time verify,
 *                  5-strike brute-force lockout (429), HttpOnly SameSite=Strict session cookie,
 *                  strict filename allowlist, symlink/traversal/control-char blocking, XSS-safe
 *                  JSON & DOM rendering, zero external CDNs, zero X-Forwarded-For trust.
 *   - Storage    : Strict 0-NAND Ver. 2.01 libInfraFsys.so Fsys_* (/dev/mmca & /dev/mmcb ONLY,
 *                  Fsys_GetMountDrives cross-check, fail closed if drv==0, GOT guard 0x05BC1C10,
 *                  <= 3 simultaneous SD FDs, 0xC30 FindFirst ctx in lazy anon mmap off stack;
 *                  POSIX fallback STRICTLY ONLY when libInfraFsys.so absent in host/QEMU!).
 *   - LUT Upload : Optional authenticated POST /api/lut (<= 256 KB validated .cube) staged
 *                  strictly in volatile RAM (+ /tmp_lut/ ONLY if statfs proves TMPFS/RAMFS; 0 NAND!).
 *   - Safety     : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE,
 *                  0 .data.rel.ro*, 0 Section 1B ptrs, 0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith,
 *                  lock-free wgal_get(), <= 65,520 B .so, DT_SONAME=libJit.so!
 */
#include "wifi_gallery_core.h"

typedef wg_u8  u8;
typedef wg_u16 u16;
typedef wg_u32 u32;
typedef wg_u64 u64;
typedef wg_i32 i32;
#ifndef HOST_TEST
typedef long      i64;
#else
typedef long long i64;
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

struct wgal_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "wifi_gallery_pool.h"
#else
#ifndef WGAL_NLABELS
#define WGAL_NLABELS 7u
#define WGAL_LEAF_SID 0x06DAu
static const u32 WGAL_ALIASES[WGAL_NROWS] = { 1496u, 1497u, 1498u, 1499u, 1500u, 1501u };
#endif
#endif

#include "ux_toast_bus.h"
#include "fsys_sd_common.h"
#include "natv_card_bus.h"

#define UX_SRC_WGAL           44u

#define WG_WORKER_STOPPED     0u
#define WG_WORKER_STARTING    1u
#define WG_WORKER_RUNNING     2u

/* Verified Ver. 2.01 eSOL PrFILE2 Fsys constants */
#define WG_FSYS_ATTR_ALL      0x80u
#define WG_FSYS_O_RDONLY      0x01u
#define WG_FSYS_CHUNK_MAX     32768u

/* Verified Linux AArch64 ABI syscall numbers & flags (proven on QEMU Cortex-A53) */
#define WG_AT_FDCWD           (-100L)
#define WG_NR_IOCTL           29L
#define WG_NR_MKDIRAT         34L
#define WG_NR_STATFS          43L
#define WG_NR_OPENAT          56L
#define WG_NR_CLOSE           57L
#define WG_NR_GETDENTS64      61L
#define WG_NR_LSEEK           62L
#define WG_NR_READ            63L
#define WG_NR_WRITE           64L
#define WG_NR_PWRITE64        68L
#define WG_NR_PPOLL           73L
#define WG_NR_FSTAT           80L
#define WG_NR_NANOSLEEP       101L
#define WG_NR_CLOCK_GETTIME   113L
#define WG_NR_SOCKET          198L
#define WG_NR_BIND            200L
#define WG_NR_LISTEN          201L
#define WG_NR_CONNECT         203L
#define WG_NR_GETSOCKNAME     204L
#define WG_NR_SETSOCKOPT      208L
#define WG_NR_MUNMAP          215L
#define WG_NR_MMAP            222L
#define WG_NR_ACCEPT4         242L
#define WG_NR_GETRANDOM       278L

#define WG_O_RDONLY           0x0000L
#define WG_O_WRONLY           0x0001L
#define WG_O_RDWR             0x0002L
#define WG_O_CREAT            0x0040L
#define WG_O_TRUNC            0x0200L
#define WG_O_NONBLOCK         0x0800L
#define WG_O_DIRECTORY        0x4000L
#define WG_O_NOFOLLOW         0x8000L

#define WG_AF_UNIX            1
#define WG_AF_INET            2
#define WG_SOCK_STREAM        1
#define WG_SOCK_DGRAM         2
#define WG_SOCK_NONBLOCK      0x0800
#define WG_SOCK_CLOEXEC       0x80000
#define WG_SOL_SOCKET         1
#define WG_SO_REUSEADDR       2
#define WG_SO_SNDBUF          7
#define WG_IPPROTO_TCP        6
#define WG_TCP_NODELAY        1
#define WG_SIOCGIFCONF        0x8912L
#define WG_SIOCGIFFLAGS       0x8913L
#define WG_SIOCGIFADDR        0x8915L
#define WG_IFF_UP             0x0001u
#define WG_IFF_LOOPBACK       0x0008u
#define WG_IFF_RUNNING        0x0040u
#define WG_CLOCK_MONOTONIC    1L

#define WG_POLLIN             0x0001
#define WG_POLLOUT            0x0004
#define WG_POLLERR            0x0008
#define WG_POLLHUP            0x0010

#define WG_TMPFS_MAGIC        0x01021994ULL
#define WG_RAMFS_MAGIC        0x858458F6ULL
#define WG_S_IFMT             0170000u
#define WG_S_IFREG            0100000u

/* Standardized 64-byte Level 37 PIC block header (reclaim_pb_loader L38 invokes +0x34!) */
struct wgal_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: wgal_worker_main */
    u32 e_putback;      /* +0x34: wgal_putback (invoked by reclaim_pb_loader L38!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct wgal_hdr) == 0x40u, "wgal_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct wgal_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct wgal_hdr, e_worker)  == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct wgal_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct wgal_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by Off / L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 req_mode;           /* +0x24 (dw[9]): requested row 0..5 */
    u32 active_mode;        /* +0x28 (dw[10]): active mode 0..2 */
    u32 mmap_live;          /* +0x2c (dw[11]): strictly 0 when Off / L38! */
    u32 open_sd_fds;        /* +0x30 (dw[12]): strictly <= 3, 0 when idle! */
    u32 peak_sd_fds;        /* +0x34 (dw[13]) */
    u32 http_reqs_total;    /* +0x38 (dw[14]) */
    u32 http_reqs_ok;       /* +0x3c (dw[15]) */
    u32 http_reqs_denied;   /* +0x40 (dw[16]) */
    u32 lut_uploads_ok;     /* +0x44 (dw[17]) */
    u32 bytes_streamed_kb;  /* +0x48 (dw[18]) */
    u32 selftest_ok;        /* +0x4c (dw[19]) */

    /* Control, networking & volatile LUT slot metadata */
    u32 ui_mode;
    u32 req_seq;
    u32 req_seen;
    u32 worker_spawns;
    u32 worker_exits;
    u32 listen_port;        /* 0 -> WGAL_DEFAULT_PORT (8088); host test can pass ephemeral port */
    u32 bind_ipv4_be;       /* 0 = INADDR_ANY; host test sets 127.0.0.1 */
    u32 actual_port;        /* bound TCP port (host byte order) */
    u32 server_ready;       /* 1 once listening socket is bound & accepting */
    u32 lut_enabled;        /* 1 when Row 2 Gallery + LUT Upload active */
    u32 fsys_inited;
    u32 fsys_avail;
    u32 fsys_drv;
    u32 toasts_posted;
    u32 so_sndbuf_applied;
    u32 staged_lut_magic;   /* WGAL_LUT_MAGIC once a valid .cube is staged in RAM */
    u32 staged_lut_len;
    u32 staged_lut_size;    /* LUT_3D_SIZE (2..65) */
    u32 staged_lut_crc32;
    u32 staged_lut_seq;
    u32 staged_lut_tmpfs_ok;
    u32 reserved0;

    struct wgal_auth_state auth;

    char ip_str[16];
    char staged_lut_name[64];
    char staged_lut_title[48];
    char last_toast[48];
    char test_sd_root[96];  /* Host/QEMU test root override ONLY when HOST_TEST defined */
    char test_tmp_lut[96];  /* Host/QEMU tmpfs lut dir override ONLY when HOST_TEST defined */

    void *fsys_fn[8]; /* 0:GetMountDrives 1:GetDriveLetter 2:FindFirst 3:FindNext 4:Open 5:Close 6:Read 7:Seek */
    u64   libobj_base;
    u64   rec_labels[2u * WGAL_NLABELS];

    /* Wave 41 NATV interactive card/pill state (strictly appended after peer offsets!) */
    u32   natv_action_seq;
    u32   natv_minimized;
    u32   clients_active;
    u32   natv_publishes;
    char  iface_str[16];
    /* Wave 45 live Wi-Fi link & SSID telemetry (strictly appended after all prior offsets!) */
    u32   wifi_up;
    u32   wifi_polls;
    char  ssid_str[36];
};

_Static_assert(__builtin_offsetof(struct wgal_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct wgal_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct wgal_data, mmap_live)    == 0x2cu, "dw[11] mmap_live");
_Static_assert(__builtin_offsetof(struct wgal_data, open_sd_fds)  == 0x30u, "dw[12] open_sd_fds");
_Static_assert(__builtin_offsetof(struct wgal_data, actual_port)  == 0x6cu, "peer actual_port");
_Static_assert(__builtin_offsetof(struct wgal_data, auth)         == 0xa8u, "peer auth");
_Static_assert(__builtin_offsetof(struct wgal_data, ip_str)       == 0xf8u, "peer ip_str");
_Static_assert(sizeof(struct wgal_data) <= 4096u, "wgal_data must fit in 4 KB control page");

/* Directory entry record (used during safe bounded folder listing) */
struct wgal_list_entry {
    char name[64];
    u64  size;
    u8   is_dir;
    u8   pad[7];
};

/* Lazy anonymous mmap worker workspace (~580 KB; allocated ONLY while server active, wiped+unmapped on Off/L38!) */
struct wgal_workspace {
    u8 fsys_find_ctx[0xC30u];                 /* Strictly off stack (Fsys_FindFirst memsets 0xC28 B!) */
    u8 dirent_buf[4096u];                     /* POSIX fallback getdents64 buffer */
    u8 req_buf[WGAL_MAX_REQ_HDR];             /* HTTP header receive buffer */
    u8 io_buf[WGAL_STREAM_CHUNK];             /* 32 KiB streaming file chunk buffer */
    char resp_buf[16384u];                    /* JSON/HTTP response builder buffer */
    struct wgal_list_entry entries[WGAL_MAX_LIST_ENTRIES];
    u8 lut_buf[WGAL_MAX_LUT_BYTES];           /* 256 KiB volatile RAM staged .cube slot (0 NAND!) */
    u8 lut_rx_buf[WGAL_MAX_LUT_BYTES];        /* 256 KiB staging rx buffer (atomic validate before commit) */
};
#define WG_WORKSPACE_MMAP_BYTES (((sizeof(struct wgal_workspace)) + 4095ULL) & ~4095ULL)

/* Compact, standalone, zero-CDN, XSS-safe consumer mobile gallery + swipeable Lightbox served at GET / */
static const char WGAL_INDEX_HTML[] =
"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>a7C II<"
"/title><style>*{box-sizing:border-box}body{margin:0;background:#090b0f;color:#eee;font:14px/1.4 system-ui,sans-serif}.fl,.h,.lm{display:flex"
";align-items:center}.fl{gap:8px}.h,.lm{position:relative;justify-content:center}.sp{flex:1}.w{max-width:1080px;margin:0 auto;padding:12px}.b"
",.c{margin:0 0 10px}.b{flex-wrap:wrap}.t,.lt{padding:10px 12px;border-bottom:1px solid #222}.t{position:sticky;top:0;z-index:9;background:#0"
"90b0ff0}.bx,.sg,input,button,.a{background:#151a24;color:#eee;border:1px solid #272e3b;border-radius:10px}.bx{background:#12161f;border-radi"
"us:12px}.sg{display:inline-flex;border-radius:99px;padding:3px}.sg button{border:0;background:none;border-radius:99px;padding:5px 12px}.sg ."
"on{background:#eee;color:#090b0f}input,button,.a{padding:7px 11px;font:inherit;text-decoration:none;cursor:pointer}.p{background:#f97316;bor"
"der-color:#f97316;color:#fff}button:disabled{opacity:.4}.sm{padding:5px 9px;font-size:12px}.sg button,.p,.n{font-weight:600}.m,.em,.sg butto"
"n{color:#9aa}.au{max-width:320px;margin:10vh auto;padding:20px;text-align:center}.au input,.au button{width:100%}.au input{margin:12px 0 9px"
";font:700 22px monospace;letter-spacing:.3em;text-align:center}.c{padding:10px}.g{display:grid;grid-template-columns:repeat(auto-fill,minmax"
"(148px,1fr));gap:10px}.i{overflow:hidden}.h{aspect-ratio:4/3;background:#0c0f15;cursor:pointer;overflow:hidden}.h img{width:100%;height:100%"
";object-fit:cover}.em{font:700 12px/1 inherit}.d{position:absolute;top:6px;right:6px;font:700 10px/1.2 inherit;padding:2px 6px;border-radius"
":6px;background:#000b;border:1px solid #333}.raw{color:#fbbf24}.mp4{color:#fb923c}.dir,.o{color:#34d399}.f{padding:7px 9px;gap:6px}.in{min-w"
"idth:0;flex:1}.n{font-size:12px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}.m{font-size:11px}.e{color:#f87171}.x{display:none"
"!important}.lb{position:fixed;inset:0;z-index:99;background:#05070af5;display:flex;flex-direction:column}.lm{flex:1;min-height:0;padding:8px"
"}.lm img,.lm video{max-width:100%;max-height:100%;object-fit:contain;border-radius:6px}.nv{position:absolute;top:50%;transform:translateY(-5"
"0%);width:36px;height:36px;border-radius:50%;background:#12161fcc;font-size:19px;padding:0}.np{left:8px}.nn{right:8px}</style></head><body><"
"div class=\"t fl\"><b><span class=\"o\">&#9679;</span> a7C II</b><span id=\"st\" class=\"m\"></span><span class=\"sp\"></span><button id=\"bo\" class=\"s"
"m x\">Lock</button></div><div class=\"w\"><div id=\"lg\" class=\"au bx\"><h3>Wi-Fi Gallery</h3><div class=\"m\">6-digit camera PIN</div><input id=\"pn"
"\" inputmode=\"numeric\" maxlength=\"6\" placeholder=\"000000\"><button id=\"btnGo\" type=\"button\" class=\"p\">Unlock</button><div id=\"lm\" class=\"m\"></"
"div></div><div id=\"ap\" class=\"x\"><div class=\"fl b\"><div class=\"sg\"><button id=\"bd\" class=\"on\">Photos</button><button id=\"bc\">Videos</button>"
"</div><button id=\"bt\" class=\"sm x\">LUT</button><span class=\"sp\"></span><span id=\"cn\" class=\"m\"></span></div><div id=\"lu\" class=\"c bx x\"><div"
" class=\"fl\"><input id=\"lf\" type=\"file\" accept=\".cube\"><button id=\"bl\" class=\"p sm\">Stage</button><span id=\"lmg\" class=\"m\">256KB</span></div>"
"</div><div id=\"cr\" class=\"fl b\"></div><div id=\"ls\" class=\"g\"></div></div></div><div id=\"lb\" class=\"lb x\"><div class=\"lt fl\"><div class=\"in\">"
"<div id=\"lN\" class=\"n\"></div><div id=\"lM\" class=\"m\"></div></div><a id=\"lD\" class=\"a p sm\" download>Save</a><button id=\"lX\" class=\"sm\">X</but"
"ton></div><div id=\"lS\" class=\"lm\"><button id=\"lP\" class=\"nv np\">&#8249;</button><div id=\"lB\" class=\"lm\"></div><button id=\"lN2\" class=\"nv nn\""
">&#8250;</button></div></div><script>(function(){const D=document,$=i=>D.getElementById(i),ec=encodeURIComponent,tg=(i,c,v)=>$(i).classList."
"toggle(c,v),hd=(i,v)=>tg(i,\"x\",v),tx=(i,s)=>$(i).textContent=s,oc=(i,f)=>$(i).onclick=f,sm=(i,s,c)=>{tx(i,s);$(i).className=c;},cc=(t,c,s)=>"
"{let e=D.createElement(t);if(c)e.className=c;if(s)e.textContent=s;return e;},api=(u,o)=>fetch(u,{credentials:\"same-origin\",...o}),qs=(r,d)=>"
"\"?root=\"+ec(r)+(d?\"&dir=\"+ec(d):\"\"),fz=n=>n<1024?n+\" B\":n<1048576?(n/1024).toFixed(1)+\" KB\":(n/1048576).toFixed(1)+\" MB\";let cr=\"dcim\",cd=\"\""
",ms=[],li=-1,sx=0;const cl=()=>{hd(\"lb\",1);tx(\"lB\",\"\");li=-1;};const sl=m=>{hd(\"lg\",0);hd(\"ap\",1);hd(\"bo\",1);tx(\"st\",\"\");cl();sm(\"lm\",m||\"\","
"m?\"m e\":\"m\");};function ol(i){if(i<0||i>=ms.length)return;li=i;let t=ms[i];tx(\"lN\",t.n);tx(\"lM\",(i+1)+\"/\"+ms.length+\" · \"+fz(t.s));$(\"lD\").h"
"ref=t.u;$(\"lD\").download=t.n;tx(\"lB\",\"\");let e=cc(t.v?\"video\":\"img\");if(t.v){e.controls=1;e.playsInline=1;}else e.alt=t.n;e.src=t.u;$(\"lB\")."
"append(e);hd(\"lP\",ms.length<2);hd(\"lN2\",ms.length<2);hd(\"lb\",0);}const mv=d=>li>=0&&ms.length&&ol((li+d+ms.length)%ms.length);async function"
" ck(){let r=await api(\"/api/status\");if(!r.ok)return sl();let j=await r.json();hd(\"lg\",1);hd(\"ap\",0);hd(\"bo\",0);tx(\"st\",\"SD \"+j.drive+(j.lut"
"_upload_enabled?\" · LUT\":\"\"));hd(\"bt\",!j.lut_upload_enabled);if(!j.lut_upload_enabled)hd(\"lu\",1);ll(cr,cd);}async function ll(rt,dr){cr=rt;c"
"d=dr||\"\";ms=[];tx(\"cr\",\"\");tx(\"ls\",\"\");tx(\"cn\",\"...\");tg(\"bd\",\"on\",rt===\"dcim\");tg(\"bc\",\"on\",rt===\"clip\");if(cd){let b=cc(\"button\",\"sm\",\"Bac"
"k\");b.onclick=()=>ll(\"dcim\",\"\");$(\"cr\").append(b);}$(\"cr\").append(cc(\"span\",\"m\",rt===\"dcim\"?\"/DCIM\"+(cd?\"/\"+cd:\"\"):\"/M4ROOT/CLIP\"));let r=aw"
"ait api(\"/api/list\"+qs(rt,cd));if(r.status===401||r.status===429)return sl(\"Expired\");let j=await r.json();if(!r.ok){tx(\"cn\",\"\");return $(\"l"
"s\").append(cc(\"div\",\"e\",j.error||\"Err\"));}let es=j.entries||[];tx(\"cn\",es.length+(es.length===1?\" item\":\" items\"));if(!es.length)return $(\"l"
"s\").append(cc(\"div\",\"m\",\"No files\"));es.forEach(t=>{let c=cc(\"div\",\"i bx\"),th=cc(\"div\",\"h\"),ft=cc(\"div\",\"f fl\"),inf=cc(\"div\",\"in\");inf.appen"
"d(cc(\"div\",\"n\",t.name));if(t.is_dir){th.append(cc(\"span\",\"em\",\"FOLDER\"),cc(\"span\",\"d dir\",\"DIR\"));th.onclick=()=>ll(\"dcim\",t.name);inf.appen"
"d(cc(\"div\",\"m\",\"Open\"));ft.append(inf);}else{let u=\"/api/file\"+qs(rt,cd)+\"&name=\"+ec(t.name),m=/\\.([a-z0-9]+)$/i.exec(t.name),ex=m?m[1].toUp"
"perCase():\"FILE\",ig=/\\.jpe?g$/i.test(t.name),vd=/\\.mp4$/i.test(t.name);if(ig||vd){let k=ms.push({n:t.name,s:t.size||0,u,v:vd})-1;th.onclick="
"()=>ol(k);}if(ig){let im=cc(\"img\");im.loading=\"lazy\";im.src=u;th.append(im);}else th.append(cc(\"span\",\"em\",vd?\"MP4\":ex));th.append(cc(\"span\""
",\"d\"+(/^(ARW|DNG|RAW)$/.test(ex)?\" raw\":vd?\" mp4\":\"\"),ex));inf.append(cc(\"div\",\"m\",fz(t.size||0)));let a=cc(\"a\",\"a sm\",\"Save\");a.href=u;a.do"
"wnload=t.name;ft.append(inf,a);}c.append(th,ft);$(\"ls\").append(c);});}async function doAuth(p){let b=$(\"btnGo\");if(!/^\\d{6}$/.test(p))return"
" sl(\"6-digit PIN\");b.disabled=1;sm(\"lm\",\"Unlocking...\",\"m\");try{let r=await api(\"/api/auth\",{method:\"POST\",headers:{\"X-Gallery-Pin\":p}});if("
"r.ok){$(\"pn\").value=\"\";await ck();}else sl(r.status===429?\"Locked\":r.status===403?\"Blocked 403\":\"Bad PIN\");}catch{sl(\"Offline\");}finally{b.d"
"isabled=0;}}oc(\"btnGo\",()=>doAuth($(\"pn\").value.trim()));$(\"pn\").onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();doAuth($(\"pn\").value.t"
"rim());}};oc(\"bd\",()=>ll(\"dcim\",\"\"));oc(\"bc\",()=>ll(\"clip\",\"\"));oc(\"bt\",()=>tg(\"lu\",\"x\"));oc(\"bo\",async()=>{try{await api(\"/api/logout\",{met"
"hod:\"POST\"});}catch{}sl(\"Locked\");});oc(\"lX\",cl);oc(\"lP\",()=>mv(-1));oc(\"lN2\",()=>mv(1));oc(\"lS\",e=>(e.target===$(\"lS\")||e.target===$(\"lB\"))"
"&&cl());$(\"lS\").ontouchstart=e=>sx=e.touches?.[0]?.clientX||0;$(\"lS\").ontouchend=e=>{let d=(e.changedTouches?.[0]?.clientX||sx)-sx;if(Math.a"
"bs(d)>45)mv(d<0?1:-1);};D.onkeydown=e=>{if(li<0)return;if(e.key===\"Escape\")cl();if(e.key===\"ArrowLeft\")mv(-1);if(e.key===\"ArrowRight\")mv(1);"
"};oc(\"bl\",async()=>{let f=$(\"lf\").files?.[0];if(!f)return;if(f.size>262144)return sm(\"lmg\",\">256KB\",\"m e\");try{let r=await api(\"/api/lut?nam"
"e=\"+ec(f.name),{method:\"POST\",body:await f.arrayBuffer()});let j=await r.json().catch(()=>({}));sm(\"lmg\",r.ok?\"OK \"+j.name:\"Err \"+(j.error||"
"r.status),r.ok?\"m o\":\"m e\");}catch{sm(\"lmg\",\"Failed\",\"m e\");}});(async()=>{let q=new URLSearchParams(location.search).get(\"pin\");if(q&&/^\\d{"
"6}$/.test(q)){try{history.replaceState(null,\"\",\"/\");}catch{}return doAuth(q);}try{await ck();}catch{sl(\"6-digit PIN\");}})();})();</script></"
"body></html>";

/* =========================================================================
 * Platform Abstraction: Raw AArch64 Syscalls (Target) vs POSIX (Host/QEMU Test)
 * ========================================================================= */
#ifndef HOST_TEST

__attribute__((section(".text.0hdr"), used, visibility("hidden")))
const volatile struct wgal_hdr H = {
    WGAL_MAGIC, WGAL_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, WGAL_NROWS, 0u, 0u, { 0u, 0u }
};

static inline volatile struct wgal_data *D(void) {
    return (volatile struct wgal_data *)(u64)H.data;
}

static inline i64 wg_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static inline void wg_sleep_ms(u32 ms) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec  = (i64)(ms / 1000u);
    ts.tv_nsec = (i64)((ms % 1000u) * 1000000u);
    (void)wg_sc6(WG_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static inline u64 wg_now_ms(void) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec = 0; ts.tv_nsec = 0;
    if (wg_sc6(WG_NR_CLOCK_GETTIME, WG_CLOCK_MONOTONIC, (i64)(u64)&ts, 0, 0, 0, 0) == 0) {
        return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
    }
    return 0ULL;
}

static inline void *wg_anon_mmap(volatile struct wgal_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 r = wg_sc6(WG_NR_MMAP, 0, (i64)sz, 3, 0x22, -1, 0);
    if (r < 0 && r > -4096) return (void *)0;
    if ((u64)r < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)(u64)r;
}

static inline void wg_anon_munmap(volatile struct wgal_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)wg_sc6(WG_NR_MUNMAP, (i64)(u64)p, (i64)sz, 0, 0, 0, 0);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

static inline int wg_get_entropy(u8 *out, u32 len) {
    i64 r = wg_sc6(WG_NR_GETRANDOM, (i64)(u64)out, (i64)len, 0, 0, 0, 0);
    if (r == (i64)len) return 1;
    static const char s_urnd[] = "/dev/urandom";
    i64 fd = wg_sc6(WG_NR_OPENAT, WG_AT_FDCWD, (i64)(u64)s_urnd, WG_O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0;
    u32 got = 0u;
    while (got < len) {
        i64 n = wg_sc6(WG_NR_READ, fd, (i64)(u64)(out + got), (i64)(len - got), 0, 0, 0);
        if (n <= 0) break;
        got += (u32)n;
    }
    (void)wg_sc6(WG_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return (got == len) ? 1 : 0;
}

static inline int wg_sys_close(int fd) {
    return (fd >= 0) ? (int)wg_sc6(WG_NR_CLOSE, fd, 0, 0, 0, 0, 0) : 0;
}
static inline i64 wg_sys_read(int fd, void *buf, u32 n) {
    return wg_sc6(WG_NR_READ, fd, (i64)(u64)buf, (i64)n, 0, 0, 0);
}
static inline i64 wg_sys_write(int fd, const void *buf, u32 n) {
    return wg_sc6(WG_NR_WRITE, fd, (i64)(u64)buf, (i64)n, 0, 0, 0);
}
static inline int wg_sys_openat(int dfd, const char *path, i64 flags, i64 mode) {
    return (int)wg_sc6(WG_NR_OPENAT, dfd, (i64)(u64)path, flags, mode, 0, 0);
}
static inline i64 wg_sys_lseek(int fd, i64 off, int whence) {
    return wg_sc6(WG_NR_LSEEK, fd, off, whence, 0, 0, 0);
}
static inline i64 wg_sys_getdents64(int fd, void *buf, u32 n) {
    return wg_sc6(WG_NR_GETDENTS64, fd, (i64)(u64)buf, (i64)n, 0, 0, 0);
}
static inline int wg_sys_fstat_reg_size(int fd, u64 *out_size) {
    u8 sb[128];
    wgal_zero(sb, sizeof(sb));
    if (wg_sc6(WG_NR_FSTAT, fd, (i64)(u64)sb, 0, 0, 0, 0) != 0) return 0;
    u32 st_mode = *(const u32 *)(const void *)(sb + 16u);
    i64 st_size = *(const i64 *)(const void *)(sb + 48u);
    if ((st_mode & WG_S_IFMT) != WG_S_IFREG || st_size < 0) return 0;
    *out_size = (u64)st_size;
    return 1;
}
static inline int wg_sys_is_ramfs_dir(const char *path) {
    u64 sfs[16];
    wgal_zero(sfs, sizeof(sfs));
    if (wg_sc6(WG_NR_STATFS, (i64)(u64)path, (i64)(u64)sfs, 0, 0, 0, 0) != 0) return 0;
    return (sfs[0] == WG_TMPFS_MAGIC || sfs[0] == WG_RAMFS_MAGIC) ? 1 : 0;
}
static inline int wg_sys_socket(int dom, int typ, int proto) {
    return (int)wg_sc6(WG_NR_SOCKET, dom, typ, proto, 0, 0, 0);
}
static inline int wg_sys_setsockopt(int fd, int lvl, int opt, const void *val, u32 len) {
    return (int)wg_sc6(WG_NR_SETSOCKOPT, fd, lvl, opt, (i64)(u64)val, (i64)len, 0);
}
static inline int wg_sys_bind(int fd, const void *addr, u32 len) {
    return (int)wg_sc6(WG_NR_BIND, fd, (i64)(u64)addr, (i64)len, 0, 0, 0);
}
static inline int wg_sys_listen(int fd, int backlog) {
    return (int)wg_sc6(WG_NR_LISTEN, fd, backlog, 0, 0, 0, 0);
}
static inline int wg_sys_connect(int fd, const void *addr, u32 len) {
    return (int)wg_sc6(WG_NR_CONNECT, fd, (i64)(u64)addr, (i64)len, 0, 0, 0);
}
static inline int wg_sys_getsockname(int fd, void *addr, u32 *len) {
    return (int)wg_sc6(WG_NR_GETSOCKNAME, fd, (i64)(u64)addr, (i64)(u64)len, 0, 0, 0);
}
static inline int wg_sys_accept4(int fd, void *addr, u32 *len, int flags) {
    return (int)wg_sc6(WG_NR_ACCEPT4, fd, (i64)(u64)addr, (i64)(u64)len, flags, 0, 0);
}
static inline int wg_sys_poll1(int fd, i32 events, u32 timeout_ms, i32 *out_revents) {
    struct { i32 fd; wg_u16 events; wg_u16 revents; } pfd;
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    pfd.fd = fd;
    pfd.events = (u16)events;
    pfd.revents = 0u;
    ts.tv_sec = (i64)(timeout_ms / 1000u);
    ts.tv_nsec = (i64)((timeout_ms % 1000u) * 1000000u);
    i64 r = wg_sc6(WG_NR_PPOLL, (i64)(u64)&pfd, 1, (i64)(u64)&ts, 0, 8, 0);
    if (out_revents) *out_revents = (i32)pfd.revents;
    return (int)r;
}
static inline int wg_sys_ioctl(int fd, u64 req, void *arg) {
    return (int)wg_sc6(WG_NR_IOCTL, fd, (i64)req, (i64)(u64)arg, 0, 0, 0);
}

static int wg_check_words(u64 addr, const u32 *exp, u32 n) {
    if (addr < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; ++i) if (p[i] != exp[i]) return 0;
    return 1;
}

static dlsym_t wg_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (!wg_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static void wg_request_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!wg_check_words(H.base + APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) return;
    u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
        *(volatile u32 *)dsb_va = 1u;
    }
}

static void wg_post_toast(volatile struct wgal_data *d, u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    if (d && msg) {
        (void)wgal_app_str((char *)d->last_toast, 0u, (u32)sizeof(d->last_toast), msg);
        d->toasts_posted++;
    }
    if (H.base >= 0x10000ULL && msg) {
        (void)ux_post_toast(H.base, UX_SRC_WGAL, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
        wg_request_redraw();
    }
}

static inline volatile struct natv_bus *wg_natv_bus(void) {
    return natv_discover_bus((natv_u64)H.base);
}

#else
/* Host / QEMU unit & loopback test shims provided by test_wifi_gallery_v1.c */
static struct wgal_data *g_host_wgal_d;
static struct wgal_hdr   H;
static inline volatile struct wgal_data *D(void) { return g_host_wgal_d; }
static inline void wg_request_redraw(void) {}
static inline volatile struct natv_bus *wg_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
static void  wg_sleep_ms(u32 ms);
static u64   wg_now_ms(void);
static void *wg_anon_mmap(volatile struct wgal_data *d, u64 bytes);
static void  wg_anon_munmap(volatile struct wgal_data *d, void *p, u64 bytes);
static int   wg_get_entropy(u8 *out, u32 len);
static int   wg_sys_close(int fd);
static i64   wg_sys_read(int fd, void *buf, u32 n);
static i64   wg_sys_write(int fd, const void *buf, u32 n);
static int   wg_sys_openat(int dfd, const char *path, i64 flags, i64 mode);
static i64   wg_sys_lseek(int fd, i64 off, int whence);
static i64   wg_sys_getdents64(int fd, void *buf, u32 n);
static int   wg_sys_fstat_reg_size(int fd, u64 *out_size);
static int   wg_sys_is_ramfs_dir(const char *path);
static int   wg_sys_socket(int dom, int typ, int proto);
static int   wg_sys_setsockopt(int fd, int lvl, int opt, const void *val, u32 len);
static int   wg_sys_bind(int fd, const void *addr, u32 len);
static int   wg_sys_listen(int fd, int backlog);
static int   wg_sys_connect(int fd, const void *addr, u32 len);
static int   wg_sys_getsockname(int fd, void *addr, u32 *len);
static int   wg_sys_accept4(int fd, void *addr, u32 *len, int flags);
static int   wg_sys_poll1(int fd, i32 events, u32 timeout_ms, i32 *out_revents);
static int   wg_sys_ioctl(int fd, u64 req, void *arg);
static void  wg_post_toast(volatile struct wgal_data *d, u32 prio, u32 accent, u32 dur_ms, const char *msg);
#endif

__attribute__((unused))
static const char *wg_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) {
        while (*tbl != '\0') tbl++;
        tbl++;
        idx--;
    }
    return tbl;
}

static u32 wg_alias_to_row(int alias) {
    for (u32 i = 0u; i < WGAL_NROWS; ++i) {
        if ((int)WGAL_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static inline u16 wg_htons(u16 v) {
    return (u16)(((v & 0x00FFu) << 8u) | ((v & 0xFF00u) >> 8u));
}

/* =========================================================================
 * Runtime Label Registration (libObj.so ResourceManager::makeText)
 * ========================================================================= */
#ifndef HOST_TEST
static u32 wg_label_init_once(volatile struct wgal_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    dlsym_t sym = wg_get_dlsym();
    if (!sym) return 0u;
    u64 a  = (u64)sym((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!wg_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !wg_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    d->libobj_base = lb;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[WGAL_NLABELS];
    for (u32 i = 0u; i < WGAL_NLABELS; ++i) {
        u32 cur_a = *(const volatile u32 *)(H.base + WGAL_LABELS[i].va_a);
        if (!(cur_a == WGAL_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (WGAL_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + WGAL_LABELS[i].va_b);
            if (!(cur_b == WGAL_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, WGAL_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    int fd = wg_sys_openat((int)WG_AT_FDCWD, s_pm, WG_O_RDWR, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < WGAL_NLABELS; ++i) {
        volatile u32 v = ids[i];
        if (wg_sc6(WG_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + WGAL_LABELS[i].va_a), 0, 0) != 4) {
            code = 5u; break;
        }
        if (WGAL_LABELS[i].va_b) {
            if (wg_sc6(WG_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + WGAL_LABELS[i].va_b), 0, 0) != 4) {
                code = 5u; break;
            }
        }
    }
    (void)wg_sys_close(fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void wg_ensure_labels(volatile struct wgal_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = wg_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}
#endif

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so Read-Only SD Layer (<= 3 FDs!)
 * POSIX fallback STRICTLY ONLY when libInfraFsys.so is absent (host/QEMU!).
 * ========================================================================= */
struct wg_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

struct wg_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
    u64   size;
};

__attribute__((noinline))
static void wg_fsys_init(volatile struct wgal_data *d) {
    if (d->fsys_inited) return;
#ifndef HOST_TEST
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Seek\0";
    static const u32 plt_offs[8] = {
        0u, 0x0165d660u, 0x0165d610u, 0x0165f550u,
        0x0165e3f0u, 0x0165fa20u, 0x0165dcc0u, 0x0165e460u
    };
    dlsym_t dl = wg_get_dlsym();
    if (dl) {
        for (u32 i = 0u; i < 8u; ++i) {
            d->fsys_fn[i] = dl((void *)0, wg_zstr_nth(syms_z, i));
        }
        /* Verified Ver. 2.01 appFw.so PLT fallbacks (guarded by br x17 == 0xD61F0220) */
        for (u32 i = 1u; i < 8u; ++i) {
            if (!d->fsys_fn[i] && plt_offs[i] != 0u &&
                *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
                d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
            }
        }
    }
    /* Strict 0-NAND contract: Fsys_GetMountDrives optional; require Fsys_GetDriveLetter + read core */
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7]) ? 1u : 0u;
#else
    /* In HOST_TEST, fsys_fn/fsys_avail may be injected by mock tests; leave untouched if pre-set */
    if (!d->fsys_avail) d->fsys_avail = 0u;
#endif
    d->fsys_inited = 1u;
}

static int wg_sd_fd_acquire(volatile struct wgal_data *d) {
    u32 cur = __atomic_load_n(&d->open_sd_fds, __ATOMIC_ACQUIRE);
    while (cur < WGAL_MAX_SD_FDS) {
        if (__atomic_compare_exchange_n(&d->open_sd_fds, &cur, cur + 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (cur + 1u > d->peak_sd_fds) d->peak_sd_fds = cur + 1u;
            return 1;
        }
    }
    d->err = WGAL_ERR_FD_LIMIT;
    return 0;
}

static void wg_sd_fd_release(volatile struct wgal_data *d) {
    u32 cur = __atomic_load_n(&d->open_sd_fds, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->open_sd_fds, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

/* Resolves removable SD root. Returns 1 if SD ready (fills out_drv or posix_root), 0 if NO SD (fail closed!) */
__attribute__((noinline))
static int wg_resolve_sd_root(volatile struct wgal_data *d, char *out_drv, char posix_root[96]) {
    *out_drv = '\0';
    posix_root[0] = '\0';
    wg_fsys_init(d);
    if (d->fsys_avail) {
        const volatile u8 *mslots = (const volatile u8 *)0;
#ifndef HOST_TEST
        if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
            mslots = (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF);
        }
#endif
        char drv = fsys_resolve_sd_drive_v45_ff(
            (fsys_cmn_getdrv_fn_t)d->fsys_fn[1],
            (fsys_cmn_getmnt_fn_t)d->fsys_fn[0],
            mslots,
            (fsys_cmn_findfirst_fn_t)d->fsys_fn[2]);
        d->fsys_drv = (u32)(u8)drv;
        if (drv == '\0') {
            d->err = WGAL_ERR_NO_SD;
            return 0; /* STRICT FAIL CLOSED: 0 NAND, NEVER fallback to POSIX! */
        }
        *out_drv = drv;
        return 1;
    }
    /* POSIX fallback STRICTLY ONLY when libInfraFsys.so is absent (host/QEMU!) */
    if (d->test_sd_root[0] != '\0') {
        (void)wgal_app_str(posix_root, 0u, 96u, (const char *)d->test_sd_root);
        return 1;
    }
    static const char cands[3][10] = { "/mnt/sd", "/mnt/sd0", "/mnt/sd1" };
    for (u32 i = 0u; i < 3u; ++i) {
        int dfd = wg_sys_openat((int)WG_AT_FDCWD, cands[i], WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
        if (dfd >= 0) {
            (void)wg_sys_close(dfd);
            (void)wgal_app_str(posix_root, 0u, 96u, cands[i]);
            return 1;
        }
    }
    d->err = WGAL_ERR_NO_SD;
    return 0;
}

static void wg_sd_close(volatile struct wgal_data *d, struct wg_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) {
        (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    } else if (f->fd >= 0) {
        (void)wg_sys_close(f->fd);
    }
    f->fh = (void *)0;
    f->fd = -1;
    f->is_open = 0u;
    wg_sd_fd_release(d);
}

static int wg_sd_open_ro(volatile struct wgal_data *d, u32 root_kind,
                         const char *subdir, const char *name, struct wg_sd_file *out) {
    wgal_zero(out, (u32)sizeof(*out));
    out->fd = -1;
    if (!wgal_allowed_media_ext(name)) return 0;
    if (root_kind == WGAL_ROOT_DCIM) {
        if (!subdir || !wgal_valid_segment(subdir)) return 0;
    } else if (root_kind == WGAL_ROOT_CLIP) {
        if (subdir && subdir[0] != '\0') return 0;
    } else {
        return 0;
    }

    char drv = '\0';
    char proot[96];
    if (!wg_resolve_sd_root(d, &drv, proot)) return 0;

    if (d->fsys_avail) {
        if (!wg_sd_fd_acquire(d)) return 0;
        char full[160];
        u32 p = 0u;
        p = wgal_app_ch(full, p, sizeof(full), drv);
        p = wgal_app_str(full, p, sizeof(full), (root_kind == WGAL_ROOT_DCIM) ? ":/DCIM/" : ":/PRIVATE/M4ROOT/CLIP/");
        if (root_kind == WGAL_ROOT_DCIM) {
            p = wgal_app_str(full, p, sizeof(full), subdir);
            p = wgal_app_ch(full, p, sizeof(full), '/');
        }
        (void)wgal_app_str(full, p, sizeof(full), name);
        void *fh = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(full, &fh, WG_FSYS_O_RDONLY) != 0 || !fh) {
            wg_sd_fd_release(d);
            return 0;
        }
        u64 fsz = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[7])(fh, 0, 2 /* SEEK_END */, &fsz) != 0) {
            (void)((int (*)(void *))d->fsys_fn[5])(fh);
            wg_sd_fd_release(d);
            return 0;
        }
        u64 zpos = 0ULL;
        (void)((int (*)(void *, i64, int, u64 *))d->fsys_fn[7])(fh, 0, 0 /* SEEK_SET */, &zpos);
        out->fh = fh;
        out->is_fsys = 1u;
        out->is_open = 1u;
        out->size = fsz;
        return 1;
    }

    /* POSIX fallback ONLY when libInfraFsys.so absent: step-by-step openat + O_NOFOLLOW + fstat(S_ISREG) */
    if (!wg_sd_fd_acquire(d)) return 0;
    char dirp[160];
    u32 p = wgal_app_str(dirp, 0u, sizeof(dirp), proot);
    (void)wgal_app_str(dirp, p, sizeof(dirp), (root_kind == WGAL_ROOT_DCIM) ? "/DCIM" : "/PRIVATE/M4ROOT/CLIP");
    int dfd = wg_sys_openat((int)WG_AT_FDCWD, dirp, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
    if (dfd < 0) {
        wg_sd_fd_release(d);
        return 0;
    }
    if (root_kind == WGAL_ROOT_DCIM) {
        int sfd = wg_sys_openat(dfd, subdir, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
        (void)wg_sys_close(dfd);
        if (sfd < 0) {
            wg_sd_fd_release(d);
            return 0;
        }
        dfd = sfd;
    }
    int ffd = wg_sys_openat(dfd, name, WG_O_RDONLY | WG_O_NOFOLLOW, 0);
    (void)wg_sys_close(dfd);
    if (ffd < 0) {
        wg_sd_fd_release(d);
        return 0;
    }
    u64 fsz = 0ULL;
    if (!wg_sys_fstat_reg_size(ffd, &fsz)) {
        (void)wg_sys_close(ffd);
        wg_sd_fd_release(d);
        return 0;
    }
    out->fd = ffd;
    out->is_fsys = 0u;
    out->is_open = 1u;
    out->size = fsz;
    return 1;
}

static i64 wg_sd_seek_and_read(volatile struct wgal_data *d, struct wg_sd_file *f,
                               u64 off, void *buf, u32 n) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[7])(f->fh, (i64)off, 0, &npos) != 0) return -1;
        u32 chunk = (n > WG_FSYS_CHUNK_MAX) ? WG_FSYS_CHUNK_MAX : n;
        return (i64)((int (*)(void *, void *, int))d->fsys_fn[6])(f->fh, buf, (int)chunk);
    }
    if (wg_sys_lseek(f->fd, (i64)off, 0) < 0) return -1;
    return wg_sys_read(f->fd, buf, n);
}

/* Safe bounded directory enumeration (<= 128 entries, <= 1 open SD FD at any instant!) */
__attribute__((noinline))
static int wg_sd_list_dir(volatile struct wgal_data *d, struct wgal_workspace *ws,
                          u32 root_kind, const char *subdir, u32 *out_cnt) {
    *out_cnt = 0u;
    if (root_kind == WGAL_ROOT_DCIM && subdir && subdir[0] != '\0' && !wgal_valid_segment(subdir)) return -1;
    if (root_kind == WGAL_ROOT_CLIP && subdir && subdir[0] != '\0') return -1;

    char drv = '\0';
    char proot[96];
    if (!wg_resolve_sd_root(d, &drv, proot)) return -2;

    int want_dirs = (root_kind == WGAL_ROOT_DCIM && (!subdir || subdir[0] == '\0')) ? 1 : 0;
    u32 cnt = 0u;

    if (d->fsys_avail) {
        char pat[160];
        u32 p = 0u;
        p = wgal_app_ch(pat, p, sizeof(pat), drv);
        p = wgal_app_str(pat, p, sizeof(pat), (root_kind == WGAL_ROOT_DCIM) ? ":/DCIM" : ":/PRIVATE/M4ROOT/CLIP");
        if (subdir && subdir[0] != '\0') {
            p = wgal_app_ch(pat, p, sizeof(pat), '/');
            p = wgal_app_str(pat, p, sizeof(pat), subdir);
        }
        (void)wgal_app_str(pat, p, sizeof(pat), "/*");
        u8 *fctx = ws->fsys_find_ctx;
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, WG_FSYS_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 2048u && cnt < WGAL_MAX_LIST_ENTRIES; ++g) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (nm && wgal_valid_segment(nm)) {
                    if (want_dirs && is_dir) {
                        wgal_zero(&ws->entries[cnt], (u32)sizeof(ws->entries[cnt]));
                        (void)wgal_app_str(ws->entries[cnt].name, 0u, 64u, nm);
                        ws->entries[cnt].is_dir = 1u;
                        cnt++;
                    } else if (!want_dirs && !is_dir && wgal_allowed_media_ext(nm)) {
                        wgal_zero(&ws->entries[cnt], (u32)sizeof(ws->entries[cnt]));
                        (void)wgal_app_str(ws->entries[cnt].name, 0u, 64u, nm);
                        ws->entries[cnt].is_dir = 0u;
                        cnt++;
                    }
                }
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        /* Query exact sizes one FD at a time (peak_sd_fds == 1 <= 3) */
        if (!want_dirs) {
            for (u32 i = 0u; i < cnt; ++i) {
                struct wg_sd_file sf;
                if (wg_sd_open_ro(d, root_kind, subdir, ws->entries[i].name, &sf)) {
                    ws->entries[i].size = sf.size;
                    wg_sd_close(d, &sf);
                }
            }
        }
        *out_cnt = cnt;
        return 0;
    }

    /* POSIX fallback ONLY when libInfraFsys.so absent */
    if (!wg_sd_fd_acquire(d)) return -2;
    char dirp[160];
    u32 p = wgal_app_str(dirp, 0u, sizeof(dirp), proot);
    (void)wgal_app_str(dirp, p, sizeof(dirp), (root_kind == WGAL_ROOT_DCIM) ? "/DCIM" : "/PRIVATE/M4ROOT/CLIP");
    int dfd = wg_sys_openat((int)WG_AT_FDCWD, dirp, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
    if (dfd < 0) {
        wg_sd_fd_release(d);
        *out_cnt = 0u;
        return 0; /* Missing DCIM or CLIP folder simply returns empty list */
    }
    if (subdir && subdir[0] != '\0') {
        int sfd = wg_sys_openat(dfd, subdir, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
        (void)wg_sys_close(dfd);
        if (sfd < 0) {
            wg_sd_fd_release(d);
            return -1;
        }
        dfd = sfd;
    }
    for (;;) {
        i64 nr = wg_sys_getdents64(dfd, ws->dirent_buf, (u32)sizeof(ws->dirent_buf));
        if (nr <= 0) break;
        i64 off = 0;
        while (off < nr && cnt < WGAL_MAX_LIST_ENTRIES) {
            const struct wg_linux_dirent64 *de = (const struct wg_linux_dirent64 *)(ws->dirent_buf + off);
            if (de->d_reclen == 0u) break;
            if (wgal_valid_segment(de->d_name)) {
                /* d_type: 0=DT_UNKNOWN, 4=DT_DIR, 8=DT_REG, 10=DT_LNK (strictly skip symlinks!) */
                if (de->d_type != 10u) {
                    int is_d = (de->d_type == 4u) ? 1 : 0;
                    if (de->d_type == 0u && want_dirs) {
                        int tfd = wg_sys_openat(dfd, de->d_name, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
                        if (tfd >= 0) { (void)wg_sys_close(tfd); is_d = 1; }
                    }
                    if (want_dirs && is_d) {
                        wgal_zero(&ws->entries[cnt], (u32)sizeof(ws->entries[cnt]));
                        (void)wgal_app_str(ws->entries[cnt].name, 0u, 64u, de->d_name);
                        ws->entries[cnt].is_dir = 1u;
                        cnt++;
                    } else if (!want_dirs && (de->d_type == 8u || de->d_type == 0u) && wgal_allowed_media_ext(de->d_name)) {
                        wgal_zero(&ws->entries[cnt], (u32)sizeof(ws->entries[cnt]));
                        (void)wgal_app_str(ws->entries[cnt].name, 0u, 64u, de->d_name);
                        ws->entries[cnt].is_dir = 0u;
                        cnt++;
                    }
                }
            }
            off += de->d_reclen;
        }
        if (cnt >= WGAL_MAX_LIST_ENTRIES) break;
    }
    (void)wg_sys_close(dfd);
    wg_sd_fd_release(d);

    /* Now stat regular files (rejecting any symlink or non-regular file!) with 1 FD at a time */
    if (!want_dirs) {
        u32 keep = 0u;
        for (u32 i = 0u; i < cnt; ++i) {
            struct wg_sd_file sf;
            if (wg_sd_open_ro(d, root_kind, subdir, ws->entries[i].name, &sf)) {
                ws->entries[i].size = sf.size;
                wg_sd_close(d, &sf);
                if (keep != i) wgal_copy(&ws->entries[keep], &ws->entries[i], (u32)sizeof(ws->entries[0]));
                keep++;
            }
        }
        cnt = keep;
    }
    *out_cnt = cnt;
    return 0;
}

/* =========================================================================
 * Live Camera Wi-Fi IPv4 + SSID Detection (SIOCGIFCONF + wpa_supplicant)
 * Never fakes an IP when Wi-Fi is OFF; uses abstract AF_UNIX bind (0 NAND!).
 * ========================================================================= */
static int wg_is_wifi_ifname(const char *nm) {
    if (!nm || !nm[0]) return 0;
    if ((nm[0] == 'w' && nm[1] == 'l') || (nm[0] == 'p' && nm[1] == '2' && nm[2] == 'p') ||
        (nm[0] == 'u' && nm[1] == 'a' && nm[2] == 'p') || (nm[0] == 'a' && nm[1] == 'p')) return 1;
    return 0;
}

__attribute__((noinline))
static void wg_query_wpa_ssid(volatile struct wgal_data *d, const char *iface) {
    d->ssid_str[0] = '\0';
    if (!iface || iface[0] == '\0' || !wg_is_wifi_ifname(iface)) return;
    int s = wg_sys_socket(WG_AF_UNIX, WG_SOCK_DGRAM | WG_SOCK_NONBLOCK | WG_SOCK_CLOEXEC, 0);
    if (s < 0) return;

    /* Abstract Linux Unix socket (sun_path[0] == 0): zero filesystem paths, zero NAND! */
    struct { u16 fam; char path[108]; } loc, rem;
    wgal_zero(&loc, (u32)sizeof(loc));
    loc.fam = (u16)WG_AF_UNIX;
    loc.path[0] = '\0';
    (void)wgal_app_str(loc.path + 1, 0u, 32u, "wgal_wpa_cli");
    u32 loc_len = 2u + 1u + 12u;
    if (wg_sys_bind(s, &loc, loc_len) == 0) {
        wgal_zero(&rem, (u32)sizeof(rem));
        rem.fam = (u16)WG_AF_UNIX;
        u32 p = wgal_app_str(rem.path, 0u, sizeof(rem.path), "/tmp_network/run/wpa_supplicant/");
        p = wgal_app_str(rem.path, p, sizeof(rem.path), iface);
        if (wg_sys_connect(s, &rem, 2u + p + 1u) == 0) {
            static const char cmd[] = "STATUS";
            if (wg_sys_write(s, cmd, 6u) == 6) {
                i32 rev = 0;
                if (wg_sys_poll1(s, WG_POLLIN, 35u, &rev) > 0 && (rev & WG_POLLIN) != 0) {
                    char rbuf[512];
                    i64 n = wg_sys_read(s, rbuf, (u32)(sizeof(rbuf) - 1u));
                    if (n > 0) {
                        rbuf[n] = '\0';
                        u32 i = 0u;
                        while (i < (u32)n) {
                            u32 ls = i;
                            while (i < (u32)n && rbuf[i] != '\n' && rbuf[i] != '\r') i++;
                            u32 ll = i - ls;
                            if (ll > 5u && rbuf[ls] == 's' && rbuf[ls + 1u] == 's' &&
                                rbuf[ls + 2u] == 'i' && rbuf[ls + 3u] == 'd' && rbuf[ls + 4u] == '=') {
                                u32 k = 0u;
                                for (u32 j = 5u; j < ll && k < 31u; ++j) {
                                    char c = rbuf[ls + j];
                                    if (c >= 0x20 && c <= 0x7E) d->ssid_str[k++] = c;
                                }
                                d->ssid_str[k] = '\0';
                                break;
                            }
                            while (i < (u32)n && (rbuf[i] == '\n' || rbuf[i] == '\r')) i++;
                        }
                    }
                }
            }
        }
    }
    (void)wg_sys_close(s);
}

__attribute__((noinline))
static void wg_detect_wifi_ip(volatile struct wgal_data *d) {
    d->wifi_polls++;
    if (d->bind_ipv4_be != 0u) {
        char tmp[16];
        wgal_format_ipv4(d->bind_ipv4_be, tmp);
        (void)wgal_app_str((char *)d->ip_str, 0u, 16u, tmp);
        (void)wgal_app_str((char *)d->iface_str, 0u, 16u, "lo");
        d->ssid_str[0] = '\0';
        d->wifi_up = 1u;
        return;
    }
    u32 best_ip = 0u;
    int best_pri = 0; /* 3=Wi-Fi non-169.254, 2=other non-169.254, 1=link-local fallback */
    char best_if[16];
    wgal_zero(best_if, sizeof(best_if));

    int s = wg_sys_socket(WG_AF_INET, WG_SOCK_DGRAM | WG_SOCK_CLOEXEC, 0);
    if (s >= 0) {
        u8 ifbuf[16u * 40u];
        struct { i32 len; i32 pad; void *buf; } ifc;
        ifc.len = (i32)sizeof(ifbuf);
        ifc.pad = 0;
        ifc.buf = ifbuf;
        if (wg_sys_ioctl(s, (u64)WG_SIOCGIFCONF, &ifc) == 0 && ifc.len > 0) {
            u32 cnt = (u32)ifc.len / 40u;
            if (cnt > 16u) cnt = 16u;
            for (u32 i = 0u; i < cnt; ++i) {
                const u8 *ent = ifbuf + i * 40u;
                u16 fam = *(const u16 *)(const void *)(ent + 16u);
                u32 ip_be = *(const u32 *)(const void *)(ent + 20u);
                if (fam != (u16)WG_AF_INET || ip_be == 0u || (ip_be & 0xFFu) == 127u) continue;
                char nm[16];
                wgal_zero(nm, sizeof(nm));
                for (u32 k = 0u; k < 15u && ent[k] != 0u; ++k) nm[k] = (char)ent[k];
                u8 flreq[40];
                wgal_zero(flreq, sizeof(flreq));
                (void)wgal_app_str((char *)flreq, 0u, 16u, nm);
                if (wg_sys_ioctl(s, (u64)WG_SIOCGIFFLAGS, flreq) != 0) continue;
                u16 fl = *(const u16 *)(const void *)(flreq + 16u);
                if ((fl & WG_IFF_LOOPBACK) != 0u) continue;
                if ((fl & (WG_IFF_UP | WG_IFF_RUNNING)) != (WG_IFF_UP | WG_IFF_RUNNING)) continue;
                int is_ll = ((ip_be & 0xFFFFu) == 0xFEA9u) ? 1 : 0; /* 169.254.x.x */
                int pri = is_ll ? 1 : (wg_is_wifi_ifname(nm) ? 3 : 2);
                if (pri > best_pri) {
                    best_pri = pri;
                    best_ip  = ip_be;
                    (void)wgal_app_str(best_if, 0u, sizeof(best_if), nm);
                }
            }
        }
        /* Fallback probe of standard Sony Wi-Fi names if SIOCGIFCONF returned 0 */
        if (best_ip == 0u) {
            static const char ifaces[5][8] = { "wlan0", "p2p0", "uap0", "ap0", "eth0" };
            for (u32 i = 0u; i < 5u; ++i) {
                u8 ifr[40];
                wgal_zero(ifr, sizeof(ifr));
                (void)wgal_app_str((char *)ifr, 0u, 16u, ifaces[i]);
                if (wg_sys_ioctl(s, (u64)WG_SIOCGIFFLAGS, ifr) != 0) continue;
                u16 fl = *(const u16 *)(const void *)(ifr + 16u);
                if ((fl & (WG_IFF_UP | WG_IFF_RUNNING)) != (WG_IFF_UP | WG_IFF_RUNNING)) continue;
                wgal_zero(ifr + 16u, 24u);
                if (wg_sys_ioctl(s, (u64)WG_SIOCGIFADDR, ifr) == 0) {
                    u32 ip_be = *(const u32 *)(const void *)(ifr + 20u);
                    if (ip_be != 0u && (ip_be & 0xFFu) != 127u) {
                        best_ip = ip_be;
                        (void)wgal_app_str(best_if, 0u, sizeof(best_if), ifaces[i]);
                        break;
                    }
                }
            }
        }
        (void)wg_sys_close(s);
    }

    if (best_ip != 0u) {
        char tmp[16];
        wgal_format_ipv4(best_ip, tmp);
        (void)wgal_app_str((char *)d->ip_str, 0u, 16u, tmp);
        (void)wgal_app_str((char *)d->iface_str, 0u, 16u, best_if);
        d->wifi_up = 1u;
        wg_query_wpa_ssid(d, best_if);
    } else {
        /* Wi-Fi is OFF / no active non-loopback IPv4: NEVER fabricate 192.168.122.1! */
        d->ip_str[0]    = '\0';
        d->iface_str[0] = '\0';
        d->ssid_str[0]  = '\0';
        d->wifi_up      = 0u;
    }
}

/* =========================================================================
 * Wave 41 NATV Interactive Pairing QR Card & Background Corner Pill Helpers
 * ========================================================================= */
__attribute__((noinline))
static void wg_natv_clear_all(volatile struct wgal_data *d) {
    volatile struct natv_bus *bus = wg_natv_bus();
    if (bus) {
        (void)natv_clear_card(bus, NATV_SRC_WIFI_GALLERY);
        (void)natv_clear_pill(bus, NATV_SRC_WIFI_GALLERY);
    }
    if (d) d->natv_minimized = 0u;
    wg_request_redraw();
}

__attribute__((noinline))
static void wg_natv_publish_bg_pill(volatile struct wgal_data *d) {
    volatile struct natv_bus *bus = wg_natv_bus();
    if (!bus || !d) return;
    u32 port = (d->actual_port != 0u) ? d->actual_port : WGAL_DEFAULT_PORT;
    int link_up = (d->wifi_up != 0u || d->ip_str[0] != '\0') ? 1 : 0;
    char pill[NATV_PILL_TEXT_CAP];
    if (link_up) {
        u32 p = wgal_app_str(pill, 0u, sizeof(pill), "WIFI :");
        (void)wgal_app_u32(pill, p, sizeof(pill), port);
    } else {
        (void)wgal_app_str(pill, 0u, sizeof(pill), "WIFI OFF");
    }
    (void)natv_publish_pill(bus, NATV_SRC_WIFI_GALLERY,
                            link_up ? NATV_ACCENT_TEAL : NATV_ACCENT_GOLD,
                            NATV_PF_SHOW_REC, d->clients_active, 0u, pill);
    wg_request_redraw();
}

__attribute__((noinline))
static void wg_natv_publish_qr_card(volatile struct wgal_data *d) {
    volatile struct natv_bus *bus = wg_natv_bus();
    if (!bus || !d) return;

    struct natv_card c;
    natv_zero_card(&c);
    u32 port = (d->actual_port != 0u) ? d->actual_port : WGAL_DEFAULT_PORT;

    char ip[16], pin[8], iface[16], ssid[36];
    wgal_zero(ip, sizeof(ip));
    wgal_zero(pin, sizeof(pin));
    wgal_zero(iface, sizeof(iface));
    wgal_zero(ssid, sizeof(ssid));
    for (u32 i = 0u; i < 15u && d->ip_str[i] != '\0'; ++i) ip[i] = d->ip_str[i];
    if (d->auth.pin_valid) {
        for (u32 i = 0u; i < 6u && d->auth.pin[i] != '\0'; ++i) pin[i] = d->auth.pin[i];
    }
    for (u32 i = 0u; i < 15u && d->iface_str[i] != '\0'; ++i) iface[i] = d->iface_str[i];
    for (u32 i = 0u; i < 31u && d->ssid_str[i] != '\0'; ++i) ssid[i] = d->ssid_str[i];

    c.src_id   = NATV_SRC_WIFI_GALLERY;
    c.flags    = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER |
                 NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms   = 0u;
    c.prog_cur = d->clients_active;
    c.prog_max = 0u;

    /* Honest Wi-Fi-OFF guided card (NO bogus 192.168.122.1 QR when radio is OFF!) */
    if (ip[0] == '\0') {
        c.kind   = NATV_KIND_CARD_CENTER;
        c.accent = NATV_ACCENT_GOLD;
        natv_copy_str(c.title, NATV_TITLE_CAP, "WIFI GALLERY * WI-FI OFF");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "1. NETWORK -> WI-FI CONNECT ON");
        natv_copy_str(c.line2, NATV_LINE_CAP,  "2. JOIN SAME WI-FI ON PHONE");
        natv_copy_str(c.line3, NATV_LINE_CAP,  "WAITING FOR IP... AUTO-QR");
        natv_copy_str(c.hints, NATV_HINTS_CAP, "[CTR] RECHECK  [MENU] BG");
        c.qr_dim = 0u;
    } else {
        if (iface[0] == '\0') (void)wgal_app_str(iface, 0u, sizeof(iface), "wlan0");
        c.kind   = NATV_KIND_CARD_QR;
        c.accent = NATV_ACCENT_TEAL;
        natv_copy_str(c.title, NATV_TITLE_CAP, d->lut_enabled ? "WIFI GALLERY + LUT" : "WIFI GALLERY");

        /* line1: exact URL http://<ip>:<port> */
        u32 p1 = 0u;
        p1 = wgal_app_str(c.line1, p1, NATV_LINE_CAP, "http://");
        p1 = wgal_app_str(c.line1, p1, NATV_LINE_CAP, ip);
        p1 = wgal_app_ch(c.line1, p1, NATV_LINE_CAP, ':');
        (void)wgal_app_u32(c.line1, p1, NATV_LINE_CAP, port);

        /* line2: 6-digit PIN + live SSID (or iface if SSID unavailable) */
        u32 p2 = 0u;
        p2 = wgal_app_str(c.line2, p2, NATV_LINE_CAP, "PIN ");
        p2 = wgal_app_str(c.line2, p2, NATV_LINE_CAP, (pin[0] != '\0') ? pin : "------");
        p2 = wgal_app_str(c.line2, p2, NATV_LINE_CAP, " * ");
        (void)wgal_app_str(c.line2, p2, NATV_LINE_CAP, (ssid[0] != '\0') ? ssid : iface);

        /* line3: live client count + mode */
        u32 p3 = 0u;
        p3 = wgal_app_str(c.line3, p3, NATV_LINE_CAP, "CLIENTS ");
        p3 = wgal_app_u32(c.line3, p3, NATV_LINE_CAP, d->clients_active);
        (void)wgal_app_str(c.line3, p3, NATV_LINE_CAP, d->lut_enabled ? " * LUT RAM" : " * SAME WIFI");

        natv_copy_str(c.hints, NATV_HINTS_CAP, "[CTR] NEW PIN  [MENU] BG");

        /* Encode scannable V1..V3 QR URL (includes ?pin= for 1-tap auto-unlock!) */
        char qr_url[56];
        u32 qp = 0u;
        qp = wgal_app_str(qr_url, qp, sizeof(qr_url), c.line1);
        qp = wgal_app_ch(qr_url, qp, sizeof(qr_url), '/');
        if (pin[0] != '\0') {
            qp = wgal_app_str(qr_url, qp, sizeof(qr_url), "?pin=");
            qp = wgal_app_str(qr_url, qp, sizeof(qr_url), pin);
        }
        c.qr_dim = wgal_encode_natv_qr(qr_url, qp, c.qr_bits);
    }

    (void)natv_clear_pill(bus, NATV_SRC_WIFI_GALLERY);
    if (natv_publish_card(bus, &c) != 0u) {
        d->natv_minimized = 0u;
        d->natv_publishes++;
    }
    wg_request_redraw();
}

/* =========================================================================
 * Non-Blocking TCP Write / Read Helpers & HTTP/1.1 Response Writers
 * ========================================================================= */
static int wg_send_all(volatile struct wgal_data *d, int cfd, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 sent = 0u;
    u32 waits = 0u;
    while (sent < len) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
        i64 w = wg_sys_write(cfd, p + sent, len - sent);
        if (w > 0) {
            sent += (u32)w;
            waits = 0u;
            continue;
        }
        if (w == -11 /* EAGAIN */ || w == -4 /* EINTR */) {
            i32 rev = 0;
            int pr = wg_sys_poll1(cfd, WG_POLLOUT, 50u, &rev);
            if (pr < 0 || (rev & (WG_POLLERR | WG_POLLHUP)) != 0 || ++waits > 60u) return 0;
            continue;
        }
        return 0;
    }
    return 1;
}

static u32 wg_append_sec_headers(char *dst, u32 pos, u32 cap, int is_html) {
    pos = wgal_app_str(dst, pos, cap,
        "X-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n");
    if (is_html) {
        pos = wgal_app_str(dst, pos, cap,
            "Content-Security-Policy: default-src 'self'; script-src 'unsafe-inline'; "
            "style-src 'unsafe-inline'; img-src 'self' blob: data:; connect-src 'self'; "
            "object-src 'none'; base-uri 'none'; frame-ancestors 'none'\r\n");
    }
    return pos;
}

static void wg_send_simple(volatile struct wgal_data *d, int cfd, const char *status,
                           const char *ctype, const char *extra_hdr,
                           const void *body, u32 body_len, int head_only, int is_html) {
    char hdr[768];
    u32 p = 0u;
    p = wgal_app_str(hdr, p, sizeof(hdr), "HTTP/1.1 ");
    p = wgal_app_str(hdr, p, sizeof(hdr), status);
    p = wgal_app_str(hdr, p, sizeof(hdr), "\r\nContent-Type: ");
    p = wgal_app_str(hdr, p, sizeof(hdr), ctype);
    p = wgal_app_str(hdr, p, sizeof(hdr), "\r\nContent-Length: ");
    p = wgal_app_u32(hdr, p, sizeof(hdr), body_len);
    p = wgal_app_str(hdr, p, sizeof(hdr), "\r\n");
    p = wg_append_sec_headers(hdr, p, sizeof(hdr), is_html);
    if (extra_hdr && extra_hdr[0] != '\0') {
        p = wgal_app_str(hdr, p, sizeof(hdr), extra_hdr);
    }
    p = wgal_app_str(hdr, p, sizeof(hdr), "\r\n");
    if (!wg_send_all(d, cfd, hdr, p)) return;
    if (!head_only && body && body_len > 0u) {
        (void)wg_send_all(d, cfd, body, body_len);
    }
}

static void wg_send_json_err(volatile struct wgal_data *d, int cfd, const char *status,
                             const char *err_code, const char *extra_hdr) {
    char body[128];
    u32 p = 0u;
    p = wgal_app_str(body, p, sizeof(body), "{\"ok\":false,\"error\":\"");
    p = wgal_json_append_escaped(body, p, sizeof(body), err_code);
    p = wgal_app_str(body, p, sizeof(body), "\"}");
    wg_send_simple(d, cfd, status, "application/json; charset=utf-8", extra_hdr, body, p, 0, 0);
}

/* Authenticate a protected route via X-Gallery-Pin header OR HttpOnly session cookie.
 * Returns: 1 = authenticated, 0 = denied (response already sent!). */
static int wg_require_auth(volatile struct wgal_data *d, int cfd, const struct wgal_http_req *req, u64 now_ms) {
    if (req->has_pin_hdr) {
        u8 ent[WGAL_SID_BYTES];
        int got_ent = wg_get_entropy(ent, WGAL_SID_BYTES);
        u32 ar = wgal_auth_verify_pin((struct wgal_auth_state *)&d->auth,
                                      req->pin_hdr, wgal_strlen(req->pin_hdr),
                                      now_ms, got_ent ? ent : (const u8 *)0, 0);
        wgal_secure_zero(ent, sizeof(ent));
        if (ar == WGAL_AUTH_OK) return 1;
        d->http_reqs_denied++;
        if (ar == WGAL_AUTH_LOCKED) {
            wg_send_json_err(d, cfd, "429 Too Many Requests", "locked_out", "Retry-After: 300\r\n");
        } else {
            wg_send_json_err(d, cfd, "401 Unauthorized", "invalid_pin", "");
        }
        return 0;
    }
    if (req->has_cookie && wgal_auth_verify_cookie((const struct wgal_auth_state *)&d->auth,
                                                   req->cookie, wgal_strlen(req->cookie), now_ms)) {
        return 1;
    }
    d->http_reqs_denied++;
    if (d->auth.locked_out && now_ms < d->auth.lockout_until_ms) {
        wg_send_json_err(d, cfd, "429 Too Many Requests", "locked_out", "Retry-After: 300\r\n");
    } else {
        wg_send_json_err(d, cfd, "401 Unauthorized", "auth_required", "");
    }
    return 0;
}

/* Optional volatile tmpfs copy to /tmp_lut/<safe>.cube ONLY if statfs confirms TMPFS/RAMFS (0 NAND!) */
static u32 wg_stage_lut_tmpfs_if_ram(volatile struct wgal_data *d, const char *name,
                                     const u8 *buf, u32 len) {
    const char *dir = (d->test_tmp_lut[0] != '\0') ? (const char *)d->test_tmp_lut : "/tmp_lut";
    if (!wg_sys_is_ramfs_dir(dir)) return 0u; /* NEVER write to flash/NAND! */
    int dfd = wg_sys_openat((int)WG_AT_FDCWD, dir, WG_O_RDONLY | WG_O_DIRECTORY | WG_O_NOFOLLOW, 0);
    if (dfd < 0) return 0u;
    int fd = wg_sys_openat(dfd, name, WG_O_WRONLY | WG_O_CREAT | WG_O_TRUNC | WG_O_NOFOLLOW, 0600);
    (void)wg_sys_close(dfd);
    if (fd < 0) return 0u;
    u32 off = 0u;
    int ok = 1;
    while (off < len) {
        i64 w = wg_sys_write(fd, buf + off, len - off);
        if (w <= 0) { ok = 0; break; }
        off += (u32)w;
    }
    (void)wg_sys_close(fd);
    return ok ? 1u : 0u;
}

/* =========================================================================
 * Single HTTP/1.1 Connection Handler (Non-Blocking Poll + Bounded Reads)
 * ========================================================================= */
__attribute__((noinline))
static void wg_handle_client(volatile struct wgal_data *d, struct wgal_workspace *ws, int cfd) {
    /* Tune TCP send buffer up to 4 MiB with graceful fallback */
    int one = 1;
    (void)wg_sys_setsockopt(cfd, WG_IPPROTO_TCP, WG_TCP_NODELAY, &one, (u32)sizeof(one));
    u32 sbs[3];
    sbs[0] = WGAL_SO_SNDBUF_TARGET;
    sbs[1] = WGAL_SO_SNDBUF_FALL1;
    sbs[2] = WGAL_SO_SNDBUF_FALL2;
    for (u32 i = 0u; i < 3u; ++i) {
        int v = (int)sbs[i];
        if (wg_sys_setsockopt(cfd, WG_SOL_SOCKET, WG_SO_SNDBUF, &v, (u32)sizeof(v)) == 0) {
            d->so_sndbuf_applied = sbs[i];
            break;
        }
    }

    /* Read HTTP request headers (bounded to 4 KB, 1.5 s max wait) */
    u32 rlen = 0u;
    struct wgal_http_req req;
    int prc = 0;
    u32 waits = 0u;
    while (rlen < WGAL_MAX_REQ_HDR) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
        i64 n = wg_sys_read(cfd, ws->req_buf + rlen, WGAL_MAX_REQ_HDR - rlen);
        if (n > 0) {
            rlen += (u32)n;
            prc = wgal_parse_http_req(ws->req_buf, rlen, &req);
            if (prc != 0) break;
            continue;
        }
        if (n == 0) return;
        if (n == -11 || n == -4) {
            i32 rev = 0;
            int pr = wg_sys_poll1(cfd, WG_POLLIN, 50u, &rev);
            if (pr < 0 || (rev & (WG_POLLERR | WG_POLLHUP)) != 0 || ++waits > 30u) return;
            continue;
        }
        return;
    }

    d->http_reqs_total++;
    if (prc == -2) {
        d->http_reqs_denied++;
        wg_send_json_err(d, cfd, "413 Payload Too Large", "payload_too_large", "");
        return;
    }
    if (prc <= 0) {
        d->http_reqs_denied++;
        wg_send_json_err(d, cfd, "400 Bad Request", "bad_request", "");
        return;
    }

    /* Reject cross-origin requests on state-changing POST routes */
    if (req.method == WGAL_METH_POST && req.bad_origin) {
        d->http_reqs_denied++;
        wg_send_json_err(d, cfd, "403 Forbidden", "bad_origin", "");
        return;
    }

    /* Public route: GET / or GET /index.html (static login/gallery shell, zero sensitive data!) */
    if ((req.method == WGAL_METH_GET || req.method == WGAL_METH_HEAD) &&
        (wgal_str_eq(req.path, wgal_strlen(req.path), "/") ||
         wgal_str_eq(req.path, wgal_strlen(req.path), "/index.html"))) {
        d->http_reqs_ok++;
        wg_send_simple(d, cfd, "200 OK", "text/html; charset=utf-8", "",
                       WGAL_INDEX_HTML, (u32)(sizeof(WGAL_INDEX_HTML) - 1u),
                       (req.method == WGAL_METH_HEAD), 1);
        return;
    }

    u64 now_ms = wg_now_ms();

    /* Helper: read remaining POST body up to max_body bytes into dst */
    u32 body_in_hdr = (rlen > req.hdr_len) ? (rlen - req.hdr_len) : 0u;

    /* Route: POST /api/auth */
    if (req.method == WGAL_METH_POST && wgal_str_eq(req.path, wgal_strlen(req.path), "/api/auth")) {
        char pin_cand[16];
        pin_cand[0] = '\0';
        if (req.has_pin_hdr) {
            (void)wgal_app_str(pin_cand, 0u, sizeof(pin_cand), req.pin_hdr);
        } else if (req.has_content_len && req.content_len > 0u && req.content_len <= 256u) {
            char bbuf[260];
            u32 got = (body_in_hdr > req.content_len) ? req.content_len : body_in_hdr;
            if (got > 0u) wgal_copy(bbuf, ws->req_buf + req.hdr_len, got);
            u32 bw = 0u;
            while (got < req.content_len) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
                i64 n = wg_sys_read(cfd, bbuf + got, req.content_len - got);
                if (n > 0) { got += (u32)n; bw = 0u; continue; }
                if (n == 0) break;
                if (n == -11 || n == -4) {
                    i32 rev = 0;
                    int pr = wg_sys_poll1(cfd, WG_POLLIN, 50u, &rev);
                    if (pr < 0 || (rev & (WG_POLLERR | WG_POLLHUP)) != 0 || ++bw > 60u) break;
                    continue;
                }
                break;
            }
            bbuf[got] = '\0';
            (void)wgal_extract_pin_from_body(bbuf, got, pin_cand);
        }
        u8 ent[WGAL_SID_BYTES];
        int got_ent = wg_get_entropy(ent, WGAL_SID_BYTES);
        u32 ar = wgal_auth_verify_pin((struct wgal_auth_state *)&d->auth,
                                      pin_cand, wgal_strlen(pin_cand),
                                      now_ms, got_ent ? ent : (const u8 *)0, 1);
        wgal_secure_zero(ent, sizeof(ent));
        wgal_secure_zero(pin_cand, sizeof(pin_cand));
        if (ar == WGAL_AUTH_OK && d->auth.sid_valid) {
            char ck_hdr[96];
            u32 cp = 0u;
            cp = wgal_app_str(ck_hdr, cp, sizeof(ck_hdr), "Set-Cookie: wgal_sid=");
            cp = wgal_app_str(ck_hdr, cp, sizeof(ck_hdr), (const char *)d->auth.sid);
            (void)wgal_app_str(ck_hdr, cp, sizeof(ck_hdr), "; HttpOnly; SameSite=Strict; Path=/\r\n");
            static const char ok_body[] = "{\"ok\":true,\"authenticated\":true}";
            d->http_reqs_ok++;
            d->clients_active++;
            if (!d->natv_minimized) wg_natv_publish_qr_card(d);
            else wg_natv_publish_bg_pill(d);
            wg_send_simple(d, cfd, "200 OK", "application/json; charset=utf-8", ck_hdr,
                           ok_body, (u32)(sizeof(ok_body) - 1u), 0, 0);
        } else if (ar == WGAL_AUTH_LOCKED) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "429 Too Many Requests", "locked_out", "Retry-After: 300\r\n");
        } else {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "401 Unauthorized", "invalid_pin", "");
        }
        return;
    }

    /* Route: POST /api/logout */
    if (req.method == WGAL_METH_POST && wgal_str_eq(req.path, wgal_strlen(req.path), "/api/logout")) {
        if (!wg_require_auth(d, cfd, &req, now_ms)) return;
        wgal_secure_zero((void *)d->auth.sid, (u32)sizeof(d->auth.sid));
        d->auth.sid_valid = 0u;
        d->clients_active = 0u;
        if (!d->natv_minimized) wg_natv_publish_qr_card(d);
        else wg_natv_publish_bg_pill(d);
        static const char clr[] = "Set-Cookie: wgal_sid=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0\r\n";
        static const char ob[]  = "{\"ok\":true,\"authenticated\":false}";
        d->http_reqs_ok++;
        wg_send_simple(d, cfd, "200 OK", "application/json; charset=utf-8", clr,
                       ob, (u32)(sizeof(ob) - 1u), 0, 0);
        return;
    }

    /* ALL remaining routes require verified PIN header or authenticated HttpOnly session cookie! */
    if (!wg_require_auth(d, cfd, &req, now_ms)) return;

    /* Route: GET /api/status */
    if (req.method == WGAL_METH_GET && wgal_str_eq(req.path, wgal_strlen(req.path), "/api/status")) {
        char drv = '\0';
        char proot[96];
        int sd_ok = wg_resolve_sd_root(d, &drv, proot);
        char drv_str[4];
        drv_str[0] = sd_ok ? (drv ? drv : 'P') : '-';
        drv_str[1] = '\0';

        u32 p = 0u;
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "{\"ok\":true,\"port\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), d->actual_port);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"sd_ready\":");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), sd_ok ? "true" : "false");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"drive\":\"");
        p = wgal_json_append_escaped(ws->resp_buf, p, sizeof(ws->resp_buf), drv_str);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "\",\"lut_upload_enabled\":");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), d->lut_enabled ? "true" : "false");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"staged_lut\":\"");
        p = wgal_json_append_escaped(ws->resp_buf, p, sizeof(ws->resp_buf), (const char *)d->staged_lut_name);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "\",\"staged_lut_size\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), d->staged_lut_size);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"open_sd_fds\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), d->open_sd_fds);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "}");
        d->http_reqs_ok++;
        wg_send_simple(d, cfd, "200 OK", "application/json; charset=utf-8", "",
                       ws->resp_buf, p, 0, 0);
        return;
    }

    /* Route: GET /api/list?root=dcim[&dir=100MSDCF] | root=clip */
    if (req.method == WGAL_METH_GET && wgal_str_eq(req.path, wgal_strlen(req.path), "/api/list")) {
        char root_s[16], dir_s[64];
        int hr = wgal_query_param(req.query, "root", root_s, sizeof(root_s));
        int hd = wgal_query_param(req.query, "dir",  dir_s,  sizeof(dir_s));
        if (hr < 0 || hd < 0) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_path", "");
            return;
        }
        u32 rk = WGAL_ROOT_DCIM;
        if (hr > 0) {
            if (wgal_str_eq(root_s, wgal_strlen(root_s), "dcim"))      rk = WGAL_ROOT_DCIM;
            else if (wgal_str_eq(root_s, wgal_strlen(root_s), "clip")) rk = WGAL_ROOT_CLIP;
            else {
                d->http_reqs_denied++;
                wg_send_json_err(d, cfd, "400 Bad Request", "invalid_root", "");
                return;
            }
        }
        if (hd > 0 && !wgal_valid_segment(dir_s)) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_path", "");
            return;
        }
        u32 cnt = 0u;
        int lrc = wg_sd_list_dir(d, ws, rk, (hd > 0) ? dir_s : "", &cnt);
        if (lrc == -2) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "503 Service Unavailable", "no_sd_card", "");
            return;
        }
        if (lrc < 0) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_path", "");
            return;
        }
        u32 p = 0u;
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "{\"ok\":true,\"root\":\"");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), (rk == WGAL_ROOT_DCIM) ? "dcim" : "clip");
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "\",\"entries\":[");
        for (u32 i = 0u; i < cnt; ++i) {
            if (p + 160u >= sizeof(ws->resp_buf)) break;
            if (i > 0u) p = wgal_app_ch(ws->resp_buf, p, sizeof(ws->resp_buf), ',');
            p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "{\"name\":\"");
            p = wgal_json_append_escaped(ws->resp_buf, p, sizeof(ws->resp_buf), ws->entries[i].name);
            p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "\",\"is_dir\":");
            p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ws->entries[i].is_dir ? "true" : "false");
            p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"size\":");
            p = wgal_app_u64(ws->resp_buf, p, sizeof(ws->resp_buf), ws->entries[i].size);
            p = wgal_app_ch(ws->resp_buf, p, sizeof(ws->resp_buf), '}');
        }
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "]}");
        d->http_reqs_ok++;
        wg_send_simple(d, cfd, "200 OK", "application/json; charset=utf-8", "",
                       ws->resp_buf, p, 0, 0);
        return;
    }

    /* Route: GET|HEAD /api/file?root=dcim&dir=100MSDCF&name=DSC00001.JPG (streaming download + Range) */
    if ((req.method == WGAL_METH_GET || req.method == WGAL_METH_HEAD) &&
        wgal_str_eq(req.path, wgal_strlen(req.path), "/api/file")) {
        char root_s[16], dir_s[64], name_s[64];
        int hr = wgal_query_param(req.query, "root", root_s, sizeof(root_s));
        int hd = wgal_query_param(req.query, "dir",  dir_s,  sizeof(dir_s));
        int hn = wgal_query_param(req.query, "name", name_s, sizeof(name_s));
        if (hr <= 0 || hd < 0 || hn <= 0) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_path", "");
            return;
        }
        u32 rk = WGAL_ROOT_NONE;
        if (wgal_str_eq(root_s, wgal_strlen(root_s), "dcim"))      rk = WGAL_ROOT_DCIM;
        else if (wgal_str_eq(root_s, wgal_strlen(root_s), "clip")) rk = WGAL_ROOT_CLIP;
        else {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_root", "");
            return;
        }
        if ((rk == WGAL_ROOT_DCIM && (hd <= 0 || !wgal_valid_segment(dir_s))) ||
            (rk == WGAL_ROOT_CLIP && hd > 0) ||
            !wgal_allowed_media_ext(name_s)) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_path", "");
            return;
        }

        struct wg_sd_file sf;
        if (!wg_sd_open_ro(d, rk, (hd > 0) ? dir_s : "", name_s, &sf)) {
            d->http_reqs_denied++;
            if (d->err == WGAL_ERR_NO_SD) {
                wg_send_json_err(d, cfd, "503 Service Unavailable", "no_sd_card", "");
            } else {
                wg_send_json_err(d, cfd, "404 Not Found", "not_found", "");
            }
            return;
        }

        u64 total = sf.size;
        u64 r_start = 0ULL;
        u64 r_end = (total > 0ULL) ? (total - 1ULL) : 0ULL;
        int partial = 0;
        if (req.has_range) {
            if (total == 0ULL || req.range_start >= total) {
                wg_sd_close(d, &sf);
                d->http_reqs_denied++;
                wg_send_json_err(d, cfd, "416 Range Not Satisfiable", "bad_range", "");
                return;
            }
            r_start = req.range_start;
            r_end   = (req.range_end == 0xFFFFFFFFFFFFFFFFULL || req.range_end >= total) ? (total - 1ULL) : req.range_end;
            partial = 1;
        }
        u64 send_len = (total == 0ULL) ? 0ULL : (r_end - r_start + 1ULL);

        char hdr[768];
        u32 p = 0u;
        p = wgal_app_str(hdr, p, sizeof(hdr), partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n");
        p = wgal_app_str(hdr, p, sizeof(hdr), "Content-Type: ");
        p = wgal_app_str(hdr, p, sizeof(hdr), wgal_mime_for_name(name_s));
        p = wgal_app_str(hdr, p, sizeof(hdr), "\r\nAccept-Ranges: bytes\r\nContent-Length: ");
        p = wgal_app_u64(hdr, p, sizeof(hdr), send_len);
        p = wgal_app_str(hdr, p, sizeof(hdr),
                         wgal_is_inline_media(name_s)
                             ? "\r\nContent-Disposition: inline; filename=\""
                             : "\r\nContent-Disposition: attachment; filename=\"");
        p = wgal_app_str(hdr, p, sizeof(hdr), name_s); /* safe: already verified [A-Za-z0-9._-] */
        p = wgal_app_str(hdr, p, sizeof(hdr), "\"\r\n");
        if (partial) {
            p = wgal_app_str(hdr, p, sizeof(hdr), "Content-Range: bytes ");
            p = wgal_app_u64(hdr, p, sizeof(hdr), r_start);
            p = wgal_app_ch(hdr, p, sizeof(hdr), '-');
            p = wgal_app_u64(hdr, p, sizeof(hdr), r_end);
            p = wgal_app_ch(hdr, p, sizeof(hdr), '/');
            p = wgal_app_u64(hdr, p, sizeof(hdr), total);
            p = wgal_app_str(hdr, p, sizeof(hdr), "\r\n");
        }
        p = wgal_app_str(hdr, p, sizeof(hdr), "Content-Security-Policy: default-src 'none'; sandbox\r\n");
        p = wg_append_sec_headers(hdr, p, sizeof(hdr), 0);
        p = wgal_app_str(hdr, p, sizeof(hdr), "\r\n");

        if (wg_send_all(d, cfd, hdr, p) && req.method == WGAL_METH_GET) {
            u64 cur = r_start;
            u64 rem = send_len;
            u64 streamed = 0ULL;
            while (rem > 0ULL && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
                u32 chunk = (rem > (u64)WGAL_STREAM_CHUNK) ? WGAL_STREAM_CHUNK : (u32)rem;
                i64 rd = wg_sd_seek_and_read(d, &sf, cur, ws->io_buf, chunk);
                if (rd <= 0) break;
                if (!wg_send_all(d, cfd, ws->io_buf, (u32)rd)) break;
                cur += (u64)rd;
                rem -= (u64)rd;
                streamed += (u64)rd;
            }
            d->bytes_streamed_kb += (u32)((streamed + 1023ULL) / 1024ULL);
        }
        wg_sd_close(d, &sf);
        d->http_reqs_ok++;
        return;
    }

    /* Route: POST /api/lut?name=Film.cube (max 256 KB, validated .cube header, 100% volatile RAM, 0 NAND!) */
    if (req.method == WGAL_METH_POST && wgal_str_eq(req.path, wgal_strlen(req.path), "/api/lut")) {
        if (!d->lut_enabled) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "403 Forbidden", "lut_upload_disabled", "");
            return;
        }
        if (!req.has_content_len || req.content_len < 16u) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "bad_content_length", "");
            return;
        }
        if (req.content_len > WGAL_MAX_LUT_BYTES) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "413 Payload Too Large", "lut_too_large", "");
            return;
        }

        char lname[64];
        lname[0] = '\0';
        int qn = wgal_query_param(req.query, "name", lname, sizeof(lname));
        if (qn < 0) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_lut_name", "");
            return;
        }
        if (qn == 0 && req.has_lut_name) {
            (void)wgal_app_str(lname, 0u, sizeof(lname), req.lut_name);
        }
        if (!wgal_valid_lut_name(lname)) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_lut_name", "");
            return;
        }

        u32 got = (body_in_hdr > req.content_len) ? req.content_len : body_in_hdr;
        if (got > 0u) wgal_copy(ws->lut_rx_buf, ws->req_buf + req.hdr_len, got);
        u32 bw = 0u;
        while (got < req.content_len) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
            i64 n = wg_sys_read(cfd, ws->lut_rx_buf + got, req.content_len - got);
            if (n > 0) { got += (u32)n; bw = 0u; continue; }
            if (n == 0) break;
            if (n == -11 || n == -4) {
                i32 rev = 0;
                int pr = wg_sys_poll1(cfd, WG_POLLIN, 50u, &rev);
                if (pr < 0 || (rev & (WG_POLLERR | WG_POLLHUP)) != 0 || ++bw > 60u) break;
                continue;
            }
            break;
        }
        if (got != req.content_len) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "truncated_body", "");
            return;
        }

        struct wgal_cube_info ci;
        if (!wgal_validate_cube_lut(ws->lut_rx_buf, got, &ci)) {
            d->http_reqs_denied++;
            wg_send_json_err(d, cfd, "400 Bad Request", "invalid_cube_lut", "");
            return;
        }

        /* Commit validated .cube atomically into volatile RAM slot (0 NAND!) */
        wgal_copy(ws->lut_buf, ws->lut_rx_buf, got);
        (void)wgal_app_str((char *)d->staged_lut_name,  0u, sizeof(d->staged_lut_name),  lname);
        (void)wgal_app_str((char *)d->staged_lut_title, 0u, sizeof(d->staged_lut_title), ci.title);
        d->staged_lut_len      = got;
        d->staged_lut_size     = ci.lut_3d_size;
        d->staged_lut_crc32    = ci.crc32;
        d->staged_lut_tmpfs_ok = wg_stage_lut_tmpfs_if_ram(d, lname, ws->lut_buf, got);
        d->staged_lut_seq++;
        __atomic_store_n(&d->staged_lut_magic, WGAL_LUT_MAGIC, __ATOMIC_RELEASE);
        d->lut_uploads_ok++;

        char tmsg[48];
        u32 tp = wgal_app_str(tmsg, 0u, sizeof(tmsg), "LUT RAM \xc2\xb7 ");
        (void)wgal_app_str(tmsg, tp, sizeof(tmsg), lname);
        wg_post_toast(d, UX_PRIO_INFO, UX_ACCENT_TEAL, 2000u, tmsg);

        u32 p = 0u;
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "{\"ok\":true,\"name\":\"");
        p = wgal_json_append_escaped(ws->resp_buf, p, sizeof(ws->resp_buf), lname);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), "\",\"bytes\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), got);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"lut_3d_size\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), ci.lut_3d_size);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"crc32\":");
        p = wgal_app_u32(ws->resp_buf, p, sizeof(ws->resp_buf), ci.crc32);
        p = wgal_app_str(ws->resp_buf, p, sizeof(ws->resp_buf), ",\"volatile_ram\":true}");
        d->http_reqs_ok++;
        wg_send_simple(d, cfd, "200 OK", "application/json; charset=utf-8", "",
                       ws->resp_buf, p, 0, 0);
        return;
    }

    d->http_reqs_denied++;
    wg_send_json_err(d, cfd, "404 Not Found", "not_found", "");
}

/* =========================================================================
 * Background SCHED_OTHER HTTP/1.1 Server Worker (Non-Blocking poll() Loop)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void *wgal_worker_main(void *arg) {
    (void)arg;
    volatile struct wgal_data *d = D();
    if (!d) return (void *)0;
    __atomic_store_n(&d->worker_state, WG_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct wgal_workspace *ws = (struct wgal_workspace *)wg_anon_mmap(d, WG_WORKSPACE_MMAP_BYTES);
    if (!ws) {
        d->err = WGAL_ERR_MMAP;
        goto out_exit;
    }

    /* Generate fresh CSPRNG 6-digit PIN before binding socket (fail closed on entropy error!) */
    {
        u8 ent[24];
        if (!wg_get_entropy(ent, (u32)sizeof(ent)) ||
            !wgal_auth_rotate_pin((struct wgal_auth_state *)&d->auth, ent, (u32)sizeof(ent))) {
            wgal_secure_zero(ent, sizeof(ent));
            d->err = WGAL_ERR_ENTROPY;
            wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u, "WIFI GALLERY \xc2\xb7 ENTROPY ERR");
            goto out_unmap;
        }
        wgal_secure_zero(ent, sizeof(ent));
    }

    wg_detect_wifi_ip(d);

    /* Open non-blocking IPv4 TCP listening socket on port 8088 (or test override port) */
    int lfd = wg_sys_socket(WG_AF_INET, WG_SOCK_STREAM | WG_SOCK_NONBLOCK | WG_SOCK_CLOEXEC, 0);
    if (lfd < 0) {
        d->err = WGAL_ERR_SOCKET;
        wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u, "WIFI GALLERY \xc2\xb7 SOCKET ERR");
        goto out_unmap;
    }
    int one = 1;
    (void)wg_sys_setsockopt(lfd, WG_SOL_SOCKET, WG_SO_REUSEADDR, &one, (u32)sizeof(one));

    u16 req_port = (d->listen_port != 0u && d->listen_port <= 65535u) ? (u16)d->listen_port : (u16)WGAL_DEFAULT_PORT;
    struct {
        u16 sin_family;
        u16 sin_port;
        u32 sin_addr;
        u8  sin_zero[8];
    } sa;
    wgal_zero(&sa, (u32)sizeof(sa));
    sa.sin_family = (u16)WG_AF_INET;
    sa.sin_port   = wg_htons(req_port);
    sa.sin_addr   = d->bind_ipv4_be; /* 0 = INADDR_ANY on camera, 127.0.0.1 in loopback test */

    if (wg_sys_bind(lfd, &sa, (u32)sizeof(sa)) != 0) {
        d->err = WGAL_ERR_BIND;
        (void)wg_sys_close(lfd);
        wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u, "WIFI GALLERY \xc2\xb7 PORT IN USE");
        goto out_unmap;
    }
    if (wg_sys_listen(lfd, 8) != 0) {
        d->err = WGAL_ERR_LISTEN;
        (void)wg_sys_close(lfd);
        wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u, "WIFI GALLERY \xc2\xb7 LISTEN ERR");
        goto out_unmap;
    }

    u32 salen = (u32)sizeof(sa);
    if (wg_sys_getsockname(lfd, &sa, &salen) == 0) {
        d->actual_port = (u32)wg_htons(sa.sin_port);
    } else {
        d->actual_port = (u32)req_port;
    }

    {
        u32 rm = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        d->lut_enabled = (rm == WGAL_MODE_GALLERY_LUT) ? 1u : 0u;
        d->active_mode = (rm == WGAL_MODE_GALLERY_LUT) ? WGAL_MODE_GALLERY_LUT : WGAL_MODE_GALLERY;
        d->req_seen    = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        __atomic_store_n(&d->server_ready, 1u, __ATOMIC_RELEASE);

        if (d->wifi_up) {
            char tmsg[48];
            (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                        (const char *)d->auth.pin, 0, tmsg);
            wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, 4000u, tmsg);
        } else {
            wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_GOLD, 4000u, "WIFI OFF * ENABLE NETWORK -> WI-FI");
        }

        volatile struct natv_bus *nb = wg_natv_bus();
        d->natv_action_seq = nb ? __atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE) : 0u;
        d->clients_active  = 0u;
        wg_natv_publish_qr_card(d);
    }

    u32 ip_poll_ticks = 0u;
    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        /* Live ~1 Hz Wi-Fi link & IP re-check so card auto-transitions WI-FI OFF -> live QR! */
        if (d->bind_ipv4_be == 0u && ++ip_poll_ticks >= 20u) {
            ip_poll_ticks = 0u;
            u32 prev_up = d->wifi_up;
            char prev_ip[16], prev_ssid[36];
            (void)wgal_app_str(prev_ip,   0u, sizeof(prev_ip),   (const char *)d->ip_str);
            (void)wgal_app_str(prev_ssid, 0u, sizeof(prev_ssid), (const char *)d->ssid_str);
            wg_detect_wifi_ip(d);
            if (d->wifi_up != prev_up ||
                !wgal_str_eq(prev_ip, wgal_strlen(prev_ip), (const char *)d->ip_str) ||
                !wgal_str_eq(prev_ssid, wgal_strlen(prev_ssid), (const char *)d->ssid_str)) {
                if (d->wifi_up && !prev_up) {
                    char tmsg[48];
                    (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                                (const char *)d->auth.pin, 1, tmsg);
                    wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, 4000u, tmsg);
                }
                if (!d->natv_minimized) wg_natv_publish_qr_card(d);
                else wg_natv_publish_bg_pill(d);
            }
        }

        /* Poll NATV hardware key mailbox: [CENTER] rechecks IP (if Wi-Fi off) or rotates PIN + QR, [MENU] minimizes */
        {
            volatile struct natv_bus *nb = wg_natv_bus();
            if (nb) {
                natv_u32 aseq = d->natv_action_seq;
                natv_u32 akey = natv_poll_action(nb, NATV_SRC_WIFI_GALLERY, &aseq);
                d->natv_action_seq = aseq;
                if (akey == NATV_KEY_CENTER) {
                    if (!d->wifi_up && d->bind_ipv4_be == 0u) {
                        wg_detect_wifi_ip(d);
                        if (d->wifi_up) {
                            char tmsg[48];
                            (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                                        (const char *)d->auth.pin, 1, tmsg);
                            wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, 3500u, tmsg);
                        } else {
                            wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_GOLD, 3000u, "WIFI OFF * TURN ON NETWORK -> WI-FI");
                        }
                        wg_natv_publish_qr_card(d);
                    } else {
                        u8 ent[24];
                        if (wg_get_entropy(ent, (u32)sizeof(ent)) &&
                            wgal_auth_rotate_pin((struct wgal_auth_state *)&d->auth, ent, (u32)sizeof(ent))) {
                            d->clients_active = 0u;
                            char tmsg[48];
                            (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                                        (const char *)d->auth.pin, 0, tmsg);
                            wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_GOLD, 3500u, tmsg);
                            wg_natv_publish_qr_card(d);
                        }
                        wgal_secure_zero(ent, sizeof(ent));
                    }
                } else if (akey == NATV_KEY_MENU) {
                    d->natv_minimized = 1u;
                    (void)natv_clear_card(nb, NATV_SRC_WIFI_GALLERY);
                    wg_natv_publish_bg_pill(d);
                }
            }
        }

        /* Process control actions sent from menu commit (Rotate PIN, Show PIN/IP, toggle LUT mode) */
        u32 rseq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (rseq != d->req_seen) {
            d->req_seen = rseq;
            u32 rm = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
            if (rm == WGAL_MODE_OFF) break;
            if (rm == WGAL_MODE_GALLERY) {
                d->lut_enabled = 0u;
                d->active_mode = WGAL_MODE_GALLERY;
                char tmsg[48];
                (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                            (const char *)d->auth.pin, 0, tmsg);
                wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, 3500u, tmsg);
                wg_natv_publish_qr_card(d);
            } else if (rm == WGAL_MODE_GALLERY_LUT) {
                d->lut_enabled = 1u;
                d->active_mode = WGAL_MODE_GALLERY_LUT;
                char tmsg[48];
                (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                            (const char *)d->auth.pin, 0, tmsg);
                wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, 3500u, tmsg);
                wg_natv_publish_qr_card(d);
            } else if (rm == WGAL_MODE_ROTATE_PIN) {
                u8 ent[24];
                if (wg_get_entropy(ent, (u32)sizeof(ent)) &&
                    wgal_auth_rotate_pin((struct wgal_auth_state *)&d->auth, ent, (u32)sizeof(ent))) {
                    d->clients_active = 0u;
                    char tmsg[48];
                    (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                                (const char *)d->auth.pin, 0, tmsg);
                    wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_GOLD, 4000u, tmsg);
                    wg_natv_publish_qr_card(d);
                }
                wgal_secure_zero(ent, sizeof(ent));
            } else if (rm == WGAL_MODE_SHOW_PIN_IP) {
                wg_detect_wifi_ip(d);
                if (d->wifi_up) {
                    char tmsg[48];
                    (void)wgal_format_pin_toast((const char *)d->ip_str, (u16)d->actual_port,
                                                (const char *)d->auth.pin, 1, tmsg);
                    wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, 4000u, tmsg);
                } else {
                    wg_post_toast(d, UX_PRIO_WARN, UX_ACCENT_GOLD, 4000u, "WIFI OFF * ENABLE NETWORK -> WI-FI");
                }
                wg_natv_publish_qr_card(d);
            }
        }

        i32 rev = 0;
        int pr = wg_sys_poll1(lfd, WG_POLLIN, WGAL_POLL_TIMEOUT_MS, &rev);
        if (pr <= 0 || (rev & WG_POLLIN) == 0) continue;

        int cfd = wg_sys_accept4(lfd, (void *)0, (u32 *)0, WG_SOCK_NONBLOCK | WG_SOCK_CLOEXEC);
        if (cfd >= 0) {
            wg_handle_client(d, ws, cfd);
            (void)wg_sys_close(cfd);
        }
    }

    (void)wg_sys_close(lfd);

out_unmap:
    __atomic_store_n(&d->server_ready, 0u, __ATOMIC_RELEASE);
    wgal_auth_wipe((struct wgal_auth_state *)&d->auth);
    d->staged_lut_magic = 0u;
    d->staged_lut_len   = 0u;
    d->staged_lut_size  = 0u;
    wgal_secure_zero(ws->lut_buf, (u32)sizeof(ws->lut_buf));
    wgal_secure_zero(ws->lut_rx_buf, (u32)sizeof(ws->lut_rx_buf));
    wg_anon_munmap(d, ws, WG_WORKSPACE_MMAP_BYTES);

out_exit:
    d->active_mode    = WGAL_MODE_OFF;
    d->lut_enabled    = 0u;
    d->actual_port    = 0u;
    d->clients_active = 0u;
    d->wifi_up        = 0u;
    d->ssid_str[0]    = '\0';
    wg_natv_clear_all(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, WG_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

#ifndef HOST_TEST
static void wg_ensure_worker(volatile struct wgal_data *d) {
    u32 exp = WG_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, WG_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = wg_get_dlsym();
    if (!sym) {
        d->err = WGAL_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, WG_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_create_t       p_create = (pt_create_t)sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit  = (pt_attr_init_t)sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest  = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) {
        d->err = WGAL_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, WG_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    wgal_zero(attr, (u32)sizeof(attr));
    const void *ap = (const void *)0;
    if (p_ainit && p_detach && p_ainit(attr) == 0) {
        (void)p_detach(attr, 1); /* PTHREAD_CREATE_DETACHED */
        if (p_policy) (void)p_policy(attr, 0); /* SCHED_OTHER */
        ap = attr;
    }
    u64 tid = 0ULL;
    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    int rc = p_create(&tid, ap, fn, (void *)0);
    if (ap && p_adest) (void)p_adest(attr);
    if (rc != 0) {
        d->err = WGAL_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, WG_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

/* =========================================================================
 * Sony Ver. 2.01 Menu Callbacks (.text.1avail .. .text.5cond + .text.7putback)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 wgal_avail(void) {
    volatile struct wgal_data *d = D();
#ifndef HOST_TEST
    wg_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE wgal_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row index (0..5). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 wgal_get(void) {
    volatile struct wgal_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= WGAL_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < WGAL_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 wgal_set(u32 raw_val) {
    volatile struct wgal_data *d = D();
    if (!d) return 1u;
    if (raw_val < WGAL_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 wgal_commit(u32 alias) {
    volatile struct wgal_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    wg_ensure_labels(d);
#endif
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = wg_alias_to_row((int)alias);
    if (row >= WGAL_NROWS && st >= 1u && st <= WGAL_NROWS) row = st - 1u;
    if (row >= WGAL_NROWS) return 0u;

    d->commits++;
    d->last = WGAL_ALIASES[row];
    d->err  = WGAL_ERR_NONE;

    if (row == WGAL_MODE_OFF) {
        __atomic_store_n(&d->ui_mode,  WGAL_MODE_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->req_mode, WGAL_MODE_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
        wg_natv_clear_all(d);
        wg_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, 1800u, "WIFI GALLERY \xc2\xb7 OFF");
        return 1u;
    }

    if (row == WGAL_MODE_SELFTEST) {
        int ok = wgal_run_core_selftest();
        d->selftest_ok = ok ? 1u : 0u;
        if (!ok) d->err = WGAL_ERR_SELFTEST;
        wg_post_toast(d, ok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                      ok ? UX_ACCENT_TEAL : UX_ACCENT_WARN, 2500u,
                      ok ? "WIFI GALLERY \xc2\xb7 SELFTEST PASS" : "WIFI GALLERY \xc2\xb7 SELFTEST FAIL");
        __atomic_store_n(&d->ui_mode, WGAL_MODE_SELFTEST, __ATOMIC_RELEASE);
        return 1u;
    }

    if (row == WGAL_MODE_SHOW_PIN_IP &&
        __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != WG_WORKER_RUNNING) {
        wg_post_toast(d, UX_PRIO_INFO, UX_ACCENT_SLATE, 2000u, "WIFI GALLERY :8088 \xc2\xb7 OFF");
        __atomic_store_n(&d->ui_mode, WGAL_MODE_SHOW_PIN_IP, __ATOMIC_RELEASE);
        return 1u;
    }

    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
#ifndef HOST_TEST
    wg_ensure_worker(d);
#endif
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 wgal_cond(void) {
    volatile struct wgal_data *d = D();
#ifndef HOST_TEST
    wg_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Instant clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void wgal_putback(void) {
    volatile struct wgal_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, WGAL_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  WGAL_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; ++i) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == WG_WORKER_STOPPED) break;
        wg_sleep_ms(20u);
    }
    wg_natv_clear_all(d);
    wgal_auth_wipe((struct wgal_auth_state *)&d->auth);
}
