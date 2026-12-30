package org.qtparentalcontrol.server;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.NotificationManager;
import android.app.admin.DevicePolicyManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.provider.Telephony;
import android.telecom.TelecomManager;
import android.util.AtomicFile;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;

/**
 * Explicit opt-in suspension of selected, non-system, launcher-visible games.
 * No remote package selection; no device lock / kiosk / anti-removal action.
 * All service and local recovery access is serialized with a cross-process lock.
 */
public final class ManagedPolicy {
    private ManagedPolicy() {}
    static final int MAX=16, BYTES=4096, RECOVERY_NOTICE=7012;
    // Numeric result shared with the portable Qt state machine.
    public static final int REMINDER=0, READY=1, ERROR=3;
    private static Lease active;
    private static Set<String> selected=new TreeSet<>();
    private static boolean fault=false;

    private static final class Lease implements AutoCloseable {
        final Context context;
        final File directory;
        final RandomAccessFile handle;
        final FileLock lock;
        Lease(Context c) throws Exception {
            context=c.getApplicationContext();
            directory=new File(context.getFilesDir(),"policy");
            if(!directory.isDirectory()&&!directory.mkdir())throw new IOException("directory");
            RandomAccessFile h=new RandomAccessFile(new File(directory,"lease"),"rw");
            FileLock acquired=null;
            try {
                acquired=h.getChannel().tryLock();
                if(acquired==null)throw new IOException("busy");
            } catch(Exception e) {h.close();throw e;}
            handle=h;lock=acquired;
        }
        AtomicFile config(){return new AtomicFile(new File(directory,"selected"));}
        AtomicFile journal(){return new AtomicFile(new File(directory,"pending"));}
        @Override public void close(){
            try{lock.release();}catch(IOException ignored){}
            try{handle.close();}catch(IOException ignored){}
        }
    }
    private static boolean validName(String s){
        return s!=null&&s.length()<=200&&s.matches("[a-zA-Z][a-zA-Z0-9_]*(\\.[a-zA-Z0-9_]+)+");
    }
    private static Set<String> read(AtomicFile file) throws IOException {
        byte[] data;
        try(FileInputStream in=file.openRead(); ByteArrayOutputStream out=new ByteArrayOutputStream()){
            byte[] buffer=new byte[512];int n;
            while((n=in.read(buffer))!=-1){
                if(n==0||out.size()+n>BYTES)throw new IOException("size");
                out.write(buffer,0,n);
            }
            data=out.toByteArray();
        }catch(FileNotFoundException e){
            File base=file.getBaseFile();
            if(base.exists()||new File(base.getPath()+".bak").exists())throw e;
            return new TreeSet<>();
        }
        Set<String> names=new TreeSet<>();
        if(data.length==0)return names;
        String value=new String(data,StandardCharsets.US_ASCII);
        if(!value.endsWith("\n"))throw new IOException("format");
        for(String name:value.substring(0,value.length()-1).split("\n",-1)){
            if(!validName(name)||!names.add(name)||names.size()>MAX)throw new IOException("format");
        }
        return names;
    }
    private static void write(AtomicFile file,Set<String> names) throws IOException {
        if(names.size()>MAX)throw new IOException("count");
        StringBuilder body=new StringBuilder();
        for(String name:names){
            if(!validName(name))throw new IOException("name");
            body.append(name).append('\n');
        }
        byte[] data=body.toString().getBytes(StandardCharsets.US_ASCII);
        if(data.length>BYTES)throw new IOException("size");
        FileOutputStream out=file.startWrite();
        try{out.write(data);out.getFD().sync();file.finishWrite(out);}
        catch(IOException | RuntimeException e){file.failWrite(out);throw e;}
        // AtomicFile.finishWrite is void; verify the visible committed record.
        if(!read(file).equals(names))throw new IOException("verification");
    }
    private static DevicePolicyManager dpm(Context c){return c.getSystemService(DevicePolicyManager.class);}
    private static ComponentName admin(Context c){return new ComponentName(c,PolicyAdminReceiver.class);}
    private static boolean owner(Context c){
        DevicePolicyManager d=dpm(c);
        return d!=null&&d.isDeviceOwnerApp(c.getPackageName())&&d.isAdminActive(admin(c));
    }
    private static boolean eligible(Context c,String name) throws Exception {
        if(!validName(name)||name.equals(c.getPackageName())||name.equals("org.qtparentalcontrol.client"))return false;
        PackageManager pm=c.getPackageManager();
        ApplicationInfo a=pm.getApplicationInfo(name,0);
        // Conservative MVP: only games identified by Android and installed by the user.
        if((a.flags&(ApplicationInfo.FLAG_SYSTEM|ApplicationInfo.FLAG_UPDATED_SYSTEM_APP))!=0
            ||a.category!=ApplicationInfo.CATEGORY_GAME)return false;
        DevicePolicyManager d=dpm(c);
        List<ComponentName> admins=d.getActiveAdmins();
        if(admins!=null)for(ComponentName component:admins)if(name.equals(component.getPackageName()))return false;
        TelecomManager telecom=c.getSystemService(TelecomManager.class);
        if(telecom!=null&&name.equals(telecom.getDefaultDialerPackage()))return false;
        if(name.equals(Telephony.Sms.getDefaultSmsPackage(c)))return false;
        for(ResolveInfo home:pm.queryIntentActivities(new Intent(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_HOME),0)){
            if(home.activityInfo!=null&&name.equals(home.activityInfo.packageName))return false;
        }
        return true;
    }
    private static Map<String,String> candidates(Context c) throws Exception {
        Map<String,String> games=new TreeMap<>();
        PackageManager pm=c.getPackageManager();
        for(ResolveInfo r:pm.queryIntentActivities(new Intent(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_LAUNCHER),0)){
            if(r.activityInfo==null)continue;
            String name=r.activityInfo.packageName;
            try{
                if(eligible(c,name)){
                    String label=r.loadLabel(pm).toString().replaceAll("[\\p{Cntrl}]"," ");
                    if(label.length()>100)label=label.substring(0,100);
                    games.put(name,label+"\n"+name);
                }
            }catch(Exception ignored){/* Cannot verify eligibility: do not offer. */}
        }
        return games;
    }
    // Only remove suspensions that were journaled by this app. Never iterate
    // over installed packages to release them. Persist unresolved names.
    private static boolean release(Lease l) {
        try {
            Set<String> pending=read(l.journal());
            if(pending.isEmpty())return true;
            if(!owner(l.context))return false;
            DevicePolicyManager d=dpm(l.context);ComponentName admin=admin(l.context);
            for(String name:new ArrayList<>(pending)){
                try {
                    String[] failed=d.setPackagesSuspended(admin,new String[]{name},false);
                    if(failed.length==0&&!d.isPackageSuspended(admin,name)){
                        pending.remove(name);write(l.journal(),pending);
                    }
                }catch(Exception ignored){/* Preserve the journal on uncertain release. */}
            }
            return read(l.journal()).isEmpty();
        }catch(Exception e){return false;}
    }
    private static boolean suspend(Lease l) {
        try{
            if(!owner(l.context)||selected.isEmpty()||!read(l.journal()).isEmpty())return false;
            DevicePolicyManager d=dpm(l.context);ComponentName admin=admin(l.context);
            for(String name:selected){
                if(!eligible(l.context,name)||d.isPackageSuspended(admin,name))return false;
            }
            Set<String> pending=new TreeSet<>();
            for(String name:selected){
                // Fail closed if another actor or app update changed eligibility.
                if(!owner(l.context)||!eligible(l.context,name)||d.isPackageSuspended(admin,name))throw new IOException("changed");
                pending.add(name);
                write(l.journal(),pending); // BEFORE applying the action
                String[] failed=d.setPackagesSuspended(admin,new String[]{name},true);
                if(failed.length!=0||!d.isPackageSuspended(admin,name))throw new IOException("not applied");
            }
            return true;
        }catch(Exception e){return false;}
    }
    public static synchronized int begin(Context c){
        if(active!=null)return ERROR;
        try{
            active=new Lease(c);fault=false;
            if(!release(active)){fault=true;return ERROR;}
            selected=read(active.config());
            if(selected.isEmpty())return REMINDER;
            if(!owner(active.context)){fault=true;return ERROR;}
            for(String name:selected)if(!eligible(active.context,name)){fault=true;return ERROR;}
            return READY;
        }catch(Exception e){fault=true;return ERROR;}
    }
    public static synchronized boolean apply(boolean restricted){
        if(active==null)return false;
        if(!restricted){
            boolean ok=release(active);if(!ok)fault=true;return ok;
        }
        if(fault||selected.isEmpty())return false;
        if(suspend(active))return true;
        fault=true;release(active);return false; // rollback partial requests
    }
    public static synchronized boolean check(boolean restricted){
        if(active==null||fault)return false;
        try{
            if(selected.isEmpty())return read(active.journal()).isEmpty();
            if(!owner(active.context))throw new IOException("owner");
            Set<String> journal=read(active.journal());
            if(!journal.equals(restricted?selected:new TreeSet<String>()))throw new IOException("journal");
            for(String name:selected){
                if(!eligible(active.context,name))throw new IOException("eligibility");
                if(restricted&&!dpm(active.context).isPackageSuspended(admin(active.context),name))throw new IOException("state");
            }
            return true;
        }catch(Exception e){fault=true;release(active);return false;}
    }
    public static synchronized boolean end(){
        if(active==null)return !fault;
        boolean ok=release(active);
        active.close();active=null;selected=new TreeSet<>();fault=!ok;
        return ok;
    }
    // UI process only; service must be stopped. Configuration is never accepted from LAN.
    public static String configure(Context c){
        if(!(c instanceof Activity))return "Откройте экран сервера.";
        Activity a=(Activity)c;
        try(Lease l=new Lease(c)){
            if(!read(l.journal()).isEmpty())return "Сначала снимите оставшиеся ограничения.";
            if(!owner(c))return "Device Owner не настроен. Доступны только напоминания.";
            Set<String> old=read(l.config());
            Map<String,String> games=candidates(c);
            String[] ids=games.keySet().toArray(new String[0]);
            String[] labels=games.values().toArray(new String[0]);
            boolean[] checked=new boolean[ids.length];
            for(int i=0;i<ids.length;i++)checked[i]=old.contains(ids[i]);
            new AlertDialog.Builder(a).setTitle("Выберите до 16 необязательных игр")
                .setMultiChoiceItems(labels,checked,(dialog,which,on)->checked[which]=on)
                .setNegativeButton("Отмена",null)
                .setPositiveButton("Сохранить",(dialog,which)->{
                    Set<String> next=new TreeSet<>();
                    for(int i=0;i<ids.length;i++)if(checked[i])next.add(ids[i]);
                    String message;
                    try(Lease confirm=new Lease(a)){
                        if(!owner(a)||!read(confirm.journal()).isEmpty()||next.size()>MAX)throw new IOException("selection");
                        for(String name:next)if(!eligible(a,name))throw new IOException("eligibility");
                        write(confirm.config(),next);
                        message=next.isEmpty()?"Режим напоминаний":"Выбрано игр: "+next.size()+". Запустите службу.";
                    }catch(Exception e){message="Не удалось сохранить выбор. Служба должна быть остановлена; максимум 16 игр.";}
                    Toast.makeText(a,message,Toast.LENGTH_LONG).show();
                }).show();
            return "Выберите только игры, не нужные для связи и безопасности. Пустой список — напоминания.";
        }catch(Exception e){return "Остановите службу перед настройкой или проверьте локальный профиль.";}
    }
    /** Emergency release is local and independent of the Qt service/IPC. */
    public static String recover(Context c){
        if(!(c instanceof Activity))return "Откройте экран сервера.";
        Activity a=(Activity)c;
        // DPM/file calls off the Android UI thread.
        new AlertDialog.Builder(a).setTitle("Снять ограничения")
            .setMessage("Служба должна быть остановлена. Список игр будет очищен; повторное применение потребует новой настройки.")
            .setNegativeButton("Отмена",null).setPositiveButton("Снять",(d,w)->{
                new Thread(()->{
                    String message;
                    try(Lease l=new Lease(a)){
                        // Clearing the future configuration must not prevent
                        // a release attempt when the filesystem fails.
                        boolean cleared=true;
                        try{write(l.config(),new TreeSet<>());}catch(Exception e){cleared=false;}
                        boolean released=release(l);
                        if(released){
                            NotificationManager nm=a.getSystemService(NotificationManager.class);
                            if(nm!=null)nm.cancel(RECOVERY_NOTICE);
                        }
                        message=released?(cleared?"Ограничения этого приложения сняты.":
                            "Ограничения сняты, но выбор игр не очищен. Не запускайте новую политику до исправления профиля."):
                            "Не удалось подтвердить снятие. Журнал сохранён; проверьте Device Owner.";
                    }catch(Exception e){message="Служба ещё работает или профиль недоступен. Остановите её и повторите.";}
                    final String result=message;
                    a.runOnUiThread(()->Toast.makeText(a,result,Toast.LENGTH_LONG).show());
                },"qpc-policy-recovery").start();
            }).show();
        return "Локальное восстановление доступа";
    }
    public static String status(Context c){
        try(Lease l=new Lease(c)){
            int count=read(l.config()).size(),pending=read(l.journal()).size();
            return (owner(c)?"Device Owner":"Обычное устройство")+" · выбрано игр: "+count+
                (pending>0?" · остаётся записей для снятия: "+pending:"");
        }catch(Exception e){return "Профиль политики занят или недоступен.";}
    }
}
