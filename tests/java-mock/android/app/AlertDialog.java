package android.app;
import android.content.DialogInterface;
public class AlertDialog implements DialogInterface {
    public static Builder current;
    public static class Builder {
        public String[] labels=new String[0];
        public boolean[] checked=new boolean[0];
        public DialogInterface.OnClickListener positive;
        public DialogInterface.OnMultiChoiceClickListener multi;
        public Builder(Activity a){}
        public Builder setTitle(CharSequence t){return this;}
        public Builder setMessage(CharSequence t){return this;}
        public Builder setMultiChoiceItems(CharSequence[] values,boolean[] selected,DialogInterface.OnMultiChoiceClickListener listener){
            labels=new String[values.length];for(int i=0;i<values.length;i++)labels[i]=values[i].toString();
            checked=selected;multi=listener;return this;
        }
        public Builder setNegativeButton(CharSequence t,DialogInterface.OnClickListener l){return this;}
        public Builder setPositiveButton(CharSequence t,DialogInterface.OnClickListener l){positive=l;return this;}
        public AlertDialog show(){current=this;return new AlertDialog();}
        public void choose(int index,boolean value){multi.onClick(new AlertDialog(),index,value);}
        public void confirm(){positive.onClick(new AlertDialog(),-1);}
    }
}
