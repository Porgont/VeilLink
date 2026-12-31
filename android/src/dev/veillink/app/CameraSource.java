package dev.veillink.app;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.SurfaceTexture;
import android.hardware.camera2.*;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.SessionConfiguration;
import android.media.*;
import android.os.*;
import android.util.Size;
import android.view.Surface;
import android.view.WindowManager;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

final class CameraSource implements AutoCloseable {
    interface Sink {
        void frame(byte[] data,int flags,long pts,int w,int h,int fps);
        void error(String message);
        void zoomError();
    }
    final Context context;
    final Settings cfg;
    final Sink sink;
    final HandlerThread thread=new HandlerThread("VeilLink camera");
    Handler camera;
    CameraDevice device;
    CameraCaptureSession session;
    CameraCatalog.Lens lens;
    CameraCatalog.Mode mode;
    MediaCodec encoder;
    Surface input;
    Thread drain;
    volatile boolean stopped;
    private final AtomicBoolean failed=new AtomicBoolean();
    private volatile boolean forceKey;
    private CaptureRequest.Builder request;
    private volatile float desiredZoom;
    private final Runnable reframe=this::applyZoom;
    private void applyZoom(){
        if(stopped || request==null || session==null)return;
        try {
            lens.applyZoom(request,desiredZoom);
            repeat();
        } catch(Exception unsupported){sink.zoomError();}
    }
    private final WindowManager windows;
    final LocalPreview preview=new LocalPreview();
    CameraSource(Context c,Settings s,Sink sink) {
        context=c; cfg=s; this.sink=sink;desiredZoom=s.zoom;
        windows=c.getSystemService(WindowManager.class);
    }
    void requestKey(){forceKey=true;}
    void zoom(float value) {
        desiredZoom=value;
        if(camera!=null) { camera.removeCallbacks(reframe); camera.postDelayed(reframe,24); }
    }
    private void repeat() throws CameraAccessException {
        if(mode.high) {
            CameraConstrainedHighSpeedCaptureSession fast=(CameraConstrainedHighSpeedCaptureSession)session;
            session.setRepeatingBurst(fast.createHighSpeedRequestList(request.build()),null,camera);
        } else session.setRepeatingRequest(request.build(),null,camera);
    }
    void start() {
        thread.start();
        camera=new Handler(thread.getLooper());
        camera.post(this::open);
    }
    void fail(String reason){ if(!stopped && failed.compareAndSet(false,true))sink.error(reason); }
    private MediaCodec create(MediaCodecInfo info,boolean tuned) throws Exception {
        MediaCodec codec=MediaCodec.createByCodecName(info.getName());
        try {
            MediaCodecInfo.CodecCapabilities cap=info.getCapabilitiesForType(CameraCatalog.AVC);
            MediaFormat fmt=MediaFormat.createVideoFormat(CameraCatalog.AVC,cfg.w,cfg.h);
            fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
            fmt.setInteger(MediaFormat.KEY_BIT_RATE,cap.getVideoCapabilities().getBitrateRange().clamp(cfg.bitrate()));
            fmt.setInteger(MediaFormat.KEY_FRAME_RATE,cfg.fps);
            fmt.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,1);
            if(tuned) {
                fmt.setInteger(MediaFormat.KEY_MAX_B_FRAMES,0);
                fmt.setInteger(MediaFormat.KEY_PRIORITY,0);
                fmt.setInteger(MediaFormat.KEY_LATENCY,0);
                if(cap.getEncoderCapabilities().isBitrateModeSupported(MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR))
                    fmt.setInteger(MediaFormat.KEY_BITRATE_MODE,MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR);
            }
            codec.configure(fmt,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);
            return codec;
        } catch(Exception ex){codec.release();throw ex;}
    }
    @SuppressLint("MissingPermission")
    private void open() {
        if(stopped)return;
        try {
            CameraCatalog catalogue=new CameraCatalog(context);
            lens=catalogue.pick(cfg.camera);
            if(lens==null || !lens.id.equals(cfg.camera) || (mode=lens.mode(cfg))==null)
                throw new IllegalArgumentException();
            MediaCodecInfo enc=catalogue.encoder(cfg.size(),cfg.fps);
            if(enc==null)throw new IllegalArgumentException();
            try {encoder=create(enc,true);} catch(Exception unsupported){encoder=create(enc,false);}
            input=encoder.createInputSurface();
            encoder.start();
            drain=new Thread(this::pump,"VeilLink AVC");drain.start();
            if(stopped)return;
            context.getSystemService(CameraManager.class).openCamera(lens.openId,new CameraDevice.StateCallback(){
                public void onOpened(CameraDevice d){
                    if(stopped){d.close();return;}
                    device=d;configure();
                }
                public void onDisconnected(CameraDevice d){d.close();fail("相机连接中断");}
                public void onError(CameraDevice d,int reason){d.close();fail("相机不可用，请检查占用或系统相机开关");}
            },camera);
        } catch(Exception unavailable){fail("相机或编码器无法启动，请尝试较低规格");}
    }
    @SuppressWarnings("deprecation")
    private void configure() {
        try {
            List<Surface> surfaces=Collections.singletonList(input);
            CameraCaptureSession.StateCallback state=new CameraCaptureSession.StateCallback(){
                public void onConfigured(CameraCaptureSession s) {
                    if(stopped){s.close();return;}
                    session=s;
                    try {
                        CaptureRequest.Builder b=device.createCaptureRequest(CameraDevice.TEMPLATE_RECORD);
                        b.addTarget(input);
                        b.set(CaptureRequest.CONTROL_MODE,CaptureRequest.CONTROL_MODE_AUTO);
                        b.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE,mode.ae);
                        request=b;
                        if(desiredZoom!=1f)lens.applyZoom(b,desiredZoom);
                        repeat();
                    } catch(Exception unsupported){fail("无法启动当前帧率，请切到其他档位");}
                }
                public void onConfigureFailed(CameraCaptureSession s){s.close();fail("该镜头无法输出此规格");}
            };
            if(lens.physical!=null) {
                OutputConfiguration output=new OutputConfiguration(input);
                output.setPhysicalCameraId(lens.physical);
                device.createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR,
                    Collections.singletonList(output),command->camera.post(command),state));
            }else if(mode.high) device.createConstrainedHighSpeedCaptureSession(surfaces,state,camera);
            else device.createCaptureSession(surfaces,state,camera);
        } catch(Exception err) {fail("相机配置失败，请更换镜头或分辨率");}
    }
    @SuppressWarnings("deprecation")
    int rotation() {
        if(cfg.rotation>=0)return cfg.rotation;
        int display=windows.getDefaultDisplay().getRotation()*90;
        return ((lens.sensor+(lens.front?display:-display)+360)%360)/90;
    }
    static byte[] annexB(byte[] arr) {
        if(arr.length<4 || (arr[0]==0 && arr[1]==0 && (arr[2]==1 || (arr[2]==0 && arr[3]==1))))return arr;
        int offset=0;
        while(offset+4<=arr.length) {
            int n=(arr[offset]&255)<<24|(arr[offset+1]&255)<<16|(arr[offset+2]&255)<<8|(arr[offset+3]&255);
            if(n<1 || n>arr.length-offset-4) return arr;
            arr[offset]=arr[offset+1]=arr[offset+2]=0;arr[offset+3]=1;
            offset+=n+4;
        }
        return arr;
    }
    static byte[] bytes(ByteBuffer b) {
        if(b==null)return new byte[0];
        ByteBuffer copy=b.duplicate();
        byte[] d=new byte[copy.remaining()];copy.get(d);return annexB(d);
    }
    static byte[] join(byte[] a,byte[] b) {
        byte[] out=new byte[a.length+b.length];
        System.arraycopy(a,0,out,0,a.length);System.arraycopy(b,0,out,a.length,b.length);
        return out;
    }
    void pump() {
        byte[] config=new byte[0];
        MediaCodec.BufferInfo bi=new MediaCodec.BufferInfo();
        try {
            while(!stopped) {
                if(forceKey){
                    forceKey=false;
                    try {
                        Bundle p=new Bundle();p.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);
                        encoder.setParameters(p);
                    }catch(Exception ignore){}
                }
                int ix=encoder.dequeueOutputBuffer(bi,25000);
                if(ix==MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat f=encoder.getOutputFormat();
                    config=join(bytes(f.getByteBuffer("csd-0")),bytes(f.getByteBuffer("csd-1")));
                }
                if(ix<0)continue;
                byte[] block;
                try {
                    ByteBuffer out=encoder.getOutputBuffer(ix);
                    if(out==null || bi.size<1)continue;
                    out.position(bi.offset);out.limit(bi.offset+bi.size);
                    block=bytes(out);
                }finally {encoder.releaseOutputBuffer(ix,false);}
                if((bi.flags&MediaCodec.BUFFER_FLAG_CODEC_CONFIG)!=0){config=block;continue;}
                boolean key=(bi.flags&MediaCodec.BUFFER_FLAG_KEY_FRAME)!=0;
                if(key && config.length>0)block=join(config,block);
                if(stopped)break;
                int flags=rotation()|(cfg.mirror?4:0)|(key?8:0);
                sink.frame(block,flags,bi.presentationTimeUs,cfg.w,cfg.h,cfg.fps);
                preview.feed(block,bi.presentationTimeUs,key,cfg.w,cfg.h);
            }
        }catch(Exception e){fail("视频编码中断，请重新开始");}
        finally {preview.close();}
    }
    public void close(){
        stopped=true;
        if(camera==null)return;
        camera.post(()->{
            if(session!=null)session.close();
            if(device!=null)device.close();
            if(drain!=null)try{drain.join(800);}catch(InterruptedException e){Thread.currentThread().interrupt();}
            if(encoder!=null){try{encoder.stop();}catch(Exception ignored){} encoder.release();}
            if(input!=null)input.release();
            thread.quitSafely();
        });
        try {thread.join(1400);}catch(InterruptedException e){Thread.currentThread().interrupt();}
    }

    // Preview is optional, local to the phone and decoded only while the preview
    // dialog is open. The camera session stays single-surface even in high speed mode.
    static final class LocalPreview {
        volatile Surface desired;
        private Surface active;
        private MediaCodec decoder;
        private final MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();
        void feed(byte[] data,long pts,boolean key,int w,int h) {
            Surface next=desired;
            try {
                if(active!=next)close();
                if(next==null || !next.isValid())return;
                if(decoder==null) {
                    if(!key)return;
                    active=next;
                    MediaFormat fmt=MediaFormat.createVideoFormat(CameraCatalog.AVC,w,h);
                    decoder=MediaCodec.createDecoderByType(CameraCatalog.AVC);
                    decoder.configure(fmt,active,null,0);decoder.start();
                }
                int id=decoder.dequeueInputBuffer(0);
                if(id>=0) {
                    ByteBuffer in=decoder.getInputBuffer(id);
                    if(in==null || in.capacity()<data.length){close();return;}
                    in.clear();in.put(data);
                    decoder.queueInputBuffer(id,0,data.length,pts,0);
                }
                for(int i=0;i<4;i++){
                    int out=decoder.dequeueOutputBuffer(info,0);
                    if(out>=0)decoder.releaseOutputBuffer(out,true);
                    else if(out!=MediaCodec.INFO_OUTPUT_FORMAT_CHANGED)break;
                }
            } catch(Exception ignored){close();}
        }
        void close() {
            if(decoder!=null) {
                try{decoder.stop();}catch(Exception ignored){}
                decoder.release();decoder=null;
            }
            active=null;
        }
    }
}
