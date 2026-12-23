"""Studio Hub Wave 27 LUT Lab REST Endpoint Helper (`apps/studio_hub/lut_lab_api.py`).

Clean-room module for `apps/studio_hub/server.py` adding:
  - GET  /api/lut-lab/recipes  (and alias /api/luts/recipes)  -> list all 7 parametric cinema/print-film base recipes
  - POST /api/lut-lab/generate (and alias /api/luts/generate) -> synthesize custom 17^3 or 33^3 `.cube` text + swatches

Zero external dependencies (Python 3.10+ stdlib only), zero filesystem writes, strict parameter bounds.
"""
from __future__ import annotations

from http import HTTPStatus
from pathlib import Path
import sys
from typing import Any

HERE = Path(__file__).resolve().parent
_FROZEN_ROOT = Path(getattr(sys, "_MEIPASS", HERE))
for _cand in (_FROZEN_ROOT / "tools", _FROZEN_ROOT, HERE.parent.parent / "tools"):
    if (_cand / "lut_lab_generator.py").is_file():
        if str(_cand) not in sys.path:
            sys.path.insert(0, str(_cand))
        break

import hub_model as M          # noqa: E402
import lut_lab_generator as LG  # noqa: E402


def recipes_payload() -> dict[str, Any]:
    return {
        "version": "v27.0",
        "recipes": LG.list_recipes(),
        "defaults": LG.LutRecipeParams().validated().to_dict(),
        "bounds": {
            "size": [17, 33],
            "contrast": [-0.50, 0.50],
            "split_warmth": [-1.00, 1.00],
            "shadow_density": [-0.50, 0.50],
            "highlight_shoulder": [-0.50, 0.50],
            "saturation": [0.00, 1.60],
            "exposure_ev": [-2.00, 2.00],
        },
    }


def generate_lut_payload(body: dict[str, Any]) -> tuple[int, dict[str, Any]]:
    if not isinstance(body, dict):
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": "JSON object expected."}
    try:
        raw_size = body.get("size", 33)
        if isinstance(raw_size, bool):
            raise ValueError("Parameter 'size' must be 17 or 33.")
        params = LG.LutRecipeParams(
            recipe=str(body.get("recipe") or "kodak_2383_d65"),
            title=str(body.get("title") or ""),
            size=int(raw_size),
            contrast=body.get("contrast", 0.0),
            split_warmth=body.get("split_warmth", 0.0),
            shadow_density=body.get("shadow_density", 0.0),
            highlight_shoulder=body.get("highlight_shoulder", 0.0),
            saturation=body.get("saturation", 1.0),
            exposure_ev=body.get("exposure_ev", 0.0),
        ).validated()
    except (TypeError, ValueError) as exc:
        return int(HTTPStatus.BAD_REQUEST), {"valid": False, "error": str(exc)}

    cube_text = LG.generate_cube_text(params)
    filename = f"a7cii_{params.recipe}_{params.size}.cube"
    insp = M.inspect_cube_text(cube_text, filename=filename)
    if not insp.get("valid"):
        return int(HTTPStatus.INTERNAL_SERVER_ERROR), {"valid": False, "error": "Generated .cube failed validation."}

    return int(HTTPStatus.OK), {
        "valid": True,
        "params": params.to_dict(),
        "filename": filename,
        "cube_text": cube_text,
        "inspection": insp,
    }
