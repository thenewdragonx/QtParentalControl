package android.app.admin;
import android.content.ComponentName;
import android.content.pm.PackageManager;
import java.util.*;
import java.util.function.BiConsumer;
public class DevicePolicyManager {
    public boolean owner=true,active=true;
    public final Set<String> suspended=new TreeSet<>(),failSuspend=new TreeSet<>(),failRelease=new TreeSet<>();
    public final List<ComponentName> admins=new ArrayList<>();
    public final List<String> calls=new ArrayList<>();
    public BiConsumer<String,Boolean> before=(n,b)->{};
    public boolean isDeviceOwnerApp(String pkg){return owner;}
    public boolean isAdminActive(ComponentName c){return active;}
    public List<ComponentName> getActiveAdmins(){return admins;}
    public boolean isPackageSuspended(ComponentName c,String pkg) throws PackageManager.NameNotFoundException {
        if(!owner)throw new SecurityException();
        return suspended.contains(pkg);
    }
    public String[] setPackagesSuspended(ComponentName c,String[] names,boolean restrict){
        if(!owner)throw new SecurityException();
        if(names.length!=1)throw new AssertionError("single package expected");
        String n=names[0];before.accept(n,restrict);calls.add((restrict?"+":"-")+n);
        if((restrict?failSuspend:failRelease).contains(n))return names;
        if(restrict)suspended.add(n);else suspended.remove(n);
        return new String[0];
    }
}
