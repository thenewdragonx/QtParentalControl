#!/usr/bin/env python3
"""Static checks on workflow structure; not a GitHub Actions execution or actionlint."""
from pathlib import Path
import yaml

ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/".github/workflows"
expected={"prerelease","quality","core","windows","desktop","android"}
docs={p.stem:yaml.load(p.read_text(encoding="utf-8"),Loader=yaml.BaseLoader)
      for p in BASE.glob("*.yml")}
assert set(docs)==expected
for name,workflow in docs.items():
    assert workflow["permissions"]=={"contents":"read"},name
    assert set(workflow["on"])==({"workflow_dispatch"} if name=="prerelease" else
                                 {"workflow_dispatch","workflow_call"}),name
    for job in workflow["jobs"].values():
        assert "continue-on-error" not in job
        for step in job.get("steps",[]):
            assert "continue-on-error" not in step
            if step.get("uses","").startswith("actions/checkout@"):
                assert step["with"]["persist-credentials"]=="false"
            assert "secrets" not in step.get("run","")
        if name!="prerelease":
            uploads=[x for x in job["steps"] if x.get("uses","").startswith("actions/upload-artifact@")]
            assert any(x.get("if")=="always()" and x["with"]["name"].startswith("logs-") for x in uploads),name
            if "matrix" in job.get("strategy",{}):
                assert job["strategy"]["fail-fast"]=="false"
gate=docs["prerelease"]["jobs"]
for name in expected-{"prerelease"}:
    assert gate[name]["uses"]==f"./.github/workflows/{name}.yml"
assert set(gate["result"]["needs"])==expected-{"prerelease"}
assert gate["result"]["if"]=="always()"
for n in ("desktop","windows","android"):
    assert docs[n]["env"]["QT_VERSION"]=="6.11.2"
android=docs["android"]
assert android["env"]["NDK_VERSION"]=="27.2.12479018"
assert android["env"]["ANDROID_API"]=="36"
assert android["env"]["ANDROID_BUILD_TOOLS"]=="36.0.0"
matrix=android["jobs"]["android"]["strategy"]["matrix"]["include"]
assert {(x["role"],x["artifact"]) for x in matrix}=={("CLIENT","client"),("SERVER","server")}
assert any(x.get("with",{}).get("java-version")=="21" for x in android["jobs"]["android"]["steps"])
assert set(docs["core"]["jobs"]["core"]["strategy"]["matrix"]["os"])=={"ubuntu-24.04","windows-2022","macos-15"}
assert {x["compiler"] for x in docs["windows"]["jobs"]["windows"]["strategy"]["matrix"]["include"]}=={"msvc","mingw"}
assert {x["os"] for x in docs["desktop"]["jobs"]["desktop"]["strategy"]["matrix"]["include"]}=={"ubuntu-24.04","macos-15"}
for name,count in (("core",15),("desktop",20),("windows",20)):
    script="\n".join(x.get("run","") for job in docs[name]["jobs"].values() for x in job["steps"])
    assert "--no-tests=error" in script and f"scripts/ci_checks.py ctest logs/ctest.xml {count}" in script
steps=android["jobs"]["android"]["steps"]
setup=[i for i,x in enumerate(steps) if x.get("uses","")=="android-actions/setup-android@v4.0.4"]
bootstrap=[i for i,x in enumerate(steps) if "scripts/android_ci_sdk.py" in x.get("run","")]
assert len(setup)==len(bootstrap)==1 and setup[0]<bootstrap[0]
assert steps[setup[0]]["with"]["accept-android-sdk-licenses"]=="true"
qtinstall=[i for i,x in enumerate(steps) if "scripts/android_ci_qt.py" in x.get("run","")]
assert len(qtinstall)==1 and qtinstall[0]>bootstrap[0]
assert "list-qt linux android" not in "\n".join(x.get("run","") for x in steps)
windows="\n".join(x.get("run","") for x in docs["windows"]["jobs"]["windows"]["steps"])
assert windows.count("scripts/check_windows_manifest.py")==2
assert "build/parent_server.exe $server[0].FullName" in windows
assert "dist/parent_server.exe" in windows
quality="\n".join(x.get("run","") for x in docs["quality"]["jobs"]["quality"]["steps"])
assert "tests/test_ci_platforms.py" in quality
assert "tests/test_android_ci_signing.py" in quality
assert "tests/test_android_ci_build.py" in quality
# Dedicated optional test key, passed only to Android signing preparation.
secret="QPC_BETA_DEBUG_KEYSTORE_B64"
ref="${{ secrets."+secret+" }}"
assert android["on"]["workflow_call"]["secrets"][secret]["required"]=="false"
assert gate["android"]["secrets"]=={secret:ref}
signing=[i for i,x in enumerate(steps) if "scripts/android_ci_signing.py" in x.get("run","")]
build=[i for i,x in enumerate(steps) if "scripts/android_ci_build.py --build-dir build-android --logs logs" in x.get("run","")]
audit=[i for i,x in enumerate(steps) if "scripts/ci_checks.py apk" in x.get("run","")]
assert len(signing)==len(build)==len(audit)==1
assert qtinstall[0]<signing[0]<build[0]<audit[0]
assert "cmake -S . -B build-android" in steps[build[0]]["run"]
assert "| tee logs/build.txt" in steps[build[0]]["run"]
assert "set -euo pipefail" in steps[build[0]]["run"]
assert steps[signing[0]]["env"]=={secret:ref}
assert all(secret not in x.get("env",{}) for i,x in enumerate(steps) if i!=signing[0])
assert "--expected-signer" in steps[audit[0]]["run"]
assert "QPC_EXPECTED_SIGNER" in steps[audit[0]]["run"]
print("6 workflow YAML files; manual dispatch/reusable jobs, permissions, matrix, logs and test gates: PASS")
