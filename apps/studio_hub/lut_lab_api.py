"""Studio Hub Wave 31 Open-Source Spectral LUT Lab & Cinema Look Forge REST Helper (`apps/studio_hub/lut_lab_api.py`).

Clean-room module for `apps/studio_hub/server.py` providing:
  - GET  /api/lut-lab/recipes       (alias /api/luts/recipes)       -> list all 11 parametric cinema/utility recipes
  - POST /api/lut-lab/generate      (alias /api/luts/generate)      -> synthesize 17^3, 33^3, or 65^3 `.cube` + metadata
  - POST /api/lut-lab/preview-grid  (alias /api/luts/preview-grid)  -> fast 17^3 quantized RGB grid for Canvas sync
  - POST /api/luts/forge-compile    (alias /api/lut-lab/forge-compile) -> Cinema Look Forge 33^3 `.cube` + SHA-256 + 48,128 B IPSX preview
  - POST /api/luts/forge-push       (alias /api/lut-lab/forge-push)    -> Look Forge compile -> 1-click volatile RAM Slot 1..16 HW push

Zero external dependencies (Python 3.10+ stdlib only), zero filesystem writes, strict parameter bounds.
"""
from __future__ import annotations

import hashlib
from http import HTTPStatus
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
    import hub_model as M  # type: ignore[import-not-found]
except ImportError:
    M = None  # type: ignore[assignment]


def _inspect_generated_cube(
    cube_text: str,
    params: LG.LutRecipeParams,
    table: list[tuple[float, float, float]],
    filename: str,
) -> dict[str, Any]:
    """Build inspection payload supporting 17^3, 33^3 (IPSX HW), and 65^3 (NLE mastering)."""
    n = params.size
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
    suggested = re.sub(r"[^A-Za-z0-9_ .-]+", "_", (params.title or clean_stem).strip())[:32].strip() or "CUSTOM_LUT"
    ipsx_ok = n in (17, 33)
    return {
        "valid": True,
        "filename": Path(filename).name,
        "title": params.title or clean_stem,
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


def _parse_params(body: dict[str, Any], default_size: int = 33, force_size: int | None = None) -> LG.LutRecipeParams:
    raw_size = force_size if force_size is not None else body.get("size", default_size)
    if isinstance(raw_size, bool):
        raise ValueError("Parameter 'size' must be 17, 33, or 65.")
    return LG.LutRecipeParams(
        recipe=str(body.get("recipe") or "kodak_2383_d65"),
        title=str(body.get("title") or ""),
        size=int(raw_size),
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


def recipes_payload() -> dict[str, Any]:
    return {
        "version": LG.ENGINE_VERSION,
        "look_forge_version": LG.LOOK_FORGE_VERSION,
        "recipes": LG.list_recipes(),
        "defaults": LG.LutRecipeParams().validated().to_dict(),
        "bounds": {
            "size": list(LG.SUPPORTED_SIZES),
            **{k: [lo, hi] for k, (lo, hi) in LG.PARAM_BOUNDS.items()},
        },
        "forge_defaults": dict(LG.FORGE_DEFAULTS),
        "forge_bounds": {k: [lo, hi] for k, (lo, hi) in LG.FORGE_PARAM_BOUNDS.items()},
        "forge_compile_endpoint": "/api/luts/forge-compile",
        "forge_push_endpoint": "/api/luts/forge-push",
        "push_endpoint": "/api/mlut/push",
        "push_endpoint_alias": "/api/push-mlut",
        "hw_ipsx_sizes": [17, 33],
    }


def generate_lut_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    try:
        params = _parse_params(body, default_size=33)
    except (TypeError, ValueError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    p_valid, table = LG.generate_cube_table(params)
    cube_text = LG.generate_cube_text(p_valid)
    filename = f"a7cii_{p_valid.recipe}_{p_valid.size}.cube"
    insp = _inspect_generated_cube(cube_text, p_valid, table, filename=filename)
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
    """Return a compact 17^3 LUT table (4,913 x 3 uint8-scaled or rounded float) for real-time JS Canvas."""
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    try:
        params = _parse_params(body, default_size=17, force_size=17)
    except (TypeError, ValueError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    p_valid, table = LG.generate_cube_table(params)
    # Compact integer 0..65535 (Q16) flat list (R-fastest: idx = ri + gi*17 + bi*289) for low JSON overhead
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
    """Compile a Wave 31 Cinema Look Forge custom grade to 33^3 .cube + SHA-256 + 48,128 B IPSX preview."""
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}

    forge_input = body.get("params") if isinstance(body.get("params"), dict) else body
    raw_size = body.get("size", 33)
    if isinstance(raw_size, bool):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "Parameter 'size' must be 17 or 33."}
    try:
        size = int(raw_size)
    except (TypeError, ValueError):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "Parameter 'size' must be an integer."}

    allowed_sizes = (17, 33) if force_hw_size else LG.SUPPORTED_SIZES
    if size not in allowed_sizes:
        return int(HTTPStatus.BAD_REQUEST), {
            "valid": False,
            "error": f"Unsupported Look Forge LUT_3D_SIZE {size}. Allowed: {list(allowed_sizes)}.",
        }

    try:
        norm, table = LG.generate_forged_table(forge_input, size=size)
    except (TypeError, ValueError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    cube_text = LG.format_forged_cube_text(norm, table, size=size)
    cube_bytes = cube_text.encode("utf-8")
    cube_sha256 = hashlib.sha256(cube_bytes).hexdigest()

    safe_slug = re.sub(r"[^A-Za-z0-9_-]+", "_", str(norm["title"]).strip()).strip("_")[:32] or norm["base_recipe"]
    filename = f"a7cii_forge_{safe_slug}_{size}.cube"
    dummy_params = LG.LutRecipeParams(recipe=norm["base_recipe"], title=norm["title"], size=size).validated()
    insp = _inspect_generated_cube(cube_text, dummy_params, table, filename=filename)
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
