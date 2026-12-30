package org.qtproject.qt.android.bindings;
import android.content.Context;
import android.content.Intent;
import android.app.Notification;
import java.io.File;
public class QtService extends Context {
    public static final int START_NOT_STICKY=2,STOP_FOREGROUND_REMOVE=1;
    public boolean foreground=false,stopped=false,created=false,destroyed=false,failPromote=false,failRemove=false;
    public QtService(){super(new File("."));}
    public void onCreate(){created=true;}
    public int onStartCommand(Intent intent,int flags,int id){return START_NOT_STICKY;}
    public void startForeground(int id,Notification n){if(failPromote)throw new SecurityException();foreground=true;}
    public void stopForeground(int flags){if(failRemove)throw new SecurityException();foreground=false;}
    public void stopSelf(){stopped=true;}
    public void onDestroy(){destroyed=true;}
}
