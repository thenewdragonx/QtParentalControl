package android.app;
import android.content.Context;
import java.io.File;
public class Activity extends Context {
    public int permissionRequests=0,lastRequestCode=0;
    public String[] lastPermissions;
    public boolean failRequest=false;
    public void requestPermissions(String[] permissions,int code){
        if(failRequest)throw new SecurityException("mock request failure");
        permissionRequests++;lastRequestCode=code;lastPermissions=permissions;
    }
    public Activity(File dir){super(dir);}
    public void runOnUiThread(Runnable task){task.run();}
}
