using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace VeilLink {
    // This view only loads the bundled receiver. It neither navigates to the
    // public site nor listens on another LAN port. Only the provisioned page
    // can post bounded media to the same pipeline as a paired Android phone.
    internal sealed class WebReceiver : Form {
        const string Origin="https://receiver.veillink.invalid";
        const string Page=Origin+"/index.html";
        const int VideoBytes=4096*2304*3/2;
        const int AudioSlot=4096,AudioSlots=8;
        readonly Transport host;
        readonly string profile;
        readonly Label loading;
        readonly WebView2 view;
        CoreWebView2SharedBuffer video,audio;
        int session;
        bool closing,navigated,failed;
        internal CoreWebView2 Browser {get{return view.CoreWebView2;}}
        internal WebReceiver(Transport transport,string home) {
            host=transport;
            profile=Path.Combine(home,"WebReceiver");
            Text="VeilLink  ·  网页接收    |    可最小化，关闭会断开";
            Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            StartPosition=FormStartPosition.CenterScreen;
            var area=Screen.PrimaryScreen.WorkingArea;
            ClientSize=new Size(Math.Min(area.Width-36,1080),Math.Min(area.Height-78,802));
            MinimumSize=new Size(375,420);
            BackColor=PaintKit.Base;
            loading=new Label{Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleCenter,
                Text="正在打开网页接收…",ForeColor=PaintKit.Ink,Font=PaintKit.Face(16)};
            view=new WebView2{Dock=DockStyle.Fill,DefaultBackgroundColor=PaintKit.Base,AllowExternalDrop=false};
            Controls.Add(view);Controls.Add(loading);loading.BringToFront();
            Shown+=(s,e)=>StartReceiver();
        }
        async void StartReceiver() {
            try {
                Platform.SetWindowDisplayAffinity(Handle,0x11);
                string folder=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Web");
                if(!File.Exists(Path.Combine(folder,"index.html")))throw new FileNotFoundException();
                var env=await CoreWebView2Environment.CreateAsync(null,profile);
                if(closing)return;
                await view.EnsureCoreWebView2Async(env);
                if(closing)return;
                var core=Browser;
                core.IsMuted=true;
                core.Settings.AreDevToolsEnabled=false;
                core.Settings.AreDefaultContextMenusEnabled=false;
                core.Settings.AreHostObjectsAllowed=false;
                core.Settings.AreBrowserAcceleratorKeysEnabled=false;
                core.Settings.IsStatusBarEnabled=false;
                core.Settings.IsWebMessageEnabled=true;
                core.Settings.IsPasswordAutosaveEnabled=false;
                core.Settings.IsGeneralAutofillEnabled=false;
                core.SetVirtualHostNameToFolderMapping("receiver.veillink.invalid",folder,CoreWebView2HostResourceAccessKind.Deny);
                core.NavigationStarting+=(s,e)=>{
                    if(navigated || e.Uri!=Page)e.Cancel=true;
                    else navigated=true;
                };
                core.FrameNavigationStarting+=(s,e)=>e.Cancel=true;
                core.NewWindowRequested+=(s,e)=>e.Handled=true;
                core.DownloadStarting+=(s,e)=>e.Cancel=true;
                core.PermissionRequested+=(s,e)=>{
                    // No microphone or clipboard reading in the embedded page.
                    // Leave scanner permission prompting to WebView2.
                    e.SavesInProfile=false;
                    if(!e.Uri.StartsWith(Origin+"/",StringComparison.Ordinal) ||
                      (e.PermissionKind!=CoreWebView2PermissionKind.Camera &&
                       e.PermissionKind.ToString().IndexOf("LocalNetwork",StringComparison.Ordinal)<0))
                        e.State=CoreWebView2PermissionState.Deny;
                };
                core.WebMessageReceived+=Message;
                core.ProcessFailed+=(s,e)=>Failure("网页进程已中断，已停止接收。请关闭此窗口再试。");
                core.NavigationCompleted+=(s,e)=>{
                    if(closing)return;
                    if(failed)return;
                    if(!e.IsSuccess || core.Source!=Page){Failure("无法载入接收页，请完整解压新版 Windows 包。");return;}
                    try {
                        video=env.CreateSharedBuffer(VideoBytes);
                        audio=env.CreateSharedBuffer(AudioSlot*AudioSlots);
                        core.PostSharedBufferToScript(video,CoreWebView2SharedBufferAccess.ReadWrite,"\"video\"");
                        core.PostSharedBufferToScript(audio,CoreWebView2SharedBufferAccess.ReadWrite,"\"audio\"");
                        try{
                            var addresses=Pairing.Addresses().Where(ip=>!ip.StartsWith("127.",StringComparison.Ordinal)).Take(12);
                            core.PostWebMessageAsString("network "+string.Join(" ",addresses));
                        }catch(System.Net.NetworkInformation.NetworkInformationException){}
                        loading.Hide();
                    } catch(Exception) { Failure("此 WebView2 版本无法接收音视频。请更新 Microsoft Edge WebView2 运行时。"); }
                };
                core.Navigate(Page);
            }catch(Exception e){
                Failure(e is FileNotFoundException?"缺少网页接收文件。请先完整解压新版 Windows 包。":
                    "无法打开网页接收。请确认 Microsoft Edge WebView2 运行时可用，再重新打开。");
            }
        }
        void Failure(string message){
            if(closing || failed)return;
            failed=true;
            host.EndWeb(this);session=0;
            loading.Text=message;loading.Show();loading.BringToFront();
            view.Enabled=false;
            // Release media after leaving WebView2's event callback.
            if(IsHandleCreated)BeginInvoke(new Action(()=>{if(!closing)ReleaseView();}));
        }
        void ReleaseView(){
            if(!view.IsDisposed)view.Dispose();
            video?.Close();video=null;
            audio?.Close();audio=null;
        }
        static int Number(string value,int low,int high){
            if(!int.TryParse(value,out int n) || n<low || n>high)throw new InvalidDataException();
            return n;
        }
        static bool Fresh(string value,int ms){
            if(!long.TryParse(value,out long stamp))return false;
            var now=DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
            return stamp<=now+100 && stamp>=now-ms;
        }
        void Message(object sender,CoreWebView2WebMessageReceivedEventArgs ev){
            if(closing || failed || ev.Source!=Page || video==null || audio==null)return;
            try {
                var msg=ev.TryGetWebMessageAsString();
                if(msg==null || msg.Length>180)return;
                var a=msg.Split(' ');
                if(a.Length<2)return;
                int id=Number(a[1],1,int.MaxValue);
                if(a[0]=="begin" && a.Length==2){
                    if(session==0 && host.BeginWeb(this))session=id;
                    else Browser.PostWebMessageAsString("error "+id);
                    return;
                }
                if(session!=id)return;
                switch(a[0]){
                    case "end":
                        host.EndWeb(this);session=0;
                        break;
                    case "gap":
                        int mask=Number(a[2],1,3);
                        host.WebData(this,m=>{
                            if((mask&1)!=0)m.ClearVideo(true);
                            if((mask&2)!=0)m.ClearAudio();
                        });
                        break;
                    case "ping":
                        int rtt=Number(a[2],-1,1000000);
                        host.WebData(this,m=>host.RoundTrip=rtt);
                        break;
                    case "video":
                        if(a.Length!=8)throw new InvalidDataException();
                        int format=a[2]=="I420"?0:a[2]=="NV12"?1:a[2]=="RGBA"?2:-1;
                        int w=Number(a[3],16,4096),h=Number(a[4],16,4096),fps=Number(a[5],1,480);
                        int degrees=Number(a[6],0,270);
                        if(format<0 || ((w|h)&1)!=0 || degrees%90!=0 || (format==2 && degrees!=0) ||
                            (format==2?w*h*4:w*h*3/2)>VideoBytes)throw new InvalidDataException();
                        host.WebData(this,m=>{
                            if(Fresh(a[7],250))m.WebFrame(video.Buffer,VideoBytes,format,w,h,fps,degrees);
                            else System.Threading.Interlocked.Increment(ref m.Lost);
                        });
                        Browser.PostWebMessageAsString("v "+id);
                        break;
                    case "audio":
                        if(a.Length!=6)throw new InvalidDataException();
                        int slot=Number(a[2],0,AudioSlots-1),channels=Number(a[3],1,2),len=Number(a[4],2,AudioSlot);
                        if(len!=480*channels*2)throw new InvalidDataException();
                        host.WebData(this,m=>{
                            if(m.Muted || !Fresh(a[5],150))return;
                            var pcm=new byte[len];
                            Marshal.Copy(IntPtr.Add(audio.Buffer,slot*AudioSlot),pcm,0,len);
                            m.Push(new Packet{Type=2,Flags=channels,A=48000,B=channels,Arrival=EnvironmentTick.Now,Bytes=pcm});
                        });
                        Browser.PostWebMessageAsString("a "+id+" "+slot);
                        break;
                    default:throw new InvalidDataException();
                }
            } catch(Exception) {
                Failure("网页接收遇到错误，音视频已停止。请关闭此窗口再试。");
            }
        }
        protected override void Dispose(bool disposing){
            if(disposing && !closing){
                closing=true;host.EndWeb(this);
                ReleaseView();
            }
            base.Dispose(disposing);
        }
    }
}
