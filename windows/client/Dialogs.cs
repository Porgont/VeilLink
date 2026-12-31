using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Collections.Generic;
using System.Linq;
using System.Windows.Forms;
using System.IO;
using static VeilLink.PaintKit;

namespace VeilLink {
    internal sealed class PairWindow:ScreenForm {
        readonly Dashboard dash;
        readonly ComboBox addresses;
        readonly ActionButton allow,deny;
        readonly Timer timer=new Timer();
        readonly Transport host;
        readonly byte[] bits=new byte[177*177];
        string current="";
        int side;
        bool allowed;
        internal PairWindow(Dashboard owner):base("VeilLink   ·   配对手机",472,609) {
            dash=owner;host=owner.host;
            StartPosition=FormStartPosition.CenterParent;
            ShowInTaskbar=false;MinimizeBox=false;
            addresses=Choice(26,88,315);
            addresses.SelectedIndexChanged+=(s,e)=>ResetCode();
            ButtonAt("刷新地址",352,85,94,37,Soft,Ink,Reload);
            allow=ButtonAt("一致，允许配对",106,332,260,46,Mint,Deep,()=>{
                if(current=="")return;
                allowed=true;host.Decide(current,true);allow.Enabled=deny.Enabled=false;
            },true);
            deny=ButtonAt("拒绝",106,386,260,42,DarkRed,Red,()=>host.Decide(current,false),true);
            allow.Visible=deny.Visible=false;
            ButtonAt("完成",26,540,420,46,Teal,Mint,Close);
            Reload();
            timer.Interval=150;timer.Tick+=(s,e)=>Step();
            Shown+=(s,e)=>{
                Platform.SetWindowDisplayAffinity(Handle,0x11);
                host.PairingPage=true;timer.Start();
            };
            FormClosed+=(s,e)=>{timer.Stop();host.EndPairing();};
        }
        void Reload(){
            string old=addresses.Text;
            addresses.Items.Clear();
            foreach(string ip in Pairing.Addresses())addresses.Items.Add(ip);
            int i=addresses.Items.IndexOf(old);
            if(i<0)i=addresses.Items.IndexOf(dash.prefs.Text("ip"));
            addresses.SelectedIndex=Math.Max(0,i);
        }
        void ResetCode(){
            if(addresses.SelectedIndex<0)return;
            dash.prefs.Put("ip",addresses.Text);
            side=Native.vl_qr(dash.pair.Code(addresses.Text),bits,bits.Length);
            Invalidate();
        }
        internal void Step() {
            if(host.Connected || host.Locked || (allowed && host.PendingCode=="")){Close();return;}
            if(current!=host.PendingCode) {
                current=host.PendingCode;
                allow.Visible=deny.Visible=current!="";
                addresses.Enabled=current=="";
                Invalidate();
            }
        }
        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            if(addresses==null)return;
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            T(g,"配对手机",26,16,400,37,23,Ink,true);
            T(g,"选择手机能访问的电脑地址，USB 共享开启后可刷新。",26,51,428,29,13,Muted);
            Box(g,PaintKit.Panel,26,141,420,332);
            if(current=="") {
                var q=R(109,159,254,254);
                Fill(g,Color.White,q,Px(12));
                if(side>0) {
                    int unit=Math.Max(1,q.Width/(side+8));
                    int x=q.Left+(q.Width-unit*side)/2,y=q.Top+(q.Height-unit*side)/2;
                    g.SmoothingMode=SmoothingMode.None;
                    for(int j=0;j<side;j++)for(int i=0;i<side;i++)
                        if(bits[j*side+i]!=0)g.FillRectangle(Brushes.Black,x+i*unit,y+j*unit,unit,unit);
                }
                T(g,"用 VeilLink 扫码，或在手机输入以下地址",34,424,404,32,14,Muted,false,false,true);
            } else {
                T(g,"核对手机上的配对码",44,177,384,35,20,Ink,true,false,true);
                T(g,host.PendingAddress,44,216,384,28,14,Muted,false,false,true);
                T(g,current,44,252,384,51,32,Mint,true,false,true,true);
            }
            T(g,addresses.Text+"  :  "+dash.pair.Port,27,478,419,34,19,Ink,true,false,true,true);
            T(g,addresses.Text=="127.0.0.1"?"这是回环地址，仅适用于已建立的 USB 调试隧道":"配对码包含访问凭据，请勿对外展示",26,509,420,23,12,Gold,false,false,true);
        }
        protected override void Dispose(bool disposing) {
            if(disposing){timer.Dispose();Array.Clear(bits,0,bits.Length);}
            base.Dispose(disposing);
        }
    }

    internal sealed class OptionsWindow:ScreenForm {
        readonly Dashboard dash;
        readonly ComboBox cable,format;
        readonly List<uint> formatIds=new List<uint>();
        readonly NumericUpDown gain,delay,port;
        List<string> ids;
        string target="";
        readonly ActionButton camera,revoke;
        internal OptionsWindow(Dashboard owner):base("VeilLink   ·   设置",504,733) {
            dash=owner;ShowInTaskbar=false;MinimizeBox=false;StartPosition=FormStartPosition.CenterParent;
            cable=Choice(43,105,313);
            ButtonAt("刷新",365,101,96,40,Soft,Ink,RefreshCables,true);
            gain=Numeric(113,165,81,0,300,dash.media.Gain);
            delay=Numeric(352,165,107,0,500,dash.media.Delay);
            ButtonAt("打开 VB-CABLE 官网",42,255,224,38,Soft,Mint,()=>{
                try{Platform.CablePage();}catch{Explain("请访问 https://vb-audio.com/Cable/");}
            },true);
            ButtonAt("接线说明",278,255,181,38,Soft,Ink,()=>{
                Explain("若已安装 VB-CABLE，选择专用的 CABLE Input。然后在 OBS 或通话应用中选择同一条线的 CABLE Output 作为麦克风。\n\n系统立体声需要两端都配置为双声道。为避免回声和泄露，请关闭监听，勿把它设为默认扬声器，也不要重复添加全局和单场景音源。");
            },true);
            port=Numeric(375,332,86,1024,65535,dash.pair?.Port??Pairing.DefaultPort);
            port.Enabled=!(dash.host?.Connected??false);
            format=Choice(258,371,203);
            format.AccessibleName="虚拟摄像头首选格式";
            format.MaxDropDownItems=10;
            foreach(var item in Native.CameraFormats()){
                formatIds.Add(item.Key);format.Items.Add(item.Value);
            }
            format.SelectedIndex=Math.Max(0,formatIds.IndexOf(dash.prefs.CameraFormat));
            camera=ButtonAt("",42,416,203,40,Soft,Ink,CameraAction,true);
            revoke=ButtonAt("撤销所有配对",257,416,204,40,DarkRed,Red,()=>{
                if(!Confirm("立即锁定并撤销所有手机的配对？\n之后需要使用新配对码。"))return;
                dash.Revoke();Close();
            },true);
            target=dash.prefs.Text("target");
            ButtonAt("指定面捕程序",42,532,203,39,Teal,Mint,()=>{
                string next=CameraSetup.Pick(this);
                if(next!=null){target=next;Invalidate();}
            },true);
            ButtonAt("解除限制",257,532,204,39,Soft,Ink,()=>{
                if(target!="" && Confirm("解除后，其他应用也能从虚拟相机读取真人视频。确认解除？")){
                    target="";Invalidate();
                }
            },true);
            ButtonAt("取消",24,661,132,48,Soft,Ink,Close);
            ButtonAt("保存设置",168,661,312,48,Mint,Deep,Save);
            RefreshCables();CameraLabel();
        }
        void CameraLabel() {
            bool registered=Platform.Installed() || Platform.Installed(true);
            camera.Text=registered?"注销虚拟摄像头":"注册虚拟摄像头";
        }
        void CameraAction(){
            bool register=!(Platform.Installed() || Platform.Installed(true));
            if(register){
                CameraSetup.Ask(this,dash,target);
                target=dash.prefs.Text("target");
            }else if(Confirm("注销 VeilLink Camera？请先关闭使用它的程序。")){
                try{Platform.Camera(false);}
                catch(Exception ex){Explain(ex.Message);}
            }
            CameraLabel();Invalidate();
        }
        void RefreshCables(){
            cable.Items.Clear();
            ids=new List<string>{"off"};
            cable.Items.Add("仅显示电平，不输出声音");
            foreach(var item in Native.Cables()){ids.Add(item.Key);cable.Items.Add(item.Value);}
            int i=ids.IndexOf(dash.media.Device);
            cable.SelectedIndex=i<0?(ids.Count==2 && dash.prefs.Text("device")!="off"?1:0):i;
            Invalidate();
        }
        void Save(){
            if(target.Length>=1024){Explain("程序路径过长，请选择较短的路径。");return;}
            int n=(int)port.Value;
            if((n!=dash.pair.Port || dash.host==null) && !(dash.host?.Connected??false)) {
                int last=dash.pair.Port;
                dash.Start(n);
                if(dash.host==null) {
                    dash.Start(last);
                    Explain("端口无法使用，请换一个端口。");return;
                }
            }
            if(target!=dash.prefs.Text("target") && !dash.SaveTarget(target))return;
            uint selected=formatIds[Math.Max(0,format.SelectedIndex)];
            if(selected!=dash.prefs.CameraFormat){
                if(!dash.prefs.Put("cameraFormat",selected)){Explain("无法保存相机格式，请检查配置目录的写入权限。");return;}
                Native.vl_prefer(selected);
            }
            string dest=ids[Math.Max(0,cable.SelectedIndex)];
            dash.prefs.Put("device",dest);dash.media.Select(dest=="off"?"":dest);
            dash.media.Gain=(int)gain.Value;dash.prefs.Put("gain",gain.Value);
            dash.media.Delay=(int)delay.Value;dash.prefs.Put("delay",delay.Value);
            Close();
        }
        protected override void OnPaint(PaintEventArgs e){
            base.OnPaint(e);if(ids==null)return;
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            T(g,"音频与设备",24,13,335,38,22,Ink,true);
            Box(g,PaintKit.Panel,24,62,456,250);
            T(g,"虚拟音频线",43,70,147,28,15,Ink,true);
            T(g,ids.Count>1?"已检测到音频线":"未检测到 VB-CABLE",186,70,274,28,12,ids.Count>1?Mint:Gold,false,true);
            T(g,"增益 %",43,163,70,30,14,Muted);
            T(g,"延迟 ms",265,163,86,30,14,Muted);
            T(g,"声音比嘴型提前时，可增加延迟。",43,201,419,24,13,Muted);
            T(g,"无音频线时只显示电平，不会改用扬声器。",43,224,419,23,13,Muted);
            Box(g,PaintKit.Panel,24,321,456,153);
            T(g,"本地端口",43,332,109,31,15,Ink,true);
            T(g,dash.host!=null && dash.host.Connected?"停止传输后可改":"修改后请同步更新手机",156,332,205,31,12,Dim);
            T(g,"首选格式",43,370,90,31,15,Ink,true);
            T(g,"重开面捕软件生效",126,370,128,31,12,Dim);
            Box(g,PaintKit.Panel,24,485,456,105);
            T(g,"相机防误播",43,493,128,30,15,Ink,true);
            T(g,target==""?"所有应用可读取":"仅 "+Path.GetFileName(target)+" 可读",176,493,284,30,13,target==""?Gold:Mint,false,true);
            T(g,"已限定时其他程序读到黑屏。直播仍应只采集模型输出。",24,604,456,27,13,Gold,false,false,true);
            T(g,"VeilLink 0.1.2    ·    "+(dash.MuteShortcut?"Ctrl + Shift + F11  静音":"静音热键未注册"),24,627,456,24,12,Dim,false,false,true);
        }
    }
}
