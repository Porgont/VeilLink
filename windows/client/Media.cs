using System;
using System.Threading;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace VeilLink {
    internal static class Stereo {
        // PCM16 LE. Stereo is interleaved L,R and never summed. A mono source
        // is centred for a two-channel Windows playback endpoint.
        internal static int Convert(byte[] data,int channels,int gain,short[] output,out int l,out int r) {
            if(channels!=1 && channels!=2) throw new ArgumentException();
            int pos=0;
            l=r=0;
            for(int k=0;k<data.Length;k+=channels*2) {
                int a=(short)(data[k]|data[k+1]<<8);
                int b=channels==2?(short)(data[k+2]|data[k+3]<<8):a;
                a=Math.Max(-32768,Math.Min(32767,a*gain/100));
                b=Math.Max(-32768,Math.Min(32767,b*gain/100));
                l=Math.Max(l,Math.Abs(a)); r=Math.Max(r,Math.Abs(b));
                output[pos++]=(short)a;output[pos++]=(short)b;
            }
            return pos;
        }
    }
    internal sealed class Media : IDisposable {
        readonly object videoGuard=new object(),audioGuard=new object();
        readonly Queue<Packet> vQueue=new Queue<Packet>(),aQueue=new Queue<Packet>();
        readonly AutoResetEvent newVideo=new AutoResetEvent(false),newAudio=new AutoResetEvent(false);
        readonly Thread videoThread,audioThread;
        volatile bool quit;
        volatile int videoEpoch,audioEpoch;
        const int maxQueueMs=300;
        bool needKey=true;
        internal volatile string VideoError="",AudioError="";
        internal volatile int Width,Height,ConfiguredFps,Rate,Channels,InChannels;
        internal void Input(out int width,out int height,out int rate){
            lock(videoGuard){
                width=Width;height=Height;rate=ConfiguredFps;
            }
        }
        internal volatile int PeakLeft,PeakRight,Gain=100,Delay=0;
        internal volatile bool Muted;
        internal volatile string Device="";
        internal int Frames,Lost;
        internal long LastVideo=-5000, LastAudio=-5000;
        internal bool Seeing {get{return EnvironmentTick.Now-Interlocked.Read(ref LastVideo)<500;}}
        internal bool Hearing {get{return EnvironmentTick.Now-Interlocked.Read(ref LastAudio)<300;}}
        internal Media(){
            videoThread=new Thread(VideoLoop){IsBackground=true,Name="VeilLink video"};
            audioThread=new Thread(AudioLoop){IsBackground=true,Name="VeilLink audio"};
            videoThread.SetApartmentState(ApartmentState.MTA);
            audioThread.SetApartmentState(ApartmentState.MTA);
            videoThread.Start(); audioThread.Start();
        }
        // A privacy cut ends the publisher. Losing the phone only ends the
        // input, so an explicitly started system camera can wait in black.
        internal void Cut() { ClearVideo(keepSystemDevice:false);ClearAudio(); }
        internal void Disconnect() { ClearVideo(keepSystemDevice:true);ClearAudio(); }
        internal void NewSession() {
            Disconnect(); VideoError=AudioError="";
            Interlocked.Exchange(ref Lost,0);
        }
        internal void ClearVideo(bool keepSystemDevice) {
            lock(videoGuard) {
                videoEpoch=keepSystemDevice?Native.vl_video_gap():Native.vl_black();
                vQueue.Clear();needKey=true;
                ForgetVideo();
            }
            newVideo.Set();
        }
        void ForgetVideo(){
            Interlocked.Exchange(ref LastVideo,-5000);
            Width=Height=ConfiguredFps=0;
        }
        // Caller holds videoGuard and has checked the decoder generation.
        // Never use this for a disconnect, explicit video stop or privacy cut.
        void DecoderGap(){
            videoEpoch=Native.vl_video_gap();
            ForgetVideo();
            // A recent IDR may already be waiting behind the discarded frame.
            long cutoff=EnvironmentTick.Now-maxQueueMs;
            int dropped=1;
            while(vQueue.Count>0 && (vQueue.Peek().Arrival<cutoff || (vQueue.Peek().Flags&8)==0)){
                vQueue.Dequeue();++dropped;
            }
            Interlocked.Add(ref Lost,dropped);
            needKey=vQueue.Count==0;
            foreach(var next in vQueue)next.Generation=videoEpoch;
        }
        internal void ClearAudio() {
            lock(audioGuard) {
                ++audioEpoch; aQueue.Clear();
                Interlocked.Exchange(ref LastAudio,-5000);
                PeakLeft=PeakRight=Rate=Channels=InChannels=0;
            }
            newAudio.Set();
        }
        internal void Mute(bool value) { Muted=value;ClearAudio(); }
        internal void Select(string id) { Device=id??""; AudioError="";ClearAudio(); }
        internal void Push(Packet p) {
            if(p.Type==1) {
                lock(videoGuard) {
                    if(vQueue.Count>=6) {
                        Interlocked.Add(ref Lost,vQueue.Count);
                        vQueue.Clear();needKey=true;
                    }
                    if(needKey && (p.Flags&8)==0) {Interlocked.Increment(ref Lost);return;}
                    needKey=false;
                    p.Generation=videoEpoch;
                    vQueue.Enqueue(p);
                }
                newVideo.Set();
            } else if(p.Type==2) {
                lock(audioGuard) {
                    if(Muted) return;
                    while(aQueue.Count>=100) aQueue.Dequeue();
                    p.Generation=audioEpoch; aQueue.Enqueue(p);
                }
                newAudio.Set();
            }
        }
        // WebView2 owns this slot. Do not queue or keep the pointer after the call.
        internal void WebFrame(IntPtr data,int bytes,int format,int width,int height,int fps,int degrees) {
            lock(videoGuard) {
                if(quit)return;
                int n=Native.vl_web_frame(data,bytes,format,width,height,fps,degrees,videoEpoch);
                if(n<0){VideoError="网页视频格式无效";ClearVideo(true);return;}
                if(n==0)return;
                Width=degrees%180==0?width:height;Height=degrees%180==0?height:width;
                ConfiguredFps=fps;VideoError="";
                Interlocked.Increment(ref Frames);
                Interlocked.Exchange(ref LastVideo,EnvironmentTick.Now);
            }
        }
        void VideoLoop() {
            int hr=Native.vl_start(),last=int.MinValue;
            if(hr<0){VideoError="视频组件初始化失败 "+hr.ToString("X8");return;}
            try {
                while(!quit) {
                    Packet p=null;
                    lock(videoGuard) { if(vQueue.Count!=0) p=vQueue.Dequeue(); }
                    if(last!=videoEpoch) { Native.vl_reset_decoder();last=videoEpoch; }
                    if(p==null) {newVideo.WaitOne(500);continue;}
                    if(p.Generation!=last) continue;
                    if(EnvironmentTick.Now-p.Arrival>maxQueueMs){
                        lock(videoGuard){if(last==videoEpoch)DecoderGap();}
                        continue;
                    }
                    int n=Native.vl_video(p.Bytes,p.Bytes.Length,p.Pts,p.A,p.B,p.Fps,p.Flags,last);
                    lock(videoGuard) {
                        if(last!=videoEpoch)continue;
                        if(n<0) {
                            VideoError="解码失败 "+n.ToString("X8")+"，请降低视频规格";
                            DecoderGap();continue;
                        }
                        if(n>0) {
                            bool swap=(p.Flags&1)!=0;
                            Width=swap?p.B:p.A;Height=swap?p.A:p.B;ConfiguredFps=p.Fps;
                            Interlocked.Add(ref Frames,n);
                            Interlocked.Exchange(ref LastVideo,EnvironmentTick.Now);
                            VideoError="";
                        }
                    }
                }
            } finally {Native.vl_stop();}
        }
        void AudioLoop() {
            string id=null;
            int rate=0,epoch=-1;
            var pcm=new short[9600];
            long nextOpen=0,nextSystemOpen=0;
            bool systemOpen=false;
            try {
                while(!quit) {
                    if(Device==Native.SystemMicId){
                        if(!systemOpen && EnvironmentTick.Now>=nextSystemOpen){
                            int result=Native.vl_system_mic_start();
                            systemOpen=result>=0;
                            AudioError=systemOpen?"":"系统麦克风启动失败 "+result.ToString("X8");
                            nextSystemOpen=EnvironmentTick.Now+2000;
                        }
                    }else if(systemOpen){
                        Native.vl_system_mic_stop();systemOpen=false;nextSystemOpen=0;
                    }
                    Packet p=null;
                    int wait=200;
                    lock(audioGuard) {
                        if(aQueue.Count>0) {
                            var front=aQueue.Peek();
                            long remain=front.Arrival+Delay-EnvironmentTick.Now;
                            if(remain<=0) p=aQueue.Dequeue();
                            else wait=(int)Math.Min(remain,wait);
                        }
                    }
                    if(epoch!=audioEpoch || (id!=null && !Hearing && p==null)) {
                        Native.vl_audio_close(); id=null;rate=0;epoch=audioEpoch;nextOpen=0;
                    }
                    if(p==null){newAudio.WaitOne(wait);continue;}
                    if(p.Generation!=epoch || Muted || EnvironmentTick.Now-p.Arrival>Delay+180)continue;
                    var target=Device;
                    int count=Stereo.Convert(p.Bytes,p.Flags,Gain,pcm,out int left,out int right);
                    if(target!="" && (target!=Native.SystemMicId || systemOpen) &&
                        (target!=id || rate!=p.A) && EnvironmentTick.Now>=nextOpen) {
                        Native.vl_audio_close(); id=null;rate=0;
                        int res=Native.vl_audio_open(target,p.A);
                        if(res>=0){id=target;rate=p.A;AudioError="";}
                        else {AudioError="麦克风输出不可用 "+res.ToString("X8");nextOpen=EnvironmentTick.Now+1500;}
                    }
                    lock(audioGuard) {
                        if(epoch!=audioEpoch || Muted)continue;
                        if(id!=null && target==id && rate==p.A) {
                            int result=Native.vl_audio_write(pcm,count);
                            if(result<0){
                                AudioError="音频设备已断开"; Native.vl_audio_close();
                                id=null;rate=0;nextOpen=EnvironmentTick.Now+1500;
                            }
                        }
                        PeakLeft=left;PeakRight=right;Rate=p.A;Channels=p.Flags;InChannels=p.B;
                        Interlocked.Exchange(ref LastAudio,EnvironmentTick.Now);
                    }
                }
            } finally {Native.vl_audio_close();Native.vl_system_mic_stop();Array.Clear(pcm,0,pcm.Length);}
        }
        public void Dispose() {
            quit=true;Cut();
            videoThread.Join(3000);audioThread.Join(3000);
        }
    }
}
