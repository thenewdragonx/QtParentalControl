package org.qtparentalcontrol.server;

import android.content.Context;
import android.content.Intent;
import android.app.KeyguardManager;
import android.os.PowerManager;
import android.os.SystemClock;
import android.os.Build;
import android.hardware.display.DisplayManager;
import android.view.Display;
import java.io.File;
public final class ScreenObserverMockTest {
    private static void check(boolean b,String m){if(!b)throw new AssertionError(m);}
    private static final class Fixture {
        final Context c=new Context(new File("."));
        final PowerManager p=new PowerManager();
        final KeyguardManager k=new KeyguardManager();
        final DisplayManager d=new DisplayManager();
        Fixture(){c.services.put(PowerManager.class,p);c.services.put(KeyguardManager.class,k);c.services.put(DisplayManager.class,d);}
    }
    private static long generation(ScreenObserver o){return Long.parseLong(o.sample().split(" ")[1]);}
    private static int presence(ScreenObserver o){return Integer.parseInt(o.sample().split(" ")[2]);}
    public static void main(String[] args){
        {Fixture f=new Fixture();Build.VERSION.SDK_INT=36;SystemClock.elapsed=1234;
            ScreenObserver o=ScreenObserver.start(f.c);
            check(o!=null&&o.sample().equals("1234 1 2"),"awake unlocked display on");
            check(f.c.receiverFlags==Context.RECEIVER_NOT_EXPORTED,"non-exported receiver");
            f.p.interactive=false;f.c.broadcast(Intent.ACTION_SCREEN_OFF);SystemClock.elapsed=2000;
            check(o.sample().equals("2000 2 1"),"noninteractive");
            f.p.interactive=true;f.k.locked=true;f.c.broadcast(Intent.ACTION_SCREEN_ON);
            check(o.sample().equals("2000 3 1"),"keyguard");
            f.k.locked=false;f.c.broadcast(Intent.ACTION_USER_PRESENT);
            check(o.sample().equals("2000 4 2"),"user present / unlocked");
            f.d.display.state=Display.STATE_DOZE;f.d.change(Display.DEFAULT_DISPLAY);
            check(o.sample().equals("2000 5 1"),"dozing primary display even if power interactive");
            f.d.display.state=Display.STATE_OFF;f.d.change(Display.DEFAULT_DISPLAY);
            check(presence(o)==1,"display off with interactive device");
            f.d.display.state=Display.STATE_ON;f.d.change(Display.DEFAULT_DISPLAY);
            check(presence(o)==2,"display back");
            long g=generation(o);f.d.change(99);check(generation(o)==g,"ignore unrelated display");
            f.d.display.state=Display.STATE_UNKNOWN;check(presence(o)==0,"unknown display state");
            f.d.display=null;check(presence(o)==0,"missing display unknown");
            f.d.display=new Display();f.p.fail=true;check(presence(o)==0,"query failure unknown");
            f.p.fail=false;f.k.fail=true;check(presence(o)==0,"keyguard query failure unknown");
            o.close();o.close();check(f.c.receiver==null&&f.d.listener==null&&presence(o)==0,"close idempotent");
        }
        {Fixture f=new Fixture();f.d.fail=true;
            check(ScreenObserver.start(f.c)==null&&f.c.receiver==null,"partial registration cleanup");
        }
        {Fixture f=new Fixture();f.c.failReceiver=true;
            check(ScreenObserver.start(f.c)==null&&f.d.listener==null,"receiver failure");
        }
        {Fixture f=new Fixture();f.c.services.remove(PowerManager.class);
            check(ScreenObserver.start(f.c)==null&&f.c.receiver==null,"missing services");
        }
        {Fixture f=new Fixture();Build.VERSION.SDK_INT=28;
            ScreenObserver o=ScreenObserver.start(f.c);
            check(o!=null&&f.c.receiverFlags==0&&presence(o)==2,"legacy registration");
            o.close();
        }
        System.out.println("ScreenObserver mock Android API: 5 scenario groups PASS");
    }
}
