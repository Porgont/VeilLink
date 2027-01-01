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

}
