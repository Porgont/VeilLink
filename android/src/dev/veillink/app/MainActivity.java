package dev.veillink.app;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.graphics.*;
import android.net.Uri;
import android.os.*;
import android.provider.*;
import android.text.*;
import android.util.Size;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.IntConsumer;

public final class MainActivity extends Ui {
    final Handler handler=new Handler(Looper.getMainLooper());
    final AtomicInteger ticket=new AtomicInteger();
    CameraCatalog catalog;
    Settings s;
    Peer peer;
    TextView status,headline,ip,connect,camDetails,micDetails,camConfig,micConfig,start,notice,preview,mute,transport,logoText;
    Switch video,audio;
    Meter meter;
    LinearLayout liveActions,liveZoom;
    boolean wide,foreground;
    String zoomId="";
    AlertDialog cameraDialog;
    boolean running,ready,starting;
    long nextStats;
    final Runnable reopenPreview=this::showPreview;
    Boolean oldPairState;
    AlertDialog pairDialog,previewDialog;
    volatile Peer.Link pairingLink;
    String localMessage="";
    private static final int PERMISSIONS=11,CAMERA_SCAN=12,SCAN=13;
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        s=new Settings(this);
        build();
        new Thread(()->{
            CameraCatalog cat=new CameraCatalog(this);
            Peer saved=Peer.load(this);
            runOnUiThread(()->{
                if(isDestroyed())return;
                catalog=cat;peer=saved;ready=true;
                CameraCatalog.Lens lens=cat.pick(s.camera);
                if(lens!=null)lens.normalize(s);
                else if(s.video){s.video=false;video.setChecked(false);localMessage="暂未检测到可用相机，可单独使用麦克风";}
                refresh();
            });
        },"VeilLink inventory").start();
    }
    @Override public void onConfigurationChanged(android.content.res.Configuration config) {
        super.onConfigurationChanged(config);
        if(foreground)Settings.visibleRotation=getWindowManager().getDefaultDisplay().getRotation();
        boolean wasPreview=previewDialog!=null;
        if(wasPreview)previewDialog.dismiss();
        build();
        if(wasPreview && foreground)handler.postDelayed(reopenPreview,240);
    }
    private void build() {
        oldPairState=null;zoomId="";nextStats=0;
        wide=getResources().getConfiguration().orientation==android.content.res.Configuration.ORIENTATION_LANDSCAPE
            && getResources().getConfiguration().screenWidthDp>560;
        boolean compact=!wide && getResources().getConfiguration().screenHeightDp<815;
        FrameLayout base=new FrameLayout(this);base.setBackgroundColor(BG);
        base.setOnApplyWindowInsetsListener((v,i)->{
            if(Build.VERSION.SDK_INT>=30) {
                android.graphics.Insets sys=i.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                v.setPadding(sys.left,sys.top,sys.right,sys.bottom);
            }
            return i;
        });
        if(Build.VERSION.SDK_INT>=30)getWindow().setDecorFitsSystemWindows(false);
        ScrollView scroll=new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);scroll.setFillViewport(true);
        base.addView(scroll,new FrameLayout.LayoutParams(-1,-1));
        LinearLayout page=col();
        page.setPadding(dp(20),dp(wide?8:compact?12:20),dp(20),dp(wide?12:compact?14:26));
        LinearLayout leftSide=page,controls=page;
        if(wide) {
            LinearLayout columns=row();columns.setGravity(Gravity.TOP);
            leftSide=col();controls=col();
            expand(columns,leftSide,1,0);expand(columns,controls,1.12f,16);
            add(page,columns,0);
        }
        int screen=getResources().getDisplayMetrics().widthPixels;
        scroll.addView(page,new FrameLayout.LayoutParams(Math.min(screen,dp(wide?1050:560)),-2,Gravity.CENTER_HORIZONTAL));
        LinearLayout top=row();
        ImageView logo=new ImageView(this);logo.setImageResource(R.drawable.logo);
        top.addView(logo,new LinearLayout.LayoutParams(dp(38),dp(38)));
        logoText=label("VeilLink",19,INK,true);
        expand(top,logoText,1,10);
        TextView help=button("帮助",BG,SUB,this::help);
        top.addView(help);add(leftSide,top,0);

        LinearLayout target=card();
        LinearLayout header=row();
        status=label("●  等待配对",13,MINT,true);expand(header,status,1,0);
        transport=label("局域网 / USB",12,SUB,false);header.addView(transport);
        add(target,header,0);
        headline=label("连接到电脑",24,INK,true);add(target,headline,13);
        ip=sub("正在读取本机设置…");add(target,ip,5);
        connect=button("连接电脑",MINT,DEEP,this::pairing);add(target,connect,16);
        add(leftSide,target,wide?6:compact?11:18);
        LinearLayout section=row();
        expand(section,label("传输内容",15,INK,true),1,0);
        section.addView(label("按需开启",12,SUB,false));add(controls,section,wide?12:compact?13:21);

        LinearLayout content=card();
        if(wide)content.setPadding(dp(15),dp(4),dp(15),dp(5));
        video=toggle("摄像头",s.video);
        audio=toggle("麦克风",s.audio);
        camDetails=sub("");micDetails=sub("");
        camConfig=button("设置  ›",PANEL,MINT,this::cameraOptions);
        micConfig=button("设置  ›",PANEL,MINT,this::audioOptions);
        add(content,lane("摄像头",video,camConfig),0);
        add(content,camDetails,0);
        add(content,rule(),wide?4:15);
        add(content,lane("麦克风",audio,micConfig),wide?0:7);
        add(content,micDetails,0);
        meter=new Meter(this);add(content,meter,10);
        add(controls,content,10);
        liveZoom=col();add(controls,liveZoom,wide?4:10);
        liveActions=row();
        preview=button("手机取景",SOFT,INK,this::showPreview);
        mute=button("静音",SOFT,INK,()->{
            LinkService active=LinkService.current;
            if(active!=null){
                if(active.audioEnabled)active.setMuted(!active.muted);
                else if(s.audio)new AlertDialog.Builder(this).setTitle("重新开启麦克风？")
                    .setMessage("将重建音视频连接，画面会短暂变黑。")
                    .setPositiveButton("开启",(d,w)->active.resumeMicrophone())
                    .setNegativeButton("取消",null).show();
            }
        });
        expand(liveActions,preview,1,0);expand(liveActions,mute,1,9);
        add(leftSide,liveActions,12);
        start=button("开始传输",MINT,DEEP,this::toggleStream);start.setMinHeight(dp(56));
        start.setTextSize(17);add(leftSide,start,wide?10:compact?12:19);
        notice=sub("");notice.setGravity(Gravity.CENTER);add(leftSide,notice,10);
        TextView privacy=sub("电脑端无取景窗口  ·  音视频仅在本地传输");
        privacy.setGravity(Gravity.CENTER);add(wide?controls:page,privacy,compact?8:12);
        setContentView(base);
        video.setOnCheckedChangeListener((b,on)->{s.video=on;changed();});
        audio.setOnCheckedChangeListener((b,on)->{s.audio=on;changed();});
        refresh();
    }
    Switch toggle(String name,boolean on) {
        Switch sw=new Switch(this);sw.setChecked(on);sw.setContentDescription(name);
        sw.setShowText(false);sw.setMinHeight(dp(46));
        sw.setTrackTintList(new android.content.res.ColorStateList(new int[][]{{android.R.attr.state_checked},{}},new int[]{0xff98dbc6,0xffbdcbd8}));
        sw.setThumbTintList(new android.content.res.ColorStateList(new int[][]{{android.R.attr.state_checked},{}},new int[]{MINT,0xff718393}));
        return sw;
    }
    LinearLayout lane(String name,Switch sw,TextView config) {
        LinearLayout l=row();
        TextView t=label(name,17,INK,true);
        t.setOnClickListener(v->{if(sw.isEnabled())sw.toggle();});
        expand(l,t,1,0);l.addView(config);l.addView(sw);
        return l;
    }
    void changed(){if(ready)s.save(this);localMessage="";LinkService.last="";refresh();}
    String audioSummary(){
        return (s.channels==0?"自动声道":s.channels==1?"单声道":"双声道")+"  ·  "+
               (s.source==0?"原声优先":s.source==1?"系统麦克风":"通话音源")+(s.ns?"  ·  降噪":"");
    }
    void enable(View v,boolean yes){
        if(v.isEnabled()!=yes)v.setEnabled(yes);
        float alpha=yes?1:.45f;
        if(v.getAlpha()!=alpha)v.setAlpha(alpha);
    }
    // Skip unchanged text to avoid relayouts and repeated accessibility announcements.
    void update(TextView view,String value){
        if(!TextUtils.equals(view.getText(),value))view.setText(value);
    }
    @SuppressWarnings("deprecation")
    void refresh(){
        if(foreground)Settings.visibleRotation=getWindowManager().getDefaultDisplay().getRotation();
        LinkService live=LinkService.current;
        running=live!=null;
        if(running)starting=false;
        boolean busy=running || starting;
        boolean paired=peer!=null;
        boolean haveCam=catalog!=null && !catalog.lenses.isEmpty();
        boolean on=running && live.live;
        if(!on && previewDialog!=null)previewDialog.dismiss();
        update(status,on?"●  已连接":busy?"●  正在连接":paired?"●  已配对":"●  等待配对");
        status.setTextColor(on?MINT:SUB);
        update(headline,running?(live.quitting?"正在停止":live.message):paired?"准备就绪":"连接到电脑");
        update(ip,!ready?"正在读取设置…":!paired?"扫码或输入电脑的局域网 IP 和端口":peer.address());
        long now=SystemClock.elapsedRealtime();
        boolean sample=!on || now>=nextStats;
        if(sample){
            nextStats=on?now+1800:0;
            update(transport,on && live.rtt>=0?"往返 "+live.rtt+" ms":"局域网 / USB");
        }
        update(connect,paired?"更换电脑或地址":"配对电脑");
        if(ready && (oldPairState==null || oldPairState!=paired)){paintButton(connect,paired?TEAL:MINT,paired?MINT:DEEP);oldPairState=paired;}
        connect.setVisibility(busy?View.GONE:View.VISIBLE);enable(connect,ready);
        enable(video,!busy && ready && haveCam);enable(audio,!busy && ready);
        enable(camConfig,!busy && ready && haveCam);enable(micConfig,!busy && ready);
        camConfig.setVisibility(busy?View.GONE:View.VISIBLE);micConfig.setVisibility(busy?View.GONE:View.VISIBLE);
        boolean zoomable=on && s.video && haveCam && catalog.pick(s.camera).maxZoom>catalog.pick(s.camera).minZoom;
        liveZoom.setVisibility(zoomable?View.VISIBLE:View.GONE);
        if(zoomable && !zoomId.equals(s.camera)){
            liveZoom.removeAllViews();zoomId=s.camera;
            add(liveZoom,zoomControl(catalog.pick(s.camera)),0);
        }
        String name=haveCam?(catalog.pick(s.camera).front?"前置":"后置"):"";
        if(sample)update(camDetails,!haveCam?"无可用相机":on && s.video?name+"  ·  "+live.videoInfo:
                name+"  ·  "+s.sizeLabel()+"  ·  "+s.fps+" fps");
        update(micDetails,on && s.audio?(live.muted && live.audioEnabled?"已静音":live.micInfo):audioSummary());
        meter.setVisibility(s.audio?View.VISIBLE:View.GONE);
        meter.update(on?live.peakL:0,on?live.peakR:0);
        liveActions.setVisibility(on?View.VISIBLE:View.GONE);
        preview.setVisibility(on && s.video?View.VISIBLE:View.GONE);
        mute.setVisibility(on && s.audio?View.VISIBLE:View.GONE);
        update(mute,on && !live.audioEnabled?"重新开麦":on && live.muted?"解除静音":"静音");
        String text=busy?"停止传输":!paired?"连接电脑":s.video&&s.audio?"开始音视频传输":s.audio?"开始传输声音":"开始传输画面";
        if(!start.getText().toString().equals(text)){
            start.setText(text);paintButton(start,busy?ALERT:MINT,busy?RED:DEEP);
        }
        start.setVisibility(paired || busy?View.VISIBLE:View.GONE);
        enable(start,ready && !starting && (busy || !paired || s.video || s.audio));
        String error=!localMessage.isEmpty()?localMessage:LinkService.last;
        String warn=running?live.zoomWarning:"";
        update(notice,!warn.isEmpty()?warn:busy?(s.video && s.retry?"意外掉线仅重连相机，麦克风保持关闭":"停止后需主动重新连接"):
            !error.isEmpty()?error:!s.video && !s.audio?"请至少开启一项传输内容":"");
        notice.setTextColor(busy || error.isEmpty()?SUB:RED);
        notice.setVisibility(notice.length()==0?View.GONE:View.VISIBLE);
    }
    private final Runnable tick=new Runnable(){
        public void run(){refresh();handler.postDelayed(this,running?180:650);}
    };
    @SuppressWarnings("deprecation")
    @Override protected void onResume(){super.onResume();foreground=true;
        Settings.visibleRotation=getWindowManager().getDefaultDisplay().getRotation();
        handler.removeCallbacks(tick);tick.run();
    }
    @Override protected void onPause(){
        foreground=false;handler.removeCallbacks(tick);handler.removeCallbacks(reopenPreview);
        if(previewDialog!=null)previewDialog.dismiss();
        super.onPause();
    }
    @Override protected void onDestroy(){ticket.incrementAndGet();handler.removeCallbacksAndMessages(null);super.onDestroy();}

    void toggleStream(){
        LinkService cur=LinkService.current;
        if(cur!=null){cur.stopNow();refresh();return;}
        if(peer==null){pairing();return;}
        ArrayList<String> requested=new ArrayList<>();
        if(s.video && checkSelfPermission(Manifest.permission.CAMERA)!=PackageManager.PERMISSION_GRANTED)
            requested.add(Manifest.permission.CAMERA);
        if(s.audio && checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)
            requested.add(Manifest.permission.RECORD_AUDIO);
        if(Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED &&
           !getPreferences(0).getBoolean("notified",false)) {
            requested.add(Manifest.permission.POST_NOTIFICATIONS);getPreferences(0).edit().putBoolean("notified",true).apply();
        }
        if(!requested.isEmpty()){requestPermissions(requested.toArray(new String[0]),PERMISSIONS);return;}
        begin();
    }
    void begin(){
        s.save(this);starting=true;localMessage="";LinkService.last="";
        try {
            startForegroundService(new Intent(this,LinkService.class));
            handler.postDelayed(()->{starting=false;refresh();},1800);
        }catch(Exception e){starting=false;localMessage="无法启动，请检查系统权限";}
        refresh();
    }
    @Override public void onRequestPermissionsResult(int code,String[] items,int[] result){
        super.onRequestPermissionsResult(code,items,result);
        if(code==CAMERA_SCAN){
            if(granted(Manifest.permission.CAMERA))scan();else tip("相机未授权，仍可手动配对");
        } else if(code==PERMISSIONS) {
            if((!s.video||granted(Manifest.permission.CAMERA)) && (!s.audio||granted(Manifest.permission.RECORD_AUDIO)))begin();
            else {localMessage="缺少所选功能的权限，请授权或关闭对应开关"; refresh();}
        }
    }
    boolean granted(String perm){return checkSelfPermission(perm)==PackageManager.PERMISSION_GRANTED;}

    void pairing() {
        if(LinkService.current!=null)return;
        LinearLayout body=col();
        add(body,sub("在电脑打开「配对手机」。两端连接同一个局域网，或先打开 USB 网络共享。"),0);
        TextView qr=button("扫描电脑二维码",TEAL,MINT,this::scan);add(body,qr,14);
        add(body,label("手动连接",15,INK,true),19);
        LinearLayout form=row();
        EditText addr=field(peer==null?"":peer.ip,"192.168.1.10",false);
        EditText port=field(peer==null?"47382":""+peer.port,"端口",true);
        expand(form,addr,2.2f,0);expand(form,port,1,8);
        add(body,form,10);
        TextView feedback=sub("首次输入地址需要核对配对码。");
        add(body,feedback,10);
        TextView submit=button("请求配对",MINT,DEEP,()->{});
        add(body,submit,15);
        if(peer!=null) {
            add(body,button("仅更新已配对电脑的地址",SOFT,INK,()->{
                try {
                    Peer p=new Peer(addr.getText().toString().trim(),Integer.parseInt(port.getText().toString().trim()),peer.pin,peer.key);
                    savePeer(p);
                }catch(Exception e){feedback.setText("检查地址和端口");}
            }),8);
        }
        add(body,button("USB 有线连接",PANEL,MINT,this::usb),7);
        LinearLayout bottom=row();
        if(peer!=null)expand(bottom,button("忘记配对",PANEL,RED,()->{
            new AlertDialog.Builder(this).setTitle("忘记这台电脑？").setMessage("下次连接需要重新配对。")
              .setPositiveButton("忘记",(d,w)->{
                  Peer.forget(this);peer=null;pairDialog.dismiss();changed();
              }).setNegativeButton("取消",null).show();
        }),1,0);
        expand(bottom,button("取消",PANEL,SUB,()->pairDialog.dismiss()),1,0);add(body,bottom,0);
        pairDialog=modal("配对电脑",body);
        pairDialog.setOnDismissListener(d->{
            ticket.incrementAndGet();
            Peer.Link link=pairingLink;pairingLink=null;
            if(link!=null)new Thread(link::close,"VeilLink cancel").start();
        });
        submit.setOnClickListener(v->{
            getSystemService(android.view.inputmethod.InputMethodManager.class).hideSoftInputFromWindow(addr.getWindowToken(),0);
            String ip=addr.getText().toString().trim();
            int number;
            try{number=Integer.parseInt(port.getText().toString().trim());}catch(Exception bad){number=0;}
            if(!Peer.isLocal(ip) || number<1 || number>65535){
                feedback.setText("请检查局域网 IP 和端口");feedback.setTextColor(RED);return;
            }
            final int selected=number, request=ticket.incrementAndGet();
            enable(qr,false);enable(submit,false);
            feedback.setTextColor(SUB);feedback.setTextSize(13);feedback.setText("正在连接电脑…");
            new Thread(()->{
                try {
                    Peer result=Peer.request(ip,selected,wire->{
                        if(ticket.get()!=request)wire.close();
                        else pairingLink=wire;
                    },code->runOnUiThread(()->{
                        if(ticket.get()!=request)return;
                        feedback.setTextSize(16);feedback.setTextColor(MINT);
                        feedback.setText("在电脑上确认两端配对码一致\n\n"+code);
                    }));
                    runOnUiThread(()->{if(ticket.get()==request)savePeer(result);});
                } catch(Exception ex) {
                    runOnUiThread(()->{
                        if(ticket.get()!=request)return;
                        enable(qr,true);enable(submit,true);feedback.setTextSize(13);
                        feedback.setTextColor(RED);
                        feedback.setText(ex instanceof Peer.Denied?ex.getMessage():"连接失败，请检查地址、电脑端配对页和防火墙");
                    });
                }
            },"VeilLink pair").start();
        });
    }
    void savePeer(Peer p) {
        int seq=ticket.incrementAndGet();
        new Thread(()->{
            try {
                p.save(this);
                runOnUiThread(()->{
                    if(ticket.get()!=seq)return;
                    peer=p;if(pairDialog!=null)pairDialog.dismiss();
                    localMessage="";LinkService.last="";tip("已保存电脑连接");refresh();
                });
            }catch(Exception error){runOnUiThread(()->tip("配对信息保存失败"));}
        },"VeilLink store").start();
    }
    void scan(){
        if(granted(Manifest.permission.CAMERA))startActivityForResult(new Intent(this,ScanActivity.class),SCAN);
        else requestPermissions(new String[]{Manifest.permission.CAMERA},CAMERA_SCAN);
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(request==SCAN && result==RESULT_OK && data!=null) {
            try {
                Peer p=Peer.parse(data.getStringExtra("qr"));
                new AlertDialog.Builder(this).setTitle("保存这台电脑？").setMessage(p.address()+"\n请只扫描自己电脑上的配对码。")
                    .setPositiveButton("保存",(d,w)->savePeer(p)).setNegativeButton("取消",null).show();
            }catch(Exception error){tip("二维码无效");}
        }
    }
    void usb() {
        new AlertDialog.Builder(this).setTitle("USB 有线连接")
            .setMessage("1. 使用可传数据的 USB 线连接电脑。\n\n2. 在手机的「热点与网络共享」中打开 USB 网络共享。不同品牌的入口可能不同。\n\n3. 在电脑端刷新地址，选择新出现的 USB 网卡。在这里输入该地址和端口，或扫描对应二维码。\n\n此方式不需要 USB 调试。网络共享可能同时共享手机流量。")
            .setPositiveButton("打开系统设置",(d,w)->{
                try{startActivity(new Intent("android.settings.TETHER_SETTINGS"));}
                catch(Exception e){
                    try{startActivity(new Intent(android.provider.Settings.ACTION_WIRELESS_SETTINGS));}
                    catch(Exception x){tip("请在系统设置中搜索 USB 网络共享");}
                }
            }).setNegativeButton("返回",null).show();
    }
    void help(){
        LinearLayout b=col();
        add(b,sub("在电脑启动 VeilLink，点「配对手机」。手机扫码或手动输入地址，完成后再点开始。"),0);
        add(b,label("直播前检查",16,INK,true),18);
        add(b,sub("把 VeilLink Camera 只交给面捕软件。直播软件只采集模型输出。开播前用物品遮挡镜头做一次本地试录。"),7);
        add(b,label("使用手机麦克风",16,INK,true),18);
        add(b,sub("电脑需已安装 VB-CABLE。将接收端送入 CABLE Input，在语音或直播软件里选择 CABLE Output。"),7);
        add(b,button("USB 有线连接",SOFT,MINT,this::usb),18);
        add(b,button("开源许可  ·  ZXing",PANEL,SUB,()->{
            try(InputStream in=getAssets().open("zxing-LICENSE.txt")){
                Scanner scanner=new Scanner(in,"UTF-8").useDelimiter("\\A");
                new AlertDialog.Builder(this).setTitle("ZXing Core").setMessage(scanner.next()).setPositiveButton("关闭",null).show();
            }catch(Exception ignored){}
        }),6);
        AlertDialog d=modal("使用帮助",b);
        add(b,button("知道了",MINT,DEEP,d::dismiss),8);
    }

    void choose(String title,String[] values,int initial,IntConsumer selected){
        new AlertDialog.Builder(this).setTitle(title).setSingleChoiceItems(values,initial,(dlg,i)->{
            dlg.dismiss();selected.accept(i);changed();
        }).setNegativeButton("取消",null).show();
    }
    TextView option(LinearLayout body,String title){
        TextView v=button(title,SOFT,INK,()->{});
        v.setGravity(Gravity.START|Gravity.CENTER_VERTICAL);
        add(body,v,7);return v;
    }
    void checkbox(LinearLayout b,String name,boolean state,java.util.function.Consumer<Boolean> change){
        LinearLayout r=row();
        TextView t=label(name,15,INK,false);expand(r,t,1,0);
        Switch sw=toggle(name,state);r.addView(sw);
        sw.setOnCheckedChangeListener((v,value)->{change.accept(value);changed();});
        t.setOnClickListener(v->sw.toggle());add(b,r,6);
    }
    String factor(float value){
        return String.format(Locale.US,"%.2f",value).replaceAll("0+$","").replaceAll("\\.$","")+"×";
    }
    LinearLayout zoomControl(CameraCatalog.Lens lens) {
        LinearLayout wrap=col(), header=row();
        TextView level=label("变焦   "+factor(s.zoom),15,INK,true);
        expand(header,level,1,0);
        TextView range=sub(factor(lens.minZoom)+" – "+factor(lens.maxZoom));
        header.addView(range);
        add(wrap,header,2);
        SeekBar seek=new SeekBar(this);
        seek.setMax(800);seek.setMinHeight(dp(42));
        double ratio=lens.maxZoom/lens.minZoom;
        seek.setProgress((int)Math.round(Math.log(s.zoom/lens.minZoom)/Math.log(ratio)*800));
        Runnable apply=()->{
            level.setText("变焦   "+factor(s.zoom));
            LinkService cur=LinkService.current;
            if(cur!=null)cur.zoom(s.zoom);
        };
        seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onStartTrackingTouch(SeekBar v){}
            public void onStopTrackingTouch(SeekBar v){s.save(MainActivity.this);}
            public void onProgressChanged(SeekBar v,int p,boolean user){
                if(!user)return;
                s.zoom=lens.clampZoom((float)(lens.minZoom*Math.pow(ratio,p/800.0)));
                if(Math.abs(s.zoom-1)<.02f)s.zoom=1f;
                apply.run();
            }
        });
        add(wrap,seek,0);
        LinearLayout keys=row();
        LinkedHashSet<Float> values=new LinkedHashSet<>();
        if(lens.minZoom<.99f)values.add(lens.minZoom);
        values.add(1f);
        if(lens.maxZoom>=2f) values.add(2f);
        if(lens.maxZoom>2.1f || lens.maxZoom<2f)values.add(lens.maxZoom);
        for(float value:values){
            TextView item=button(factor(value),TEAL,MINT,()->{
                s.zoom=value;s.save(this);
                seek.setProgress((int)Math.round(Math.log(value/lens.minZoom)/Math.log(ratio)*800));
                apply.run();
            });
            item.setTextSize(13);item.setMinHeight(dp(38));item.setPadding(dp(3),0,dp(3),0);
            expand(keys,item,1,keys.getChildCount()==0?0:6);
        }
        add(wrap,keys,0);return wrap;
    }
    void cameraOptions(){
        if(catalog==null || catalog.lenses.isEmpty())return;
        LinearLayout b=col();
        TextView lens=option(b,"镜头"),size=option(b,"分辨率"),fps=option(b,"帧率"),rate=option(b,"码率"),rotate=option(b,"旋转");
        final int[] rates={0,1,2,4,6,8,12,16,20,25,30,40,50,60,80,100};
        String[] angles={"跟随设备","0°","90°","180°","270°"};
        Runnable refresh=()->{
            CameraCatalog.Lens l=catalog.pick(s.camera);l.normalize(s);
            lens.setText("镜头       "+l.title);
            size.setText("分辨率    "+s.sizeLabel());
            fps.setText("帧率       "+l.mode(s));
            rate.setText("码率       "+(s.mbps==0?"自动":s.mbps+" Mbps"));
            rotate.setText("旋转       "+angles[s.rotation+1]);
        };
        refresh.run();
        lens.setOnClickListener(v->{
            String[] list=new String[catalog.lenses.size()];
            for(int i=0;i<list.length;i++)list[i]=catalog.lenses.get(i).title;
            choose("选择镜头",list,catalog.lenses.indexOf(catalog.pick(s.camera)),i->{
                s.select(this,catalog.lenses.get(i));
                cameraDialog.dismiss();cameraOptions();
            });
        });
        size.setOnClickListener(v->{
            ArrayList<Size> sizes=new ArrayList<>(catalog.pick(s.camera).modes.keySet());
            String[] list=new String[sizes.size()];
            for(int i=0;i<list.length;i++)list[i]=sizes.get(i).getWidth()+" × "+sizes.get(i).getHeight();
            choose("此镜头可选分辨率",list,sizes.indexOf(s.size()),i->{
                s.w=sizes.get(i).getWidth();s.h=sizes.get(i).getHeight();refresh.run();
            });
        });
        fps.setOnClickListener(v->{
            List<CameraCatalog.Mode> modes=catalog.pick(s.camera).modes.get(s.size());
            String[] list=new String[modes.size()];int chosen=0;
            for(int i=0;i<list.length;i++){list[i]=modes.get(i).toString();if(modes.get(i).fps==s.fps)chosen=i;}
            choose("目标帧率",list,chosen,i->{s.fps=modes.get(i).fps;refresh.run();});
        });
        rate.setOnClickListener(v->{
            String[] list=new String[rates.length];
            for(int i=0;i<rates.length;i++)list[i]=rates[i]==0?"自动":rates[i]+" Mbps";
            choose("目标码率",list,Arrays.binarySearch(rates,s.mbps),i->{s.mbps=rates[i];refresh.run();});
        });
        rotate.setOnClickListener(v->choose("输出方向",angles,s.rotation+1,i->{s.rotation=i-1;refresh.run();}));
        CameraCatalog.Lens selectedLens=catalog.pick(s.camera);
        if(selectedLens.maxZoom>selectedLens.minZoom)add(b,zoomControl(selectedLens),10);
        checkbox(b,"水平镜像",s.mirror,on->s.mirror=on);
        checkbox(b,"意外断线后重连相机",s.retry,on->s.retry=on);
        add(b,sub("选项取决于镜头和编码器。实际帧率受光线、温度和连接质量影响。"),10);
        AlertDialog d=modal("摄像头设置",b);cameraDialog=d;
        add(b,button("完成",MINT,DEEP,d::dismiss),17);
    }
    void audioOptions(){
        LinearLayout b=col();
        String[] chan={"自动 · 双声道优先","单声道","双声道 · 不可用时提示"};
        String[] src={"原声优先","系统麦克风","通话音源"};
        TextView ch=option(b,"声道    "+chan[s.channels]);
        ch.setOnClickListener(v->choose("录音声道",chan,s.channels,i->{s.channels=i;ch.setText("声道    "+chan[i]);}));
        TextView so=option(b,"音源    "+src[s.source]);
        so.setOnClickListener(v->choose("录音音源",src,s.source,i->{s.source=i;so.setText("音源    "+src[i]);}));
        checkbox(b,"系统降噪",s.ns,on->s.ns=on);
        checkbox(b,"系统回声消除",s.aec,on->s.aec=on);
        add(b,sub("优先尝试 48 kHz，必要时改用 44.1 kHz。音效取决于手机支持情况，部分通话音源仅提供单声道。"),14);
        AlertDialog d=modal("麦克风设置",b);
        add(b,button("完成",MINT,DEEP,d::dismiss),18);
    }
    private void showPreview(){
        LinkService live=LinkService.current;
        if(!foreground || previewDialog!=null || live==null || !live.live || !s.video)return;
        LinearLayout b=col();
        LinearLayout viewArea=wide?row():col();
        LinearLayout tools=col();
        if(wide)tools.setPadding(dp(16),0,0,0);
        TextureView texture=new TextureView(this);
        int width=Math.min(getResources().getDisplayMetrics().widthPixels-dp(74),dp(450));
        int height=Math.min((int)(getResources().getDisplayMetrics().heightPixels*(wide?.69:.46)), (int)(width*1.5f));
        if(wide){
            viewArea.addView(texture,new LinearLayout.LayoutParams(0,height,1.42f));
            expand(viewArea,tools,1f,0);
        }else{
            viewArea.addView(texture,new LinearLayout.LayoutParams(-1,height));add(viewArea,tools,0);
        }
        add(b,viewArea,0);
        TextView msg=sub("取景仅在此处显示，关闭后释放预览资源。");
        if(!wide)add(tools,msg,12);
        CameraCatalog.Lens lens=catalog.pick(s.camera);
        if(lens!=null && lens.maxZoom>lens.minZoom)add(tools,zoomControl(lens),wide?3:12);
        final Surface[] surface=new Surface[1];
        texture.setSurfaceTextureListener(new TextureView.SurfaceTextureListener(){
            int lastAngle=-1;
            void fit(){
                int w=texture.getWidth(),h=texture.getHeight(),turn=live.rotation;
                if(w==0 || h==0 || lastAngle==turn)return;
                lastAngle=turn;
                float k=(turn%2==0)?Math.min(w/(float)s.w,h/(float)s.h):Math.min(w/(float)s.h,h/(float)s.w);
                Matrix m=new Matrix();
                m.setScale(s.w*k/w,s.h*k/h,w/2f,h/2f);
                m.postRotate(turn*90,w/2f,h/2f);
                if(s.mirror)m.postScale(-1,1,w/2f,h/2f);
                texture.setTransform(m);
            }
            public void onSurfaceTextureAvailable(SurfaceTexture st,int w,int h){
                fit();surface[0]=new Surface(st);live.preview(surface[0]);
            }
            public void onSurfaceTextureSizeChanged(SurfaceTexture st,int w,int h){lastAngle=-1;fit();}
            public boolean onSurfaceTextureDestroyed(SurfaceTexture st){
                live.preview(null);if(surface[0]!=null)surface[0].release();return true;
            }
            public void onSurfaceTextureUpdated(SurfaceTexture st){fit();}
        });
        b.setPadding(dp(16),dp(16),dp(16),dp(16));b.setBackground(box(PANEL,22));
        ScrollView scroll=new ScrollView(this);scroll.addView(b);
        previewDialog=new AlertDialog.Builder(this).setView(scroll).create();
        Window win=previewDialog.getWindow();
        win.addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        win.setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        add(tools,button("关闭取景",TEAL,MINT,previewDialog::dismiss),14);
        previewDialog.show();
        win.setLayout(Math.min(getResources().getDisplayMetrics().widthPixels-dp(30),dp(wide?950:510)),-2);
        previewDialog.setOnDismissListener(d->{live.preview(null);previewDialog=null;zoomId="";});
    }
}
