package android.hardware.display;
import android.view.Display;
import android.os.Handler;
public class DisplayManager {
    public interface DisplayListener {
        void onDisplayAdded(int id);void onDisplayRemoved(int id);void onDisplayChanged(int id);
    }
    public Display display=new Display();
    public DisplayListener listener=null;
    public boolean fail=false;
    public Display getDisplay(int id){return id==Display.DEFAULT_DISPLAY?display:null;}
    public void registerDisplayListener(DisplayListener l,Handler h){
        if(fail)throw new IllegalStateException("mock display registration failure");listener=l;
    }
    public void unregisterDisplayListener(DisplayListener l){if(listener==l)listener=null;}
    public void change(int id){if(listener!=null)listener.onDisplayChanged(id);}
}
