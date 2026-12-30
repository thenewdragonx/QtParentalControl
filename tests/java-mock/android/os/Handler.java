package android.os;
import java.util.ArrayDeque;
public final class Handler {
    public Handler(Looper looper){}
    public static boolean deferred=false;
    private static final ArrayDeque<Runnable> queue=new ArrayDeque<>();
    public boolean post(Runnable action){if(deferred)queue.add(action);else action.run();return true;}
    public static void flush(){while(!queue.isEmpty())queue.remove().run();}
}
