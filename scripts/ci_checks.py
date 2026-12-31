#!/usr/bin/env python3
"""Fail-closed prerelease checks for real test reports and binary artifacts.

No device actions, no deployment, no external Python dependencies.
Native tool output is captured for the build log; tool failures are fatal.
"""
import argparse
import re
import subprocess
import struct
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

def is_tls_plugin(name):
    """Qt deploys Android plugins as libplugins_<type>_<name>_<abi>.so."""
    parts=re.split(r"[/\\]",name.lower())
    base=parts[-1]
    if not base:
        return False
    return (base.startswith("libplugins_tls_")
            or any(part=="tls" for part in parts[:-1])
            or bool(re.fullmatch(r"(?:lib)?q(?:openssl|schannel|securetransport|certonly)backend(?:[._-].*)",base)))

def forbidden_ssl(name):
    return is_ssl(name) or is_tls_plugin(name)

def verify_imports(kind,output):
    deps=deps_from_output(kind,output)
    require(deps,"No recognized direct dependency entries; refusing a false pass")
    bad=[d for d in deps if forbidden_ssl(d)]
    require(not bad, "OpenSSL/TLS plugin direct import(s): "+", ".join(bad))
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
        bad=[str(p.relative_to(bundle)) for p in bundle.rglob("*") if p.is_file() and forbidden_ssl(str(p.relative_to(bundle)))]
        require(not bad, "Bundled OpenSSL libraries/TLS plugins: "+", ".join(bad))
        print("Bundle names: no OpenSSL runtime libraries or TLS plugins")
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

def verify_elf_arm64(header):
    # ELF64 little-endian ET_DYN / AArch64: verify the actual binary, not just
    # the ABI encoded in the APK path or aapt output.
    require(len(header)>=64 and header[:7]==b"\x7fELF\x02\x01\x01",
            "Invalid ELF64 little-endian shared library")
    kind,machine,version=struct.unpack_from("<HHI",header,16)
    require((kind,machine,version)==(3,183,1),
            "Native APK member is not an AArch64 ELF shared library")

def verify_signer(output,expected_sha256=None):
    hits=re.findall(r"^Signer #(\d+) certificate SHA-256 digest: ([0-9a-fA-F]{64})\s*$",
                    output,re.M)
    require(len(hits)==1 and hits[0][0]=="1","Expected exactly one verified APK certificate")
    actual=hits[0][1].lower()
    if expected_sha256:
        require(re.fullmatch(r"[0-9a-fA-F]{64}",expected_sha256) is not None,
                "Invalid expected signer SHA-256")
        require(actual==expected_sha256.lower(),"APK signer differs from configured CI test key")
    print(f"APK signer SHA-256: {actual} ({'configured test key' if expected_sha256 else 'not pinned'})")
    return actual

def verify_apk_members(z,role):
    members=z.namelist()
    require(len(members)==len(set(members)),"Duplicate APK ZIP member")
    require(z.testzip() is None,"Corrupt ZIP member")
    require("AndroidManifest.xml" in members and "classes.dex" in members,"Missing manifest or DEX")
    bad=[x for x in members if forbidden_ssl(x)]
    require(not bad,"APK bundles OpenSSL/TLS plugin: "+", ".join(bad))
    native_files=[x for x in members if x.lower().endswith(".so")]
    require(native_files,"APK contains no native code")
    require(all(len(PurePosixPath(x).parts)==3 and x.startswith("lib/arm64-v8a/")
                and x==str(PurePosixPath(x)) and "\\" not in x and x.endswith(".so") for x in native_files),
            "Unexpected APK ABI or native member path")
    main=ROLES[role][1]
    other=ROLES["SERVER" if role=="CLIENT" else "CLIENT"][1]
    basenames={PurePosixPath(x).name for x in native_files}
    is_main=lambda x,t:PurePosixPath(x).name in (f"lib{t}.so",f"lib{t}_arm64-v8a.so")
    main_files=[x for x in native_files if is_main(x,main)]
    require(len(main_files)==1,"Expected exactly one native library for selected role")
    require(not any(is_main(x,other) for x in native_files),"Other role's native library is present")
    for module in ("Core","Gui","Network","Widgets"):
        require(any(f"libQt6{module}{suffix}.so" in basenames for suffix in ("","_arm64-v8a")),
                f"APK missing Qt6{module}")
    require("libc++_shared.so" in basenames,"APK missing Android C++ runtime")
    require("libplugins_platforms_qtforandroid_arm64-v8a.so" in basenames,
            "APK missing Android platform plugin")
    for member in native_files:
        with z.open(member) as f:
            try:verify_elf_arm64(f.read(64))
            except ValueError as e:raise ValueError(f"{member}: {e}") from e
    print(f"APK contents: {len(native_files)} AArch64 ELF libraries; no OpenSSL runtime or Qt TLS plugins")
    return main_files[0]

def apk(path,role,aapt,apksigner,readelf,expected_signer=None):
    require(path.is_file(),f"APK missing: {path}")
    verify_badging(checked_run([aapt,"dump","badging",path]),role)
    verify_signer(checked_run([apksigner,"verify","--print-certs",path]),expected_signer)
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
    a.add_argument("--expected-signer",help="Optional SHA-256 certificate fingerprint")
    a.add_argument("path",type=Path)
    args=p.parse_args(argv)
    try:
        if args.command=="ctest":check_ctest(args.xml,args.expected)
        elif args.command=="native":native(args.kind,args.binaries,args.bundle,args.tool)
        else:apk(args.path,args.role,args.aapt,args.apksigner,args.readelf,args.expected_signer)
    except (ValueError,OSError,ET.ParseError,subprocess.TimeoutExpired,RuntimeError,BadZipFile) as e:
        print("CI check failed: "+str(e),file=sys.stderr)
        return 1
    return 0

if __name__=="__main__":sys.exit(cli())
