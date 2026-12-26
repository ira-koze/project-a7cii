# Notice, Third-Party Licenses & Attribution

**Project a7C II** (`ira-koze/project-a7cii`) is licensed under the **GNU General Public License v3.0 (`GPL-3.0-only`)** — see [LICENSE](LICENSE).

## Preserved Upstream MIT Notice (Original Research Foundation)

Early portions of this repository's research structure and tooling were derived from MIT-licensed work by Léo Genot (`leogenot/sony-a7m4-custom-firmware-open-gate` / `sony-a7iv-feature-research`). Under the MIT License, that material is incorporated into this `GPL-3.0-only` repository with its original copyright and permission notice preserved verbatim below:

```text
MIT License

Copyright (c) 2026 Léo Genot
Copyright (c) 2026 Sony a7C II Feature Research Contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Upstream GPL-3.0 Attribution (`pilot-ap/`)

The optional, strictly AP-only SD-card bootstrap package in [`pilot-ap/`](pilot-ap/) incorporates and builds on:

- **[Himpq/Pilot](https://github.com/Himpq/Pilot)** (`GPL-3.0-only`, pinned at commit `368e58e4ee40cd9ccf9d71c1a62e155584a5391d`) and research from **[Himpq/FireHydrant](https://github.com/Himpq/FireHydrant)**.
- **[UzLung1435/Pilot-a7c2](https://github.com/UzLung1435/Pilot-a7c2)** (`GPL-3.0-only`, reference commit `92149058d4912440ec187bb00dd6d76e81c49965`) for ILCE-7CM2 Ver. 2.01 AP/SD cold-boot findings (CP NAND flashing is strictly excluded).

## Community research credits

- [**ArcaneLantern (`ArcaneLantern/a7cii-open-gate-test`)**](https://github.com/ArcaneLantern/a7cii-open-gate-test) — Foundational a7C II RAM-only Open Gate architecture, one-session USB Jiritsu loader design, sensor/DMM/scaler groundwork, and De-Squeeze architecture.
- [**Léo Genot (`leogenot/sony-a7m4-custom-firmware-open-gate`)**](https://github.com/leogenot/sony-a7m4-custom-firmware-open-gate) & [**`sony-a7iv-feature-research`**](https://github.com/leogenot/sony-a7iv-feature-research) — Pioneering Sony 3:2 Open Gate research, ELF/BKID analysis methodology, MIT-licensed research template, and documentation clarity.
- [**QAQLeonard (`QAQLeonard/a7c2-tools`)**](https://github.com/QAQLeonard/a7c2-tools) — Custom Film Rolls and Creative Look color-table research on the a7C II platform inspiring our Photo==Movie photochemical color engine.
- [**chocotan (`chocotan/a7c2-qemu`)**](https://github.com/chocotan/a7c2-qemu) — Full-system Sony ILCE-7CM2 QEMU emulation research and Ver. `2.01` asset pinning powering our Layer 2 verification readiness.
- [**Himpq (`Himpq/Pilot`)**](https://github.com/Himpq/Pilot) & [**UzLung1435 (`UzLung1435/Pilot-a7c2`)**](https://github.com/UzLung1435/Pilot-a7c2) (`GPL-3.0`) — Modular Sony AP/SD bootstrap architecture (`368e58e4ee40`) and ILCE-7CM2 Ver. `2.01` AP startup map & cold-boot SD findings powering the optional AP-only `pilot-ap/` tier.
- [**xyzhangxin (`xyzhangxin/sony-a6700-powerful`)**](https://github.com/xyzhangxin/sony-a6700-powerful) (`GPL-3.0`) — Modern BIONZ XR reverse-engineering research and cross-body feature discoveries across Sony's latest mirrorless cameras.
- [**David Buchanan (`DavidBuchanan314/ILCE-7M4-RE`)**](https://github.com/DavidBuchanan314/ILCE-7M4-RE) & [**`fwtool.py`**](https://github.com/DavidBuchanan314/fwtool.py/tree/a7iv) — BIONZ XR low-level reverse engineering, recovery research, and modern Sony firmware extraction tooling.
- [**ma1co & Contributors (`ma1co/Sony-PMCA-RE`)**](https://github.com/ma1co/Sony-PMCA-RE) — Foundational Sony camera reverse-engineering ecosystem, USB Service Mode transport, Jiritsu tooling, and `fwtool.py`.
- [**solo-south / `a7c2unlocked`**](https://a7c2unlocked.com) — Community inspiration and shared exploration of what the Sony a7C II platform is capable of achieving.
- [**soralis0912 (`soralis0912/sony-a7cii-feature-research`)**](https://github.com/soralis0912/sony-a7cii-feature-research) — Initial ILCE-7CM2 Ver. `2.01` `PRODUCT_MODEL_PP` confirmation, BKID extraction, and `CXD90057_k8` `fwtool.py` support.

## Website and documentation

The project’s [website credits](https://ira-koze.github.io/project-a7cii/#credits) list the image sources. The documentation covers use a cropped and color-graded version of [the ridge photograph](https://images.unsplash.com/photo-1469474968028-56623f02e42e) under the [Unsplash License](https://unsplash.com/license). The mountain image illustrates framing. The camera screens are rendered by project code.

Geist is copyright the Geist Project Authors and distributed under the [SIL Open Font License](docs/site/assets/geist-license.txt).
