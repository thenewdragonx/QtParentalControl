package android.content.pm;
public class ApplicationInfo {
    public static final int FLAG_SYSTEM=1,FLAG_UPDATED_SYSTEM_APP=128,CATEGORY_GAME=0;
    public int flags,category=-1,targetSdkVersion=36;
    public ApplicationInfo(int flags,int category){this.flags=flags;this.category=category;}
}
