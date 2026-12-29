"""Studio Hub Wave 32 Open-Source Spectral LUT Lab, Look Forge & Movie-Still Cloner REST Helper (`apps/studio_hub/lut_lab_api.py`).

Clean-room module for `apps/studio_hub/server.py` providing:
  - GET  /api/lut-lab/recipes       (alias /api/luts/recipes)        -> list all 17 cinema, Wratten B&W, Zone I-X & utility recipes
  - POST /api/lut-lab/generate      (alias /api/luts/generate)       -> synthesize 17^3, 33^3, or 65^3 `.cube` + metadata
  - POST /api/lut-lab/preview-grid  (alias /api/luts/preview-grid)   -> fast 17^3 quantized RGB grid for Canvas sync
  - POST /api/luts/forge-compile    (alias /api/lut-lab/forge-compile) -> Cinema Look Forge 33^3 `.cube` + SHA-256 + 48,128 B IPSX preview
  - POST /api/luts/forge-push       (alias /api/lut-lab/forge-push)  -> Look Forge compile -> 1-click volatile RAM Slot 1..16 HW push
  - POST /api/still-to-lut          (alias /api/luts/still-to-lut)   -> Wave 32 pure-stdlib Movie-Still -> 33^3 `.cube` + 48,128 B IPSX

Zero external dependencies (Python 3.10+ stdlib only), zero filesystem writes, strict parameter bounds.
"""
from __future__ import annotations

import base64
import binascii
import hashlib
from http import HTTPStatus
import math
from pathlib import Path
import re
import sys
from typing import Any

HERE = Path(__file__).resolve().parent
_FROZEN_ROOT = Path(getattr(sys, "_MEIPASS", HERE))
for _cand in (
    HERE.parent / "tools",
    _FROZEN_ROOT / "tools",
    _FROZEN_ROOT,
    HERE.parent.parent / "tools",
):
    if (_cand / "lut_lab_generator.py").is_file():
        _cstr = str(_cand)
        if _cstr in sys.path:
            sys.path.remove(_cstr)
        sys.path.insert(0, _cstr)
        break

import lut_lab_generator as LG  # noqa: E402

try:
    import ipsx_cube_compiler as ICC  # type: ignore[import-not-found]
except ImportError:
    ICC = None  # type: ignore[assignment]

try:
    import spectral_bw_zone_luts as SBZ  # type: ignore[import-not-found]
except ImportError:
    SBZ = None  # type: ignore[assignment]

try:
    import still_to_lut_cloner as STC  # type: ignore[import-not-found]
except ImportError:
    STC = None  # type: ignore[assignment]

try:
    import hub_model as M  # type: ignore[import-not-found]
except ImportError:
    M = None  # type: ignore[assignment]

MAX_STILL_IMAGE_BYTES = 8 * 1024 * 1024  # 8 MiB decoded PNG/PPM/BMP cap

_W32_SPECTRAL_ID_MAP: dict[str, tuple[str, str, str]] = {
    "mono_25a_red": (
        "a7cii_Mono_25A_Red_SLOG3",
        "Wratten 25A Red B&W (Leica Mono)",
        "Wave 32 Spectral B&W & Exposure",
    ),
    "mono_21_orange": (
        "a7cii_Mono_21_Orange_SLOG3",
        "Wratten 21 Orange B&W (Leica Mono)",
        "Wave 32 Spectral B&W & Exposure",
    ),
    "mono_8_yellow": (
        "a7cii_Mono_8_Yellow_SLOG3",
        "Wratten 8 K2 Yellow B&W (Leica Mono)",
        "Wave 32 Spectral B&W & Exposure",
    ),
    "mono_11_green": (
        "a7cii_Mono_11_Green_SLOG3",
        "Wratten 11 Green B&W (Leica Mono)",
        "Wave 32 Spectral B&W & Exposure",
    ),
    "zone_system_ix": (
        "a7cii_ZoneSystem_IX_SLOG3",
        "Ansel Adams Zone System I–X",
        "Wave 32 Spectral B&W & Exposure",
    ),
    "raw_headroom": (
        "a7cii_RAW_Headroom_SLOG3",
        "14-Bit RAW Highlight Headroom",
        "Wave 32 Spectral B&W & Exposure",
    ),
}


def _resolve_w32_spec(recipe_id: str) -> Any | None:
    if SBZ is None or recipe_id not in _W32_SPECTRAL_ID_MAP:
        return None
    stem = _W32_SPECTRAL_ID_MAP[recipe_id][0]
    return SBZ.LUT_SPEC_BY_STEM.get(stem)


def _inspect_generated_cube(
    cube_text: str,
    size: int,
    title: str,
    table: list[tuple[float, float, float]],
    filename: str,
) -> dict[str, Any]:
    """Build inspection payload supporting 17^3, 33^3 (IPSX HW), and 65^3 (NLE mastering)."""
    n = size
    if n in (17, 33) and M is not None and hasattr(M, "inspect_cube_text"):
        insp = dict(M.inspect_cube_text(cube_text, filename=filename))
        if insp.get("valid"):
            insp["ipsx_compatible"] = True
            return insp

    expected = n * n * n
    if len(table) < expected:
        return {"valid": False, "error": f"Incomplete table ({len(table)} < {expected})."}

    swatches: list[str] = []
    for i in range(9):
        idx = round(i * (n - 1) / 8.0)
        flat = idx + idx * n + idx * n * n
        r, g, b = table[min(flat, expected - 1)]
        ri = max(0, min(255, int(round(r * 255.0))))
        gi = max(0, min(255, int(round(g * 255.0))))
        bi = max(0, min(255, int(round(b * 255.0))))
        swatches.append(f"#{ri:02x}{gi:02x}{bi:02x}")

    clean_stem = Path(filename).stem
    suggested = re.sub(r"[^A-Za-z0-9_ .-]+", "_", (title or clean_stem).strip())[:32].strip() or "CUSTOM_LUT"
    ipsx_ok = n in (17, 33)
    return {
        "valid": True,
        "filename": Path(filename).name,
        "title": title or clean_stem,
        "suggested_name": suggested,
        "grid_size": n,
        "grid_label": f"{n}³ → 20³ IPSX HW" if ipsx_ok else "65³ Mastering (DaVinci / NLE)",
        "entries": len(table),
        "expected_entries": expected,
        "domain_min": [0.0, 0.0, 0.0],
        "domain_max": [1.0, 1.0, 1.0],
        "ipsx_compatible": ipsx_ok,
        "ipsx_bytes": 48128 if ipsx_ok else 0,
        "usb_limit_bytes": 65520,
        "swatches": swatches,
    }


def _parse_int_size(raw_size: Any, allowed: tuple[int, ...], field_name: str = "size") -> int:
    """Strictly parse integer LUT_3D_SIZE, rejecting booleans, NaN, Infinity, and non-integral floats."""
    if isinstance(raw_size, bool):
        raise ValueError(f"Parameter '{field_name}' must be one of {list(allowed)}.")
    if isinstance(raw_size, float):
        if not math.isfinite(raw_size) or not raw_size.is_integer():
            raise ValueError(f"Parameter '{field_name}' must be a finite integer.")
        size = int(raw_size)
    elif isinstance(raw_size, int):
        size = raw_size
    elif isinstance(raw_size, str):
        s = raw_size.strip()
        if not re.fullmatch(r"[+-]?\d+", s):
            raise ValueError(f"Parameter '{field_name}' must be an integer.")
        size = int(s)
    else:
        raise ValueError(f"Parameter '{field_name}' must be an integer.")
    if size not in allowed:
        raise ValueError(f"Unsupported LUT_3D_SIZE {size}. Allowed: {list(allowed)}.")
    return size


def _format_recipe_cube_text(p: LG.LutRecipeParams, table: list[tuple[float, float, float]]) -> str:
    """Format an already-computed LutRecipeParams 3D table as Adobe .cube text without recomputing."""
    n = p.size
    safe_title = re.sub(r"[\r\n]+", " ", p.title.replace('"', "'")).strip()[:48] or p.recipe
    spec = LG.RECIPES[p.recipe]
    lines = [
        f"# Generated by Project a7C II Wave 28 Open-Source Spectral LUT Lab ({LG.ENGINE_VERSION}, 0 external deps)",
        f"# Transform: {spec['input_space']} -> {spec['output_space']}",
        (
            f"# Recipe: {p.recipe} | Contrast: {p.contrast:+.2f} | Pivot: {p.pivot:+.2f} | "
            f"Warmth: {p.split_warmth:+.2f} | Shadow: {p.shadow_density:+.2f} | "
            f"Shoulder: {p.highlight_shoulder:+.2f} | Rolloff: {p.highlight_rolloff:+.2f} | "
            f"Halation: {p.halation_tint:.2f} | Density: {p.film_density:+.2f} | "
            f"Sat: {p.saturation:.2f} | EV: {p.exposure_ev:+.2f}"
        ),
        f'TITLE "{safe_title}"',
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
        f"LUT_3D_SIZE {n}",
    ]
    lines.extend(f"{r:.6f} {g:.6f} {b:.6f}" for (r, g, b) in table)
    return "\n".join(lines) + "\n"


def _parse_params(body: dict[str, Any], default_size: int = 33, force_size: int | None = None) -> LG.LutRecipeParams:
    raw_size = force_size if force_size is not None else body.get("size", default_size)
    size = _parse_int_size(raw_size, tuple(LG.SUPPORTED_SIZES), "size")
    return LG.LutRecipeParams(
        recipe=str(body.get("recipe") or "kodak_2383_d65"),
        title=str(body.get("title") or ""),
        size=size,
        contrast=body.get("contrast", 0.0),
        pivot=body.get("pivot", 0.0),
        split_warmth=body.get("split_warmth", 0.0),
        shadow_density=body.get("shadow_density", 0.0),
        highlight_shoulder=body.get("highlight_shoulder", 0.0),
        highlight_rolloff=body.get("highlight_rolloff", 0.0),
        halation_tint=body.get("halation_tint", 0.0),
        film_density=body.get("film_density", 0.0),
        saturation=body.get("saturation", 1.0),
        exposure_ev=body.get("exposure_ev", 0.0),
    ).validated()


def _list_all_recipes() -> list[dict[str, Any]]:
    items = list(LG.list_recipes())
    if SBZ is not None:
        for rid, (stem, label, category) in _W32_SPECTRAL_ID_MAP.items():
            spec = SBZ.LUT_SPEC_BY_STEM.get(stem)
            if spec is not None:
                items.append({
                    "id": rid,
                    "label": label,
                    "category": category,
                    "tagline": spec.description,
                    "achromatic": bool(spec.achromatic),
                    "wave": 32,
                })
    return items


def recipes_payload() -> dict[str, Any]:
    return {
        "version": "v32.0",
        "engine_version": LG.ENGINE_VERSION,
        "look_forge_version": LG.LOOK_FORGE_VERSION,
        "still_cloner_available": STC is not None,
        "spectral_bw_zone_available": SBZ is not None,
        "recipes": _list_all_recipes(),
        "defaults": LG.LutRecipeParams().validated().to_dict(),
        "bounds": {
            "size": list(LG.SUPPORTED_SIZES),
            **{k: [lo, hi] for k, (lo, hi) in LG.PARAM_BOUNDS.items()},
        },
        "forge_defaults": dict(LG.FORGE_DEFAULTS),
        "forge_bounds": {k: [lo, hi] for k, (lo, hi) in LG.FORGE_PARAM_BOUNDS.items()},
        "forge_compile_endpoint": "/api/luts/forge-compile",
        "forge_push_endpoint": "/api/luts/forge-push",
        "still_to_lut_endpoint": "/api/still-to-lut",
        "push_endpoint": "/api/mlut/push",
        "push_endpoint_alias": "/api/push-mlut",
        "hw_ipsx_sizes": [17, 33],
    }


def _generate_w32_spectral(
    recipe_id: str,
    spec: Any,
    body: dict[str, Any],
    *,
    size: int,
) -> tuple[dict[str, Any], list[tuple[float, float, float]], str]:
    ev_raw = body.get("exposure_ev", 0.0)
    if isinstance(ev_raw, bool):
        raise ValueError("Parameter 'exposure_ev' must be numeric.")
    ev = float(ev_raw)
    if not math.isfinite(ev) or ev < -2.0 or ev > 2.0:
        raise ValueError("Parameter 'exposure_ev' must be between -2.0 and +2.0.")

    title = str(body.get("title") or spec.title).strip()[:48] or spec.title
    if abs(ev) <= 1e-6:
        table = SBZ.generate_cube_table(spec, size=size)
    else:
        ev_gain = 2.0 ** ev
        denom = float(size - 1)
        lin_axis = [SBZ.slog3_to_lin(i / denom) * ev_gain for i in range(size)]
        ev_fn = spec.evaluator
        table = [
            ev_fn(lin_axis[ri], lin_axis[gi], lin_axis[bi])
            for bi in range(size)
            for gi in range(size)
            for ri in range(size)
        ]

    cube_text = SBZ.format_cube_text(spec, table, size=size)
    if title != spec.title:
        safe_title = re.sub(r'["\r\n]+', " ", title).strip()[:48] or spec.title
        cube_text = cube_text.replace(f'TITLE "{spec.title}"', f'TITLE "{safe_title}"', 1)

    norm_params = {
        "recipe": recipe_id,
        "title": title,
        "size": size,
        "exposure_ev": round(ev, 4),
    }
    return norm_params, table, cube_text


def generate_lut_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    recipe_id = str(body.get("recipe") or "kodak_2383_d65")
    w32_spec = _resolve_w32_spec(recipe_id)
    if w32_spec is not None:
        raw_size = body.get("size", 33)
        try:
            size = _parse_int_size(raw_size, tuple(LG.SUPPORTED_SIZES), "size")
            norm_p, table, cube_text = _generate_w32_spectral(recipe_id, w32_spec, body, size=size)
        except (TypeError, ValueError, OverflowError) as exc:
            return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}
        filename = f"{w32_spec.stem}_{size}.cube"
        insp = _inspect_generated_cube(cube_text, size, norm_p["title"], table, filename=filename)
        if not insp.get("valid"):
            return int(HTTPStatus.INTERNAL_SERVER_ERROR), {"valid": False, "error": "Generated .cube failed validation."}
        return int(HTTPStatus.OK), {
            "valid": True,
            "version": "v32.0",
            "params": norm_p,
            "filename": filename,
            "cube_text": cube_text,
            "inspection": insp,
        }

    try:
        params = _parse_params(body, default_size=33)
    except (TypeError, ValueError, OverflowError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    p_valid, table = LG.generate_cube_table(params)
    cube_text = _format_recipe_cube_text(p_valid, table)
    filename = f"a7cii_{p_valid.recipe}_{p_valid.size}.cube"
    insp = _inspect_generated_cube(cube_text, p_valid.size, p_valid.title, table, filename=filename)
    if not insp.get("valid"):
        return int(HTTPStatus.INTERNAL_SERVER_ERROR), {"valid": False, "error": "Generated .cube failed validation."}

    return int(HTTPStatus.OK), {
        "valid": True,
        "version": LG.ENGINE_VERSION,
        "params": p_valid.to_dict(),
        "filename": filename,
        "cube_text": cube_text,
        "inspection": insp,
    }


def preview_grid_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Return a compact 17^3 LUT table (4,913 x 3 uint16 Q16) for real-time JS Canvas."""
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    recipe_id = str(body.get("recipe") or "kodak_2383_d65")
    w32_spec = _resolve_w32_spec(recipe_id)
    if w32_spec is not None:
        try:
            norm_p, table, _ = _generate_w32_spectral(recipe_id, w32_spec, body, size=17)
        except (TypeError, ValueError) as exc:
            return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}
        flat_q16: list[int] = []
        extend = flat_q16.extend
        for r, g, b in table:
            extend((
                max(0, min(65535, int(round(r * 65535.0)))),
                max(0, min(65535, int(round(g * 65535.0)))),
                max(0, min(65535, int(round(b * 65535.0)))),
            ))
        return int(HTTPStatus.OK), {
            "valid": True,
            "version": "v32.0",
            "size": 17,
            "order": "r_fastest",
            "scale": 65535,
            "params": norm_p,
            "grid_q16": flat_q16,
        }

    try:
        params = _parse_params(body, default_size=17, force_size=17)
    except (TypeError, ValueError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    p_valid, table = LG.generate_cube_table(params)
    flat_q16 = []
    extend = flat_q16.extend
    for r, g, b in table:
        extend((
            max(0, min(65535, int(round(r * 65535.0)))),
            max(0, min(65535, int(round(g * 65535.0)))),
            max(0, min(65535, int(round(b * 65535.0)))),
        ))
    return int(HTTPStatus.OK), {
        "valid": True,
        "version": LG.ENGINE_VERSION,
        "size": 17,
        "order": "r_fastest",
        "scale": 65535,
        "params": p_valid.to_dict(),
        "grid_q16": flat_q16,
    }


def forge_compile_payload(
    body: dict[str, Any], *, force_hw_size: bool = False
) -> tuple[int, dict[str, Any]]:
    """Compile a Cinema Look Forge custom grade to 33^3 .cube + SHA-256 + 48,128 B IPSX preview."""
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    forge_input = body.get("params") if isinstance(body.get("params"), dict) else body
    raw_size = body.get("size", 33)
    allowed_sizes = (17, 33) if force_hw_size else tuple(LG.SUPPORTED_SIZES)
    try:
        size = _parse_int_size(raw_size, allowed_sizes, "size")
    except (TypeError, ValueError, OverflowError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    base_recipe = str(forge_input.get("base_recipe") or "open_filmic_rolloff")
    w32_spec = _resolve_w32_spec(base_recipe)
    if w32_spec is not None:
        try:
            proxy_in = dict(forge_input)
            proxy_in["base_recipe"] = "open_filmic_rolloff"
            norm = LG.validate_forge_params(proxy_in)
            norm["base_recipe"] = base_recipe
            _, base_table, _ = _generate_w32_spectral(
                base_recipe,
                w32_spec,
                {"exposure_ev": norm["exposure_ev"], "title": norm["title"]},
                size=size,
            )
            table = [LG.apply_forge_grade_rgb(r, g, b, norm) for (r, g, b) in base_table]
        except (TypeError, ValueError) as exc:
            return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}
    else:
        try:
            norm, table = LG.generate_forged_table(forge_input, size=size)
        except (TypeError, ValueError) as exc:
            return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    cube_text = LG.format_forged_cube_text(norm, table, size=size)
    cube_bytes = cube_text.encode("utf-8")
    cube_sha256 = hashlib.sha256(cube_bytes).hexdigest()

    safe_slug = re.sub(r"[^A-Za-z0-9_-]+", "_", str(norm["title"]).strip()).strip("_")[:32] or norm["base_recipe"]
    filename = f"a7cii_forge_{safe_slug}_{size}.cube"
    insp = _inspect_generated_cube(cube_text, size, norm["title"], table, filename=filename)
    if not insp.get("valid"):
        return int(HTTPStatus.INTERNAL_SERVER_ERROR), {"valid": False, "error": "Look Forge .cube failed validation."}

    ipsx_compatible = size in (17, 33)
    ipsx_bytes = 48128 if ipsx_compatible else 0
    ipsx_sha256: str | None = None
    ipsx_verified = False
    if ipsx_compatible and ICC is not None and hasattr(ICC, "parse_cube_text") and hasattr(ICC, "compile_table_to_ipsx"):
        icc_n, icc_table, _ = ICC.parse_cube_text(cube_text)
        ipsx_blob = ICC.compile_table_to_ipsx(icc_n, icc_table)
        ipsx_bytes = len(ipsx_blob)
        ipsx_sha256 = hashlib.sha256(ipsx_blob).hexdigest()
        ipsx_verified = ipsx_bytes == 48128

    return int(HTTPStatus.OK), {
        "valid": True,
        "version": LG.LOOK_FORGE_VERSION,
        "params": norm,
        "size": size,
        "filename": filename,
        "suggested_name": insp.get("suggested_name") or safe_slug[:32],
        "cube_text": cube_text,
        "cube_bytes": len(cube_bytes),
        "sha256": cube_sha256,
        "ipsx_compatible": ipsx_compatible,
        "ipsx_bytes": ipsx_bytes,
        "ipsx_sha256": ipsx_sha256,
        "ipsx_verified": ipsx_verified,
        "usb_limit_bytes": 65520,
        "inspection": insp,
    }


def _decode_image_b64(raw_b64: Any, field_name: str) -> bytes:
    if not isinstance(raw_b64, str) or not raw_b64.strip():
        raise ValueError(f"Field '{field_name}' must be a non-empty base64-encoded PNG, PPM, or BMP string.")
    s = raw_b64.strip()
    if "," in s and s.lower().startswith("data:"):
        s = s.split(",", 1)[1].strip()
    if len(s) > (MAX_STILL_IMAGE_BYTES * 4) // 3 + 64:
        raise ValueError(f"Field '{field_name}' exceeds {MAX_STILL_IMAGE_BYTES:,} byte decoded image cap.")
    try:
        raw = base64.b64decode(s, validate=True)
    except (binascii.Error, ValueError) as exc:
        raise ValueError(f"Invalid base64 encoding in '{field_name}'.") from exc
    if not raw or len(raw) > MAX_STILL_IMAGE_BYTES:
        raise ValueError(f"Decoded image in '{field_name}' must be 1..{MAX_STILL_IMAGE_BYTES:,} bytes.")
    return raw


def still_to_lut_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    """Wave 32 pure-stdlib Reference Movie-Still -> 33^3 .cube + 48,128 B Sony IPSX hardware LUT."""
    if STC is None:
        return int(HTTPStatus.SERVICE_UNAVAILABLE), {
            "valid": False,
            "error": "Wave 32 Still-to-LUT Cloner module not installed.",
        }
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    try:
        ref_bytes = _decode_image_b64(body.get("image_b64"), "image_b64")
        src_bytes = None
        if body.get("source_image_b64"):
            src_bytes = _decode_image_b64(body.get("source_image_b64"), "source_image_b64")

        raw_size = body.get("size", 33)
        size = _parse_int_size(raw_size, (17, 33), "size")

        input_space = str(body.get("input_space") or "slog3_sgamut3cine").strip()
        if input_space not in ("slog3_sgamut3cine", "rec709"):
            raise ValueError("Field 'input_space' must be 'slog3_sgamut3cine' or 'rec709'.")

        raw_strength = body.get("strength", 0.80)
        raw_skin = body.get("skin_protect", 0.90)
        if isinstance(raw_strength, bool) or isinstance(raw_skin, bool):
            raise ValueError("Fields 'strength' and 'skin_protect' must be numeric.")
        strength = float(raw_strength)
        skin_protect = float(raw_skin)
        if not (math.isfinite(strength) and 0.0 <= strength <= 1.0):
            raise ValueError("Field 'strength' must be between 0.0 and 1.0.")
        if not (math.isfinite(skin_protect) and 0.0 <= skin_protect <= 1.0):
            raise ValueError("Field 'skin_protect' must be between 0.0 and 1.0.")

        title = str(body.get("title") or "Still_Clone_33").strip()[:48] or "Still_Clone_33"

        res = STC.clone_still_to_lut(
            ref_bytes,
            source_frame=src_bytes,
            title=title,
            size=size,
            input_space=input_space,
            strength=strength,
            skin_protect=skin_protect,
        )
    except (ValueError, TypeError, OverflowError, RuntimeError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    safe_slug = re.sub(r"[^A-Za-z0-9_-]+", "_", res.title).strip("_")[:32] or "Still_Clone"
    filename = f"a7cii_clone_{safe_slug}_{res.size}.cube"
    ipsx_filename = f"a7cii_clone_{safe_slug}_ipsx.bin"
    insp = (
        dict(M.inspect_cube_text(res.cube_text, filename=filename))
        if (M is not None and hasattr(M, "inspect_cube_text"))
        else {"valid": True, "filename": filename, "title": res.title, "grid_size": res.size, "ipsx_bytes": len(res.ipsx_bytes)}
    )

    return int(HTTPStatus.OK), {
        "valid": True,
        "version": STC.CLONER_VERSION,
        "title": res.title,
        "filename": filename,
        "ipsx_filename": ipsx_filename,
        "suggested_name": insp.get("suggested_name") or safe_slug[:32],
        "size": res.size,
        "input_space": res.input_space,
        "strength": res.strength,
        "skin_protect": res.skin_protect,
        "cube_text": res.cube_text,
        "cube_sha256": res.cube_sha256,
        "ipsx_bytes": len(res.ipsx_bytes),
        "ipsx_sha256": res.ipsx_sha256,
        "ipsx_b64": base64.b64encode(res.ipsx_bytes).decode("ascii"),
        "ipsx_verified": len(res.ipsx_bytes) == 48128,
        "usb_limit_bytes": 65520,
        "palette": res.palette,
        "validation": res.validation,
        "inspection": insp,
    }
