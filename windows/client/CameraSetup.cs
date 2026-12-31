using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.IO;
using static VeilLink.PaintKit;

namespace VeilLink {
    // Offer confinement before registration, including when a phone is already sending.
    internal sealed class CameraSetup:ScreenForm {
        readonly Dashboard dashboard;
        readonly ActionButton register,choose;
        string target;
        internal CameraSetup(Dashboard dash,string initial):base("VeilLink   ·   注册相机",478,457) {
            dashboard=dash;
            ShowInTaskbar=false;MinimizeBox=false;StartPosition=FormStartPosition.CenterParent;
            target=initial;
            choose=ButtonAt("选择面捕程序",42,152,394,45,Teal,Mint,()=>{
                string next=Pick(this);
                if(next!=null){target=next;RefreshTarget();}
            },true);
            register=ButtonAt("只允许此程序并注册",42,208,394,46,Mint,Deep,()=>{
                if(!File.Exists(target)){RefreshTarget();Explain("请重新选择可用的面捕程序。");return;}
                Install(target);
            },true);
            ButtonAt("允许所有程序并注册…",24,321,430,44,Soft,Ink,()=>{
                if(Confirm("允许所有支持 DirectShow 的程序读取真人画面？\n\n直播软件若误选此相机，也可能显示你的脸。建议只允许面捕程序。"))
                    Install("");
            });
            var cancel=ButtonAt("取消",24,390,430,44,Soft,Muted,Close);
            CancelButton=cancel;RefreshTarget();
        }
        internal static string Pick(IWin32Window owner) {
            using(var picker=new OpenFileDialog {
                Title="选择实际读取相机的面捕程序",
                Filter="Windows 应用程序 (*.exe)|*.exe",CheckFileExists=true,
                Multiselect=false,RestoreDirectory=true
            }){
                if(picker.ShowDialog(owner)==DialogResult.OK)return Path.GetFullPath(picker.FileName);
            }
            return null;
        }
        void RefreshTarget(){
            bool has=File.Exists(target);
            choose.Text=has?"更换面捕程序":"选择面捕程序";
            register.Enabled=has;
            register.Background=has?Mint:Soft;
            Invalidate();
        }
        void Install(string path){
            if(!dashboard.SaveTarget(path))return;
            try {
                Platform.Camera(true);
                DialogResult=DialogResult.OK;
            }catch(Exception error){Explain(error.Message);}
        }
        internal static void Ask(ScreenForm owner,Dashboard dash,string initial) {
            using(var setup=new CameraSetup(dash,initial)) {
                if(setup.ShowDialog(owner)==DialogResult.OK)
                    MessageBox.Show(owner,"已为当前 Windows 用户注册相机。请重启面捕软件，选择 VeilLink Camera。\n\n开播前先遮挡镜头，检查直播场景只采集模型输出。",
                        "VeilLink",MessageBoxButtons.OK,MessageBoxIcon.Information);
            }
        }
        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            if(choose==null)return;
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            T(g,"谁可以读取相机画面？",24,15,430,37,22,Ink,true);
            T(g,"请先将软件解压到固定目录。相机仅注册到当前用户。",24,53,430,26,13,Muted);
            Box(g,PaintKit.Panel,24,91,430,214);
            T(g,"仅面捕程序",42,104,130,33,16,Ink,true);
            T(g,string.IsNullOrEmpty(target)?"直播推荐":Path.GetFileName(target),171,104,265,33,14,Mint,true,true);
            T(g,"其他程序即使误选了这台相机，也只会收到黑屏。",42,263,399,30,13,Muted);
            T(g,"只有在需要兼容其他应用时，才建议开放读取。",24,364,430,24,12,Gold,false,false,true);
        }
    }
}
