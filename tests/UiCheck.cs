using System;
using System.IO;
using System.Drawing;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

namespace VeilLink {
    // Render the app's own controls with disposable keys. Never import a user's pairing.
    internal static class UiCheck {
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern uint vl_test_preference();
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern bool vl_test_frame();

        static void CheckCamera(Dashboard app,string dir){
            var camera=app.windowsCamera;
            void Await(WindowsCamera.Status state,bool active){
                if(!SpinWait.SpinUntil(()=>camera.Active==active && camera.Current==state,3000))
                    throw new Exception("Camera expected "+state+", got "+camera.Current+" "+camera.Error.ToString("X8"));
            }
            void Frame(){
                if(!vl_test_frame())throw new Exception("Test video bus unavailable");
            }
            if(!SpinWait.SpinUntil(()=>vl_test_preference()!=uint.MaxValue,2000))
                throw new Exception("Cannot reach the test decoder");
            camera.Start(20);
            Await(WindowsCamera.Status.NoVideo,false);
            Frame();camera.Start(30);Await(WindowsCamera.Status.Ready,true);
            app.UpdateView();
            Render(app,Path.Combine(dir,"dashboard-active.png"));
            app.Show();Application.DoEvents();
            app.Controls.OfType<Button>().Single(b=>b.Text=="停止系统相机").PerformClick();
            app.Hide();
            Await(WindowsCamera.Status.Off,false);
            Frame();camera.Start(20);Await(WindowsCamera.Status.Ready,true);
            if(!app.SaveTarget(Application.ExecutablePath))throw new Exception("Target rejected");
            Await(WindowsCamera.Status.Restricted,false);
            Frame();camera.Start(20);Await(WindowsCamera.Status.Restricted,false);
            if(!app.SaveTarget(""))throw new Exception("Target could not be cleared");
            Frame();camera.Start(30);Await(WindowsCamera.Status.Ready,true);
            app.media.ClearVideo();Frame();
            Await(WindowsCamera.Status.Cut,false);
            Frame();camera.Start(20);Await(WindowsCamera.Status.Ready,true);
            Await(WindowsCamera.Status.NoVideo,false);
            Frame();
            if(camera.Active)throw new Exception("Sharing restarted without a click");
            camera.Start(20);Await(WindowsCamera.Status.Ready,true);
            app.Panic();
            if(!SpinWait.SpinUntil(()=>!camera.Active,3000) || !app.IsLocked)
                throw new Exception("Emergency cut failed to stop the camera");
            Console.WriteLine("Isolated system camera start, stop, restriction, disconnect, expiry and emergency cut passed");
        }
        static void Render(Form f,string path) {
            f.ShowInTaskbar=false;
            f.Opacity=0;f.StartPosition=FormStartPosition.Manual;f.Location=new Point(-15000,-15000);
            f.Show();Application.DoEvents();
            foreach(Control c in f.Controls) { var handle=c.Handle; c.CreateControl(); }
            using(var bmp=new Bitmap(f.Width,f.Height)) {
                f.DrawToBitmap(bmp,new Rectangle(Point.Empty,f.Size));
                bmp.Save(path,System.Drawing.Imaging.ImageFormat.Png);
                f.Hide();
            }
        }
        [STAThread] static void Main(string[] args) {
            try {
                Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
                var home=Path.Combine(args[0],"temp-pair-"+Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(home);
                // The production DLL has no such entry point and cannot pass this guard.
                if(vl_test_preference()!=uint.MaxValue)throw new Exception("Expected isolated test core");
                var port=new TcpListener(IPAddress.Loopback,0);
                port.Start();
                var prefs=new Preferences(home);
                prefs.Put("port",((IPEndPoint)port.LocalEndpoint).Port);
                prefs.Put("device","off");
                port.Stop();
                string pin;
                const uint nv12=0x3231564e;
                using(var app=new Dashboard(home,true)){
                    if(app.host==null)throw new Exception("Port is in use");
                    pin=app.pair.Pin;
                    app.UpdateView();
                    Render(app,Path.Combine(args[0],"dashboard.png"));
                    using(var system=new WindowsCameraWindow(app.windowsCamera)){
                        Render(system,Path.Combine(args[0],"system-camera.png"));
                        if(app.windowsCamera.Active)throw new Exception("System camera unexpectedly started");
                    }
                    using(var dlg=new OptionsWindow(app)){
                        var format=dlg.Controls.OfType<ComboBox>().Single(c=>c.Items.Contains("NV12"));
                        if(format.SelectedIndex!=0 || !format.Items.Contains("NV21"))
                            throw new Exception("Automatic format or NV21 missing");
                        format.SelectedItem="NV12";
                        Render(dlg,Path.Combine(args[0],"options.png"));
                        dlg.Show();Application.DoEvents();
                        dlg.Controls.OfType<Button>().Single(b=>b.Text=="保存设置").PerformClick();
                        if(app.prefs.CameraFormat!=nv12 || vl_test_preference()!=nv12)
                            throw new Exception("Camera preference not published");
                    }
                    using(var dlg=new CameraSetup(app,""))Render(dlg,Path.Combine(args[0],"camera.png"));
                    CheckCamera(app,args[0]);
                    if(!app.SaveTarget(Application.ExecutablePath))throw new Exception("Could not set camera target");
                    using(var dlg=new PairWindow(app))Render(dlg,Path.Combine(args[0],"pair.png"));
                    app.Panic();
                    app.UpdateView();
                    Render(app,Path.Combine(args[0],"locked.png"));
                }
                using(var app=new Dashboard(home,true)){
                    using(var dlg=new OptionsWindow(app)){
                        var format=dlg.Controls.OfType<ComboBox>().Single(c=>c.Items.Contains("NV12"));
                        if(format.Text!="NV12" || app.prefs.CameraFormat!=nv12 ||
                           !SpinWait.SpinUntil(()=>vl_test_preference()==nv12,1500))
                            throw new Exception("Camera format lost on restart");
                    }
                    if(app.prefs.Text("target")!=Application.ExecutablePath)throw new Exception("Camera target lost on restart");
                    if(app.pair.Pin!=pin || !app.IsLocked || !app.host.Locked)
                        throw new Exception("Pin or lock lost");
                    app.Revoke();
                    if(app.pair.Pin==pin)throw new Exception("Old pairing survived revocation");
                    app.pair.Revoke();
                }
                Console.WriteLine("Windows settings, NV12 preference, persistent pairing, lock on restart and revocation passed");
            }catch(Exception ex){Console.WriteLine(ex);Environment.ExitCode=1;}
        }
    }
}
