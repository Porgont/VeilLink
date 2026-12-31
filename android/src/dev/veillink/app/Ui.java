package dev.veillink.app;

import android.app.*;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.*;
import android.graphics.drawable.*;
import android.os.Build;
import android.text.*;
import android.util.TypedValue;
import android.view.*;
import android.widget.*;

class Ui extends Activity {
    static final int BG=0xfff3f6f9, PANEL=0xffffffff, LINE=0xffe4eaf0, SOFT=0xffeff3f7;
    static final int INK=0xff112336, SUB=0xff546478, MINT=0xff00795f, DEEP=0xffffffff;
    static final int RED=0xffb6283c, ALERT=0xffffe7eb, TEAL=0xffe1f5ee;
    int dp(float n){return Math.round(getResources().getDisplayMetrics().density*n);}
    GradientDrawable box(int color,int radius){
        GradientDrawable d=new GradientDrawable();
        d.setColor(color);d.setCornerRadius(dp(radius));return d;
    }
    LinearLayout col(){
        LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l;
    }
    LinearLayout row(){
        LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.HORIZONTAL);l.setGravity(Gravity.CENTER_VERTICAL);return l;
    }
    LinearLayout card(){
        LinearLayout box=col();box.setPadding(dp(17),dp(15),dp(17),dp(15));
        box.setBackground(box(PANEL,20));return box;
    }
    TextView label(String value,int size,int color,boolean strong) {
        TextView v=new TextView(this);v.setTextSize(size);v.setTextColor(color);v.setText(value);
        v.setIncludeFontPadding(false);
        v.setTypeface(Typeface.create(strong?"sans-serif-medium":"sans-serif",Typeface.NORMAL));
        if(strong)v.getPaint().setFakeBoldText(true);
        v.setLineSpacing(dp(2),1f);
        return v;
    }
    TextView sub(String t){return label(t,13,SUB,false);}
    void add(LinearLayout box,View v,int gap) {
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);
        p.topMargin=dp(gap);box.addView(v,p);
    }
    void expand(LinearLayout l,View child,float weight,int gap) {
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(0,-2,weight);
        p.leftMargin=dp(gap);l.addView(child,p);
    }
    void gap(LinearLayout box,int h){box.addView(new Space(this),new LinearLayout.LayoutParams(1,dp(h)));}
    View rule(){
        View v=new View(this){
            @Override protected void onMeasure(int w,int h){setMeasuredDimension(MeasureSpec.getSize(w),dp(1));}
        };
        v.setBackgroundColor(LINE);return v;
    }
    void paintButton(TextView v,int bg,int text) {
        v.setTextColor(text);
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x23107866),box(bg,14),box(INK,14)));
    }
    TextView button(String text,int bg,int fg,Runnable action) {
        TextView v=label(text,15,fg,true);
        v.setGravity(Gravity.CENTER);v.setMinHeight(dp(48));v.setPadding(dp(10),dp(10),dp(10),dp(10));
        paintButton(v,bg,fg); v.setOnClickListener(t->action.run());v.setFocusable(true);
        return v;
    }
    EditText field(String text,String hint,boolean numeric){
        EditText e=new EditText(this);e.setText(text);e.setHint(hint);e.setTextColor(INK);e.setHintTextColor(SUB);
        e.setSingleLine(true);e.setTextSize(16);e.setPadding(dp(13),dp(13),dp(13),dp(13));
        e.setBackground(box(SOFT,12));e.setSelectAllOnFocus(true);
        e.setInputType(numeric?InputType.TYPE_CLASS_NUMBER:InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_URI);
        return e;
    }
    AlertDialog modal(String title,LinearLayout content){
        LinearLayout shell=col();shell.setPadding(dp(22),dp(23),dp(22),dp(20));
        shell.setBackground(box(PANEL,22));
        add(shell,label(title,21,INK,true),0);add(shell,content,16);
        ScrollView scroll=new ScrollView(this);scroll.addView(shell);
        AlertDialog dlg=new AlertDialog.Builder(this).setView(scroll).create();
        dlg.show();
        Window w=dlg.getWindow();w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        w.setLayout(Math.min(dp(494),getResources().getDisplayMetrics().widthPixels-dp(30)),-2);
        return dlg;
    }
    void tip(String s){Toast.makeText(this,s,Toast.LENGTH_LONG).show();}

    static final class Meter extends View {
        final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        float left=0,right=0;
        Meter(Context c){super(c);setMinimumHeight((int)(18*c.getResources().getDisplayMetrics().density));}
        @Override protected void onMeasure(int w,int h){setMeasuredDimension(MeasureSpec.getSize(w),getMinimumHeight());}
        void update(int l,int r){
            float a=Math.max(left*.77f,scale(l)),b=Math.max(right*.77f,scale(r));
            if(a<.001f)a=0;if(b<.001f)b=0;
            if(a!=left || b!=right){left=a;right=b;invalidate();}
        }
        float scale(int v){return v<=0?0:(float)Math.max(0,Math.min(1,1+Math.log10(v/32768.0)/3));}
        @Override protected void onDraw(Canvas c) {
            float stride=getWidth()/32f;
            for(int ch=0;ch<2;ch++){
                float y=ch*getHeight()*.58f;
                for(int i=0;i<32;i++){
                    p.setColor(i<(ch==0?left:right)*32?(i>29?RED:i>25?0xffffcf73:MINT):LINE);
                    c.drawRoundRect(i*stride,y,(i+1)*stride-3,y+getHeight()*.40f,3,3,p);
                }
            }
        }
    }
}
