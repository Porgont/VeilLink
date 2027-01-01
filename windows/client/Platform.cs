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
[assembly:System.Reflection.AssemblyVersion("0.2.0.0")]
[assembly:System.Reflection.AssemblyFileVersion("0.2.0.0")]
namespace VeilLink {
    internal static class Platform {
        [DllImport("user32.dll")] internal static extern bool RegisterHotKey(IntPtr h,int id,uint flags,uint key);
        [DllImport("user32.dll")] internal static extern bool UnregisterHotKey(IntPtr h,int id);
        [DllImport("user32.dll")] internal static extern bool SetWindowDisplayAffinity(IntPtr h,int value);
        [DllImport("dwmapi.dll")] internal static extern int DwmSetWindowAttribute(IntPtr h,int attr,ref int v,int len);
        [DllImport("kernel32.dll")] static extern bool SetDefaultDllDirectories(uint flags);

        internal static readonly string Home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"VeilLink");
        const string Key=@"Software\Classes\CLSID\{B354CEB9-E8A3-4266-ACFD-5A572FBC7F64}\InprocServer32";
        const string MicKey=@"Software\Classes\CLSID\{06DA2679-ABB1-4D11-B6A6-63684464FE30}\InprocServer32";
        static string Name(bool x86,bool microphone){return (microphone?"VeilMic":"VeilCamera")+(x86?"32":"")+".dll";}
        static string Absolute(string name) {return Path.Combine(AppDomain.CurrentDomain.BaseDirectory,name);}
        internal static bool Installed(bool x86=false,bool microphone=false) {
            using(var root=RegistryKey.OpenBaseKey(RegistryHive.CurrentUser,x86?RegistryView.Registry32:RegistryView.Registry64))
            using(var k=root.OpenSubKey(microphone?MicKey:Key)){
                string file=k?.GetValue(null) as string;
                return file!=null && File.Exists(file);
            }
        }
        internal static bool SameCopy(bool x86=false,bool microphone=false) {
            using(var root=RegistryKey.OpenBaseKey(RegistryHive.CurrentUser,x86?RegistryView.Registry32:RegistryView.Registry64))
            using(var k=root.OpenSubKey(microphone?MicKey:Key)){
                string file=k?.GetValue(null) as string;
                return String.Equals(file,Absolute(Name(x86,microphone)),StringComparison.OrdinalIgnoreCase);
            }
        }
        internal static void Camera(bool install,bool microphone=false) {
            foreach(bool x86 in new[]{false,true}) {
                var dll=Absolute(Name(x86,microphone));
                if(!File.Exists(dll))throw new FileNotFoundException("请解压完整的 Windows 压缩包。");
                string dir=Environment.GetFolderPath(x86?Environment.SpecialFolder.SystemX86:Environment.SpecialFolder.System);
                var start = new ProcessStartInfo(Path.Combine(dir,"regsvr32.exe"),
                    (install?"/s ":"/u /s ")+"\""+dll+"\"") {
                    UseShellExecute=false, CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden
                };
                using(var p=Process.Start(start)){
                    if(!p.WaitForExit(12000) || p.ExitCode!=0 || Installed(x86,microphone)!=install || (install && !SameCopy(x86,microphone)))
                        throw new InvalidOperationException(microphone?"麦克风注册失败，请关闭正在使用它的应用后重试。":"虚拟摄像头注册失败。请关闭使用摄像头的软件后重试。");
                }
            }
        }
        internal static bool HasSystemMicSetup {
            get{return File.Exists(Absolute("SystemMicrophone/USBip-0.9.8.1-x64.exe")) &&
                File.Exists(Absolute("veil_usb_mic.dll"));}
        }
        internal static int SetupSystemMic(){
            string installer=Absolute("SystemMicrophone/USBip-0.9.8.1-x64.exe");
            const string expected="38CAD6D4432B52D5BB9409D9AD03B72FDFFC4ADA4CD3A48FBECA1A2752A8518A";
            // Keep the file open against modification until the installer exits.
            using(var file=new FileStream(installer,FileMode.Open,FileAccess.Read,FileShare.Read))
            using(var sha=System.Security.Cryptography.SHA256.Create()){
                string hash=BitConverter.ToString(sha.ComputeHash(file)).Replace("-","");
                if(hash!=expected)throw new InvalidDataException("USB/IP 驱动安装包校验失败，请重新解压 VeilLink。");
                var start=new ProcessStartInfo(installer,
                    "/SILENT /NORESTART /RESTARTEXITCODE=3010 /SP- /COMPONENTS=main,client"){
                    UseShellExecute=true,Verb="runas"
                };
                using(var process=Process.Start(start)){
                    process.WaitForExit();
                    return process.ExitCode;
                }
            }
        }
        [STAThread] static void Main() {
            SetDefaultDllDirectories(0x1000);
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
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
