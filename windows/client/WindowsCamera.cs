using System;
using System.IO;
using System.Drawing;
using System.Threading;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.Diagnostics;
using Microsoft.Win32;
using static VeilLink.PaintKit;

namespace VeilLink {
    internal sealed class WindowsCamera : IDisposable {
        internal enum Status {Off,Starting,Ready,InUse,NoVideo,Restricted,Cut,Busy,Unavailable,Error,Stopping}
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern Status vl_system_run(IntPtr stop,uint rate);
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern Status vl_system_status(out uint count,out int hr);
        const string Key=@"SOFTWARE\Classes\CLSID\{9C3C1C25-9733-4B48-B512-9FD522799159}\InprocServer32";
        static readonly string setup=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"VeilLink-WindowsCamera.msi");
        readonly ManualResetEvent cancel=new ManualResetEvent(false);
        volatile Status last;
        volatile int error;
        Thread worker;
        internal uint Rate {get;private set;}=20;
        internal bool Active {get{return worker!=null && worker.IsAlive;}}
        internal int Error {get{return error;}}
        internal static bool Installed {
            get{
                try{
                    using(var key=Registry.LocalMachine.OpenSubKey(Key))
                        return key!=null && File.Exists(key.GetValue(null) as string);
                }catch{return false;}
            }
        }
        internal static void Install(){
            if(!File.Exists(setup))throw new FileNotFoundException("请先完整解压 Windows 安装包。");
            Process.Start(new ProcessStartInfo(Path.Combine(Environment.SystemDirectory,"msiexec.exe"),
                "/i \""+setup+"\" /norestart"){UseShellExecute=false});
        }
        internal Status Current {
            get{
                if(!Active)return last;
                if(cancel.WaitOne(0))return Status.Stopping;
                try{
                    var s=vl_system_status(out uint count,out int hr);
                    return s==Status.Off?Status.Starting:s;
                }catch{return Status.Error;}
            }
        }
        internal void Start(uint fps){
            if(Active)return;
            Rate=fps==30?30u:20u;
            cancel.Reset();last=Status.Starting;error=0;
            worker=new Thread(()=>{
                try{
                    var value=vl_system_run(cancel.SafeWaitHandle.DangerousGetHandle(),Rate);
                    vl_system_status(out uint count,out int hr);
                    error=hr;last=value;
                }catch(Exception e){error=e.HResult;last=Status.Error;}
            }){IsBackground=true,Name="VeilLink Windows Camera"};
            worker.SetApartmentState(ApartmentState.MTA);
            worker.Start();
        }
        internal void Stop(){if(Active)cancel.Set();}
        public void Dispose(){
            Stop();
            if(!Active || worker.Join(1800))cancel.Dispose();
        }
    }

    internal sealed class WindowsCameraWindow:ScreenForm {
        readonly WindowsCamera camera;
        readonly ComboBox rate;
        readonly ActionButton toggle;
        readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
        readonly bool standalone;
        bool installed;
        WindowsCamera.Status state;
        internal WindowsCameraWindow(WindowsCamera value,bool own=false):base("VeilLink   ·   Windows 系统相机",502,426){
            camera=value;standalone=own;
            ShowInTaskbar=own;MinimizeBox=own;StartPosition=own?FormStartPosition.CenterScreen:FormStartPosition.CenterParent;
            rate=Choice(260,171,198);
            rate.AccessibleName="系统相机帧率";
            rate.Items.AddRange(new object[]{"20 帧 · 轻量","30 帧 · 流畅"});
            rate.SelectedIndex=camera.Rate==30?1:0;
            toggle=ButtonAt("",24,350,454,50,Mint,Deep,Action);
            timer.Interval=240;timer.Tick+=(s,e)=>RefreshControls();
            RefreshControls();timer.Start();
        }
        void Action(){
            if(camera.Active){camera.Stop();RefreshControls();return;}
            if(!WindowsCamera.Installed){
                if(Confirm("安装 VeilLink Windows Camera？\n\n需要 Windows 11 和管理员确认。相机组件安装到 Program Files，可从「已安装的应用」卸载。安装后仍需手动开启。")){
                    try{WindowsCamera.Install();}catch(Exception e){Explain(e.Message);}
                }
            }else camera.Start(rate.SelectedIndex==1?30u:20u);
            RefreshControls();
        }
        void RefreshControls(){
            bool running=camera.Active;
            installed=running||WindowsCamera.Installed;
            state=camera.Current;
            rate.Enabled=installed&&!running;
            toggle.Enabled=state!=WindowsCamera.Status.Stopping;
            toggle.Text=running?"停止系统相机":installed?"开启系统相机":"安装 Windows 相机组件";
            toggle.Background=running?DarkRed:Mint;toggle.Label=running?Red:Deep;
            toggle.Invalidate();Invalidate();
        }
        string Detail(){
            if(!installed)return "尚未安装组件，仅首次安装需要管理员权限。";
            switch(state){
                case WindowsCamera.Status.Starting:return "正在向 Windows 注册相机…";
                case WindowsCamera.Status.Ready:return "已开启，等待应用读取";
                case WindowsCamera.Status.InUse:return "正在向应用提供画面";
                case WindowsCamera.Status.NoVideo:return "没有视频，请先在手机开始传输画面。";
                case WindowsCamera.Status.Restricted:return "已限制到单个程序，共享相机未开启。";
                case WindowsCamera.Status.Cut:return "已切断，恢复传输后请手动开启。";
                case WindowsCamera.Status.Busy:return "另一个窗口正在使用系统相机。";
                case WindowsCamera.Status.Unavailable:return "当前系统不支持此功能，请使用 Windows 11。";
                case WindowsCamera.Status.Error:return "启动失败  0x"+camera.Error.ToString("X8")+"，请检查相机权限。";
                case WindowsCamera.Status.Stopping:return "正在停止…";
                default:return "已关闭";
            }
        }
        protected override void OnPaint(PaintEventArgs e){
            base.OnPaint(e);if(toggle==null)return;
            var g=e.Graphics;g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            T(g,"Windows 系统相机",24,13,454,39,22,Ink,true);
            T(g,"手机传输后开启，在 VRChat 选择下面的设备。",24,53,454,27,14,Muted);
            Box(g,PaintKit.Panel,24,93,454,131);
            T(g,"VeilLink (Windows 虚拟摄像头)",43,102,420,33,16,Ink,true);
            bool live=state==WindowsCamera.Status.Ready || state==WindowsCamera.Status.InUse;
            T(g,Detail(),43,135,420,27,13,live?Mint:state==WindowsCamera.Status.Off?Muted:Gold);
            T(g,"640 × 480",43,168,200,37,17,Ink,true,false,false,true);
            T(g,"共享输出  ·  无真人预览",24,237,454,29,14,Gold,true);
            T(g,"同一用户下的其他应用也能读取，请勿加入直播场景。",24,267,454,26,13,Muted);
            T(g,standalone?"关闭此窗口即停用。紧急切断后需手动开启。":"关闭面板后继续输出。可在主窗口停止或紧急切断。",24,294,454,26,13,Muted);
        }
        protected override void Dispose(bool disposing){
            if(disposing)timer.Dispose();
            base.Dispose(disposing);
        }
    }
}
