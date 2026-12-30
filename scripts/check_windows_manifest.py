#!/usr/bin/env python3
"""Validate the embedded Windows EXE manifest without executing the program."""
import argparse
import ctypes
from ctypes import wintypes
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
ASM1 = "urn:schemas-microsoft-com:asm.v1"
ASM3 = "urn:schemas-microsoft-com:asm.v3"
COMPAT = "urn:schemas-microsoft-com:compatibility.v1"


def verify_manifest(raw, version):
    # Some resource compilers append a string terminator to UTF-8 resources.
    if not raw.startswith((b"\xff\xfe", b"\xfe\xff")):
        raw = raw.rstrip(b"\x00")
    root = ET.fromstring(raw)
    def one(path):
        matches = root.findall(path)
        if len(matches) != 1:
            raise ValueError(f"Expected one manifest element {path}, got {len(matches)}")
        return matches[0]
    if root.tag != f"{{{ASM1}}}assembly" or root.get("manifestVersion") != "1.0":
        raise ValueError("Invalid manifest assembly")
    identity = one(f"{{{ASM1}}}assemblyIdentity")
    if (identity.get("name"), identity.get("version"), identity.get("type")) != (
            "QtParentalControl.Server", version + ".0", "win32"):
        raise ValueError(f"Unexpected manifest identity: {identity.attrib}")
    level = one(f"{{{ASM3}}}trustInfo/{{{ASM3}}}security/{{{ASM3}}}requestedPrivileges/{{{ASM3}}}requestedExecutionLevel")
    if (level.get("level"), level.get("uiAccess")) != ("asInvoker", "false"):
        raise ValueError(f"Unexpected manifest UAC: {level.attrib}")
    os_ids = root.findall(f"{{{COMPAT}}}compatibility/{{{COMPAT}}}application/{{{COMPAT}}}supportedOS")
    if "{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}" not in {item.get("Id", "").lower() for item in os_ids}:
        raise ValueError("Windows 10/11 compatibility ID missing")


def read_embedded_manifest(path):
    if sys.platform != "win32":
        raise OSError("PE resource readback uses the Windows resource API")
    # LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE: no code execution.
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    handle = wintypes.HANDLE
    def bind(name, result, *args):
        f = getattr(k, name)
        f.restype, f.argtypes = result, args
        return f
    load = bind("LoadLibraryExW", handle, wintypes.LPCWSTR, handle, wintypes.DWORD)
    find = bind("FindResourceW", handle, handle, ctypes.c_void_p, ctypes.c_void_p)
    size = bind("SizeofResource", wintypes.DWORD, handle, handle)
    load_resource = bind("LoadResource", handle, handle, handle)
    lock = bind("LockResource", ctypes.c_void_p, handle)
    free = bind("FreeLibrary", wintypes.BOOL, handle)
    module = load(str(Path(path).resolve()), None, 0x02 | 0x20)
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        # MAKEINTRESOURCE(1), RT_MANIFEST (24).
        resource = find(module, ctypes.c_void_p(1), ctypes.c_void_p(24))
        if not resource:
            raise ctypes.WinError(ctypes.get_last_error())
        count = size(module, resource)
        if not 0 < count <= 1024 * 1024:
            raise ValueError(f"Invalid manifest resource size {count}")
        data = load_resource(module, resource)
        if not data:
            raise ctypes.WinError(ctypes.get_last_error())
        pointer = lock(data)
        if not pointer:
            raise ValueError("Cannot lock manifest resource")
        return ctypes.string_at(pointer, count)
    finally:
        free(module)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, nargs="+")
    args = parser.parse_args()
    version = (ROOT / "VERSION.txt").read_text().strip()
    try:
        for path in args.exe:
            verify_manifest(read_embedded_manifest(path), version)
            print(f"{path}: embedded RT_MANIFEST #1, {version}, asInvoker, uiAccess=false, Windows compatibility: PASS")
    except (OSError, ValueError, ET.ParseError) as error:
        print(f"Manifest check failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
