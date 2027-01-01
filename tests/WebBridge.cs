using System;
using System.IO;
using System.Threading.Tasks;
using System.Text;
using System.Drawing;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace VeilLink {
    // Never compiled into VeilLink.exe. The parent test supplies a simulated
    // phone over stdin. Only the process-private UiTestCore has these exports.
    static class WebBridgeTest {
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)] static extern uint vl_test_route();
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)] static extern uint vl_test_mic();
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)] static extern uint vl_test_preference();
        static async Task<string> Wait(WebReceiver receiver,string js){
            for(int i=0;i<170;i++){
                if(receiver.IsDisposed)throw new Exception("Receiver closed");
                if(receiver.Browser!=null){
                    var result=await receiver.Browser.ExecuteScriptAsync(js);
                    if(result!="null" && result!="false" && result!="\"\"")return result;
                }
                await Task.Delay(85);
            }
            string error=receiver.Controls.OfType<Label>().FirstOrDefault()?.Text;
            if(receiver.Browser!=null)
                error+=await receiver.Browser.ExecuteScriptAsync("[location.origin,document.getElementById('alert')?.textContent,document.getElementById('title')?.textContent]");
            throw new Exception("Receiver timeout "+error);
        }
        static async Task Run(WebReceiver receiver,Transport host,Media media){
            try{
                await Wait(receiver,"document.body?.classList.contains('native')");
                await receiver.Browser.ExecuteScriptAsync("document.getElementById('create').click()");
                var code=await Wait(receiver,"document.getElementById('outgoing')?.value");
                Console.WriteLine("INV "+code);
                string reply=await Task.Run(()=>Console.ReadLine());
                if(reply==null || !System.Text.RegularExpressions.Regex.IsMatch(reply,@"^VLW1\.R\.[\w-]{1,3500}$"))throw new Exception("Expected test reply");
                await receiver.Browser.ExecuteScriptAsync("document.getElementById('incoming').value='"+reply+"';document.getElementById('import').click()");
                await Wait(receiver,"document.getElementById('check')?.textContent");
                Console.WriteLine("READY");
                var time=System.Diagnostics.Stopwatch.StartNew();
                long last=0;
                int first=0;
                var line=Task.Run(()=>Console.ReadLine());
                while(time.ElapsedMilliseconds<95000){
                    await Task.Delay(100);
                    if(line.IsCompleted){
                        string action=await line;
                        if(action==null || action=="exit")break;
                        if(action=="cut")host.Lock();
                        else if(action=="min")receiver.WindowState=FormWindowState.Minimized;
                        else if(action=="mute")media.Mute(true);
                        else if(action=="unmute")media.Mute(false);
                        else if(action=="system")Native.vl_route(2);
                        else if(action=="normal")Native.vl_route(1);
                        line=Task.Run(()=>Console.ReadLine());
                    }
                    long ms=time.ElapsedMilliseconds;
                    if(ms-last<500)continue;
                    var detail=await receiver.Browser.ExecuteScriptAsync("['alert','stateText','size','fps','detail'].map(x=>document.getElementById(x)?.textContent).concat(document.querySelector('meter').value.toFixed(2))");
                    var peak=vl_test_mic();
                    Console.WriteLine("STAT "+String.Join(" ",ms,media.Width,media.Height,media.Frames,media.Lost,
                        media.Rate,media.Channels,media.PeakLeft,media.PeakRight,vl_test_route(),peak!=0?1:0,host.Connected?1:0,
                        (media.Frames-first)*1000/(ms-last))+" "+detail);
                    last=ms;first=media.Frames;
                }
            }catch(Exception e){
                Console.WriteLine("ERROR "+e);
                Environment.ExitCode=1;
            }finally{receiver.Close();}
        }
        [STAThread] static void Main(string[] args) {
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            Console.OutputEncoding=new UTF8Encoding(false);
            if(vl_test_preference()!=uint.MaxValue)throw new Exception("UiTestCore expected");
            var home=Path.Combine(args[0],"web-check-"+Guid.NewGuid().ToString("N"));
            var probe=new TcpListener(IPAddress.Loopback,0);
            probe.Start();int port=((IPEndPoint)probe.LocalEndpoint).Port;probe.Stop();
            using(var pair=new Pairing(home,port))
            using(var media=new Media())
            using(var host=new Transport(pair,media,IPAddress.Loopback))
            using(var form=new WebReceiver(host,home)){
                media.Select(Native.DirectId);
                form.StartPosition=FormStartPosition.Manual;form.Location=new Point(-15000,-15000);
                form.ShowInTaskbar=false;form.Opacity=0;
                form.Shown+=async(s,e)=>await Run(form,host,media);
                Application.Run(form);
            }
        }
    }
}
