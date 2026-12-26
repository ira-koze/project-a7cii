# Contributing to Project a7C II

A clearer setup step, a reproducible bug report or a small test can all help. For a support question, start with [Get help](SUPPORT.md). Send [safety or security concerns](SECURITY.md#report-a-security-or-safety-issue) privately.

## Where to work

| Area | Start with |
| --- | --- |
| Guides and examples | [Documentation index](docs/README.md) |
| Project website | [Static site](docs/site/) and [site checks](docs/site/verify_site.py) |
| Desktop and mobile apps | [App directory](apps/README.md) |
| Research and verification | [Tool index](tools/README.md), [roadmap](ROADMAP.md) and [test records](docs/FEATURE_TEST_PIPELINE.md) |

## Before opening a pull request

1. Fork the repo and create a focused branch from `main`. Keep formatting changes separate from behavior changes.
2. Explain the problem, the change and how you verified it. For interface changes, include a screenshot with private details removed. For docs, test the links and read the rendered page on a narrow screen.
3. Run the relevant checks below. Identify anything you could not run. A simulated test and a physical camera test establish different things.
4. Open a pull request against `main`. External changes need approval from [@ira-koze](https://github.com/ira-koze) under [CODEOWNERS](.github/CODEOWNERS). Address feedback and resolve review conversations before merging.

## Rules for every change

- **Keep Sony assets out of Git.** Never commit `BODYDATA.DAT`, decrypted files, keys, camera backups, firmware-derived headers (`expected_*.h`, `*_pool.h`), extracted tables or compiled artifacts such as `.so`, `.bin`, `.exe`, `.dll`, `.o` and `.pyc`. Each user supplies their own original update locally.
- **Keep runtime work temporary.** No new writes to NAND, `/usr/data`, persistent firmware partitions or camera NVRAM. Removing the battery for 10–15 seconds must clear temporary code. [What persists](SECURITY.md#what-changes-on-the-camera)
- **Leave commercial licenses alone.** Never modify, bypass or publish workarounds for Sony’s `LICENSE_TYPE_*` gates, including paid recording modes, grid lines, authenticity, volume photography and MPEG HD.
- **Protect private data.** Remove personal paths, machine identifiers, serial numbers, tokens, QR codes and sensitive log output.
- **Match claims to evidence.** Record the exact model, firmware, mode and test method. Separate camera tests, software tests and experiments. Preserve negative results and limits.

## Local checks

From the repository root, run the commands for the parts you changed. On Windows, use `python` in place of `python3`.

```sh
# Documentation and the public website
python3 -B scripts/check_docs.py
python3 -B docs/site/verify_site.py

# Studio Hub
python3 -B apps/studio_hub/test_studio_hub.py

# Classic desktop and network bridge
python3 -B -m unittest discover -s apps/desktop -p "test_*.py"
python3 -B -m unittest discover -s apps/bridge -p "test_*.py"
```

For C changes under `tools/src/` or `tools/tests/`, compile the relevant host tests with `-O2 -Wall -Wextra -Werror` and run them with no warnings. See [the CI workflow](.github/workflows/ci-verify.yml) for the full test matrix.

By submitting a pull request, you confirm the work is your own clean-room contribution and agree to license it under [GPL-3.0](LICENSE). The software is provided as is and used at your own risk. [Safety policy](SECURITY.md) · [Third-party notices](NOTICE.md)
