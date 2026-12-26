[Project a7C II](../README.md) / [Guides](../docs/README.md)

# Developer tools

If you want to use the camera tools, start with [Studio Hub](../apps/studio_hub/). This directory contains the source, workspace utilities and verification tools.

## Find a tool

| Task | Start here |
| --- | --- |
| Check the build environment | [Workspace guide](../docs/BUILD.md) · [Setup script](setup_workspace.py) |
| Inspect session planning | [Suite source](apply_a7cii_suite.py) · [App model](../apps/studio_hub/hub_model.py) |
| Review the browser interface | [WebUSB loader](webusb_loader/) |
| Work with images and footage | [LUTs](../luts/README.md) · [Post Bridge](../apps/studio_hub/) |
| Find implementation and tests | [C and assembly sources](src/) · [Builders](builders/) · [Host tests](tests/) |
| Check a reported issue | [Troubleshooting](../docs/TROUBLESHOOTING_AND_PERSISTENCE.md) · [Verification guide](../docs/FEATURE_TEST_PIPELINE.md) |

## Run offline checks

Run tests from the repository root. The website check below needs Python and Node.js. The Studio Hub tests use a simulated camera.

```sh
python3 -B docs/site/verify_site.py
python3 -B apps/studio_hub/test_studio_hub.py
```

The [CI workflow](../.github/workflows/ci-verify.yml) lists individual host suites and their compiler flags. For C work, use `-O2 -Wall -Wextra -Werror`. Keep generated binaries outside the repository.

<details>
<summary>What different test results establish</summary>

- A **host test** checks a component on a development computer.
- An **emulator test** checks code in a simulated environment. Hardware behavior still requires confirmation.
- A **camera test** applies only to the recorded model, firmware and settings. Include the mode and test conditions in any report.

[Emulation notes](qemu_smoke/) · [Hardware limits](../docs/HONEST_NO_GOS_AND_LIMITS.md)

</details>

**Keep local data local.** The [contribution rules](../CONTRIBUTING.md) exclude firmware, derived files, backups, keys, personal paths and camera identifiers. For security or safety concerns, use the [private reporting guidance](../SECURITY.md#report-a-security-or-safety-issue).
