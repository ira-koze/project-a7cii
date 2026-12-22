# QEMU smoke bench (Layer 1 user-mode + Layer 2 full-system probe)

Host-side harness that runs the a7C II (ILCE-7CM2, Ver. 2.01) RAM-only `libJit_c2_level*.so`
modules on real AArch64 code inside WSL2 (`qemu-aarch64-static` + `unshare -Ur -m` + `chroot`),
then walks the patched `appFw.so` menu tree and verifies reverse-order put-back to stock.

Nothing in this directory contains firmware bytes or third-party code. Every firmware input is
read from **your own** unpacked Ver. 2.01 tree; every generated binary/cache goes to the bench
state dir, never into this repo.

## Setup

| Env var | Meaning | Default |
|---|---|---|
| `A7CII_MOD_ROOT` | dir holding your `unpacked_201/` (and `a7cii-open-gate-kit-v1/`, `a7cii-open-gate-test/`) | auto-search of cwd / parents |
| `A7CII_QEMU_BENCH` | runtime state: `wsl-tools/`, `.cache/`, optional `a7c2-qemu/` clone | `$A7CII_MOD_ROOT/qemu-bench` |
| `A7CII_PYTHON` | Python with `ziglang` + `capstone` (used by builders) | current interpreter |

Requirements: Windows + WSL2 Ubuntu 24.04 (distro name `Ubuntu`), `pip install ziglang capstone`.
Layer 1 needs no `sudo`: `bootstrap_wsl_qemu.py` downloads the Ubuntu `qemu-user-static` package
into `$A7CII_QEMU_BENCH/wsl-tools/` on first use, and `guest_smoke_runner.c` is compiled there with
`zig cc -target aarch64-linux-musl`.

```powershell
$env:A7CII_MOD_ROOT = 'D:\a7cii-mod'          # your own working dir
$env:PYTHONDONTWRITEBYTECODE = '1'
python -B tools\qemu_smoke\run_wave10_smoke.py --mode multi
python -B tools\qemu_smoke\run_wave10_smoke.py --all-modes --json-out "$env:A7CII_MOD_ROOT\smoke.json"
```

## Files

- `run_wave10_smoke.py` — CLI: resolves the suite plan, runs Layer 1, optional Layer 2 status.
- `layer1_qemu_harness.py` — Windows-side driver (bootstrap, guest compile, job file, WSL launch).
- `wsl_guest_exec.py` — WSL-side chroot stager + `unshare` launcher (caches in `/tmp/a7c2_smoke_cache`).
- `guest_smoke_runner.c` — static AArch64 guest: maps stock libs, runs APPLY / CHECK36 / PUTBACK, calls menu callbacks.
- `cp_state_builder.py` — deterministic stock coprocessor RAM image from your `cpapp-b.bin` + `DmmCfg.bin`.
- `appfw_menu_walker.py` — post-apply `appFw.so` menu / RB-tree / Fn / Custom Key / icon audit.
- `probe_layer2_a7c2_qemu.py` — checks your tree against the public SHA-256 pins used by `chocotan/a7c2-qemu` and reports full-system readiness.
- `setup_wsl2_a7c2_qemu.sh` — optional Layer 2 provisioning (expects your own `a7c2-qemu` clone in `$A7CII_QEMU_BENCH/a7c2-qemu`; it is not redistributed here).
- `bench_paths.py` — shared env-var path resolution.
