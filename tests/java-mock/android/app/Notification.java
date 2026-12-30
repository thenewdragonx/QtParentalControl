package android.app;
import android.content.Context;
public class Notification {
    public String channel;
    public CharSequence title,text;
    public boolean ongoing;
    public static class BigTextStyle {public BigTextStyle bigText(CharSequence text){return this;}}
    public static class Action {
        public static class Builder {
            public Builder(int icon,CharSequence title,PendingIntent intent){}
            public Action build(){return new Action();}
        }
    }
    public static class Builder {
        private final Notification n=new Notification();
        public Builder(Context c,String channel){n.channel=channel;}
        public Builder setSmallIcon(int icon){return this;}
        public Builder setContentTitle(CharSequence title){n.title=title;return this;}
        public Builder setContentText(CharSequence text){n.text=text;return this;}
        public Builder setStyle(BigTextStyle style){return this;}
        public Builder setOngoing(boolean value){n.ongoing=value;return this;}
        public Builder setOnlyAlertOnce(boolean value){return this;}
        public Builder addAction(Action action){return this;}
        public Builder setContentIntent(PendingIntent intent){return this;}
        public Builder setAutoCancel(boolean value){return this;}
        public Builder setTimeoutAfter(long ms){return this;}
        public Notification build(){return n;}
    }
}
