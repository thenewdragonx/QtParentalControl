package org.qtparentalcontrol.server;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.admin.DevicePolicyManager;
import android.content.ComponentName;
import android.content.pm.ApplicationInfo;
import android.provider.Telephony;
import android.telecom.TelecomManager;
import android.util.AtomicFile;
import android.widget.Toast;
import java.nio.file.*;
import java.io.IOException;
import java.util.Set;

public final class ManagedPolicyMockTest {
    private static final String A="test.game.alpha",B="test.game.beta",OTHER="other.game.outside";
    private static void check(boolean ok,String label){if(!ok)throw new AssertionError(label);}
    private static final class Fixture implements AutoCloseable {
        final Path root=Files.createTempDirectory("qpc-policy-test-");
        final Activity activity=new Activity(root.toFile());
        final DevicePolicyManager dpm=new DevicePolicyManager();
        final TelecomManager telecom=new TelecomManager();
        final Path dir=root.resolve("policy");
        Fixture()throws IOException{
            Files.createDirectories(dir);
            activity.services.put(DevicePolicyManager.class,dpm);
            activity.services.put(TelecomManager.class,telecom);
            for(String pkg:new String[]{A,B,OTHER,"test.system.game","test.dialer.game","test.sms.game","test.home.game","test.admin.game","test.regular.app","org.qtparentalcontrol.server","org.qtparentalcontrol.client"}){
                activity.pm.apps.put(pkg,new ApplicationInfo(0,ApplicationInfo.CATEGORY_GAME));
            }
            activity.pm.apps.get("test.system.game").flags=ApplicationInfo.FLAG_SYSTEM;
            activity.pm.apps.get("test.regular.app").category=-1;
            telecom.dialer="test.dialer.game";Telephony.Sms.defaultPackage="test.sms.game";
            activity.pm.homes.add("test.home.game");dpm.admins.add(new ComponentName("test.admin.game"));
            dpm.before=(pkg,restricted)->{
                if(restricted)try{
                    check(Files.readString(dir.resolve("pending")).contains(pkg+"\n"),"journal before DPM");
                }catch(IOException e){throw new AssertionError(e);}
            };
        }
        void config(String names)throws Exception{Files.writeString(dir.resolve("selected"),names);}
        void orphan(String names)throws Exception{Files.writeString(dir.resolve("pending"),names);}
        String pending()throws Exception{return Files.exists(dir.resolve("pending"))?Files.readString(dir.resolve("pending")):"";}
        @Override public void close()throws Exception{
            ManagedPolicy.end();
            try(var paths=Files.walk(root)){for(Path p:paths.sorted(java.util.Comparator.reverseOrder()).toList())Files.delete(p);}
        }
    }
    public static void main(String[] args)throws Exception{
        try(Fixture f=new Fixture()){
            f.dpm.owner=false;
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.REMINDER,"ordinary empty profile");
            check(!ManagedPolicy.apply(true),"ordinary no suspension");
            check(ManagedPolicy.end(),"ordinary stop");
            f.config(A+"\n");
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.ERROR,"owner required");
            check(f.dpm.calls.isEmpty(),"no DPM actions without owner");
            ManagedPolicy.end();
        }
        try(Fixture f=new Fixture()){
            ManagedPolicy.configure(f.activity);
            var dialog=AlertDialog.current;
            check(dialog.labels.length==3,"only safe user games in picker");
            for(int i=0;i<dialog.labels.length;i++)if(dialog.labels[i].endsWith(A)||dialog.labels[i].endsWith(B))dialog.choose(i,true);
            dialog.confirm();
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"selected games ready");
            check(ManagedPolicy.configure(f.activity).contains("Остановите"),"lease excludes configuration");
            check(ManagedPolicy.apply(true)&&f.dpm.suspended.equals(Set.of(A,B)),"apply selected only");
            check(ManagedPolicy.check(true),"verify applied");
            check(ManagedPolicy.apply(false)&&f.dpm.suspended.isEmpty()&&f.pending().isEmpty(),"release own games");
            check(ManagedPolicy.end(),"release on stop");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n"+B+"\n");f.dpm.failSuspend.add(B);
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"partial setup");
            check(!ManagedPolicy.apply(true)&&f.dpm.suspended.isEmpty()&&f.pending().isEmpty(),"partial apply rolled back");
            check(!ManagedPolicy.apply(true),"fault latch");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"journal setup");
            AtomicFile.failWriteFor="pending";
            check(!ManagedPolicy.apply(true)&&f.dpm.calls.isEmpty(),"failed journal prevents DPM");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");f.dpm.suspended.add(A);f.dpm.suspended.add(OTHER);
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"pre-existing suspension");
            check(!ManagedPolicy.apply(true)&&f.dpm.calls.isEmpty(),"do not own preexisting suspension");
            check(ManagedPolicy.end()&&f.dpm.suspended.equals(Set.of(A,OTHER)),"do not remove preexisting suspension");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");f.orphan(A+"\n");f.dpm.suspended.add(A);f.dpm.suspended.add(OTHER);
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"restart recovers old journal");
            check(f.dpm.suspended.equals(Set.of(OTHER))&&f.pending().isEmpty(),"release only journaled package");
            check(ManagedPolicy.apply(true),"restrict again on new command");
            f.dpm.failRelease.add(A);
            check(!ManagedPolicy.end()&&f.pending().contains(A),"failed release retains journal");
            f.dpm.failRelease.clear();
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY&&f.pending().isEmpty(),"retry release");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"eligibility change setup");
            check(ManagedPolicy.apply(true),"apply");
            f.telecom.dialer=A;
            check(!ManagedPolicy.check(true)&&f.dpm.suspended.isEmpty(),"role change rollback");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");f.orphan(A+"\n");f.dpm.suspended.add(A);
            Toast.last="";ManagedPolicy.recover(f.activity);AlertDialog.current.confirm();
            long deadline=System.nanoTime()+5_000_000_000L;
            while(Toast.last.isEmpty()&&System.nanoTime()<deadline)Thread.sleep(10);
            check(Toast.last.contains("сняты")&&f.pending().isEmpty()&&Files.readString(f.dir.resolve("selected")).isEmpty(),"local independent recovery");
        }
        try(Fixture f=new Fixture()){
            f.config("invalid\n");
            check(ManagedPolicy.begin(f.activity)==ManagedPolicy.ERROR&&f.dpm.calls.isEmpty(),"malformed config rejects");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");f.orphan(A+"\n");f.dpm.suspended.add(A);
            AtomicFile.failWriteFor="selected";
            Toast.last="";ManagedPolicy.recover(f.activity);AlertDialog.current.confirm();
            long deadline=System.nanoTime()+5_000_000_000L;
            while(Toast.last.isEmpty()&&System.nanoTime()<deadline)Thread.sleep(10);
            check(Toast.last.contains("не очищен")&&f.dpm.suspended.isEmpty()&&f.pending().isEmpty(),
                "recovery still releases games if clearing config failed");
        }
        try(Fixture f=new Fixture()){
            f.config(A+"\n");check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY,"role revoked setup");
            check(ManagedPolicy.apply(true),"suspend");f.dpm.owner=false;
            check(!ManagedPolicy.check(true)&&!ManagedPolicy.end()&&f.pending().contains(A),"lost role preserves pending journal");
            f.dpm.owner=true;check(ManagedPolicy.begin(f.activity)==ManagedPolicy.READY&&f.pending().isEmpty(),"role restored recovery");
        }
        System.out.println("ManagedPolicy mock Android API: 11 scenarios PASS");
    }
}
