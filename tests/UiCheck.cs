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

        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        static extern uint vl_test_mic();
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
            // Real TLS and packet path, using only this test's disposable
            // pairing and loopback socket. No Windows device is registered.
            void CheckConnection(bool paired,bool video){
                using(var client=new TcpClient("127.0.0.1",app.pair.Port)){
                    client.ReceiveTimeout=client.SendTimeout=3000;
                    using(var tls=new System.Net.Security.SslStream(client.GetStream(),false,
                        (s,c,chain,errors)=>c!=null && c.GetRawCertData().SequenceEqual(app.pair.Cert.RawData))){
                        tls.AuthenticateAsClient("VeilLink",null,System.Security.Authentication.SslProtocols.Tls12,false);
                        var hello=new byte[Pairing.TokenSize+5];
                        System.Text.Encoding.ASCII.GetBytes("VL01").CopyTo(hello,0);
                        app.pair.Token.CopyTo(hello,4);
                        if(!paired)hello[4]^=1;
                        hello[hello.Length-1]=(byte)(video?1:2);
                        tls.Write(hello,0,hello.Length);
                        if(tls.ReadByte()!=(paired?0xA1:0xA0))throw new Exception("Unexpected pairing result");
                        if(paired && !video){
                            var media=app.media;
                            media.Select(Native.DirectId);media.Gain=100;media.Delay=0;
                            void Sound(int channels,int rate,uint expected){
                                var data=new byte[24+rate/100*2*channels];
                                data[0]=2;data[1]=data[23]=(byte)channels;
                                BitConverter.GetBytes(IPAddress.HostToNetworkOrder(data.Length-24)).CopyTo(data,4);
                                BitConverter.GetBytes(IPAddress.HostToNetworkOrder(timestamp+=10000)).CopyTo(data,8);
                                BitConverter.GetBytes(IPAddress.HostToNetworkOrder(rate)).CopyTo(data,16);
                                for(int i=24;i<data.Length;i+=2*channels){
                                    data[i]=42;if(channels==2)data[i+2]=89;
                                }
                                tls.Write(data,0,data.Length);
                                if(!SpinWait.SpinUntil(()=>vl_test_mic()==expected,1000))
                                    throw new Exception("Phone audio mismatch "+media.AudioError);
                            }
                            Sound(2,48000,0x0059002A);
                            media.Mute(true);
                            Thread.Sleep(30);
                            if(vl_test_mic()!=0)throw new Exception("Mute leaked audio");
                            media.Mute(false);
                            Sound(1,44100,0x002A002A);
                            Console.WriteLine("PASS paired TLS audio, stereo + mono, mute and resume");
                        }
                        if(!paired || !video){
                            if(camera.Current!=WindowsCamera.Status.Waiting || vl_test_route()!=0)
                                throw new Exception("Output resumed without paired video");
                            return;
                        }
                        void SendFrame(){
                            var data=new byte[24+idr.Length];
                            data[0]=1;data[1]=8;data[3]=30;
                            BitConverter.GetBytes(IPAddress.HostToNetworkOrder(idr.Length)).CopyTo(data,4);
                            timestamp+=33333;
                            BitConverter.GetBytes(IPAddress.HostToNetworkOrder(timestamp)).CopyTo(data,8);
                            data[19]=64;data[23]=48;
                            idr.CopyTo(data,24);
                            tls.Write(data,0,data.Length);
                        }
                        void Stream(){
                            for(int i=0;i<6;++i){
                                SendFrame();
                                if(SpinWait.SpinUntil(()=>camera.Current==WindowsCamera.Status.Ready &&
                                    app.media.Seeing && app.media.Width==64 && vl_test_route()==2,120))return;
                            }
                            throw new Exception("Video did not resume after TLS reconnect: "+app.media.VideoError);
                        }
                        Stream();
                        // A video flush must immediately discard the picture.
                        var flush=new byte[24];flush[0]=4;flush[1]=1;
                        tls.Write(flush,0,flush.Length);
                        WaitForGap();Stream();
                    }
                }
            }
            void DisconnectAfter(bool paired,bool video){
                CheckConnection(paired,video);
                if(!SpinWait.SpinUntil(()=>!app.host.Connected,3000))throw new Exception("Phone stayed connected");
                WaitForGap();
                if(camera.Output.Width!=720 || camera.Output.Height!=1280 || camera.Output.Rate!=30)
                    throw new Exception("Device profile changed during reconnect");
            }
            void CheckGuide(bool system){
                var normal=FindButton("普通模式");
                var windows=FindButton("系统相机");
                string a=normal.AccessibleDescription,b=windows.AccessibleDescription;
                if(!a.Contains("常规面捕") || !a.Contains("指定程序") || !a.Contains("VeilLink Camera") ||
                   !b.Contains("玩 VRChat 建议用系统相机") || !b.Contains("其他程序") || !b.Contains("Windows 虚拟摄像头") ||
                   a.StartsWith("已选中")!=!system || b.StartsWith("已选中")!=system ||
                   normal.Bounds.IntersectsWith(windows.Bounds))throw new Exception("Camera mode guidance incorrect");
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
            CheckGuide(false);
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
            CheckGuide(true);
            app.media.ClearVideo(keepSystemDevice:true);app.UpdateView();
            Render(app,Path.Combine(dir,"dashboard-system.png"));
            camera.Start(new CameraMode(640,480,20));
            Await(WindowsCamera.Status.NoVideo,false);
            Frame();Click("开启系统相机");Await(WindowsCamera.Status.Ready,true);
            app.UpdateView();
            if(size.Enabled || rate.Enabled || camera.Output.Width!=1280 || camera.Output.Rate!=60)
                throw new Exception("Incorrect active output");
            Render(app,Path.Combine(dir,"dashboard-active.png"));
            EnterSettings(app);
            if(!camera.Active)throw new Exception("Entering settings interrupted the system camera");
            app.Controls.OfType<Button>().Single(b=>b.Text=="返回首页").PerformClick();
            if(!camera.Active)throw new Exception("Leaving settings interrupted the system camera");
            PushKey(450);WaitForGap();
            Render(app,Path.Combine(dir,"dashboard-waiting.png"));
            Resume();
            PushKey(0,true);WaitForGap();Resume();
            if(app.media.Lost!=2)throw new Exception("Dropped frames not counted");
            PushKey(450);WaitForGap();
            Click("停止系统相机");Await(WindowsCamera.Status.Off,false);
            app.UpdateView();
            if(!size.Enabled || !rate.Enabled)throw new Exception("Format selection stuck");
            size.SelectedItem="跟随输入";rate.SelectedItem="跟随输入";
            Frame();app.media.Width=1080;app.media.Height=1920;
            Click("开启系统相机");Await(WindowsCamera.Status.Ready,true);
            if(camera.Output.Width!=1080 || camera.Output.Height!=1920 || camera.Output.Rate!=60)
                throw new Exception("Portrait follow failed");
            Click("普通模式");CheckGuide(false);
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
            app.media.Cut();Frame();
            Await(WindowsCamera.Status.Cut,false);
            Frame();camera.Start(new CameraMode(720,1280,30));Await(WindowsCamera.Status.Ready,true);
            app.media.Disconnect();WaitForGap();
            if(SpinWait.SpinUntil(()=>!camera.Active || camera.Current!=WindowsCamera.Status.Waiting,5500))
                throw new Exception("Windows camera stopped while waiting for video");
            CheckGuide(true);
            DisconnectAfter(false,true);
            DisconnectAfter(true,false);
            if(app.media.Hearing || vl_test_mic()!=0)throw new Exception("Disconnected mic still running");
            app.media.Select("");
            DisconnectAfter(true,true);
            DisconnectAfter(true,true);
            Render(app,Path.Combine(dir,"dashboard-reconnect.png"));
            Click("停止系统相机");Await(WindowsCamera.Status.Off,false);
            app.media.NewSession();Frame();
            if(camera.Active)throw new Exception("Sharing restarted without a click");
            Console.WriteLine("Mode guidance, black standby over 5 s, unpaired and audio-only input, TLS reconnect, flush and manual stop passed");
            camera.Start(new CameraMode(640,480,20));Await(WindowsCamera.Status.Ready,true);
            PushKey(450);WaitForGap();
            EnterSettings(app);
            app.Controls.OfType<Button>().Single(b=>b.Text.StartsWith("紧急切断")).PerformClick();
            app.Controls.OfType<Button>().Single(b=>b.Text=="返回首页").PerformClick();
            if(!SpinWait.SpinUntil(()=>!camera.Active,3000) || !app.IsLocked)
                throw new Exception("Emergency cut failed to stop the camera");
            Console.WriteLine("Isolated system camera start, decoded IDR recovery, stop, restriction, disconnect and emergency cut passed");
        }
        static void CheckBounds(Form app){
            foreach(Control control in app.Controls){
                if(!control.Visible)continue;
                if(!app.ClientRectangle.Contains(control.Bounds))throw new Exception("Clipped control "+control.Text);
                foreach(Control other in app.Controls){
                    if(control!=other && other.Visible && other.Bounds.IntersectsWith(control.Bounds))
                        throw new Exception("Overlapping "+control.Text+" / "+other.Text);
                }
            }
        }
        static ComboBox EnterSettings(Dashboard app){
            app.Opacity=0;app.ShowInTaskbar=false;
            app.Show();Application.DoEvents();
            app.Controls.OfType<Button>().Single(b=>b.Text=="设置").PerformClick();
            Application.DoEvents();
            if(Application.OpenForms.Count!=1 || !app.Controls.OfType<Button>().Any(b=>b.Visible && b.Text=="返回首页") ||
               !app.Controls.OfType<Button>().Any(b=>b.Visible && (b.Text.Contains("切断") || b.Text.Contains("解锁"))) ||
               app.Controls.OfType<Button>().Any(b=>b.Visible && b.Text=="普通模式"))
                throw new Exception("Settings must replace the home page in the same form");
            CheckBounds(app);
            return app.Controls.OfType<ComboBox>().Single(c=>c.Visible && c.Items.Contains("NV12"));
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
                    app.Show();Application.DoEvents();
                    var normalMic=app.Controls.OfType<Button>().Single(b=>b.Text=="普通麦克风");
                    var systemMic=app.Controls.OfType<Button>().Single(b=>b.Text=="系统麦克风");
                    var primary=app.Controls.OfType<Button>().Single(b=>b.Text=="普通模式");
                    var webButton=app.Controls.OfType<Button>().Single(b=>b.Text=="网页接收");
                    if(app.ClientSize.Width<app.ClientSize.Height*1.45 || primary.Right>normalMic.Left ||
                       primary.Top!=normalMic.Top || !webButton.Enabled)throw new Exception("Landscape dashboard layout");
                    CheckBounds(app);
                    if(!normalMic.AccessibleDescription.Contains("DirectShow") ||
                       !systemMic.AccessibleDescription.Contains("Windows") ||
                       normalMic.Bounds.IntersectsWith(systemMic.Bounds) ||
                       !normalMic.AccessibleDescription.StartsWith("已选中") ||
                       app.media.Device!="")throw new Exception("Incorrect initial microphone mode");
                    // The isolated core does not register devices or attach USB/IP.
                    if(!app.SetMicOutput(Native.DirectId))throw new Exception("Could not save existing mic output");
                    systemMic.PerformClick();
                    if(app.prefs.Text("micMode")!=Native.SystemMicId || app.prefs.Text("device")!="off" ||
                       app.media.Device!="" || !systemMic.AccessibleDescription.StartsWith("已选中"))
                        throw new Exception("Switching microphone modes left the old route active");
                    Render(app,Path.Combine(args[0],"dashboard-system-mic.png"));
                    app.Hide();
                    {
                        var format=EnterSettings(app);
                        if(format.SelectedIndex!=0 || !format.Items.Contains("NV21"))
                            throw new Exception("Automatic format or NV21 missing");
                        format.SelectedItem="NV12";
                        Render(app,Path.Combine(args[0],"options.png"));
                        app.Show();Application.DoEvents();
                        app.Controls.OfType<Button>().Single(b=>b.Text=="保存设置").PerformClick();
                        CheckBounds(app);
                        if(format.Visible || !normalMic.Visible)throw new Exception("Home controls did not return");
                        if(EnterSettings(app)!=format || app.CancelButton==null)
                            throw new Exception("Settings did not reuse controls or bind Escape");
                        app.CancelButton.PerformClick();
                        if(format.Visible || !normalMic.Visible)throw new Exception("Escape failed to return home");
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
                    if(!app.Controls.OfType<Button>().Single(b=>b.Text=="系统麦克风").AccessibleDescription.StartsWith("已选中") ||
                       app.media.Device!="")throw new Exception("Stopped microphone mode did not persist");
                    {
                        var format=EnterSettings(app);
                        if(format.Text!="NV12" || app.prefs.CameraFormat!=nv12 ||
                           !SpinWait.SpinUntil(()=>vl_test_preference()==nv12,1500))
                            throw new Exception("Camera format lost on restart");
                        format.SelectedItem="NV21";
                        app.Controls.OfType<Button>().Single(b=>b.Text=="返回首页").PerformClick();
                        if(format.Visible || app.prefs.CameraFormat!=nv12 || !app.Controls.OfType<Button>().Any(b=>b.Text=="设置" && b.Visible))
                            throw new Exception("Returning from settings should cancel edits");
                        app.Hide();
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
