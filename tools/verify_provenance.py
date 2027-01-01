#!/usr/bin/env python3
"""Pure-Python Stdlib-Only RFC 8032 Ed25519 + SHA-256 Capture Provenance Verifier.

Verifies Nikon Z6 III-style local cryptographic capture provenance sidecars
(`<media>.prov.json`) produced on-camera by `provenance_sign_c2_v1` for the
Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Zero third-party dependencies: uses Python standard library only (`hashlib`, `hmac`,
`json`, `pathlib`, arbitrary-precision integer arithmetic mod 2^255 - 19).

Canonical Claim JSON Format (signed UTF-8 bytes):
  {"schema":"a7cii-prov-v1","camera":"ILCE-7CM2","fw":"2.01","file":"<name>","size":<bytes>,"sha256":"<64hex>","utc":<epoch>,"pubkey":"<64hex>"}

Sidecar Format (`<media>.prov.json`):
  {"claim":{...},"sig":"<128hex>"}

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import re
import sys
from pathlib import Path
from typing import Any

sys.dont_write_bytecode = True

SCHEMA_ID = "a7cii-prov-v1"
CLAIM_KEY_ORDER = ("schema", "camera", "fw", "file", "size", "sha256", "utc", "pubkey")
EXPECTED_CLAIM_KEYS = frozenset(CLAIM_KEY_ORDER)
_HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
_HEX128_RE = re.compile(r"^[0-9a-fA-F]{128}$")
_CHUNK_SIZE = 65536

# =========================================================================
# RFC 8032 Pure-Python Ed25519 (Curve25519 / Edwards25519)
# =========================================================================
_P = (1 << 255) - 19
_L = (1 << 252) + 27742317777372353535851937790883648493
_D = (-121665 * pow(121666, _P - 2, _P)) % _P
_I = pow(2, (_P - 1) // 4, _P)
_BY = (4 * pow(5, _P - 2, _P)) % _P
_BX_SQ = ((_BY * _BY - 1) * pow((_D * _BY * _BY + 1) % _P, _P - 2, _P)) % _P
_BX = pow(_BX_SQ, (_P + 3) // 8, _P)
if (_BX * _BX - _BX_SQ) % _P != 0:
    _BX = (_BX * _I) % _P
if _BX & 1:
    _BX = _P - _BX

_BASE_PT = (_BX, _BY, 1, (_BX * _BY) % _P)
_IDENT_PT = (0, 1, 1, 0)


def _sha512(data: bytes) -> bytes:
    return hashlib.sha512(data).digest()


def _pt_add(
    p1: tuple[int, int, int, int],
    p2: tuple[int, int, int, int],
) -> tuple[int, int, int, int]:
    x1, y1, z1, t1 = p1
    x2, y2, z2, t2 = p2
    a = ((y1 - x1) * (y2 - x2)) % _P
    b = ((y1 + x1) * (y2 + x2)) % _P
    c = (2 * _D * t1 * t2) % _P
    d = (2 * z1 * z2) % _P
    e = (b - a) % _P
    f = (d - c) % _P
    g = (d + c) % _P
    h = (b + a) % _P
    return (e * f) % _P, (g * h) % _P, (f * g) % _P, (e * h) % _P


def _pt_mul(pt: tuple[int, int, int, int], scalar: int) -> tuple[int, int, int, int]:
    acc = _IDENT_PT
    addend = pt
    k = scalar
    while k > 0:
        if k & 1:
            acc = _pt_add(acc, addend)
        addend = _pt_add(addend, addend)
        k >>= 1
    return acc


def _pt_encode(pt: tuple[int, int, int, int]) -> bytes:
    x, y, z, _ = pt
    zi = pow(z, _P - 2, _P)
    ax = (x * zi) % _P
    ay = (y * zi) % _P
    enc = bytearray(ay.to_bytes(32, "little"))
    if ax & 1:
        enc[31] |= 0x80
    return bytes(enc)


def _pt_decode(raw: bytes) -> tuple[int, int, int, int] | None:
    """Strict RFC 8032 Section 5.1.3 decoding: rejects y >= p and x == 0 with sign == 1."""
    if len(raw) != 32:
        return None
    sign = (raw[31] >> 7) & 1
    y_bytes = bytearray(raw)
    y_bytes[31] &= 0x7F
    y = int.from_bytes(y_bytes, "little")
    if y >= _P:
        return None
    u = (y * y - 1) % _P
    v = (_D * y * y + 1) % _P
    v3 = (v * v * v) % _P
    v7 = (v3 * v3 * v) % _P
    x = (u * v3 * pow((u * v7) % _P, (_P - 5) // 8, _P)) % _P
    if (v * x * x) % _P != u:
        x = (x * _I) % _P
        if (v * x * x) % _P != u:
            return None
    if x == 0 and sign == 1:
        return None
    if (x & 1) != sign:
        x = (_P - x) % _P
    return x, y, 1, (x * y) % _P


def ed25519_pubkey(seed: bytes) -> bytes:
    """Derive 32-byte RFC 8032 Ed25519 public key from 32-byte private seed."""
    if len(seed) != 32:
        raise ValueError("Ed25519 seed must be exactly 32 bytes")
    h = bytearray(_sha512(seed))
    h[0] &= 248
    h[31] &= 127
    h[31] |= 64
    a = int.from_bytes(h[:32], "little")
    return _pt_encode(_pt_mul(_BASE_PT, a))


def ed25519_sign(seed: bytes, msg: bytes) -> bytes:
    """Produce deterministic 64-byte RFC 8032 Ed25519 signature over `msg`."""
    if len(seed) != 32:
        raise ValueError("Ed25519 seed must be exactly 32 bytes")
    h = bytearray(_sha512(seed))
    h[0] &= 248
    h[31] &= 127
    h[31] |= 64
    a = int.from_bytes(h[:32], "little")
    prefix = bytes(h[32:])
    pk = _pt_encode(_pt_mul(_BASE_PT, a))

    r = int.from_bytes(_sha512(prefix + msg), "little") % _L
    r_enc = _pt_encode(_pt_mul(_BASE_PT, r))
    k = int.from_bytes(_sha512(r_enc + pk + msg), "little") % _L
    s = (r + k * a) % _L
    return r_enc + s.to_bytes(32, "little")


def ed25519_verify(pubkey: bytes, msg: bytes, sig: bytes) -> bool:
    """Strict RFC 8032 Section 5.1.7 verification (rejects S >= L and non-canonical points)."""
    if len(pubkey) != 32 or len(sig) != 64:
        return False
    r_bytes = sig[:32]
    s = int.from_bytes(sig[32:], "little")
    if s < 0 or s >= _L:
        return False
    a_pt = _pt_decode(pubkey)
    r_pt = _pt_decode(r_bytes)
    if a_pt is None or r_pt is None:
        return False
    k = int.from_bytes(_sha512(r_bytes + pubkey + msg), "little") % _L
    lhs = _pt_mul(_BASE_PT, s)
    rhs = _pt_add(r_pt, _pt_mul(a_pt, k))
    return hmac.compare_digest(_pt_encode(lhs), _pt_encode(rhs))


# =========================================================================
# Canonical Claim JSON & Media Provenance Verification API
# =========================================================================
def canonical_claim_bytes(claim: dict[str, Any]) -> bytes:
    """Serialize a validated provenance claim dict into exact signed UTF-8 JSON bytes."""
    ordered = {k: claim[k] for k in CLAIM_KEY_ORDER}
    return json.dumps(ordered, separators=(",", ":"), ensure_ascii=True).encode("utf-8")


def sign_claim_dict(seed: bytes, claim: dict[str, Any]) -> dict[str, Any]:
    """Sign a canonical claim dict and return the sidecar dict `{"claim": ..., "sig": ...}`."""
    claim_bytes = canonical_claim_bytes(claim)
    sig_hex = ed25519_sign(seed, claim_bytes).hex()
    return {"claim": {k: claim[k] for k in CLAIM_KEY_ORDER}, "sig": sig_hex}


def _make_result(
    *,
    verified: bool,
    status: str,
    reason: str,
    claim: dict[str, Any] | None = None,
    sha256_match: bool = False,
    size_match: bool = False,
    sig_valid: bool = False,
    pubkey_match: bool = False,
    actual_sha256: str | None = None,
    actual_size: int | None = None,
    claimed_sha256: str | None = None,
    pubkey: str | None = None,
    sig: str | None = None,
) -> dict[str, Any]:
    return {
        "verified": bool(verified),
        "status": status,
        "reason": reason,
        "claim": claim,
        "sha256_match": bool(sha256_match),
        "size_match": bool(size_match),
        "sig_valid": bool(sig_valid),
        "pubkey_match": bool(pubkey_match),
        "actual_sha256": actual_sha256,
        "actual_size": actual_size,
        "claimed_sha256": claimed_sha256,
        "pubkey": pubkey,
        "sig": sig,
    }


def _normalize_pubkey_hex(pubkey_hex: str | None) -> tuple[str | None, str | None]:
    """Return `(normalized_lower_hex_or_None, error_reason_or_None)`."""
    if pubkey_hex is None:
        return None, None
    s = str(pubkey_hex).strip()
    if not s:
        return None, None
    if not _HEX64_RE.match(s):
        return None, "invalid_pubkey"
    return s.lower(), None


def _parse_and_validate_sidecar(sidecar_text: str) -> tuple[dict[str, Any] | None, str | None, str | None]:
    """Return `(claim_dict, sig_hex_lower, error_reason_or_None)`."""
    try:
        doc = json.loads(sidecar_text)
    except Exception:
        return None, None, "invalid_sidecar_json"
    if not isinstance(doc, dict):
        return None, None, "invalid_sidecar_json"
    claim = doc.get("claim")
    sig = doc.get("sig")
    if not isinstance(claim, dict) or not isinstance(sig, str):
        return None, None, "invalid_schema"
    if set(claim.keys()) != EXPECTED_CLAIM_KEYS:
        return None, None, "invalid_schema"
    if claim.get("schema") != SCHEMA_ID:
        return None, None, "invalid_schema"
    if not isinstance(claim.get("camera"), str) or not claim["camera"]:
        return None, None, "invalid_schema"
    if not isinstance(claim.get("fw"), str) or not claim["fw"]:
        return None, None, "invalid_schema"
    if not isinstance(claim.get("file"), str) or not claim["file"]:
        return None, None, "invalid_schema"
    if type(claim.get("size")) is not int or claim["size"] < 0:
        return None, None, "invalid_schema"
    if type(claim.get("utc")) is not int or claim["utc"] < 0:
        return None, None, "invalid_schema"
    sha_s = claim.get("sha256")
    pub_s = claim.get("pubkey")
    if not isinstance(sha_s, str) or not _HEX64_RE.match(sha_s):
        return None, None, "invalid_schema"
    if not isinstance(pub_s, str) or not _HEX64_RE.match(pub_s):
        return None, None, "invalid_schema"
    if not _HEX128_RE.match(sig):
        return None, None, "invalid_schema"
    ordered_claim = {k: claim[k] for k in CLAIM_KEY_ORDER}
    return ordered_claim, sig.lower(), None


def _verify_digest_against_sidecar(
    actual_size: int,
    actual_sha256: str,
    sidecar_text: str,
    pubkey_hex: str | None = None,
) -> dict[str, Any]:
    exp_pk, pk_err = _normalize_pubkey_hex(pubkey_hex)
    if pk_err is not None:
        return _make_result(
            verified=False,
            status="ERROR",
            reason=pk_err,
            actual_sha256=actual_sha256,
            actual_size=actual_size,
        )

    claim, sig_hex, sc_err = _parse_and_validate_sidecar(sidecar_text)
    if sc_err is not None or claim is None or sig_hex is None:
        return _make_result(
            verified=False,
            status="ERROR",
            reason=sc_err or "invalid_sidecar_json",
            actual_sha256=actual_sha256,
            actual_size=actual_size,
        )

    claimed_sha = claim["sha256"].lower()
    claimed_pk = claim["pubkey"].lower()
    size_match = (actual_size == claim["size"])
    sha256_match = hmac.compare_digest(actual_sha256.lower(), claimed_sha)
    pubkey_match = True if exp_pk is None else hmac.compare_digest(claimed_pk, exp_pk)

    verify_pk_hex = exp_pk if exp_pk is not None else claimed_pk
    claim_bytes = canonical_claim_bytes(claim)
    sig_valid = ed25519_verify(bytes.fromhex(verify_pk_hex), claim_bytes, bytes.fromhex(sig_hex))

    verified = bool(size_match and sha256_match and pubkey_match and sig_valid)
    if verified:
        reason = "ok"
        status = "VERIFIED AUTHENTIC"
    else:
        status = "TAMPERED"
        if not pubkey_match:
            reason = "pubkey_mismatch"
        elif not sha256_match and not sig_valid:
            reason = "sha256_and_signature_mismatch"
        elif not size_match:
            reason = "size_mismatch"
        elif not sha256_match:
            reason = "sha256_mismatch"
        else:
            reason = "invalid_signature"

    return _make_result(
        verified=verified,
        status=status,
        reason=reason,
        claim=claim,
        sha256_match=sha256_match,
        size_match=size_match,
        sig_valid=sig_valid,
        pubkey_match=pubkey_match,
        actual_sha256=actual_sha256.lower(),
        actual_size=actual_size,
        claimed_sha256=claimed_sha,
        pubkey=claimed_pk,
        sig=sig_hex,
    )


def verify_bytes_provenance(
    media_bytes: bytes,
    sidecar_text: str,
    pubkey_hex: str | None = None,
) -> dict[str, Any]:
    """Verify in-memory media bytes against a `.prov.json` sidecar text."""
    actual_sha = hashlib.sha256(media_bytes).hexdigest()
    return _verify_digest_against_sidecar(
        actual_size=len(media_bytes),
        actual_sha256=actual_sha,
        sidecar_text=sidecar_text,
        pubkey_hex=pubkey_hex,
    )


def verify_media_provenance(
    media_path: str | Path,
    sidecar_path: str | Path,
    pubkey_hex: str | None = None,
) -> dict[str, Any]:
    """Stream-hash `media_path` and verify its RFC 8032 Ed25519 `.prov.json` sidecar."""
    mp = Path(media_path)
    sp = Path(sidecar_path)
    if not mp.is_file():
        return _make_result(verified=False, status="ERROR", reason="media_not_found")
    if not sp.is_file():
        return _make_result(verified=False, status="ERROR", reason="sidecar_not_found")

    try:
        sidecar_text = sp.read_text(encoding="utf-8")
    except Exception:
        return _make_result(verified=False, status="ERROR", reason="sidecar_unreadable")

    h = hashlib.sha256()
    total = 0
    try:
        with mp.open("rb") as f:
            while True:
                chunk = f.read(_CHUNK_SIZE)
                if not chunk:
                    break
                h.update(chunk)
                total += len(chunk)
    except Exception:
        return _make_result(verified=False, status="ERROR", reason="media_unreadable")

    return _verify_digest_against_sidecar(
        actual_size=total,
        actual_sha256=h.hexdigest(),
        sidecar_text=sidecar_text,
        pubkey_hex=pubkey_hex,
    )


def _load_pubkey_arg(raw_arg: str | None) -> str | None:
    if not raw_arg:
        return None
    cand = Path(raw_arg)
    if cand.is_file():
        return cand.read_text(encoding="utf-8").strip()
    return raw_arg.strip()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Verify Sony a7C II local RFC 8032 Ed25519 + SHA-256 capture provenance sidecar."
    )
    ap.add_argument("media", help="Path to captured media file (.JPG, .ARW, .HIF, .MP4, .MOV)")
    ap.add_argument(
        "sidecar",
        nargs="?",
        default=None,
        help="Path to .prov.json sidecar (defaults to <media>.prov.json)",
    )
    ap.add_argument(
        "--pubkey",
        default=None,
        help="Optional expected 64-hex Ed25519 public key or path to PROV_PUB.KEY",
    )
    ap.add_argument("--json", action="store_true", help="Emit full machine-readable JSON result")
    args = ap.parse_args(argv)

    media_p = Path(args.media)
    sidecar_p = Path(args.sidecar) if args.sidecar else Path(str(media_p) + ".prov.json")
    pk_hex = _load_pubkey_arg(args.pubkey)
    res = verify_media_provenance(media_p, sidecar_p, pubkey_hex=pk_hex)

    if args.json:
        print(json.dumps(res, indent=2))
    else:
        c = res.get("claim") or {}
        print(
            f"[{res['status']}] reason={res['reason']} "
            f"sha256_match={res['sha256_match']} sig_valid={res['sig_valid']} "
            f"pubkey_match={res['pubkey_match']}"
        )
        if c:
            print(
                f"  camera={c.get('camera')} fw={c.get('fw')} file={c.get('file')} "
                f"size={c.get('size')} utc={c.get('utc')} pubkey={c.get('pubkey')}"
            )

    if res["verified"]:
        return 0
    return 2 if res["status"] == "ERROR" else 1


if __name__ == "__main__":
    raise SystemExit(main())
