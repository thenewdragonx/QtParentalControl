package android.content;
import java.util.HashSet;
public class IntentFilter {
    public final HashSet<String> actions=new HashSet<>();
    public void addAction(String action){actions.add(action);}
}
