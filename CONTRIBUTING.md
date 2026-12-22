# Contributing to Project a7C II

Thank you for your interest in **Project a7C II** (`ira-koze/project-a7cii`). Because this repository publishes low-level camera research and RAM-only tooling, all contributions must pass strict clean-room, safety, and owner-review gates.

> **Branch Protection Notice:** The `main` branch is protected against direct external pushes, unauthorized merges, force-pushes, and branch deletion. All external contributions must arrive via Pull Request and receive explicit approval from the repository owner (`@ira-koze` via `.github/CODEOWNERS`) with all review conversations resolved.

---

## Mandatory Clean-Room & Safety Rules

Every Pull Request is audited against the following hard gates. PRs violating any rule below will be closed without merging:

1. **Zero Proprietary Sony Binaries or Blobs:**
   - Never commit Sony firmware (`BODYDATA.DAT`), decrypted ELF/ROM dumps, decryption keys, compiled binaries (`.so`, `.bin`, `.exe`, `.dll`, `.o`, `.pyc`), firmware-derived headers (`expected_*.h`, `*_pool.h`), or camera NVRAM/partition backups.
   - Users must always supply their own official Sony Ver. `2.01` update file offline to generate local runtime artifacts.
2. **100% Volatile RAM-Only (`0` NAND Flash Writes, `0` NVRAM Writes):**
   - Never introduce writes to NAND flash, `/usr/data`, persistent firmware partitions, or camera NVRAM.
   - Any runtime feature must cleanly recover to 100% stock executable memory after pulling the NP-FZ100 battery for 10–15 seconds.
3. **Strict Zero Paid Sony Commercial License Exclusion (`0` `LICENSE_TYPE_*`):**
   - Never touch, bypass, or document workarounds for Sony commercial paid upgrade licenses (`LICENSE_TYPE_GRIDLINE`, `LICENSE_TYPE_4K120P`, `LICENSE_TYPE_AUTHENTICITY`, Volume Photography B2B/B2C, MPEG HD, or any other `LICENSE_TYPE_*` gate).
4. **Zero Personal Data or Secrets:**
   - Never commit local user paths (`C:\Users\...`, `/Users/...`), machine identifiers, camera serial numbers, API tokens, or private scratch paths.
5. **Honest Technical Rigor:**
   - Clearly distinguish hardware-proven capabilities, software/QEMU-verified prototypes, and binary No-Gos / silicon ceilings. Never fabricate benchmark numbers or claim hardware proof without reproducible verification.

---

## Local Verification Checklist Before Opening a PR

Run all applicable in-repo checks before submitting your Pull Request:

```bash
# Studio Hub unit, HTTP/SSE API, conflict-guard & 0-leak audit
python3 -B apps/studio_hub/test_studio_hub.py

# GitHub Pages static site structural & 0-leak verification
python3 -B docs/site/verify_site.py

# Desktop & Bridge test suites (when touching apps/desktop or apps/bridge)
python3 -B -m unittest discover -s apps/desktop -p "test_*.py"
python3 -B -m unittest discover -s apps/bridge -p "test_*.py"
```

When modifying freestanding C code under `tools/src/` or host tests under `tools/tests/`, compile with strict warnings (`-O2 -Wall -Wextra -Werror`) and verify all host unit tests pass with zero warnings.

---

## Pull Request Process

1. Fork `ira-koze/project-a7cii` and create a focused feature or fix branch.
2. Keep commits clean, atomic, and free of unrelated formatting churn.
3. In your PR description, state:
   - What changed and why,
   - Verification performed (offline unit tests, QEMU/CI checks, or silicon validation), and
   - Confirmation that the PR contains **0 Sony binaries**, **0 NAND/NVRAM writes**, and **0 `LICENSE_TYPE_*` touches**.
4. Wait for `@ira-koze` CODEOWNER review and address all review comments.

---

## License & Disclaimer

By submitting a Pull Request, you confirm that your contribution is your original clean-room work and agree to license it under the repository's [MIT License](LICENSE). All tools and research are provided **"AS IS"**; using any tool in this repository is entirely the user's own choice and risk, and neither the author nor contributors are responsible for what happens to any camera, lens, SD card, footage, or warranty.
