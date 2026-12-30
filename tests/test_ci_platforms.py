"""Offline regression tests for SDK bootstrap and Windows manifest contract."""
import contextlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import android_ci_sdk as sdk
import android_ci_qt as qt
import check_windows_manifest as manifest
import ci_checks

class SdkTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "sdk root"
        self.ndk = "27.2.12479018"
        self.api = "36"
        self.build = "36.0.0"
        self.manager = self.file("cmdline-tools/22.0/bin/sdkmanager", executable=True)
        self.paths = [
            "platforms/android-36/android.jar", "build-tools/36.0.0/aapt",
            "build-tools/36.0.0/apksigner", "platform-tools/adb",
            f"ndk/{self.ndk}/build/cmake/android.toolchain.cmake",
            f"ndk/{self.ndk}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf",
            f"ndk/{self.ndk}/source.properties",
        ]
    def file(self, relative, content="fixture", executable=False):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        if executable:
            path.chmod(0o755)
        return path
    def populate(self):
        for i, path in enumerate(self.paths):
            self.file(path, f"Pkg.Revision = {self.ndk}\n" if i == 6 else "fixture",
                      executable=i in (1, 2, 3, 5))
    def prepare(self):
        with contextlib.redirect_stdout(io.StringIO()):
            return sdk.prepare(self.root, self.api, self.build, self.ndk)
    def test_explicit_root_and_versions(self):
        self.populate()
        with patch.object(sdk.subprocess, "run") as run:
            env = self.prepare()
            self.assertEqual(env["ANDROID_HOME"], self.root)
            self.assertEqual(env["ANDROID_SDK_ROOT"], self.root)
            self.assertEqual(env["ANDROID_NDK_ROOT"], self.root / "ndk" / self.ndk)
            self.assertEqual(run.call_count, 2)
            self.assertEqual(run.call_args.args[0], [str(self.manager), f"--sdk_root={self.root}", "platform-tools",
                             "platforms;android-36", "build-tools;36.0.0", "ndk;" + self.ndk])
    def test_prefers_root_over_path(self):
        latest = self.file("cmdline-tools/latest/bin/sdkmanager", executable=True)
        with patch.object(sdk.shutil, "which", return_value="/other/sdkmanager"):
            self.assertEqual(sdk.sdkmanager(self.root), self.manager)
            self.manager.unlink()
            self.assertEqual(sdk.sdkmanager(self.root), latest)
    def test_missing_manager(self):
        self.manager.unlink()
        with patch.object(sdk.shutil, "which", return_value=None), self.assertRaises(ValueError):
            sdk.sdkmanager(self.root)
    def test_path_fallback(self):
        self.manager.unlink()
        manager = self.file("elsewhere/sdkmanager", executable=True)
        with patch.object(sdk.shutil, "which", return_value=str(manager)):
            self.assertEqual(sdk.sdkmanager(self.root), manager)
    def test_install_failure(self):
        with patch.object(sdk.subprocess, "run", side_effect=[None, subprocess.CalledProcessError(1, ["sdkmanager"])]):
            with self.assertRaises(subprocess.CalledProcessError):
                self.prepare()
    def test_incomplete_install(self):
        self.populate()
        (self.root / self.paths[0]).unlink()
        with patch.object(sdk.subprocess, "run"), self.assertRaises(ValueError):
            self.prepare()
    def test_wrong_ndk_revision(self):
        self.populate()
        self.file(self.paths[-1], "Pkg.Revision = 28.0.0")
        with patch.object(sdk.subprocess, "run"), self.assertRaises(ValueError):
            self.prepare()
    def test_non_executable_build_tool(self):
        self.populate()
        (self.root / self.paths[1]).chmod(0o644)
        with patch.object(sdk.subprocess, "run"), self.assertRaises(ValueError):
            self.prepare()
    def test_invalid_version(self):
        self.api = ";invalid"
        with patch.object(sdk.subprocess, "run") as run, self.assertRaises(ValueError):
            self.prepare()
        run.assert_not_called()
    def test_env_written_only_on_success(self):
        envfile = Path(self.temp.name) / "env"
        args = ["sdk", "--sdk", str(self.root), "--api", self.api, "--build-tools", self.build, "--ndk", self.ndk]
        with patch.dict(os.environ, {"GITHUB_ENV": str(envfile)}), patch.object(sys, "argv", args), \
             patch.object(sdk.subprocess, "run"), contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(sdk.main(), 1)
            self.assertFalse(envfile.exists())
            self.populate()
            self.assertEqual(sdk.main(), 0)
            self.assertIn(f"ANDROID_NDK_ROOT={self.root / 'ndk' / self.ndk}", envfile.read_text())

class QtKitTests(unittest.TestCase):
    version = "6.11.2"
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "Qt with spaces"
        self.logs = Path(temp.name) / "logs"
        self.host = self.root / self.version / "gcc_64"
        self.target = self.root / self.version / "android_arm64_v8a"
    def file(self, path):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("fixture")
    def populate(self):
        for path in (self.host / "bin/qmake", self.host / "lib/cmake/Qt6/Qt6Config.cmake",
                     self.target / "lib/cmake/Qt6/qt.toolchain.cmake",
                     self.target / "lib/cmake/Qt6/Qt6Config.cmake",
                     self.target / "lib/cmake/Qt6/Qt6ConfigVersion.cmake",
                     *[self.target / f"lib/libQt6{m}_arm64-v8a.so"
                       for m in ("Core", "Gui", "Widgets", "Network")]):
            self.file(path)
    def test_exact_host_and_target_commands(self):
        cmds = qt.commands(self.version, self.root)
        self.assertEqual(cmds["qt-arch.txt"][3:], ["list-qt", "all_os", "android", "--arch", self.version])
        self.assertEqual(cmds["qt-host.txt"][3:8], ["install-qt", "linux", "desktop", self.version, "linux_gcc_64"])
        self.assertEqual(cmds["qt-android.txt"][3:8], ["install-qt", "all_os", "android", self.version, "android_arm64_v8a"])
        self.assertEqual(cmds["qt-host.txt"][-1], str(self.root))
        self.assertEqual(cmds["qt-android.txt"][-1], str(self.root))
    def test_invalid_version_rejected(self):
        for version in ("6.11", "6.12.0", "latest", "6.11.2;bad"):
            with self.assertRaises(ValueError):
                qt.commands(version, self.root)
    def test_verify_matching_kits(self):
        self.populate()
        with patch.object(qt.subprocess, "check_output", return_value=self.version+"\n"), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(qt.verify_kits(self.root, self.version), {"QT_HOST_PATH": self.host, "QT_ROOT_DIR": self.target})
    def test_missing_target_library_rejected(self):
        self.populate()
        (self.target / "lib/libQt6Network_arm64-v8a.so").unlink()
        with self.assertRaises(ValueError):
            qt.verify_kits(self.root, self.version)
    def test_wrong_host_version_rejected(self):
        self.populate()
        with patch.object(qt.subprocess, "check_output", return_value="6.11.1"), self.assertRaises(ValueError):
            qt.verify_kits(self.root, self.version)
    def test_install_order_and_only_list_diagnostic(self):
        with patch.object(qt, "logged_run") as run, patch.object(qt, "verify_kits", return_value={"verified": True}) as verify:
            self.assertEqual(qt.prepare(self.version, self.root, self.logs), {"verified": True})
            self.assertEqual([c.kwargs["diagnostic"] for c in run.call_args_list], [True, False, False])
            self.assertEqual([c.args[1].name for c in run.call_args_list], ["qt-arch.txt", "qt-host.txt", "qt-android.txt"])
            verify.assert_called_once_with(self.root, self.version)
    def test_install_failure_prevents_verification(self):
        with patch.object(qt, "logged_run", side_effect=[None, subprocess.CalledProcessError(1, ["aqt"])]) as run, patch.object(qt, "verify_kits") as verify:
            with self.assertRaises(subprocess.CalledProcessError):
                qt.prepare(self.version, self.root, self.logs)
            self.assertEqual(run.call_count, 2)
            verify.assert_not_called()
    def test_diagnostic_failure_is_logged_and_nonfatal(self):
        self.logs.mkdir()
        log = self.logs / "diagnostic.txt"
        with contextlib.redirect_stdout(io.StringIO()):
            qt.logged_run([sys.executable, "-c", "print('fixture failure'); raise SystemExit(1)"], log, diagnostic=True)
        self.assertIn("fixture failure", log.read_text())
    def test_install_failure_is_logged_and_fatal(self):
        self.logs.mkdir()
        log = self.logs / "install.txt"
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(subprocess.CalledProcessError):
            qt.logged_run([sys.executable, "-c", "print('fixture failure'); raise SystemExit(1)"], log)
        self.assertIn("fixture failure", log.read_text())

class ManifestTests(unittest.TestCase):
    raw = (ROOT / "app.manifest").read_bytes()
    version = (ROOT / "VERSION.txt").read_text().strip()
    def test_actual_project_manifest(self):
        manifest.verify_manifest(self.raw, self.version)
        manifest.verify_manifest(self.raw + b"\0", self.version)
    def test_wrong_manifest_identity(self):
        with self.assertRaises(ValueError):
            manifest.verify_manifest(self.raw.replace(b"QtParentalControl.Server", b"Other"), self.version)
    def test_wrong_version(self):
        with self.assertRaises(ValueError):
            manifest.verify_manifest(self.raw, "0.0.1")
    def test_elevation_rejected(self):
        with self.assertRaises(ValueError):
            manifest.verify_manifest(self.raw.replace(b"asInvoker", b"requireAdministrator"), self.version)
    def test_ui_access_rejected(self):
        with self.assertRaises(ValueError):
            manifest.verify_manifest(self.raw.replace(b'uiAccess="false"', b'uiAccess="true"'), self.version)
    def test_missing_compatibility(self):
        with self.assertRaises(ValueError):
            manifest.verify_manifest(self.raw.replace(b"8e0f7a12", b"00000000"), self.version)
    def test_invalid_xml(self):
        with self.assertRaises(ET.ParseError):
            manifest.verify_manifest(b"<broken", self.version)
    def test_duplicate_identity(self):
        raw = self.raw.replace(b"<trustInfo", b'<assemblyIdentity name="Other"/><trustInfo')
        with self.assertRaises(ValueError):
            manifest.verify_manifest(raw, self.version)

class ImportLogTests(unittest.TestCase):
    def test_compact_log_keeps_dependencies_not_symbol_dump(self):
        with tempfile.TemporaryDirectory() as d:
            binary = Path(d) / "app.exe"
            binary.touch()
            out = io.StringIO()
            dump = "debug symbols and relocations\n" * 1000 + "DLL Name: Qt6Core.dll\n"
            with patch.object(ci_checks.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, dump)), contextlib.redirect_stdout(out):
                ci_checks.native("pe-gnu", [binary])
            self.assertIn("Qt6Core.dll", out.getvalue())
            self.assertNotIn("debug symbols", out.getvalue())
    def test_compact_log_shows_failure(self):
        with patch.object(ci_checks.subprocess, "run", return_value=subprocess.CompletedProcess([], 1, "failed tool")), contextlib.redirect_stdout(io.StringIO()) as out:
            with self.assertRaises(ValueError):
                ci_checks.checked_run(["tool"], compact=True)
            self.assertIn("failed tool", out.getvalue())

if __name__ == "__main__":
    unittest.main()
