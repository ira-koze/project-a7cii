[Project a7C II](../README.md) / [Guides](README.md)

# Run from source

Use this path if you are developing Studio Hub or need a local checkout. For a packaged desktop app, follow [Set up Studio Hub](SETUP.md).

## Open Studio Hub

Install Git and Python 3.10 or newer. Run these commands from the folder where you want the checkout. On Windows, substitute `python` for `python3`.

```sh
git clone https://github.com/ira-koze/project-a7cii.git
cd project-a7cii
python3 -B apps/studio_hub/launcher.py --browser
```

The local interface uses the Python standard library. The first workspace build has additional dependencies. Run the launcher as your regular user and keep the terminal open. Use **Ctrl+C** in the terminal to stop it.

[Studio Hub options and packaging](../apps/studio_hub/README.md) · [Supported devices](CROSS_PLATFORM_APPS.md)

## Check the workspace

Keep USB disconnected. Run this from the repository root to see what is available for the flagship profile.

```sh
python3 -B tools/setup_workspace.py --check --profile flagship
```

A new checkout does not include the Sony update, generated tables or locally built modules. A missing-file report is expected until you [prepare the workspace](SETUP.md#2-build-the-workspace). Only proceed with the original update for the supported model and version.

<details>
<summary>Build profiles and local paths</summary>

| Profile | Scope |
| --- | --- |
| `shutter-only` | Small build for a limited workspace check |
| `menus-only` | Cinema Lab menu tools |
| `flagship` | Main video and stills presets |
| `all` | Full catalog, including optional tools used by Studio Hub |

Run `python3 -B tools/setup_workspace.py --help` to list the options for your version. Tool counts and run times change with the release and profile. Use the current diagnostic report to check completeness.

- `A7CII_MOD_ROOT` sets the shared workspace root.
- `A7CII_UPSTREAM_DIR` selects an existing upstream checkout.
- `A7CII_UNPACKED_DIR` selects an existing local workspace for the matching update.

With the pinned reference compiler (`ziglang 0.17.1`), all `422/422` compiled helpers match upstream `CUSTOM_PINS` bit-for-bit across Windows x64, macOS Apple silicon (`arm64`), and Linux x64 — so `--strict-pins` passes out of the box without `--allow-local-builds`.

Keep `.venv/`, `unpacked_201/`, `a7cii-open-gate-test/`, `.fwtool_a7iv/`, `.build_work/`, local pin files, generated helpers and the original update out of version control.

</details>

## Verify changes without a camera

Run the [relevant checks](../CONTRIBUTING.md#local-checks) for your edits. To validate a prepared preset, use **Verify Offline** in Quick Install and inspect the result in Doctor. A successful self-test covers the simulated session. Physical camera behavior needs separate evidence.

[Tool directory](../tools/README.md) · [v43 command reference](https://github.com/ira-koze/project-a7cii/blob/9aefeb26346a92a16f513292c3b06c8fef1e95fa/README.md#fresh-clone-cli-build--quick-start-power-users) · [Safety boundaries](../SECURITY.md)
