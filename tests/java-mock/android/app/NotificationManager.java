package android.app;
import java.util.*;
public class NotificationManager {
    public static final int IMPORTANCE_NONE=0,IMPORTANCE_LOW=2,IMPORTANCE_DEFAULT=3;
    public boolean enabled=true,failQuery=false,failNotify=false,failCancel=false;
    public final Map<String,NotificationChannel> channels=new HashMap<>();
    public final Map<Integer,Notification> posted=new HashMap<>();
    public boolean areNotificationsEnabled(){if(failQuery)throw new SecurityException();return enabled;}
    public NotificationChannel getNotificationChannel(String id){return channels.get(id);}
    public void createNotificationChannel(NotificationChannel c){channels.putIfAbsent(c.id,c);}
    public void notify(int id,Notification n){if(failNotify)throw new SecurityException();posted.put(id,n);}
    public void cancel(int id){if(failCancel)throw new SecurityException();posted.remove(id);}
}
