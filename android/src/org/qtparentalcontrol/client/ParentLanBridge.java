package org.qtparentalcontrol.client;

import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;

// The parent UI is the only component that may initiate a permission dialog.
public final class ParentLanBridge {
    private static final String LAN = "android.permission.ACCESS_LOCAL_NETWORK";
    private ParentLanBridge() {}
    private static boolean requiresPermission(Context context) {
        return Build.VERSION.SDK_INT >= 37 && context.getApplicationInfo().targetSdkVersion >= 37;
    }
    public static boolean allowed(Context context) {
        if (context == null) return false;
        try {
            return !requiresPermission(context) ||
                context.checkSelfPermission(LAN) == PackageManager.PERMISSION_GRANTED;
        } catch (RuntimeException e) { return false; }
    }
    // Called on Android's UI thread, only after an explicit button click.
    public static boolean request(Context context) {
        if (context == null) return false;
        try {
            if (allowed(context)) return true;
            if (!(context instanceof Activity) || !requiresPermission(context)) return false;
            ((Activity)context).requestPermissions(new String[]{LAN}, 371);
            return true; // request started, not a grant
        } catch (RuntimeException e) { return false; }
    }
}
