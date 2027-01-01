using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows.Forms;
using static VeilLink.PaintKit;

namespace VeilLink {
    internal sealed partial class Dashboard {
        bool inSettings;
        Control[] homeControls,settingsControls;
        ComboBox audioChoice,formatChoice;
        readonly List<uint> formatIds=new List<uint>();
        readonly List<string> audioIds=new List<string>();
        NumericUpDown gainChoice,delayChoice,portChoice;
        string pendingTarget="";
        ActionButton cameraRegistration,micRegistration,removeTarget,saveOptions;

        void BuildSettings(){
            homeControls=Controls.Cast<Control>().Where(c=>c!=settings && c!=panic).ToArray();
            saveOptions=ButtonAt("保存设置",702,18,132,38,Mint,Deep,SaveOptions);
            formatChoice=Choice(248,128,212);
            formatChoice.AccessibleName="普通模式首选格式";
            formatChoice.MaxDropDownItems=10;
            foreach(var item in Native.CameraFormats()){
                formatIds.Add(item.Key);formatChoice.Items.Add(item.Value);
            }
            cameraRegistration=ButtonAt("",313,85,147,35,Soft,Ink,ChangeRegistration,true);
            ButtonAt("指定面捕程序",44,234,202,39,Teal,Mint,()=>{
                string next=CameraSetup.Pick(this);
                if(next!=null){pendingTarget=next;removeTarget.Enabled=true;Invalidate();}
            },true);
            removeTarget=ButtonAt("解除限制",258,234,202,39,Soft,Ink,()=>{
                if(pendingTarget!="" && Confirm("解除后，其他应用也能从虚拟相机读取真人视频。确认解除？")){
                    pendingTarget="";removeTarget.Enabled=false;Invalidate();
                }
            },true);
            audioChoice=Choice(516,128,317);
            audioChoice.AccessibleName="麦克风输出设备";
            ButtonAt("刷新",845,126,87,37,Soft,Ink,RefreshCables,true);
            gainChoice=Numeric(608,183,88,0,300,media.Gain);gainChoice.AccessibleName="麦克风增益百分比";
            delayChoice=Numeric(834,183,98,0,500,media.Delay);delayChoice.AccessibleName="麦克风延迟毫秒";
            micRegistration=ButtonAt("注销普通麦克风",516,268,170,38,Soft,Ink,UnregisterMicrophone,true);
            portChoice=Numeric(351,362,109,1024,65535,Pairing.DefaultPort);
            portChoice.AccessibleName="安卓应用本地端口";
            ButtonAt("撤销所有配对",44,437,154,38,DarkRed,Red,()=>{
                if(!Confirm("立即锁定并撤销所有配对？\n之后需要使用新配对码。"))return;
                Revoke();LeaveSettings();
            },true);
            settingsControls=Controls.Cast<Control>().Where(c=>c!=settings && c!=panic && !homeControls.Contains(c)).ToArray();
            foreach(var c in settingsControls)c.Hide();
        }
        void OpenSettings(){
            if(inSettings){LeaveSettings();return;}
            SuspendLayout();
            if(settingsControls==null)BuildSettings();
            pendingTarget=prefs.Text("target");
            formatChoice.SelectedIndex=Math.Max(0,formatIds.IndexOf(prefs.CameraFormat));
            gainChoice.Value=media.Gain;delayChoice.Value=media.Delay;
            portChoice.Value=pair?.Port??Pairing.DefaultPort;
            removeTarget.Enabled=pendingTarget!="";
            RefreshCables();RegistrationLabel();
            audioChoice.Enabled=!installingMic;
            inSettings=true;
            settings.Text="返回首页";
            foreach(var c in homeControls)c.Hide();
            foreach(var c in settingsControls)c.Show();
            CancelButton=settings;
            ResumeLayout();
            UpdateView();
        }
        void LeaveSettings(){
            if(!inSettings)return;
            SuspendLayout();
            inSettings=false;CancelButton=null;
            foreach(var c in settingsControls)c.Hide();
            foreach(var c in homeControls)c.Show();
            settings.Text="设置";
            camInstalled=Platform.Installed();CheckMicDevices();
            ResumeLayout();UpdateView();settings.Focus();
        }
        void RegistrationLabel(){
            cameraRegistration.Text=Platform.Installed() || Platform.Installed(true)?"注销普通相机":"注册普通相机";
        }
        void ChangeRegistration(){
            if(!Platform.Installed() && !Platform.Installed(true)){
                CameraSetup.Ask(this,this,pendingTarget);
                pendingTarget=prefs.Text("target");
                removeTarget.Enabled=pendingTarget!="";
            }else if(Confirm("注销 VeilLink Camera？请先关闭使用它的程序。")){
                try{Platform.Camera(false);}
                catch(Exception ex){Explain(ex.Message);}
            }
            RegistrationLabel();Invalidate();
        }
        void UnregisterMicrophone(){
            if(!Confirm("注销普通麦克风 VeilLink Microphone？请先关闭正在使用它的应用。"))return;
            if(media.Device==Native.DirectId && !SetMicOutput(""))return;
            try{Platform.Camera(false,true);}
            catch(Exception ex){Explain(ex.Message);}
            RefreshCables();
        }
        void RefreshCables(){
            micRegistration.Enabled=!installingMic && (Platform.Installed(false,true) || Platform.Installed(true,true));
            audioChoice.Items.Clear();audioIds.Clear();
            audioIds.Add("off");audioChoice.Items.Add("仅显示电平，不输出声音");
            foreach(var item in Native.Cables()){audioIds.Add(item.Key);audioChoice.Items.Add(item.Value);}
            audioChoice.SelectedIndex=Math.Max(0,audioIds.IndexOf(media.Device));
            Invalidate();
        }
        void SaveOptions(){
            if(pendingTarget.Length>=1024){Explain("程序路径过长，请选择较短的路径。");return;}
            int n=(int)portChoice.Value;
            int last=pair?.Port??Pairing.DefaultPort;
            if(n!=last || host==null) {
                if(host?.Connected==true || web!=null){Explain("正在接收或配对。请先断开或恢复端口设置。");return;}
                Start(n);
                if(host==null){Start(last);Explain("端口无法使用，请换一个端口。");return;}
            }
            if(pendingTarget!=prefs.Text("target") && !SaveTarget(pendingTarget))return;
            uint selected=formatIds[Math.Max(0,formatChoice.SelectedIndex)];
            if(selected!=prefs.CameraFormat){
                if(!prefs.Put("cameraFormat",selected)){Explain("无法保存相机格式，请检查配置目录的写入权限。");return;}
                Native.vl_prefer(selected);
            }
            string dest=audioIds[Math.Max(0,audioChoice.SelectedIndex)];
            if(audioChoice.Enabled && dest!=(media.Device==""?"off":media.Device) && !SetMicOutput(dest))return;
            media.Gain=(int)gainChoice.Value;prefs.Put("gain",gainChoice.Value);
            media.Delay=(int)delayChoice.Value;prefs.Put("delay",delayChoice.Value);
            LeaveSettings();
        }
        void DrawSettings(Graphics g){
            T(g,"/   设置",195,16,145,42,19,Muted,true);
            Box(g,PaintKit.Panel,24,73,456,255);
            T(g,"相机与隐私",44,86,225,32,17,Ink,true);
            T(g,"普通模式首选格式",44,127,199,34,14,Muted);
            Rule(g,180,416,44);
            T(g,"相机防误播",44,191,135,31,15,Ink,true);
            T(g,pendingTarget==""?"所有应用可读取":"仅 "+Path.GetFileName(pendingTarget)+" 可读",183,191,277,31,13,pendingTarget==""?Gold:Mint,false,true);
            T(g,"指定程序后仅普通模式可用，其他程序只能读到黑屏。",44,280,416,30,13,Gold);
            Box(g,PaintKit.Panel,496,73,456,255);
            T(g,"麦克风输出",516,86,170,32,17,Ink,true);
            bool systemReady=audioIds.Contains(Native.SystemMicId);
            T(g,systemReady?"系统麦克风已安装":audioIds.Contains(Native.DirectId)?"普通麦克风已注册":"可在首页安装或注册",676,86,256,32,13,systemReady?Mint:Muted,false,true);
            T(g,"增益 %",516,182,90,34,14,Muted);
            T(g,"延迟 ms",740,182,91,34,14,Muted);
            T(g,"声音比口型提前时，可以增加音频延迟。",516,223,415,27,13,Muted);
            T(g,"在首页切换、注册或安装麦克风。",694,268,238,38,13,Dim,false,true);
            Box(g,PaintKit.Panel,24,344,456,152);
            T(g,"连接与配对",44,357,180,32,17,Ink,true);
            T(g,"本地端口",252,362,86,32,14,Muted,false,true);
            T(g,portChoice.Enabled?"安卓应用配对时填写相同端口。网页配对不需要填写端口。":"传输或配对期间无法修改端口。",44,395,416,28,13,Muted);
            T(g,"撤销后会断开连接并锁定接收。",205,437,255,38,13,Muted,false,true);
            Box(g,PaintKit.Panel,496,344,456,152);
            T(g,"快捷键",516,357,176,32,17,Ink,true);
            T(g,"VeilLink  0.2.1",697,357,235,32,13,Dim,false,true);
            T(g,"紧急切断并锁定",516,395,198,28,14,Muted);
            T(g,hotCut?"Ctrl + Shift + F10":"未注册，请使用下方按钮",721,395,211,28,14,hotCut?Ink:Muted,true,true);
            T(g,"麦克风静音",516,427,198,28,14,Muted);
            T(g,hotMute?"Ctrl + Shift + F11":"未注册，请使用首页按钮",721,427,211,28,14,hotMute?Ink:Muted,true,true);
            T(g,"返回首页会放弃未保存的修改。注册、注销和撤销立即生效。",516,462,416,22,12,Dim);
        }
    }
}
