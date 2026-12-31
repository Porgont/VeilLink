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
