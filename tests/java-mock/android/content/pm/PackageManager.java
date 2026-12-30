package android.content.pm;
import android.content.Intent;
import java.util.*;
public class PackageManager {
    public static final int PERMISSION_GRANTED=0,PERMISSION_DENIED=-1;
    public static class NameNotFoundException extends Exception {}
    public final Map<String,ApplicationInfo> apps=new TreeMap<>();
    public Intent getLaunchIntentForPackage(String name){return new Intent(Intent.ACTION_MAIN);}
    public final Set<String> homes=new TreeSet<>();
    public ApplicationInfo getApplicationInfo(String name,int flags) throws NameNotFoundException {
        if(!apps.containsKey(name))throw new NameNotFoundException();
        return apps.get(name);
    }
    public List<ResolveInfo> queryIntentActivities(Intent intent,int flags){
        List<ResolveInfo> out=new ArrayList<>();
        for(String pkg:Intent.CATEGORY_HOME.equals(intent.category)?homes:apps.keySet())out.add(new ResolveInfo(pkg));
        return out;
    }
}
