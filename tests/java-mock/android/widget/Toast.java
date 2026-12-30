package android.widget;
import android.content.Context;
public class Toast {
    public static final int LENGTH_LONG=1;
    public static volatile String last="";
    private final String text;
    private Toast(String message){text=message;}
    public static Toast makeText(Context c,CharSequence t,int duration){return new Toast(t.toString());}
    public void show(){last=text;}
}
