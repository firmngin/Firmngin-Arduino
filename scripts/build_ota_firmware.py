#!/usr/bin/env python3
"""Build a device firmware image, sign it, and emit the OTA upload payload.

The dashboard (firmnginv1) and the backend (firmnginbe) both require a detached
RSA PKCS#1 v15 + SHA-256 signature next to the firmware, so this script produces
the .sig file with openssl and then verifies that pair against the printed:
  1. produced with the key you gave (--sign-key),
  2. the private key's public half matches the OTA public key inside keys.h, so
     a key/keys.h mismatch is caught locally instead of by the first device.

Usage:
    python3 scripts/build_ota_firmware.py --version 1.0.1 --model esp32:esp32:esp32 \
        --sign-key ota-private.pem --keys-h <sketch folder>/keys.h
    python3 scripts/build_ota_firmware.py --version 1.0.1 --binary .pio/build/esp32dev/firmware.bin \
        --sign-key ota-private.pem --keys-h <sketch folder>/keys.h

The version must already be set in the application (setFirmwareInfo() or the
FIRMNGIN_FIRMWARE_VERSION build flag). The check below fails the run if it is not,
which is what catches the "forgot to bump the version" mistake.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def build(env: str, verbose: bool) -> None:
    command = ["pio", "run", "-e", env]
    result = subprocess.run(command, cwd=ROOT, capture_output=not verbose, text=True)
    if result.returncode != 0:
        if not verbose:
            sys.stdout.write(result.stdout or "")
            sys.stderr.write(result.stderr or "")
        raise SystemExit(f"Build failed: {' '.join(command)}")


def locate_binary(env: str) -> Path:
    binary = ROOT / ".pio" / "build" / env / "firmware.bin"
    if not binary.is_file():
        raise SystemExit(f"Missing {binary} — is the env name right?")
    return binary


def verify_metadata(data: bytes, version: str, board: str, model: str) -> None:
    """The registered values must be the ones compiled into this image."""
    missing = [
        name
        for name, value in (("version", version), ("target_board", board), ("target_model", model))
        if value and value.encode("utf-8") not in data
    ]
    if missing:
        raise SystemExit(
            "Firmware metadata not found in the binary: "
            + ", ".join(missing)
            + "\nSet it in the application (setFirmwareInfo() or the FIRMNGIN_FIRMWARE_* build flags)."
        )


def run_openssl(args: list[str]) -> bytes:
    result = subprocess.run(["openssl", *args], capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(f"OpenSSL failed (openssl {' '.join(args)}): {result.stderr.strip()}")
    return result.stdout.encode("utf-8")


def public_key_from_keys_h(path: Path) -> str:
    m = re.search(
        r"-----BEGIN PUBLIC KEY-----(.*?)-----END PUBLIC KEY-----",
        path.read_text(encoding="utf-8", errors="replace"),
        re.S,
    )
    if not m:
        raise SystemExit(f"keys.h at {path} has no OTA_FIRMWARE_PUBLIC_KEY PEM block.")
    body = "".join(m.group(1).split())
    return body


def public_key_body(pem_text: bytes) -> str:
    pem = pem_text.decode("utf-8", errors="replace")
    m = re.search(r"-----BEGIN PUBLIC KEY-----(.*?)-----END PUBLIC KEY-----", pem, re.S)
    if not m:
        raise SystemExit("openssl did not print a PEM PUBLIC KEY block.")
    return "".join(m.group(1).split())


def sign_firmware(binary: Path, key_path: Path, keys_h_path: Path | None, raw_sig: Path) -> tuple[str, str]:
    """Detached RSA PKCS1v15 + SHA-256 signature; returns its base64 form and PEM public key."""
    if not key_path.is_file():
        raise SystemExit(f"Missing signing key {key_path}")

    derived_pub = run_openssl(["pkey", "-in", str(key_path), "-pubout"])
    if keys_h_path is not None:
        device_pub = public_key_from_keys_h(keys_h_path)
        if public_key_body(derived_pub) != device_pub:
            raise SystemExit(
                f"--sign-key does not pair with the OTA_FIRMWARE_PUBLIC_KEY inside {keys_h_path}.\n"
                "The device would reject the image; use the matching private signing key."
            )

    run_openssl(["dgst", "-sha256", "-sign", str(key_path), "-out", str(raw_sig), str(binary)])
    return base64.b64encode(raw_sig.read_bytes()).decode("ascii"), derived_pub.decode("utf-8")


def verify_signature(binary: Path, raw_sig: Path, derived_pub_pem: str) -> None:
    pub_file = raw_sig.with_suffix(".pub")
    try:
        pub_file.write_text(derived_pub_pem, encoding="utf-8")
        result = subprocess.run(
            ["openssl", "dgst", "-sha256", "-verify", str(pub_file), "-signature", str(raw_sig), str(binary)],
            capture_output=True,
            text=True,
        )
    finally:
        pub_file.unlink(missing_ok=True)
    if result.returncode != 0:
        raise SystemExit(f"Signature self-verification failed: {result.stderr or result.stdout}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--version", required=True, help="firmware version being registered, e.g. 1.0.1")
    parser.add_argument("--env", default="esp32dev", help="PlatformIO environment to build (default: esp32dev)")
    parser.add_argument("--board", default="ESP32", help="target_board as registered on the dashboard (default: ESP32)")
    parser.add_argument("--model", default="", help="target_model as registered on the dashboard")
    parser.add_argument("--binary", help="use an existing firmware.bin instead of building")
    parser.add_argument("--no-verify", action="store_true", help="skip the in-binary metadata check")
    parser.add_argument(
        "--sign-key",
        help="RSA private key PEM. The dashboard upload requires a matching .sig, "
        "so run with this to produce <firmware>.sig next to the binary.",
    )
    parser.add_argument(
        "--keys-h",
        help="keys.h of the sketch, to prove that the signing key pairs with the "
        "device's OTA_FIRMWARE_PUBLIC_KEY (mismatches otherwise surface only when a device refuses the image).",
    )
    parser.add_argument("-v", "--verbose", action="store_true", help="stream the build output")
    args = parser.parse_args()

    binary = Path(args.binary) if args.binary else None
    if binary is None:
        build(args.env, args.verbose)
        binary = locate_binary(args.env)
    if not binary.is_file():
        raise SystemExit(f"Missing {binary}")

    data = binary.read_bytes()
    if not args.no_verify:
        verify_metadata(data, args.version, args.board, args.model)

    payload = {
        "version": args.version,
        "target_board": args.board,
        "target_model": args.model,
        "sha256": hashlib.sha256(data).hexdigest(),
        "size": len(data),
        "binary": str(binary.relative_to(ROOT) if binary.is_relative_to(ROOT) else binary),
    }

    if args.sign_key:
        keys_h_path = Path(args.keys_h) if args.keys_h else None
        with tempfile.TemporaryDirectory(prefix="firmngin-ota-") as tmp:
            raw_sig = Path(tmp) / "sig.raw"
            encoded, derived_pub = sign_firmware(binary, Path(args.sign_key), keys_h_path, raw_sig)
            verify_signature(binary, raw_sig, derived_pub)
            sig_path = binary.with_suffix(binary.suffix + ".sig")
            sig_path.write_text(encoded + "\n", encoding="ascii")
            payload["signature_file"] = str(sig_path)

    sidecar = binary.parent / "ota-payload.json"
    sidecar.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    print(json.dumps(payload, indent=2))
    print(f"\nUpload {payload['binary']} and this payload to the dashboard.", file=sys.stderr)
    if args.sign_key:
        print(f"Signature saved next to the binary — attach it too.", file=sys.stderr)
    print(f"Saved {sidecar}", file=sys.stderr)
    print("firmware_id is generated by the backend on upload.", file=sys.stderr)


if __name__ == "__main__":
    main()
