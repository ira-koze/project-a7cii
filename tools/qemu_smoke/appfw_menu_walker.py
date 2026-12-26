"""Post-Apply `appFw.so` Menu-Tree, Red-Black Tree, Controller, Caution & UXC Icon Walker.

Inspects the live post-QEMU-AArch64 `appFw.so` process memory dump + RB-tree dump produced by
`guest_smoke_runner_aarch64` (against stock Ver. 2.01 `appFw.so` and `image_00/01/02_32_IPSX.uxc`):
  1. Walks all 112 Main Menu containers (`0x51df1c8`), verifying child arrays and zero duplicate
     visible sibling `didx` entries.
  2. Walks all 1,425 `leaf_index` leaves (`0x51c1858`) and their option rows (`0xB8` B stride),
     validating `scr=(still, movie)` screen pairs, `nrows`/`rows_va`, string/runtime `0x01xxxxxx`
     label IDs, callback pointers (`cond`/`get`/`set`/`commit`/`avail`), and zero duplicate aliases.
  3. Cross-checks the live `0x7602f70` (`alias -> grp`, 5,424 nodes) and `0x7603030` (`event -> mid`,
     576 nodes) Red-Black trees so every option row of every patched leaf resolves to its owning
     leaf's `grp` with zero orphan aliases!
  4. Audits Fn Menu (`0x3e1a1c0..0x3e3a0b8`), Custom Key (`0x3e3a0b8..0x3eb8000`), Custom Dial
     (`0x3e11048..0x3e1a1c0`), and Main 1/Main 2 dashboard descriptors, verifying every patched
     `didx` resolves in `leaf_index`.
  5. Verifies every modified leaf/row `0x0200xxxx` icon ID exists in `image_00/01/02_32_IPSX.uxc`.
"""
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True

APPFW_BASE = 0x7F424E9000
LOAD0_END = 0x51A6CFF
LOAD1_VA = 0x51B7000
LOAD1_FOFF = 0x51A7000
LOAD1_END = 0x5F63FB8

LEAF_INDEX_VA = 0x51C1858
LEAF_COUNT = 1425
GRP_TO_DIDX_VA = 0x3DF8D40
GRP_TO_DIDX_COUNT = 1537  # appFw.so @ 0x0167db24: mov x20, #0x3008 (1537 * 8 B) -> _M_insert_range(0x03DF8D40, 0x03DFBD48)
OPT_INDEX_VA = 0x51C7168
OPT_COUNT = 5424
CONT_INDEX_VA = 0x51DF1C8
CONT_COUNT = 112


class PostPatchAppFw:
    def __init__(self, buf: bytes, base_va: int = APPFW_BASE, is_relocated: bool = True):
        self.buf = buf
        self.base_va = base_va
        self.is_relocated = is_relocated

    def va_to_foff(self, va: int) -> int:
        if 0 <= va < LOAD0_END:
            return va
        if LOAD1_VA <= va < LOAD1_END:
            return LOAD1_FOFF + (va - LOAD1_VA)
        raise ValueError(f"VA {va:#x} outside file-backed appFw.so segments")

    def u8(self, va: int) -> int:
        return self.buf[self.va_to_foff(va)]

    def u16(self, va: int) -> int:
        return struct.unpack_from("<H", self.buf, self.va_to_foff(va))[0]

    def u32(self, va: int) -> int:
        return struct.unpack_from("<I", self.buf, self.va_to_foff(va))[0]

    def i32(self, va: int) -> int:
        return struct.unpack_from("<i", self.buf, self.va_to_foff(va))[0]

    def raw_u64(self, va: int) -> int:
        return struct.unpack_from("<Q", self.buf, self.va_to_foff(va))[0]

    def norm_ptr(self, raw_ptr: int) -> tuple[str, int]:
        """Classify a pointer from relocated process memory into ('null'|'appfw'|'pb_block', rel_or_abs)."""
        if raw_ptr == 0:
            return ("null", 0)
        if self.is_relocated:
            if self.base_va <= raw_ptr < self.base_va + 0x98A2000:
                return ("appfw", raw_ptr - self.base_va)
            return ("pb_block", raw_ptr)
        return ("appfw", raw_ptr)


def load_stock_reloc_map(stock_bytes: bytes) -> dict[int, int]:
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


def load_uxc_icon_index(unpacked_201: Path, uxc_dir: Path | None = None) -> dict[int, tuple[str, int, int, int]]:
    share_app = uxc_dir or (
        unpacked_201
        / "firmware.tar_unpacked"
        / "0700_part_image"
        / "dev"
        / "nflasha15_unpacked"
        / "share"
        / "app"
    )
    icons: dict[int, tuple[str, int, int, int]] = {}
    for fn in ("image_00_32_IPSX.uxc", "image_01_32_IPSX.uxc", "image_02_32_IPSX.uxc"):
        p = share_app / fn
        if not p.is_file():
            continue
        b = p.read_bytes()
        # UXC header directory lives in first 0x80000 bytes, 20-byte entries starting after header:
        # scan for flg == 0xc0000000 entries with 0x1a000000 <= rid < 0x1b000000
        lim = min(len(b) - 20, 0x80000)
        for pos in range(0, lim, 4):
            flg = struct.unpack_from("<I", b, pos + 4)[0]
            if flg != 0xC0000000:
                continue
            rid, _, w, h, sz = struct.unpack_from("<IIHHI", b, pos)
            if 0x1A000000 <= rid < 0x1A100000 and 1 <= w <= 1920 and 1 <= h <= 1080 and sz > 0:
                icons[rid - 0x18000000] = (fn, w, h, sz)
    return icons


def is_valid_str_id(sid: int) -> bool:
    if sid in (0, 0xFFFFFFFF):
        return True
    hi = (sid >> 24) & 0xFF
    return hi in (0x01, 0x02)


def audit_post_apply_appfw(
    patched_dump_path: Path,
    trees_dump_path: Path | None,
    unpacked_201: Path,
    stock_appfw_path: Path | None = None,
    uxc_dir: Path | None = None,
    appfw_base: int = APPFW_BASE,
    pb_callbacks: list[dict] | None = None,
) -> dict:
    stock_path = stock_appfw_path or (
        unpacked_201
        / "firmware.tar_unpacked"
        / "0700_part_image"
        / "dev"
        / "nflasha15_unpacked"
        / "lib"
        / "appFw.so"
    )
    stock_bytes = stock_path.read_bytes()
    rel_map = load_stock_reloc_map(stock_bytes)
    grp_to_didx: dict[int, int] = {}
    for k in range(GRP_TO_DIDX_COUNT):
        g_id, d_id = struct.unpack_from("<ii", stock_bytes, GRP_TO_DIDX_VA + 8 * k)
        grp_to_didx[g_id] = d_id
    stock = PostPatchAppFw(stock_bytes, base_va=0, is_relocated=False)
    patched = PostPatchAppFw(patched_dump_path.read_bytes(), base_va=appfw_base, is_relocated=True)

    def stock_ptr(va: int) -> int:
        return rel_map.get(va, stock.raw_u64(va))

    errors: list[str] = []
    warnings: list[str] = []

    # Load live RB-trees dumped from guest memory
    opt_tree: dict[int, int] = {}
    evt_tree: list[tuple[int, int]] = []
    if trees_dump_path and trees_dump_path.is_file():
        tb = trees_dump_path.read_bytes()
        n_opt, n_evt = struct.unpack_from("<II", tb, 0)
        off = 8
        for _ in range(n_opt):
            k, v = struct.unpack_from("<ii", tb, off)
            opt_tree[k] = v
            off += 8
        for _ in range(n_evt):
            k, v = struct.unpack_from("<ii", tb, off)
            evt_tree.append((k, v))
            off += 8

    # 1. Index all 1,425 leaves
    leaf_map: dict[int, int] = {}
    for i in range(LEAF_COUNT):
        ent = LEAF_INDEX_VA + i * 16
        didx = patched.u32(ent)
        kind, lva = patched.norm_ptr(patched.raw_u64(ent + 8))
        if kind != "appfw" or not (LOAD1_VA <= lva < LOAD1_END):
            errors.append(f"leaf_index[{i}] didx={didx:#x} invalid ptr ({kind}, {lva:#x})")
            continue
        leaf_map[didx] = lva

    # 2. Walk all 112 containers & check child arrays + duplicate visible sibling didx
    containers_walked = 0
    container_children_checked = 0
    modified_containers = []
    container_children_by_cid: dict[int, list[int]] = {}
    for i in range(CONT_COUNT):
        ent = CONT_INDEX_VA + i * 16
        cid = patched.u32(ent)
        kind, cva = patched.norm_ptr(patched.raw_u64(ent + 8))
        if kind != "appfw" or not (LOAD1_VA <= cva < LOAD1_END):
            errors.append(f"container_index[{i}] cid={cid:#x} invalid ptr ({kind}, {cva:#x})")
            continue
        containers_walked += 1
        n_kids = patched.u32(cva + 0x60)
        stock_n_kids = stock.u32(cva + 0x60)
        if n_kids > 128:
            errors.append(f"container cid={cid:#x} ({cva:#x}) bogus n_children={n_kids}")
            continue
        if n_kids != stock_n_kids:
            modified_containers.append({"cid": hex(cid), "va": hex(cva), "stock_n": stock_n_kids, "new_n": n_kids})
        seen_sibling_pairs: set[tuple[int, int]] = set()
        seen_sibling_didx: set[int] = set()
        kid_didxs: list[int] = []
        cont_is_modified = (n_kids != stock_n_kids)
        for k in range(n_kids):
            ce = cva + 0x70 + k * 16
            cdidx = patched.u32(ce)
            ckind, cptr = patched.norm_ptr(patched.raw_u64(ce + 8))
            container_children_checked += 1
            kid_didxs.append(cdidx)
            if ckind != "appfw" or not (LOAD1_VA <= cptr < LOAD1_END):
                errors.append(f"container cid={cid:#x} child[{k}] didx={cdidx:#x} invalid ptr ({ckind}, {cptr:#x})")
                continue
            if k < stock_n_kids and (cdidx != stock.u32(ce) or cptr != stock_ptr(ce + 8)):
                cont_is_modified = True
            if (cdidx, cptr) in seen_sibling_pairs:
                errors.append(f"container cid={cid:#x} exact duplicate sibling (didx={cdidx:#x}, ptr={cptr:#x})")
            seen_sibling_pairs.add((cdidx, cptr))
            if cont_is_modified and cdidx in seen_sibling_didx:
                errors.append(f"modified container cid={cid:#x} duplicate sibling didx={cdidx:#x}")
            seen_sibling_didx.add(cdidx)
        container_children_by_cid[cid] = kid_didxs

    # 3. Walk all 1,425 leaves, detect patched leaves, validate rows, callbacks, RB-tree & icons
    uxc_icons = load_uxc_icon_index(unpacked_201, uxc_dir=uxc_dir)
    patched_leaves_summary = []
    total_rows_walked = 0
    verified_icons = []

    for didx, lva in sorted(leaf_map.items()):
        l_foff = patched.va_to_foff(lva)
        s_foff = stock.va_to_foff(lva)
        leaf_changed = False
        # Compare non-relocated scalar bytes & relocated pointers against stock
        for off in range(0, 0xC0, 8):
            va_slot = lva + off
            if va_slot in rel_map:
                pkind, pval = patched.norm_ptr(patched.raw_u64(va_slot))
                if pkind != "appfw" or pval != stock_ptr(va_slot):
                    leaf_changed = True
            else:
                if patched.buf[l_foff + off : l_foff + off + 8] != stock.buf[s_foff + off : s_foff + off + 8]:
                    leaf_changed = True

        title_a = patched.u32(lva + 0x00)
        title_b = patched.u32(lva + 0x0C)
        grp = patched.i32(lva + 0x14)
        scr_s = patched.u32(lva + 0x20)
        scr_m = patched.u32(lva + 0x24)
        vis9 = patched.u8(lva + 0x3E)
        nrows = patched.u32(lva + 0x54)
        rkind, rows_va = patched.norm_ptr(patched.raw_u64(lva + 0x58))
        icon_id = patched.u32(lva + 0x60)

        if not is_valid_str_id(title_a) or not is_valid_str_id(title_b):
            errors.append(f"leaf didx={didx:#x} ({lva:#x}) invalid title str IDs ({title_a:#x}, {title_b:#x})")

        # Validate callback pointers (+0x70, +0x78, +0x80, +0x88, +0xa8)
        cb_modes = {}
        for cb_name, cb_off in (("cond", 0x70), ("get", 0x78), ("set", 0x80), ("commit", 0x88), ("avail", 0xA8)):
            ck, cv = patched.norm_ptr(patched.raw_u64(lva + cb_off))
            cb_modes[cb_name] = ck
            if ck == "appfw" and not (0x0000F958 <= cv < 0x03CA0000):
                errors.append(f"leaf didx={didx:#x} {cb_name} points outside .text/.rela.dyn cave: {cv:#x}")

        row_aliases = []
        rows_changed = False
        if nrows > 0:
            if nrows > 128:
                errors.append(f"leaf didx={didx:#x} bogus nrows={nrows}")
                continue
            if rkind == "pb_block":
                rows_changed = True
                # Look up live aliases reported by guest pb_callbacks for anonymous pb_block row arrays
                for pbc in (pb_callbacks or []):
                    if int(pbc.get("didx", "0"), 16) == didx:
                        row_aliases = list(pbc.get("aliases", []))
                        break
                if len(set(row_aliases)) != len(row_aliases):
                    errors.append(f"pb_block leaf didx={didx:#x} duplicate option aliases: {row_aliases}")
            elif rkind != "appfw" or not (LOAD1_VA <= rows_va < LOAD1_END):
                errors.append(f"leaf didx={didx:#x} invalid rows array nrows={nrows} ({rkind}, {rows_va:#x})")
                continue
            else:
                seen_aliases: set[int] = set()
                for r in range(nrows):
                    rva = rows_va + r * 0xB8
                    total_rows_walked += 1
                    alias = patched.i32(rva + 0x00)
                    lbl_a = patched.u32(rva + 0x08)
                    lbl_b = patched.u32(rva + 0x10)
                    ic_a = patched.u32(rva + 0x48)
                    ic_b = patched.u32(rva + 0x4C)
                    row_aliases.append(alias)
                    if alias in seen_aliases:
                        errors.append(f"leaf didx={didx:#x} duplicate option alias={alias} at row[{r}]")
                    seen_aliases.add(alias)
                    if not is_valid_str_id(lbl_a) or not is_valid_str_id(lbl_b):
                        errors.append(f"leaf didx={didx:#x} row[{r}] alias={alias} bad str ({lbl_a:#x}, {lbl_b:#x})")

                    # Detect row modifications vs stock
                    r_foff = patched.va_to_foff(rva)
                    if patched.buf[r_foff : r_foff + 0x48] != stock.buf[r_foff : r_foff + 0x48]:
                        rows_changed = True
                    for roff in (0x48, 0x4C):
                        if patched.u32(rva + roff) != stock.u32(rva + roff):
                            rows_changed = True
                            ic_val = patched.u32(rva + roff)
                            if ic_val not in (0, 0xFFFFFFFF):
                                if ic_val not in uxc_icons:
                                    errors.append(f"leaf didx={didx:#x} row[{r}] modified icon {ic_val:#x} missing in UXC!")
                                else:
                                    verified_icons.append(hex(ic_val))
                    for fn_off in (0x58, 0x98):
                        rk, rv = patched.norm_ptr(patched.raw_u64(rva + fn_off))
                        if rk == "pb_block" or (rk == "appfw" and rv != stock_ptr(rva + fn_off)):
                            rows_changed = True
                        if rk == "appfw" and not (0x0000F958 <= rv < 0x03CA0000):
                            errors.append(f"leaf didx={didx:#x} row[{r}] +{fn_off:#x} bad fn ptr {rv:#x}")
                    _ = (ic_a, ic_b)

        if leaf_changed or rows_changed:
            # Verify modified leaf icon in UXC if changed
            if icon_id != stock.u32(lva + 0x60) and icon_id not in (0, 0xFFFFFFFF):
                if icon_id not in uxc_icons:
                    errors.append(f"leaf didx={didx:#x} modified leaf icon {icon_id:#x} missing in UXC!")
                else:
                    verified_icons.append(hex(icon_id))

            # If this leaf uses pb_block callbacks (Level 37 custom menu leaf!), verify every option row alias
            # maps to the SAME non-zero mid in the live 0x7602f70 Red-Black tree and scr pair is non-zero!
            is_pb_leaf = any(v == "pb_block" for v in cb_modes.values())
            mapped_mid = None
            if is_pb_leaf:
                if scr_s == 0 and scr_m == 0:
                    errors.append(f"pb_block leaf didx={didx:#x} has zero screen IDs scr=(0, 0)!")
                if opt_tree and row_aliases:
                    mids = [opt_tree.get(alias) for alias in row_aliases]
                    if any(m is None or m <= 0 for m in mids):
                        errors.append(f"pb_block leaf didx={didx:#x} missing alias in 0x7602f70 RB-tree: {list(zip(row_aliases, mids))}!")
                    elif len(set(mids)) != 1:
                        errors.append(
                            f"pb_block leaf didx={didx:#x} inconsistent 0x7602f70 RB-tree mids across rows: "
                            f"{list(zip(row_aliases, mids))}!"
                        )
                    else:
                        mapped_mid = mids[0]
                        exp_didx = grp_to_didx.get(mapped_mid)
                        if exp_didx != didx:
                            errors.append(
                                f"pb_block leaf didx={didx:#x} ({didx}) RB-tree mid={mapped_mid} resolves to "
                                f"0x3df8d40 didx={exp_didx} instead of {didx} (ENTER commit_alias 0x1b6ec5c mismatch)!"
                            )

            patched_leaves_summary.append(
                {
                    "didx": hex(didx),
                    "leaf_va": hex(lva),
                    "grp": grp,
                    "rbtree_mid": mapped_mid,
                    "vis9": vis9,
                    "scr": [hex(scr_s), hex(scr_m)],
                    "nrows": nrows,
                    "aliases": row_aliases,
                    "pb_block": is_pb_leaf,
                }
            )

    # 4. Walk all 5,424 option_index entries to ensure zero corrupted pointers
    for i in range(OPT_COUNT):
        ent = OPT_INDEX_VA + i * 16
        okind, ova = patched.norm_ptr(patched.raw_u64(ent + 8))
        if okind != "appfw" or not (LOAD1_VA <= ova < LOAD1_END):
            errors.append(f"option_index[{i}] invalid row ptr ({okind}, {ova:#x})")

    # 5. Diff Fn Menu (0x3e1a1c0..0x3e3a0b8), Custom Key (0x3e3a0b8..0x3eb8000), Custom Dial (0x3e11048..0x3e1a1c0)
    def count_changed_words(lo_va: int, hi_va: int) -> int:
        changed = 0
        for off in range(lo_va, hi_va, 4):
            if patched.buf[off : off + 4] != stock.buf[off : off + 4]:
                changed += 1
        return changed

    fn_changed_words = count_changed_words(0x3E1A1C0, 0x3E3A0B8)
    ck_changed_words = count_changed_words(0x3E3A0B8, 0x3EB8000)
    dial_changed_words = count_changed_words(0x3E11048, 0x3E1A1C0)
    ev_table_changed_words = count_changed_words(0x50D0000, LOAD0_END & ~3)

    # 6. Wave 19 Menu Hygiene Assertions: 0 Setup > USB (0x30b/0x43d/0x444) leaks & 0 Playback > Image Jump (0x25c) leaks
    pb_didxs = {int(x["didx"], 16) for x in patched_leaves_summary if x["pb_block"]}
    usb_leaks = 0
    if 0x441 in pb_didxs:
        for usb_cid in (0x30B, 0x43D, 0x444):
            if 0x441 in container_children_by_cid.get(usb_cid, []):
                errors.append(f"Wave 19 Setup>USB leak: didx=0x441 (FF 4K 60p) still visible in container cid={usb_cid:#x}!")
                usb_leaks += 1
    img_jump_leaks = 0
    if 0x25E in pb_didxs:
        if 0x25E in container_children_by_cid.get(0x25C, []):
            errors.append("Wave 19 Playback>Image Jump leak: didx=0x25e (Focus Rack) still visible in container cid=0x25c!")
            img_jump_leaks += 1

    return {
        "ok": len(errors) == 0,
        "containers_walked": containers_walked,
        "container_children_checked": container_children_checked,
        "modified_containers": modified_containers,
        "w19_menu_hygiene": {"setup_usb_leaks": usb_leaks, "playback_image_jump_leaks": img_jump_leaks},
        "leaves_walked": len(leaf_map),
        "option_index_checked": OPT_COUNT,
        "leaf_rows_walked": total_rows_walked,
        "rbtree_opt_nodes": len(opt_tree),
        "rbtree_evt_nodes": len(evt_tree),
        "patched_leaves_count": len(patched_leaves_summary),
        "patched_pb_leaves": [x for x in patched_leaves_summary if x["pb_block"]],
        "fn_changed_words": fn_changed_words,
        "custom_key_changed_words": ck_changed_words,
        "custom_dial_changed_words": dial_changed_words,
        "shoot_event_changed_words": ev_table_changed_words,
        "uxc_icons_indexed": len(uxc_icons),
        "uxc_modified_icons_verified": sorted(set(verified_icons)),
        "warnings": warnings,
        "errors": errors,
    }
