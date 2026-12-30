package android.app;
public class NotificationChannel {
    public final String id;private int importance;
    public NotificationChannel(String id,CharSequence title,int value){this.id=id;importance=value;}
    public int getImportance(){return importance;}
    public void setImportance(int value){importance=value;}
}
