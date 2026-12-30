package android.app;
public class KeyguardManager {
    public boolean locked=false,fail=false;
    public boolean isKeyguardLocked(){if(fail)throw new IllegalStateException();return locked;}
}
