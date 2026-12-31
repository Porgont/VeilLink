package dev.veillink.app;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.os.*;
import android.view.Surface;
import java.io.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import javax.net.ssl.SSLException;

public final class LinkService extends Service {
    static final String STOP="dev.veillink.app.STOP",MUTE="dev.veillink.app.MUTE";
    static final String CHANNEL="live";
    static volatile LinkService current;
    static volatile String last="";
    volatile boolean quitting,live,muted,audioEnabled,resumeRequested;
    volatile String message="正在连接",micInfo="",videoInfo="",zoomWarning="";
    volatile int rtt=-1,fps,rotation,peakL,peakR;
    volatile long bytes;
    private volatile Session session;
    private Settings cfg;
    private PowerManager.WakeLock wake;
    private Thread runner;

    static class Block {
        int type,flags,fps,a,b;
        long pts,created=SystemClock.elapsedRealtime();
        byte[] data;
        Block(int t,int f,int fps,long time,int a,int b,byte[] data){
            type=t;flags=f;this.fps=fps;pts=time;this.a=a;this.b=b;this.data=data;
        }
        void write(DataOutputStream os)throws IOException {
            os.writeByte(type);os.writeByte(flags);os.writeShort(fps);
            os.writeInt(data.length);os.writeLong(pts);
            os.writeInt(a);os.writeInt(b);os.write(data);os.flush();
        }
    }
    static long micros(){return SystemClock.elapsedRealtimeNanos()/1000;}
    private PendingIntent action(String which,int id) {
        return PendingIntent.getService(this,id,new Intent(this,LinkService.class).setAction(which),
            PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
    }
    Notification notification() {
        PendingIntent open=PendingIntent.getActivity(this,10,new Intent(this,MainActivity.class)
                .setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),PendingIntent.FLAG_IMMUTABLE);
        String detail=(cfg.video?"相机":"")+(cfg.video && audioEnabled?"  ·  ":"")+
                      (audioEnabled?(muted?"麦克风已静音":"麦克风"):"");
        Notification.Builder b=new Notification.Builder(this,CHANNEL)
            .setContentTitle("VeilLink  ·  "+message).setContentText(detail)
            .setContentIntent(open).setSmallIcon(R.drawable.status).setOngoing(true)
            .setOnlyAlertOnce(true).setCategory(Notification.CATEGORY_SERVICE)
            .setVisibility(Notification.VISIBILITY_PRIVATE).setShowWhen(false);
        if(audioEnabled && !muted)b.addAction(new Notification.Action.Builder(null,"静音",action(MUTE,1)).build());
        b.addAction(new Notification.Action.Builder(null,"停止传输",action(STOP,2)).build());
        if(Build.VERSION.SDK_INT>=31)b.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
        return b.build();
    }
    void notifyState() {
        if(!quitting && current==this) {
            try {getSystemService(NotificationManager.class).notify(81,notification());}
            catch(SecurityException ignored){}
        }
    }
    @Override public int onStartCommand(Intent intent,int flags,int startId) {
        String action=intent==null?STOP:intent.getAction();
        if(STOP.equals(action)){stopNow();return START_NOT_STICKY;}
        if(MUTE.equals(action)){if(runner!=null)setMuted(true);else stopSelf();return START_NOT_STICKY;}
        if(runner!=null)return START_NOT_STICKY;
        cfg=new Settings(this);audioEnabled=cfg.audio;
        if(!cfg.video && !audioEnabled){stopSelf();return START_NOT_STICKY;}
        current=this;last="";
        try {
            NotificationManager manager=getSystemService(NotificationManager.class);
            manager.createNotificationChannel(new NotificationChannel(CHANNEL,"传输控制",NotificationManager.IMPORTANCE_LOW));
            if(Build.VERSION.SDK_INT>=30) {
                int types=(cfg.video?ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA:0)|
                            (cfg.audio?ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE:0);
                startForeground(81,notification(),types);
            }else startForeground(81,notification());
            wake=getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"VeilLink:Stream");
            wake.setReferenceCounted(false);wake.acquire();
            runner=new Thread(this::run,"VeilLink session");runner.start();
        }catch(RuntimeException denied){last="请回到前台，检查相机和录音权限后重试";stopSelf();}
        return START_NOT_STICKY;
    }
    void setMuted(boolean yes) {
        if(!audioEnabled)return;
        muted=yes;peakL=peakR=0;
        Session s=session;
        if(s!=null) {
            if(yes)s.flushAudio();
            new Thread(s::applyMicState,"VeilLink mic switch").start();
        }
        notifyState();
    }
    // Only the visible activity may restart a microphone disabled by a disconnect.
    void resumeMicrophone() {
        Session s=session;
        if(cfg.audio && !audioEnabled && live && s!=null && !quitting) {
            resumeRequested=true;s.abort();
        }
    }
    void zoom(float value) {
        cfg.zoom=value;zoomWarning="";
        Session s=session;
        if(s!=null && s.cam!=null)s.cam.zoom(value);
    }
    void preview(Surface surface) {
        Session s=session;
        CameraSource cam=s==null?null:s.cam;
        if(cam!=null) {cam.preview.desired=surface;if(surface!=null)cam.requestKey();}
    }
    void stopNow() {
        quitting=true;
        Session s=session;
        if(s!=null)s.abort();
        if(runner!=null)runner.interrupt();
        if(runner==null)stopSelf();
    }
    @Override public void onDestroy() {
        stopNow();
        if(wake!=null && wake.isHeld())wake.release();
        if(current==this)current=null;
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
    @Override public IBinder onBind(Intent intent){return null;}
    private void run() {
        int attempts=0;
        try {
            Peer peer=Peer.load(this);
            if(peer==null){last="请先与电脑配对";return;}
            while(!quitting) {
                String problem="连接中断，请确认接收端、网络和防火墙";
                boolean fatal=false;
                Session s=null;
                try {
                    int lanes=(cfg.video?1:0)|(audioEnabled?2:0);
                    Peer.Link wire=peer.open(lanes);
                    s=new Session(wire); session=s;
                    if(quitting)break;
                    live=true;message="传输中";rtt=-1;fps=0;
                    videoInfo=cfg.video?"相机正在启动":"";
                    micInfo=audioEnabled?"麦克风正在启动":cfg.audio?"已断线保护 · 需手动重新开麦":"";
                    notifyState();
                    s.transfer();
                    if(s.failure!=null){fatal=true;problem=s.failure;}
                    if(SystemClock.elapsedRealtime()-s.started>12000)attempts=0;
                }catch(Peer.Denied e){problem=e.getMessage();fatal=true;}
                 catch(SSLException e){problem="无法验证电脑身份或连接已中断，请检查配对";}
                 catch(Exception e){if(s!=null && s.failure!=null){fatal=true;problem=s.failure;}}
                finally {
                    live=false;peakL=peakR=0;fps=0;
                    if(s!=null)s.close();
                    session=null;
                }
                if(quitting)break;
                if(resumeRequested && !fatal) {
                    resumeRequested=false;
                    message="正在恢复麦克风";notifyState();
                    try{Thread.sleep(350);}catch(InterruptedException e){break;}
                    audioEnabled=true;muted=false;attempts=0;continue;
                }
                if(fatal || !cfg.retry || !cfg.video || ++attempts>4) {last=problem;break;}
                // Never resume recording automatically. Only the camera may retry.
                audioEnabled=false;muted=true;
                message="仅重连相机  "+attempts+" / 4";notifyState();
                try{Thread.sleep(1200*attempts);}catch(InterruptedException stop){break;}
            }
        }finally {quitting=true;stopSelf();}
    }

    final class Session implements CameraSource.Sink, Microphone.Sink {
        final Peer.Link wire;
        final long started=SystemClock.elapsedRealtime();
        volatile String failure;
        volatile boolean closed;
        volatile CameraSource cam;
        Microphone mic;
        final ArrayDeque<Block> pending=new ArrayDeque<>();
        int queuedVideo;
        boolean waitKey=true;
        volatile boolean aborting;
        volatile long lastFrame=started,lastPong=started;
        Session(Peer.Link wire){this.wire=wire;}
        synchronized void abort() {
            if(aborting)return;
            aborting=true;closed=true;
            synchronized(pending){pending.clear();pending.notifyAll();}
            // Do not perform socket I/O on a notification or activity callback.
            new Thread(wire::close,"VeilLink disconnect").start();
        }
        void close() {
            abort();
            applyMicState();
            if(cam!=null)cam.close();
        }
        synchronized void applyMicState() {
            if(closed || muted || !audioEnabled) {
                if(mic!=null){mic.close();mic=null;}
            } else if(mic==null) {
                micInfo="麦克风正在启动";
                mic=new Microphone(LinkService.this,cfg,this);mic.start();
            }
        }
        public void error(String text){if(!closed){failure=text;abort();}}
        public void status(String text){if(!closed)micInfo=text;}
        public void zoomError(){if(!closed)zoomWarning="当前镜头或高速模式不支持此倍率";}
        void flushAudio() {
            synchronized(pending) {
                pending.removeIf(p->p.type==2);
                pending.addFirst(new Block(4,2,0,micros(),0,0,new byte[0]));
                pending.notifyAll();
            }
        }
        public void pcm(byte[] bytes,int channels,int rate,int actual) {
            if(muted || closed)return;
            int l=0,r=0;
            for(int i=0;i+channels*2<=bytes.length;i+=channels*2){
                l=Math.max(l,Math.abs((int)(short)((bytes[i]&255)|bytes[i+1]<<8)));
                if(channels==2)r=Math.max(r,Math.abs((int)(short)((bytes[i+2]&255)|bytes[i+3]<<8)));
            }
            peakL=l;peakR=channels==2?r:l;
            synchronized(pending) {
                if(muted || closed)return;
                if(pending.size()>20)pending.removeIf(p->p.type==2);
                pending.addLast(new Block(2,channels,0,micros(),rate,actual,bytes));
                pending.notifyAll();
            }
        }
        public void frame(byte[] data,int flags,long pts,int w,int h,int hz) {
            if(closed)return;
            rotation=flags&3;lastFrame=SystemClock.elapsedRealtime();
            synchronized(pending) {
                if(queuedVideo>=4) {
                    pending.removeIf(p->p.type==1);
                    queuedVideo=0;waitKey=true;cam.requestKey();
                }
                if(waitKey && (flags&8)==0)return;
                waitKey=false;
                pending.addLast(new Block(1,flags,hz,pts,w,h,data));
                ++queuedVideo;pending.notifyAll();
            }
        }
        void watch() {
            try {
                while(!closed) {
                    if(wire.in.readUnsignedByte()!=0x33)break;
                    long echo=wire.in.readLong();
                    rtt=(int)Math.max(0,Math.min(9999,(micros()-echo)/1000));
                    lastPong=SystemClock.elapsedRealtime();
                    if(cfg.video && lastPong-lastFrame>6500) {
                        error("未收到相机画面，请换一个分辨率或帧率");return;
                    }
                }
            }catch(Exception disconnected){}finally {abort();}
        }
        void transfer() throws Exception {
            if(cfg.video){cam=new CameraSource(LinkService.this,cfg,this);cam.start();}
            applyMicState();
            new Thread(this::watch,"VeilLink heartbeat").start();
            long tick=started,heartbeat=0;
            int frames=0;
            while(!closed && !quitting) {
                long now=SystemClock.elapsedRealtime();
                if(now>=heartbeat) {
                    new Block(3,0,0,micros(),rtt,0,new byte[0]).write(wire.out);
                    heartbeat=now+500;
                }
                if(now-tick>=1000) {
                    fps=(int)Math.round(frames*1000.0/(now-tick));
                    if(cfg.video)videoInfo=cfg.sizeLabel()+"  ·  "+fps+" fps";
                    frames=0;tick=now;
                }
                Block block;
                synchronized(pending) {
                    if(pending.isEmpty())pending.wait(80);
                    block=pending.pollFirst();
                    if(block!=null && block.type==1)--queuedVideo;
                }
                if(block==null || closed || quitting || (block.type==2 && muted))continue;
                if(block.type==2 && now-block.created>180)continue;
                block.write(wire.out);
                bytes+=block.data.length;if(block.type==1)frames++;
            }
        }
    }
}
