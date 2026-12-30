package android.view;
public class Display {
    public static final int DEFAULT_DISPLAY=0,STATE_ON=2,STATE_OFF=1,STATE_DOZE=3,STATE_UNKNOWN=0;
    public int state=STATE_ON;
    public int getState(){return state;}
}
