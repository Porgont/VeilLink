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
    internal sealed partial class Dashboard : ScreenForm {
        readonly string home;
        internal readonly Preferences prefs;
        internal readonly Media media=new Media();
        internal Pairing pair;
        internal Transport host;
        readonly bool sandbox;
        readonly ActionButton panic,pairButton,micButton,settings,webButton;
        WebReceiver web;
        internal readonly WindowsCamera windowsCamera=new WindowsCamera();
        NotifyIcon tray;
        readonly Timer timer=new Timer();
        bool exiting,camInstalled,hotCut,hotMute,shut,locked;
        internal bool MuteShortcut { get {return hotMute;} }
        int received;
        long prev,lastPaint;
        bool timerTick;
        double fps,left,right;
        string offline="";
        internal Dashboard(string directory,bool test=false):base("VeilLink",976,576) {
            home=directory;sandbox=test;
            prefs=new Preferences(home);
            LoadCameraRoute();
            Native.vl_prefer(prefs.CameraFormat);
            media.Gain=prefs.Number("gain",100,0,300);media.Delay=prefs.Number("delay",0,0,500);
            media.Muted=prefs.Text("muted")=="yes";
            locked=prefs.Text("locked")=="yes";
            ReloadAudio();
            if(Native.vl_target(prefs.Text("target"))<0) {
                locked=true;Native.vl_target("*");
            }
            Start(prefs.Number("port",Pairing.DefaultPort,1024,65535));
            settings=ButtonAt("设置",847,18,105,38,Soft,Ink,OpenSettings);
            pairButton=ButtonAt("配对手机",657,97,132,44,Mint,Deep,OpenPair,true);
            webButton=ButtonAt("网页接收",801,97,131,44,Teal,Mint,OpenWeb,true);
            webButton.AccessibleDescription="手机用网页发送，电脑在这里生成配对邀请。可以同时使用系统相机和系统麦克风。";
            BuildCameraControls();
            micButton=ButtonAt("立即静音",705,386,103,40,Soft,Ink,MicClick,true);
            BuildMicControls();
            panic=ButtonAt("紧急切断",633,512,319,46,DarkRed,Red,ToggleLock);
            panic.Font=Face(15*sc,true);
            if(!sandbox){
                hotCut=Platform.RegisterHotKey(Handle,41,0x4006,(uint)Keys.F10);
                hotMute=Platform.RegisterHotKey(Handle,42,0x4006,(uint)Keys.F11);
                var menu=new ContextMenuStrip();
                menu.Items.Add("打开 VeilLink",null,(s,e)=>Restore());
                menu.Items.Add("紧急切断并锁定",null,(s,e)=>Panic());
                menu.Items.Add("麦克风静音",null,(s,e)=>Mute(true));
                menu.Items.Add("停止相机输出",null,(s,e)=>StopCamera());
                menu.Items.Add(new ToolStripSeparator());
                menu.Items.Add("退出并停止传输",null,(s,e)=>{exiting=true;Close();});
                tray=new NotifyIcon{Icon=Icon,Text="VeilLink",Visible=true,ContextMenuStrip=menu};
                tray.MouseClick+=(s,e)=>{if(e.Button==MouseButtons.Left)Restore();};
                Resize+=(s,e)=>{if(WindowState==FormWindowState.Minimized)Hide();};
            }
            camInstalled=Platform.Installed();
            timer.Interval=140;timer.Tick+=(s,e)=>{timerTick=true;try{UpdateView();}finally{timerTick=false;}};timer.Start();UpdateView();
        }
        internal void Start(int port) {
            CloseWeb();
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
            directMicReady=list.ContainsKey(Native.DirectId);
            systemMicReady=list.ContainsKey(Native.SystemMicId);
            micMode=saved==Native.DirectId || saved==Native.SystemMicId?saved:prefs.Text("micMode");
            if(micMode!=Native.SystemMicId)micMode=Native.DirectId;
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
        void MicClick(){if(!locked && media.Device!="")Mute(!media.Muted);}
        void Mute(bool on){
            media.Mute(on);prefs.Put("muted",on?"yes":"no");UpdateView();
        }
        void Restore(){
            if(exiting)return;
            Show();WindowState=FormWindowState.Normal;Activate();UpdateView();
        }
        void CloseWeb(){
            var old=web;web=null;
            if(old!=null && !old.IsDisposed)old.Close();
        }
        void OpenWeb(){
            if(locked || host==null)return;
            if(web!=null && !web.IsDisposed){
                web.WindowState=FormWindowState.Normal;web.Show();web.Activate();
                return;
            }
            if(host.Connected)return;
            try{
                web=new WebReceiver(host,home);
                web.FormClosed+=(s,e)=>{web=null;if(!shut)UpdateView();};
                web.Show();UpdateView();
            }catch(Exception){
                CloseWeb();
                Explain("无法打开网页接收，请完整解压新版 Windows 包。");
            }
        }
        void OpenPair(){
            if(host==null){OpenSettings();return;}
            if(locked || host.Connected || web!=null)return;
            using(var popup=new PairWindow(this)){popup.ShowDialog(this);}
        }
        internal void Panic() {
            windowsCamera.Stop();locked=true;host?.Lock();CloseWeb();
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
            if(!inSettings){
                UpdateCameraView(now);
                UpdateMicControls();
                pairButton.Text=host==null?"修改端口":connected?"已连接":"配对手机";
                pairButton.Enabled=(!locked || host==null) && !connected && web==null;
                webButton.Text=web!=null?"查看网页接收":"网页接收";
                webButton.Enabled=!locked && host!=null && (!connected || web!=null);
                pairButton.Background=pairButton.Enabled?Mint:Soft;
                pairButton.Label=pairButton.Enabled?Deep:Dim;
            }else{
                CheckInstaller(now);
                bool editable=!connected && web==null;
                if(portChoice.Enabled!=editable){portChoice.Enabled=editable;Invalidate();}
            }
            panic.Background=locked?Teal:DarkRed;panic.Label=locked?Mint:Red;
            panic.Text=locked?"已切断  ·  手动解锁":"紧急切断"+(hotCut?"       Ctrl + Shift + F10":"");
            if(tray!=null){
                string camera=windowsCamera.Current==WindowsCamera.Status.Waiting?"黑屏等待视频，恢复后自动共享":"系统相机已开启";
                tray.Text="VeilLink  ·  "+(locked?"已锁定":windowsCamera.Active?camera:connected?"传输中":"等待连接");
            }
            if(Visible){
                // Only the level meters need frequent repainting. Repainting
                // the entire form at mic cadence kept redrawing all captions.
                if(!timerTick || (!inSettings && now-lastPaint>=280)) {Invalidate();lastPaint=now;}
                else if(!inSettings && media.Hearing)Invalidate(R(512,378,190,54));
                timer.Interval=!inSettings && media.Hearing?65:300;
            }else timer.Interval=900;
        }
        static double Level(int n){return n<1?0:Math.Max(0,Math.Min(1,1+Math.Log10(n/32768.0)/3));}
        void Meter(Graphics g,int y,string name,double level){
            T(g,name,516,y-6,15,20,12,Muted,true);
            for(int i=0;i<20;i++)
                Box(g,i<level*20?(i>=19?Red:i>=16?Gold:Mint):Line,536+i*7.8f,y,5.6f,9,2);
        }
        void DrawDeviceHeading(Graphics g,int x,bool microphone,string title){
            Box(g,Teal,x,197,31,31,10);
            using(var pen=new Pen(Mint,Math.Max(1.45f*sc,1.2f))){
                pen.LineJoin=LineJoin.Round;pen.StartCap=pen.EndCap=LineCap.Round;
                if(microphone){
                    using(var path=Round(R(x+12,203,7,12),Px(3.5f)))g.DrawPath(pen,path);
                    g.DrawArc(pen,R(x+9,205,13,13),0,180);
                    g.DrawLine(pen,Px(x+15.5f),Px(218),Px(x+15.5f),Px(221));
                    g.DrawLine(pen,Px(x+12),Px(221),Px(x+19),Px(221));
                }else{
                    using(var path=Round(R(x+6,207,13,11),Px(2)))g.DrawPath(pen,path);
                    g.DrawLines(pen,new[]{new Point(Px(x+19),Px(211)),new Point(Px(x+24),Px(208)),
                        new Point(Px(x+24),Px(217)),new Point(Px(x+19),Px(214))});
                }
            }
            T(g,title,x+41,196,180,32,17,Ink,true);
        }
        void DrawBadge(Graphics g,int right,string label,Color ink){
            int width=label.Length*13+24;
            Box(g,ink==Red?DarkRed:ink==Mint?Teal:Soft,right-width,199,width,26,12);
            T(g,label,right-width,199,width,26,12,ink,true,false,true);
        }
        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            if(cameraModeButton==null || (host==null && pair==null && offline==""))return;
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            if(!inSettings && R(512,378,190,54).Contains(e.ClipRectangle)){
                g.FillRectangle(Brushes.White,e.ClipRectangle);Meter(g,393,"L",left);Meter(g,412,"R",right);return;
            }
            bool connected=host!=null && host.Connected;
            bool video=media.Seeing && !locked;
            g.DrawIcon(Icon,R(24,16,42,42));
            T(g,"VeilLink",77,12,160,46,26,Ink,true,false,false,true);
            if(inSettings)DrawSettings(g);
            else{
                bool confined=prefs.Text("target")!="";
                T(g,confined?"已限定面捕程序":"本地传输  ·  无真人预览",565,18,260,37,13,confined?Mint:Dim,false,true);
                Box(g,PaintKit.Panel,24,73,928,95);
                Color state=locked?Red:connected?Mint:host==null?Gold:Muted;
                Box(g,locked?DarkRed:connected?Teal:Soft,44,94,18,18,9);
                Box(g,state,48,98,10,10,5);
                T(g,locked?"紧急锁定":host==null?"服务未启动":connected?"正在接收":web!=null?"等待网页配对":"等待设备连接",72,85,245,34,19,Ink,true);
                string detail=locked?"相机黑屏，麦克风静音":host==null?offline:
                    connected?host.Peer:web!=null?"在网页接收窗口生成邀请":host.Error!=""?host.Error:"手机用浏览器时，请点「网页接收」";
                T(g,detail,44,120,284,28,13,Muted);
                using(var pen=new Pen(Line)){
                    foreach(int x in new[]{339,636})g.DrawLine(pen,Px(x),Px(95),Px(x),Px(146));
                }
                T(g,"网络往返",364,90,115,23,13,Muted);
                T(g,connected && host.RoundTrip>=0?host.RoundTrip+" ms":"—",364,114,125,33,19,Ink,true,false,false,true);
                T(g,"接收帧率",501,90,111,23,13,Muted);
                T(g,video?Math.Round(fps)+" fps":"—",501,114,119,33,19,Ink,true,false,false,true);
                DrawCamera(g,video);
                DrawMicrophone(g);
            }
            T(g,locked?"已锁定，解锁前不会接收新的音视频。":"直播时只采集模型画面，勿将真人摄像头加入场景。",26,510,589,25,13,locked?Red:Ink,true);
            T(g,!hotCut && !sandbox?"切断热键已被占用，请使用右侧按钮或托盘菜单。":"关闭主窗口后驻留托盘，右键托盘图标可退出。",26,535,589,24,12,!hotCut && !sandbox?Gold:Dim);
        }
        protected override void Dispose(bool disposing){
            if(disposing && !shut){
                shut=true;timer.Stop();timer.Dispose();
                if(hotCut)Platform.UnregisterHotKey(Handle,41);
                if(hotMute)Platform.UnregisterHotKey(Handle,42);
                if(tray!=null){tray.Visible=false;tray.Dispose();}
                CloseWeb();windowsCamera.Stop();host?.Dispose();media?.Dispose();pair?.Dispose();windowsCamera.Dispose();
                cameraInstaller?.Dispose();
            }
            base.Dispose(disposing);
        }
    }
}
