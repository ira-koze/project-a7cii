#!/usr/bin/env python3
"""Check local navigation and feature labels in the user-facing GitHub guides.

Run from any directory with Python 3.10+. Uses no network, camera or workspace.
"""

from __future__ import annotations

import json
import re
import sys
import unicodedata
from functools import lru_cache
from html import unescape
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
GUIDES = (
    "README.md", "README_EN.md", "SUPPORT.md", "CONTRIBUTING.md", "SECURITY.md",
    "NOTICE.md", "ROADMAP.md", "apps/README.md", "apps/studio_hub/README.md",
    "apps/bridge/README.md", "apps/desktop/README.md", "apps/android/README.md",
    "apps/android-bt-mic/README.md", "apps/ios-companion/README.md",
    "tools/README.md", "luts/README.md", "docs/README.md", "docs/BUILD.md",
    "docs/FEATURES.md", "docs/FIELD_GUIDE.md", "docs/SETUP.md", "docs/RESEARCH.md",
    "docs/CROSS_PLATFORM_APPS.md", "docs/TROUBLESHOOTING_AND_PERSISTENCE.md",
    "docs/PERSISTENCE_REFERENCE.md", "docs/FEATURE_TEST_PIPELINE.md",
)
SITE = "https://ira-koze.github.io/project-a7cii/"
LINK = re.compile(r'''\]\(([^)\s]+)(?:\s+["'][^)]*["'])?\)|\b(?:href|src|srcset)=["']([^'"]+)["']''')


@lru_cache(maxsize=None)
def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def prose(text: str):
    """Ignore fenced shell examples. Preserve source line numbers for diagnostics."""
    fence = ""
    for number, line in enumerate(text.splitlines(), 1):
        marker = re.match(r"^\s*([\x60]{3,}|~{3,})", line)
        if marker and (not fence or marker[1].startswith(fence)):
            fence = "" if fence else marker[1]
        elif not fence:
            yield number, line
    if fence:
        raise ValueError("unclosed fenced code block")


@lru_cache(maxsize=None)
def anchors(path: Path) -> set[str]:
    ids = set(re.findall(r'\b(?:id|name)="([^"]+)"', read(path)))
    for _, line in prose(read(path)):
        match = re.match(r"^#{1,6}\s+(.+?)\s*$", line)
        if not match:
            continue
        title = unescape(re.sub(r"<[^>]+>|\*{1,2}", "", match[1])).lower()
        slug = "".join(c for c in title if c in " _-" or unicodedata.category(c)[0] in "LMN")
        ids.add(slug.replace(" ", "-"))
    return ids


def check_link(source: Path, raw: str, site_ids: set[str]) -> str | None:
    url = urlsplit(unescape(raw))
    fragment = unquote(url.fragment)
    if raw.startswith(SITE) and url.path == "/project-a7cii/":
        if fragment and fragment not in site_ids:
            return "missing website section"
        return None
    if url.scheme in ("https", "http", "mailto"):
        return None
    if url.scheme or url.netloc or url.path.startswith("/"):
        return "expected a repository-relative link or web URL"
    path = source.parent / unquote(url.path) if url.path else source
    target = path.resolve()
    if not target.is_relative_to(ROOT) or not target.exists():
        return "missing local destination"
    # A link that happens to work on Windows can still fail on GitHub.
    current = source.parent
    for part in Path(unquote(url.path)).parts:
        if part != ".." and part not in {p.name for p in current.iterdir()}:
            return "filename case differs from checkout"
        current = (current / part).resolve()
    if target.is_dir():
        target /= "README.md"
    if fragment and target.suffix.lower() == ".md":
        if not target.exists() or fragment not in anchors(target):
            return "missing Markdown heading"
    return None


def main() -> int:
    site = ROOT / "docs/site"
    ids = set(re.findall(r'\bid="([^"]+)"', read(site / "index.html")))
    problems = []
    count = 0
    for name in GUIDES:
        src = ROOT / name
        if not src.is_file():
            problems.append(f"Missing guide: {name}")
            continue
        try:
            depth = 0
            for line_number, line in prose(read(src)):
                depth += line.count("<details>") - line.count("</details>")
                if depth < 0:
                    raise ValueError(f"unexpected </details> at line {line_number}")
                for match in LINK.finditer(line):
                    link = match[1] or match[2]
                    count += 1
                    error = check_link(src, link, ids)
                    if error:
                        problems.append(f"{name}:{line_number}: {error}: {link}")
            if depth:
                problems.append(f"{name}: unbalanced details sections")
        except ValueError as error:
            problems.append(f"{name}: {error}")

    features = json.loads(read(site / "capabilities.json"))["capabilities"]
    catalog = read(ROOT / "docs/FEATURES.md")
    for feature in features:
        link = f"[{feature['title']}]({SITE}#feature-{feature['id']}) | {feature['badge']} |"
        if catalog.count(link) != 1:
            problems.append(f"Missing, repeated or stale feature entry: {feature['id']}")
    index = read(ROOT / "docs/RESEARCH.md")
    for report in sorted((ROOT / "docs").glob("WAVE*.md")):
        if f"]({report.name})" not in index:
            problems.append(f"Unlisted research note: {report.name}")
    for lut in sorted((ROOT / "luts").glob("*.cube")):
        if f"]({lut.name})" not in read(ROOT / "luts/README.md"):
            problems.append(f"Unlisted LUT: {lut.name}")

    print(f"Checked {len(GUIDES)} guides, {count} links and {len(features)} features.")
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    print("All guide checks passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
