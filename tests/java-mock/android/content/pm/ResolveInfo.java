package android.content.pm;
public class ResolveInfo {
    public static class ActivityInfo {public String packageName;}
    public ActivityInfo activityInfo=new ActivityInfo();
    public ResolveInfo(String pkg){activityInfo.packageName=pkg;}
    public CharSequence loadLabel(PackageManager pm){return activityInfo.packageName;}
}
