package org.qtparentalcontrol.server;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Intent;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import org.qtproject.qt.android.bindings.QtService;

/** Visible, non-exported, explicitly started foreground reminder service. */
public final class ReminderAndroidService extends QtService {
    static final String CHANNEL="qpc_service";
    static final String BREAK_CHANNEL="qpc_break";
    private static final int RUN_ID=7010,BREAK_ID=7011;
    private static volatile ReminderAndroidService instance;
    private static volatile boolean promoted=false,authorized=false,stopping=false;
    private final Handler main=new Handler(Looper.getMainLooper());
    private volatile ScreenObserver screenObserver;

    private int statusIcon() {
        // Resource lookup does not depend on the Gradle-generated R namespace
        // (qmake and CMake deployment may configure it differently).
        int icon=getResources().getIdentifier("qpc_status","drawable",getPackageName());
        return icon!=0?icon:android.R.drawable.ic_dialog_info;
    }
    private Notification.Builder builder(String channel) {
        return new Notification.Builder(this,channel).setSmallIcon(statusIcon());
    }
    private PendingIntent openActivity() {
        Intent launch=getPackageManager().getLaunchIntentForPackage(getPackageName());
        if(launch==null)return null;
        return PendingIntent.getActivity(this,0,launch,PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
    }
    private PendingIntent stopAction() {
        Intent intent=new Intent(this,ReminderAndroidService.class).setAction(ServerBridge.ACTION_STOP);
        return PendingIntent.getService(this,1,intent,PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
    }
    private Notification ongoing(String text) {
        Notification.Builder b=builder(CHANNEL).setContentTitle("Родительский контроль")
            .setContentText(text).setStyle(new Notification.BigTextStyle().bigText(text))
            .setOngoing(true).setOnlyAlertOnce(true)
            .addAction(new Notification.Action.Builder(statusIcon(),"Остановить",stopAction()).build());
        PendingIntent open=openActivity();if(open!=null)b.setContentIntent(open);
        return b.build();
    }
    @Override public void onCreate() {
        instance=this;promoted=false;authorized=false;stopping=false;
        // Promote before Qt/Keystore initialization, not after native main.
        try {
            NotificationManager nm=getSystemService(NotificationManager.class);
            nm.createNotificationChannel(new NotificationChannel(CHANNEL,"Работа сервера",NotificationManager.IMPORTANCE_LOW));
            nm.createNotificationChannel(new NotificationChannel(BREAK_CHANNEL,"Напоминания о перерыве",NotificationManager.IMPORTANCE_DEFAULT));
            if(ServerBridge.notificationAllowed(this)) {
                // API 34+ gets the declared specialUse type from the manifest.
                startForeground(RUN_ID,ongoing("Запуск локального таймера…"));
                promoted=true;
            } else stopping=true;
        }catch(RuntimeException e){stopping=true;}
        if(promoted)screenObserver=ScreenObserver.start(this);
        if(!promoted)stopSelf();
        super.onCreate();
    }
    @Override public int onStartCommand(Intent intent,int flags,int startId) {
        String action=intent==null?null:intent.getAction();
        if(ServerBridge.ACTION_START.equals(action)&&promoted&&!stopping) authorized=true;
        else stopping=true; // No implicit/unknown action can authorize or keep the service active.
        super.onStartCommand(intent,flags,startId);
        if(!promoted)stopSelf();
        return START_NOT_STICKY;
    }
    public static boolean ready() {
        ReminderAndroidService s=instance;
        return s!=null&&promoted&&authorized&&!stopping&&ServerBridge.notificationAllowed(s);
    }
    public static boolean shouldStop() {
        ReminderAndroidService s=instance;
        return s==null||stopping||(promoted&&!ServerBridge.notificationAllowed(s));
    }
    public static String screenSample() {
        ReminderAndroidService s=instance;
        ScreenObserver observer=s==null?null:s.screenObserver;
        return observer==null?"":observer.sample();
    }
    public static void publish(String text) {
        ReminderAndroidService s=instance;
        if(s==null)return;
        s.main.post(()->{
            if(instance!=s||!promoted||stopping)return;
            try{s.getSystemService(NotificationManager.class).notify(RUN_ID,s.ongoing(text));}
            catch(RuntimeException e){stopping=true;}
        });
    }
    public static void showBreak() {
        ReminderAndroidService s=instance;
        if(s==null)return;
        s.main.post(()->{
            if(instance!=s||!promoted||stopping)return;
            try {
                Notification.Builder b=s.builder(BREAK_CHANNEL).setContentTitle("Пора сделать перерыв!")
                    .setContentText("Разрешённое время закончилось или родитель попросил сделать перерыв.")
                    .setStyle(new Notification.BigTextStyle().bigText("Разрешённое время закончилось или родитель попросил сделать перерыв."))
                    .setAutoCancel(true).setTimeoutAfter(60000);
                PendingIntent open=s.openActivity();if(open!=null)b.setContentIntent(open);
                s.getSystemService(NotificationManager.class).notify(BREAK_ID,b.build());
            }catch(RuntimeException e){stopping=true;}
        });
    }
    public static void clearBreak() {
        ReminderAndroidService s=instance;
        if(s!=null)s.main.post(()->{
            if(instance==s)s.cancelBreakSafely();
        });
    }
    private void cancelBreakSafely() {
        try {
            NotificationManager nm=getSystemService(NotificationManager.class);
            if(nm!=null)nm.cancel(BREAK_ID);
        }catch(RuntimeException ignored){}
    }
    private void removeForegroundSafely() {
        try {stopForeground(STOP_FOREGROUND_REMOVE);}catch(RuntimeException ignored){}
    }
    public static void finishService() {
        ReminderAndroidService s=instance;
        if(s==null)return;
        stopping=true;
        s.main.post(()->{
            if(instance!=s)return;
            s.cancelBreakSafely();
            s.removeForegroundSafely();
            s.stopSelf();
        });
    }
    @Override public void onDestroy() {
        stopping=true;promoted=false;authorized=false;
        ScreenObserver observer=screenObserver;screenObserver=null;
        if(observer!=null)observer.close();
        boolean released=false;
        try {released=ManagedPolicy.end();}catch(RuntimeException ignored){}
        cancelBreakSafely();
        // Separate, dismissible recovery notice survives normal FGS removal.
        // A force-kill cannot guarantee that onDestroy is invoked.
        try {
            NotificationManager nm=getSystemService(NotificationManager.class);
            if(nm!=null&&!released){
                Notification.Builder b=builder(BREAK_CHANNEL)
                    .setContentTitle("Проверьте снятие ограничений")
                    .setContentText("Откройте сервер: «Снять ограничения / очистить выбор».")
                    .setAutoCancel(true);
                PendingIntent open=openActivity();if(open!=null)b.setContentIntent(open);
                nm.notify(ManagedPolicy.RECOVERY_NOTICE,b.build());
            }else if(nm!=null)nm.cancel(ManagedPolicy.RECOVERY_NOTICE);
        }catch(RuntimeException ignored){}
        removeForegroundSafely();
        instance=null;
        super.onDestroy();
    }
}
