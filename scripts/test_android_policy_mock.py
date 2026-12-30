#!/usr/bin/env python3
"""Compile the actual policy, screen observer and service Java sources against TEST-ONLY mock Android API.
Not an APK build or proof of Android compatibility. No stub enters the APK."""
import pathlib, shutil, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
mock=root/"tests/java-mock"
java=root/"android_server/src/org/qtparentalcontrol/server"
compiler=["javac"] if shutil.which("javac") else ["java","-m","jdk.compiler/com.sun.tools.javac.Main"]
sources=[str(p) for p in sorted(mock.rglob("*.java"))]+[str(java/"ManagedPolicy.java"),str(java/"PolicyAdminReceiver.java"),str(java/"ScreenObserver.java"),str(java/"ServerBridge.java"),str(java/"ReminderAndroidService.java"),str(root/"android/src/org/qtparentalcontrol/client/ParentLanBridge.java")]
with tempfile.TemporaryDirectory(prefix="qpc-policy-") as out:
    subprocess.run([*compiler,"-d",out,*sources],check=True)
    subprocess.run(["java","-cp",out,"org.qtparentalcontrol.server.ManagedPolicyMockTest"],check=True)
    subprocess.run(["java","-cp",out,"org.qtparentalcontrol.server.ScreenObserverMockTest"],check=True)
    subprocess.run(["java","-cp",out,"org.qtparentalcontrol.client.ParentLanBridgeMockTest"],check=True)
    subprocess.run(["java","-cp",out,"org.qtparentalcontrol.server.ServerBridgeMockTest"],check=True)
    subprocess.run(["java","-cp",out,"org.qtparentalcontrol.server.ReminderServiceMockTest"],check=True)
