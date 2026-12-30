package org.qtparentalcontrol.server;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.net.*;
import android.os.Build;
import java.io.File;

public final class ServerBridgeMockTest {
    private static int checks=0;
    private static void check(boolean ok,String name){if(!ok)throw new AssertionError(name);checks++;}
    public static void main(String[] args)throws Exception {
        Build.VERSION.SDK_INT=36;
        Activity a=new Activity(new File("."));
        NotificationManager nm=new NotificationManager();a.services.put(NotificationManager.class,nm);
        check(ServerBridge.start(a).contains("Разрешите")&&a.lastRequestCode==701&&a.foregroundStarts==0,"notification permission requested only");
        a.permissionResult=PackageManager.PERMISSION_GRANTED;
        nm.enabled=false;
        check(ServerBridge.start(a).contains("Разрешите")&&a.foregroundStarts==0,"notifications disabled");
        nm.enabled=true;
        NotificationChannel off=new NotificationChannel(ReminderAndroidService.BREAK_CHANNEL,"break",NotificationManager.IMPORTANCE_NONE);
        nm.createNotificationChannel(off);
        check(!ServerBridge.notificationAllowed(a),"blocked break channel");
        off.setImportance(NotificationManager.IMPORTANCE_DEFAULT);
        check(ServerBridge.start(a).contains("Запуск")&&a.foregroundStarts==1&&
            ServerBridge.ACTION_START.equals(a.lastForegroundIntent.getAction()),"explicit foreground start");
        a.failForegroundStart=true;
        check(ServerBridge.start(a).contains("Не удалось")&&a.foregroundStarts==1,"FGS start exception");
        a.failPermission=true;
        check(ServerBridge.start(a).contains("Не удалось"),"notification permission exception");
        a.failPermission=false;a.permissionResult=PackageManager.PERMISSION_DENIED;a.failRequest=true;
        check(ServerBridge.start(a).contains("Не удалось"),"notification dialog exception");
        check(ServerBridge.start(new Context(new File("."))).contains("Откройте"),"non-Activity start");
        a.failRequest=false;
        ConnectivityManager cm=new ConnectivityManager();
        a.services.put(ConnectivityManager.class,cm);
        Network cell=new Network(1),vpn=new Network(2),wifi=new Network(3),eth=new Network(4);
        cm.caps.put(cell,new NetworkCapabilities(NetworkCapabilities.TRANSPORT_CELLULAR));
        cm.props.put(cell,new LinkProperties(new LinkAddress("10.0.0.2")));
        cm.caps.put(vpn,new NetworkCapabilities(NetworkCapabilities.TRANSPORT_WIFI,NetworkCapabilities.TRANSPORT_VPN));
        cm.props.put(vpn,new LinkProperties(new LinkAddress("10.0.0.3")));
        cm.active=cell;
        check(ServerBridge.lanAddress(a).isEmpty(),"cellular and VPN excluded");
        cm.caps.put(wifi,new NetworkCapabilities(NetworkCapabilities.TRANSPORT_WIFI));
        cm.props.put(wifi,new LinkProperties(new LinkAddress("127.0.0.1"),new LinkAddress("::1"),new LinkAddress("192.168.10.2")));
        cm.caps.put(eth,new NetworkCapabilities(NetworkCapabilities.TRANSPORT_ETHERNET));
        cm.props.put(eth,new LinkProperties(new LinkAddress("192.168.20.2")));
        check(ServerBridge.lanAddress(a).equals("192.168.10.2"),"LAN fallback even with cellular default");
        cm.active=eth;
        check(ServerBridge.lanAddress(a).equals("192.168.20.2"),"active ethernet preferred");
        cm.fail=true;
        check(ServerBridge.lanAddress(a).isEmpty(),"connectivity exception");
        cm.fail=false;Build.VERSION.SDK_INT=37;a.selfInfo.targetSdkVersion=37;
        check(!ServerBridge.lanAllowed(a)&&ServerBridge.lanAddress(a).isEmpty(),"denied local network");
        check(ServerBridge.requestLan(a).contains("Разрешите")&&a.lastRequestCode==702,"explicit LAN request");
        a.permissionResult=PackageManager.PERMISSION_GRANTED;
        check(ServerBridge.lanAllowed(a)&&ServerBridge.lanAddress(a).equals("192.168.20.2"),"grant permits LAN");
        a.permissionResult=PackageManager.PERMISSION_DENIED;a.failPermission=true;
        check(!ServerBridge.lanAllowed(a)&&ServerBridge.lanAddress(a).isEmpty(),"permission query exception is fail closed");
        a.failRequest=true;
        check(ServerBridge.requestLan(a).contains("Не удалось"),"LAN permission dialog failure");
        check(!ServerBridge.lanAllowed(null)&&ServerBridge.lanAddress(null).isEmpty(),"null bridge context");
        a.failPermission=false; a.selfInfo.targetSdkVersion=36;
        check(ServerBridge.lanAllowed(a),"legacy target");
        System.out.println("ServerBridge mock Android API: "+checks+" checks PASS");
    }
}
