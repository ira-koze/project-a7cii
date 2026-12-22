# Security & Clean-Room Policy

## Disclaimer — Use At Your Own Risk

**Project a7C II** (`ira-koze/project-a7cii`) is an independent, unofficial open-source research project and is **not affiliated with, endorsed by, or supported by Sony Corporation**. Using any tool, script, application, or runtime modification in this repository is **entirely your own choice and strictly at your own risk**. The author and contributors are **not responsible or liable for anything that happens to your camera, lens, SD card, footage, accessories, data, or warranty**.

---

## Supported Hardware & Target Boundary

| Parameter | Scope |
| --- | --- |
| **Target Camera** | Sony ILCE-7CM2 (a7C II) |
| **Target Firmware** | Official Sony Ver. `2.01` (`BODYDATA.DAT` SHA-256 `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31`) |
| **Execution Boundary** | 100% volatile LPDDR4 RAM via USB Service Mode (`0` NAND flash writes, `0` `/usr/data` writes, `0` NVRAM writes) |
| **Desktop / Bridge Network Boundary** | Loopback-only (`127.0.0.1`) by default with per-session CSRF tokens and strict `Origin` validation |

---

## Clean-Room & Legal Boundaries (Zero-Tolerance Rules)

1. **Zero Proprietary Sony Assets:** This repository must never contain Sony firmware images (`BODYDATA.DAT`), decrypted binaries, decryption keys, compiled `.so`/`.bin`/`.exe`/`.dll`/`.o` blobs, firmware-derived lookup tables (`expected_*.h`, `*_pool.h`), camera backups, or personal serial numbers.
2. **Zero Paid Sony Commercial License Bypasses (`0` `LICENSE_TYPE_*`):** All commercial paid Sony upgrade licenses — including Custom Grid Line (`LICENSE_TYPE_GRIDLINE`), paid 4K 120p (`LICENSE_TYPE_4K120P`), Authenticity/C2PA (`LICENSE_TYPE_AUTHENTICITY`), Volume Photography B2B/B2C, and MPEG HD — are strictly out of scope and prohibited across all code, docs, issues, and pull requests.
3. **Zero Persistent Flash / NVRAM Mutations:** All runtime payloads must execute strictly in volatile RAM so that removing the battery for 10–15 seconds restores stock executable camera memory.

---

## Reporting a Vulnerability or Safety Issue

If you discover:
- a safety bug that could risk persistent NVRAM/flash mutation or unintended camera behavior,
- a local privilege-escalation, CSRF, command-injection, or network exposure bug in `apps/studio_hub/`, `apps/bridge/`, or any companion app, or
- an accidental leak of proprietary assets, credentials, or personal data in the repository,

please **do not** open a public issue containing exploit payloads, proprietary binaries, or sensitive dumps. Instead:

1. Open a private **GitHub Security Advisory** under **Security -> Advisories -> Report a vulnerability** on `https://github.com/ira-koze/project-a7cii`, or contact `@ira-koze` privately with reproduction steps and affected file paths.
2. Include the affected component, exact steps to reproduce (offline/simulated where possible), and proposed mitigation.
3. Maintainer triage aims to acknowledge reports promptly and publish verified fixes cleanly on `main`.
