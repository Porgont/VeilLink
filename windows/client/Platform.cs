using System;
using System.IO;
using System.Diagnostics;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly:System.Reflection.AssemblyTitle("VeilLink")]
[assembly:System.Reflection.AssemblyProduct("VeilLink")]
[assembly:System.Reflection.AssemblyVersion("0.1.4.0")]
[assembly:System.Reflection.AssemblyFileVersion("0.1.4.0")]
namespace VeilLink {
    internal static class Platform {
        [DllImport("user32.dll")] internal static extern bool RegisterHotKey(IntPtr h,int id,uint flags,uint key);
        [DllImport("user32.dll")] internal static extern bool UnregisterHotKey(IntPtr h,int id);
        [DllImport("user32.dll")] internal static extern bool SetWindowDisplayAffinity(IntPtr h,int value);
        [DllImport("dwmapi.dll")] internal static extern int DwmSetWindowAttribute(IntPtr h,int attr,ref int v,int len);
        [DllImport("kernel32.dll")] static extern bool SetDefaultDllDirectories(uint flags);

        internal static readonly string Home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"VeilLink");
        const string Key=@"Software\Classes\CLSID\{B354CEB9-E8A3-4266-ACFD-5A572FBC7F64}\InprocServer32";
        static string Name(bool x86){return x86?"VeilCamera32.dll":"VeilCamera.dll";}
        static string Absolute(string name) {return Path.Combine(AppDomain.CurrentDomain.BaseDirectory,name);}
        internal static bool Installed(bool x86=false) {
            using(var root=RegistryKey.OpenBaseKey(RegistryHive.CurrentUser,x86?RegistryView.Registry32:RegistryView.Registry64))
            using(var k=root.OpenSubKey(Key)){
                string file=k?.GetValue(null) as string;
                return file!=null && File.Exists(file);
            }
        }
        internal static bool SameCopy(bool x86=false) {
            using(var root=RegistryKey.OpenBaseKey(RegistryHive.CurrentUser,x86?RegistryView.Registry32:RegistryView.Registry64))
            using(var k=root.OpenSubKey(Key)){
                string file=k?.GetValue(null) as string;
                return String.Equals(file,Absolute(Name(x86)),StringComparison.OrdinalIgnoreCase);
            }
        }
        internal static void Camera(bool install) {
            foreach(bool x86 in new[]{false,true}) {
                var dll=Absolute(Name(x86));
                if(!File.Exists(dll))throw new FileNotFoundException("请解压完整的 Windows 压缩包。");
                string dir=Environment.GetFolderPath(x86?Environment.SpecialFolder.SystemX86:Environment.SpecialFolder.System);
                var start = new ProcessStartInfo(Path.Combine(dir,"regsvr32.exe"),
                    (install?"/s ":"/u /s ")+"\""+dll+"\"") {
                    UseShellExecute=false, CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden
                };
                using(var p=Process.Start(start)){
                    if(!p.WaitForExit(12000) || p.ExitCode!=0 || Installed(x86)!=install || (install && !SameCopy(x86)))
                        throw new InvalidOperationException("虚拟摄像头注册失败。请关闭使用摄像头的软件后重试。");
                }
            }
        }
        internal static void CablePage() {
            Process.Start(new ProcessStartInfo("https://vb-audio.com/Cable/"){UseShellExecute=true});
        }
        [STAThread] static void Main(string[] args) {
            SetDefaultDllDirectories(0x1000);
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            // A standalone control panel can also work alongside an older receiver.
            if(args.Length==1 && args[0]=="--windows-camera"){
                using(var camera=new WindowsCamera())
                using(var panel=new WindowsCameraWindow(camera,true))Application.Run(panel);
                return;
            }
            using(var one=new Mutex(true,@"Local\VeilLink.Client.64b03d7e",out bool first)) {
                if(!first){MessageBox.Show("VeilLink 已在运行，请点击系统托盘中的绿色图标。","VeilLink");return;}
                try {
                    // Load native components inside this try block before worker threads start.
                    // The dashboard opens the configured output only after loading preferences.
                    if(Native.vl_target("*")<0)throw new InvalidOperationException();
                    Directory.CreateDirectory(Home);
                    using(var form=new Dashboard(Home))Application.Run(form);
                }catch(Exception error){
                    try{Native.vl_black();}catch{}
                    MessageBox.Show("VeilLink 无法启动。请确认已完整解压，且 Windows 媒体组件可用。\n"+error.GetType().Name,
                        "VeilLink",MessageBoxButtons.OK,MessageBoxIcon.Warning);
                }
            }
        }
    }

    internal sealed class Preferences {
        readonly string file;
        readonly Dictionary<string,string> values=new Dictionary<string,string>();
        internal Preferences(string home) {
            file=Path.Combine(home,"preferences.ini");
            if(!File.Exists(file))return;
            foreach(var line in File.ReadAllLines(file)){
                int at=line.IndexOf('=');
                if(at>0)values[line.Substring(0,at)]=line.Substring(at+1);
            }
        }
        internal string Text(string k,string def=""){return values.ContainsKey(k)?values[k]:def;}
        internal uint CameraFormat {get{return uint.TryParse(Text("cameraFormat"),out uint id)?id:0;}}
        internal int Number(string k,int def,int min,int max) {
            int n;
            if(!int.TryParse(Text(k),out n))return def;
            return Math.Min(max,Math.Max(min,n));
        }
        // Keep previously saved camera restrictions and locks intact on interruption.
        internal bool Put(string k,object value){
            string text=value.ToString().Replace("\r","").Replace("\n","");
            string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
            try {
                var lines=values.Where(p=>p.Key!=k).Select(p=>p.Key+"="+p.Value)
                    .Concat(new[]{k+"="+text});
                File.WriteAllLines(temp,lines);
                if(File.Exists(file))File.Replace(temp,file,null);
                else File.Move(temp,file);
                values[k]=text;
                return true;
            }catch(IOException){}catch(UnauthorizedAccessException){}
            finally{try{if(File.Exists(temp))File.Delete(temp);}catch(IOException){}catch(UnauthorizedAccessException){}}
            return false;
        }
    }
}
