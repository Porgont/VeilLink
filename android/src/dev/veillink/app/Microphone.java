package dev.veillink.app;

import android.annotation.SuppressLint;
import android.content.Context;
import android.media.*;
import android.media.audiofx.*;
import android.os.Process;
import android.os.SystemClock;
import java.util.*;

final class Microphone implements AutoCloseable {
    interface Sink {
        void pcm(byte[] chunk,int channels,int rate,int actual);
        void status(String text);
        void error(String text);
    }
    private final Context context;
    private final Settings cfg;
    private final Sink sink;
    private volatile boolean stopped;
    private final Thread worker;
    private AudioRecord record;
    private NoiseSuppressor noise;
    private AcousticEchoCanceler echo;
    private int rate,channels,actual;
    private String processing="";
    Microphone(Context c,Settings s,Sink target) {
        context=c;cfg=s;sink=target;
        worker=new Thread(this::run,"VeilLink PCM");
    }
    void start(){worker.start();}
    private void release() {
        if(noise!=null){noise.release();noise=null;}
        if(echo!=null){echo.release();echo=null;}
        if(record!=null){
            try{record.stop();}catch(Exception ignored){}
            record.release();record=null;
        }
    }
    private int hardwareChannels() {
        AudioRecordingConfiguration active=record.getActiveRecordingConfiguration();
        return active==null?0:active.getFormat().getChannelCount();
    }
    @SuppressLint("MissingPermission")
    private boolean attempt(int source,int hz,int requested) {
        int mask=requested==2?AudioFormat.CHANNEL_IN_STEREO:AudioFormat.CHANNEL_IN_MONO;
        int min=AudioRecord.getMinBufferSize(hz,mask,AudioFormat.ENCODING_PCM_16BIT);
        if(min<=0)return false;
        boolean keep=false;
        try {
            record=new AudioRecord.Builder().setAudioSource(source)
                .setAudioFormat(new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(hz).setChannelMask(mask).build())
                .setBufferSizeInBytes(Math.max(min*2,hz*requested*2/12)).build();
            if(record.getState()!=AudioRecord.STATE_INITIALIZED || record.getChannelCount()!=requested)return false;
            rate=record.getSampleRate();
            if(rate!=48000 && rate!=44100)return false;
            channels=requested;
            int id=record.getAudioSessionId();
            processing="";
            if(cfg.ns && NoiseSuppressor.isAvailable()) {
                noise=NoiseSuppressor.create(id);
                if(noise!=null && noise.setEnabled(true)==AudioEffect.SUCCESS)processing+=" · 降噪";
            }
            if(cfg.aec && AcousticEchoCanceler.isAvailable()) {
                echo=AcousticEchoCanceler.create(id);
                if(echo!=null && echo.setEnabled(true)==AudioEffect.SUCCESS)processing+=" · 回声消除";
            }
            record.startRecording();
            if(record.getRecordingState()!=AudioRecord.RECORDSTATE_RECORDING)return false;
            byte[] pre=new byte[rate*channels/50];
            // A requested stereo client format can sit on top of a mono route.
            // Inspect the actual device format, not just the builder options.
            for(int i=0;i<5 && !stopped;i++) {
                if(record.read(pre,0,pre.length,AudioRecord.READ_BLOCKING)<=0)return false;
                actual=hardwareChannels();
                if(actual>0)break;
            }
            if(requested==2 && actual==1)return false;
            keep=!stopped;
            return keep;
        } catch(IllegalArgumentException|UnsupportedOperationException|IllegalStateException bad) {
            return false;
        } finally {if(!keep)release();}
    }
    private boolean setup() {
        AudioManager am=context.getSystemService(AudioManager.class);
        ArrayList<Integer> sources=new ArrayList<>();
        if(cfg.source==0) {
            if("true".equalsIgnoreCase(am.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED)))
                sources.add(MediaRecorder.AudioSource.UNPROCESSED);
            sources.add(MediaRecorder.AudioSource.CAMCORDER);
            sources.add(MediaRecorder.AudioSource.MIC);
            sources.add(MediaRecorder.AudioSource.VOICE_RECOGNITION);
        } else {
            sources.add(cfg.source==1?MediaRecorder.AudioSource.MIC:MediaRecorder.AudioSource.VOICE_COMMUNICATION);
        }
        for(int count:new int[]{2,1}) {
            if(cfg.channels!=0 && cfg.channels!=count)continue;
            for(int hz:new int[]{48000,44100}) for(int src:sources) {
                if(stopped)return false;
                if(attempt(src,hz,count))return true;
            }
        }
        return false;
    }
    private String label() {
        String c=channels==1?"单声道":actual>=2?"双声道 L / R":"双声道 · 硬件未报告";
        return (rate==48000?"48":"44.1")+" kHz · "+c+processing;
    }
    private void run() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
        try {
            if(!setup()) {
                if(!stopped)sink.error(cfg.channels==2?"当前录音路径无法提供双声道，请选「自动」或更换音源":"麦克风不可用，请检查录音权限或其他占用");
                return;
            }
            sink.status(label());
            int count=0;
            while(!stopped) {
                byte[] block=new byte[rate*channels/50]; // 10 ms, PCM16 little endian
                int got=record.read(block,0,block.length,AudioRecord.READ_BLOCKING);
                if(stopped)break;
                if(got<=0) {sink.error("麦克风已中断，请重新开始");break;}
                got-=got%(2*channels);
                if(got==0)continue;
                if((count++%50)==0) {
                    AudioRecordingConfiguration active=record.getActiveRecordingConfiguration();
                    if(active!=null && active.isClientSilenced()) {
                        sink.error("系统已暂停录音，请检查麦克风开关和其他占用");break;
                    }
                    int current=hardwareChannels();
                    if(current!=actual) {
                        if(channels==2 && current==1) {
                            sink.error("录音设备已切为单声道，请重新开始");break;
                        }
                        actual=current;sink.status(label());
                    }
                }
                sink.pcm(got==block.length?block:Arrays.copyOf(block,got),channels,rate,actual);
            }
        } catch(Exception error) {if(!stopped)sink.error("无法启动麦克风，请检查系统权限和音效设置");}
        finally {release();}
    }
    public void close() {
        stopped=true;
        if(Thread.currentThread()!=worker)try {worker.join(750);}catch(InterruptedException e){Thread.currentThread().interrupt();}
    }
}
