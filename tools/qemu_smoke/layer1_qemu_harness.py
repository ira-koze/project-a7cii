"""Layer 1 Host Bridge: Drives WSL2 `qemu-aarch64-static` + `guest_smoke_runner_aarch64` + Menu Walker.

Automatically ensures:
  1. `wsl-tools/qemu-aarch64-static` is bootstrapped in WSL2 Ubuntu (via `bootstrap_wsl_qemu.py`).
  2. `wsl-tools/guest_smoke_runner_aarch64` is compiled up-to-date from `guest_smoke_runner.c` via `ziglang cc`.
  3. Deterministic Ver. 2.01 CP RAM stock snapshot is built/cached (via `cp_state_builder.py`).
  4. All requested APPLY steps, companion Level 36 CHECK steps, live AArch64 `pb_block` callbacks,
     `appFw.so` RX cave hooks, `appFw.so` menu-tree/RB-tree/icon walker, Wave 28 hard Menu List-View
     bounds audit (`max_group_items <= 20`, `max_container_children <= 20`, zero duplicate `gid`),
     and reverse-order PUTBACK steps execute end-to-end inside WSL2 Ubuntu `unshare -Ur -m` + `qemu-aarch64-static`.
"""
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True

_HERE = Path(__file__).resolve().parent
if (_HERE / "bench_paths.py").is_file():
    if str(_HERE) not in sys.path:
        sys.path.insert(0, str(_HERE))
    import bench_paths as _BP
    SCRIPT_DIR = _BP.SCRIPT_DIR
    MOD_ROOT = _BP.MOD_ROOT
    BENCH_DIR = _BP.BENCH_DIR
elif (_HERE / "guest_smoke_runner.c").is_file():
    SCRIPT_DIR = _HERE
    BENCH_DIR = _HERE
    MOD_ROOT = BENCH_DIR.parent
else:
    _env_bench = os.environ.get("A7CII_QEMU_BENCH")
    _env_root = os.environ.get("A7CII_MOD_ROOT")
    if _env_bench:
        BENCH_DIR = Path(_env_bench).resolve()
        MOD_ROOT = Path(_env_root).resolve() if _env_root else BENCH_DIR.parent
    elif _env_root:
        MOD_ROOT = Path(_env_root).resolve()
        BENCH_DIR = MOD_ROOT / "qemu-bench"
    else:
        _found = next((p for p in _HERE.parents if (p / "qemu-bench" / "cp_state_builder.py").is_file()), None)
        MOD_ROOT = _found if _found is not None else _HERE.parent.parent.parent
        BENCH_DIR = MOD_ROOT / "qemu-bench"
    SCRIPT_DIR = BENCH_DIR
WSL_TOOLS = BENCH_DIR / "wsl-tools"
CACHE_DIR = BENCH_DIR / ".cache"

if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))
import cp_state_builder  # noqa: E402

# Wave 28 Hard Anti-Overflow Limits (Ver. 2.01 Sony 3rd-column Menu Group List View `x24` @ appFw 0x180dcac
# allocates fixed 20-element arrays `title_ids[20]`, `icon_ids[20]`, `val_struct[20]`, `enabled[20]`, `flags[20]`!)
MAX_GROUP_ITEMS = 20
MAX_CONTAINER_CHILDREN = 20

_LOAD0_END = 0x51A6CFF
_LOAD1_VA = 0x51B7000
_LOAD1_FOFF = 0x51A7000
_LOAD1_END = 0x5F63FB8
_TAB0_HDR_VA = 0x51DF8C8
_TAB_COUNT = 8
_TAB_STRIDE = 0x2B30
_TAB_GRP_STRIDE = 0x2E0
_TAB_MAX_GROUPS = 15
_CONT_INDEX_VA = 0x51DF1C8
_CONT_COUNT = 112
_LEAF_INDEX_VA = 0x51C1858
_LEAF_COUNT = 1425
_ROW_BYTES = 0xB8
# Creative Look (didx=0x1e1, 0x5a2fde0) rows 4..9 (VV2/FL/FL2/FL3/IN/SH) are intentionally relabeled
# in-place by film_rolls_c2_v1 (label slots +0x08/+0x10 ONLY; idx60/sid64/cond/avail/en9 stay 100% stock).
_FILM_ROLLS_CREATIVE_LOOK_ROWS = frozenset((0x1E1, r) for r in range(4, 10))


def _va_to_foff(va: int) -> int:
    if 0 <= va < _LOAD0_END:
        return va
    if _LOAD1_VA <= va < _LOAD1_END:
        return _LOAD1_FOFF + (va - _LOAD1_VA)
    raise ValueError(f"VA {va:#x} outside file-backed appFw.so segments")


def _load_stock_reloc_map(stock_bytes: bytes) -> dict[int, int]:
    shoff = struct.unpack_from("<Q", stock_bytes, 40)[0]
    entsize, count = struct.unpack_from("<HH", stock_bytes, 58)
    rel_map: dict[int, int] = {}
    for i in range(count):
        _, s_type, _, _, s_off, s_sz, _, _, _, s_ent = struct.unpack_from(
            "<IIQQQQIIQQ", stock_bytes, shoff + i * entsize
        )
        if s_type != 4:  # SHT_RELA
            continue
        step = s_ent or 24
        for off in range(s_off, s_off + s_sz, step):
            r_off, r_info, r_add = struct.unpack_from("<QQq", stock_bytes, off)
            if (r_info & 0xFFFFFFFF) == 0x403:
                rel_map[r_off] = r_add
    return rel_map


def audit_menu_list_bounds(
    patched_bytes: bytes,
    stock_bytes: bytes,
    appfw_base: int,
    max_group_items: int = MAX_GROUP_ITEMS,
    max_container_children: int = MAX_CONTAINER_CHILDREN,
) -> dict:
    """Enforce Sony Ver. 2.01 20-element Menu List View (`x24`) safety invariants on post-apply `appFw.so`.

    Catches any future regression where:
      - Any Tab 0 (My Menu) group or any modified Tab group has `n_items > max_group_items` (20)
      - Any Tab group across Tabs 0..7 has `vis_stills > max_group_items` or `vis_movie > max_group_items` (20)
      - Any two active groups across Tabs 0..7 collide on `gid`
      - Any Tab has `n_groups > 15` (overflows `0x2b30` static tab / `0xec8` runtime tab struct)
      - Container `cid=0x008` or any modified container has `n_children > max_container_children` (20)
    """
    rel_map = _load_stock_reloc_map(stock_bytes)

    def rd_u8(buf: bytes, va: int) -> int:
        return buf[_va_to_foff(va)]

    def rd_u16(buf: bytes, va: int) -> int:
        return struct.unpack_from("<H", buf, _va_to_foff(va))[0]

    def rd_u32(buf: bytes, va: int) -> int:
        return struct.unpack_from("<I", buf, _va_to_foff(va))[0]

    def rd_u64(buf: bytes, va: int) -> int:
        return struct.unpack_from("<Q", buf, _va_to_foff(va))[0]

    def norm_ptr(raw_ptr: int) -> tuple[str, int]:
        if raw_ptr == 0:
            return ("null", 0)
        if appfw_base <= raw_ptr < appfw_base + 0x98A2000:
            return ("appfw", raw_ptr - appfw_base)
        return ("pb_block", raw_ptr)

    def stock_ptr(va: int) -> int:
        return rel_map.get(va, rd_u64(stock_bytes, va))

    errors: list[str] = []
    seen_gids: dict[int, tuple[int, int]] = {}
    tab0_groups: list[dict] = []
    modified_groups: list[dict] = []
    max_tab0_group_items = 0
    max_modified_group_items = 0
    max_visible_group_items = 0
    tab0_n_groups = 0

    for t in range(_TAB_COUNT):
        tva = _TAB0_HDR_VA + t * _TAB_STRIDE
        n_groups = rd_u32(patched_bytes, tva + 0x10)
        stock_ng = rd_u32(stock_bytes, tva + 0x10)
        if t == 0:
            tab0_n_groups = n_groups
        if n_groups > _TAB_MAX_GROUPS:
            errors.append(f"Tab {t} ({tva:#x}) n_groups={n_groups} exceeds max {_TAB_MAX_GROUPS}!")
            continue
        for g in range(n_groups):
            gva = tva + 0x18 + g * _TAB_GRP_STRIDE
            gid = rd_u32(patched_bytes, gva + 0x00)
            title_sid = rd_u32(patched_bytes, gva + 0x04)
            n_items = rd_u32(patched_bytes, gva + 0x08)
            stock_n_items = rd_u32(stock_bytes, gva + 0x08)

            if gid in seen_gids:
                prev_t, prev_g = seen_gids[gid]
                errors.append(
                    f"Duplicate group gid={gid} in Tab {t} G{g:02d} ({gva:#x}); already owned by Tab {prev_t} G{prev_g:02d}!"
                )
            else:
                seen_gids[gid] = (t, g)

            grp_modified = (g >= stock_ng) or (n_items != stock_n_items) or (gid != rd_u32(stock_bytes, gva))
            if not grp_modified and title_sid != rd_u32(stock_bytes, gva + 0x04):
                grp_modified = True

            if n_items > 30:
                errors.append(f"Tab {t} G{g:02d} (gid={gid}) n_items={n_items} exceeds 0x2e0 struct capacity (30)!")
                continue

            vis_stills = 0
            vis_movie = 0
            for it in range(n_items):
                iva = gva + 0x10 + it * 24
                didx = rd_u64(patched_bytes, iva)
                lk, lva = norm_ptr(rd_u64(patched_bytes, iva + 8))
                ck, cva = norm_ptr(rd_u64(patched_bytes, iva + 16))
                if not grp_modified:
                    if (
                        didx != rd_u64(stock_bytes, iva)
                        or (lk == "appfw" and lva != stock_ptr(iva + 8))
                        or (lk == "null" and stock_ptr(iva + 8) != 0)
                        or (ck == "appfw" and cva != stock_ptr(iva + 16))
                        or (ck == "null" and stock_ptr(iva + 16) != 0)
                    ):
                        grp_modified = True
                if didx == 0x0B81:
                    continue
                if lk == "appfw" and _LOAD1_VA <= lva < _LOAD1_END:
                    en9 = rd_u16(patched_bytes, lva + 0x3E)
                    if en9 != 0:
                        if rd_u8(patched_bytes, lva + 0x28):
                            vis_stills += 1
                        if rd_u8(patched_bytes, lva + 0x29):
                            vis_movie += 1
                elif lk != "null":
                    errors.append(f"Tab {t} G{g:02d} item[{it}] invalid leaf ptr ({lk}, {lva:#x})")
                elif ck == "appfw" and _LOAD1_VA <= cva < _LOAD1_END:
                    v9 = rd_u16(patched_bytes, cva + 0x4C)
                    if v9 != 0:
                        if rd_u8(patched_bytes, cva + 0x14):
                            vis_stills += 1
                        if rd_u8(patched_bytes, cva + 0x15):
                            vis_movie += 1
                elif ck != "null":
                    errors.append(f"Tab {t} G{g:02d} item[{it}] invalid cont ptr ({ck}, {cva:#x})")

            if max(vis_stills, vis_movie) > max_visible_group_items:
                max_visible_group_items = max(vis_stills, vis_movie)
            if vis_stills > max_group_items or vis_movie > max_group_items:
                errors.append(
                    f"Tab {t} G{g:02d} (gid={gid}) visible items (Stills={vis_stills}, Movie={vis_movie}) "
                    f"exceeds hard limit {max_group_items} (Sony x24 20-item overflow)!"
                )

            info = {
                "tab": t,
                "group": g,
                "va": hex(gva),
                "gid": gid,
                "title_sid": hex(title_sid),
                "n_items": n_items,
                "vis_stills": vis_stills,
                "vis_movie": vis_movie,
            }
            if t == 0:
                tab0_groups.append(info)
                if n_items > max_tab0_group_items:
                    max_tab0_group_items = n_items
                if n_items > max_group_items:
                    errors.append(
                        f"Tab 0 G{g:02d} (gid={gid}) n_items={n_items} exceeds hard limit {max_group_items} "
                        f"(Sony x24 20-item fixed array overflow)!"
                    )
            if grp_modified:
                modified_groups.append(info)
                # Stock Tab 2 G00 (gid=0) has 30 static items (only <= 16 visible) and is modified by hiding item #1 (0x0b81).
                # Every newly grown or Tab-0 group MUST stay <= max_group_items (20).
                if (t == 0 or n_items > stock_n_items) and n_items > max_group_items:
                    errors.append(
                        f"Modified Tab {t} G{g:02d} (gid={gid}) n_items={n_items} > {max_group_items} "
                        f"(stock={stock_n_items})!"
                    )
                if t == 0 or n_items > stock_n_items:
                    if n_items > max_modified_group_items:
                        max_modified_group_items = n_items

    # Audit all 112 containers (specifically cid=0x008 and every modified container <= max_container_children!)
    cont_008_children = 0
    max_modified_container_children = 0
    modified_containers: list[dict] = []
    for i in range(_CONT_COUNT):
        ent = _CONT_INDEX_VA + i * 16
        cid = rd_u32(patched_bytes, ent)
        ck, cva = norm_ptr(rd_u64(patched_bytes, ent + 8))
        if ck != "appfw" or not (_LOAD1_VA <= cva < _LOAD1_END):
            continue
        nk = rd_u32(patched_bytes, cva + 0x60)
        stock_nk = rd_u32(stock_bytes, cva + 0x60)
        if cid == 0x008:
            cont_008_children = nk
        cont_mod = (nk != stock_nk) or (rd_u32(patched_bytes, cva + 0x0C) != rd_u32(stock_bytes, cva + 0x0C))
        if not cont_mod:
            for k in range(min(nk, stock_nk)):
                ce = cva + 0x70 + k * 16
                if rd_u32(patched_bytes, ce) != rd_u32(stock_bytes, ce):
                    cont_mod = True
                    break
        if cont_mod or cid == 0x008:
            if nk > max_modified_container_children:
                max_modified_container_children = nk
            modified_containers.append({"cid": hex(cid), "va": hex(cva), "stock_n": stock_nk, "new_n": nk})
            if nk > max_container_children:
                errors.append(
                    f"Container cid={cid:#x} ({cva:#x}) n_children={nk} exceeds hard limit {max_container_children} "
                    f"(stock={stock_nk}; Sony x24 20-item fixed array overflow)!"
                )

    return {
        "ok": len(errors) == 0,
        "max_group_items_limit": max_group_items,
        "max_container_children_limit": max_container_children,
        "tab0_n_groups": tab0_n_groups,
        "tab0_groups": tab0_groups,
        "max_tab0_group_items": max_tab0_group_items,
        "max_modified_group_items": max_modified_group_items,
        "max_visible_group_items": max_visible_group_items,
        "cont_008_children": cont_008_children,
        "max_modified_container_children": max_modified_container_children,
        "modified_containers_checked": modified_containers,
        "errors": errors,
    }


def audit_no_live_leaf_row_leaks(
    patched_bytes: bytes,
    stock_bytes: bytes,
    appfw_base: int,
    allowed_label_only_rows: set[tuple[int, int]] | frozenset[tuple[int, int]] | None = None,
) -> dict:
    """Wave 29 Permanent Anti-Leak Guard: prove ZERO rows of ANY stock-visible leaf (`stock_leaf_en9 == 1`)
    had its text IDs (`+0x08`/`+0x10`), `cond` (`+0x58`), `idx60` (`+0x60`), `sid64` (`+0x64`), or
    `avail` (`+0x98`) hijacked/modified away from stock!

    Native unlocks (Cine EI, Sleeper Pack, FX3 Pack, etc.) only flip `row+0x32` (`en9: 0->1`) or icon IDs
    without rewriting labels/idx60/sid64/cond/avail, so they PASS cleanly.
    """
    rel_map = _load_stock_reloc_map(stock_bytes)
    allow_lbl = frozenset(allowed_label_only_rows) if allowed_label_only_rows else frozenset()

    def rd_u16(buf: bytes, va: int) -> int:
        return struct.unpack_from("<H", buf, _va_to_foff(va))[0]

    def rd_u32(buf: bytes, va: int) -> int:
        return struct.unpack_from("<I", buf, _va_to_foff(va))[0]

    def rd_u64(buf: bytes, va: int) -> int:
        return struct.unpack_from("<Q", buf, _va_to_foff(va))[0]

    def norm_ptr(raw_ptr: int) -> tuple[str, int]:
        if raw_ptr == 0:
            return ("null", 0)
        if appfw_base <= raw_ptr < appfw_base + 0x98A2000:
            return ("appfw", raw_ptr - appfw_base)
        return ("pb_block", raw_ptr)

    def stock_ptr(va: int) -> int:
        return rel_map.get(va, rd_u64(stock_bytes, va))

    errors: list[str] = []
    leaks: list[dict] = []
    intentional_relabels: list[dict] = []
    live_leaves_checked = 0
    live_rows_checked = 0

    for i in range(_LEAF_COUNT):
        ent = _LEAF_INDEX_VA + i * 16
        didx = rd_u32(stock_bytes, ent)
        lva = stock_ptr(ent + 8)
        if not (_LOAD1_VA <= lva < _LOAD1_END):
            continue
        stock_leaf_en9 = rd_u16(stock_bytes, lva + 0x3E)
        if stock_leaf_en9 == 0:
            continue

        live_leaves_checked += 1
        leaf_sid = rd_u32(stock_bytes, lva + 0x64)
        stock_nrows = rd_u32(stock_bytes, lva + 0x54)
        stock_rows_va = stock_ptr(lva + 0x58)

        # Also verify live leaf's own rows_ptr wasn't hijacked
        rk, rval = norm_ptr(rd_u64(patched_bytes, lva + 0x58))
        if (stock_rows_va != 0 and (rk != "appfw" or rval != stock_rows_va)) or (
            stock_rows_va == 0 and rk != "null"
        ):
            msg = (
                f"LIVE-LEAF ROWS_PTR HIJACK: didx={didx:#x} ({lva:#x}, sid={leaf_sid:#x}) "
                f"rows_ptr changed stock={stock_rows_va:#x} -> ({rk}, {rval:#x})!"
            )
            errors.append(msg)
            leaks.append({
                "didx": hex(didx),
                "leaf_va": hex(lva),
                "leaf_sid": hex(leaf_sid),
                "row_idx": -1,
                "row_va": hex(lva + 0x58),
                "alias": -1,
                "changed_fields": ["leaf_rows_ptr"],
            })

        if stock_nrows == 0 or not (_LOAD1_VA <= stock_rows_va < _LOAD1_END):
            continue

        for r in range(stock_nrows):
            rva = stock_rows_va + r * _ROW_BYTES
            if not (_LOAD1_VA <= rva and rva + _ROW_BYTES <= _LOAD1_END):
                continue
            live_rows_checked += 1
            alias = rd_u32(stock_bytes, rva)
            changed: list[str] = []
            details: dict[str, list[str]] = {}

            for fname, off in (("lbl_a", 0x08), ("lbl_b", 0x10), ("idx60", 0x60), ("sid64", 0x64)):
                sv = rd_u32(stock_bytes, rva + off)
                pv = rd_u32(patched_bytes, rva + off)
                if pv != sv:
                    changed.append(fname)
                    details[fname] = [hex(sv), hex(pv)]

            for fname, off in (("cond", 0x58), ("avail", 0x98)):
                sv = stock_ptr(rva + off)
                pk, pv = norm_ptr(rd_u64(patched_bytes, rva + off))
                if (sv != 0 and (pk != "appfw" or pv != sv)) or (sv == 0 and pk != "null"):
                    changed.append(fname)
                    details[fname] = [hex(sv), f"{pk}:{pv:#x}"]

            if not changed:
                continue

            if (
                (didx, r) in allow_lbl
                and set(changed) <= {"lbl_a", "lbl_b"}
                and all(((rd_u32(patched_bytes, rva + off) >> 24) == 1) for off in (0x08, 0x10) if (off == 0x08 and "lbl_a" in changed) or (off == 0x10 and "lbl_b" in changed))
            ):
                intentional_relabels.append({
                    "didx": hex(didx),
                    "leaf_va": hex(lva),
                    "row_idx": r,
                    "row_va": hex(rva),
                    "alias": alias,
                    "changed_fields": changed,
                })
                continue

            leak_info = {
                "didx": hex(didx),
                "leaf_va": hex(lva),
                "leaf_sid": hex(leaf_sid),
                "row_idx": r,
                "row_va": hex(rva),
                "alias": alias,
                "changed_fields": changed,
                "details": details,
            }
            leaks.append(leak_info)
            errors.append(
                f"LIVE-LEAF ROW LEAK: stock-visible leaf didx={didx:#x} ({lva:#x}, sid={leaf_sid:#x}) "
                f"row[{r}] alias={alias} ({rva:#x}) modified {changed}: {details}!"
            )

    return {
        "ok": len(errors) == 0,
        "leaves_scanned": _LEAF_COUNT,
        "live_leaves_checked": live_leaves_checked,
        "live_rows_checked": live_rows_checked,
        "leaks_count": len(leaks),
        "leaks": leaks,
        "affected_live_leaves": sorted({x["leaf_va"] for x in leaks}),
        "intentional_relabels": intentional_relabels,
        "errors": errors,
    }


def win_to_wsl_path(p: Path) -> str:
    s = str(p.resolve()).replace("\\", "/")
    if len(s) >= 2 and s[1] == ":":
        drive = s[0].lower()
        return f"/mnt/{drive}{s[2:]}"
    return s


def ensure_guest_binaries(python_exe: Path | None = None) -> tuple[Path, Path]:
    py = python_exe or Path(sys.executable)
    qemu_bin = WSL_TOOLS / "qemu-aarch64-static"
    if not qemu_bin.is_file():
        wsl_script = win_to_wsl_path(SCRIPT_DIR / "bootstrap_wsl_qemu.py")
        r = subprocess.run(["wsl", "-d", "Ubuntu", "--", "python3", "-B", wsl_script, win_to_wsl_path(WSL_TOOLS)], capture_output=True, text=True)
        if r.returncode != 0 or not qemu_bin.is_file():
            raise RuntimeError(f"Failed to bootstrap qemu-aarch64-static in WSL2:\n{r.stderr}\n{r.stdout}")

    src_c = SCRIPT_DIR / "guest_smoke_runner.c"
    runner_bin = WSL_TOOLS / "guest_smoke_runner_aarch64"
    WSL_TOOLS.mkdir(parents=True, exist_ok=True)
    if not runner_bin.is_file() or runner_bin.stat().st_mtime < src_c.stat().st_mtime:
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        cmd = [
            str(py), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-static", "-O2",
            "-Wall", "-Wextra", "-Werror",
            str(src_c), "-o", str(runner_bin),
        ]
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"Failed to compile guest_smoke_runner.c:\n{r.stderr}\n{r.stdout}")
    return qemu_bin, runner_bin


def run_layer1_smoke(
    apply_steps: list[dict],
    check36_steps: list[dict] | None = None,
    putback_steps: list[dict] | None = None,
    unpacked_201: Path | None = None,
    extra_header_dirs=(),
    test_reapply: bool = True,
    run_menu_walker: bool = True,
    wsl_distro: str = "Ubuntu",
    max_group_items: int = MAX_GROUP_ITEMS,
    max_container_children: int = MAX_CONTAINER_CHILDREN,
) -> dict:
    t0 = time.monotonic()
    u201 = unpacked_201 or (MOD_ROOT / "unpacked_201")
    qemu_bin, runner_bin = ensure_guest_binaries()
    cp_ram_bin, cp_meta = cp_state_builder.build_cp_ram_image(u201, extra_header_dirs=extra_header_dirs)

    dev_dir = u201 / "firmware.tar_unpacked" / "0700_part_image" / "dev"
    lib_dir = dev_dir / "nflasha15_unpacked" / "lib"
    uxc_dir = dev_dir / "nflasha15_unpacked" / "share" / "app"
    avcam_bin = dev_dir / "nflasha3_unpacked" / "av-cam.bin"

    plan_steps = []
    for st in apply_steps:
        plan_steps.append({
            "kind": "APPLY",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })
    for st in (check36_steps or []):
        plan_steps.append({
            "kind": "CHECK36",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })
    for st in (putback_steps or []):
        plan_steps.append({
            "kind": "PUTBACK",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })

    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=CACHE_DIR, prefix="job_") as td:
        td_path = Path(td)
        job_file = td_path / "job.json"
        rep_file = td_path / "report.json"
        dump_file = td_path / "appfw_post.bin"
        job_payload = {
            "qemu_bin": win_to_wsl_path(qemu_bin),
            "runner_bin": win_to_wsl_path(runner_bin),
            "cp_ram_bin": win_to_wsl_path(cp_ram_bin),
            "avcam_bin": win_to_wsl_path(avcam_bin),
            "appfw_so": win_to_wsl_path(lib_dir / "appFw.so"),
            "libobj_so": win_to_wsl_path(lib_dir / "libObj.so"),
            "libmpr_so": win_to_wsl_path(lib_dir / "libmpr.so"),
            "sencore_so": win_to_wsl_path(lib_dir / "libsencore.so"),
            "uxc_dir": win_to_wsl_path(uxc_dir),
            "unpacked_201": win_to_wsl_path(u201),
            "report_out": win_to_wsl_path(rep_file),
            "test_reapply": test_reapply,
            "run_menu_walker": run_menu_walker,
            "plan_steps": plan_steps,
        }
        if run_menu_walker:
            job_payload["dump_appfw_out"] = win_to_wsl_path(dump_file)
        job_file.write_text(json.dumps(job_payload, indent=2) + "\n", encoding="utf8")

        wsl_exec = win_to_wsl_path(SCRIPT_DIR / "wsl_guest_exec.py")
        wsl_job = win_to_wsl_path(job_file)
        proc = subprocess.run(
            ["wsl", "-d", wsl_distro, "--", "python3", "-B", wsl_exec, wsl_job],
            capture_output=True,
            text=True,
            encoding="utf8",
            errors="replace",
        )
        if not rep_file.is_file():
            raise RuntimeError(
                f"Layer 1 WSL2 execution failed without report (rc={proc.returncode}):\n"
                f"STDERR:\n{proc.stderr}\nSTDOUT:\n{proc.stdout}"
            )
        report = json.loads(rep_file.read_text(encoding="utf8"))

        if run_menu_walker and dump_file.is_file():
            appfw_base_va = int(report.get("appfw_base", "0x7f424e9000"), 16)
            patched_appfw = dump_file.read_bytes()
            stock_appfw = (lib_dir / "appFw.so").read_bytes()
            bounds_res = audit_menu_list_bounds(
                patched_bytes=patched_appfw,
                stock_bytes=stock_appfw,
                appfw_base=appfw_base_va,
                max_group_items=max_group_items,
                max_container_children=max_container_children,
            )
            report["menu_list_bounds"] = bounds_res
            if not bounds_res.get("ok"):
                report["all_ok"] = False
                if isinstance(report.get("menu_walker"), dict):
                    report["menu_walker"].setdefault("errors", []).extend(bounds_res.get("errors", []))
                    report["menu_walker"]["ok"] = False

            allow_lbl = (
                _FILM_ROLLS_CREATIVE_LOOK_ROWS
                if any(st["design"] == "film_rolls_c2_v1" for st in apply_steps)
                else frozenset()
            )
            leak_res = audit_no_live_leaf_row_leaks(
                patched_bytes=patched_appfw,
                stock_bytes=stock_appfw,
                appfw_base=appfw_base_va,
                allowed_label_only_rows=allow_lbl,
            )
            report["live_leaf_row_leaks"] = leak_res
            if not leak_res.get("ok"):
                report["all_ok"] = False
                if isinstance(report.get("menu_walker"), dict):
                    report["menu_walker"].setdefault("errors", []).extend(leak_res.get("errors", []))
                    report["menu_walker"]["ok"] = False

        report["cp_state"] = cp_meta
        report["host_wall_ms"] = round((time.monotonic() - t0) * 1000.0, 2)
        if proc.returncode != 0 and report.get("all_ok"):
            report["all_ok"] = False
        return report
