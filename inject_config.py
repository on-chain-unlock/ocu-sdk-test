#!/usr/bin/env python3
"""OCU CoreSDK 2.0.0 manufacturer provisioning (standalone).

Personalize a fresh DLL/.so with fixed OCUCFG1 slots. The optional legacy
XOR transformation (enabled by default for compatibility) is obfuscation,
not encryption: protect the binary and configuration as credentials.
Never print values. Use --config rather than --key on the command line.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import stat
import sys
import tempfile

# Widths NOT including the label or the permanent C terminator.
SLOTS = {
    "serial_number": (b"OCUCFG1|SERIAL|", b"@@SERIAL_NUMBER@@", 64),
    "device_key": (b"OCUCFG1|KEY|", b"@@DEVICE_KEY@@", 128),
    "rpc_url": (b"OCUCFG1|RPC|", b"@@RPC_URL@@", 128),
    "collection_id": (b"OCUCFG1|COLLECTION|", b"@@COLLECTION_ID@@", 32),
}
XOR_MARKER = b"__XOR_ACTIVE__"


def derive_xor_key(key_name: str, length: int = 16) -> bytes:
    return hashlib.sha256(key_name.encode("ascii")).digest()[:length]


def transform(value: bytes, field: str, decode: bool = False) -> bytes:
    key = derive_xor_key(field)
    direction = -1 if decode else 1
    return bytes(((b - 1 + direction * key[i % 16]) % 255) + 1
                 for i, b in enumerate(value))


def validate(field, value):
    if not isinstance(value, str) or not value or value.startswith("@") or any(
            not 33 <= ord(c) <= 126 for c in value):
        raise ValueError(f"{field}: invalid or empty value (printable ASCII, no spaces)")
    if field == "collection_id" and (not re.fullmatch(r"[0-9]+", value) or
            len(value) > 10 or not 1 <= int(value) <= 0xffffffff):
        raise ValueError("collection_id: expected nonzero uint32")
    raw = value.encode("ascii")
    if len(raw) > SLOTS[field][2]:
        raise ValueError(f"{field}: exceeds slot capacity ({SLOTS[field][2]} bytes)")
    return raw


def locate(data, field):
    label, _, width = SLOTS[field]
    if data.count(label) != 1:
        raise ValueError(f"{field}: OCUCFG1 slot missing or ambiguous; use a clean 2.0.0 binary")
    pos = data.index(label) + len(label)
    if pos + width >= len(data) or data[pos + width] != 0:
        raise ValueError(f"{field}: incorrect slot size or terminator; rebuild SDK")
    return pos, width


def is_pristine(raw, field):
    return raw == SLOTS[field][1].ljust(SLOTS[field][2], b"@")


def xor_location(data):
    if data.count(XOR_MARKER) != 1:
        raise ValueError("XOR marker missing or ambiguous; use a clean 2.0.0 binary")
    pos = data.index(XOR_MARKER) + len(XOR_MARKER)
    if pos >= len(data) or data[pos] not in (0, 1):
        raise ValueError("Invalid XOR marker flag; rebuild SDK")
    return pos, bool(data[pos])


def decode_slot(raw, field, xor_active):
    encoded, _, padding = raw.partition(b"\0")
    if not encoded or any(padding):
        raise ValueError(f"{field}: malformed slot padding; rebuild SDK")
    if xor_active and encoded.startswith(b"@"):
        raise ValueError(f"{field}: obfuscated value conflicts with SDK placeholder check")
    plain = transform(encoded, field, decode=True) if xor_active else encoded
    try:
        return validate(field, plain.decode("ascii"))
    except UnicodeError:
        raise ValueError(f"{field}: invalid slot encoding; rebuild SDK") from None


def load_config_file(path: str) -> dict:
    result = {}
    with open(path, "r", encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            key, sep, value = line.partition("=")
            key = key.strip()
            if not sep or not key or key in result:
                raise ValueError(f"Malformed or duplicate config entry at line {number}")
            result[key] = value.strip()
    return result


def prepare(original, values, skip_xor=False):
    # Legacy CLI/config compatibility: factory PIN was deliberately removed.
    # Accept the field but never write it to the binary.
    requested = {field: validate(field, values[field]) for field in SLOTS if field in values}
    if not requested:
        raise ValueError("No recognized configuration fields provided")
    positions = {field: locate(original, field) for field in SLOTS}
    xor_pos, was_xor = xor_location(original)
    want_xor = not skip_xor
    populated = set()
    for field, (pos, width) in positions.items():
        raw = original[pos:pos+width]
        if not is_pristine(raw, field):
            decode_slot(raw, field, was_xor)
            populated.add(field)
    # The flag is global. Changing the mode on a partly personalized DLL
    # would silently misdecode previous values. Never overwrite filled slots.
    if populated and was_xor != want_xor:
        raise ValueError("Existing configuration uses a different XOR mode; use a fresh binary")
    if was_xor and not want_xor:
        raise ValueError("XOR is already active; use a fresh binary for --no-xor")
    for field in requested:
        if field in populated:
            raise ValueError(f"{field}: already injected; use a fresh binary")
    updated = bytearray(original)
    for field, plain in requested.items():
        pos, width = positions[field]
        encoded = transform(plain, field) if want_xor else plain
        if want_xor and encoded.startswith(b"@"):
            # Storage.hpp treats a leading @ as a placeholder before decode.
            # Never silently create an unreadable key or serial.
            raise ValueError(f"{field}: XOR conflicts with SDK placeholder check; use --no-xor on a clean binary")
        updated[pos:pos+width] = encoded.ljust(width, b"\0")
    updated[xor_pos] = int(want_xor)
    if len(updated) != len(original):
        raise ValueError("Unexpected binary size change")
    flag_pos, active = xor_location(updated)
    if flag_pos != xor_pos or active != want_xor:
        raise ValueError("XOR marker verification failed")
    for field in requested:
        pos, width = locate(updated, field)
        if (pos, width) != positions[field] or decode_slot(updated[pos:pos+width], field, active) != requested[field]:
            raise ValueError(f"{field}: round-trip verification failed")
    return updated, tuple(requested), active


def atomic_write(path, data, mode):
    fd, temp = tempfile.mkstemp(prefix=".ocu-provision-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        if os.name == "posix":
            os.chmod(temp, (stat.S_IMODE(mode) & 0o700) | 0o600)
        os.replace(temp, path)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)


def inject(so_path: str, values: dict, dry_run: bool = False,
           skip_xor: bool = False, *, backup: bool = False) -> bool:
    path = Path(so_path)
    if path.is_symlink() or not path.is_file():
        raise ValueError("Target must be a regular DLL or shared library, not a symlink")
    original = path.read_bytes()
    updated, fields, active = prepare(original, values, skip_xor)
    if "default_pin" in values:
        print("  [SKIP] default_pin — legacy option accepted; set PIN via signed whitelist")
    if not dry_run:
        if backup:
            flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0)
            for index in range(10000):
                dest = path.with_name(path.name + ".orig" + (f".{index}" if index else ""))
                try:
                    fd = os.open(dest, flags, 0o600)
                    break
                except FileExistsError:
                    continue
            else:
                raise ValueError("Too many existing backups")
            with os.fdopen(fd, "wb") as handle:
                handle.write(original)
                handle.flush()
                os.fsync(handle.fileno())
            print(f"Backup: {dest.name}")
        if path.read_bytes() != original:
            raise ValueError("Target changed during validation; no injection performed")
        atomic_write(path, updated, path.stat().st_mode)
        if path.read_bytes() != updated:
            raise OSError("Written binary could not be verified")
    for field in fields:
        print(f"  [OK] {field}: validated and round-trip checked")
    print("  [XOR] " + ("obfuscation active" if active else "disabled (--no-xor)"))
    print("  [DRY RUN] No changes written." if dry_run else "  Binary updated and verified.")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--so", required=True, help="Path to SDK DLL or .so copy")
    parser.add_argument("--config", help="private key=value configuration file")
    parser.add_argument("--serial", help="serial_number")
    parser.add_argument("--key", help="device_key (prefer --config)")
    parser.add_argument("--rpc", help="rpc_url")
    parser.add_argument("--collection", help="collection_id")
    parser.add_argument("--pin", help="legacy option accepted but ignored; PIN is set via signed whitelist")
    parser.add_argument("--backup", action="store_true", help="create .orig without overwriting an existing backup")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--no-xor", action="store_true", help="disable legacy obfuscation (all fields in plaintext)")
    args = parser.parse_args()
    try:
        values = load_config_file(args.config) if args.config else {}
        for arg, key in [("serial", "serial_number"), ("key", "device_key"),
                         ("rpc", "rpc_url"), ("collection", "collection_id"), ("pin", "default_pin")]:
            value = getattr(args, arg)
            if value is not None:
                values[key] = value
        inject(args.so, values, dry_run=args.dry_run, skip_xor=args.no_xor, backup=args.backup)
        return 0
    except (ValueError, UnicodeError) as error:
        # Only internally generated validation labels: Unicode exceptions could
        # include content, so suppress their details.
        print("[ERROR] " + ("Configuration is not valid UTF-8/ASCII" if isinstance(error, UnicodeError) else str(error)), file=sys.stderr)
        return 1
    except OSError:
        print("[ERROR] File operation failed; check paths, permissions, backup and whether the DLL is in use.", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
