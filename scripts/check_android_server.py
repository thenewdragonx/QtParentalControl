#!/usr/bin/env python3
"""Static package checks; does not compile the Android application."""
from pathlib import Path
import xml.etree.ElementTree as ET
root=Path(__file__).resolve().parents[1]
android=root/"android_server"
a="{http://schemas.android.com/apk/res/android}"
manifest=ET.parse(android/"AndroidManifest.xml").getroot()
assert manifest.attrib["package"]=="org.qtparentalcontrol.server"
app=manifest.find("application")
assert app.get(a+"allowBackup")=="false"
service,=app.findall("service")
assert service.get(a+"exported")=="false"
assert service.get(a+"process")==":qpc_service"
assert service.get(a+"foregroundServiceType")=="specialUse"
assert service.get(a+"stopWithTask")=="false"
receiver,=app.findall("receiver")
assert receiver.get(a+"name")==".PolicyAdminReceiver"
assert receiver.get(a+"exported")=="true"
assert receiver.get(a+"permission")=="android.permission.BIND_DEVICE_ADMIN"
assert [v.get(a+"name") for v in receiver.findall("intent-filter/action")]==["android.app.action.DEVICE_ADMIN_ENABLED"]
assert len(ET.parse(android/"res/xml/qpc_device_admin.xml").getroot().find("uses-policies"))==0
assert manifest.find("queries") is not None
for node in (service,app.find("activity")):
    metadata={m.get(a+"name"):m.get(a+"value") for m in node.findall("meta-data")}
    assert metadata["android.app.lib_name"]=="-- %%INSERT_APP_LIB_NAME%% --"
metadata={m.get(a+"name"):m.get(a+"value") for m in service.findall("meta-data")}
assert metadata["android.app.arguments"]=="-service"
assert metadata["android.app.background_running"]=="true"
permissions={p.get(a+"name") for p in manifest.findall("uses-permission")}
assert permissions=={"android.permission."+p for p in [
    "INTERNET","ACCESS_NETWORK_STATE","FOREGROUND_SERVICE","FOREGROUND_SERVICE_SPECIAL_USE",
    "POST_NOTIFICATIONS","ACCESS_LOCAL_NETWORK"]}
vault="src/org/qtparentalcontrol/security/KeyVault.java"
assert (android/vault).read_bytes()==(root/"android"/vault).read_bytes()
java=android/"src/org/qtparentalcontrol/server"
assert "START_NOT_STICKY" in (java/"ReminderAndroidService.java").read_text()
assert "startForegroundService" in (java/"ServerBridge.java").read_text()
assert "TRANSPORT_WIFI" in (java/"ServerBridge.java").read_text()
assert "TRANSPORT_ETHERNET" in (java/"ServerBridge.java").read_text()
assert "TRANSPORT_VPN" in (java/"ServerBridge.java").read_text()
cmake=(root/"CMakeLists.txt").read_text()
assert "qt_add_executable(parent_server_android android_server_main.cpp server_storage.cpp)" in cmake
assert "QT_ANDROID_PACKAGE_NAME org.qtparentalcontrol.server" in cmake
host=(root/"android_server_main.cpp").read_text()
assert "tcp_->listen(candidate.local)" in host and "udp_->bind(candidate.local" in host
assert "QLocalServer::UserAccessOption" in host and "QLockFile" in host
assert "system_actions" not in host and "requestPoweroff" not in host
ET.parse(android/"res/drawable/qpc_status.xml")
policy=(java/"ManagedPolicy.java").read_text()
assert "isDeviceOwnerApp" in policy and "isAdminActive" in policy
assert "ApplicationInfo.CATEGORY_GAME" in policy and "FLAG_UPDATED_SYSTEM_APP" in policy
assert "getDefaultDialerPackage" in policy and "getDefaultSmsPackage" in policy
assert "tryLock()" in policy and "AtomicFile" in policy
assert policy.index("write(l.journal(),pending); // BEFORE") < policy.index("setPackagesSuspended(admin,new String[]{name},true)")
for prohibited in ("lockNow(", "wipeData(", "setUninstallBlocked(", "setLockTaskPackages(", "setApplicationHidden("):
    assert prohibited not in policy
assert "policy_.stop(policyPort_)" in host and 'policy_.reconcile(snap->state,command,policyPort_)' in host
assert "apps-suspended" in host and "policy-error" in host
assert 'info->capabilities.removeAll("lock")' in host and '"game-start"' in host
assert '},policy_.configured());' in host
assert "wire::scopeAllowed(result.action->managed,managedEndpoint_)" in (root/"network.cpp").read_text()
observer=(java/"ScreenObserver.java").read_text()
assert "SystemClock.elapsedRealtime()" in observer and "isInteractive()" in observer and "isKeyguardLocked()" in observer
assert "Display.STATE_ON" in observer and "RECEIVER_NOT_EXPORTED" in observer
assert "registerDisplayListener" in observer and "unregisterDisplayListener" in observer
assert "unregisterReceiver" in observer
assert "UsageStatsManager" not in observer and "AccessibilityService" not in observer
assert "screenSample()" in (java/"ReminderAndroidService.java").read_text()
assert "modePending_" in host and "MODE SCREEN" in host
assert "screen-time" in (root/"reminder_network.hpp").read_text()
assert '"android/os/SystemClock","elapsedRealtime","()J"' in host
assert "resume_.observe(now,reading.boot)" in host and "resetNetworkDeadlines()" in host
assert "androidTickMs(" in host and "androidLanRetryMs(" in host
assert 'poll_.stop();conceal();' in host
assert "WAKE_LOCK" not in permissions and "WakeLock" not in host
print("Android package, managed policy, screen observer and adaptive cadence static checks: OK")

parent=ET.parse(root/"android/AndroidManifest.xml").getroot()
assert parent.get("package")=="org.qtparentalcontrol.client"
pa=parent.find("application")
assert pa.get(a+"allowBackup")=="false"
assert not pa.findall("service") and not pa.findall("receiver")
assert {p.get(a+"name") for p in parent.findall("uses-permission")}=={
    "android.permission.INTERNET","android.permission.ACCESS_NETWORK_STATE","android.permission.ACCESS_LOCAL_NETWORK"}
assert pa.find("activity/meta-data").get(a+"value")=="-- %%INSERT_APP_LIB_NAME%% --"
assert "QT_ANDROID_PACKAGE_NAME org.qtparentalcontrol.client" in cmake
print("Android parent package static checks: OK")
