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

        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern uint vl_test_route();

        static void CheckCamera(Dashboard app,string dir){
            var camera=app.windowsCamera;
            void Await(WindowsCamera.Status state,bool active,int deadline=3000){
                if(!SpinWait.SpinUntil(()=>camera.Active==active && camera.Current==state,deadline))
                    throw new Exception("Camera expected "+state+", got "+camera.Current+" "+camera.Error.ToString("X8"));
            }
            void Frame(uint route=2){
                if(!vl_test_frame())throw new Exception("Test video bus unavailable");
                if(vl_test_route()!=route)throw new Exception("Camera routes overlap or are inactive");
                app.media.Width=1280;app.media.Height=720;app.media.ConfiguredFps=60;
                app.media.LastVideo=EnvironmentTick.Now;
                app.UpdateView();
            }
            // One synthetic red 64 x 48 H.264 IDR including SPS/PPS. Exercise
            // actual Media + decoder recovery without touching a phone or webcam.
            var idr=Convert.FromBase64String("AAAAAWdCwAraEewEQAAAAwBAAAAPI8SJqAAAAAFozg/IAAABZYiEOhGKAAIY8cAAQPY4AAh5ScnJ111111114A==");
            long timestamp=0;
            void PushKey(int age=0,bool invalid=false){
                app.media.Push(new Packet{Type=1,A=64,B=48,Fps=30,Flags=8,Pts=timestamp+=33333,
                    Arrival=EnvironmentTick.Now-age,Bytes=invalid?new byte[1]:idr});
            }
            void WaitForGap(){
                Await(WindowsCamera.Status.Waiting,true);
                if(!SpinWait.SpinUntil(()=>vl_test_route()==0 && !app.media.Seeing,1000))
                    throw new Exception("Retained old pixels on decoder reset");
                app.UpdateView();
                if(!FindButton("停止系统相机").Enabled)throw new Exception("Cannot stop during decoder reset");
            }
            void Resume(){
                int old=app.media.Frames;
                for(int i=0;i<5 && app.media.Frames==old;i++){
                    PushKey();
                    SpinWait.SpinUntil(()=>app.media.Frames!=old,120);
                }
                Await(WindowsCamera.Status.Ready,true);
                if(app.media.Frames==old || vl_test_route()!=2 || app.media.VideoError!="" || app.media.Width!=64)
                    throw new Exception("Keyframe recovery failed "+app.media.VideoError);
            }
            Button FindButton(string text){return app.Controls.OfType<Button>().Single(b=>b.Text==text);}
            void Click(string text){
                app.Show();Application.DoEvents();app.UpdateView();
                var button=FindButton(text);
                if(!button.Enabled || !button.Visible)throw new Exception("Can't press "+text);
                button.PerformClick();Application.DoEvents();
                if(Application.OpenForms.Count!=1)throw new Exception("Camera opened a separate window");
                app.Hide();
            }
            ComboBox Pick(string name){return app.Controls.OfType<ComboBox>().Single(b=>b.AccessibleName==name);}
            if(!SpinWait.SpinUntil(()=>vl_test_preference()!=uint.MaxValue,2000))
                throw new Exception("Cannot reach the test decoder");
            Frame(1);
            Click("停止普通输出");Frame(0);
            Click("开启普通输出");Frame(1);
            Click("系统相机");
            if(camera.Active || vl_test_route()!=0)throw new Exception("Unexpected share on mode change");
            var size=Pick("系统相机分辨率");var rate=Pick("系统相机帧率");
            if(size.Items.Count<10 || !rate.Items.Contains("120 fps"))throw new Exception("HD modes missing");
            size.SelectedItem="3840 × 2160";
            if(rate.Items.Contains("120 fps") || !rate.Items.Contains("60 fps"))throw new Exception("UHD FPS");
            size.SelectedItem="1280 × 720";rate.SelectedItem="60 fps";
            app.media.ClearVideo();app.UpdateView();
            Render(app,Path.Combine(dir,"dashboard-system.png"));
            camera.Start(new CameraMode(640,480,20));
            Await(WindowsCamera.Status.NoVideo,false);
            Frame();Click("开启系统相机");Await(WindowsCamera.Status.Ready,true);
            app.UpdateView();
            if(size.Enabled || rate.Enabled || camera.Output.Width!=1280 || camera.Output.Rate!=60)
                throw new Exception("Incorrect active output");
            Render(app,Path.Combine(dir,"dashboard-active.png"));
            PushKey(450);WaitForGap();
            Render(app,Path.Combine(dir,"dashboard-waiting.png"));
            Resume();
            PushKey(0,true);WaitForGap();Resume();
            if(app.media.Lost!=2)throw new Exception("Dropped frames not counted");
            PushKey(450);WaitForGap();
            Click("停止系统相机");Await(WindowsCamera.Status.Off,false);
            app.UpdateView();
            if(!size.Enabled || !rate.Enabled)throw new Exception("Format selection stuck");
            size.SelectedItem="跟随手机";rate.SelectedItem="跟随手机";
            Frame();app.media.Width=1080;app.media.Height=1920;
            Click("开启系统相机");Await(WindowsCamera.Status.Ready,true);
            if(camera.Output.Width!=1080 || camera.Output.Height!=1920 || camera.Output.Rate!=60)
                throw new Exception("Portrait follow failed");
            Click("普通模式");
            if(!SpinWait.SpinUntil(()=>!camera.Active,3000))throw new Exception("Mode did not stop");
            Frame(0);Click("开启普通输出");Frame(1);Click("系统相机");
            size.SelectedItem="1920 × 1080";rate.SelectedItem="120 fps";
            Frame();camera.Start(new CameraMode(640,480,20));Await(WindowsCamera.Status.Ready,true);
            if(!app.SaveTarget(Application.ExecutablePath))throw new Exception("Target rejected");
            Await(WindowsCamera.Status.Restricted,false);
            Frame();camera.Start(new CameraMode(640,480,20));Await(WindowsCamera.Status.Restricted,false);
            if(!app.SaveTarget(""))throw new Exception("Target could not be cleared");
            Frame();camera.Start(new CameraMode(640,480,30));Await(WindowsCamera.Status.Ready,true);
            PushKey(450);WaitForGap();
            app.media.ClearVideo();Frame();
            Await(WindowsCamera.Status.Cut,false);
            Frame();camera.Start(new CameraMode(640,480,20));Await(WindowsCamera.Status.Ready,true);
            Await(WindowsCamera.Status.Waiting,true);
            long began=app.media.LastVideo;
            Await(WindowsCamera.Status.TimedOut,false,6500);
            if(EnvironmentTick.Now-began<4900)throw new Exception("Timeout too early");
            Frame();
            Render(app,Path.Combine(dir,"dashboard-timeout.png"));
            if(camera.Active)throw new Exception("Sharing restarted without a click");
            camera.Start(new CameraMode(640,480,20));Await(WindowsCamera.Status.Ready,true);
            PushKey(450);WaitForGap();
            app.Panic();
            if(!SpinWait.SpinUntil(()=>!camera.Active,3000) || !app.IsLocked)
                throw new Exception("Emergency cut failed to stop the camera");
            Console.WriteLine("Isolated system camera start, decoded IDR recovery, stop, restriction, disconnect, 5 s expiry and emergency cut passed");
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
                prefs.Put("cameraMode","normal");
                port.Stop();
                string pin;
                const uint nv12=0x3231564e;
                using(var app=new Dashboard(home,true)){
                    if(app.host==null)throw new Exception("Port is in use");
                    pin=app.pair.Pin;
                    app.UpdateView();
                    Render(app,Path.Combine(args[0],"dashboard.png"));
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
                    if(app.prefs.Text("cameraMode")!="system" || app.windowsCamera.Active ||
                       app.Controls.OfType<ComboBox>().Single(c=>c.AccessibleName=="系统相机分辨率").Text!="1920 × 1080" ||
                       app.Controls.OfType<ComboBox>().Single(c=>c.AccessibleName=="系统相机帧率").Text!="120 fps")
                        throw new Exception("Mode/format changed or shared on restart");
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
