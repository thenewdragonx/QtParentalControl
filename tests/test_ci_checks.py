import contextlib
import importlib.util
import io
import subprocess
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile
spec=importlib.util.spec_from_file_location("ci_checks",Path(__file__).resolve().parents[1]/"scripts/ci_checks.py")
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)

class Checks(unittest.TestCase):
    def quiet(self):
        return contextlib.redirect_stdout(io.StringIO())

    def test_ctest_exact_count(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            f=Path(d)/"junit.xml";f.write_text('<testsuite><testcase name="a"/><testcase name="b"/></testsuite>')
            m.check_ctest(f,2)
            with self.assertRaises(ValueError):m.check_ctest(f,1)
    def test_ctest_empty(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            f=Path(d)/"junit.xml";f.write_text('<testsuite/>')
            with self.assertRaises(ValueError):m.check_ctest(f,1)
    def test_ctest_failed_skipped_duplicate(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            f=Path(d)/"junit.xml"
            for fragment in ('<testcase name="a"><failure/></testcase>',
                             '<testcase name="a"><error/></testcase>',
                             '<testcase name="a"><skipped/></testcase>',
                             '<testcase name="a" status="notrun"/>',
                             '<testcase name="a"/><testcase name="a"/>'):
                f.write_text('<testsuite>'+fragment+'</testsuite>')
                with self.assertRaises(ValueError):m.check_ctest(f,fragment.count('<testcase'))
    def test_elf_imports(self):
        with self.quiet():
            self.assertEqual(m.verify_imports("elf"," 0x1 (NEEDED) Shared library: [libQt6Core.so.6]"),["libQt6Core.so.6"])
            with self.assertRaises(ValueError):m.verify_imports("elf"," 0x1 (NEEDED) Shared library: [libcrypto.so.3]")
    def test_macho_imports(self):
        with self.quiet():
            self.assertEqual(m.verify_imports("macho","file:\n\t@rpath/QtCore.framework/Versions/A/QtCore (compatibility version 6.0.0, current version 6.11.2)"),["@rpath/QtCore.framework/Versions/A/QtCore"])
            with self.assertRaises(ValueError):m.verify_imports("macho","\t/usr/lib/libssl.3.dylib (compatibility version 3.0.0, current version 3.0.0)")
    def test_pe_imports(self):
        with self.quiet():
            self.assertEqual(m.verify_imports("pe-gnu","\tDLL Name: Qt6Core.dll"),["Qt6Core.dll"])
            self.assertEqual(m.verify_imports("pe-msvc","    Qt6Core.dll\n    KERNEL32.dll"),["Qt6Core.dll","KERNEL32.dll"])
            with self.assertRaises(ValueError):m.verify_imports("pe-msvc","    LIBSSL-3-x64.dll")
    def test_unrecognized_tool_output(self):
        with self.assertRaises(ValueError):m.verify_imports("elf","not a dependency list")
    def test_tool_failure(self):
        with self.quiet(),patch.object(m.subprocess,"run",return_value=subprocess.CompletedProcess([],2,"failed")):
            with self.assertRaises(ValueError):m.checked_run(["missing-tool"])
    def test_bundle_forbidden_library(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            p=Path(d);binary=p/"app";binary.touch();(p/"libcrypto-3-x64.dll").touch()
            with patch.object(m,"checked_run",return_value="\tDLL Name: Qt6Core.dll"):
                with self.assertRaises(ValueError):m.native("pe-gnu",[binary],bundle=p)
    def test_bundle_audits_dlls(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            p=Path(d);binary=p/"app.exe";binary.touch();(p/"Qt6Network.dll").touch()
            with patch.object(m,"checked_run",side_effect=["DLL Name: Qt6Network.dll","DLL Name: libssl-3-x64.dll"]) as run:
                with self.assertRaises(ValueError):m.native("pe-gnu",[binary],bundle=p)
                self.assertEqual(run.call_count,2)
    def badging(self,role):
        p=m.ROLES[role][0];version,code=m.version_info();extra="uses-permission: name='android.permission.FOREGROUND_SERVICE'\n" if role=="SERVER" else ""
        return f"package: name='{p}' versionCode='{code}' versionName='{version}'\nsdkVersion:'28'\ntargetSdkVersion:'36'\nuses-permission: name='android.permission.INTERNET'\nuses-permission: name='android.permission.ACCESS_LOCAL_NETWORK'\n{extra}native-code: 'arm64-v8a'\n"
    def test_badging_roles(self):
        with self.quiet():
            for role in m.ROLES:m.verify_badging(self.badging(role),role)
    def test_badging_wrong_role(self):
        with self.assertRaises(ValueError):m.verify_badging(self.badging("CLIENT"),"SERVER")
    def test_badging_version_abi_sdk_permission(self):
        for source,replacement in ((f"versionCode='{m.version_info()[1]}'","versionCode='802'"),("arm64-v8a","x86_64"),
                                   ("targetSdkVersion:'36'","targetSdkVersion:'35'"),("ACCESS_LOCAL_NETWORK","OTHER")):
            with self.assertRaises(ValueError):m.verify_badging(self.badging("CLIENT").replace(source,replacement),"CLIENT")
    def members(self,role):
        target=m.ROLES[role][1]
        return ["AndroidManifest.xml","classes.dex",f"lib/arm64-v8a/lib{target}_arm64-v8a.so",
                *[f"lib/arm64-v8a/libQt6{x}_arm64-v8a.so" for x in ("Core","Network","Widgets")]]
    def write_zip(self,path,members):
        with ZipFile(path,"w") as z:
            for name in members:z.writestr(name,b"fixture")
    def test_apk_roles_members(self):
        with tempfile.TemporaryDirectory() as d:
            for role in m.ROLES:
                p=Path(d)/"fixture.apk";self.write_zip(p,self.members(role))
                with ZipFile(p) as z:self.assertIn(m.ROLES[role][1],m.verify_apk_members(z,role))
    def test_bad_apk_members(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/"fixture.apk"
            valid=self.members("CLIENT")
            for items in (valid[1:],valid[:-1],valid+["lib/arm64-v8a/libssl.so"],
                          valid+["lib/arm64-v8a/libparent_server_android_arm64-v8a.so"],
                          valid+["lib/x86_64/libother.so"]):
                self.write_zip(p,items)
                with ZipFile(p) as z,self.assertRaises(ValueError):m.verify_apk_members(z,"CLIENT")
    def test_apk_happy_path_with_mock_tools(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            p=Path(d)/"fixture.apk";self.write_zip(p,self.members("SERVER"))
            with patch.object(m,"checked_run",side_effect=[self.badging("SERVER"),"verified"]+["(NEEDED) Shared library: [libc.so]"]*4) as run:
                m.apk(p,"SERVER","aapt","apksigner","readelf")
                self.assertEqual(run.call_count,6)
    def test_apk_indirect_plugin_import_rejected(self):
        with tempfile.TemporaryDirectory() as d,self.quiet():
            p=Path(d)/"fixture.apk";self.write_zip(p,self.members("CLIENT"))
            with patch.object(m,"checked_run",side_effect=[self.badging("CLIENT"),"verified","(NEEDED) Shared library: [libc.so]","(NEEDED) Shared library: [libcrypto.so]"]):
                with self.assertRaises(ValueError):m.apk(p,"CLIENT","aapt","apksigner","readelf")
if __name__=="__main__":unittest.main()
