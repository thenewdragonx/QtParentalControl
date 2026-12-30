package org.qtparentalcontrol.client;
import java.io.File;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
public final class ParentLanBridgeMockTest {
    private static int count=0;
    private static void check(boolean ok,String name) {
        if(!ok)throw new AssertionError(name);
        count++;
    }
    public static void main(String[] args) {
        Activity a=new Activity(new File("."));
        a.selfInfo.targetSdkVersion=37;
        Build.VERSION.SDK_INT=36;
        check(ParentLanBridge.allowed(a),"older OS");
        check(ParentLanBridge.request(a)&&a.permissionRequests==0,"no dialog older OS");
        Build.VERSION.SDK_INT=37;
        a.selfInfo.targetSdkVersion=36;
        check(ParentLanBridge.allowed(a),"legacy target");
        check(ParentLanBridge.request(a)&&a.permissionRequests==0,"no dialog legacy target");
        a.selfInfo.targetSdkVersion=37;
        check(!ParentLanBridge.allowed(a),"permission denied");
        check(ParentLanBridge.request(a)&&a.permissionRequests==1&&a.lastRequestCode==371&&
            a.lastPermissions.length==1&&a.lastPermissions[0].equals("android.permission.ACCESS_LOCAL_NETWORK"),"explicit request");
        check(!ParentLanBridge.allowed(a),"request is not a grant");
        a.permissionResult=PackageManager.PERMISSION_GRANTED;
        check(ParentLanBridge.allowed(a),"grant");
        check(ParentLanBridge.request(a)&&a.permissionRequests==1,"no repeated request after grant");
        a.permissionResult=PackageManager.PERMISSION_DENIED;
        check(!ParentLanBridge.allowed(a),"revocation");
        Context c=new Context(new File("."));
        c.selfInfo.targetSdkVersion=37;
        check(!ParentLanBridge.request(c),"non-Activity context cannot request");
        a.failPermission=true;a.failRequest=true;
        check(!ParentLanBridge.allowed(a)&&!ParentLanBridge.request(a),"fail closed");
        check(!ParentLanBridge.allowed(null)&&!ParentLanBridge.request(null),"null");
        System.out.println("ParentLanBridgeMockTest PASS ("+count+" checks)");
    }
}
