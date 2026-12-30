#!/usr/bin/env python3
"""Verify/install exact Android build packages after setup-android (Linux CI)."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


def sdkmanager(sdk):
    # Prefer the requested SDK, not a stale sdkmanager elsewhere on PATH.
    tools = sdk / "cmdline-tools"
    candidates = [tools / "22.0/bin/sdkmanager", tools / "latest/bin/sdkmanager"]
    candidates += sorted(tools.glob("*/bin/sdkmanager"), reverse=True)
    found = shutil.which("sdkmanager")
    if found:
        candidates.append(Path(found))
    for candidate in candidates:
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate.resolve()
    raise ValueError(f"No executable sdkmanager found in {tools} or PATH")


def prepare(sdk, api, build_tools, ndk):
    sdk = Path(sdk).resolve()
    for value, pattern in ((api, r"[0-9]+"), (build_tools, r"[0-9]+\.[0-9]+\.[0-9]+"),
                           (ndk, r"[0-9]+\.[0-9]+\.[0-9]+")):
        if not re.fullmatch(pattern, value):
            raise ValueError(f"Invalid SDK version: {value}")
    manager = sdkmanager(sdk)
    print(f"SDK root: {sdk}\nsdkmanager: {manager}", flush=True)
    # The setup action accepts SDK licenses before this step.
    cmd = [str(manager), f"--sdk_root={sdk}"]
    subprocess.run([*cmd, "--version"], check=True, timeout=120)
    subprocess.run([*cmd, "platform-tools", f"platforms;android-{api}",
                    f"build-tools;{build_tools}", f"ndk;{ndk}"], check=True, timeout=1800)
    build = sdk / "build-tools" / build_tools
    ndk_root = sdk / "ndk" / ndk
    required = (sdk / "platforms" / f"android-{api}" / "android.jar",
                build / "aapt", build / "apksigner", sdk / "platform-tools/adb",
                ndk_root / "build/cmake/android.toolchain.cmake",
                ndk_root / "toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf",
                ndk_root / "source.properties")
    for path in required:
        if not path.is_file() or path.stat().st_size == 0:
            raise ValueError(f"Missing/empty SDK file: {path}")
    for path in (build / "aapt", build / "apksigner", sdk / "platform-tools/adb", required[-2]):
        if not os.access(path, os.X_OK):
            raise ValueError(f"SDK tool is not executable: {path}")
    props = required[-1].read_text(encoding="utf-8")
    if not re.search(r"^Pkg\.Revision\s*=\s*" + re.escape(ndk) + r"\s*$", props, re.M):
        raise ValueError(f"NDK Pkg.Revision does not match {ndk}")
    print(f"Android SDK {api}, build-tools {build_tools}, NDK {ndk}: verified")
    return {"ANDROID_HOME": sdk, "ANDROID_SDK_ROOT": sdk, "ANDROID_NDK_ROOT": ndk_root}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--api", required=True)
    parser.add_argument("--build-tools", required=True)
    parser.add_argument("--ndk", required=True)
    parser.add_argument("--sdk", default=os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME"))
    args = parser.parse_args()
    try:
        if not args.sdk:
            raise ValueError("Android SDK root not set; run setup-android first")
        env = prepare(args.sdk, args.api, args.build_tools, args.ndk)
        if os.environ.get("GITHUB_ENV"):
            with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as out:
                for key, value in env.items():
                    out.write(f"{key}={value}\n")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"Android SDK preparation failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
