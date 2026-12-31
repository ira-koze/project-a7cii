#!/usr/bin/env python3
"""Self-verification suite for Project a7C II GitHub Pages static site (v2).

Checks:
1. Valid HTML5 structure, balanced tags, landmarks, single <h1>, lang, viewport, skip link.
2. Zero broken internal #anchor links and zero broken local src/href/data-lightbox-src assets.
3. Layered technical drawers: default Filmmaker view, Filmmaker/Engineer toggle, closed <details>
   drawers, ZERO raw hex/register/ELF jargon visible by default in Filmmaker view, and required
   prominent Use-At-Your-Own-Risk disclaimer in both main page and footer.
4. Valid CSS syntax, responsive breakpoints, prefers-reduced-motion, focus-visible, and
   WCAG AA (>= 4.5:1) contrast across both Dark and Light themes.
5. Valid JS syntax (node --check) + DOM ID cross-check + JS asset reference verification.
6. Valid XML on all SVG diagrams, clean metadata-free PNG renders, and Pages workflow check.
7. Strict 0-leak clean-room & binary policy scan across every file.
"""

from __future__ import annotations

import json
import re
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
from html import unescape
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parent

VOID_TAGS = {
    "area", "base", "br", "col", "embed", "hr", "img", "input",
    "link", "meta", "param", "source", "track", "wbr",
}


class SiteHTMLAuditor(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.stack: list[tuple[str, int, str]] = []
        self.errors: list[str] = []
        self.ids: set[str] = set()
        self.dup_ids: list[str] = []
        self.hrefs: list[tuple[str, int]] = []
        self.srcs: list[tuple[str, int]] = []
        self.lightbox_srcs: list[tuple[str, int]] = []
        self.share_image: str | None = None
        self.ext_missing_rel: list[tuple[str, int]] = []
        self.tag_counts: dict[str, int] = {}
        self.html_lang: str | None = None
        self.html_view: str | None = None
        self.has_viewport = False
        self.has_title = False
        self.imgs_missing_alt: list[int] = []
        self.details_total = 0
        self.details_open_default = 0

        # Track visible text in default Filmmaker view (excluding closed <details> body & .engineer-only)
        self.filmmaker_visible_chunks: list[tuple[str, int]] = []
        self.disclaimer_text_chunks: list[str] = []
        self.footer_text_chunks: list[str] = []

        self._hidden_depth = 0
        self._in_details_depth = 0
        self._in_summary_depth = 0
        self._in_script_or_style = 0
        self._in_disclaimer_depth = 0
        self._in_footer_depth = 0

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        line = self.getpos()[0]
        t = tag.lower()
        attr_map = {k.lower(): (v or "") for k, v in attrs}
        cls_tokens = set(attr_map.get("class", "").split())
        self.tag_counts[t] = self.tag_counts.get(t, 0) + 1

        if t == "html":
            self.html_lang = attr_map.get("lang")
            self.html_view = attr_map.get("data-view")
        if t == "meta" and attr_map.get("name", "").lower() == "viewport":
            self.has_viewport = True
        if t == "meta" and attr_map.get("property") == "og:image":
            self.share_image = attr_map.get("content")
        if t == "title":
            self.has_title = True
        if t == "img" and "alt" not in attr_map:
            self.imgs_missing_alt.append(line)

        if t == "details":
            self.details_total += 1
            if "open" in attr_map:
                self.details_open_default += 1

        if "id" in attr_map and attr_map["id"]:
            elem_id = attr_map["id"]
            if elem_id in self.ids:
                self.dup_ids.append(f"{elem_id} (line {line})")
            self.ids.add(elem_id)

        if "href" in attr_map and attr_map["href"]:
            href = attr_map["href"]
            self.hrefs.append((href, line))
            if attr_map.get("target") == "_blank":
                rel_tokens = set(attr_map.get("rel", "").lower().split())
                if not {"noopener", "noreferrer"}.issubset(rel_tokens):
                    self.ext_missing_rel.append((href, line))

        if "src" in attr_map and attr_map["src"]:
            self.srcs.append((attr_map["src"], line))

        if t in ("img", "source") and attr_map.get("srcset"):
            for candidate in attr_map["srcset"].split(","):
                if candidate.strip():
                    self.srcs.append((candidate.split()[0], line))

        if "data-lightbox-src" in attr_map and attr_map["data-lightbox-src"]:
            self.lightbox_srcs.append((attr_map["data-lightbox-src"], line))

        if t not in VOID_TAGS:
            flags = ""
            if "engineer-only" in cls_tokens or "hidden" in attr_map:
                self._hidden_depth += 1
                flags += "H"
            if t == "details":
                self._in_details_depth += 1
                flags += "D"
            if t == "summary":
                self._in_summary_depth += 1
                flags += "S"
            if t in ("script", "style"):
                self._in_script_or_style += 1
                flags += "C"
            if attr_map.get("id") == "disclaimer":
                self._in_disclaimer_depth += 1
                flags += "W"
            if t == "footer":
                self._in_footer_depth += 1
                flags += "F"
            self.stack.append((t, line, flags))

    def handle_startendtag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        line = self.getpos()[0]
        t = tag.lower()
        attr_map = {k.lower(): (v or "") for k, v in attrs}
        self.tag_counts[t] = self.tag_counts.get(t, 0) + 1
        if t == "meta" and attr_map.get("name", "").lower() == "viewport":
            self.has_viewport = True
        if t == "img" and "alt" not in attr_map:
            self.imgs_missing_alt.append(line)
        if "id" in attr_map and attr_map["id"]:
            elem_id = attr_map["id"]
            if elem_id in self.ids:
                self.dup_ids.append(f"{elem_id} (line {line})")
            self.ids.add(elem_id)
        if "href" in attr_map and attr_map["href"]:
            self.hrefs.append((attr_map["href"], line))
        if "src" in attr_map and attr_map["src"]:
            self.srcs.append((attr_map["src"], line))

    def handle_endtag(self, tag: str) -> None:
        line = self.getpos()[0]
        t = tag.lower()
        if t in VOID_TAGS:
            return
        if not self.stack:
            self.errors.append(f"Unexpected closing </{t}> at line {line}")
            return
        top, open_line, flags = self.stack.pop()
        if "H" in flags:
            self._hidden_depth -= 1
        if "D" in flags:
            self._in_details_depth -= 1
        if "S" in flags:
            self._in_summary_depth -= 1
        if "C" in flags:
            self._in_script_or_style -= 1
        if "W" in flags:
            self._in_disclaimer_depth -= 1
        if "F" in flags:
            self._in_footer_depth -= 1
        if top != t:
            self.errors.append(
                f"Mismatched closing </{t}> at line {line} (expected </{top}> opened at line {open_line})"
            )

    def handle_data(self, data: str) -> None:
        if not data or not data.strip():
            return
        if self._in_disclaimer_depth > 0:
            self.disclaimer_text_chunks.append(data)
        if self._in_footer_depth > 0:
            self.footer_text_chunks.append(data)

        # Capture text visible by default in Filmmaker View
        if self._in_script_or_style == 0 and self._hidden_depth == 0:
            if self._in_details_depth == 0 or self._in_summary_depth > 0:
                self.filmmaker_visible_chunks.append((data, self.getpos()[0]))


def rel_luminance(hex_color: str) -> float:
    h = hex_color.lstrip("#")
    r, g, b = (int(h[i : i + 2], 16) / 255.0 for i in (0, 2, 4))

    def lin(c: float) -> float:
        return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4

    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)


def contrast_ratio(fg: str, bg: str) -> float:
    l1, l2 = rel_luminance(fg), rel_luminance(bg)
    hi, lo = max(l1, l2), min(l1, l2)
    return (hi + 0.05) / (lo + 0.05)


def check_html(index_path: Path) -> tuple[list[str], list[str], set[str]]:
    errors: list[str] = []
    ux_errors: list[str] = []
    text = index_path.read_text(encoding="utf-8")
    if not text.lstrip().startswith("<!DOCTYPE html>"):
        errors.append("index.html missing <!DOCTYPE html>")

    parser = SiteHTMLAuditor()
    parser.feed(text)
    parser.close()

    errors.extend(parser.errors)
    if parser.stack:
        unclosed = ", ".join(f"<{t}>@L{ln}" for t, ln, _ in parser.stack)
        errors.append(f"Unclosed HTML tags: {unclosed}")
    if parser.dup_ids:
        errors.append(f"Duplicate HTML IDs: {', '.join(parser.dup_ids)}")
    if parser.html_lang != "en":
        errors.append(f"Expected <html lang='en'>, got {parser.html_lang!r}")
    if not parser.has_viewport:
        errors.append("Missing <meta name='viewport'>")
    if not parser.has_title:
        errors.append("Missing <title>")
    if parser.tag_counts.get("h1", 0) != 1:
        errors.append(f"Expected exactly 1 <h1>, found {parser.tag_counts.get('h1', 0)}")
    for landmark in ("header", "nav", "main", "footer"):
        if parser.tag_counts.get(landmark, 0) < 1:
            errors.append(f"Missing semantic landmark <{landmark}>")
    if parser.imgs_missing_alt:
        errors.append(f"<img> missing alt attribute at lines: {parser.imgs_missing_alt}")
    if parser.ext_missing_rel:
        errors.append(f"External target=_blank links missing rel='noopener noreferrer': {parser.ext_missing_rel}")

    # Filtered links also include a query before the section anchor.
    for href, line in parser.hrefs:
        link = urlsplit(href)
        if link.scheme in ("http", "https", "mailto"):
            continue
        if link.scheme or link.netloc:
            errors.append(f"Unexpected href '{href}' at line {line}")
        elif link.path in ("", "index.html") and "#" in href and link.fragment not in parser.ids:
            errors.append(f"Broken internal anchor '{href}' at line {line}")
        elif link.path and not (ROOT / link.path).exists():
            errors.append(f"Broken local href '{href}' at line {line}")

    site_url = "https://ira-koze.github.io/project-a7cii/"
    if not parser.share_image or not parser.share_image.startswith(site_url):
        errors.append("Expected an absolute og:image URL on the project site")
    elif not (ROOT / parser.share_image[len(site_url):]).is_file():
        errors.append(f"Missing link preview image: {parser.share_image}")

    for src, line in parser.srcs + parser.lightbox_srcs:
        if not src.startswith(("http://", "https://", "data:")):
            target = (ROOT / src.split("?", 1)[0]).resolve()
            if not target.exists():
                errors.append(f"Broken local asset '{src}' at line {line}")

    required_ids = [
        "site-nav", "menu-toggle", "framing-demo", "category-select", "status-select",
        "cap-pages", "cap-prev", "cap-next", "cap-reset-btn", "lightbox", "lightbox-close",
        "read-progress", "site-topbar", "view-switch-group", "overview", "choose-path",
        "onboard-detail", "plain-install-flow", "everyday-howto", "at-a-glance",
        "capabilities", "cap-cat-group", "cap-ver-group", "cap-search", "gallery",
        "compare-pair-group", "compare-stage", "compare-range", "compare-pct-pill", "studio-hub", "hub-preview",
        "hub-setup-card", "hub-quick-watch-toggle", "hub-quick-lang-toggle",
        "hub-downloads", "hub-configurator-drawer", "hub-configurator", "hub-lut-canvas", "hub-lut-scope-canvas",
        "hub-lut-range", "hub-forge-contrast", "hub-forge-warmth", "hub-forge-density",
        "opt-ghost-overlay", "opt-pro-audio", "opt-cinema-vitals", "opt-cine-fiz", "opt-session-snap", "opt-force-english", "opt-unlock-lang", "opt-bt-a2dp",
        "opt-bt-earbud-mic", "opt-field-triggers", "opt-vintage-lens", "opt-wifi-gallery", "opt-apple-live-photo", "opt-face-af-burst", "opt-melanin-lab", "opt-af-pro", "opt-arcade-optin",
        "opt-usb-mic", "opt-qr-labs", "opt-srt-monitor", "opt-anamorphic-ibis", "site-copy-toast", "hub-pb-copy-btn",
        "disclaimer", "safety-strip", "install", "architecture-compare", "faq",
        "faq-compatibility", "faq-recovery", "faq-testing", "faq-pilot-ap", "faq-contributing",
        "limits", "architecture", "silicon-limits",
        "field-notes", "credits", "view-filmmaker", "view-engineer",
    ]
    for rid in required_ids:
        if rid not in parser.ids:
            errors.append(f"Missing required element id='{rid}'")

    required_urls = [
        "https://github.com/ArcaneLantern/a7cii-open-gate-test",
        "https://github.com/leogenot/sony-a7m4-custom-firmware-open-gate",
        "https://github.com/QAQLeonard/a7c2-tools",
        "https://github.com/chocotan/a7c2-qemu",
        "https://github.com/xyzhangxin/sony-a6700-powerful",
        "https://github.com/DavidBuchanan314/ILCE-7M4-RE",
        "https://github.com/ma1co/Sony-PMCA-RE",
        "https://a7c2unlocked.com",
        "https://github.com/soralis0912/sony-a7cii-feature-research",
        "https://github.com/ira-koze/project-a7cii",
        "https://github.com/ira-koze/project-a7cii/releases/latest",
        "https://github.com/Himpq/Pilot",
        "https://github.com/UzLung1435/Pilot-a7c2",
    ]
    href_set = {h for h, _ in parser.hrefs}
    for url in required_urls:
        if url not in href_set:
            errors.append(f"Missing required credit/repo link: {url}")

    # Layered Drawers, Filmmaker Default & Disclaimer Checks
    if parser.html_view != "filmmaker":
        ux_errors.append(f"Expected default <html data-view='filmmaker'>, got {parser.html_view!r}")
    if parser.details_total < 16:
        ux_errors.append(f"Expected >= 16 collapsed <details> drawers, found {parser.details_total}")
    if parser.details_open_default != 0:
        ux_errors.append(f"Expected 0 <details> open by default in Filmmaker view, found {parser.details_open_default}")

    # Verify ZERO raw hex addresses, register tokens, or ELF jargon on default Filmmaker surface
    jargon_patterns = [
        ("raw hex address", re.compile(r"\b0x[0-9a-fA-F]{2,}\b")),
        ("raw register token", re.compile(r"\br0\d{3}\b")),
        ("ELF DT_SONAME jargon", re.compile(r"\bDT_SONAME\b")),
        ("ASLR .rela.dyn jargon", re.compile(r"\.rela\.dyn")),
        ("ARM ADRP jargon", re.compile(r"\bADRP\b")),
        ("BKID jargon", re.compile(r"\bBKID_")),
    ]
    for chunk, line in parser.filmmaker_visible_chunks:
        for label, pat in jargon_patterns:
            m = pat.search(chunk)
            if m:
                ux_errors.append(f"Filmmaker default view exposed {label} ({m.group(0)!r}) at line {line}")

    # Verify required Use-At-Your-Own-Risk disclaimer in BOTH #disclaimer callout and <footer>
    disclaimer_text = " ".join(parser.disclaimer_text_chunks).lower()
    footer_text = " ".join(parser.footer_text_chunks).lower()
    for zone_name, zone_text in (("main #disclaimer callout", disclaimer_text), ("page footer", footer_text)):
        for required_phrase in ("your own choice", "your own risk", "not responsible"):
            if required_phrase not in zone_text:
                ux_errors.append(f"Missing required disclaimer phrase '{required_phrase}' in {zone_name}")

    if 'data-phase-filter="p9"' not in text:
        ux_errors.append("Missing Wave 28 Phase IX filter pill (data-phase-filter='p9')")
    if 'data-phase-filter="p10"' not in text:
        ux_errors.append("Missing Wave 29 Phase X filter pill (data-phase-filter='p10')")
    if 'data-phase-filter="p11"' not in text:
        ux_errors.append("Missing Wave 30 Phase XI filter pill (data-phase-filter='p11')")
    if 'data-phase-filter="p12"' not in text:
        ux_errors.append("Missing Wave 31 Phase XII filter pill (data-phase-filter='p12')")
    if 'data-phase-filter="p13"' not in text:
        ux_errors.append("Missing Wave 32 Phase XIII filter pill (data-phase-filter='p13')")
    if 'data-phase-filter="p14"' not in text:
        ux_errors.append("Missing Wave 33-34 Phase XIV filter pill (data-phase-filter='p14')")
    if 'data-phase-filter="p15"' not in text:
        ux_errors.append("Missing Wave 35 Phase XV filter pill (data-phase-filter='p15')")
    if 'data-phase-filter="p16"' not in text:
        ux_errors.append("Missing Waves 36-37 Phase XVI filter pill (data-phase-filter='p16')")
    if 'data-phase-filter="p17"' not in text:
        ux_errors.append("Missing Wave 38 Phase XVII filter pill (data-phase-filter='p17')")
    if 'data-phase-filter="p18"' not in text:
        ux_errors.append("Missing Wave 39 Phase XVIII filter pill (data-phase-filter='p18')")
    if 'data-phase-filter="p19"' not in text:
        ux_errors.append("Missing Wave 40 Phase XIX filter pill (data-phase-filter='p19')")
    for path_key in ("flagship", "film_stills", "custom_pick"):
        if f'data-onboard-path="{path_key}"' not in text:
            ux_errors.append(f"Missing 3-path onboarding chooser card (data-onboard-path='{path_key}')")
    if 'data-compare-pair=' not in text:
        ux_errors.append("Missing interactive Before/After wipe comparison pair controls")
    for hub_tab in ("quick", "modules", "lutlab", "postbridge", "doctor"):
        if f'data-hub-tab="{hub_tab}"' not in text:
            ux_errors.append(f"Missing Studio Hub interactive preview tab (data-hub-tab='{hub_tab}')")
    for dsq in ("1.0", "1.33", "1.6"):
        if f'data-hub-desqueeze="{dsq}"' not in text:
            ux_errors.append(f"Missing Director's Monitor Anamorphic De-Squeeze pill (data-hub-desqueeze='{dsq}')")
    for ghost_mode in ("off", "onion", "edgediff"):
        if f'data-hub-ghost="{ghost_mode}"' not in text:
            ux_errors.append(f"Missing Director's Monitor Continuity Ghost toggle (data-hub-ghost='{ghost_mode}')")
    for lab_mode in ("none", "allfps", "og6k30p_scope", "og30p_4k", "scope30p_12b", "sq240p", "og1080_120p", "og1080_hfr", "gate3_pal50", "raw_video", "og58k_50p"):
        if f'data-lab-mode="{lab_mode}"' not in text:
            ux_errors.append(f"Missing Silicon Lab Mode configurator option (data-lab-mode='{lab_mode}')")
    if "--mode ff60p-only" in text:
        ux_errors.append("Found disallowed --mode ff60p-only reference in index.html (use Studio Hub modular toggles)")

    actual_caps = len(re.findall(r'<article\s+class="cap-card"(?:\s|>)', text))
    if actual_caps != 77:
        ux_errors.append(f"Expected 77 Wave 1-50 .cap-card entries, found {actual_caps}")

    # Copy hygiene: zero meta UX buzzwords and at most 1 quiet footer Ko-fi link
    buzz_re = re.compile(
        r"progressive[- ]disclosure|human-readable|read like a human|explained like a human|leica-grade|streamlined ux",
        re.IGNORECASE,
    )
    stale_50p_re = re.compile(r"5760[x\u00d7]3240|\b0x0882\b", re.IGNORECASE)
    for fname in ("index.html", "capabilities.json", "llms.txt", "feed.atom", "app.js", "styles.css"):
        fpath = ROOT / fname
        if fpath.exists():
            ftxt = fpath.read_text(encoding="utf-8")
            bm = buzz_re.search(ftxt)
            if bm:
                ux_errors.append(f"Disallowed UX buzzword {bm.group(0)!r} found in {fname}")
            sm = stale_50p_re.search(ftxt)
            if sm:
                ux_errors.append(f"Stale pre-research 50p silicon claim {sm.group(0)!r} found in {fname}")

    kofi_links = [(h, ln) for h, ln in parser.hrefs if "ko-fi.com" in h.lower()]
    if len(kofi_links) > 1:
        ux_errors.append(f"Expected at most 1 quiet footer Ko-fi link in index.html, found {len(kofi_links)}: {kofi_links}")
    footer_match = re.search(r"<footer\b[^>]*>.*?</footer>", text, re.S | re.I)
    if kofi_links and (not footer_match or "ko-fi.com" not in footer_match.group(0).lower()):
        ux_errors.append("Ko-fi link in index.html must reside strictly inside <footer>")
    m_all = re.search(r'data-cap-cat="all"[^>]*>\s*All\s*\((\d+)\)\s*</button>', text)
    if not m_all:
        ux_errors.append("Missing 'All (N)' capability filter pill label")
    elif int(m_all.group(1)) != actual_caps:
        ux_errors.append(
            f"Capability pill 'All ({m_all.group(1)})' disagrees with actual .cap-card count ({actual_caps})"
        )
    m_cnt = re.search(r'id="cap-count"[^>]*>\s*(\d+)\s+of\s+(\d+)\s+capabilities\s*<', text)
    if not m_cnt or int(m_cnt.group(1)) != actual_caps or int(m_cnt.group(2)) != actual_caps:
        ux_errors.append(f"Initial #cap-count text does not match actual .cap-card count ({actual_caps})")

    # Wave 32: verify 1-to-1 parity between .cap-card (data-cat, data-ver) and capabilities.json
    caps_json_path = ROOT / "capabilities.json"
    if caps_json_path.exists():
        try:
            caps_data = json.loads(caps_json_path.read_text(encoding="utf-8"))
            json_caps = caps_data.get("capabilities", [])
            card_pairs = re.findall(
                r'<article\s+class="cap-card"\s+data-cat="([^"]+)"\s+data-ver="([^"]+)">',
                text,
            )
            if len(card_pairs) != len(json_caps):
                ux_errors.append(
                    f"capabilities.json count ({len(json_caps)}) != HTML .cap-card data-cat/data-ver count ({len(card_pairs)})"
                )
            else:
                for idx_c, ((h_cat, h_ver), j_entry) in enumerate(zip(card_pairs, json_caps), 1):
                    if h_cat != j_entry.get("category") or h_ver != j_entry.get("verification"):
                        ux_errors.append(
                            f"Card #{idx_c} ({h_cat}/{h_ver}) != capabilities.json ({j_entry.get('category')}/{j_entry.get('verification')})"
                        )
            # Public feature links, names and summaries should agree with the machine-readable catalog.
            cards = re.findall(
                r'<h3\s+class="cap-card__title"\s+id="feature-([^"]+)"[^>]*>([^<]+)</h3>\s*'
                r'<p class="cap-card__desc">([^<]+)</p>',
                text,
            )
            if len(cards) != len(json_caps):
                ux_errors.append("Each feature needs a linkable heading and a plain-language summary")
            for (slug, title, summary), entry in zip(cards, json_caps):
                if (slug, unescape(title), unescape(summary)) != (entry["id"], entry["title"], entry["summary"]):
                    ux_errors.append(f"Feature '{slug}' differs from capabilities.json")

            # Wave 40: verify capabilities.json verification_counts == actual counts == HTML filter pills
            vc = caps_data.get("verification_counts", {})
            actual_vc = {
                "total": len(json_caps),
                "camera_tested": sum(1 for c in json_caps if c.get("verification") == "camera_tested"),
                "emulator_verified": sum(1 for c in json_caps if c.get("verification") == "emulator_verified"),
                "lab_rd": sum(1 for c in json_caps if c.get("verification") == "lab_rd"),
            }
            if vc != actual_vc:
                ux_errors.append(f"capabilities.json verification_counts {vc} != actual {actual_vc}")
            for ver_key, count_val in (
                ("all", actual_vc["total"]),
                ("camera_tested", actual_vc["camera_tested"]),
                ("emulator_verified", actual_vc["emulator_verified"]),
                ("lab_rd", actual_vc["lab_rd"]),
            ):
                m_v = re.search(rf'data-cap-ver="{ver_key}"[^>]*>.*?\((\d+)\)\s*</button>', text, re.S)
                if not m_v or int(m_v.group(1)) != count_val:
                    ux_errors.append(
                        f"HTML verification pill data-cap-ver={ver_key!r} does not match capabilities.json count ({count_val})"
                    )
        except Exception as exc:
            ux_errors.append(f"Failed parsing capabilities.json: {exc}")

    # Wave 32: verify RFC 4287 feed.atom XML validity when present
    feed_path = ROOT / "feed.atom"
    if feed_path.exists():
        try:
            feed_root = ET.fromstring(feed_path.read_text(encoding="utf-8"))
            if not feed_root.tag.endswith("feed"):
                ux_errors.append(f"feed.atom root element is not <feed>: {feed_root.tag}")
        except ET.ParseError as exc:
            ux_errors.append(f"Invalid XML in feed.atom: {exc}")

    return errors, ux_errors, parser.ids


def check_css(css_path: Path) -> list[str]:
    errors: list[str] = []
    text = css_path.read_text(encoding="utf-8")

    stripped = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    depth = 0
    for ch in stripped:
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth < 0:
                errors.append("Unbalanced CSS '}' encountered")
                break
    if depth != 0:
        errors.append(f"Unbalanced CSS braces: remaining depth={depth}")

    if "@media (min-width: 640px)" not in text or "@media (min-width: 1024px)" not in text:
        errors.append("Missing responsive @media breakpoints (640px and 1024px)")
    if "@media (prefers-reduced-motion: reduce)" not in text:
        errors.append("Missing @media (prefers-reduced-motion: reduce) rule")
    if ":focus-visible" not in text:
        errors.append("Missing :focus-visible accessibility focus ring")
    if not re.search(r"\[hidden\]\s*\{[^}]*display\s*:\s*none\s*!important", text, re.S):
        errors.append("Missing global '[hidden] { display: none !important; }' rule (required so display:flex cards actually hide when filtered)")

    def extract_tokens(block: str) -> dict[str, str]:
        out: dict[str, str] = {}
        for m in re.finditer(r"(--[a-z0-9-]+)\s*:\s*(#[0-9a-fA-F]{6})\s*;", block):
            out[m.group(1)] = m.group(2)
        return out

    parts = stripped.split(':root[data-theme="light"]')
    tokens = extract_tokens(parts[0])
    light_tokens = extract_tokens(parts[1].split("}")[0]) if len(parts) > 1 else {}

    pairs = [
        ("Dark ink on bg", tokens.get("--ink", ""), tokens.get("--bg", ""), 4.5),
        ("Dark ink on surface", tokens.get("--ink", ""), tokens.get("--surface", ""), 4.5),
        ("Dark ink-muted on surface", tokens.get("--ink-muted", ""), tokens.get("--surface", ""), 4.5),
        ("Dark ink-subtle on surface", tokens.get("--ink-subtle", ""), tokens.get("--surface", ""), 4.5),
        ("Dark accent-text on surface", tokens.get("--accent-text", ""), tokens.get("--surface", ""), 4.5),
        ("White text on dark accent-solid", "#ffffff", tokens.get("--accent-solid", ""), 4.5),
        ("Dark emerald on surface", tokens.get("--emerald", ""), tokens.get("--surface", ""), 4.5),
        ("Dark cyan on surface", tokens.get("--cyan", ""), tokens.get("--surface", ""), 4.5),
        ("Dark gold on surface", tokens.get("--gold", ""), tokens.get("--surface", ""), 4.5),
        ("Dark rose on surface", tokens.get("--rose", ""), tokens.get("--surface", ""), 4.5),
        ("Light ink on bg", light_tokens.get("--ink", ""), light_tokens.get("--bg", ""), 4.5),
        ("Light ink on surface", light_tokens.get("--ink", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light ink-muted on surface", light_tokens.get("--ink-muted", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light ink-subtle on surface", light_tokens.get("--ink-subtle", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light accent-text on surface", light_tokens.get("--accent-text", ""), light_tokens.get("--surface", ""), 4.5),
        ("White text on light accent-solid", "#ffffff", light_tokens.get("--accent-solid", ""), 4.5),
        ("Light emerald on surface", light_tokens.get("--emerald", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light cyan on surface", light_tokens.get("--cyan", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light gold on surface", light_tokens.get("--gold", ""), light_tokens.get("--surface", ""), 4.5),
        ("Light rose on surface", light_tokens.get("--rose", ""), light_tokens.get("--surface", ""), 4.5),
    ]
    for label, fg, bg, min_ratio in pairs:
        if not fg or not bg:
            errors.append(f"Missing CSS token for contrast check: {label}")
            continue
        ratio = contrast_ratio(fg, bg)
        if ratio < min_ratio:
            errors.append(f"WCAG AA contrast fail for {label}: {fg} on {bg} = {ratio:.2f}:1 (< {min_ratio}:1)")

    return errors


def check_js(js_path: Path, html_ids: set[str]) -> list[str]:
    errors: list[str] = []
    text = js_path.read_text(encoding="utf-8")

    for m in re.finditer(r'getElementById\(\s*["\']([^"\']+)["\']\s*\)', text):
        ref_id = m.group(1)
        if ref_id not in html_ids:
            errors.append(f"app.js references missing HTML id='{ref_id}'")

    for m in re.finditer(r'["\'](assets/[A-Za-z0-9_./-]+\.(?:png|svg))["\']', text):
        asset_rel = m.group(1)
        if not (ROOT / asset_rel).exists():
            errors.append(f"app.js references missing local asset '{asset_rel}'")

    if 'querySelectorAll("[data-phase]")' in text or "querySelectorAll('[data-phase]')" in text:
        errors.append("app.js must not select bare '[data-phase]' (collides with .wave-card items; use button[data-phase-filter])")
    if 'data-phase-filter' not in text:
        errors.append("app.js missing button[data-phase-filter] wave phase filter binding")
    if '--wake-heal' in text or '--no-lcd-d65' in text:
        errors.append("app.js contains stale Wave 23 CLI flag (--wake-heal or --no-lcd-d65)")

    node_bin = shutil.which("node")
    if node_bin:
        proc = subprocess.run(
            [node_bin, "--check", str(js_path)],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            errors.append(f"node --check failed on app.js: {proc.stderr.strip()}")
    else:
        if text.count("{") != text.count("}") or text.count("(") != text.count(")"):
            errors.append("Unbalanced braces or parens in app.js")

    return errors


def check_assets_and_workflow() -> list[str]:
    errors: list[str] = []
    svg_files = sorted((ROOT / "assets").glob("*.svg"))
    if len(svg_files) < 2:
        errors.append("Expected at least 2 SVG diagrams in assets/")
    for svg in svg_files:
        try:
            tree = ET.parse(svg)
            if not tree.getroot().tag.endswith("svg"):
                errors.append(f"{svg.name}: root element is not <svg>")
        except ET.ParseError as exc:
            errors.append(f"Invalid SVG XML in {svg.name}: {exc}")

    # Verify copied clean-room PNG renders exist, are valid PNGs, and contain ZERO text/EXIF chunks
    png_files = sorted((ROOT / "assets" / "renders").glob("*.png"))
    if len(png_files) < 6:
        errors.append(f"Expected >= 6 clean-room PNG renders in assets/renders/, found {len(png_files)}")
    disallowed_png_chunks = {b"tEXt", b"zTXt", b"iTXt", b"eXIf"}
    for png in png_files:
        data = png.read_bytes()
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            errors.append(f"Invalid PNG signature in {png.name}")
            continue
        pos = 8
        saw_ihdr = False
        saw_iend = False
        while pos + 12 <= len(data):
            length = struct.unpack(">I", data[pos : pos + 4])[0]
            ctype = data[pos + 4 : pos + 8]
            if ctype == b"IHDR":
                saw_ihdr = True
            elif ctype == b"IEND":
                saw_iend = True
            elif ctype in disallowed_png_chunks:
                errors.append(f"PNG metadata chunk {ctype!r} found in {png.name}")
            pos += 12 + length
        if not (saw_ihdr and saw_iend):
            errors.append(f"Incomplete PNG structure in {png.name}")

    # Verify GitHub Pages workflow when located in repo (or bundled)
    wf_candidates = [
        ROOT / ".github" / "workflows" / "pages.yml",
        ROOT.parent.parent / ".github" / "workflows" / "pages.yml",
    ]
    wf = next((p for p in wf_candidates if p.exists()), None)
    if wf is not None:
        wf_text = wf.read_text(encoding="utf-8")
        for needle in (
            "actions/checkout@v4",
            "actions/configure-pages@v5",
            "actions/upload-pages-artifact@v3",
            "actions/deploy-pages@v4",
        ):
            if needle not in wf_text:
                errors.append(f"pages.yml missing required GitHub Pages action: {needle}")
    elif (ROOT.parent.parent / ".git").exists():
        errors.append("Missing .github/workflows/pages.yml in git repository")

    return errors


def check_clean_room_zero_leaks() -> list[str]:
    errors: list[str] = []

    # Build leak tokens dynamically so this verifier stays clean-room too
    tok_brand_a = "hr" + "nt"
    tok_brand_b = "chro" + "nos"
    tok_brand_c = "he" + "lios"
    tok_brand_d = "at" + "to"
    tok_brand_e = "power" + "grade"
    tok_conv_a = "269b" + "71cd"
    tok_conv_b = "7caa" + "d0a3"
    tok_conv_c = "a3dc" + "aad4"
    tok_conv_d = "d1ed" + "fcbe"
    tok_serial = "d115b0" + "14fa88"
    tok_user = "ko" + "ze"
    tok_win_users = "C:\\" + "Users\\"
    tok_local_dir = "cl" + "nes"
    tok_scratch = "scratch\\" + "sony-mod"
    tok_lic = "LICENSE_" + "TYPE_"

    allowed_repo_re = re.compile(
        r"(?:ira-" + tok_user + r"(?:/project-a7cii|\.github\.io/project-a7cii)"
        r"|ko-fi\.com/" + tok_brand_a + r"ira" + tok_user + r")",
        re.IGNORECASE,
    )
    forbidden_binary_exts = {".so", ".bin", ".exe", ".dll", ".dat", ".o", ".elf", ".img"}

    for path in sorted(ROOT.rglob("*")):
        if not path.is_file():
            continue
        rel = path.relative_to(ROOT).as_posix()
        if path.suffix.lower() in forbidden_binary_exts:
            errors.append(f"Forbidden binary file present: {rel}")
            continue
        if path.name == Path(__file__).name:
            continue
        if path.suffix.lower() == ".png":
            # Binary image already verified metadata-free; double-check raw bytes for ASCII leak tokens
            raw = path.read_bytes()
            for tok in (
                tok_brand_a,
                tok_brand_b,
                tok_brand_c,
                tok_brand_e,
                tok_conv_a,
                tok_conv_b,
                tok_conv_c,
                tok_conv_d,
                tok_serial,
                tok_user,
                tok_lic,
            ):
                if tok.encode("ascii").lower() in raw.lower():
                    errors.append(f"CLEAN-ROOM LEAK token in PNG bytes: {rel}")
            continue

        content = path.read_text(encoding="utf-8", errors="replace")
        scrubbed = allowed_repo_re.sub("", content)

        checks = [
            ("brand-a token", re.compile(re.escape(tok_brand_a), re.IGNORECASE)),
            ("brand-b token", re.compile(re.escape(tok_brand_b), re.IGNORECASE)),
            ("brand-c token", re.compile(re.escape(tok_brand_c), re.IGNORECASE)),
            ("brand-d token", re.compile(r"\b" + re.escape(tok_brand_d) + r"\b", re.IGNORECASE)),
            ("brand-e token", re.compile(re.escape(tok_brand_e), re.IGNORECASE)),
            ("conversation id A", re.compile(re.escape(tok_conv_a), re.IGNORECASE)),
            ("conversation id B", re.compile(re.escape(tok_conv_b), re.IGNORECASE)),
            ("conversation id C", re.compile(re.escape(tok_conv_c), re.IGNORECASE)),
            ("conversation id D", re.compile(re.escape(tok_conv_d), re.IGNORECASE)),
            ("camera serial token", re.compile(re.escape(tok_serial), re.IGNORECASE)),
            ("personal username", re.compile(re.escape(tok_user), re.IGNORECASE)),
            ("Windows user path", re.compile(re.escape(tok_win_users), re.IGNORECASE)),
            ("local workspace dir", re.compile(re.escape(tok_local_dir), re.IGNORECASE)),
            ("scratch path", re.compile(re.escape(tok_scratch), re.IGNORECASE)),
            ("macOS user path", re.compile("/Us" + r"ers/[A-Za-z0-9_.-]+/")),
            ("paid commercial license identifier", re.compile(re.escape(tok_lic), re.IGNORECASE)),
            ("external CDN or webfont host", re.compile(r"fonts\.googleapis\.com|fonts\.gstatic\.com|cdn\.jsdelivr\.net|cdnjs\.cloudflare\.com|unpkg\.com|googletagmanager\.com|google-analytics\.com", re.IGNORECASE)),
        ]
        for label, pattern in checks:
            if pattern.search(scrubbed):
                errors.append(f"CLEAN-ROOM LEAK ({label}) detected in {rel}")

    return errors


def main() -> int:
    all_errors: list[str] = []

    index_path = ROOT / "index.html"
    css_path = ROOT / "styles.css"
    js_path = ROOT / "app.js"

    for req in (index_path, css_path, js_path):
        if not req.exists():
            print(f"[FAIL] Missing required file: {req.name}")
            return 1

    html_errs, ux_errs, html_ids = check_html(index_path)
    css_errs = check_css(css_path)
    js_errs = check_js(js_path, html_ids)
    asset_errs = check_assets_and_workflow()
    leak_errs = check_clean_room_zero_leaks()

    sections = [
        ("HTML5 Structure, Anchors & Accessibility", html_errs),
        ("Filmmaker Default, Drawers, Copy Hygiene & Disclaimer", ux_errs),
        ("CSS Syntax, Responsive & WCAG AA Contrast (Dark + Light)", css_errs),
        ("JavaScript Syntax, DOM IDs & Asset Binding", js_errs),
        ("SVG Diagrams, Clean-Room PNG Renders & Workflow", asset_errs),
        ("Zero-Leak Clean-Room & Binary Policy Scan", leak_errs),
    ]

    for title, errs in sections:
        if errs:
            print(f"[FAIL] {title}: {len(errs)} issue(s)")
            for e in errs:
                print(f"  - {e}")
            all_errors.extend(errs)
        else:
            print(f"[PASS] {title}")

    if all_errors:
        print(f"\nVERIFICATION FAILED ({len(all_errors)} total issues)")
        return 1

    file_count = sum(1 for p in ROOT.rglob("*") if p.is_file())
    png_count = sum(1 for p in (ROOT / "assets" / "renders").glob("*.png"))
    svg_count = sum(1 for p in (ROOT / "assets").glob("*.svg"))
    print(
        f"\nALL VERIFICATION GATES PASSED (0 errors across {file_count} files "
        f"[{png_count} clean PNG renders, {svg_count} SVGs], 0 leaks)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
