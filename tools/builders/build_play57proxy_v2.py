"""Build, verify & compile play57proxy_c2_v2 (L19/L20, libmpr.so RX cave 0x2e4ac0..0x2e4fff, 0 B .data/.bss):
  Fixes EVERY binary-proven cause of "no playback on 5.7k tried played video no error but just froze":
  1. MoviePlayer::SetDecStartParam @ 0x101be0 (cave_decstart_audio):
       When XavcsMovieReader hasAudio (+0x4a8) == 0 or audioTrackNum (+0x4ac) == 0 (AAC proxy muted
       by cave_mute_aac), forces w1 = 1 -> stock 0x101c48 (audioPiStartIndexNum = -1,
       audioInfoStartIndexNum = -1). Inside av-cam.bin this sets is_valid_audio_index = 0 -> skips
       unwritten DMM API[1] & ZM_AACD_ audio DSP, sets sfmc_dec_output audio_enabled = 0 -> enters
       video-only state 0x13 (free-running video clock) -> fires DEC_FRAME_HIDE_TO_SHOW cleanly!
  2. Clean Non-Freezing No-Proxy Reject in og_proxy_redirect (0x0ff364 GetPbStartParam, 0x100228 ChangeContents):
       If a >4096 clip (5.7K/6.9K) has NO valid <=4096 proxy on card, sets video_codec = 2 (rejected
       cleanly in SendCodecDecOpen 0x1015dc before Codec::DecOpen, freeing DMM -> "Unable to display.")
       AND clears main_path = "" (via stack buffer, 0 ADRP -> ChangeContents ExecOpen fails cleanly)
       instead of feeding 5760x3840 into stock 4K Imola2 (which silently freezes with no error!).
  3. Universal AAC Proxy Acceptance @ 0x115988 (cave_execopen_aac):
       Accepts ALL AAC (mp4a, w2 == 1) proxies (24kHz/48kHz, 1/2/4ch, any track count) by branching
       to 0x1159c0, while executing displaced cmp w0, #1 + b 0x11598c for 100% stock LPCM validation
       (restoring 0x115998 & 0x11599c to stock!).
  4. Hardened MP4 Probe & Path Buffer:
       264-byte proxy path buffer (full Sony 0x105 Cinema Clip Naming support), single-seek streaming
       moov scan with 36-byte carry overlap handling partial reads & chunk boundaries cleanly.
  5. Conditional PROF Width Clamp (0x221e1c, 0x222258, 0x22229c via leaf tail-jump b) + AAC Mute (0x224a14).

Strict verification performed on every build:
  - 0 B .data / .bss (SHF_WRITE sections size == 0)
  - 0 ADRP and 0 ADR instructions across the ENTIRE linked cave binary
  - RX cave strictly within 0x2e4ac0..0x2e4fff, all stock bytes == 0x00
  - Every hook & guard stock bytes verified against unpacked libmpr.so
  - Capstone disassembly of EVERY hook and EVERY ASM trampoline
  - Compiled L19/L20 .so <= 65520 B, mirrored to helper_c2 & kit-v1/helper_c2
  - Full inline cross-step collision, guard-clash, and .rela.dyn overlap audit across 4K/5.7K/6.9K profiles!
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib, os, re, shutil, struct, subprocess, sys
from pathlib import Path
import capstone

STAGE_DIR = _paths.work_dir("build_play57proxy_v2")
MOD_ROOT  = _paths.MOD_ROOT
PY        = _paths.PY
LIBMPR    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
AVCAM     = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
# STRICT ISOLATION: HELPER & KIT_H are READ-ONLY ONLY! ALL outputs are written strictly inside STAGE_DIR!
HELPER    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_H     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"

mpr = LIBMPR.read_bytes()
av  = AVCAM.read_bytes()
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def enc_b(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))

def enc_bl(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x94000000 | (diff & 0x03ffffff))

def fmt16(b: bytes) -> str:
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)

def parse_syms(elf_bytes: bytes):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
    syms = {}
    sizes = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        if struct.unpack_from("<I", elf_bytes, sh + 4)[0] == 2:
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
            str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", elf_bytes, off)
                end = elf_bytes.index(b"\x00", str_off + st_name)
                nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
                if nm and not nm.startswith("$"):
                    syms[nm] = st_val
                    sizes[nm] = st_size
    return syms, sizes

def verify_zero_rw_sections(elf_bytes: bytes):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", elf_bytes, sh)
        end = elf_bytes.index(b"\x00", shstr_off + nm_off)
        nm = elf_bytes[shstr_off + nm_off : end].decode("ascii", "ignore")
        if (sh_flags & 1) and sh_sz > 0:  # SHF_WRITE
            raise AssertionError(f"Writable section {nm} has size {sh_sz} > 0!")
        if nm.startswith(".rodata") and sh_sz > 0:
            raise AssertionError(f"Unexpected .rodata section {nm} has size {sh_sz} > 0!")

def verify_zero_adrp_adr(code_bytes: bytes, base_va: int):
    LSE_PREFIXES = (
        "cas", "casp", "swp",
        "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
        "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    )
    bad = []
    lse_bad = []
    count = 0
    for ins in md64.disasm(code_bytes, base_va):
        count += 1
        mn = ins.mnemonic.lower()
        if mn in ("adrp", "adr"):
            bad.append(f"0x{ins.address:06x}: {ins.mnemonic} {ins.op_str}")
        if any(mn.startswith(p) for p in LSE_PREFIXES):
            lse_bad.append(f"0x{ins.address:06x}: {ins.mnemonic} {ins.op_str}")
    assert count * 4 == len(code_bytes), f"Undecoded bytes in cave: decoded {count*4} vs {len(code_bytes)}"
    assert not bad, f"FORBIDDEN ADRP/ADR found in cave: {bad}"
    assert not lse_bad, f"FORBIDDEN ARMv8.1 LSE found in cave: {lse_bad}"
    print(f"  Verified 0 ADRP / 0 ADR / 0 LSE across all {count} AArch64 instructions ({len(code_bytes)} B)!")

def get_rela_dyn_slots(elf_bytes: bytes):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    slots = []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, _, _, _, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", elf_bytes, sh)
        end = elf_bytes.index(b"\x00", shstr_off + nm_off)
        nm = elf_bytes[shstr_off + nm_off : end].decode("ascii", "ignore")
        if nm == ".rela.dyn":
            for o in range(sh_off, sh_off + sh_sz, 24):
                r_off = struct.unpack_from("<Q", elf_bytes, o)[0]
                slots.append((r_off, r_off + 8))
    return slots

def parse_mp_lm_sites(header_path: Path):
    txt = header_path.read_text(encoding="utf8")
    m = re.search(r"static const struct mp_site mp_lm\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    if not m:
        return []
    out = []
    for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", m.group(1)):
        off = int(row.group(1), 0)
        ln  = int(row.group(2), 0)
        knd = int(row.group(3), 0)
        out.append((off, ln, knd))
    return out

def audit_collisions_and_rela(v2_header: Path):
    print("\n================ Cross-Step Collision, Guard-Clash & .rela.dyn Audit ================")
    v2_sites = parse_mp_lm_sites(v2_header)
    rela_slots = get_rela_dyn_slots(mpr)
    for off, ln, knd in v2_sites:
        for rlo, rhi in rela_slots:
            if not (off + ln <= rlo or off >= rhi):
                raise AssertionError(f".rela.dyn overlap: site 0x{off:x}+{ln} (kind={knd}) vs rela 0x{rlo:x}..0x{rhi:x}")
    print(f"  Verified 0 .rela.dyn overlaps across all {len(v2_sites)} mp_lm sites!")

    # Profiles combining play57proxy_c2_v2 with active libmpr.so steps across 4K, 5.7K, 6.9K (both v1 & Dual-Res v2)
    peer_candidates = [
        "expected_mp_og_multi_file_c2_v1.h",
        "expected_mp_og_multi_file_pal_c2_v1.h",
        "expected_mp_ogfile2560_safe_c2_v1.h",
        "expected_mp_ogfile2560_safe_c2_v2.h",
        "expected_mp_ogfile2560_safe_pal_c2_v2.h",
        "expected_mp_play2560_c2_v1.h",
        "expected_mp_play2560_c2_v2.h",
        "expected_mp_ogfile57_proxy_c2_v5.h",
        "expected_mp_ogfile69_proxy_c2_v5.h",
        "expected_mp_nrt_xml_32_4k_c2_v1.h",
        "expected_mp_nrt_xml_32_57k_c2_v1.h",
        "expected_mp_scope120p_file_c2_v1.h",
    ]
    v2_writes = [(o, o + l) for o, l, k in v2_sites if k == 1]
    v2_guards = [(o, o + l) for o, l, k in v2_sites if k == 0]
    checked = 0
    for nm in peer_candidates:
        hp = HELPER / nm
        if not hp.exists():
            continue
        checked += 1
        psites = parse_mp_lm_sites(hp)
        pwrites = [(o, o + l) for o, l, k in psites if k == 1]
        pguards = [(o, o + l) for o, l, k in psites if k == 0]
        for a0, a1 in v2_writes:
            for b0, b1 in pwrites:
                if not (a1 <= b0 or a0 >= b1):
                    raise AssertionError(f"WRITE-WRITE COLLISION with {nm}: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}..0x{b1:x}")
            for b0, b1 in pguards:
                if not (a1 <= b0 or a0 >= b1):
                    raise AssertionError(f"WRITE-GUARD CLASH with {nm}: v2 write 0x{a0:x}..0x{a1:x} vs peer guard 0x{b0:x}..0x{b1:x}")
        for a0, a1 in v2_guards:
            for b0, b1 in pwrites:
                if not (a1 <= b0 or a0 >= b1):
                    raise AssertionError(f"GUARD-WRITE CLASH with {nm}: v2 guard 0x{a0:x}..0x{a1:x} vs peer write 0x{b0:x}..0x{b1:x}")
        print(f"  OK vs {nm:42s} (writes={len(pwrites):2d}, guards={len(pguards):2d}): 0 write-write, 0 guard clashes")
    print(f"  ALL {checked} peer libmpr.so modules passed with ZERO collisions and ZERO guard clashes!")

cc_cave = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Oz", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-fno-jump-tables", "-fno-vectorize", "-fno-slp-vectorize", "-fno-unroll-loops",
    "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
]
cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]

def compile_mp_so(design: str):
    shas = {}
    hdr_p = STAGE_DIR / f"expected_mp_{design}.h"
    cave1_bin = (STAGE_DIR / "play57proxy_v2.bin").read_bytes()
    cave2_bin = (STAGE_DIR / "play57proxy_v2_reopen.bin").read_bytes()
    for lv in (19, 20):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", "-I" + str(STAGE_DIR), "-I" + str(_paths.SRC_DIR), "-I" + str(_paths.WORK_ROOT), "-I" + str(HELPER),
                     f'-DMP_H="{hdr_p.as_posix()}"',
                     "-DAVCAM_PHYS=0x401000000UL", str(HELPER / "readcheck.c"), "-o", str(out_so)], cwd=STAGE_DIR)
        data = out_so.read_bytes()
        assert len(data) <= 65520, f"{out_so.name} too large: {len(data)}"
        assert b"libJit.so\x00" in data, f"Missing DT_SONAME in {out_so.name}"
        for _o in range(0, len(cave1_bin), 16):
            assert cave1_bin[_o:_o+16] in data, f"HEADER SHADOWING: {out_so.name} missing Cave 1 chunk @ +0x{_o:x}!"
        for _o in range(0, len(cave2_bin), 16):
            assert cave2_bin[_o:_o+16] in data, f"HEADER SHADOWING: {out_so.name} missing Cave 2 chunk @ +0x{_o:x}!"
        sha = hashlib.sha256(data).hexdigest()
        print(f"STAGED {out_so.name}: {len(data)} bytes (<= 65520, DT_SONAME=libJit.so), SHA256={sha}")
        shas[lv] = sha
    return shas

def simulate_aarch64_cave(code: bytes, base_va: int, syms: dict, code2: bytes = b"", base_va2: int = 0, syms2: dict = None):
    """Direct AArch64 machine-code emulator for BOTH linked caves (Cave 1 @ 0x2e4ac0 & Cave 2 @ 0x09be00).
    Executes EVERY instruction of cave_chk_w3, cave_w_*, cave_prof_*, cave_hook_*, mpr_publish_pb_aspect,
    og_proxy_redirect, mp4_probe_video, AND all Wave 14 cross-codec reopen & No-Proxy recovery hooks!"""
    print("\n  --- AArch64 Machine-Code Simulation of Linked Cave Binaries (Cave 1 + Cave 2) ---")
    MEM_SZ = 0x20000
    MEM_BASE = 0x10000000
    syms2 = syms2 or {}

    class Emu:
        def __init__(self, vfs: dict, max_chunk: int = 0):
            self.mem = bytearray(MEM_SZ)
            self.x = [0] * 32  # x[31] = sp
            self.nzcv = [0, 0, 0, 0]  # N, Z, C, V
            self.vfs = vfs
            self.max_chunk = max_chunk
            self.handles = {}
            self.next_fh = 1
            self.opens = 0
            self.closes = 0
            self.str_alloc = MEM_BASE + 0x4000
            self.bridge_va = 0x459f10
            self.bridge_magic = 0x5042415350454354
            self.bridge_fn = 0x77770000
            self.pb_calls = []
            # Wave 14.1 .bss tail state @ 0x459f20 (open_fmt, reopen_flag, reopen_open_pending) & sb_changeContents @ 0x391e60
            self.rw_state = [0, 0, 0]
            self.sb_chg = 0
            self.mp_state = 0
            self.ext_log = []
            self.dec_open_ret = 0

        def rd(self, addr, sz):
            if addr == self.bridge_va and sz == 8:
                return self.bridge_magic
            if addr == self.bridge_va + 8 and sz == 8:
                return self.bridge_fn
            if addr == 0x459f20 and sz == 4:
                return self.rw_state[0]
            if addr == 0x459f24 and sz == 4:
                return self.rw_state[1]
            if addr == 0x459f28 and sz == 4:
                return self.rw_state[2]
            if addr == 0x391e60 and sz == 1:
                return self.sb_chg
            o = addr - MEM_BASE
            assert 0 <= o and o + sz <= MEM_SZ, f"OOB read 0x{addr:x}+{sz}"
            return int.from_bytes(self.mem[o:o+sz], "little")

        def wr(self, addr, sz, val):
            if addr == 0x459f20 and sz == 4:
                self.rw_state[0] = val & 0xffffffff; return
            if addr == 0x459f24 and sz == 4:
                self.rw_state[1] = val & 0xffffffff; return
            if addr == 0x459f28 and sz == 4:
                self.rw_state[2] = val & 0xffffffff; return
            if addr == 0x391e60 and sz == 1:
                self.sb_chg = val & 0xff; return
            o = addr - MEM_BASE
            assert 0 <= o and o + sz <= MEM_SZ, f"OOB write 0x{addr:x}+{sz}"
            self.mem[o:o+sz] = (val & ((1 << (sz * 8)) - 1)).to_bytes(sz, "little")

        def rd_cstr(self, addr):
            o = addr - MEM_BASE
            end = self.mem.index(0, o)
            return self.mem[o:end].decode("ascii")

        def alloc_cstr(self, s: str):
            b = s.encode("ascii") + b"\x00"
            a = self.str_alloc
            self.mem[a - MEM_BASE : a - MEM_BASE + len(b)] = b
            self.str_alloc = (a + len(b) + 15) & ~15
            return a, len(s)

        def cond_ok(self, cond):
            N, Z, C, V = self.nzcv
            m = {
                0: Z == 1, 1: Z == 0, 2: C == 1, 3: C == 0,
                4: N == 1, 5: N == 0, 6: V == 1, 7: V == 0,
                8: C == 1 and Z == 0, 9: not (C == 1 and Z == 0),
                10: N == V, 11: N != V,
                12: Z == 0 and N == V, 13: not (Z == 0 and N == V),
                14: True, 15: True,
            }
            return m[cond]

        def set_sub_flags(self, a, b, bits):
            mask = (1 << bits) - 1
            a &= mask; b &= mask
            res = (a - b) & mask
            N = (res >> (bits - 1)) & 1
            Z = 1 if res == 0 else 0
            C = 1 if a >= b else 0
            sa, sb, sr = (a >> (bits - 1)) & 1, (b >> (bits - 1)) & 1, N
            V = 1 if (sa != sb and sa != sr) else 0
            self.nzcv = [N, Z, C, V]
            return res

        def set_add_flags(self, a, b, bits):
            mask = (1 << bits) - 1
            a &= mask; b &= mask
            s = a + b
            res = s & mask
            N = (res >> (bits - 1)) & 1
            Z = 1 if res == 0 else 0
            C = 1 if s > mask else 0
            sa, sb, sr = (a >> (bits - 1)) & 1, (b >> (bits - 1)) & 1, N
            V = 1 if (sa == sb and sa != sr) else 0
            self.nzcv = [N, Z, C, V]
            return res

        def handle_ext(self, target):
            if target == 0x07cdc0:  # mpr_fsys_open(path, &fh, mode)
                p = self.rd_cstr(self.x[0])
                if self.x[2] == 1 and p in self.vfs:
                    fh = self.next_fh; self.next_fh += 1
                    self.handles[fh] = [self.vfs[p], 0]
                    self.wr(self.x[1], 8, fh)
                    self.opens += 1
                    self.x[0] = 0
                else:
                    self.x[0] = 0xffffffff
                return True
            if target == 0x07f550:  # mpr_fsys_seek(fh, off, whence, &cur)
                fh = self.x[0]; off = self.x[1]; wh = self.x[2]
                if wh == 0 and fh in self.handles and 0 <= off <= len(self.handles[fh][0]):
                    self.handles[fh][1] = off
                    if self.x[3]: self.wr(self.x[3], 8, off)
                    self.x[0] = 0
                else:
                    self.x[0] = 0xffffffff
                return True
            if target == 0x07eb30:  # mpr_fsys_read(fh, buf, cnt)
                fh = self.x[0]; dst = self.x[1]; cnt = self.x[2] & 0xffffffff
                if fh not in self.handles:
                    self.x[0] = 0xffffffff
                    return True
                data, pos = self.handles[fh]
                n = min(cnt, max(0, len(data) - pos))
                if self.max_chunk > 0: n = min(n, self.max_chunk)
                o = dst - MEM_BASE
                self.mem[o:o+n] = data[pos:pos+n]
                self.handles[fh][1] = pos + n
                self.x[0] = n
                return True
            if target == 0x07e150:  # mpr_fsys_close(fh)
                fh = self.x[0]
                assert fh in self.handles, f"double/bad close {fh}"
                del self.handles[fh]
                self.closes += 1
                self.x[0] = 0
                return True
            if target == 0x0808c0:  # mpr_str_assign_cstr(dst, cstr)
                s = self.rd_cstr(self.x[1])
                a, ln = self.alloc_cstr(s)
                self.wr(self.x[0], 8, a)
                self.wr(self.x[0] + 8, 8, ln)
                return True
            if target == self.bridge_fn:
                self.pb_calls.append(self.x[0] & 0xffffffff)
                return True
            if target == 0x07ece0:  # SendCodecDecStop
                self.ext_log.append(("SendCodecDecStop",))
                self.x[0] = 0
                return True
            if target == 0x080d60:  # SendCodecDecOpen
                self.ext_log.append(("SendCodecDecOpen",))
                self.x[0] = self.dec_open_ret
                return True
            if target == 0x081480:  # SendMovieReaderStop
                self.ext_log.append(("SendMovieReaderStop",))
                self.x[0] = 0
                return True
            if target == 0x07e080:  # SendMovieReaderStart
                self.ext_log.append(("SendMovieReaderStart", self.x[0] & 0xffffffff))
                self.x[0] = 0
                return True
            if target == 0x080ab0:  # MoviePlayer::Callback
                self.ext_log.append(("Callback", self.x[0] & 0xffffffff, self.x[1] & 0xffffffff, self.x[3] & 0xffffffff))
                return True
            if target == 0x07f4c0:  # ProcInInternalStopStopCmp
                self.ext_log.append(("ProcInInternalStopStopCmp",))
                self.mp_state = 0
                self.x[0] = 0
                return True
            if target == 0x080d30:  # MoviePlayer::UpdateMoviePlayerState
                self.mp_state = self.x[0] & 0xffffffff
                self.ext_log.append(("UpdateMoviePlayerState", self.mp_state))
                return True
            return False

        def fetch(self, pc):
            if base_va <= pc < base_va + len(code):
                return struct.unpack_from("<I", code, pc - base_va)[0]
            if code2 and base_va2 <= pc < base_va2 + len(code2):
                return struct.unpack_from("<I", code2, pc - base_va2)[0]
            return None

        def run(self, entry_pc, init_regs=None, max_steps=50000):
            SENTINEL = 0xdead0000
            self.x[31] = MEM_BASE + MEM_SZ - 0x200
            self.x[30] = SENTINEL
            if init_regs:
                for k, v in init_regs.items(): self.x[k] = v
            pc = entry_pc
            for _ in range(max_steps):
                if pc == SENTINEL:
                    return pc
                w = self.fetch(pc)
                if w is None:
                    return pc
                nxt = pc + 4
                # Decode AArch64 instructions used in play57proxy_v2_tramp.S
                if (w & 0xfc000000) in (0x14000000, 0x94000000):  # B / BL
                    imm26 = w & 0x03ffffff
                    if imm26 & 0x02000000: imm26 -= 0x04000000
                    tgt = pc + (imm26 << 2)
                    if w & 0x80000000:  # BL
                        self.x[30] = pc + 4
                        if self.handle_ext(tgt):
                            pc = pc + 4; continue
                    else:
                        if self.handle_ext(tgt):
                            pc = self.x[30]; continue
                    pc = tgt; continue
                elif w == 0xd65f03c0:  # RET
                    pc = self.x[30]; continue
                elif (w & 0xfffffc1f) == 0xd63f0000:  # BLR Xn
                    rn = (w >> 5) & 31
                    tgt = self.x[rn]
                    self.x[30] = pc + 4
                    if self.handle_ext(tgt):
                        pc = pc + 4; continue
                    pc = tgt; continue
                elif (w & 0xff000010) == 0x54000000:  # B.cond
                    imm19 = (w >> 5) & 0x7ffff
                    if imm19 & 0x40000: imm19 -= 0x80000
                    if self.cond_ok(w & 0xf): nxt = pc + (imm19 << 2)
                elif (w & 0x7e000000) == 0x34000000:  # CBZ / CBNZ
                    sf = (w >> 31) & 1; op = (w >> 24) & 1
                    imm19 = (w >> 5) & 0x7ffff
                    if imm19 & 0x40000: imm19 -= 0x80000
                    rt = w & 31
                    val = self.x[rt] if sf else (self.x[rt] & 0xffffffff)
                    if (val == 0) == (op == 0): nxt = pc + (imm19 << 2)
                elif (w & 0x7e000000) == 0x36000000:  # TBZ / TBNZ
                    b5 = (w >> 31) & 1; op = (w >> 24) & 1
                    b40 = (w >> 19) & 0x1f; bit = (b5 << 5) | b40
                    imm14 = (w >> 5) & 0x3fff
                    if imm14 & 0x2000: imm14 -= 0x4000
                    rt = w & 31
                    val = (self.x[rt] >> bit) & 1
                    if val == op: nxt = pc + (imm14 << 2)
                elif (w & 0x1f000000) == 0x11000000:  # ADD/ADDS/SUB/SUBS imm
                    sf = (w >> 31) & 1; op = (w >> 30) & 1; S = (w >> 29) & 1
                    sh = (w >> 22) & 3; imm = ((w >> 10) & 0xfff) << (12 if sh == 1 else 0)
                    rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    a = self.x[rn] & mask
                    if S:
                        res = self.set_sub_flags(a, imm, bits) if op else self.set_add_flags(a, imm, bits)
                        if rd != 31: self.x[rd] = res
                    else:
                        res = ((a - imm) if op else (a + imm)) & mask
                        self.x[rd] = res
                elif (w & 0x1f000000) == 0x0b000000:  # ADD/ADDS/SUB/SUBS shifted or extended reg
                    sf = (w >> 31) & 1; op = (w >> 30) & 1; S = (w >> 29) & 1
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    rm = (w >> 16) & 31; rn = (w >> 5) & 31; rd = w & 31
                    a = self.x[rn] & mask
                    b_raw = 0 if rm == 31 else (self.x[rm] & mask)
                    if (w >> 21) & 1:  # extended reg (e.g., uxtw)
                        opt = (w >> 13) & 7; imm3 = (w >> 10) & 7
                        if opt == 2: b = (b_raw & 0xffffffff) << imm3
                        elif opt == 3: b = b_raw << imm3
                        else: raise NotImplementedError(f"ext opt={opt} @ 0x{pc:x}")
                    else:
                        st = (w >> 22) & 3; amt = (w >> 10) & 0x3f
                        if st == 0: b = (b_raw << amt) & mask
                        elif st == 1: b = (b_raw >> amt) & mask
                        else: raise NotImplementedError(f"shift st={st} @ 0x{pc:x}")
                    if S:
                        res = self.set_sub_flags(a, b, bits) if op else self.set_add_flags(a, b, bits)
                        if rd != 31: self.x[rd] = res
                    else:
                        res = ((a - b) if op else (a + b)) & mask
                        self.x[rd] = res
                elif (w & 0x1f800000) == 0x12800000:  # MOVZ / MOVN / MOVK
                    sf = (w >> 31) & 1; opc = (w >> 29) & 3; hw = (w >> 21) & 3
                    imm16 = (w >> 5) & 0xffff; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    if opc == 2: self.x[rd] = (imm16 << (hw * 16)) & mask
                    elif opc == 0: self.x[rd] = (~(imm16 << (hw * 16))) & mask
                    elif opc == 3:
                        cur = self.x[rd] & mask
                        cur &= ~(0xffff << (hw * 16))
                        self.x[rd] = (cur | (imm16 << (hw * 16))) & mask
                    else: raise NotImplementedError(f"mov opc={opc} @ 0x{pc:x}")
                elif (w & 0x1f000000) == 0x0a000000:  # Logical shifted reg (ORR/MOV/AND)
                    sf = (w >> 31) & 1; opc = (w >> 29) & 3; st = (w >> 22) & 3
                    rm = (w >> 16) & 31; amt = (w >> 10) & 0x3f; rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    a = 0 if rn == 31 else (self.x[rn] & mask)
                    b = 0 if rm == 31 else (self.x[rm] & mask)
                    if st == 0: b = (b << amt) & mask
                    elif st == 1: b = (b >> amt) & mask
                    else: raise NotImplementedError(f"log st={st} @ 0x{pc:x}")
                    if opc == 1: res = (a | b) & mask
                    elif opc == 0: res = (a & b) & mask
                    elif opc == 3:  # ANDS / TST
                        res = (a & b) & mask
                        self.nzcv = [(res >> (bits - 1)) & 1, 1 if res == 0 else 0, 0, 0]
                    else: raise NotImplementedError(f"log opc={opc} @ 0x{pc:x}")
                    if rd != 31: self.x[rd] = res
                elif (w & 0x7fe0fc00) == 0x1ac02000:  # LSLV / LSRV
                    sf = (w >> 31) & 1; rm = (w >> 16) & 31; op2 = (w >> 10) & 3
                    rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    a = self.x[rn] & mask; sh = self.x[rm] & (bits - 1)
                    if op2 == 0: self.x[rd] = (a << sh) & mask
                    elif op2 == 1: self.x[rd] = (a >> sh) & mask
                    else: raise NotImplementedError(f"shiftv op2={op2} @ 0x{pc:x}")
                elif (w & 0x1f800000) == 0x13000000:  # UBFM (ubfx / lsr / uxth)
                    sf = (w >> 31) & 1; opc = (w >> 29) & 3; immr = (w >> 16) & 0x3f
                    imms = (w >> 10) & 0x3f; rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    assert opc == 2, f"non-UBFM @ 0x{pc:x}"
                    src = self.x[rn] & mask
                    if imms >= immr:
                        width = imms - immr + 1
                        res = (src >> immr) & ((1 << width) - 1)
                    else:
                        res = ((src & ((1 << (imms + 1)) - 1)) << (bits - immr)) & mask
                    self.x[rd] = res
                elif (w & 0x1fe00000) == 0x13800000:  # EXTR (ROR)
                    sf = (w >> 31) & 1; rm = (w >> 16) & 31; imms = (w >> 10) & 0x3f
                    rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    a = self.x[rn] & mask; b = self.x[rm] & mask
                    comb = (a << bits) | b
                    self.x[rd] = (comb >> imms) & mask
                elif (w & 0x1fe00c00) == 0x1a800000:  # CSEL
                    sf = (w >> 31) & 1; rm = (w >> 16) & 31; cond = (w >> 12) & 0xf
                    rn = (w >> 5) & 31; rd = w & 31
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    a = 0 if rn == 31 else (self.x[rn] & mask)
                    b = 0 if rm == 31 else (self.x[rm] & mask)
                    self.x[rd] = a if self.cond_ok(cond) else b
                elif (w & 0x3fe00c10) == 0x3a400000:  # CCMP reg
                    sf = (w >> 31) & 1; op = (w >> 30) & 1; rm = (w >> 16) & 31
                    cond = (w >> 12) & 0xf; rn = (w >> 5) & 31; nzcv = w & 0xf
                    bits = 64 if sf else 32; mask = (1 << bits) - 1
                    if self.cond_ok(cond):
                        self.set_sub_flags(self.x[rn] & mask, self.x[rm] & mask, bits)
                    else:
                        self.nzcv = [(nzcv >> 3) & 1, (nzcv >> 2) & 1, (nzcv >> 1) & 1, nzcv & 1]
                elif (w & 0x7ffffc00) == 0x5ac00800 or (w & 0x7ffffc00) == 0x5ac00c00:  # REV32/REV64
                    sf = (w >> 31) & 1; rn = (w >> 5) & 31; rd = w & 31
                    nb = 8 if sf else 4
                    self.x[rd] = int.from_bytes((self.x[rn] & ((1 << (nb*8)) - 1)).to_bytes(nb, "little"), "big")
                elif (w & 0x3a000000) == 0x28000000:  # LDP / STP
                    opc = (w >> 30) & 3; V = (w >> 26) & 1; idx = (w >> 23) & 3; L = (w >> 22) & 1
                    imm7 = (w >> 15) & 0x7f
                    if imm7 & 0x40: imm7 -= 0x80
                    rt2 = (w >> 10) & 31; rn = (w >> 5) & 31; rt = w & 31
                    sz = 8 if opc == 2 else 4
                    off = imm7 * sz
                    base = self.x[rn]
                    addr = base + off if idx in (2, 3) else base
                    if L:
                        self.x[rt] = self.rd(addr, sz)
                        self.x[rt2] = self.rd(addr + sz, sz)
                    else:
                        self.wr(addr, sz, 0 if rt == 31 else self.x[rt])
                        self.wr(addr + sz, sz, 0 if rt2 == 31 else self.x[rt2])
                    if idx == 1: self.x[rn] = base + off
                    elif idx == 3: self.x[rn] = addr
                elif (w & 0x3b000000) == 0x39000000:  # LDR/STR unsigned imm (B/H/W/X)
                    sz = 1 << ((w >> 30) & 3); opc = (w >> 22) & 3
                    imm12 = ((w >> 10) & 0xfff) * sz; rn = (w >> 5) & 31; rt = w & 31
                    addr = self.x[rn] + imm12
                    if opc == 1: self.x[rt] = self.rd(addr, sz)
                    elif opc == 0: self.wr(addr, sz, 0 if rt == 31 else self.x[rt])
                    else: raise NotImplementedError(f"ldr/str opc={opc} @ 0x{pc:x}")
                elif (w & 0x3b200000) == 0x38000000:  # LDUR/STUR / post-index / pre-index
                    sz = 1 << ((w >> 30) & 3); opc = (w >> 22) & 3; mode = (w >> 10) & 3
                    imm9 = (w >> 12) & 0x1ff
                    if imm9 & 0x100: imm9 -= 0x200
                    rn = (w >> 5) & 31; rt = w & 31
                    base = self.x[rn]
                    addr = base if mode == 1 else (base + imm9)
                    if opc == 1: self.x[rt] = self.rd(addr, sz)
                    elif opc == 0: self.wr(addr, sz, 0 if rt == 31 else self.x[rt])
                    else: raise NotImplementedError(f"ldur/stur opc={opc} @ 0x{pc:x}")
                    if mode in (1, 3): self.x[rn] = base + imm9
                elif (w & 0x3ffffc00) == 0x08dffc00:  # LDAR
                    sz = 1 << ((w >> 30) & 3); rn = (w >> 5) & 31; rt = w & 31
                    self.x[rt] = self.rd(self.x[rn], sz)
                else:
                    ins = list(md64.disasm(struct.pack("<I", w), pc))[0]
                    raise NotImplementedError(f"Unhandled AArch64 insn 0x{pc:x}: {ins.mnemonic} {ins.op_str} (0x{w:08x})")
                pc = nxt
            raise AssertionError("Emu max_steps exceeded!")

    # 1. Test cave_chk_w3 & all 6 cave_w_* hooks across all widths + odd traps
    for w in (1280, 1920, 3840, 3841, 4096, 5760, 5761, 6912, 6913, 7680):
        want_eq = w in (3840, 5760, 6912)
        e = Emu({})
        e.run(syms["cave_chk_w3"], {16: w})
        assert (e.nzcv[1] == 1) == want_eq, f"cave_chk_w3({w}) Z={e.nzcv[1]}"
        # ConvLibSize: exact NZCV for b.eq #0x10cac8 and b.hi #0x10ca04!
        e = Emu({})
        end_pc = e.run(syms["cave_w_convlib"], {1: w})
        assert end_pc == 0x10c9c0
        if want_eq:
            assert e.nzcv[1] == 1, f"ConvLib({w}) expected Z=1"
        else:
            assert e.nzcv[1] == 0 and (e.nzcv[2] == 1) == (w > 3840), f"ConvLib({w}) NZCV={e.nzcv}"
        # CompareRes(w3), SizeToEnum(w2), XavcKey1(w0), XavcKey2(w0), XavcKey3(w1)
        for snm, reg, ret_va in (
            ("cave_w_cmpres", 3, 0x1811b0), ("cave_w_szenum", 2, 0x21ead8),
            ("cave_w_xavckey1", 0, 0x241ec8), ("cave_w_xavckey2", 0, 0x241fa8), ("cave_w_xavckey3", 1, 0x2421a4),
        ):
            e = Emu({})
            end_pc = e.run(syms[snm], {reg: w})
            assert end_pc == ret_va and (e.nzcv[1] == 1) == want_eq and e.x[30] == 0xdead0000

    # 2. Test cave_prof_w3 / cave_prof_w0_422 / cave_prof_w0_420
    for w in (640, 1280, 1920, 3840, 4096, 5760, 6912, 7680):
        want = 3840 if 4097 <= w <= 7679 else w
        for snm, out_r, ret_va in (("cave_prof_w3", 3, 0x221e20), ("cave_prof_w0_422", 0, 0x22225c), ("cave_prof_w0_420", 0, 0x2222a0)):
            e = Emu({})
            e.wr(MEM_BASE + 0x100 + 0x2a, 2, w)
            end_pc = e.run(syms[snm], {1: MEM_BASE + 0x100})
            assert end_pc == ret_va and e.x[out_r] == want, f"{snm}({w}) -> {e.x[out_r]} != {want}"

    # 3. Test cave2_hook_decclose (must preserve live x1, publish 0x50420000 via 0x459f10, return w0=0x420!)
    e = Emu({})
    end_pc = e.run(syms2["cave2_hook_decclose"], {1: 0x123456789abcdef0})
    assert end_pc == 0xdead0000 and e.x[0] == 0x420 and e.x[1] == 0x123456789abcdef0
    assert e.pb_calls == [0x50420000], f"decclose pb_calls={e.pb_calls}"

    # 4. Build synthetic MP4 helper & run end-to-end cave2_hook_getpb / cave2_hook_chg simulation!
    def mk_mp4(fcc, w, h, large_mdat=False, mdat_pad=128, moov_pad=48):
        ftyp = struct.pack(">I", 24) + b"ftypXAVC" + b"\x00" * 12
        if large_mdat:
            mdat = struct.pack(">I4sQ", 1, b"mdat", 16 + mdat_pad) + b"\x00" * mdat_pad
        else:
            mdat = struct.pack(">I4s", 8 + mdat_pad, b"mdat") + b"\x00" * mdat_pad
        decoy = bytearray(0x41 + (i % 13) for i in range(moov_pad))
        if moov_pad >= 32: decoy[8:12] = b"avc1"
        vse = bytearray(100)
        struct.pack_into(">I4s", vse, 0, 100, fcc)
        struct.pack_into(">H", vse, 14, 1)
        struct.pack_into(">HH", vse, 0x20, w, h)
        body = bytes(decoy) + bytes(vse) + b"\x00" * 32
        moov = struct.pack(">I4s", 8 + len(body), b"moov") + body
        return ftyp + mdat + moov

    cases = [
        # (name, main_w, main_h, main_fcc, proxy_mode, proxy_w, proxy_h, proxy_fcc, max_chunk, want_path, want_codec, want_pb, want_nrt_cleared)
        ("4K_24_1",      3840, 1600, b"hvc1", None,    0,    0, b"",    0, "a:/M4ROOT/CLIP/C0001.MP4",     1, 0x5042050c, False),
        ("4K_3_2",       3840, 2560, b"hvc1", "prop",  1280, 720, b"avc1", 0, "a:/M4ROOT/CLIP/C0001.MP4",   1, 0x50420203, False),
        ("4K_16_9",      3840, 2160, b"hvc1", None,    0,    0, b"",    0, "a:/M4ROOT/CLIP/C0001.MP4",     1, 0x50420000, False),
        ("4K_2_1_hev1",  3840, 1920, b"hev1", None,    0,    0, b"",    0, "a:/M4ROOT/CLIP/C0001.MP4",     1, 0x50420102, False),
        ("1080p_3_2",    1920, 1280, b"avc1", None,    0,    0, b"",    0, "a:/M4ROOT/CLIP/C0001.MP4",     0, 0x50420203, False),
        ("5.7K_4_3_hev1",5760, 4320, b"hev1", "S03",   1920, 1080, b"hev1", 0, "a:/M4ROOT/SUB/C0001S03.MP4", 1, 0x50420304, True),
        ("5.7K_3_2_px",  5760, 3840, b"hvc1", "prop",  1280, 720, b"avc1", 0, "a:/M4ROOT/SUB/C0001S03.MP4", 0, 0x50420203, True),
        ("5.7K_24_1_S3", 5760, 2400, b"hvc1", "S03",   1920, 1080, b"hvc1", 64, "a:/M4ROOT/SUB/C0001S03.MP4", 1, 0x5042050c, True),
        ("6.9K_24_1_S1", 6912, 2880, b"hvc1", "S01",   1920, 1080, b"hvc1", 0, "a:/M4ROOT/SUB/C0001S01.MP4", 1, 0x5042050c, True),
        ("5.7K_noproxy", 5760, 3840, b"hvc1", None,    0,    0, b"",    0, "",                              2, 0x50420000, True),
    ]
    for nm, mw, mh, mfcc, pmode, pw, ph, pfcc, mchk, wpath, wcod, wpb, wnrt in cases:
        vfs = {"a:/M4ROOT/CLIP/C0001.MP4": mk_mp4(mfcc, mw, mh, large_mdat=True, moov_pad=2036)}
        if pmode in ("prop", "S03"):
            vfs["a:/M4ROOT/SUB/C0001S03.MP4"] = mk_mp4(pfcc, pw, ph, moov_pad=500)
        elif pmode == "S01":
            vfs["a:/M4ROOT/SUB/C0001S01.MP4"] = mk_mp4(pfcc, pw, ph, moov_pad=64)
        e = Emu(vfs, max_chunk=mchk)
        p_va = MEM_BASE + 0x200
        ma, ml = e.alloc_cstr("a:/M4ROOT/CLIP/C0001.MP4")
        e.wr(p_va + 0x00, 8, ma); e.wr(p_va + 0x08, 8, ml)
        if pmode == "prop":
            pa, pl = e.alloc_cstr("a:/M4ROOT/SUB/C0001S03.MP4")
            e.wr(p_va + 0x20, 1, 1); e.wr(p_va + 0x28, 8, pa); e.wr(p_va + 0x30, 8, pl)
        na, nl = e.alloc_cstr("a:/M4ROOT/CLIP/C0001M01.XML")
        e.wr(p_va + 0x48, 8, na); e.wr(p_va + 0x50, 8, nl)
        e.wr(p_va + 0x70, 4, 1 if mfcc in (b"hvc1", b"hev1") else 0)
        e.wr(p_va + 0x74, 4, 1)
        end_pc = e.run(syms2["cave2_hook_getpb"], {19: p_va})
        assert end_pc == 0xdead0000 and e.x[0] == 0x2313 and e.x[19] == p_va
        got_path = e.rd_cstr(e.rd(p_va + 0x00, 8))
        got_nrt  = e.rd_cstr(e.rd(p_va + 0x48, 8))
        got_cod  = e.rd(p_va + 0x70, 4)
        assert got_path == wpath, f"{nm}: path {got_path!r} != {wpath!r}"
        assert got_cod == wcod, f"{nm}: codec {got_cod} != {wcod}"
        assert e.pb_calls == [wpb], f"{nm}: pb 0x{e.pb_calls[0]:x} != 0x{wpb:x}"
        assert (got_nrt == "") == wnrt, f"{nm}: nrt_xml {got_nrt!r} (want_cleared={wnrt})"
        assert e.opens == e.closes and not e.handles, f"{nm}: fd leak opens={e.opens} closes={e.closes}"
    # Also test cave2_hook_chg + long Cinema Clip Naming path (>170 B) + corrupt box + bridge-uninitialized safe no-op!
    long_m = "a:/PRIVATE/M4ROOT/CLIP/A001C0008_261205_R1AB_OPEN_GATE_57K_CINEMA_REEL_NAME_EXCEEDING_160_BYTES_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789.MP4"
    long_s = "a:/PRIVATE/M4ROOT/SUB/A001C0008_261205_R1AB_OPEN_GATE_57K_CINEMA_REEL_NAME_EXCEEDING_160_BYTES_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789S03.MP4"
    e = Emu({long_m: mk_mp4(b"hvc1", 5760, 3840), long_s: mk_mp4(b"avc1", 1280, 720)})
    p_va = MEM_BASE + 0x200
    ma, ml = e.alloc_cstr(long_m)
    e.wr(p_va + 0x00, 8, ma); e.wr(p_va + 0x08, 8, ml)
    e.wr(MEM_BASE + 0x180, 4, 2)
    end_pc = e.run(syms2["cave2_hook_chg"], {19: p_va, 22: MEM_BASE + 0x180})
    assert end_pc == 0xdead0000 and e.x[0] == 2 and e.rd_cstr(e.rd(p_va, 8)) == long_s
    assert e.pb_calls == [0x50420203] and e.opens == e.closes == 2
    # Corrupt box + uninitialized bridge (magic == 0 -> safe no-op, no crash!)
    e = Emu({"a:/M4ROOT/CLIP/BAD.MP4": struct.pack(">I4s", 4, b"moov") + b"\x00" * 56})
    e.bridge_magic = 0
    p_va = MEM_BASE + 0x200
    ma, ml = e.alloc_cstr("a:/M4ROOT/CLIP/BAD.MP4")
    e.wr(p_va + 0x00, 8, ma); e.wr(p_va + 0x08, 8, ml)
    end_pc = e.run(syms2["cave2_hook_getpb"], {19: p_va})
    assert end_pc == 0xdead0000 and e.rd_cstr(e.rd(p_va, 8)) == "a:/M4ROOT/CLIP/BAD.MP4"
    assert e.pb_calls == [] and e.opens == e.closes == 1

    # 5. Wave 14 Cave 2 AArch64 machine-code simulation (ALL cross-codec reopen + No-Proxy + PbStop transitions!)
    if syms2:
        vfs_w14 = {
            "a:/M4ROOT/CLIP/C4061.MP4":    mk_mp4(b"hvc1", 3840, 1600),
            "a:/M4ROOT/CLIP/C4062.MP4":    mk_mp4(b"hvc1", 5760, 2400, large_mdat=True),
            "a:/M4ROOT/SUB/C4062S03.MP4":  mk_mp4(b"avc1", 1280,  720),
            "a:/M4ROOT/CLIP/C4063.MP4":    mk_mp4(b"hvc1", 6912, 2880, large_mdat=True),
            "a:/M4ROOT/SUB/C4063S03.MP4":  mk_mp4(b"avc1", 1280,  720),
            "a:/M4ROOT/CLIP/C4060.MP4":    mk_mp4(b"hvc1", 3840, 2560),
            "a:/M4ROOT/CLIP/C4017.MP4":    mk_mp4(b"hvc1", 6912, 2880, large_mdat=True),
        }
        e = Emu(vfs_w14)
        p_va = MEM_BASE + 0x200
        st_va = MEM_BASE + 0x180

        def prep_clip(path, vcod=1, gop=0, has_px=0):
            a, l = e.alloc_cstr(path)
            e.wr(p_va + 0x00, 8, a); e.wr(p_va + 0x08, 8, l)
            e.wr(p_va + 0x20, 1, has_px)
            e.wr(p_va + 0x70, 4, vcod); e.wr(p_va + 0x74, 4, gop)

        # (a) Cold 4K 2.4:1 HEVC (C4061) -> GetPbStartParam + DecOpen(0xf)
        prep_clip("a:/M4ROOT/CLIP/C4061.MP4", 1, 0)
        assert e.run(syms2["cave2_hook_getpb"], {19: p_va}) == 0xdead0000 and e.x[0] == 0x2313
        assert e.rw_state == [0, 0, 0] and e.pb_calls[-1] == 0x5042050c
        assert e.run(syms2["cave2_hook_decopen"], {19: 0xf}) == 0xdead0000 and e.x[0] == 4
        assert e.rw_state == [0xf, 0, 0]

        # (b) ChangeContents (PLAY=2) -> 5.7K 2.4:1 (C4062 -> AVC proxy fmt=5)
        prep_clip("a:/M4ROOT/CLIP/C4062.MP4", 1, 0)
        e.wr(st_va, 4, 2)
        assert e.run(syms2["cave2_hook_chg"], {19: p_va, 22: st_va}) == 0xdead0000 and e.x[0] == 2
        assert e.rd_cstr(e.rd(p_va, 8)) == "a:/M4ROOT/SUB/C4062S03.MP4"
        assert e.rd(p_va + 0x70, 4) == 0 and e.rw_state == [0xf, 2, 0]
        # SendCodecDecStop must override w1=5 -> w1=0xf!
        assert e.run(syms2["cave2_hook_decstop"], {1: 5}) == 0xdead0000 and e.x[1] == 0xf and e.x[3] == 0
        # RecvCallbackDecStopComplete (state=1 PREP -> x0=2, x1=0x36) must route to 0x102e00 (DecClose)!
        assert e.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << 1, 1: 0x36}) == 0x102e00
        # SendCodecDecClose must override w19=5 -> w19=0xf and clear open_fmt=0 (keep reopen_flag=2)!
        assert e.run(syms2["cave2_hook_decclose_fmt"], {19: 5, 21: 0x11223344}) == 0xdead0000
        assert e.x[19] == 0xf and e.x[0] == 0x11223344 and e.rw_state == [0, 2, 0]
        # SetDecCloseParam must skip 16:9 reset during reopen (no aspect flicker!) & preserve x1!
        pb_n = len(e.pb_calls)
        assert e.run(syms2["cave2_hook_decclose"], {1: 0xfeedfacecafebeef}) == 0xdead0000
        assert e.x[0] == 0x420 and e.x[1] == 0xfeedfacecafebeef and len(e.pb_calls) == pb_n
        # ProcInPlayStopCmp sets reopen_flag=0, reopen_open_pending=2, and calls SendCodecDecOpen (0x080d60)!
        e.ext_log.clear(); e.dec_open_ret = 0
        assert e.run(syms2["cave2_hook_playstop_cmp"], {0: 1}) == 0xdead0000 and e.x[0] == 0
        assert e.rw_state == [0, 0, 2] and e.ext_log == [("SendCodecDecOpen",)]
        # SendCodecDecOpen succeeds for AVC Long (5), preserving reopen_open_pending=2!
        assert e.run(syms2["cave2_hook_decopen"], {19: 5}) == 0xdead0000 and e.rw_state == [5, 0, 2]
        # RecvCallbackDecOpenComplete @ 0x103740 with s_state=2 (PLAY!) promotes -> 1 & branches to 0x103748 (Start(0))!
        e.ext_log.clear()
        assert e.run(syms2["cave2_hook_decopen_cmp"], {0: 2}) == 0x103748
        assert e.rw_state == [5, 0, 0] and e.ext_log == [("UpdateMoviePlayerState", 1)]

        # (c) ChangeContents (PAUSE=4) -> 6.9K 2.4:1 (C4063 -> AVC proxy fmt=5, SAME CODEC fast path!)
        prep_clip("a:/M4ROOT/CLIP/C4063.MP4", 1, 0)
        e.wr(st_va, 4, 4)
        assert e.run(syms2["cave2_hook_chg"], {19: p_va, 22: st_va}) == 0xdead0000 and e.rw_state == [5, 0, 0]
        assert e.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << 1, 1: 0x36}) == 0x102df4 and e.nzcv[1] == 0
        e.ext_log.clear()
        assert e.run(syms2["cave2_hook_playstop_cmp"], {0: 0}) == 0xdead0000
        assert e.ext_log == [("SendMovieReaderStart", 0)]

        # (d) ProcInPlayPbStart (open_fmt=5 AVC -> 4K 3:2 C4060 HEVC fmt=0xf)
        prep_clip("a:/M4ROOT/CLIP/C4060.MP4", 1, 0)
        assert e.run(syms2["cave2_hook_getpb"], {19: p_va}) == 0xdead0000 and e.rw_state == [5, 1, 0]
        e.ext_log.clear()
        assert e.run(syms2["cave2_hook_playpb"], {}) == 0x0fffdc and e.x[0] == 1
        assert e.ext_log == [("SendCodecDecStop",)]
        # Same-codec ProcInPlayPbStart fast path (reopen_flag=0 -> SendMovieReaderStop + 0x0fffd8!)
        e.rw_state[1] = 0; e.ext_log.clear()
        assert e.run(syms2["cave2_hook_playpb"], {}) == 0x0fffd8 and e.ext_log == [("SendMovieReaderStop",)]

        # (e) ChangeContents -> No-Proxy 6.9K (C4017): closes old HEVC, DecOpen fails(2), fires Callback(3,2)+IntStop!
        e.rw_state = [0xf, 0, 0]; e.sb_chg = 1
        prep_clip("a:/M4ROOT/CLIP/C4017.MP4", 1, 0)
        e.wr(st_va, 4, 2)
        assert e.run(syms2["cave2_hook_chg"], {19: p_va, 22: st_va}) == 0xdead0000
        assert e.rd(p_va + 0x70, 4) == 2 and e.rw_state == [0xf, 2, 0]
        assert e.run(syms2["cave2_hook_decstop"], {1: 5}) == 0xdead0000 and e.x[1] == 0xf
        assert e.run(syms2["cave2_hook_decclose_fmt"], {19: 5, 21: 0}) == 0xdead0000 and e.x[19] == 0xf and e.rw_state == [0, 2, 0]
        e.ext_log.clear(); e.dec_open_ret = 2
        assert e.run(syms2["cave2_hook_playstop_cmp"], {0: 0}) == 0xdead0000 and e.x[0] == 2
        assert e.rw_state == [0, 0, 0] and e.sb_chg == 0 and e.pb_calls[-1] == 0x50420000
        assert e.ext_log == [("SendCodecDecOpen",), ("Callback", 3, 2, 1), ("ProcInInternalStopStopCmp",)]

        # (f) PbStop mid-reopen (state=6 in DecStopComplete) clears reopen_flag & reopen_open_pending -> DecClose resets 16:9!
        e.rw_state = [0xf, 2, 2]
        assert e.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << 6, 1: 0x36}) == 0x102df4 and e.nzcv[1] == 1
        assert e.rw_state == [0xf, 0, 0]
        pb_n = len(e.pb_calls)
        assert e.run(syms2["cave2_hook_decclose"], {1: 0xabc}) == 0xdead0000
        assert len(e.pb_calls) == pb_n + 1 and e.pb_calls[-1] == 0x50420000

        # (g) Wave 14.1 RecvCallbackDecOpenComplete (0x103740) exhaustive state matrix {0..8} + state=8 DecStopComplete!
        for st in (1, 2, 4, 5, 8):
            e.rw_state = [5, 0, 2]; e.ext_log.clear(); e.mp_state = st
            assert e.run(syms2["cave2_hook_decopen_cmp"], {0: st}) == 0x103748, f"DecOpenCmp reopen st={st}"
            assert e.rw_state == [5, 0, 0]
            if st == 1:
                assert e.ext_log == []
            else:
                assert e.ext_log == [("UpdateMoviePlayerState", 1)] and e.mp_state == 1
        for st in (0, 3, 6, 7):
            e.rw_state = [5, 0, 2]; e.ext_log.clear()
            assert e.run(syms2["cave2_hook_decopen_cmp"], {0: st}) == 0x103744 and e.nzcv[1] == 0, f"DecOpenCmp stop st={st}"
            assert e.rw_state == [5, 0, 0] and e.ext_log == []
        # Cold open (reopen_open_pending == 0): 100% stock cmp w0, #1 -> 0x103744
        for st in range(9):
            e.rw_state = [5, 0, 0]; e.ext_log.clear()
            assert e.run(syms2["cave2_hook_decopen_cmp"], {0: st}) == 0x103744 and (e.nzcv[1] == 1) == (st == 1)
        # State 8 (INTERNAL_PAUSE / StreamEnd) DecStopComplete: reopen_flag=2 MUST survive & promote to state 1!
        e.rw_state = [0xf, 2, 0]; e.ext_log.clear(); e.mp_state = 8
        assert e.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << 8, 1: 0x36}) == 0x102e00
        assert e.rw_state == [0xf, 2, 0] and e.ext_log == [("UpdateMoviePlayerState", 1)] and e.mp_state == 1
        # State 8 with reopen_flag=0 (normal stop from StreamEnd) -> stock 0x102df4 with Z=1 -> 0x102df8 -> DecClose
        e.rw_state = [0xf, 0, 0]; e.ext_log.clear()
        assert e.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << 8, 1: 0x36}) == 0x102df4 and e.nzcv[1] == 1

        # (h) Full Wave 14.1 Silicon Sequence AArch64 E2E State-Machine Simulation:
        #     C4067 (4K 3:2) -> C4068 (4K 2.4:1, reaches EOF state=8) -> C4069 (5.7K 3:2 AVC, races state=2!)
        #     -> C4071 (5.7K 2.4:1 AVC) -> C4073 (6.9K 2.4:1 AVC) -> C4075 (4K 2.4:1 HEVC, races state=5!)
        #     -> C4017 (No-Proxy 6.9K clean reject -> IDLE) -> C4076 (5.7K 3:2 AVC cold IDLE)!
        vfs_seq = {
            "a:/M4ROOT/CLIP/C4067.MP4":   mk_mp4(b"hvc1", 3840, 2560),
            "a:/M4ROOT/CLIP/C4068.MP4":   mk_mp4(b"hvc1", 3840, 1600),
            "a:/M4ROOT/CLIP/C4069.MP4":   mk_mp4(b"hvc1", 5760, 3840, large_mdat=True),
            "a:/M4ROOT/SUB/C4069S03.MP4": mk_mp4(b"avc1", 1280,  720),
            "a:/M4ROOT/CLIP/C4071.MP4":   mk_mp4(b"hvc1", 5760, 2400, large_mdat=True),
            "a:/M4ROOT/SUB/C4071S03.MP4": mk_mp4(b"avc1", 1280,  720),
            "a:/M4ROOT/CLIP/C4073.MP4":   mk_mp4(b"hvc1", 6912, 2880, large_mdat=True),
            "a:/M4ROOT/SUB/C4073S03.MP4": mk_mp4(b"avc1", 1280,  720),
            "a:/M4ROOT/CLIP/C4075.MP4":   mk_mp4(b"hvc1", 3840, 1600),
            "a:/M4ROOT/CLIP/C4017.MP4":   mk_mp4(b"hvc1", 6912, 2880, large_mdat=True),
            "a:/M4ROOT/CLIP/C4076.MP4":   mk_mp4(b"hvc1", 5760, 3840, large_mdat=True),
            "a:/M4ROOT/SUB/C4076S03.MP4": mk_mp4(b"avc1", 1280,  720),
        }
        e2 = Emu(vfs_seq)
        def prep2(path, vcod=1, gop=0):
            a, l = e2.alloc_cstr(path)
            e2.wr(p_va + 0x00, 8, a); e2.wr(p_va + 0x08, 8, l)
            e2.wr(p_va + 0x20, 1, 0); e2.wr(p_va + 0x70, 4, vcod); e2.wr(p_va + 0x74, 4, gop)
        def calc_fmt2():
            vc = e2.rd(p_va + 0x70, 4); gp = e2.rd(p_va + 0x74, 4)
            return (0x14 if gp == 1 else 5) if vc == 0 else (0xf if vc == 1 else 0)
        def sim_step_chg(clip_path, start_state, decopen_race_state, want_fmt, want_path, want_pb, expect_err=False):
            prep2(clip_path)
            e2.wr(st_va, 4, start_state); e2.mp_state = start_state; e2.sb_chg = 1
            assert e2.run(syms2["cave2_hook_chg"], {19: p_va, 22: st_va}) == 0xdead0000
            assert e2.rd_cstr(e2.rd(p_va, 8)) == want_path
            assert e2.pb_calls[-1] == want_pb
            new_fmt = calc_fmt2()
            old_fmt = e2.rw_state[0]
            # SendCodecDecStop uses open_fmt!
            assert e2.run(syms2["cave2_hook_decstop"], {1: new_fmt or 5}) == 0xdead0000 and e2.x[1] == old_fmt
            # RecvCallbackDecStopComplete
            r = e2.run(syms2["cave2_hook_decstop_cmp"], {0: 1 << e2.mp_state, 1: 0x36})
            if old_fmt != new_fmt:
                assert r == 0x102e00, f"{clip_path}: expected DecClose route"
                assert e2.run(syms2["cave2_hook_decclose_fmt"], {19: new_fmt or 5, 21: 0}) == 0xdead0000 and e2.x[19] == old_fmt
                assert e2.run(syms2["cave2_hook_decclose"], {1: 0x77}) == 0xdead0000
                # RecvCallbackDecCloseComplete -> SendMovieReaderStop -> RecvCallbackStopCmp (must NOT be state 8!)
                assert e2.mp_state in (1, 2, 4, 5), f"{clip_path}: StopCmp would drop state {e2.mp_state}!"
                e2.ext_log.clear(); e2.dec_open_ret = 2 if expect_err else 0
                assert e2.run(syms2["cave2_hook_playstop_cmp"], {0: 0 if e2.mp_state == 1 else 1}) == 0xdead0000
                if expect_err:
                    assert e2.x[0] == 2 and e2.rw_state == [0, 0, 0] and e2.mp_state == 0 and e2.sb_chg == 0
                    assert e2.ext_log == [("SendCodecDecOpen",), ("Callback", 3, 2, 1), ("ProcInInternalStopStopCmp",)]
                    return
                assert e2.x[0] == 0 and e2.ext_log == [("SendCodecDecOpen",)]
                assert e2.run(syms2["cave2_hook_decopen"], {19: new_fmt}) == 0xdead0000
                assert e2.rw_state == [new_fmt, 0, 2]
                # RecvCallbackDecOpenComplete @ 0x103740 under decopen_race_state!
                assert e2.run(syms2["cave2_hook_decopen_cmp"], {0: decopen_race_state}) == 0x103748
                assert e2.rw_state == [new_fmt, 0, 0]
            else:
                assert r == 0x102df4 and e2.nzcv[1] == 0
                e2.ext_log.clear()
                assert e2.run(syms2["cave2_hook_playstop_cmp"], {0: 0}) == 0xdead0000
                assert e2.ext_log == [("SendMovieReaderStart", 0)]
            assert e2.rw_state == [want_fmt, 0, 0]

        # 1) Cold C4067 (4K 3:2 HEVC)
        prep2("a:/M4ROOT/CLIP/C4067.MP4")
        assert e2.run(syms2["cave2_hook_getpb"], {19: p_va}) == 0xdead0000
        assert e2.run(syms2["cave2_hook_decopen"], {19: 0xf}) == 0xdead0000
        assert e2.run(syms2["cave2_hook_decopen_cmp"], {0: 1}) == 0x103744 and e2.nzcv[1] == 1
        # 2) C4068 (4K 2.4:1 HEVC, same codec)
        sim_step_chg("a:/M4ROOT/CLIP/C4068.MP4", 2, 1, 0xf, "a:/M4ROOT/CLIP/C4068.MP4", 0x5042050c)
        # 3) C4069 (5.7K 3:2 AVC proxy) from EOF state=8, racing with state=2 at DecOpenComplete!
        sim_step_chg("a:/M4ROOT/CLIP/C4069.MP4", 8, 2, 5, "a:/M4ROOT/SUB/C4069S03.MP4", 0x50420203)
        # 4) C4071 (5.7K 2.4:1 AVC proxy, same codec)
        sim_step_chg("a:/M4ROOT/CLIP/C4071.MP4", 2, 1, 5, "a:/M4ROOT/SUB/C4071S03.MP4", 0x5042050c)
        # 5) C4073 (6.9K 2.4:1 AVC proxy, same codec from PAUSE=4)
        sim_step_chg("a:/M4ROOT/CLIP/C4073.MP4", 4, 1, 5, "a:/M4ROOT/SUB/C4073S03.MP4", 0x5042050c)
        # 6) C4075 (4K 2.4:1 HEVC, AVC->HEVC reopen from FRAME=5, racing with state=5 at DecOpenComplete!)
        sim_step_chg("a:/M4ROOT/CLIP/C4075.MP4", 5, 5, 0xf, "a:/M4ROOT/CLIP/C4075.MP4", 0x5042050c)
        # 7) C4017 (No-Proxy 6.9K, clean reject -> IDLE!)
        sim_step_chg("a:/M4ROOT/CLIP/C4017.MP4", 2, 1, 0, "", 0x50420000, expect_err=True)
        # 8) C4076 (5.7K 3:2 AVC proxy cold IDLE right after No-Proxy!)
        prep2("a:/M4ROOT/CLIP/C4076.MP4")
        assert e2.run(syms2["cave2_hook_getpb"], {19: p_va}) == 0xdead0000
        assert e2.rd_cstr(e2.rd(p_va, 8)) == "a:/M4ROOT/SUB/C4076S03.MP4" and e2.rd(p_va + 0x70, 4) == 0
        assert e2.run(syms2["cave2_hook_decopen"], {19: 5}) == 0xdead0000
        assert e2.run(syms2["cave2_hook_decopen_cmp"], {0: 1}) == 0x103744 and e2.nzcv[1] == 1
        assert e2.opens == e2.closes and not e2.handles
        assert e.opens == e.closes and not e.handles
        print("  ALL Wave 14.1 Cave 2 cross-codec reopen / DecOpenCmp / State-8 / No-Proxy / C4067..C4076 AArch64 simulations PASSED!")

    print(f"  ALL AArch64 machine-code simulations PASSED (10 widths x 7 hooks, 8 PROF x 3, decclose, {len(cases)+2} E2E MP4+PB cases, Wave 14 Cave 2 full matrix, 0 fd leaks)!")

def build_play57proxy_v2():
    print("\n================ Step 0: Host C Unit Tests (test_play57proxy_v2.c) ================")
    host_exe = _paths.host_exe(STAGE_DIR / "_test_play57proxy_v2_tmp.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-DHOST_TEST", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{_paths.SRC_DIR}", f"-I{STAGE_DIR}",
         str(_paths.find_file("play57proxy_v2.c")), str(_paths.find_file("test_play57proxy_v2.c")), "-o", str(host_exe)])
    try:
        print(run([str(host_exe)]).strip())
    finally:
        for suf in ("", ".pdb"):
            p = Path(str(host_exe).replace(".exe", suf) if suf else str(host_exe))
            if p.exists(): p.unlink()

    print("\n================ Building play57proxy_c2_v2 ================")
    obj_s = STAGE_DIR / "play57proxy_v2_tramp.o"
    elf_f = STAGE_DIR / "play57proxy_v2.elf"
    bin_f = STAGE_DIR / "play57proxy_v2.bin"

    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
         "-c", str(_paths.find_file("play57proxy_v2_tramp.S")), "-o", str(obj_s)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{_paths.find_file("play57proxy_v2.ld")}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(obj_s), "-o", str(elf_f)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)])

    elf_bytes = elf_f.read_bytes()
    verify_zero_rw_sections(elf_bytes)

    want_syms = {
        "mpr_publish_pb_aspect",
        "cave_decstart_audio", "cave_execopen_aac", "cave_mute_aac",
        "cave_prof_w3", "cave_prof_w0_422", "cave_prof_w0_420",
        "cave_chk_w3", "cave_w_convlib", "cave_w_cmpres", "cave_w_szenum",
        "cave_w_xavckey1", "cave_w_xavckey2", "cave_w_xavckey3",
        "mp4_probe_video",
    }
    syms, sizes = parse_syms(elf_bytes)
    missing = want_syms - set(syms.keys())
    assert not missing, f"Missing syms: {missing}"

    code = bin_f.read_bytes()
    pad = (-len(code)) & 15
    cave = code + b"\x00" * pad
    CAVE_BASE = 0x2e4ac0
    assert syms["mpr_publish_pb_aspect"] == CAVE_BASE, f"Unexpected entry: {syms['mpr_publish_pb_aspect']:x}"
    assert CAVE_BASE + len(cave) <= 0x2e5000, f"Cave overflow: 0x{CAVE_BASE + len(cave):x} > 0x2e5000"
    assert all(b == 0 for b in mpr[CAVE_BASE : CAVE_BASE + len(cave)]), "libmpr cave 0x2e4ac0.. not zero!"
    print(f"Cave 1 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} ({len(code)} B raw, {len(cave)} B padded, {0x2e5000 - (CAVE_BASE + len(cave))} B free headroom)")
    for k in sorted(want_syms, key=lambda s: syms[s]):
        print(f"  sym {k:22s} = 0x{syms[k]:06x}  (size={sizes.get(k, 0):4d})")

    verify_zero_adrp_adr(code, CAVE_BASE)

    # Verify mpr_publish_pb_aspect PC-relative bl+add+add resolves EXACTLY to libmpr_base + 0x459f10!
    pb_pub_off = syms["mpr_publish_pb_aspect"] - CAVE_BASE
    pb_insns = list(md64.disasm(code[pb_pub_off : pb_pub_off + 24], syms["mpr_publish_pb_aspect"]))
    assert pb_insns[1].mnemonic == "bl" and int(pb_insns[1].op_str.lstrip("#"), 0) == pb_insns[2].address
    assert pb_insns[2].mnemonic == "add" and pb_insns[3].mnemonic == "add"
    w_hi, w_lo = struct.unpack_from("<II", code, pb_pub_off + 8)
    imm_hi = ((w_hi >> 10) & 0xfff) << 12
    imm_lo = (w_lo >> 10) & 0xfff
    resolved_bridge = pb_insns[2].address + imm_hi + imm_lo
    assert resolved_bridge == 0x459f10, f"PB bridge addr mismatch: 0x{resolved_bridge:x} != 0x459f10"
    print(f"  Verified mpr_publish_pb_aspect 0-ADRP/0-ADR bridge address == 0x{resolved_bridge:06x}!")

    # Build Wave 14/23B Cave 2 (play57proxy_v2_reopen + og_proxy_redirect @ 0x09be00..0x09c340 inside dead mpr::dbg benchmark)
    print("\n================ Building play57proxy_c2_v2 Cave 2 (Cross-Codec Reopen + og_proxy_redirect @ 0x09be00) ================")
    obj2_s = STAGE_DIR / "play57proxy_v2_reopen.o"
    elf2_f = STAGE_DIR / "play57proxy_v2_reopen.elf"
    bin2_f = STAGE_DIR / "play57proxy_v2_reopen.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
         "-c", str(_paths.find_file("play57proxy_v2_reopen.S")), "-o", str(obj2_s)])
    assert syms["mpr_publish_pb_aspect"] == 0x2e4ac0 and syms["mp4_probe_video"] == 0x2e4c80, \
        f"Update Cave 1 PROVIDE in play57proxy_v2_reopen.ld: pub=0x{syms['mpr_publish_pb_aspect']:x}, probe=0x{syms['mp4_probe_video']:x}"
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{_paths.find_file("play57proxy_v2_reopen.ld")}",
         "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(obj2_s), "-o", str(elf2_f)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf2_f), str(bin2_f)])

    elf2_bytes = elf2_f.read_bytes()
    verify_zero_rw_sections(elf2_bytes)
    want_syms2 = {
        "reopen_rw_base", "reopen_calc_fmt", "cave2_hook_getpb", "cave2_hook_chg",
        "cave2_hook_decclose", "cave2_hook_decopen", "cave2_hook_decstop",
        "cave2_hook_decclose_fmt", "cave2_hook_playpb", "cave2_hook_decstop_cmp",
        "cave2_hook_decopen_cmp", "cave2_hook_playstop_cmp", "og_proxy_redirect",
    }
    syms2, sizes2 = parse_syms(elf2_bytes)
    assert not (want_syms2 - set(syms2.keys())), f"Missing cave2 syms: {want_syms2 - set(syms2.keys())}"
    code2 = bin2_f.read_bytes()
    pad2 = (-len(code2)) & 15
    CAVE2_BASE = 0x09be00
    assert syms2["reopen_rw_base"] == CAVE2_BASE
    assert CAVE2_BASE + len(code2) + pad2 <= 0x09c340, f"Cave2 overflow: 0x{CAVE2_BASE + len(code2) + pad2:x}"
    # Preserve exact tail stock bytes for any alignment padding (<16 B)
    cave2 = code2 + mpr[CAVE2_BASE + len(code2) : CAVE2_BASE + len(code2) + pad2]
    print(f"Cave 2 0x{CAVE2_BASE:x}..0x{CAVE2_BASE + len(cave2):x} ({len(code2)} B raw, {len(cave2)} B padded, {0x09c340 - (CAVE2_BASE + len(cave2))} B free headroom)")
    for k in sorted(want_syms2, key=lambda s: syms2[s]):
        print(f"  sym2 {k:24s} = 0x{syms2[k]:06x}")
    verify_zero_adrp_adr(code2, CAVE2_BASE)

    # Verify reopen_rw_base PC-relative bl+add+add resolves EXACTLY to 0x459f20, and sb_changeContents sub+sub == 0x391e60!
    rw2_insns = list(md64.disasm(code2[:24], CAVE2_BASE))
    assert rw2_insns[1].mnemonic == "bl" and int(rw2_insns[1].op_str.lstrip("#"), 0) == rw2_insns[2].address
    w2_hi, w2_lo = struct.unpack_from("<II", code2, 8)
    resolved_rw2 = rw2_insns[2].address + (((w2_hi >> 10) & 0xfff) << 12) + ((w2_lo >> 10) & 0xfff)
    assert resolved_rw2 == 0x459f20, f"Cave2 RW state addr mismatch: 0x{resolved_rw2:x} != 0x459f20"
    ps_off = syms2["cave2_hook_playstop_cmp"] - CAVE2_BASE
    ps_end = syms2["og_proxy_redirect"] - CAVE2_BASE
    ps_subs = [i for i in md64.disasm(code2[ps_off:ps_end], syms2["cave2_hook_playstop_cmp"]) if i.mnemonic == "sub"]
    assert len(ps_subs) == 2
    sw_hi = struct.unpack_from("<I", code2, ps_subs[0].address - CAVE2_BASE)[0]
    sw_lo = struct.unpack_from("<I", code2, ps_subs[1].address - CAVE2_BASE)[0]
    resolved_sb = resolved_rw2 - ((((sw_hi >> 10) & 0xfff) << 12) + ((sw_lo >> 10) & 0xfff))
    assert resolved_sb == 0x391e60, f"sb_changeContents addr mismatch: 0x{resolved_sb:x} != 0x391e60"
    print(f"  Verified Cave 2 0-ADRP/0-ADR addresses: rw_state == 0x{resolved_rw2:06x}, sb_changeContents == 0x{resolved_sb:06x}!")

    simulate_aarch64_cave(code, CAVE_BASE, syms, code2, CAVE2_BASE, syms2)

    # Verify every single hook site against stock libmpr.so bytes (22 hooks total!)
    hooks = [
        ("GetPbStartParam",   0x0ff364, bytes.fromhex("60628452"), enc_bl(0x0ff364, syms2["cave2_hook_getpb"])),
        ("ChangeContents",    0x100228, bytes.fromhex("c00240b9"), enc_bl(0x100228, syms2["cave2_hook_chg"])),
        ("SetDecClosePB",     0x102b7c, bytes.fromhex("00848052"), enc_bl(0x102b7c, syms2["cave2_hook_decclose"])),
        ("SetDecStartAudio",  0x101be0, bytes.fromhex("620a00f9"), enc_bl(0x101be0, syms["cave_decstart_audio"])),
        ("ExecOpen_AAC",      0x115988, bytes.fromhex("1f040071"), enc_b(0x115988,  syms["cave_execopen_aac"])),
        ("Mute_AAC_Track",    0x224a14, bytes.fromhex("a07e0239"), enc_bl(0x224a14, syms["cave_mute_aac"])),
        ("PROF_AVC_Clamp",    0x221e1c, bytes.fromhex("23544079"), enc_b(0x221e1c,  syms["cave_prof_w3"])),
        ("PROF_HEVC422",      0x222258, bytes.fromhex("20544079"), enc_b(0x222258,  syms["cave_prof_w0_422"])),
        ("PROF_HEVC420",      0x22229c, bytes.fromhex("20544079"), enc_b(0x22229c,  syms["cave_prof_w0_420"])),
        ("W3_ConvLibSize",    0x10c9bc, bytes.fromhex("3f003c71"), enc_b(0x10c9bc,  syms["cave_w_convlib"])),
        ("W3_CompareRes",     0x1811ac, bytes.fromhex("7f003c71"), enc_b(0x1811ac,  syms["cave_w_cmpres"])),
        ("W3_SizeToEnum",     0x21ead4, bytes.fromhex("5f003c71"), enc_b(0x21ead4,  syms["cave_w_szenum"])),
        ("W3_XavcKey1",       0x241ec4, bytes.fromhex("1f003c71"), enc_b(0x241ec4,  syms["cave_w_xavckey1"])),
        ("W3_XavcKey2",       0x241fa4, bytes.fromhex("1f003c71"), enc_b(0x241fa4,  syms["cave_w_xavckey2"])),
        ("W3_XavcKey3",       0x2421a0, bytes.fromhex("3f003c71"), enc_b(0x2421a0,  syms["cave_w_xavckey3"])),
        # Wave 14.1 Cross-Codec Reopen + RecvCbDecOpenCmp + Clean No-Proxy Recovery + 720p 24.00p StreamProperty Fix:
        ("SendCodecDecOpen",  0x101624, bytes.fromhex("80008052"), enc_bl(0x101624, syms2["cave2_hook_decopen"])),
        ("SendCodecDecStop",  0x100084, bytes.fromhex("030080d2"), enc_bl(0x100084, syms2["cave2_hook_decstop"])),
        ("SendCodecDecClose", 0x102c84, bytes.fromhex("e00315aa"), enc_bl(0x102c84, syms2["cave2_hook_decclose_fmt"])),
        ("ProcInPlayPbStart", 0x0fffd4, bytes.fromhex("2b05fe97"), enc_b(0x0fffd4,  syms2["cave2_hook_playpb"])),
        ("RecvCbDecStopCmp",  0x102df0, bytes.fromhex("1f0001ea"), enc_b(0x102df0,  syms2["cave2_hook_decstop_cmp"])),
        ("RecvCbDecOpenCmp",  0x103740, bytes.fromhex("1f040071"), enc_b(0x103740,  syms2["cave2_hook_decopen_cmp"])),
        ("ProcInPlayStopCmp", 0x1038d4, bytes.fromhex("ebe9fd97"), enc_bl(0x1038d4, syms2["cave2_hook_playstop_cmp"])),
        ("720p_24p_SP_0x11",  0x10c9a8, bytes.fromhex("80068052"), bytes.fromhex("20028052")),
    ]
    print(f"\n  --- Capstone Verification of ALL {len(hooks)} Hook Sites ---")
    for nm, va, old_b, new_b in hooks:
        assert mpr[va : va + 4] == old_b, f"Stock mismatch at {nm} 0x{va:x}: got {mpr[va:va+4].hex()}"
        old_i = list(md64.disasm(old_b, va))[0]
        new_i = list(md64.disasm(new_b, va))[0]
        print(f"  Hook {nm:17s} 0x{va:06x}: {old_i.mnemonic:6s} {old_i.op_str:20s} -> {new_i.mnemonic:6s} {new_i.op_str}")

    tramp_end = syms["mp4_probe_video"] - CAVE_BASE
    print(f"\n  --- Capstone Disassembly of ALL ASM Trampolines (0x{CAVE_BASE:06x}..0x{syms['mp4_probe_video']:06x}, {tramp_end} B) ---")
    addr_to_sym = {syms[k]: k for k in want_syms}
    for ins in md64.disasm(cave[:tramp_end], CAVE_BASE):
        if ins.address in addr_to_sym:
            print(f"  <{addr_to_sym[ins.address]}>:")
        print(f"    0x{ins.address:06x}: {ins.mnemonic:8s} {ins.op_str}")

    # Assemble mp_lm (MP_LM_ORDERED 1: guards -> Cave 1 + Cave 2 FIRST -> 22 hooks LAST!)
    lm_entries = [
        (0x0,      16, 0, mpr[0x0:0x10], b""),
        (0x09bdf0, 16, 0, mpr[0x09bdf0:0x09be00], b""),
        (0x0ff358, 12, 0, mpr[0x0ff358:0x0ff364], b""),
        (0x0fffc8, 12, 0, mpr[0x0fffc8:0x0fffd4], b""),
        (0x100078, 12, 0, mpr[0x100078:0x100084], b""),
        (0x10021c, 12, 0, mpr[0x10021c:0x100228], b""),
        (0x101618, 12, 0, mpr[0x101618:0x101624], b""),
        (0x102b6c, 16, 0, mpr[0x102b6c:0x102b7c], b""),
        (0x102c78, 12, 0, mpr[0x102c78:0x102c84], b""),
        (0x102de4, 12, 0, mpr[0x102de4:0x102df0], b""),
        (0x103734, 12, 0, mpr[0x103734:0x103740], b""),
        (0x1038c8, 12, 0, mpr[0x1038c8:0x1038d4], b""),
        (0x101bd0, 16, 0, mpr[0x101bd0:0x101be0], b""),
        (0x10c9ac, 16, 0, mpr[0x10c9ac:0x10c9bc], b""),
        (0x115978, 16, 0, mpr[0x115978:0x115988], b""),
        (0x224a04, 16, 0, mpr[0x224a04:0x224a14], b""),
        (0x221e14,  8, 0, mpr[0x221e14:0x221e1c], b""),
        (0x222250,  8, 0, mpr[0x222250:0x222258], b""),
        (0x222294,  8, 0, mpr[0x222294:0x22229c], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for off in range(0, len(cave2), 16):
        lm_entries.append((CAVE2_BASE + off, 16, 1, mpr[CAVE2_BASE + off : CAVE2_BASE + off + 16], cave2[off : off + 16]))
    for _, va, old_b, new_b in hooks:
        lm_entries.append((va, 4, 1, old_b, new_b))

    av_entries = [
        (0x38f760, 16, 0, av[0x38f760:0x38f770], b""),
        (0x39180c, 16, 0, av[0x39180c:0x39181c], b""),
    ]
    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16

    design = "play57proxy_c2_v2"
    lines = [
        f"/* Generated for A7C II 2.01: {design} (5.7K/6.9K Proxy Playback v2: Video-Only DecStart Fix + Clean No-Proxy Reject + All-AAC ExecOpen + Proxy-Safe PROF). */",
        f'#define MP_DESIGN "{design}"',
        '#define MP_LIB "libmpr.so"',
        '#define MP_LM_ORDERED 1',
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for fo, ln, k, ob, nb in av_entries:
        lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    for fo, ln, k, ob, nb in lm_entries:
        lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")

    out_h = STAGE_DIR / f"expected_mp_{design}.h"
    out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
    print(f"\nSTAGED {out_h.name} inside {STAGE_DIR.name}/ (mp_lm={len(lm_entries)}, MP_MAX={mp_max})")

    audit_collisions_and_rela(out_h)
    return compile_mp_so(design)

if __name__ == "__main__":
    p_shas = build_play57proxy_v2()
    print("\n================ SUMMARY PINS (play57proxy_c2_v2) ================")
    for lv, sha in p_shas.items():
        print(f'    ({lv}, "play57proxy_c2_v2"): "{sha}",')
