using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using static VeilLink.PaintKit;

namespace VeilLink {
    internal sealed class Dashboard : ScreenForm {
        readonly string home;
        internal readonly Preferences prefs;
        internal readonly Media media=new Media();
        internal Pairing pair;
        internal Transport host;
        readonly bool sandbox;
        readonly ActionButton panic,pairButton,cameraButton,systemButton,micButton,settings;
        internal readonly WindowsCamera windowsCamera=new WindowsCamera();
        NotifyIcon tray;
        readonly Timer timer=new Timer();
        bool exiting,camInstalled,hotCut,hotMute,shut,locked;
        internal bool MuteShortcut { get {return hotMute;} }
        int received;
        long prev;
        double fps,left,right;
        string offline="";
        internal Dashboard(string directory,bool test=false):base("VeilLink",504,620) {
            home=directory;sandbox=test;
            prefs=new Preferences(home);
            Native.vl_prefer(prefs.CameraFormat);
            media.Gain=prefs.Number("gain",100,0,300);media.Delay=prefs.Number("delay",0,0,500);
            media.Muted=prefs.Text("muted")=="yes";
            locked=prefs.Text("locked")=="yes";
            ReloadAudio();
            if(Native.vl_target(prefs.Text("target"))<0) {
                locked=true;Native.vl_target("*");
            }
            Start(prefs.Number("port",Pairing.DefaultPort,1024,65535));
            settings=ButtonAt("设置",397,18,83,37,Soft,Ink,OpenSettings);
            pairButton=ButtonAt("配对手机",344,103,116,44,Mint,Deep,OpenPair,true);
            cameraButton=ButtonAt("注册相机",344,244,116,40,Teal,Mint,CameraClick,true);
            systemButton=ButtonAt("系统相机",344,294,116,40,Soft,Ink,()=> {
                if(windowsCamera.Active)windowsCamera.Stop();
                else using(var popup=new WindowsCameraWindow(windowsCamera))popup.ShowDialog(this);
                UpdateView();
            },true);
            micButton=ButtonAt("麦克风设置",344,389,116,39,Soft,Ink,MicClick,true);
            panic=ButtonAt("紧急切断",24,519,456,52,DarkRed,Red,ToggleLock);
            panic.Font=Face(15*sc,true);
            if(!sandbox){
                hotCut=Platform.RegisterHotKey(Handle,41,0x4006,(uint)Keys.F10);
                hotMute=Platform.RegisterHotKey(Handle,42,0x4006,(uint)Keys.F11);
                var menu=new ContextMenuStrip();
                menu.Items.Add("打开 VeilLink",null,(s,e)=>Restore());
                menu.Items.Add("紧急切断并锁定",null,(s,e)=>Panic());
                menu.Items.Add("麦克风静音",null,(s,e)=>Mute(true));
                menu.Items.Add("停止系统相机",null,(s,e)=>windowsCamera.Stop());
                menu.Items.Add(new ToolStripSeparator());
                menu.Items.Add("退出并停止传输",null,(s,e)=>{exiting=true;Close();});
                tray=new NotifyIcon{Icon=Icon,Text="VeilLink",Visible=true,ContextMenuStrip=menu};
                tray.MouseClick+=(s,e)=>{if(e.Button==MouseButtons.Left)Restore();};
                Resize+=(s,e)=>{if(WindowState==FormWindowState.Minimized)Hide();};
            }
            camInstalled=Platform.Installed();
            timer.Interval=140;timer.Tick+=(s,e)=>UpdateView();timer.Start();UpdateView();
        }
        internal void Start(int port) {
            host?.Dispose();host=null;
            pair?.Dispose();pair=null;offline="";
            try {
                pair=new Pairing(home,port);
                host=new Transport(pair,media,sandbox?IPAddress.Loopback:IPAddress.Any);
                if(locked)host.Lock();
                prefs.Put("port",port);
            }catch(SocketException){offline="端口被占用，请在设置中修改";}
        }
        internal bool IsLocked {get{return locked;}}
        internal void ReloadAudio(){
            var list=Native.Cables();
            string saved=prefs.Text("device");
            if(saved=="" && list.Count==1)saved=list.First().Key;
            media.Select(list.ContainsKey(saved)?saved:"");
        }
        internal void Revoke(){
            Panic();
            pair?.Revoke();
            Start(prefs.Number("port",Pairing.DefaultPort,1024,65535));
        }
        internal bool SaveTarget(string path){
            if(path.Length>=1024 || path.IndexOfAny(new[]{'\r','\n','\0'})>=0){
                Explain("无法使用这个路径，请选择较短的程序路径。");return false;
            }
            // Fail closed if the restriction cannot be stored or applied.
            if(!prefs.Put("target",path) || Native.vl_target(path)<0){
                Panic();Explain("无法保存或应用相机限制，已停止传输。请检查目录的写入权限。");return false;
            }
            UpdateView();
            return true;
        }
        void CameraClick(){
            if(camInstalled){OpenSettings();return;}
            CameraSetup.Ask(this,this,prefs.Text("target"));
            camInstalled=Platform.Installed();UpdateView();
        }
        void MicClick(){if(media.Device=="")OpenSettings();else Mute(!media.Muted);}
        void Mute(bool on){
            media.Mute(on);prefs.Put("muted",on?"yes":"no");UpdateView();
        }
        void Restore(){
            if(exiting)return;
            Show();WindowState=FormWindowState.Normal;Activate();UpdateView();
        }
        void OpenPair(){
            if(host==null){OpenSettings();return;}
            if(locked || host.Connected)return;
            using(var popup=new PairWindow(this)){popup.ShowDialog(this);}
        }
        void OpenSettings(){
            using(var popup=new OptionsWindow(this)){popup.ShowDialog(this);}
            camInstalled=Platform.Installed();UpdateView();
        }
        internal void Panic() {
            windowsCamera.Stop();locked=true;host?.Lock();
            if(host==null)media.Cut();
            UpdateView();
            if(!prefs.Put("locked","yes") && !sandbox)
                Explain("本次传输已切断，但锁定设置未写入磁盘。重启前请先在手机停止传输。");
        }
        void ToggleLock(){
            if(!locked){Panic();return;}
            if(!Confirm("允许已配对的手机再次连接？\n若手机仍在重试，相机可能自动恢复。"))return;
            locked=false;prefs.Put("locked","no");host?.Unlock();UpdateView();
        }
        protected override void WndProc(ref Message m){
            if(m.Msg==0x0312 && m.WParam.ToInt32()==41){Panic();return;}
            if(m.Msg==0x0312 && m.WParam.ToInt32()==42){Mute(true);return;}
            base.WndProc(ref m);
        }
        protected override void OnFormClosing(FormClosingEventArgs e) {
            if(!sandbox && !exiting && e.CloseReason==CloseReason.UserClosing){
                e.Cancel=true;Hide();return;
            }
            base.OnFormClosing(e);
        }
        internal void UpdateView(){
            long now=EnvironmentTick.Now;
            if(now-prev>=1000) {
                int total=System.Threading.Volatile.Read(ref media.Frames);
                fps=1000.0*(total-received)/(now-prev);
                received=total;prev=now;
            }
            bool connected=host!=null && host.Connected;
            left=media.Hearing?Math.Max(left*.7,Level(media.PeakLeft)):0;
            right=media.Hearing?Math.Max(right*.7,Level(media.PeakRight)):0;
            cameraButton.Text=camInstalled?"相机设置":"注册相机";
            systemButton.Text=windowsCamera.Active?"停止系统相机":"系统相机";
            systemButton.Background=windowsCamera.Active?DarkRed:Soft;
            systemButton.Label=windowsCamera.Active?Red:Ink;
            micButton.Text=media.Device==""?"音频设置":media.Muted?"解除静音":"立即静音";
            pairButton.Text=host==null?"修改端口":connected?"已连接":"配对手机";
            pairButton.Enabled=(!locked || host==null) && !connected;
            pairButton.Background=pairButton.Enabled?Mint:Soft;
            pairButton.Label=pairButton.Enabled?Deep:Dim;
            panic.Background=locked?Teal:DarkRed;panic.Label=locked?Mint:Red;
            panic.Text=locked?"已切断  ·  手动解锁":"紧急切断"+(hotCut?"       Ctrl + Shift + F10":"");
            if(tray!=null) tray.Text="VeilLink  ·  "+(locked?"已锁定":windowsCamera.Active?"系统相机已开启":connected?"传输中":"等待连接");
            if(Visible){Invalidate();timer.Interval=media.Hearing?80:300;}else timer.Interval=900;
        }
        static double Level(int n){return n<1?0:Math.Max(0,Math.Min(1,1+Math.Log10(n/32768.0)/3));}
        void Meter(Graphics g,int y,string name,double level){
            T(g,name,44,y-4,18,16,11,Muted,true);
            for(int i=0;i<48;i++)
                Box(g,i<level*48?(i>44?Red:i>38?Gold:Mint):Line,65+i*8.2f,y,5.8f,8,2);
        }
        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            if(host==null && pair==null && offline=="")return;
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            bool connected=host!=null && host.Connected;
            bool video=media.Seeing && !locked,audio=media.Hearing && !locked && !media.Muted;
            g.DrawIcon(Icon,R(24,17,39,39));
            T(g,"VeilLink",73,13,166,44,24,Ink,true,false,false,true);
            bool confined=prefs.Text("target")!="";
            T(g,confined?"已限定面捕程序":"本地传输",226,18,153,36,13,confined?Mint:Dim,false,true);
            Box(g,PaintKit.Panel,24,73,456,145);
            Color state=locked?Red:connected?Mint:host==null?Gold:Muted;
            Box(g,state,44,100,9,9,5);
            T(g,locked?"紧急锁定":host==null?"服务未启动":connected?"正在接收":"等待手机连接",64,86,277,35,19,Ink,true);
            string detail=locked?"相机黑屏，麦克风静音":host==null?offline:
                connected?host.Peer:host.Error!=""?host.Error:"扫码或手动输入 IP 和端口";
            T(g,detail,44,123,295,27,13,Muted);
            Rule(g,161,416,44);
            T(g,"网络往返",44,173,74,30,13,Muted);
            T(g,connected && host.RoundTrip>=0?host.RoundTrip+" ms":"—",119,171,79,31,16,Ink,true,false,false,true);
            T(g,"视频解码",252,173,84,30,13,Muted);
            T(g,video?Math.Round(fps)+" fps":"—",326,171,132,31,16,Ink,true,true,false,true);
            Box(g,PaintKit.Panel,24,232,456,117);
            T(g,"虚拟摄像头",44,247,165,30,16,Ink,true);
            bool system=windowsCamera.Active;
            T(g,system?(windowsCamera.Current==WindowsCamera.Status.InUse?"应用读取中":"系统相机开启"):
                camInstalled?"已注册":"未注册",187,247,134,30,13,system?Gold:camInstalled?Mint:Gold);
            T(g,system?"VeilLink (Windows 虚拟摄像头)":"VeilLink Camera",44,278,279,25,14,Muted);
            T(g,locked?"已锁定  ·  黑屏":media.VideoError!=""?media.VideoError:video?
                (media.Width+" × "+media.Height+"    "+(media.Height>media.Width?"竖屏":"横屏")+"  ·  丢帧 "+media.Lost)
                :"无视频输入  ·  输出黑屏",44,306,284,27,13,media.VideoError!=""?Red:Muted);
            Box(g,PaintKit.Panel,24,363,456,142);
            T(g,"手机麦克风",44,377,147,30,16,Ink,true);
            string route=media.Device==""?"未接入音频线":media.Muted || locked?"已静音":audio?"输出中":"就绪";
            T(g,route,181,377,155,30,13,media.Device==""?Gold:audio?Mint:Muted);
            string label=media.AudioError!=""?media.AudioError:audio?
                (media.Rate==48000?"48":"44.1")+" kHz  ·  "+(media.Channels==2?
                   (media.InChannels==0?"双声道（设备未报告）":"双声道"):"单声道")+
                (media.Device==""?"  ·  仅电平":""):"等待音频输入";
            T(g,label,44,408,293,27,13,Muted);
            Meter(g,449,"L",left);Meter(g,471,"R",right);
            T(g,!hotCut && !sandbox?"切断热键被占用，请使用上方按钮或托盘菜单":"关闭窗口后驻留托盘，右键托盘图标可退出",24,579,456,28,12,!hotCut && !sandbox?Gold:Dim,false,false,true);
        }
        protected override void Dispose(bool disposing){
            if(disposing && !shut){
                shut=true;timer.Stop();timer.Dispose();
                if(hotCut)Platform.UnregisterHotKey(Handle,41);
                if(hotMute)Platform.UnregisterHotKey(Handle,42);
                if(tray!=null){tray.Visible=false;tray.Dispose();}
                windowsCamera.Stop();host?.Dispose();media?.Dispose();pair?.Dispose();windowsCamera.Dispose();
            }
            base.Dispose(disposing);
        }
    }
}
