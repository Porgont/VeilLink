using System;
using Microsoft.Win32;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.IO;

namespace VeilLink {
    // Uses the same regsvr32 path as the UI, and never touches an existing registration.
    internal static class Registration {
        const string Clsid="{B354CEB9-E8A3-4266-ACFD-5A572FBC7F64}";
        const string Parent=@"Software\Classes\CLSID\";
        const string Video=Parent+@"{860BB310-5D01-11D0-BD3B-00A0C911CE86}\Instance\";
        static void RequireEmpty() {
            foreach(var view in new[]{RegistryView.Registry64,RegistryView.Registry32})
            using(var root=RegistryKey.OpenBaseKey(RegistryHive.CurrentUser,view))
            foreach(var key in new[]{Parent+Clsid,Video+Clsid})
            using(var item=root.OpenSubKey(key)){
                if(item!=null)throw new Exception("VeilLink is already registered in "+view+".");
            }
        }
        static void Check(bool ok) { if(!ok)throw new Exception("DirectShow registration test failed"); }
        static void Activate() {
            bool x86=!Environment.Is64BitProcess;
            Check(Platform.Installed(x86) && Platform.SameCopy(x86));
            using(var k=Registry.CurrentUser.OpenSubKey(Video+Clsid)){
                Check(k!=null && (string)k.GetValue("FriendlyName")=="VeilLink Camera");
                var pins=k.GetValue("FilterData") as byte[];
                Check(pins!=null && pins.Length>=16 && BitConverter.ToUInt32(pins,0)==2);
            }
            object filter=Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid(Clsid),true));
            try {Check(Marshal.IsComObject(filter));}
            finally {Marshal.FinalReleaseComObject(filter);}
            Console.WriteLine("DirectShow COM activation passed for "+(x86?"x86":"x64"));
        }
        [MTAThread] static int Main(string[] args) {
            try {
                if(args.Length>0){Activate();return 0;}
                Check(Environment.Is64BitProcess);
                RequireEmpty();
                try {
                    Platform.Camera(true);
                    Activate();
                    var start=new ProcessStartInfo(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Registration32.exe"),"activate") {
                        UseShellExecute=false, CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden
                    };
                    using(var p=Process.Start(start)){Check(p.WaitForExit(12000) && p.ExitCode==0);}
                }finally{Platform.Camera(false);}
                RequireEmpty();
                Console.WriteLine("x64 and x86 activation verified. Both per-user registrations removed.");
                return 0;
            }catch(Exception ex){Console.Error.WriteLine(ex);return 1;}
        }
    }
}
