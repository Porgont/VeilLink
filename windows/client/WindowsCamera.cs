using System;
using System.IO;
using System.Threading;
using System.Runtime.InteropServices;
using System.Diagnostics;
using Microsoft.Win32;

namespace VeilLink {
    internal struct CameraMode {
        internal readonly int Width,Height,Rate;
        internal CameraMode(int w,int h,int fps){Width=w;Height=h;Rate=fps;}
        internal bool Valid {
            get{return Width>=16 && Height>=16 && Width<=4096 && Height<=4096 &&
                ((Width|Height)&1)==0 && Width*Height<=4096*2304 && Rate>0 && Rate<=MaxRate;}
        }
        internal bool Legacy {get{return Width==640 && Height==480 && (Rate==20 || Rate==30);}}
        internal int MaxRate {get{return (long)Width*Height>2560*1440?60:120;}}
        internal string Size {get{return Width+" × "+Height;}}
        internal string Summary {get{return Width+"×"+Height+" · "+Rate+" fps";}}
    }

    internal sealed class WindowsCamera : IDisposable {
        internal enum Status {Off,Starting,Ready,InUse,NoVideo,Restricted,Cut,Busy,Unavailable,Error,Stopping,Waiting,TimedOut}
        internal enum Component {Missing,Legacy,Current}
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern Status vl_system_run_mode(IntPtr stop,uint width,uint height,uint rate);
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern Status vl_system_status(out uint count,out int hr);
        const string Key=@"SOFTWARE\Classes\CLSID\{9C3C1C25-9733-4B48-B512-9FD522799159}\InprocServer32";
        static readonly string setup=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"VeilLink-WindowsCamera.msi");
        readonly ManualResetEvent cancel=new ManualResetEvent(false);
        volatile Status last;
        volatile int error;
        Thread worker;
        internal CameraMode Output {get;private set;}
        internal bool Active {get{return worker!=null && worker.IsAlive;}}
        internal int Error {get{return error;}}
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
        static extern IntPtr GetModuleHandleW(string file);
        internal static bool SourceLoaded {get{return GetModuleHandleW("VeilLinkSource.dll")!=IntPtr.Zero;}}
        internal static Component Detect(){
            try{
                using(var key=Registry.LocalMachine.OpenSubKey(Key)){
                    var path=key?.GetValue(null) as string;
                    if(!File.Exists(path))return Component.Missing;
                    var f=FileVersionInfo.GetVersionInfo(path);
                    return new Version(f.FileMajorPart,f.FileMinorPart,f.FileBuildPart,f.FilePrivatePart)
                        >=new Version(0,1,5,0)?Component.Current:Component.Legacy;
                }
            }catch{return Component.Missing;}
        }
        internal static Process Install(){
            if(!File.Exists(setup))throw new FileNotFoundException("请先完整解压 Windows 安装包。");
            return Process.Start(new ProcessStartInfo(Path.Combine(Environment.SystemDirectory,"msiexec.exe"),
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
        internal void Start(CameraMode mode){
            if(Active)return;
            if(!mode.Valid)throw new ArgumentOutOfRangeException(nameof(mode));
            Output=mode;
            cancel.Reset();last=Status.Starting;error=0;
            worker=new Thread(()=>{
                try{
                    var value=vl_system_run_mode(cancel.SafeWaitHandle.DangerousGetHandle(),(uint)mode.Width,
                        (uint)mode.Height,(uint)mode.Rate);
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
}
