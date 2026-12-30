package org.qtparentalcontrol.server;
import android.app.*;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.hardware.display.DisplayManager;
import android.os.*;

public final class ReminderServiceMockTest {
    private static int checks=0;
    static void check(boolean ok,String text){if(!ok)throw new AssertionError(text);checks++;}
    static ReminderAndroidService service(boolean granted){
        ReminderAndroidService s=new ReminderAndroidService();
        s.permissionResult=granted?PackageManager.PERMISSION_GRANTED:PackageManager.PERMISSION_DENIED;
        s.services.put(NotificationManager.class,new NotificationManager());
        s.services.put(DisplayManager.class,new DisplayManager());
        s.services.put(PowerManager.class,new PowerManager());
        s.services.put(KeyguardManager.class,new KeyguardManager());
        return s;
    }
    static Intent action(ReminderAndroidService s,String a){return new Intent(s,ReminderAndroidService.class).setAction(a);}
    public static void main(String[] args){
        Build.VERSION.SDK_INT=36;
        ReminderAndroidService s=service(true);
        s.onCreate();
        check(s.created&&s.foreground&&!ReminderAndroidService.ready(),"promotion precedes authorization");
        check(s.onStartCommand(action(s,ServerBridge.ACTION_START),0,1)==s.START_NOT_STICKY&&ReminderAndroidService.ready(),"explicit start");
        NotificationManager nm=s.getSystemService(NotificationManager.class);
        ReminderAndroidService.publish("test");
        check(nm.posted.containsKey(7010)&&nm.posted.get(7010).ongoing,"persistent notice");
        ReminderAndroidService.showBreak();check(nm.posted.containsKey(7011),"break notice");
        ReminderAndroidService.clearBreak();check(!nm.posted.containsKey(7011),"dismiss break notice");
        check(!ReminderAndroidService.screenSample().isEmpty(),"screen observer created");
        Handler.deferred=true;
        ReminderAndroidService.showBreak();
        s.onStartCommand(action(s,ServerBridge.ACTION_STOP),0,2);
        Handler.flush();Handler.deferred=false;
        check(ReminderAndroidService.shouldStop()&&!ReminderAndroidService.ready()&&!nm.posted.containsKey(7011),"queued notice ignored after stop");
        nm.failCancel=true;s.failRemove=true;
        ReminderAndroidService.finishService();
        check(s.stopped,"cleanup failure must not prevent stopSelf");
        s.onDestroy();
        check(s.destroyed&&!ReminderAndroidService.ready()&&s.receiver==null&&s.getSystemService(DisplayManager.class).listener==null,"destroy cleanup after failures");
        s=service(false);s.onCreate();
        check(!s.foreground&&s.stopped&&!ReminderAndroidService.ready(),"notification permission denied");
        s.onStartCommand(action(s,ServerBridge.ACTION_START),0,1);
        check(ReminderAndroidService.shouldStop(),"denial cannot authorize");
        s.onDestroy();
        s=service(true);s.failPromote=true;s.onCreate();
        check(s.stopped&&!ReminderAndroidService.ready(),"promotion exception");
        s.onDestroy();
        s=service(true);s.onCreate();s.onStartCommand(action(s,ServerBridge.ACTION_START),0,1);
        s.permissionResult=PackageManager.PERMISSION_DENIED;
        check(!ReminderAndroidService.ready()&&ReminderAndroidService.shouldStop(),"notification permission revocation");
        s.onDestroy();
        s=service(true);s.onCreate();s.onStartCommand(action(s,ServerBridge.ACTION_START),0,1);
        s.onStartCommand(action(s,"unknown"),0,2);
        check(!ReminderAndroidService.ready()&&ReminderAndroidService.shouldStop(),"unknown action cannot keep service");
        s.onDestroy();
        s=service(true);s.onCreate();s.onStartCommand(null,0,1);
        check(!ReminderAndroidService.ready()&&ReminderAndroidService.shouldStop(),"null intent cannot authorize");
        s.onDestroy();
        s=service(true);s.services.remove(NotificationManager.class);s.onCreate();
        check(s.stopped&&!ReminderAndroidService.ready(),"missing NotificationManager");
        s.onDestroy();
        check(s.destroyed,"destroy safe without NotificationManager");
        s=service(true);s.onCreate();s.onStartCommand(action(s,ServerBridge.ACTION_START),0,1);
        nm=s.getSystemService(NotificationManager.class);nm.failNotify=true;
        ReminderAndroidService.publish("test failure");
        check(ReminderAndroidService.shouldStop()&&!ReminderAndroidService.ready(),"notification publishing failure causes stop");
        nm.failCancel=true;ReminderAndroidService.clearBreak();
        ReminderAndroidService.finishService();
        check(s.stopped,"clear failure and publish failure still permit shutdown of service");
        s.onDestroy();
        System.out.println("ReminderAndroidService mock Qt/Android API: "+checks+" checks PASS");
    }
}
