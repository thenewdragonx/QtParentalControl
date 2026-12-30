#!/usr/bin/env python3
"""Reproducible, isolated CMake builds; no installation, deployment or signing."""
import argparse
import json
import os
from pathlib import Path
import shutil
import re
import platform
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MODES = ("core", "desktop", "android-client", "android-server")

def parse(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--mode", choices=MODES, required=True)
    for name in ("qt", "host-qt", "sdk", "ndk", "build-dir"):
        p.add_argument("--"+name, type=Path)
    p.add_argument("--generator")
    p.add_argument("--config", choices=("Debug", "Release"), default="Release")
    p.add_argument("--jobs", type=int)
    p.add_argument("--native-vault", action="store_true", help="Build (not run) native vault smoke test")
    action=p.add_mutually_exclusive_group()
    action.add_argument("--dry-run", action="store_true", help="Print argument arrays without changing files")
    action.add_argument("--check-only", action="store_true", help="Report missing tools and kit files; do not build")
    a = p.parse_args(argv)
    android = a.mode.startswith("android-")
    if a.mode != "core" and not a.qt:
        p.error("--qt is required for Qt builds")
    if a.mode == "core" and a.qt:
        p.error("--qt is unnecessary in core mode")
    if android and not all((a.host_qt, a.sdk, a.ndk)):
        p.error("Android modes require --host-qt, --sdk and --ndk")
    if not android and any((a.host_qt, a.sdk, a.ndk)):
        p.error("Android SDK options require Android mode")
    if a.native_vault and a.mode != "desktop":
        p.error("--native-vault requires desktop mode")
    if a.jobs is not None and a.jobs < 1:
        p.error("--jobs must be positive")
    for name in ("qt", "host_qt", "sdk", "ndk", "build_dir"):
        value = getattr(a, name)
        if value is not None:
            setattr(a, name, value.expanduser().resolve())
    if a.build_dir is None:
        a.build_dir = ROOT/"build-local"/(a.mode+"-"+a.config.lower())
    return a

def commands(a):
    android = a.mode.startswith("android-")
    b = str(a.build_dir)
    config = ["cmake", "-S", str(ROOT), "-B", b]
    if a.generator:
        config += ["-G", a.generator]
    config += ["-DCMAKE_BUILD_TYPE="+a.config,
               "-DCORE_ONLY="+("ON" if a.mode == "core" else "OFF"),
               "-DBUILD_TESTING="+("OFF" if android else "ON"),
               "-DQPC_BUILD_DESKTOP_CLIENT="+("ON" if a.mode == "desktop" else "OFF"),
               "-DQPC_NATIVE_VAULT_TESTS="+("ON" if a.native_vault else "OFF")]
    if a.qt:
        config += ["-DCMAKE_PREFIX_PATH="+str(a.qt), "-DQt6_DIR="+str(a.qt/"lib/cmake/Qt6")]
    if android:
        config += ["-DCMAKE_TOOLCHAIN_FILE="+str(a.qt/"lib/cmake/Qt6/qt.toolchain.cmake"),
                   "-DQT_HOST_PATH="+str(a.host_qt), "-DANDROID_SDK_ROOT="+str(a.sdk),
                   "-DANDROID_NDK_ROOT="+str(a.ndk), "-DQT_ANDROID_BUILD_ALL_ABIS=OFF",
                   "-DQPC_ANDROID_ROLE="+("CLIENT" if a.mode == "android-client" else "SERVER")]
    build = ["cmake", "--build", b, "--config", a.config]
    if a.jobs:
        build += ["--parallel", str(a.jobs)]
    if android:
        build += ["--target", "apk"]
    return [config, build] if android else [config, build,
        ["ctest","--test-dir",b,"-C",a.config,"--output-on-failure","--no-tests=error"]]

def execution_environment(a):
    env=os.environ.copy()
    if a.mode.startswith("android-"):
        env.update(ANDROID_SDK_ROOT=str(a.sdk), ANDROID_HOME=str(a.sdk), ANDROID_NDK_ROOT=str(a.ndk))
    elif a.mode=="desktop" and os.name=="nt":
        # CTest launches unpackaged executables. Resolve Qt DLLs from the
        # selected kit (and not another Qt installation on PATH).
        env["PATH"]=str(a.qt/"bin")+os.pathsep+env.get("PATH","")
    return env

def probe(a):
    """Read-only preflight. Existence/version checks are not a build guarantee."""
    checks=[]
    env=execution_environment(a)
    def item(name,ok,detail,required=True):
        checks.append({"name":name,"status":"ok" if ok else ("missing" if required else "warning"),"detail":detail})
    def tool(name,command,minimum=None,required=True):
        executable=shutil.which(str(command[0]),path=env.get("PATH"))
        if not executable:
            item(name,False,"executable not found",required);return
        try:
            r=subprocess.run([executable,*command[1:]],env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                             text=True,encoding="utf-8",errors="replace",timeout=10,check=False)
            lines=r.stdout.splitlines()
            detail=lines[0][:240] if lines else "no version output"
            version=re.search(r"(?<![0-9])([0-9]+)\.([0-9]+)(?:\.([0-9]+))?",r.stdout)
            enough=minimum is None or (version is not None and
                      tuple(int(x or 0) for x in version.groups())>=minimum)
            item(name,r.returncode==0 and enough,detail,required)
        except (OSError,subprocess.TimeoutExpired) as e:
            item(name,False,type(e).__name__,required)
    def file(name,p,required=True):
        item(name,p.is_file(),str(p),required)
    def directory(name,p,required=True):
        item(name,p.is_dir(),str(p),required)
    android=a.mode.startswith("android-")
    tool("CMake",["cmake","--version"],(3,22,0))
    if not android:tool("CTest",["ctest","--version"],(3,22,0))
    if a.generator and "Ninja" in a.generator:tool("Ninja",["ninja","--version"])
    # The CMake generator/kit selects the actual compiler; do not impose a
    # specific one here (VS can discover MSVC even if cl is not on PATH).
    if not android:
        item("Host C++ compiler (PATH hint)",any(shutil.which(x,path=env.get("PATH"))
             for x in ("cl","g++","clang++","c++")),"CMake must confirm C++20",False)
    if a.qt:
        for module in ("Qt6","Qt6Core","Qt6Widgets","Qt6Network"):
            file(module,a.qt/"lib/cmake"/module/(module+"Config.cmake"))
        if a.mode=="desktop" and platform.system()=="Linux":
            file("Qt6DBus",a.qt/"lib/cmake/Qt6DBus/Qt6DBusConfig.cmake")
        qmake=a.qt/"bin"/("qmake.exe" if os.name=="nt" else "qmake")
        # A CMake-only Qt installation may omit qmake; CMake enforces 6.11.
        tool("Selected kit qmake", [str(qmake),"-query","QT_VERSION"],(6,11,0),False)
    if android:
        file("Qt Android toolchain",a.qt/"lib/cmake/Qt6/qt.toolchain.cmake")
        file("Host Qt",a.host_qt/"lib/cmake/Qt6/Qt6Config.cmake")
        directory("Host Qt bin",a.host_qt/"bin")
        directory("Android SDK platforms",a.sdk/"platforms")
        directory("Android SDK build-tools",a.sdk/"build-tools")
        file("Android NDK toolchain",a.ndk/"build/cmake/android.toolchain.cmake")
        file("Android NDK metadata",a.ndk/"source.properties")
        javaHome=env.get("JAVA_HOME")
        javaBin=Path(javaHome)/"bin" if javaHome else None
        suffix=".exe" if os.name=="nt" else ""
        tool("Java",[str(javaBin/("java"+suffix)) if javaBin else "java","-version"])
        tool("Javac",[str(javaBin/("javac"+suffix)) if javaBin else "javac","-version"])
    return {"project_version":(ROOT/"VERSION.txt").read_text().strip(),
            "mode":a.mode,"host":platform.system()+" "+platform.machine(),
            "ready_for_attempt":all(c["status"]!="missing" for c in checks),
            "checks":checks,"note":"Read-only preflight; CMake/SDK compilation and device tests are separate."}

def validate(a, plan):
    for name in {cmd[0] for cmd in plan}:
        if not shutil.which(name):
            raise ValueError("Executable not found: "+name)
    if a.qt and not (a.qt/"lib/cmake/Qt6/Qt6Config.cmake").is_file():
        raise ValueError("Qt kit not found: "+str(a.qt))
    if a.mode.startswith("android-"):
        for p in (a.host_qt/"bin", a.sdk, a.ndk):
            if not p.is_dir():
                raise ValueError("Directory not found: "+str(p))
        if not (a.qt/"lib/cmake/Qt6/qt.toolchain.cmake").is_file():
            raise ValueError("Qt Android toolchain not found")
    if a.build_dir == ROOT or a.build_dir in ROOT.parents:
        raise ValueError("Build directory must not be the source or its ancestor")

def prepare(a, plan):
    # Reconfigure only a directory previously initialized with identical options.
    # No removal, cache reset or reuse across kits.
    folder = a.build_dir
    marker = folder/"qpc-local-build.json"
    identity = {"mode":a.mode,"configuration":a.config,"command":plan[0]}
    if folder.exists() and not folder.is_dir():
        raise ValueError("Build path is not a directory")
    if folder.exists() and any(folder.iterdir()):
        if not marker.is_file():
            raise ValueError("Nonempty build directory without QPC marker; choose a new directory")
        if json.loads(marker.read_text(encoding="utf-8")) != identity:
            raise ValueError("Build configuration differs; choose a separate directory")
    else:
        folder.mkdir(parents=True, exist_ok=True)
        marker.write_text(json.dumps(identity, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")

def main(argv=None):
    a = parse(argv)
    plan = commands(a)
    if a.dry_run:
        print(json.dumps(plan, ensure_ascii=False, indent=2))
        return 0
    if a.check_only:
        report=probe(a)
        print(json.dumps(report,ensure_ascii=False,indent=2))
        return 0 if report["ready_for_attempt"] else 1
    try:
        validate(a, plan)
        prepare(a, plan)
        env = execution_environment(a)
        for cmd in plan:
            print(json.dumps(cmd, ensure_ascii=False), flush=True)
            subprocess.run(cmd, check=True, env=env)
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f"Build failed: {e}", file=sys.stderr)
        return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
