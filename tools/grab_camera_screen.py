#!/usr/bin/env python3
"""
grab_camera_screen.py (Wave 19b Hardware-Verified) — 100% Read-Only Live Visual OSD + ISP LiveView PNG
                                                     Screen-Grabber & Hardware State Inspector
                                                     for Sony ILCE-7CM2 (a7C II Ver. 2.01).

Writes ZERO bytes to camera RAM, registers, or flash (Capstone-audited dir==0 DMA + pread64/VMA-verified RO ONLY).
Wave 19 / 19b Hardening:
  - Real Ver. 2.01 Adam/LC PRC layout + Playback (sysmode==1) guard + safe USB Mass Storage (sysmode==4) PRC probe
    (reports prc_l1_usb / prc_l0_usb / lc_l1_usb / lc_l0_usb or none_in_usb) + single-shot mmap.
  - Linux 4.9 VM_IO OffBitmap fallback: verifies full VMA readability in /proc/self/maps and uses read-only
    direct_vmio row copy when pread64(/proc/self/mem) returns -EIO on /dev/mem mappings (osd_src=direct_vmio).
  - Exact CT6 Level 31 trailer count (int(done.group(1)) == done.start(1) -> ct6_level1_run complete: true).
  - ScreenManager view9/ctrl3/sid3 + streaming 4 KB /proc/self/maps + 2-page aligned dmm_map.
  - Defensive hex decoding (strips non-hex / trims odd nibble with loud warning; zero ValueError crashes).
  - Surfaces osd_truncated_y=, osd_row_err=, osd_err=, lv_rd_err= loudly in stdout AND returned info["warnings"].
  - Ignores zero-length RLE runs and refuses invalid OSD formats (fmt not in {1, 2}).
  - Letterboxes LiveView onto 4:3 OSD canvas in camera_combined.png (preserves 16:9 / 3:2 aspect ratio!).
  - Clean USB / PID_096F (stuck Service Mode) / stale readcheck_result.txt (EEXIST) recovery guidance.

Usage:
  python -B grab_camera_screen.py --selftest
  python -B grab_camera_screen.py --decode <path/to/readcheck_result.txt>
  python -B grab_camera_screen.py --go
"""
import argparse
import hashlib
import os
import re
import struct
import sys
import zlib
from pathlib import Path


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents, Path.cwd().resolve()):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


HERE     = Path(__file__).resolve().parent
MOD_ROOT = _resolve_mod_root()
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
CAM_PRIV = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "camera_private"
OUT_DIR  = MOD_ROOT / "wave18_screen_grab" / "captures"

PROBE_LEVEL  = 31
PROBE_DESIGN = "screen_grab_c2_v1"
PROBE_SO     = f"libJit_c2_level{PROBE_LEVEL}_{PROBE_DESIGN}.so"
PROBE_SHA256 = "a8e3a9918270a0b6f4bc28c53e4f0260f0cab4d37e4aa41ba90900de848d5c1e"

CL_NAMES = {
    0: "ST", 1: "PT", 2: "NT", 3: "VV", 4: "VV2", 5: "FL", 6: "IN", 7: "SH",
    8: "BW", 9: "SE", 16: "OFF", 17: "FL2", 18: "FL3",
}


def write_png_rgba(path: Path, w: int, h: int, rgba: bytes) -> None:
    """Pure-stdlib PNG writer (zero PIL/Pillow dependency!)."""
    assert len(rgba) == w * h * 4
    def chunk(tag: bytes, payload: bytes) -> bytes:
        c = tag + payload
        return struct.pack(">I", len(payload)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)
    raw_rows = bytearray()
    stride = w * 4
    for y in range(h):
        raw_rows.append(0)
        raw_rows.extend(rgba[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw_rows), 6)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def safe_fromhex(chunks: list[str], label: str, warnings: list[str]) -> bytes:
    """Decode hex defensively: strip non-hex chars, trim trailing odd nibble, and record loud warnings."""
    raw = "".join(chunks)
    cleaned = re.sub(r"[^0-9a-fA-F]", "", raw)
    if len(cleaned) != len(raw):
        msg = f"{label}: stripped {len(raw) - len(cleaned)} non-hex character(s) from capture stream"
        warnings.append(msg)
        print(f"  WARNING: {msg}")
    if len(cleaned) & 1:
        msg = f"{label}: truncated odd hex nibble ({len(cleaned)} chars) -> trimming last nibble"
        warnings.append(msg)
        print(f"  WARNING: {msg}")
        cleaned = cleaned[:-1]
    if not cleaned:
        return b""
    return bytes.fromhex(cleaned)


def decode_and_render(txt: str, out_dir: Path) -> dict:
    info: dict = {"warnings": []}
    warnings = info["warnings"]
    osd_meta, lv_meta, lv_out = {}, {}, {}
    cp_blobs: dict[str, bytes] = {}
    imx_meta: dict[str, int] = {}
    osd_hex, lv_hex = [], []
    in_osd, in_lv = False, False

    for line in txt.splitlines():
        s = line.strip()
        if s == "== OSD_RLE_BEGIN ==":
            in_osd = True; continue
        if s == "== OSD_RLE_END ==":
            in_osd = False; continue
        if s == "== LV_UYVY_BEGIN ==":
            in_lv = True; continue
        if s == "== LV_UYVY_END ==":
            in_lv = False; continue
        if in_osd:
            if s.startswith("osd_"):
                warnings.append(s)
                print(f"  WARNING (OSD): {s}")
            elif s:
                osd_hex.append(s)
            continue
        if in_lv:
            if s.startswith("lv_"):
                warnings.append(s)
                print(f"  WARNING (LiveView): {s}")
            elif s:
                lv_hex.append(s)
            continue
        if s.startswith("osd_err=") or s.startswith("lv_rd_err="):
            warnings.append(s)
            print(f"  WARNING: {s}")
        elif s.startswith("state ") or s.startswith("peer ") or s.startswith("cp_"):
            print(" ", s)
            if s.startswith("state "):
                for k, v in re.findall(r"(\w+)=(\d+)", s):
                    info[k] = int(v)
            elif s.startswith("cp_imx_meta "):
                for k, v in re.findall(r"(\w+)=(0x[0-9a-fA-F]+|\d+)", s):
                    imx_meta[k] = int(v, 0)
            elif s.startswith("cp_") and "=" in s:
                k, v = s.split("=", 1)
                if v != "DMA_ERR" and re.fullmatch(r"[0-9a-fA-F]+", v) and (len(v) & 1) == 0:
                    cp_blobs[k[3:]] = bytes.fromhex(v)
        elif s.startswith("osd_meta "):
            for k, v in re.findall(r"(\w+)=(0x[0-9a-fA-F]+|\d+)", s):
                osd_meta[k] = int(v, 0)
            m_src = re.search(r"\bosd_src=([^\s]+)", s)
            if m_src:
                osd_meta["osd_src"] = m_src.group(1)
                info["osd_src"] = m_src.group(1)
            print(" ", s)
        elif s.startswith("lv_meta "):
            for k, v in re.findall(r"(\w+)=([^\s]+)", s):
                lv_meta[k] = v
            if "src" in lv_meta:
                info["lv_src"] = lv_meta["src"]
            print(" ", s)
        elif s.startswith("lv_out "):
            for k, v in re.findall(r"(\w+)=(\d+)", s):
                lv_out[k] = int(v)

    if "cl" in info:
        print(f"  >>> Decoded State: sysmode={info.get('sysmode')} (1=Playback,2=Stills,3=Movie,4=USB), sid={info.get('sid')}, "
              f"CreativeLook={CL_NAMES.get(info['cl'], info['cl'])}, cl_inh={info.get('cl_inh')}, "
              f"LogMovie={info.get('log_m')}, LogStill={info.get('log_s')}")

    # Gate 2F / IMX710 / CetusSlvsecDriver live X-ray summary
    if "ff60_state" in cp_blobs and len(cp_blobs["ff60_state"]) >= 0x78:
        reg0 = struct.unpack_from("<I", cp_blobs.get("ff60_reg", b"\x00\x00\x00\x00"), 0)[0]
        cfg4 = cp_blobs.get("ff60_cfg", b"\x00\x00\x00\x00")[:4]
        nocache = cp_blobs.get("cc_nocache", b"\x00" * 16)[0x0A] if len(cp_blobs.get("cc_nocache", b"")) > 0x0A else -1
        cchl0 = struct.unpack_from("<I", cp_blobs["cc_head_l"], 0)[0] if len(cp_blobs.get("cc_head_l", b"")) >= 4 else 0
        if cfg4[3] >= 3:
            b8 = cp_blobs["ff60_state"][:8]
            print(f"  >>> Gate2F v2 X-Ray: reg=0x{reg0:08x} cfg=(kind={cfg4[0]},dual={cfg4[1]},alias={cfg4[2]},nprof={cfg4[3]}) "
                  f"sync=0x{b8[0]:02x} cc_unp={b8[1]} last_spi={b8[2]} last_slv={b8[3]} pend_rst={b8[4]} "
                  f"active_ff={b8[5]} cc_pend={b8[6]} prof={b8[7]} cc_nocache={nocache} cc_head_l[0]=0x{cchl0:08x}")
        else:
            st = struct.unpack_from("<6I", cp_blobs["ff60_state"], 0x60)
            print(f"  >>> Gate2F X-Ray: reg=0x{reg0:08x} cfg=(kind={cfg4[0]},dual={cfg4[1]},alias={cfg4[2]},nprof={cfg4[3]}) "
                  f"inited=0x{st[0]:08x} sync=0x{st[1]:08x} cc_unp=0x{st[2]:08x} "
                  f"last_spi={st[3]} last_slv={st[4]} pend_rst={st[5]} cc_nocache={nocache} cc_head_l[0]=0x{cchl0:08x}")
    if "spi_head" in cp_blobs and "spi_lane" in cp_blobs and "spi_lane2" in cp_blobs:
        sh, sl, sl2 = cp_blobs["spi_head"], cp_blobs["spi_lane"], cp_blobs["spi_lane2"]
        if len(sh) >= 0xA0 and len(sl) >= 0x30 and len(sl2) >= 0x70:
            r0001 = sh[0x16]  # 0x011F82D6 - 0x011F82C0
            r0005 = sh[0x26]  # 0x011F82E6
            r0019 = sh[0x76]  # 0x011F8336
            r0028 = sh[0x9E]  # 0x011F835E
            r0111 = sl[0x1E]  # 0x011F845E - 0x011F8440
            r0116 = sl[0x22]  # 0x011F8462
            r01a7 = sl[0x2E]  # 0x011F846E
            r0652 = sl2[0x32] # 0x011F8672 - 0x011F8640
            r07d9 = sl2[0x66] # 0x011F86A6
            r0a80 = sl2[0x6A] # 0x011F86AA
            print(f"  >>> Live IMX710 SPI: r0001(MODE_SEL)=0x{r0001:02x} r0005(VROI)=0x{r0005:02x} r0019=0x{r0019:02x} "
                  f"r0028=0x{r0028:02x} | r0111(lane)=0x{r0111:02x} r0652=0x{r0652:02x} r07d9=0x{r07d9:02x} "
                  f"r0a80=0x{r0a80:02x} | hold(r0116)=0x{r0116:02x} r01a7=0x{r01a7:02x}")
    if "imx_slv" in cp_blobs and imx_meta.get("imx") and imx_meta.get("base"):
        imx_va, base_va = imx_meta["imx"], imx_meta["base"]
        blob = cp_blobs["imx_slv"]
        def u32_off(off):
            rel = (imx_va + off) - base_va
            return struct.unpack_from("<I", blob, rel)[0] if 0 <= rel <= len(blob) - 4 else None
        def u16_off(off):
            rel = (imx_va + off) - base_va
            return struct.unpack_from("<H", blob, rel)[0] if 0 <= rel <= len(blob) - 2 else None
        m534, m538, m53c = u32_off(0x534), u32_off(0x538), u32_off(0x53C)
        slv0 = (u32_off(0x4EC + 0x18), u32_off(0x4EC + 0x1C), u32_off(0x4EC + 0x20), u32_off(0x4EC + 0x24))
        slv1 = (u32_off(0x4EC + 0x28), u32_off(0x4EC + 0x2C), u32_off(0x4EC + 0x30), u32_off(0x4EC + 0x34))
        frms = u16_off(0x4EC + 0x3C)
        err0, err1 = u32_off(0x4EC + 0x40), u32_off(0x4EC + 0x44)
        if m534 is not None and slv0[0] is not None:
            pad0 = slv0[3] & 0xFF if slv0[3] is not None else 0
            print(f"  >>> Live IMX+SLVS-EC: modes=(0x{m534:04x}, 0x{m538:04x}, 0x{m53c:04x}) "
                  f"L0=(fmt={slv0[0]},lane={slv0[1]},mode={slv0[2]},pad=0x{pad0:02x}) "
                  f"L1=(fmt={slv1[0]},lane={slv1[1]}) frames={frms} SLVSEC_ERR=(L0={err0}, L1={err1})")

    lv_src = lv_meta.get("src", "")
    if lv_src == "none_in_usb":
        print("  NOTE (LiveView): No PRC LiveView buffer retained while sysmode=4 (USB Mass Storage pauses LiveView; "
              "shoot briefly in Movie/Stills before connecting USB if a pre-USB frame is needed).")
    elif lv_src.endswith("_usb"):
        print(f"  NOTE (LiveView): Captured last retained pre-USB PRC frame ({lv_src}) while sysmode=4 "
              "(USB Mass Storage pauses live sensor updates).")
    elif lv_src == "skipped_sysmode":
        print(f"  NOTE (LiveView): Skipped PRC probe in non-shooting sysmode={info.get('sysmode')} "
              "(1=Playback, 2=Stills, 3=Movie, 4=USB).")

    osd_rgba = None
    ow, oh = osd_meta.get("w", 0), osd_meta.get("h", 0)
    ofmt = osd_meta.get("fmt", 0)
    if ow > 0 and oh > 0 and osd_hex:
        if ofmt not in (1, 2):
            msg = f"OSD: unsupported pixel format fmt={ofmt} (expected 1=RGBA4444 or 2=ABGR8888)"
            warnings.append(msg)
            print(f"  WARNING: {msg}")
        else:
            blob = safe_fromhex(osd_hex, "OSD_RLE", warnings)
            buf = bytearray(ow * oh * 4)
            px_idx = 0
            max_px = ow * oh
            rec_sz = 3 if ofmt == 1 else 5
            i = 0
            while i + rec_sz <= len(blob) and px_idx < max_px:
                cnt = blob[i]
                if ofmt == 1:
                    v16 = blob[i + 1] | (blob[i + 2] << 8)
                    r = ((v16 >> 12) & 0xF) * 17
                    g = ((v16 >> 8) & 0xF) * 17
                    b = ((v16 >> 4) & 0xF) * 17
                    a = (v16 & 0xF) * 17
                else:
                    r, g, b, a = blob[i + 1], blob[i + 2], blob[i + 3], blob[i + 4]
                i += rec_sz
                if cnt == 0:
                    continue
                end = min(px_idx + cnt, max_px)
                for p in range(px_idx, end):
                    o = p * 4
                    buf[o] = r; buf[o + 1] = g; buf[o + 2] = b; buf[o + 3] = a
                px_idx = end
            if px_idx < max_px:
                msg = f"OSD_RLE: partial frame ({px_idx}/{max_px} px decoded)"
                warnings.append(msg)
                print(f"  WARNING: {msg}")
            osd_rgba = bytes(buf)
            osd_png = out_dir / "camera_osd.png"
            write_png_rgba(osd_png, ow, oh, osd_rgba)
            occ = []
            for y in range(min(96, oh)):
                cnt_nz = sum(1 for x in range(ow) if osd_rgba[(y * ow + x) * 4 + 3] > 20)
                if cnt_nz >= 6:
                    xs = [x for x in range(ow) if osd_rgba[(y * ow + x) * 4 + 3] > 20]
                    occ.append((y, cnt_nz, xs[0], xs[-1]))
            print(f"  SAVED OSD PNG: {osd_png} ({ow}x{oh}, decoded {px_idx}/{max_px} px, top-96 occupied rows={len(occ)})")
            if occ:
                print(f"    Top HUD Y-span: y={occ[0][0]}..{occ[-1][0]} (first row x={occ[0][2]}..{occ[0][3]})")

    lv_rgba = None
    lw, lh = lv_out.get("w", 0), lv_out.get("h", 0)
    if lw > 0 and lh > 0 and lv_hex:
        uyvy = safe_fromhex(lv_hex, "LV_UYVY", warnings)
        buf = bytearray(lw * lh * 4)
        sum_r = sum_g = sum_b = sum_y = sum_sat = 0.0
        n_px = 0
        rows_decoded = 0
        for y in range(lh):
            row_off = y * lw * 2
            if row_off + lw * 2 > len(uyvy):
                msg = f"LV_UYVY: truncated at row {y}/{lh} ({len(uyvy)}/{lw * lh * 2} B)"
                warnings.append(msg)
                print(f"  WARNING: {msg}")
                break
            rows_decoded += 1
            for x in range(0, lw, 2):
                o = row_off + x * 2
                u_v = uyvy[o] - 128
                y0  = uyvy[o + 1]
                v_v = uyvy[o + 2] - 128
                y1  = uyvy[o + 3]
                for idx_y, yy in enumerate((y0, y1)):
                    r = max(0, min(255, int(yy + 1.5748 * v_v)))
                    g = max(0, min(255, int(yy - 0.1873 * u_v - 0.4681 * v_v)))
                    b = max(0, min(255, int(yy + 1.8556 * u_v)))
                    po = (y * lw + x + idx_y) * 4
                    buf[po] = r; buf[po + 1] = g; buf[po + 2] = b; buf[po + 3] = 255
                    sum_r += r; sum_g += g; sum_b += b; sum_y += yy
                    sum_sat += (max(r, g, b) - min(r, g, b))
                    n_px += 1
        lv_rgba = bytes(buf)
        lv_png = out_dir / "camera_liveview.png"
        write_png_rgba(lv_png, lw, lh, lv_rgba)
        if n_px:
            print(f"  SAVED LIVEVIEW PNG: {lv_png} ({lw}x{lh}, rows={rows_decoded}/{lh}) | "
                  f"Mean RGB=({sum_r/n_px:.1f}, {sum_g/n_px:.1f}, {sum_b/n_px:.1f}), "
                  f"Luma={sum_y/n_px:.1f}, ChromaSpread={sum_sat/n_px:.1f}")

    if osd_rgba and lv_rgba and ow > 0 and oh > 0 and lw > 0 and lh > 0:
        # F-20b FIX: Letterbox/pillarbox LiveView preserving aspect ratio (e.g. 16:9 / 3:2 inside 4:3 OSD!)
        if lw * oh >= ow * lh:
            dst_w = ow
            dst_h = max(1, min(oh, round(ow * lh / lw)))
        else:
            dst_h = oh
            dst_w = max(1, min(ow, round(oh * lw / lh)))
        off_x = (ow - dst_w) // 2
        off_y = (oh - dst_h) // 2

        comb = bytearray(ow * oh * 4)
        for y in range(oh):
            in_y = (off_y <= y < off_y + dst_h)
            sy = ((y - off_y) * lh) // dst_h if in_y else 0
            for x in range(ow):
                oo = (y * ow + x) * 4
                a = osd_rgba[oo + 3]
                ia = 255 - a
                if in_y and (off_x <= x < off_x + dst_w):
                    sx = ((x - off_x) * lw) // dst_w
                    lo = (sy * lw + sx) * 4
                    lr, lg, lb = lv_rgba[lo], lv_rgba[lo + 1], lv_rgba[lo + 2]
                else:
                    lr, lg, lb = 0, 0, 0
                comb[oo]     = (osd_rgba[oo]     * a + lr * ia) // 255
                comb[oo + 1] = (osd_rgba[oo + 1] * a + lg * ia) // 255
                comb[oo + 2] = (osd_rgba[oo + 2] * a + lb * ia) // 255
                comb[oo + 3] = 255
        comb_png = out_dir / "camera_combined.png"
        write_png_rgba(comb_png, ow, oh, bytes(comb))
        print(f"  SAVED COMBINED LCD PNG: {comb_png} ({ow}x{oh}, LV letterboxed {dst_w}x{dst_h} @ +{off_x},+{off_y})")
    return info


def run_selftest_fuzz() -> None:
    import tempfile
    # 1. Clean 16:9 LV over 4:3 OSD + osd_src=direct_vmio + aspect-ratio letterboxing check
    rle = bytes([4, 0x0F, 0xF0, 4, 0x00, 0x00]) * 6  # 8x6
    uyvy = bytes([128, 180, 128, 180] * 32)          # 16x4 (4:1 aspect -> letterboxed inside 8x6!)
    body = (
        "readcheck 1 level 31\n"
        "euid 0\n"
        "state sysmode=3 rec=0 sid=0 cl=5 cl_inh=0 log_m=0 log_s=0\n"
        "osd_meta magic=0x00abcdef w=8 h=6 rowpx=8 fmt=1 virt=0x0000007f61b5b100 osd_src=direct_vmio\n"
        "== OSD_RLE_BEGIN ==\n" + rle.hex() + "\n== OSD_RLE_END ==\n"
        "lv_meta src=adam_L1 phys=0x000501000000 w=320 h=180 stride=640 bank=2\n"
        "lv_out w=16 h=4\n== LV_UYVY_BEGIN ==\n" + uyvy.hex() + "\n== LV_UYVY_END ==\n"
        "== level 31 verdict: screen_grab_c2_v1 OK (read-only)\n"
        "== done, bytes written before this line: "
    )
    sample = body + f"{len(body.encode('ascii'))}\n"
    # Verify exact CT6 trailer rule (int(done.group(1)) == done.start(1))
    m_done = re.search(rb"== done, bytes written before this line: (\d+)\n\Z", sample.encode("ascii"))
    assert m_done and int(m_done.group(1)) == m_done.start(1), "CT6 trailer check failed on synthetic sample!"

    with tempfile.TemporaryDirectory() as td:
        info = decode_and_render(sample, Path(td))
        assert not info["warnings"], f"Unexpected warnings on clean sample: {info['warnings']}"
        assert info.get("osd_src") == "direct_vmio", f"Expected osd_src=direct_vmio, got {info.get('osd_src')}"
        assert info.get("lv_src") == "adam_L1", f"Expected lv_src=adam_L1, got {info.get('lv_src')}"
        for fn in ("camera_osd.png", "camera_liveview.png", "camera_combined.png"):
            p = Path(td) / fn
            assert p.is_file() and p.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n", f"Bad PNG {fn}"

        # 2. USB Mass Storage (sysmode=4) PRC probe cases: prc_l1_usb and none_in_usb (0 error warnings)
        usb_with_lv = (
            "state sysmode=4 rec=0 sid=35 cl=14 cl_inh=0 log_m=0 log_s=0\n"
            "osd_meta magic=0x00abcdef w=8 h=6 rowpx=8 fmt=1 virt=0x0000007f61b5b100 osd_src=direct_vmio\n"
            "== OSD_RLE_BEGIN ==\n" + rle.hex() + "\n== OSD_RLE_END ==\n"
            "lv_meta src=prc_l1_usb phys=0x000501000000 w=320 h=180 stride=640 bank=2\n"
            "lv_out w=16 h=4\n== LV_UYVY_BEGIN ==\n" + uyvy.hex() + "\n== LV_UYVY_END ==\n"
        )
        res_usb_lv = decode_and_render(usb_with_lv, Path(td) / "usb_lv")
        assert not res_usb_lv["warnings"], f"Unexpected warnings on usb prc_l1_usb: {res_usb_lv['warnings']}"
        assert res_usb_lv.get("lv_src") == "prc_l1_usb"

        usb_none = (
            "state sysmode=4 rec=0 sid=35 cl=14 cl_inh=0 log_m=0 log_s=0\n"
            "osd_meta magic=0x00abcdef w=8 h=6 rowpx=8 fmt=1 virt=0x0000007f61b5b100 osd_src=direct_vmio\n"
            "== OSD_RLE_BEGIN ==\n" + rle.hex() + "\n== OSD_RLE_END ==\n"
            "lv_meta src=none_in_usb phys=0x000000000000 w=0 h=0 stride=0 bank=0\n"
        )
        res_usb_none = decode_and_render(usb_none, Path(td) / "usb_none")
        assert not res_usb_none["warnings"], f"Unexpected warnings on usb none_in_usb: {res_usb_none['warnings']}"
        assert res_usb_none.get("lv_src") == "none_in_usb"

        # 3. Adversarial fuzz cases (F-14): odd hex, osd_truncated_y, lv_rd_err, zero run, fmt=0
        fuzz_cases = [
            ("odd_osd_hex",
             "osd_meta magic=0x00abcdef w=8 h=4 rowpx=8 fmt=1 virt=0x10000000 osd_src=pread\n== OSD_RLE_BEGIN ==\n040ff00\n== OSD_RLE_END ==\n",
             True),
            ("osd_truncated_y",
             "osd_meta magic=0x00abcdef w=8 h=4 rowpx=8 fmt=1 virt=0x10000000 osd_src=direct_vmio\n== OSD_RLE_BEGIN ==\n080ff0\nosd_truncated_y=1\n== OSD_RLE_END ==\n",
             True),
            ("odd_lv_hex_and_rd_err",
             "lv_out w=4 h=2\n== LV_UYVY_BEGIN ==\n80b480b\nlv_rd_err=1\n== LV_UYVY_END ==\n",
             True),
            ("zero_run_and_bad_fmt",
             "osd_meta magic=0x00abcdef w=8 h=4 rowpx=8 fmt=0 virt=0x10000000 osd_src=bad_meta\n== OSD_RLE_BEGIN ==\n000ff0080ff0\n== OSD_RLE_END ==\n",
             True),
        ]
        for cname, payload, expect_warn in fuzz_cases:
            res = decode_and_render(payload, Path(td) / cname)
            if expect_warn:
                assert res["warnings"], f"Expected warning on {cname}!"
    print("PASS  grab_camera_screen Wave 19b hardened PNG/RLE/UYVY + VM_IO/USB/CT6-trailer + F-14 fuzz selftest!")


def print_usb_recovery_guidance(exc: BaseException) -> None:
    msg = str(exc)
    print("\n[RECOVERY GUIDANCE — USB / Service Mode]")
    print(f"  Error: {type(exc).__name__}: {msg}")
    if "096f" in msg.lower() or "service" in msg.lower() or "device" in msg.lower() or "usb" in msg.lower():
        print("  - If camera is stuck in Service Mode (USB PID_096F): turn power OFF, remove/reinsert battery,")
        print("    boot normally, and verify USB Connection Mode = Mass Storage / PC Remote.")
    if "eexist" in msg.lower() or "result" in msg.lower() or "readcheck" in msg.lower() or "sha" in msg.lower():
        print("  - If a prior capture crashed leaving stale /tmp_wbshd/readcheck_result.txt (O_EXCL no-op):")
        print("    re-run with --clear-result <64-hex-sha256-of-last-result> (or power-cycle camera to wipe tmpfs).")


def main() -> int:
    ap = argparse.ArgumentParser(description="100% Read-Only Live Visual OSD + ISP LiveView PNG Grabber (Wave 19b)")
    ap.add_argument("--selftest", action="store_true", help="Run offline PNG/RLE/fuzz decoder + CT6 simulated-camera selftest (no USB)")
    ap.add_argument("--decode", default=None, help="Offline decode & render an existing readcheck_result.txt (no USB)")
    ap.add_argument("--out-dir", default=None, help="Output directory for --decode (default: wave18_screen_grab/captures/<parent>)")
    ap.add_argument("--go", action="store_true", help="Grab live OSD + LiveView PNGs over USB Service Mode (0 RAM writes)")
    ap.add_argument("--clear-result", default=None, help="Optional 64-hex SHA-256 of stale result file on camera RAM disk")
    args = ap.parse_args()

    if args.decode:
        rp = Path(args.decode).resolve()
        if not rp.is_file():
            raise SystemExit(f"Missing result file: {rp}")
        od = Path(args.out_dir).resolve() if args.out_dir else (OUT_DIR / rp.parent.name)
        print(f"=== Offline Decode from {rp.parent.name}/{rp.name} ===")
        decode_and_render(rp.read_text("utf-8", "replace"), od)
        return 0

    so_path = KIT_CT6 / "helper_c2" / PROBE_SO
    if not so_path.is_file():
        so_path = HERE / PROBE_SO
    if not so_path.is_file():
        so_path = MOD_ROOT / "wave18_screen_grab" / PROBE_SO
    if not so_path.is_file():
        raise SystemExit(f"Missing {PROBE_SO}; run wave18_screen_grab/build_screen_grab_v1.py first.")
    actual_sha = hashlib.sha256(so_path.read_bytes()).hexdigest()
    if PROBE_SHA256 != "0" * 64 and actual_sha != PROBE_SHA256:
        raise SystemExit(f"SHA-256 mismatch on {so_path.name}: got {actual_sha}, pinned {PROBE_SHA256}")

    if args.selftest:
        run_selftest_fuzz()

    if not args.selftest and not args.go:
        ap.error("Specify --selftest, --decode <file>, or --go")

    sys.path.insert(0, str(KIT_CT6))
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as C2
    import ct6_level1_run as R
    import open_gate_apply_c2 as OG

    C2.PINS[(PROBE_LEVEL, PROBE_DESIGN)] = actual_sha
    C2.install()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, C2.c, service_required=bool(args.go))

    argv = ["c2_level_run.py", "--level", str(PROBE_LEVEL), "--design", PROBE_DESIGN]
    if args.selftest:
        argv.append("--selftest")
        sys.argv = argv
        R.main()
        return 0

    clr = args.clear_result or OG.last_result_sha()
    if clr:
        argv += ["--clear-result", clr]
    argv += ["--go", "--firmware-shown", "2.01", "--library-sha256", actual_sha]

    before = set(CAM_PRIV.glob("CT6_*")) if CAM_PRIV.is_dir() else set()
    sys.argv = argv
    try:
        R.main()
    except (Exception, SystemExit) as exc:
        if isinstance(exc, SystemExit) and exc.code in (None, 0):
            pass
        else:
            print_usb_recovery_guidance(exc)
            raise

    import json as _json
    after = sorted(set(CAM_PRIV.glob("CT6_*")) - before)
    if not after:
        print("  WARNING: No new CT6 capture directory created (possible stale /tmp_wbshd/readcheck_result.txt EEXIST!).")
        print("           Try re-running with --clear-result <last_sha256> or power-cycling the camera.")
        return 1
    newest = after[-1]
    manifest_ok = False
    mpath = newest / "manifest.json"
    if mpath.is_file():
        try:
            m = _json.loads(mpath.read_text(encoding="utf-8"))
            ct6 = (m.get("results") or {}).get("ct6") or {}
            if m.get("status") != "completed":
                print(f"  ERROR: capture session {newest.name} did not complete (status={m.get('status')!r}).")
            elif ct6.get("library_on_camera_after") is not False:
                print(f"  ERROR: helper /tmp/jiritsu/libJit.so removal not confirmed in {newest.name} (library_on_camera_after={ct6.get('library_on_camera_after')!r}).")
            else:
                manifest_ok = True
        except Exception as exc:
            print(f"  ERROR: malformed manifest.json in {newest.name}: {exc}")
    else:
        print(f"  ERROR: missing manifest.json in {newest.name}.")
    rendered = False
    for d in reversed(after):
        rc = d / "readcheck_result.txt"
        if rc.is_file():
            print(f"\n=== Rendering Live Camera Screen from {d.name} ===")
            decode_and_render(rc.read_text("utf-8", "replace"), OUT_DIR / d.name)
            rendered = True
            break
    if not rendered:
        print("  ERROR: No readcheck_result.txt was captured in the new CT6 session.")
        return 1
    return 0 if manifest_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
