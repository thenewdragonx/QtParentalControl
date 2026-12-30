package org.qtparentalcontrol.server;

import android.app.KeyguardManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.view.Display;

/**
 * Read only device/display/keyguard state in the visible service process.
 * No access to app usage, input, screen contents, accessibility or location.
 * C++ measures conservative gaps between samples; this class only observes.
 */
public final class ScreenObserver implements AutoCloseable {
    private final Context context;
    private final PowerManager power;
    private final KeyguardManager keyguard;
    private final DisplayManager displays;
    private long generation=1;
    private boolean receiverRegistered=false,displayRegistered=false,closed=false;
    private final BroadcastReceiver receiver=new BroadcastReceiver(){
        @Override public void onReceive(Context c,Intent intent){
            String action=intent==null?null:intent.getAction();
            if(Intent.ACTION_SCREEN_ON.equals(action)||Intent.ACTION_SCREEN_OFF.equals(action)
                ||Intent.ACTION_USER_PRESENT.equals(action))changed();
        }
    };
    private final DisplayManager.DisplayListener listener=new DisplayManager.DisplayListener(){
        @Override public void onDisplayAdded(int id){if(id==Display.DEFAULT_DISPLAY)changed();}
        @Override public void onDisplayRemoved(int id){if(id==Display.DEFAULT_DISPLAY)changed();}
        @Override public void onDisplayChanged(int id){if(id==Display.DEFAULT_DISPLAY)changed();}
    };
    private synchronized void changed(){
        if(!closed)generation=generation==Long.MAX_VALUE?1:generation+1;
    }
    private ScreenObserver(Context c){
        context=c.getApplicationContext();
        power=context.getSystemService(PowerManager.class);
        keyguard=context.getSystemService(KeyguardManager.class);
        displays=context.getSystemService(DisplayManager.class);
    }
    public static ScreenObserver start(Context c){
        ScreenObserver observer=null;
        try{
            observer=new ScreenObserver(c);
            observer.register();
            return observer;
        }catch(RuntimeException e){
            if(observer!=null)observer.close();
            return null;
        }
    }
    private synchronized void register(){
        if(power==null||keyguard==null||displays==null)throw new IllegalStateException("screen services");
        IntentFilter filter=new IntentFilter();
        filter.addAction(Intent.ACTION_SCREEN_ON);
        filter.addAction(Intent.ACTION_SCREEN_OFF);
        filter.addAction(Intent.ACTION_USER_PRESENT);
        // These are system screen/user-present broadcasts. Avoid an exported
        // app receiver; dynamic only for the life of the visible service.
        if(Build.VERSION.SDK_INT>=33)context.registerReceiver(receiver,filter,Context.RECEIVER_NOT_EXPORTED);
        else context.registerReceiver(receiver,filter);
        receiverRegistered=true;
        displays.registerDisplayListener(listener,new Handler(Looper.getMainLooper()));
        displayRegistered=true;
    }
    /** ASCII boot elapsed milliseconds, observed generation, presence 0/1/2. */
    public synchronized String sample(){
        int presence=0;
        if(!closed&&receiverRegistered&&displayRegistered){
            try{
                Display display=displays.getDisplay(Display.DEFAULT_DISPLAY);
                if(display!=null){
                    int state=display.getState();
                    if(state!=Display.STATE_UNKNOWN){
                        boolean active=power.isInteractive()&&state==Display.STATE_ON&&!keyguard.isKeyguardLocked();
                        presence=active?2:1;
                    }
                }
            }catch(RuntimeException ignored){presence=0;}
        }
        return SystemClock.elapsedRealtime()+" "+generation+" "+presence;
    }
    @Override public synchronized void close(){
        if(closed)return;
        closed=true;
        if(displayRegistered){
            try{displays.unregisterDisplayListener(listener);}catch(RuntimeException ignored){}
            displayRegistered=false;
        }
        if(receiverRegistered){
            try{context.unregisterReceiver(receiver);}catch(RuntimeException ignored){}
            receiverRegistered=false;
        }
    }
}
