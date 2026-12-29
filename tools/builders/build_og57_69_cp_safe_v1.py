import os
"""Build, host-test, and compile Auto-Safe Multi-Format 5.7K & 6.9K Coprocessor modules (Level 16/17):
  - og57cp_safe_c2_v1      (NTSC 23.98p -> 5760x3840 + 1080p 1920x1280; 30/50/60/120p & Proxy stock 16:9 + NTSC 0x880 split-record un-sharing!)
  - og57cp_safe_pal_c2_v1  (PAL  25p    -> 5760x3840 + 1080p 1920x1280; 50/100p & Proxy stock 16:9)
  - ogan69cp_safe_c2_v1    (NTSC 23.98p -> 6912x2880 + stock 1080p 16:9; 30/50/60/120p & Proxy stock 16:9 + NTSC 0x880 split-record un-sharing!)
  - ogan69cp_safe_pal_c2_v1(PAL  25p    -> 6912x2880 + stock 1080p 16:9; 50/100p & Proxy stock 16:9)

Fixes ALL THREE real-hardware hazards in upstream og57cp_c2_v3 / ogan69cp_c2_v1:
  1. Scaler unit rule (0x4c0e14..0x4c0e2d): keeps 0x1a533b4=0 STOCK! Grants 4 scaler units ONLY when
     is_split==1 && size_class==3 (4K UHD) && Fr==TARGET_FR -> eliminates FW: FATAL! Mode/GetInfo.cpp:1184 on 1080p!
  2. YC buffer loader (0x4be72c -> unreachable Case 1 @ 0x4be6e6): keeps 0x1a531cc=0x2d9 STOCK!
     Selects 30.8 MB pool 0x43f ONLY when Fr==TARGET_FR, else stock 0x2d9 (DMM 0x25b8670/74 repurposes unopenable 0x446 -> 0x43f).
  3. SyncRCCalc.cpp (0x4d438a..0x4d43d9): keeps 0x1a531c8=3840x2160 STOCK! Emits 5760x3840 (+ 1920x1280 in 5.7K)
     or 6912x2880 (stock 1080p in 6.9K) ONLY when Fr==TARGET_FR, else stock 3840x2160 / 1920x1080.
  4. [NTSC only] Mode 0x880 (4K 29.97p FF) split-record un-sharing (0x273220 -> .text tail cave 0x00c2f490):
     Lazily unpacks bit-exact stock 0xd57c18 (3000B) & 0xd587d0 (3000B) into verified unused RW RAM 0x00114000..0x0011576f
     so NTSC 4K 30p receives its stock 3942-row split records instead of og57n/ogan7008's 4672-row records!
"""
import hashlib, json, struct, subprocess
from pathlib import Path
import capstone

MOD_ROOT     = Path(os.environ.get("A7CII_MOD_ROOT", Path(__file__).resolve().parent))
PY           = os.environ.get("A7CII_PYTHON", str(MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"))
CPAPP        = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
SENCORE      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
HELPER       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_DESIGNS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"
TEST_DESIGNS = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "modding" / "designs"

BASE = 0x108000
CAVE_880_VA = 0x00c2f490
CAVE_880_LIMIT = 0x00c2fe00  # 0x00c2fe00..0x00c30000 kept zero & guarded!

cp = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def enc_t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)
def enc_t16(hw):       return struct.pack("<H", hw)

def enc_movw_t3(rd, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf240 | (i << 10) | imm4, (imm3 << 12) | (rd << 8) | imm8)

def enc_movt_t1(rd, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf2c0 | (i << 10) | imm4, (imm3 << 12) | (rd << 8) | imm8)

def enc_b_t2(pc, target):
    diff = (target - (pc + 4)) // 2
    assert -1024 <= diff < 1024
    return enc_t16(0xe000 | (diff & 0x7ff))

def enc_bcond_t1(cond, pc, target):
    diff = (target - (pc + 4)) // 2
    assert -128 <= diff < 128
    return enc_t16(0xd000 | (cond << 8) | (diff & 0xff))

def enc_b_w_t4(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S     = (diff >> 24) & 1
    I1    = (diff >> 23) & 1
    I2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3ff
    imm11 = (diff >> 1)  & 0x7ff
    J1    = (~I1 ^ S) & 1
    J2    = (~I2 ^ S) & 1
    hw1   = 0xf000 | (S << 10) | imm10
    hw2   = 0x9000 | (J1 << 13) | (J2 << 11) | imm11
    return enc_t32(hw1, hw2)

def enc_ldr_pc_t1(rt, pc, target):
    base = (pc + 4) & ~3
    off = target - base
    assert 0 <= off <= 1020 and (off & 3) == 0
    return enc_t16(0x4800 | (rt << 8) | (off >> 2))

def enc_ldr_pc_t2(rt, pc, target):
    base = (pc + 4) & ~3
    diff = target - base
    u = 1 if diff >= 0 else 0
    mag = abs(diff)
    assert 0 <= mag <= 4095
    return enc_t32(0xf85f | (u << 7), (rt << 12) | mag)

def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))

# ------------------------------------------------------------------ 1. Generate & test stock 0x880 LZSS blob
def lzss_encode(data: bytes) -> bytes:
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            best_len, best_dist = 0, 0
            start = max(0, i - 4096)
            for d in range(1, i - start + 1):
                ml = 0
                while ml < 18 and i + ml < n and data[i - d + ml] == data[i + ml]:
                    ml += 1
                if ml > best_len:
                    best_len, best_dist = ml, d
                    if ml == 18:
                        break
            if best_len >= 3:
                flags |= (1 << bit)
                code = ((best_dist - 1) << 4) | (best_len - 3)
                out.append(code & 0xff)
                out.append((code >> 8) & 0xff)
                i += best_len
            else:
                out.append(data[i])
                i += 1
        out[flag_pos] = flags
    return bytes(out)

stock_lr = cp[0xd57c18 - BASE : 0xd57c18 - BASE + 3000] + cp[0xd587d0 - BASE : 0xd587d0 - BASE + 3000]
lzss_blob = lzss_encode(stock_lr)
lzss_h = MOD_ROOT / "cp_stock880_lzss.h"
rows = []
for i in range(0, len(lzss_blob), 16):
    rows.append("    " + ", ".join(f"0x{b:02x}" for b in lzss_blob[i:i+16]) + ",")
lzss_h.write_text(
    f"/* Auto-generated LZSS of stock cpapp-b.bin 0xd57c18 (3000B) + 0xd587d0 (3000B) -> {len(lzss_blob)} bytes. */\n"
    "static const uint8_t cp_stock880_lzss[] = {\n" + "\n".join(rows) + "\n};\n",
    encoding="utf8",
)
print(f"Generated cp_stock880_lzss.h: {len(lzss_blob)} bytes ({(len(lzss_blob)+3)//4} u32 words)")

# Host-test cp_split880_stub.c + scaler split rule exhaustively!
run([str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
     str(MOD_ROOT / "test_cp_safe_57_69_v1.c"),
     str(MOD_ROOT / "cp_split880_stub.c"),
     "-o", str(MOD_ROOT / "test_cp_safe_57_69_v1.exe")])
print(run([str(MOD_ROOT / "test_cp_safe_57_69_v1.exe"), str(CPAPP)]).strip())

# Compile freestanding ARMv7 Thumb-2 cave @ 0x00c2f490
ld_880 = MOD_ROOT / "cp_split880_stub.ld"
ld_880.write_text(f"""ENTRY(cp_split880_entry)
SECTIONS {{
    . = 0x{CAVE_880_VA:08x};
    .text : {{
        KEEP(*(.text.entry))
        *(.text*)
        *(.rodata*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) *(.ARM.*) }}
}}
""", encoding="utf8")

obj_880 = MOD_ROOT / "cp_split880_stub.o"
elf_880 = MOD_ROOT / "cp_split880_stub.elf"
bin_880 = MOD_ROOT / "cp_split880_stub.bin"
run([str(PY), "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a7", "-mthumb",
     "-Os", "-ffreestanding", "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-Wall", "-Wextra", "-Werror",
     "-c", str(MOD_ROOT / "cp_split880_stub.c"), "-o", str(obj_880)])
run([str(PY), "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a7", "-mthumb",
     "-nostdlib", f"-Wl,-T,{ld_880}", "-Wl,--gc-sections", "-Wl,--build-id=none",
     str(obj_880), "-o", str(elf_880)])
run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_880), str(bin_880)])

# Verify ELF32 has 0 B .data / 0 B .bss, entry == 0x00c2f490, and 0 external bl/blx calls!
elf32 = elf_880.read_bytes()
e_shoff = struct.unpack_from("<I", elf32, 0x20)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf32, 0x2e)
shstr_off = struct.unpack_from("<I", elf32, e_shoff + e_shstr * e_shent + 16)[0]
sym_entry = None
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    sh_name, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf32, sh)
    nm = elf32[shstr_off + sh_name : elf32.index(b"\x00", shstr_off + sh_name)].decode()
    if nm in (".data", ".bss", ".sdata", ".sbss"):
        assert sh_sz == 0, f"Forbidden non-empty section {nm}: {sh_sz} B!"
    if sh_type == 2:  # SHT_SYMTAB
        str_off = struct.unpack_from("<I", elf32, e_shoff + sh_link * e_shent + 16)[0]
        for so in range(sh_off, sh_off + sh_sz, 16):
            st_name, st_val, st_sz, st_info, _, _ = struct.unpack_from("<IIIBBH", elf32, so)
            snm = elf32[str_off + st_name : elf32.index(b"\x00", str_off + st_name)].decode()
            if snm == "cp_split880_entry":
                sym_entry = (st_val, st_sz)
assert sym_entry is not None and (sym_entry[0] & ~1) == CAVE_880_VA, f"Bad entry sym: {sym_entry}"
cave_880 = bin_880.read_bytes()
cave_880_padded = cave_880 + b"\x00" * ((-len(cave_880)) & 3)
assert CAVE_880_VA + len(cave_880_padded) <= CAVE_880_LIMIT, f"Cave overflow: {len(cave_880_padded)} B"
assert all(b == 0 for b in cp[CAVE_880_VA - BASE : CAVE_880_VA - BASE + len(cave_880_padded)])
print(f"Verified Thumb-2 0x880 cave: 0x{CAVE_880_VA:08x}..0x{CAVE_880_VA+len(cave_880_padded):08x} ({len(cave_880_padded)} B / {CAVE_880_LIMIT-CAVE_880_VA} B budget; entry code {sym_entry[1]} B, 0B .data/.bss)")
for ins in mdt.disasm(cave_880[:sym_entry[1]], CAVE_880_VA):
    assert ins.mnemonic not in ("bl", "blx"), f"External call in cave: {ins.mnemonic} {ins.op_str}"
    print(f"  0x{ins.address:06x}: {ins.bytes.hex():<10} {ins.mnemonic:8s} {ins.op_str}")

# ------------------------------------------------------------------ 2. Build all 4 Level 16/17 cpapp variants
cc_so = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

def diff_words(va0: int, orig: bytes, mod: bytes):
    assert (va0 & 3) == 0 and (len(orig) & 3) == 0 and len(orig) == len(mod)
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = orig[off:off+4], mod[off:off+4]
        if ow != nw:
            va = va0 + off
            assert cp[va - BASE : va - BASE + 4] == ow
            out.append((va, ow, nw))
    return out

def build_cp_variant(design: str, target_fr: int, mod_w: int, mod_h: int, enable_hd32: bool, unshare_880: bool, label: str):
    assert target_fr in (2, 3)
    mod_wh = (mod_h << 16) | mod_w
    words = []

    # --- A. DMM pool row 241: unopenable 0x446 -> 0x43f (6 x 30.8 MB units, key 0x5f2) ---
    # Write key list pointer first, then ID!
    words.append((0x025b8674, bytes.fromhex("70a65b02"), bytes.fromhex("48a75b02")))
    words.append((0x025b8670, bytes.fromhex("46040000"), bytes.fromhex("3f040000")))

    # --- B. Scaler unit rule (0x4c0e14..0x4c0e30): 4 units ONLY if is_split==1 && class==3 && Fr==target_fr ---
    va_sc = 0x4c0e14
    orig_sc = cp[va_sc - BASE : va_sc - BASE + 0x1c]
    buf_sc = bytearray(orig_sc)
    code_sc = (
        enc_t16(0x2801) +                      # 0x4c0e14: cmp r0, #1
        enc_bcond_t1(1, 0x4c0e16, 0x4c0e2e) +  # 0x4c0e16: bne #0x4c0e2e
        enc_t16(0x2e03) +                      # 0x4c0e18: cmp r6, #3
        enc_bcond_t1(1, 0x4c0e1a, 0x4c0e2e) +  # 0x4c0e1a: bne #0x4c0e2e
        enc_t16(0x2d00 | target_fr) +          # 0x4c0e1c: cmp r5, #target_fr
        enc_t16(0xbf08) +                      # 0x4c0e1e: it eq
        enc_t16(0x2104) +                      # 0x4c0e20: moveq r1, #4
        enc_t16(0xbf00) * 6                    # 0x4c0e22..0x4c0e2d: 6x nop
    )
    assert len(code_sc) == 26
    buf_sc[0:26] = code_sc
    ins_sc = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_sc), va_sc)}
    assert ins_sc[0x4c0e14] == "cmp r0, #1"
    assert ins_sc[0x4c0e16] == "bne #0x4c0e2e"
    assert ins_sc[0x4c0e18] == "cmp r6, #3"
    assert ins_sc[0x4c0e1a] == "bne #0x4c0e2e"
    assert ins_sc[0x4c0e1c] == f"cmp r5, #{target_fr}"
    assert ins_sc[0x4c0e1e] == "it eq"
    assert ins_sc[0x4c0e20] == "moveq r1, #4"
    assert ins_sc[0x4c0e2e] == "cmp r0, #1"
    words.extend(diff_words(va_sc, orig_sc, bytes(buf_sc)))

    # --- C. YC buffer unit loader (0x4be6e4..0x4be6fc & 0x4be72c): 0x43f ONLY if Fr==target_fr else stock 0x2d9 ---
    va_yc1 = 0x4be6e4
    orig_yc1 = cp[va_yc1 - BASE : va_yc1 - BASE + 0x18]
    buf_yc1 = bytearray(orig_yc1)
    code_yc1 = (
        enc_t32(0xf8db, 0x14f4) +              # 0x4be6e6: ldr.w r1, [fp, #0x4f4] (Fr)
        enc_t16(0x2900 | target_fr) +          # 0x4be6ea: cmp r1, #target_fr
        enc_t16(0xbf0c) +                      # 0x4be6ec: ite eq
        enc_movw_t3(1, 0x043f) +               # 0x4be6ee: movweq r1, #0x43f
        enc_movw_t3(1, 0x02d9) +               # 0x4be6f2: movwne r1, #0x2d9
        enc_b_t2(0x4be6f6, 0x4be730)           # 0x4be6f6: b #0x4be730
    )
    assert len(code_yc1) == 18
    buf_yc1[2:20] = code_yc1
    ins_yc1 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_yc1[2:20]), 0x4be6e6)}
    assert ins_yc1[0x4be6e6] == "ldr.w r1, [fp, #0x4f4]"
    assert ins_yc1[0x4be6ea] == f"cmp r1, #{target_fr}"
    assert ins_yc1[0x4be6ec] == "ite eq"
    assert ins_yc1[0x4be6ee] == "movweq r1, #0x43f"
    assert ins_yc1[0x4be6f2] == "movwne r1, #0x2d9"
    assert ins_yc1[0x4be6f6] == "b #0x4be730"
    # Cave first, branch second!
    words.extend(diff_words(va_yc1, orig_yc1, bytes(buf_yc1)))

    va_yc2 = 0x4be72c
    orig_yc2 = cp[va_yc2 - BASE : va_yc2 - BASE + 4]
    new_yc2 = enc_b_t2(0x4be72c, 0x4be6e6) + enc_t16(0xbf00)
    ins_yc2 = list(mdt.disasm(new_yc2, va_yc2))
    assert f"{ins_yc2[0].mnemonic} {ins_yc2[0].op_str}" == "b #0x4be6e6"
    assert ins_yc2[1].mnemonic == "nop"
    words.append((va_yc2, orig_yc2, new_yc2))

    # --- D. SyncRCCalc.cpp (0x4d4388..0x4d43dc): 5760x3840 (+ 1920x1280) or 6912x2880 (stock 1080p) ---
    va_rc = 0x4d4388
    orig_rc = cp[va_rc - BASE : va_rc - BASE + 0x54]
    buf_rc = bytearray(orig_rc)
    def put_rc(va, data):
        o = va - va_rc
        buf_rc[o : o + len(data)] = data

    # Case 0+1 (unreachable 8K DCI & 8K UHD @ 0x4d438a..0x4d43a1):
    #   0x4d438a: ldr  r0, [pc, #8]   -> [0x4d4394] = mod_wh (5760x3840 or 6912x2880)
    #   0x4d438c: b    #0x4d442c
    #   0x4d438e: movt r0, #0x0438    (used by Case 5 stock 1080p in 5.7K; harmless dead code in 6.9K)
    #   0x4d4392: b    #0x4d442c
    #   0x4d4394: .word mod_wh
    #   0x4d4398: .word 0x08700f00    (stock 3840x2160)
    #   0x4d439c: movt r0, #0x0500    (used by Case 5 1920x1280 in 5.7K)
    #   0x4d43a0: b    #0x4d442c      (untouched stock!)
    put_rc(0x4d438a,
           enc_ldr_pc_t1(0, 0x4d438a, 0x4d4394) +
           enc_b_t2(0x4d438c, 0x4d442c) +
           enc_movt_t1(0, 0x0438) +
           enc_b_t2(0x4d4392, 0x4d442c) +
           struct.pack("<II", mod_wh, 0x08700f00) +
           enc_movt_t1(0, 0x0500))
    # Case 3 (4K UHD @ 0x4d43b0..0x4d43bd):
    put_rc(0x4d43b0,
           enc_t32(0xf8d6, 0x0088) +               # ldr.w r0, [r6, #0x88] (Fr)
           enc_t16(0x2800 | target_fr) +           # cmp r0, #target_fr
           enc_bcond_t1(0, 0x4d43b6, 0x4d438a) +   # beq #0x4d438a (mod_wh)
           enc_ldr_pc_t2(0, 0x4d43b8, 0x4d4398))   # ldr.w r0, [pc, #-0x24] (0x08700f00)
    # Case 5 (1080p HD @ 0x4d43cc..0x4d43d9) — ONLY for 5.7K! (6.9K keeps Case 5 100% stock!)
    if enable_hd32:
        put_rc(0x4d43cc,
               enc_t32(0xf8d6, 0x0088) +               # ldr.w r0, [r6, #0x88] (Fr)
               enc_t16(0x2800 | target_fr) +           # cmp r0, #target_fr
               enc_movw_t3(0, 0x0780) +                # movw r0, #0x780 (W=1920, flags intact!)
               enc_bcond_t1(0, 0x4d43d6, 0x4d439c) +   # beq #0x4d439c (H=1280)
               enc_b_t2(0x4d43d8, 0x4d438e))           # b #0x4d438e (H=1080)

    # Verify EVERY instruction of SyncRCCalc patch with Capstone!
    m_c0 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_rc[2:12]), 0x4d438a)}
    assert m_c0[0x4d438a] == "ldr r0, [pc, #8]"
    assert m_c0[0x4d438c] == "b #0x4d442c"
    assert m_c0[0x4d438e] == "movt r0, #0x438"
    assert m_c0[0x4d4392] == "b #0x4d442c"
    assert struct.unpack_from("<II", buf_rc, 0x4d4394 - va_rc) == (mod_wh, 0x08700f00)
    m_c1 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_rc[0x4d439c-va_rc:0x4d43a2-va_rc]), 0x4d439c)}
    assert m_c1[0x4d439c] == "movt r0, #0x500"
    assert m_c1[0x4d43a0] == "b #0x4d442c"
    m_c3 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_rc[0x4d43b0-va_rc:0x4d43be-va_rc]), 0x4d43b0)}
    assert m_c3[0x4d43b0] == "ldr.w r0, [r6, #0x88]"
    assert m_c3[0x4d43b4] == f"cmp r0, #{target_fr}"
    assert m_c3[0x4d43b6] == "beq #0x4d438a"
    assert m_c3[0x4d43b8] == "ldr.w r0, [pc, #-0x24]"
    assert m_c3[0x4d43bc] == "b #0x4d442c"
    if enable_hd32:
        m_c5 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_rc[0x4d43cc-va_rc:0x4d43da-va_rc]), 0x4d43cc)}
        assert m_c5[0x4d43cc] == "ldr.w r0, [r6, #0x88]"
        assert m_c5[0x4d43d0] == f"cmp r0, #{target_fr}"
        assert m_c5[0x4d43d2] == "movw r0, #0x780"
        assert m_c5[0x4d43d6] == "beq #0x4d439c"
        assert m_c5[0x4d43d8] == "b #0x4d438e"
    words.extend(diff_words(va_rc, orig_rc, bytes(buf_rc)))

    # --- E. [NTSC only] Mode 0x880 stock split-record un-sharing (cave FIRST, hook LAST!) ---
    if unshare_880:
        for off in range(0, len(cave_880_padded), 4):
            nw = cave_880_padded[off:off+4]
            if nw != b"\x00\x00\x00\x00":
                va = CAVE_880_VA + off
                assert cp[va - BASE : va - BASE + 4] == b"\x00\x00\x00\x00"
                words.append((va, b"\x00\x00\x00\x00", nw))
        va_hook = 0x273220
        orig_hook = cp[va_hook - BASE : va_hook - BASE + 4]
        assert orig_hook == bytes.fromhex("b1f5086f")  # cmp.w r1, #0x880
        new_hook = enc_b_w_t4(va_hook, CAVE_880_VA)
        ins_hk = list(mdt.disasm(new_hook, va_hook))
        assert len(ins_hk) == 1 and ins_hk[0].mnemonic == "b.w" and ins_hk[0].op_str == f"#0x{CAVE_880_VA:x}"
        words.append((va_hook, orig_hook, new_hook))

    # --- Guards (strictly disjoint from all writes AND live across apply + putback!) ---
    guards = [
        (0x025b8668, bytes.fromhex("4504000068a65b02")),                         # DMM row 240 (0x445)
        (0x025b8748, bytes.fromhex("9804000048a75b02")),                         # DMM row 0x498
        (0x025ba748, bytes.fromhex("f2050000ffffffff")),                         # Key list 0x5f2 (30.8 MB units)
        (0x01a531c0, bytes.fromhex("000f70083e040000000f7008d9020000")),         # Stock SIZE_TABLE[3] (3840x2160, 0x2d9)
        (0x004c0e04, cp[0x4c0e04 - BASE : 0x4c0e14 - BASE]),                     # Before scaler override
        (0x004c0e30, cp[0x4c0e30 - BASE : 0x4c0e40 - BASE]),                     # After scaler override (replaces NVRAM 0x01a533b4; #18)
        (0x004be71c, cp[0x4be71c - BASE : 0x4be72c - BASE]),                     # YC Case 3 head
        (0x004d4374, cp[0x4d4374 - BASE : 0x4d4384 - BASE]),                     # SyncRCCalc tbh table
        (0x004d43a0, cp[0x4d43a0 - BASE : 0x4d43b0 - BASE]),                     # Case 1 end + Case 2
        (0x004d43bc, cp[0x4d43bc - BASE : 0x4d43cc - BASE]),                     # Case 3 end + Case 4
    ]
    if unshare_880:
        guards.extend([
            (0x00273210, cp[0x273210 - BASE : 0x273220 - BASE]),                 # Before 0x273220 hook
            (0x00c2fe00, b"\x00" * 16),                                          # After .text tail cave
            (0x00113ff0, b"\x00" * 16),                                          # Before 0x114000 RW unpack buffer
            (0x00115780, b"\x00" * 16),                                          # After 0x115770 STOK magic
        ])

    # Sanity: zero duplicate write addresses and zero guard/write overlap
    seen_w = set()
    for wva, _, _ in words:
        assert wva not in seen_w, f"Duplicate write 0x{wva:x}"
        seen_w.add(wva)
        for gva, gb in guards:
            assert not (gva < wva + 4 and wva < gva + len(gb)), f"Guard 0x{gva:x} overlaps write 0x{wva:x}"

    # Emit header (both test and kit helper dirs)
    lines = [
        f"/* Generated by build_og57_69_cp_safe_v1.py: {design} ({label}). */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ow, nw in words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ow)} }}, {{ {hx(nw)} }} }},")
    lines.append("};")
    lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    lines.append("static const struct ram_guard ram_guards[] = {")
    for va, gb in guards:
        lines.append(f"    {{ 0x{va:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    (HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")
    (KIT_HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")

    # Emit JSON design to both designs/ dirs
    design_doc = {
        "design": design, "build": "a7c2_201", "title": label, "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only", "generated_by": "build_og57_69_cp_safe_v1.py",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ow.hex(), "new": nw.hex()} for va, ow, nw in words],
        "guards": [{"ram_address": f"0x{va:x}", "bytes": gb.hex()} for va, gb in guards],
    }
    for ddir in (KIT_DESIGNS, TEST_DESIGNS):
        if ddir.is_dir():
            (ddir / f"{design}.json").write_text(json.dumps(design_doc, indent=1) + "\n", encoding="utf8")

    # Compile Level 16 & Level 17 .so
    shas = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="expected_words_{design}.h"',
                     "readcheck.c", str(SENCORE), "-o", str(out_so)], cwd=HELPER)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{out_so.name} too large: {len(data)} B"
        (KIT_C2 / out_so.name).write_bytes(data)
        print(f"BUILT {out_so.name}: {len(data)} B ({len(words)} words, {len(guards)} guards), SHA256={sha}")
        shas[lv] = (sha, len(data))
    return shas

if __name__ == "__main__":
    variants = [
        ("og57cp_safe_c2_v1",       3, 5760, 3840, True,  True,  "NTSC Auto-Safe 5.7K 3:2 (5760x3840 + 1080p 1920x1280 @ 24p; 30/50/60/120p & Proxy stock 16:9 + 0x880 un-shared)"),
        ("og57cp_safe_pal_c2_v1",   2, 5760, 3840, True,  False, "PAL Auto-Safe 5.7K 3:2 (5760x3840 + 1080p 1920x1280 @ 25p; 50/100p & Proxy stock 16:9)"),
        ("ogan69cp_safe_c2_v1",     3, 6912, 2880, False, True,  "NTSC Auto-Safe 6.9K 2.4:1 (6912x2880 @ 24p; 1080p & 30/50/60/120p & Proxy stock 16:9 + 0x880 un-shared)"),
        ("ogan69cp_safe_pal_c2_v1", 2, 6912, 2880, False, False, "PAL Auto-Safe 6.9K 2.4:1 (6912x2880 @ 25p; 1080p & 50/100p & Proxy stock 16:9)"),
    ]
    all_shas = {}
    for args in variants:
        all_shas[args[0]] = build_cp_variant(*args)
    print("\n=== SUMMARY PINS (cpapp-safe 5.7K & 6.9K) ===")
    for name, shas in all_shas.items():
        for lv, (sha, sz) in shas.items():
            print(f'    ({lv}, "{name}"): "{sha}",  # {sz} B')
