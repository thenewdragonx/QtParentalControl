package android.provider;
import android.content.Context;
public final class Telephony {
    public static final class Sms {
        public static String defaultPackage;
        public static String getDefaultSmsPackage(Context c){return defaultPackage;}
    }
}
