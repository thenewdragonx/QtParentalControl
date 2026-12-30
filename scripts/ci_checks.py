#!/usr/bin/env python3
"""Fail-closed prerelease checks for real test reports and binary artifacts.

No device actions, no deployment, no external Python dependencies.
Native tool output is captured for the build log; tool failures are fatal.
"""
import argparse
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path, PurePosixPath
from zipfile import ZipFile, BadZipFile

ROOT=Path(__file__).resolve().parents[1]
SSL_LIBRARY=re.compile(r"^(?:libssl|libcrypto|ssleay32|libeay32)(?:[._-].*|[0-9].*)?$",re.I)
ROLES={"CLIENT":("org.qtparentalcontrol.client","parent_client"),
       "SERVER":("org.qtparentalcontrol.server","parent_server_android")}

def require(condition,message):
    if not condition:raise ValueError(message)

def checked_run(args, compact=False):
    result=subprocess.run([str(x) for x in args],check=False,
                          stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                          encoding="utf-8",errors="replace",timeout=120)
    if not compact or result.returncode:
        output=result.stdout[-8000:] if compact else result.stdout
        print(output,end="" if output.endswith("\n") else "\n",flush=True)
    require(result.returncode==0,f"Tool exited {result.returncode}: {args[0]}")
    return result.stdout

def check_ctest(path,expected):
    root=ET.parse(path).getroot()
    cases=root.findall(".//testcase")
    require(expected>0 and len(cases)==expected,f"Expected {expected} tests, got {len(cases)}")
    names=[c.get("name") for c in cases]
    require(all(names) and len(set(names))==len(names),"Missing or duplicate test names")
    for c in cases:
        require(not any(c.find(tag) is not None for tag in ("failure","error","skipped")),
                f"Test did not pass: {c.get('name')}")
        require(c.get("status","run") not in ("notrun","disabled","skipped"),f"Test did not run: {c.get('name')}")
    print(f"CTest: {len(cases)}/{expected} passed")

def deps_from_output(kind,output):
    if kind=="elf":
        # readelf -d: (NEEDED) Shared library: [libQt6Core.so.6]
        return re.findall(r"\(NEEDED\).*?\[([^\]]+)\]",output)
    if kind=="macho":
        # otool -L: a pathname followed by compatibility/current versions.
        return re.findall(r"^\s+(.*?)\s+\(compatibility version ",output,re.M)
    if kind=="pe-gnu":
        return re.findall(r"^\s*DLL Name:\s*(\S+)\s*$",output,re.M|re.I)
    if kind=="pe-msvc":
        return re.findall(r"^\s+([^\s]+\.dll)\s*$",output,re.M|re.I)
    raise ValueError(f"Unknown kind: {kind}")

def is_ssl(name):
    base=re.split(r"[/\\]",name)[-1]
    return bool(SSL_LIBRARY.fullmatch(base))

def verify_imports(kind,output):
    deps=deps_from_output(kind,output)
    require(deps,"No recognized direct dependency entries; refusing a false pass")
    bad=[d for d in deps if is_ssl(d)]
    require(not bad,"OpenSSL direct import(s): "+", ".join(bad))
    print(f"Direct dependency audit: {len(deps)} entries; no OpenSSL library imports")
    return deps

def native(kind,paths,bundle=None,tool=None):
    commands={"elf":["readelf","-d"],"macho":["otool","-L"],
              "pe-gnu":["objdump","-p"],"pe-msvc":["dumpbin","/DEPENDENTS"]}
    cmd=list(commands[kind])
    if tool:cmd[0]=tool
    candidates=list(paths)
    if bundle:
        require(bundle.is_dir(),f"Bundle missing: {bundle}")
        bad=[str(p.relative_to(bundle)) for p in bundle.rglob("*") if p.is_file() and is_ssl(p.name)]
        require(not bad,"Bundled OpenSSL libraries: "+", ".join(bad))
        print("Bundle names: no OpenSSL runtime libraries")
        if kind in ("pe-gnu","pe-msvc"):
            candidates += sorted(p for p in bundle.rglob("*") if p.is_file() and p.suffix.lower()==".dll")
    seen=set()
    for path in candidates:
        require(path.is_file(),f"Binary missing: {path}")
        resolved=path.resolve()
        if resolved in seen:continue
        seen.add(resolved)
        print(f"Inspecting {path}")
        output=checked_run([*cmd,path],compact=True)
        try:
            deps=verify_imports(kind,output)
        except ValueError:
            print(output[:8000])
            raise
        for dep in deps:
            print(f"  {dep}")
    print("Scope: direct imports of inspected binaries and bundle filenames, not full OS transitive dependency proof")

def version_info():
    version=(ROOT/"VERSION.txt").read_text().strip()
    a,b,c=map(int,version.split("."))
    return version,str(a*10000+b*100+c)

def verify_badging(output,role,version=None,code=None):
    expected,main=ROLES[role]
    if version is None:version,code=version_info()
    fields=re.search(r"^package: name='([^']+)' versionCode='([^']+)' versionName='([^']+)'",output,re.M)
    require(fields is not None,"Cannot parse aapt package metadata")
    require(fields.groups()==(expected,code,version),f"APK role/version mismatch: {fields.groups()}")
    require(re.search(r"^sdkVersion:'28'$",output,re.M) is not None,"Expected minimum SDK 28")
    require(re.search(r"^targetSdkVersion:'36'$",output,re.M) is not None,"Expected target SDK 36")
    require(re.search(r"^native-code:\s+'arm64-v8a'\s*$",output,re.M) is not None,"Expected only arm64-v8a")
    permissions=set(re.findall(r"^uses-permission: name='([^']+)'",output,re.M))
    require("android.permission.INTERNET" in permissions,"APK missing INTERNET")
    require("android.permission.ACCESS_LOCAL_NETWORK" in permissions,"APK missing LAN permission declaration")
    if role=="SERVER":
        require("android.permission.FOREGROUND_SERVICE" in permissions,"Server missing foreground service permission")
    else:
        require("android.permission.FOREGROUND_SERVICE" not in permissions,"Client unexpectedly declares foreground service")
    print(f"APK metadata: {expected}, version {version} ({code}), arm64-v8a, SDK 28/36")

def verify_apk_members(z,role):
    members=z.namelist()
    require(len(members)==len(set(members)),"Duplicate APK ZIP member")
    require(z.testzip() is None,"Corrupt ZIP member")
    require("AndroidManifest.xml" in members and "classes.dex" in members,"Missing manifest or DEX")
    native_files=[x for x in members if x.startswith("lib/") and x.endswith(".so")]
    require(native_files,"APK contains no native code")
    require(all(PurePosixPath(x).parts[1]=="arm64-v8a" for x in native_files),"Unexpected APK ABI")
    main=ROLES[role][1]
    other=ROLES["SERVER" if role=="CLIENT" else "CLIENT"][1]
    is_main=lambda x,t:PurePosixPath(x).name in (f"lib{t}.so",f"lib{t}_arm64-v8a.so")
    main_files=[x for x in native_files if is_main(x,main)]
    require(len(main_files)==1,"Expected exactly one native library for selected role")
    require(not any(is_main(x,other) for x in native_files),"Other role's native library is present")
    bad=[x for x in native_files if is_ssl(x)]
    require(not bad,"APK bundles OpenSSL: "+", ".join(bad))
    for module in ("Core","Network","Widgets"):
        require(any(PurePosixPath(x).name in (f"libQt6{module}.so",f"libQt6{module}_arm64-v8a.so")
                    for x in native_files),f"APK missing Qt6{module}")
    return main_files[0]

def apk(path,role,aapt,apksigner,readelf):
    require(path.is_file(),f"APK missing: {path}")
    verify_badging(checked_run([aapt,"dump","badging",path]),role)
    checked_run([apksigner,"verify","--print-certs",path])
    with ZipFile(path) as z:
        main=verify_apk_members(z,role)
        libs=[main]+[x for x in z.namelist() if x!=main and x.startswith("lib/") and x.endswith(".so")]
        with tempfile.TemporaryDirectory(prefix="qpc-verify-") as d:
            # Fixed local filename; do not extract arbitrary APK paths.
            candidate=Path(d)/"candidate.so"
            for member in libs:
                print(f"APK dependency check: {member}")
                candidate.write_bytes(z.read(member))
                native("elf",[candidate],tool=readelf)
    print("APK role/ABI/version/signature/contents/direct imports: PASS")

def cli(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="command",required=True)
    t=sub.add_parser("ctest");t.add_argument("xml",type=Path);t.add_argument("expected",type=int)
    n=sub.add_parser("native");n.add_argument("--kind",required=True,choices=("elf","macho","pe-gnu","pe-msvc"))
    n.add_argument("--bundle",type=Path);n.add_argument("--tool");n.add_argument("binaries",type=Path,nargs="+")
    a=sub.add_parser("apk");a.add_argument("--role",required=True,choices=tuple(ROLES))
    for opt in ("aapt","apksigner","readelf"):a.add_argument("--"+opt,required=True)
    a.add_argument("path",type=Path)
    args=p.parse_args(argv)
    try:
        if args.command=="ctest":check_ctest(args.xml,args.expected)
        elif args.command=="native":native(args.kind,args.binaries,args.bundle,args.tool)
        else:apk(args.path,args.role,args.aapt,args.apksigner,args.readelf)
    except (ValueError,OSError,ET.ParseError,subprocess.TimeoutExpired,RuntimeError,BadZipFile) as e:
        print("CI check failed: "+str(e),file=sys.stderr)
        return 1
    return 0

if __name__=="__main__":sys.exit(cli())
