package android.content;
public class Intent {
    public static final String ACTION_MAIN="MAIN",CATEGORY_HOME="HOME",CATEGORY_LAUNCHER="LAUNCHER";
    public static final String ACTION_SCREEN_ON="SCREEN_ON",ACTION_SCREEN_OFF="SCREEN_OFF",ACTION_USER_PRESENT="USER_PRESENT";
    public String category;
    private String action;
    public Class<?> target;
    public Intent(Context context,Class<?> cls){target=cls;}
    public Intent setAction(String value){action=value;return this;}
    public Intent(String action){this.action=action;}
    public String getAction(){return action;}
    public Intent addCategory(String value){category=value;return this;}
}
