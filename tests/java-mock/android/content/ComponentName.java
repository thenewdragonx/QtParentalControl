package android.content;
public class ComponentName {
    private final String name;
    public ComponentName(Context context,Class<?> cls){name=context.getPackageName();}
    public ComponentName(String name){this.name=name;}
    public String getPackageName(){return name;}
}
