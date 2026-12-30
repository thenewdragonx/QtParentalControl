package android.os;
public class PowerManager {
    public boolean interactive=true,fail=false;
    public boolean isInteractive(){if(fail)throw new IllegalStateException();return interactive;}
}
