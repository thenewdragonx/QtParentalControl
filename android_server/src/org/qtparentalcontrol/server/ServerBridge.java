package org.qtparentalcontrol.server;

import android.app.Activity;
import android.app.NotificationManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Build;
import java.net.Inet4Address;
import java.net.InetAddress;

/** Called from the visible Qt Activity, or from the separate service process. */
public final class ServerBridge {
    private ServerBridge() {}
    static final String ACTION_START="org.qtparentalcontrol.server.START";
    static final String ACTION_STOP="org.qtparentalcontrol.server.STOP";
    static final String NOTIFICATIONS="android.permission.POST_NOTIFICATIONS";
    static final String LAN="android.permission.ACCESS_LOCAL_NETWORK";

    public static String filesDir(Context c) { return c.getFilesDir().getAbsolutePath(); }

    static boolean notificationAllowed(Context c) {
        try {
            NotificationManager nm=c.getSystemService(NotificationManager.class);
            if(nm==null || !nm.areNotificationsEnabled()) return false;
            if(Build.VERSION.SDK_INT>=26) {
                android.app.NotificationChannel channel=nm.getNotificationChannel(ReminderAndroidService.CHANNEL);
                if(channel!=null && channel.getImportance()==NotificationManager.IMPORTANCE_NONE) return false;
                channel=nm.getNotificationChannel(ReminderAndroidService.BREAK_CHANNEL);
                if(channel!=null && channel.getImportance()==NotificationManager.IMPORTANCE_NONE) return false;
            }
            return Build.VERSION.SDK_INT<33 || c.checkSelfPermission(NOTIFICATIONS)==PackageManager.PERMISSION_GRANTED;
        } catch(RuntimeException e) { return false; }
    }
    public static String start(Context c) {
        if(!(c instanceof Activity)) return "Откройте экран настройки сервера.";
        Activity a=(Activity)c;
        try {
            if(Build.VERSION.SDK_INT>=33 && a.checkSelfPermission(NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED) {
                a.requestPermissions(new String[]{NOTIFICATIONS},701);
                return "Разрешите уведомления, затем снова нажмите «Запустить».";
            }
            if(!notificationAllowed(c)) return "Разрешите уведомления и оба канала в настройках Android.";
            Intent intent=new Intent(c,ReminderAndroidService.class).setAction(ACTION_START);
            c.startForegroundService(intent);
            return "Запуск службы…";
        } catch(RuntimeException e) {
            return "Не удалось запустить службу. Проверьте разрешения Android и откройте приложение.";
        }
    }
    static boolean lanAllowed(Context c) {
        if(c==null)return false;
        try {
            return Build.VERSION.SDK_INT<37 || c.getApplicationInfo().targetSdkVersion<37
                || c.checkSelfPermission(LAN)==PackageManager.PERMISSION_GRANTED;
        }catch(RuntimeException e){return false;}
    }
    public static String requestLan(Context c) {
        if(!(c instanceof Activity)) return "Откройте экран настройки сервера.";
        try {
            if(lanAllowed(c)) return "Доступ к локальной сети разрешён или не требуется этой версии Android.";
            ((Activity)c).requestPermissions(new String[]{LAN},702);
            return "Разрешите локальную сеть для обнаружения и команд.";
        } catch(RuntimeException e) {
            return "Не удалось запросить локальную сеть. Проверьте разрешения в настройках Android.";
        }
    }
    // Choose a Wi-Fi/Ethernet interface; never listen on the mobile-data
    // address or a wildcard. Allow Wi-Fi without Internet connectivity.
    public static String lanAddress(Context c) {
        if(!lanAllowed(c)) return "";
        try {
            ConnectivityManager cm=c.getSystemService(ConnectivityManager.class);
            if(cm==null)return "";
            String best="";
            Network active=cm.getActiveNetwork();
            for(Network n:cm.getAllNetworks()) {
                NetworkCapabilities cap=cm.getNetworkCapabilities(n);
                if(cap==null||cap.hasTransport(NetworkCapabilities.TRANSPORT_VPN)
                    ||(!cap.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)
                        &&!cap.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)))continue;
                LinkProperties props=cm.getLinkProperties(n);
                if(props==null)continue;
                for(LinkAddress la:props.getLinkAddresses()){
                    InetAddress ip=la.getAddress();
                    if(ip instanceof Inet4Address&&!ip.isLoopbackAddress()&&!ip.isAnyLocalAddress()){
                        String host=ip.getHostAddress();
                        if(n.equals(active))return host;
                        if(best.isEmpty()||host.compareTo(best)<0)best=host;
                    }
                }
            }
            return best;
        }catch(RuntimeException e){return "";}
    }
}
