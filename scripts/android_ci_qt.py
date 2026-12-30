#!/usr/bin/env python3
"""Install/verify matching Qt host + Android arm64 kits for Linux CI.

Qt Android 6.7+ is published in all_os, not the legacy linux_x64
Android repository. Only the matching Linux desktop host kit uses linux.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys


def commands(version, output):
    if not re.fullmatch(r"6\.11\.[0-9]+", version):
        raise ValueError("Expected an exact Qt 6.11 patch version")
    aqt = [sys.executable, "-m", "aqt"]
    return {
        "qt-arch.txt": aqt + ["list-qt", "all_os", "android", "--arch", version],
        "qt-host.txt": aqt + ["install-qt", "linux", "desktop", version, "linux_gcc_64",
                             "--outputdir", str(output)],
        "qt-android.txt": aqt + ["install-qt", "all_os", "android", version, "android_arm64_v8a",
                                "--outputdir", str(output)],
    }


def logged_run(args, log, *, diagnostic=False):
    # List-qt is diagnostic only. The exact install and kit verification
    # must succeed; a metadata-listing bug must not stop the install attempt.
    print("+", " ".join(map(str, args)), flush=True)
    with log.open("w", encoding="utf-8") as stream:
        try:
            with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, encoding="utf-8", errors="replace") as process:
                for line in process.stdout:
                    stream.write(line)
                    print(line, end="", flush=True)
                code = process.wait()
        except OSError as e:
            stream.write(str(e) + "\n")
            raise
    if code:
        if diagnostic:
            print(f"Notice: architecture listing failed ({code}); attempting exact install.", flush=True)
        else:
            raise subprocess.CalledProcessError(code, args)


def verify_kits(output, version):
    host = output / version / "gcc_64"
    target = output / version / "android_arm64_v8a"
    files = [host / "bin/qmake", host / "lib/cmake/Qt6/Qt6Config.cmake",
             target / "lib/cmake/Qt6/qt.toolchain.cmake",
             target / "lib/cmake/Qt6/Qt6Config.cmake"]
    files += [target / f"lib/libQt6{module}_arm64-v8a.so" for module in ("Core", "Gui", "Widgets", "Network")]
    for f in files:
        if not f.is_file() or f.stat().st_size == 0:
            raise ValueError(f"Missing/empty Qt SDK file: {f}")
    actual = subprocess.check_output([str(host / "bin/qmake"), "-query", "QT_VERSION"],
                                     encoding="utf-8", timeout=60).strip()
    if actual != version:
        raise ValueError(f"Host Qt version mismatch: {actual} (expected {version})")
    # Check target package metadata without running target executables.
    version_file = target / "lib/cmake/Qt6/Qt6ConfigVersion.cmake"
    if not version_file.is_file():
        raise ValueError(f"Missing target Qt version metadata: {version_file}")
    # Qt may wrap Qt6ConfigVersionImpl.cmake instead of storing PACKAGE_VERSION
    # directly. CMake below also requests an exact version for the CI build.
    print(f"Verified Qt host: {host}\nVerified Qt Android arm64: {target}", flush=True)
    return {"QT_HOST_PATH": host, "QT_ROOT_DIR": target}


def prepare(version, output, logs):
    output = Path(output).resolve()
    logs = Path(logs).resolve()
    logs.mkdir(parents=True, exist_ok=True)
    for name, args in commands(version, output).items():
        logged_run(args, logs / name, diagnostic=name == "qt-arch.txt")
    return verify_kits(output, version)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--logs", required=True, type=Path)
    args = parser.parse_args()
    try:
        env = prepare(args.version, args.output, args.logs)
        if os.environ.get("GITHUB_ENV"):
            with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as out:
                for key, value in env.items():
                    out.write(f"{key}={value}\n")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"Qt SDK installation failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
