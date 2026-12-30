package android.content;
import java.io.File;
import java.util.HashMap;
import java.util.Map;
import android.content.pm.PackageManager;
public class Context {
    public static final int RECEIVER_NOT_EXPORTED=4;
    public BroadcastReceiver receiver;
    public IntentFilter filter;
    public int receiverFlags=0;
    public boolean failReceiver=false;
    public final File files;
    public final android.content.pm.ApplicationInfo selfInfo=new android.content.pm.ApplicationInfo(0,-1);
    public int foregroundStarts=0;
    public Intent lastForegroundIntent;
    public boolean failForegroundStart=false;
    public ComponentName startForegroundService(Intent intent){
        if(failForegroundStart)throw new IllegalStateException("mock FGS start failure");
        foregroundStarts++;lastForegroundIntent=intent;return null;
    }
    public android.content.res.Resources getResources(){return new android.content.res.Resources();}
    public int permissionResult=PackageManager.PERMISSION_DENIED;
    public boolean failPermission=false;
    public android.content.pm.ApplicationInfo getApplicationInfo(){return selfInfo;}
    public int checkSelfPermission(String permission){
        if(failPermission)throw new SecurityException("mock permission failure");
        return permissionResult;
    }
    public final PackageManager pm=new PackageManager();
    public final Map<Class<?>,Object> services=new HashMap<>();
    public Context(File directory){files=directory;}
    public Intent registerReceiver(BroadcastReceiver r,IntentFilter f){
        return registerReceiver(r,f,0);
    }
    public Intent registerReceiver(BroadcastReceiver r,IntentFilter f,int flags){
        if(failReceiver)throw new IllegalStateException("mock receiver failure");
        receiver=r;filter=f;receiverFlags=flags;return null;
    }
    public void unregisterReceiver(BroadcastReceiver r){if(receiver==r){receiver=null;filter=null;}}
    public void broadcast(String action){
        if(receiver!=null&&filter.actions.contains(action))receiver.onReceive(this,new Intent(action));
    }
    public Context getApplicationContext(){return this;}
    public File getFilesDir(){return files;}
    public String getPackageName(){return "org.qtparentalcontrol.server";}
    public PackageManager getPackageManager(){return pm;}
    public <T> T getSystemService(Class<T> type){return type.cast(services.get(type));}
}
