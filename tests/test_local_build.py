import contextlib
import importlib.util
import io
import json
from pathlib import Path
import tempfile
import unittest
import subprocess
import os
from unittest.mock import patch

script=Path(__file__).resolve().parents[1]/"scripts/local_build.py"
spec=importlib.util.spec_from_file_location("local_build",script)
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)

class LocalBuildTest(unittest.TestCase):
    def test_core(self):
        p=m.commands(m.parse(["--mode","core"]))
        self.assertIn("-DCORE_ONLY=ON",p[0]);self.assertIn("-DBUILD_TESTING=ON",p[0])
        self.assertEqual(p[-1][0],"ctest")
        self.assertIn("--no-tests=error",p[-1])
    def test_desktop(self):
        p=m.commands(m.parse(["--mode","desktop","--qt","Qt path/Кит","--generator","Ninja","--config","Debug"]))
        self.assertIn("-DQPC_BUILD_DESKTOP_CLIENT=ON",p[0])
        self.assertIn("-DQPC_NATIVE_VAULT_TESTS=OFF",p[0])
        self.assertIn("Debug",p[-1])
        self.assertTrue(any(x.startswith("-DCMAKE_PREFIX_PATH=") and Path(x.split("=",1)[1]).parts[-2:]==("Qt path","Кит") for x in p[0]))
        self.assertTrue(any(x.startswith("-DQt6_DIR=") and Path(x.split("=",1)[1]).parts[-5:]==("Qt path","Кит","lib","cmake","Qt6") for x in p[0]))
    def test_android_modes(self):
        for mode,role in [("android-client","CLIENT"),("android-server","SERVER")]:
            p=m.commands(m.parse(["--mode",mode,"--qt","qt android","--host-qt","qt host","--sdk","sdk","--ndk","ndk"]))
            self.assertEqual(len(p),2)
            self.assertIn("-DQPC_ANDROID_ROLE="+role,p[0])
            self.assertIn("-DBUILD_TESTING=OFF",p[0])
            self.assertIn("-DQT_ANDROID_BUILD_ALL_ABIS=OFF",p[0])
            self.assertEqual(p[1][-2:],["--target","apk"])
    def test_incompatible_options(self):
        for args in (["--mode","desktop"],["--mode","android-client","--qt","kit"],
                     ["--mode","core","--native-vault"],["--mode","core","--sdk","sdk"],
                     ["--mode","core","--jobs","0"]):
            with contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit):
                m.parse(args)
    def test_dry_run_no_write(self):
        with tempfile.TemporaryDirectory() as d:
            b=Path(d)/"новая папка"
            out=io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(m.main(["--mode","core","--build-dir",str(b),"--dry-run"]),0)
            self.assertFalse(b.exists());self.assertIn(str(b),json.loads(out.getvalue())[0])
    def test_reuse_marker(self):
        with tempfile.TemporaryDirectory() as d:
            a=m.parse(["--mode","core","--build-dir",d])
            m.prepare(a,m.commands(a));m.prepare(a,m.commands(a))
            b=m.parse(["--mode","core","--build-dir",d,"--config","Debug"])
            with self.assertRaises(ValueError):m.prepare(b,m.commands(b))
    def test_existing_files_not_removed(self):
        with tempfile.TemporaryDirectory() as d:
            f=Path(d)/"existing";f.write_text("keep")
            a=m.parse(["--mode","core","--build-dir",d])
            with self.assertRaises(ValueError):m.prepare(a,m.commands(a))
            self.assertEqual(f.read_text(),"keep")
    def test_native_opt_in(self):
        a=m.parse(["--mode","desktop","--qt","kit","--native-vault"])
        p=m.commands(a);self.assertIn("-DQPC_NATIVE_VAULT_TESTS=ON",p[0])
        self.assertFalse(any("vault_native_test" in cmd for cmd in p))
    def test_exec_failure_stops(self):
        with tempfile.TemporaryDirectory() as d, patch.object(m,"validate"), patch.object(m.subprocess,"run",side_effect=m.subprocess.CalledProcessError(1,"cmake")) as run:
            with contextlib.redirect_stdout(io.StringIO()),contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(m.main(["--mode","core","--build-dir",d]),1)
            self.assertEqual(run.call_count,1)
    def test_preflight_missing_tools_no_write(self):
        with tempfile.TemporaryDirectory() as d,patch.object(m.shutil,"which",return_value=None):
            b=Path(d)/"not-created"
            out=io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(m.main(["--mode","core","--build-dir",str(b),"--check-only"]),1)
            report=json.loads(out.getvalue())
            self.assertFalse(report["ready_for_attempt"])
            self.assertIn("missing",[x["status"] for x in report["checks"]])
            self.assertFalse(b.exists())
    def test_preflight_supported_versions(self):
        def run(cmd,**kwargs):
            return subprocess.CompletedProcess(cmd,0,"version 3.22.1\n")
        with patch.object(m.shutil,"which",side_effect=lambda name,**kw:"/test/"+name),patch.object(m.subprocess,"run",side_effect=run):
            report=m.probe(m.parse(["--mode","core"]))
        self.assertTrue(report["ready_for_attempt"])
        self.assertTrue(all(c["status"]=="ok" for c in report["checks"]))
    def test_preflight_rejects_old_cmake(self):
        with patch.object(m.shutil,"which",return_value="/test/tool"),patch.object(m.subprocess,"run",return_value=subprocess.CompletedProcess([],0,"cmake version 3.21.9")):
            self.assertFalse(m.probe(m.parse(["--mode","core"]))["ready_for_attempt"])
    def test_preflight_timeout(self):
        with patch.object(m.shutil,"which",return_value="/test/tool"),patch.object(m.subprocess,"run",side_effect=subprocess.TimeoutExpired("cmake",10)):
            r=m.probe(m.parse(["--mode","core"]))
        self.assertFalse(r["ready_for_attempt"])
        self.assertIn("TimeoutExpired",[c["detail"] for c in r["checks"]])
    def test_preflight_android_missing_sdk(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            a=m.parse(["--mode","android-client","--qt",str(root/"qt"),"--host-qt",str(root/"host"),
                       "--sdk",str(root/"sdk"),"--ndk",str(root/"ndk")])
            with patch.object(m.shutil,"which",return_value=None):
                report=m.probe(a)
            self.assertFalse(report["ready_for_attempt"])
            self.assertIn("Android NDK toolchain",[c["name"] for c in report["checks"] if c["status"]=="missing"])
    def test_windows_kit_bin_first(self):
        a=m.parse(["--mode","desktop","--qt","Qt path/Кит"])
        with patch.object(m.os,"name","nt"):
            env=m.execution_environment(a)
        self.assertEqual(env["PATH"].split(os.pathsep)[0],str(a.qt/"bin"))
    def test_exclusive_preflight_and_dry_run(self):
        with contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit):
            m.parse(["--mode","core","--dry-run","--check-only"])
if __name__=="__main__":unittest.main()
