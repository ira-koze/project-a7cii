# Wave 36 — Direct On-Camera PIN-Gated 5 GHz Wi-Fi Browser Gallery (`wifi_gallery_c2_v1`) & Zero-Install WebUSB RAM Loader

Target: **Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`)** — ARMv8.0-A Cortex-A53 (`appFw.so` AP Linux userspace).
Design scope: **100% volatile RAM-only**, `0` NAND writes, `0` NVRAM writes, `0` paid Sony licenses, `0` external CDNs, `0` `.pyc` artifacts.

---

## 1. Feature 1: `wifi_gallery_c2_v1` (`--wifi-gallery`, L36 / L37 / L38 `pb_block`)

A self-contained, opt-in AP Linux userspace HTTP/1.1 browser gallery and volatile RAM `.cube` LUT uploader served directly from the camera's 5 GHz Wi-Fi interface on TCP port `8088` — requiring zero companion phone/desktop apps.

### 1.1 Exclusive Ver. `2.01` Donor Leaf & Menu Allocation

- **Donor Leaf:** `didx = 0x0238`, `LEAF_VA = 0x05A23040` (`grp = 559 < 1425`, `sid = 0x06B5`, Tab 5 Group 2 [Network], `en9 = 0 -> 1`, `stmv = (1, 1)`, iconless `u60 = 0xFFFFFFFF`, `nrows = 16 -> 6`).
- **6 Exclusive Rows:** `0x059EB598 .. 0x059EB9E7` (stride `0xB8`, aliases `2372..2377`, `idx60 = 0..5`, `ic48 = 0xFFFFFFFFFFFFFFFF`).
- **Relocation & Anti-Leak Verification:** All 5 leaf pointers + 12 row pointers (`+0x58` / `+0x98`) are verified `R_AARCH64_RELATIVE` entries inside `appFw.so`'s `PT_GNU_RELRO` `.rela.dyn` table. `0` live-leaf row leaks across all `962` live leaves (`4,146` rows) and `0` byte-range collisions across all existing `appFw.so` headers and Wave 35–37 peer claims.
- **UXMB Toast Bus:** Claimed exclusive source ID `UX_SRC_WGAL = 44u`.
- **Menu Rows (`Wi-Fi Gallery`):**
  1. `Off` (`2372`): Stops HTTP server, wipes session PIN/cookies and volatile LUT RAM buffer, unmaps anonymous workspace (`mmap_live == 0`).
  2. `Start Gallery :8088` (`2373`): Starts strictly read-only SD media browser & streaming downloader on port `8088`; posts UXMB toast `WIFI GALLERY :8088 · PIN <6-digit>`.
  3. `Gallery + LUT Upload` (`2374`): Same as above plus authenticated `POST /api/lut` staging into volatile RAM (`<= 256 KB`, `0` NAND).
  4. `Rotate Session PIN` (`2375`): Generates a fresh CSPRNG 6-digit PIN, invalidates all active session cookies immediately, and toasts the new PIN.
  5. `Show PIN / IP` (`2376`): Queries live Wi-Fi interface IPv4 via Linux `SIOCGIFADDR` (`0x8915`) and toasts `<ip>:8088 · PIN <6-digit>`.
  6. `Self-Test Loopback` (`2377`): Runs pure-integer in-camera unit self-test covering PIN generation, constant-time compare, brute-force lockout, path/traversal filtering, `.cube` validation, and XSS escaping.

### 1.2 Strict Security Architecture

- **CSPRNG Session PIN:** Generated from Linux `getrandom(2)` (syscall `278`) with `/dev/urandom` fallback via rejection sampling (`val < 4,294,000,000` -> `val % 1,000,000`, zero modulo bias). The PIN is never embedded in `GET /` HTML and is wiped via `volatile` zeroing (`wgal_secure_zero`) on Off and Level 38 Put-Back.
- **Authentication & Lockout:**
  - Every `/api/*` route (except `POST /api/auth`) requires either a valid `X-Gallery-Pin` header or a verified `wgal_sid` cookie (`HttpOnly; SameSite=Strict; Path=/`, 128-bit CSPRNG hex token).
  - Both PIN and session cookie comparisons are constant-time (`wgal_ct_eq`).
  - **5-Strike Brute-Force Lockout:** 5 consecutive wrong PINs lock authentication for `300 s` (`HTTP 429 Too Many Requests` + `Retry-After: 300`).
- **HTTP Hardening & Anti-XSS / Anti-CSRF:**
  - Rejects `Transfer-Encoding` and duplicate `Content-Length` headers (`400 Bad Request`) to block request smuggling.
  - Enforces same-origin `Origin` checks on `POST` routes (`403 Forbidden` on cross-origin requests).
  - Sends `Content-Security-Policy`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`, and `Cache-Control: no-store`. All `/api/file` responses additionally emit `Content-Security-Policy: default-src 'none'; sandbox`; `.xml`, `.arw`, `.dng`, and `.mlv` files are served as non-executable `application/octet-stream` with `Content-Disposition: attachment` (only raster/video previews `.jpg`, `.jpeg`, `.hif`, `.mp4`, `.mov` use `inline`), eliminating inline-XML stored XSS.
  - Embedded minimal mobile gallery UI uses `textContent` / DOM creation exclusively (zero `innerHTML`, zero external CDNs), and JSON responses escape `"`, `\`, `<`, `>`, `&`, and control bytes.
- **Strict 0-NAND Ver. `2.01` `libInfraFsys.so` SD I/O:**
  - Verified Ver. `2.01` `libInfraFsys.so` (`SHA-256: 33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa`) dynamic exports (`Fsys_GetMountDrives`, `Fsys_GetDriveLetter`, `Fsys_FindFirst`, `Fsys_FindNext`, `Fsys_Open`, `Fsys_Close`, `Fsys_Read`, `Fsys_Seek`).
  - `dlsym@GOT` guard `0x05BC1C10` resolves the live Ver. `2.01` `libInfraFsys.so` exports at runtime; ONLY `/dev/mmca` and `/dev/mmcb` cross-checked against `Fsys_GetMountDrives()` are ever permitted.
  - **Fail Closed:** If `libInfraFsys.so` is present and no removable SD drive is mounted (`drv == 0`), returns `503 Service Unavailable` (`no_sd_card`) and NEVER falls back to POSIX paths.
  - POSIX fallback (`openat` with AArch64 `O_DIRECTORY = 0x4000 | O_NOFOLLOW = 0x8000` + `fstat(S_ISREG)`) is used ONLY when `libInfraFsys.so` is absent (host / QEMU test harness).
  - Hard cap of `<= 3` simultaneous SD file descriptors (`WGAL_MAX_SD_FDS = 3u`, atomic acquire/release), `0xC30`-byte `Fsys_FindFirst` context allocated in anonymous mmap workspace (off stack).
  - Strict single-segment allowlist (`[A-Za-z0-9._-]`, length `1..63`, blocking `.`, `..`, `/`, `\`, NUL, `%00`, control bytes, symlinks) restricted exclusively to `<drv>:/DCIM/<subdir>/<file>` and `<drv>:/PRIVATE/M4ROOT/CLIP/<file>` with media extension allowlist (`.JPG`, `.JPEG`, `.ARW`, `.HIF`, `.DNG`, `.MP4`, `.MOV`, `.MLV`, `.XML`). Supports streaming downloads and HTTP `206 Partial Content` byte ranges.
- **0-NAND Volatile RAM `.cube` LUT Staging:**
  - On Ver. `2.01` (`/sbin/initrc/fstab`), `/tmp` is backed by `/dev/nflasha10` (NAND vfat). Therefore `wifi_gallery_c2_v1` NEVER writes `.cube` files to `/tmp/`.
  - Authenticated `POST /api/lut?name=<safe>.cube` (enabled only in Row 2 `Gallery + LUT Upload`, max `256 KB`, validated `LUT_3D_SIZE` `2..65` and exact `N^3` RGB triplets using pure integer parsing) stages into the anonymous-mmapped volatile RAM workspace (`ws->lut_buf`, zeroed and unmapped on Off/L38). An optional volatile copy under `/tmp_lut/` is written ONLY if Linux `statfs(2)` verifies `f_type == TMPFS_MAGIC (0x01021994)` or `RAMFS_MAGIC (0x858458F6)`.

### 1.3 Worker Thread & Shutdown Discipline

- Runs on a detached `SCHED_OTHER` thread (`wg_ensure_worker`), binds TCP socket with `SOCK_NONBLOCK | SOCK_CLOEXEC`, `SO_REUSEADDR`, adaptive `SO_SNDBUF` fallback ladder (`4 MiB -> 1 MiB -> 256 KB`), `TCP_NODELAY`, and polls with `ppoll(2)` (`50 ms` timeout, tolerating multi-second Wi-Fi jitter pauses on `POST` body reads while checking `d->shutdown`, `POLLERR`, and `POLLHUP`).
- `wgal_get()` is 100% lock-free (`0 svc`, `0 bl`, `0 blr`, verified by Capstone).
- `wgal_putback()` (invoked at `H+0x34` before Level 38 unhooking) signals shutdown, waits for the worker to close the listening socket, securely zeroes PIN/cookies/LUT RAM, and unmaps the anonymous workspace (`mmap_live == 0`).

### 1.4 Build, PIC & Verification Proofs (`wifi_gallery_c2_v1`)

- **ELF64 Relocs (`blk.o`):** `0` `R_AARCH64_ABS64`, `0` `R_AARCH64_RELATIVE`, `0` `.data.rel.ro*` across `367` relocations.
- **Capstone PIC Audit:** `0 ADRP`, `0` ARMv8.1 LSE, `0` FP-arith, `0` NVRAM calls, `0` Section `1B` internal string pointers, lock-free `wgal_get()`, block total `42,688 B`.
- **`.so` Sizes (`<= 65,520 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` `pwrite64` in L36):**
  - `libJit_c2_level36_wifi_gallery_c2_v1.so`: `52,192 B` (`13,328 B` free) — SHA-256 `ffeb13ccb75938bab61d7eaa60ba7b76d621b0ba9cfc590237ac43454c76a164`
  - `libJit_c2_level37_wifi_gallery_c2_v1.so`: `53,792 B` (`11,728 B` free) — SHA-256 `5f9eeb16291a1dd8799982530fd811229f06b10a5fd931ecc6a67b595f65ce49`
  - `libJit_c2_level38_wifi_gallery_c2_v1.so`: `53,544 B` (`11,976 B` free) — SHA-256 `e2959c08e7700aaa6c262be663f7a87753c5f02b969e93c1f2430934c341c895`
  - `expected_pb_wifi_gallery_c2_v1.h`: `274,080 B` — SHA-256 `274a86b2a1e6e3db30903cf3c0e49ff1c5382806c2d359259780ac1828c1bd50`
- **Host x86_64 C Unit Tests (`-Wall -Wextra -Werror`):** `85 passed, 0 failed`.
- **WSL2 QEMU AArch64 Cortex-A53 Live Loopback TCP/HTTP Tests:** `153 passed, 0 failed` (real socket bind/accept, CSPRNG PIN, 5-strike `429` lockout, `HttpOnly; SameSite=Strict` cookie, DCIM/M4ROOT listing & streaming download, `.xml` forced `attachment` + `application/octet-stream` + `CSP: default-src 'none'; sandbox`, HTTP `206 Partial Content`, 8 path-traversal & symlink-escape attacks blocked, CSRF `403`, `> 256 KB` `413`, valid `.cube` RAM staging including split-TCP across `80 ms` Wi-Fi jitter pause, PIN rotation cookie invalidation, clean `wgal_putback()` with `mmap_live == 0` & `open_sd_fds == 0`).
- **`c2_level_run.py --selftest`:** `36/36 PASS` for L36, L37, and L38.
- **Layer-1 QEMU Coexistence (`mlut_ram` + `session_snap` + `raw_stack` + `wifi_gallery`):** `PASS` (`all_ok=True`, `didx=0x0238` `6/6` transitions & `6/6` runtime labels, `0/962` live-leaf leaks, clean L38 reverse put-back).
- **Global Collision & Section `1B` Audit (`audit_all_collisions.py` with staged `A7CII_EXTRA_HEADER_DIRS`):** `PASS [wifi_gallery_c2_v1] 42688 B pb_block -> 0 unrelocated internal string ptrs`; **ALL 59 MODE PROFILES** (`52 MP + 36 CP + 47 L37 PB modules; 49 expected_pb_*.h PIC-ptr clean`) PASSED (`100%` Ver. `2.01` stock match, `0` collisions, `0` `.rela.dyn` overlaps).

---

## 2. Feature 2: Zero-Install WebUSB Browser RAM Loader (`tools/webusb_loader/`)

A standalone, zero-dependency, zero-CDN browser application enabling Sony a7C II (Ver. `2.01`) volatile RAM module deployment directly from desktop Chrome/Edge or unrooted Android Chrome over USB-C OTG.

### 2.1 Verified USB / PMCA Protocol Implementation (`tools/webusb_loader/webusb_pmca.js`)

- **USB Filters:** `VID 0x054C`, `PID 0x0E8A` (a7C II Mass Storage), `PID 0x0336` (Service Mode), legacy `0x02A9`.
- **Mass Storage Bulk-Only Transport (BBB):**
  - 31-byte little-endian CBW (`USBC` `0x43425355`) and 13-byte little-endian CSW (`USBS` `0x53425355`).
  - SCSI `TEST UNIT READY` (`0x00`), `REQUEST SENSE` (`0x03`), `INQUIRY` (`0x12`), and Sony `ExtCmd` (`0x7A`).
- **Service Mode (`Senser`) Authentication & File Control:**
  - Vendor control requests `StartSenser` `(1, 0x37FF, 0xD7AA)` and `StopSenser` `(1, 0xC800, 0x2855)`.
  - 3-round 516-byte big-endian `AuthPacket` supporting both Sony's length-masked SHA-1 (`sha1Faulty`) and WebCrypto `SHA-256` with the verified 3 × 512 B challenge keys.
  - 12-byte little-endian `SenserPacketHeader` + `AdjustControl` (`pFunc = 0x40`, `category = 0x1001`) commands `SET_FILE_PATH (0x400F)`, `SET_FILE2 (0x4010)`, `GET_FILE2 (0x4011)`, and `FILE_DELETE2 (0x4012)`.

### 2.2 Mandatory Pre-Flight SHA-256 & Packet Safety Gates

- **WebCrypto SHA-256 Refusal Gate:** Users pick their local `helper_c2/` folder (`webkitdirectory`) and a JSON or `sha256sum` manifest. Every `.so` is hashed locally via `crypto.subtle.digest('SHA-256', ...)` and checked in constant time. Any 1-bit tamper, missing pin, unlisted file, non-ELF file, or binary `> 65,520 B` refuses deployment before a single USB byte is sent.
- **Wire-Level `ServicePacketGuard`:** Enforces the exact 4-path allowlist (`DeviceInfo.xml`, `/tmp/jiritsu/libJit.so`, `/tmp_wbshd/readcheck_result.txt`, `/tmp/jbusy`), permits at most one `SET_FILE2` per module step, hard-blocks NVRAM backup writes (`0x0603`) and coprocessor NOR debug (`0x060B`), unconditionally removes `/tmp/jiritsu/libJit.so` and confirms `ST_NO_FILE (0x10000006)`, and always sends `StopSenser` in `finally`.
- **Hardware-Free Dry-Run Self-Test:** Built into both `index.html` ("Run Dry-Run Self-Test") and `webusb_pmca.js` (`runDryRunSelfTest()`), exercising CBW/CSW, MSC Inquiry, `sha1Faulty`, SHA-256 pass + 1-bit tamper refusal + `> 65,520 B` refusal, NVRAM/NOR guard refusal, and a full simulated `0x0336` session without hardware.

### 2.3 Verification Proofs (`tools/webusb_loader/`)

- `node --check tools/webusb_loader/webusb_pmca.js`: **PASS**.
- `tools/tests/test_webusb_loader.py`: **ALL PASS** — byte-exact CBW/CSW/AuthPacket/SenserHeader/AdjustControl parity against Python `struct` & `sony-pmca-re` keys/vectors, `10/10` dry-run self-test checks, tamper/oversize/non-ELF/double-write/NVRAM/NOR refusals, and zero-CDN (`connect-src 'none'`) / zero-XSS / zero-donation-prompt / zero-leak audit across all files.

---

## 3. Owned Files & Integrity Manifest

| File | Size | SHA-256 |
|---|---:|---|
| `tools/src/wifi_gallery_core.h` | 37,758 B | `b4cef1e2bdc55151801063f4b7aada2d53d0f6eaa853ee44be7d9b741e394cc5` |
| `tools/src/wifi_gallery_block.c` | 83,574 B | `fe5cfd7aa90a6c41bde51f8e4e1b4890dff31fabed785d105ebc0714dc748bab` |
| `tools/builders/build_wifi_gallery_v1.py` | 39,894 B | `796d15472adf82c5764fd7c02f211d1d3cdff26487ac1280cd7c37932335a994` |
| `tools/tests/test_wifi_gallery_v1.c` | 46,068 B | `c6d854f8021f339f896e77d5092eb8fc5f524dbb55183d554f13a3d7e5d9a200` |
| `tools/webusb_loader/index.html` | 18,865 B | `d48eaabfe793b33464506e26f661bd4a3179a4ab2c2c61ad3a45c0bc771fafa9` |
| `tools/webusb_loader/webusb_pmca.js` | 62,138 B | `ba95a02004f882e2733c5b6f84473043f7977ab58dd51e08fb1cd7a6fb11a4d4` |
| `tools/webusb_loader/README.md` | 3,016 B | `c488036ebd0f4b005f10a4802c8038e55ef66972a1715287ac8ea2e63f9d94af` |
| `tools/tests/test_webusb_loader.py` | 13,995 B | `24cad2cce23969ba0606d4808a219e73acbc5460ca32ba61f596a4f1501de475` |
| `docs/WAVE36_WIFI_GALLERY_AND_WEBUSB.md` | *(this doc)* | *(recorded in release report)* |
