# Safety and security

**Project a7C II is independent of Sony.** Sony does not sponsor, endorse or support it. The software is experimental and provided as is. Using it is your choice and at your own risk. The author and contributors are not responsible for damage to cameras, lenses, cards or accessories, lost recordings, overheating, data loss or warranty problems.

[Setup checklist](docs/SETUP.md) · [Recovery](docs/TROUBLESHOOTING_AND_PERSISTENCE.md) · [Report an issue privately](#report-a-security-or-safety-issue)

## Before connecting

- Confirm **Sony a7C II (ILCE-7CM2)** and **official firmware 2.01**. Other models and versions are outside the supported scope.
- Supply your own [original Sony update file](docs/SETUP.md#what-you-need). Keep it local. Stop if a size or checksum check fails.
- Back up the card, charge the battery and **verify offline** before connecting. A successful simulation cannot confirm actual camera performance.
- Test the exact mode and card you intend to use before relying on the footage. Do not interrupt a write or record after a partial installation.

## What changes on the camera

| Action | What persists |
| --- | --- |
| Standard USB session | Studio Hub loads code into volatile memory. The default workflow leaves the installed firmware in place. Sleep or a power switch can retain or restore tools. |
| Removing the battery for 10–15 seconds | Clears the temporary code once the camera has powered down. It does **not** reset saved menu choices, delete card files or undo an optional startup modification. |
| Saving settings or a profile | Sony can save preferences such as Log Shooting. Files, recordings and exported profiles on the card remain. Auto-Restore can load a profile on reconnect. |
| Optional Pilot startup method | **Changes internal storage.** A failed write can prevent startup or USB recovery and require hardware repair. It is separate from Studio Hub setup. |

If the camera responds, stop recording and wait for card activity to finish before powering off. If you used Cine EI, select **Log Shooting → Off** or **Flexible ISO** before shooting without the tools. Follow the [recovery guide](docs/TROUBLESHOOTING_AND_PERSISTENCE.md) if anything looks wrong.

## Local apps and privacy

Studio Hub and the bridge listen on the local computer by default. Studio Hub checks the session token and origin for sensitive requests. Enabling the bridge’s LAN mode makes it reachable from other devices. Use a trusted private network. Keep pairing codes, tokens, QR links and logs private. Never forward the bridge port to the internet.

## Report a security or safety issue

If a bug could change persistent storage, expose private information, run an unintended command or cause unsafe camera behavior, **stop testing**. Do not post the details in a public issue.

1. Contact the maintainer [@ira-koze](https://github.com/ira-koze) privately. If you have no private channel, ask for a contact method without including the issue details.
2. Include the affected component, version, expected behavior and what you observed. Describe a safe offline reproduction if one exists. Do not repeat a dangerous action to collect evidence.
3. Remove names, serial numbers, paths, passwords, pairing links and tokens. Never attach Sony files, keys, dumps or camera backups.

For ordinary setup or usability questions, see [Support](SUPPORT.md).

## Contribution boundaries

Keep runtime contributions to the temporary workflow in RAM. Do not add writes to internal flash, firmware partitions, `/usr/data` or NVRAM. Never include proprietary firmware, derived headers or tables, compiled payloads, decryption keys, personal data or device backups.

Paid Sony features and license checks (`LICENSE_TYPE_*`) are outside the project’s scope. This includes custom grid lines, licensed recording modes, authenticity features, volume photography and MPEG HD. Do not add code or instructions to bypass these checks.

[Contribution rules and tests](CONTRIBUTING.md) · [License](LICENSE) · [Third-party notices](NOTICE.md)
