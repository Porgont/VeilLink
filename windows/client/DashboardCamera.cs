using System;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using static VeilLink.PaintKit;

namespace VeilLink {
    // Keep the choice, use case and sharing scope together, even when an
    // error, lock or installation message occupies the status area.
    internal sealed class OutputModeButton : ActionButton {
        readonly float scale;
        readonly string useCase,access;
        internal readonly string Device;
        bool? selected;
        internal OutputModeButton(float scale,string title,string useCase,string access,string device,Action choose)
            :base(title,scale,Soft,Ink,choose){
            this.scale=scale;this.useCase=useCase;this.access=access;Device=device;
            BackColor=PaintKit.Panel;
        }
        int Px(float n){return (int)Math.Round(n*scale);}
        internal void Mark(bool value){
            if(selected==value)return;
            selected=value;
            Background=value?Teal:Soft;
            Label=value?Mint:Ink;
            AccessibleDescription=(value?"已选中。":"")+useCase+"。"+access+"。在软件中选择 "+Device+"。";
            Invalidate();
        }
        protected override void DrawContent(Graphics g,Color ink){
            int pad=Px(12),w=Width-2*pad;
            bool current=selected==true;
            if(current){
                using(var border=PaintKit.Round(new RectangleF(1,1,Width-3,Height-3),Roundness))
                using(var pen=new Pen(Mint,Math.Max(1,scale*1.4f)))g.DrawPath(pen,border);
            }
            var dot=new Rectangle(Width-pad-Px(16),Px(10),Px(15),Px(15));
            using(var pen=new Pen(current?Mint:Muted,Math.Max(1,scale*1.4f)))g.DrawEllipse(pen,dot);
            if(current){
                dot.Inflate(-Px(3.5f),-Px(3.5f));
                using(var brush=new SolidBrush(Mint))g.FillEllipse(brush,dot);
            }
            PaintKit.Text(g,Text,Font,ink,new Rectangle(pad,Px(5),w-Px(21),Px(24)));
            using(var detail=Face(13*scale)){
                PaintKit.Text(g,useCase,detail,Ink,new Rectangle(pad,Px(28),w,Px(20)));
                PaintKit.Text(g,access,detail,Muted,new Rectangle(pad,Px(49),w,Px(20)));
            }
        }
    }

    internal sealed partial class Dashboard {
        static readonly Size[] outputSizes={
            Size.Empty,new Size(640,480),new Size(800,600),new Size(960,540),
            new Size(960,720),new Size(1280,720),new Size(1280,960),new Size(1440,1080),
            new Size(1920,1080),new Size(2560,1440),new Size(3840,2160),
            new Size(480,640),new Size(720,1280),new Size(1080,1920),new Size(1440,2560),new Size(2160,3840)
        };
        static readonly int[] outputRates={0,15,20,24,25,30,48,50,60,90,120};
        OutputModeButton cameraModeButton,systemModeButton;
        ActionButton normalSettings,cameraAction;
        ComboBox outputSize,outputRate;
        WindowsCamera.Component component;
        Process cameraInstaller;
        string installMessage="";
        long lastComponentCheck;
        bool systemMode,normalPaused,changingOptions;

        void LoadCameraRoute(){
            component=sandbox?WindowsCamera.Component.Current:WindowsCamera.Detect();
            string fallback=component!=WindowsCamera.Component.Missing && prefs.Text("target")==""?"system":"normal";
            string mode=prefs.Text("cameraMode",fallback);
            systemMode=mode=="system";
            normalPaused=mode!="normal";
            // Apply the route before lifting the startup restriction or opening a socket.
            if(Native.vl_route(systemMode?2u:normalPaused?0u:1u)<0)
                throw new InvalidOperationException("无法设置相机模式。");
        }
        void BuildCameraControls(){
            cameraModeButton=new OutputModeButton(sc,"普通模式","常规面捕或视频通话时选用","可只让指定程序读取画面",
                "VeilLink Camera",()=>ChooseCamera(false)){Bounds=R(44,240,203,78)};
            systemModeButton=new OutputModeButton(sc,"系统相机","玩 VRChat 建议用系统相机","其他程序也能读取画面",
                "VeilLink (Windows 虚拟摄像头)",()=>ChooseCamera(true)){Bounds=R(257,240,203,78)};
            Controls.Add(cameraModeButton);Controls.Add(systemModeButton);
            normalSettings=ButtonAt("相机设置",44,386,126,40,Teal,Mint,CameraClick,true);
            cameraAction=ButtonAt("",333,386,127,40,Mint,Deep,CameraAction,true);
            outputSize=Choice(44,389,161);
            outputSize.AccessibleName="系统相机分辨率";
            outputSize.MaxDropDownItems=10;
            outputRate=Choice(215,389,108);
            outputRate.AccessibleName="系统相机帧率";
            outputRate.MaxDropDownItems=12;
            string size=prefs.Text("systemSize",component==WindowsCamera.Component.Current?"0x0":"640x480");
            int index=1;
            for(int i=0;i<outputSizes.Length;++i){
                var s=outputSizes[i];
                string key=s.Width+"x"+s.Height;
                if(key==size)index=i;
                outputSize.Items.Add(s.IsEmpty?"跟随输入":s.Width+" × "+s.Height);
            }
            outputSize.SelectedIndex=index;
            RebuildRates(prefs.Number("systemFps",component==WindowsCamera.Component.Current?0:30,0,120));
            outputSize.SelectedIndexChanged+=(s,e)=>{
                if(changingOptions || outputSize.SelectedIndex<0)return;
                var item=outputSizes[outputSize.SelectedIndex];
                prefs.Put("systemSize",item.Width+"x"+item.Height);
                RebuildRates(SelectedRate());
                prefs.Put("systemFps",SelectedRate());
                UpdateView();
            };
            outputRate.SelectedIndexChanged+=(s,e)=>{
                if(changingOptions || outputRate.SelectedIndex<0)return;
                prefs.Put("systemFps",SelectedRate());
                UpdateView();
            };
        }
        int SelectedRate(){return outputRate.SelectedIndex<0?30:outputRates[outputRate.SelectedIndex];}
        CameraMode InputCamera(){
            if(!media.Seeing || locked)return default(CameraMode);
            media.Input(out int w,out int h,out int rate);
            return new CameraMode(w,h,rate);
        }
        CameraMode OutputCamera(CameraMode input){
            var shape=outputSizes[Math.Max(0,outputSize.SelectedIndex)];
            int width=shape.IsEmpty?input.Width:shape.Width;
            int height=shape.IsEmpty?input.Height:shape.Height;
            int rate=SelectedRate();
            if(rate==0)rate=input.Rate;
            var target=new CameraMode(width,height,rate);
            return new CameraMode(width,height,Math.Min(rate,target.MaxRate));
        }
        void RebuildRates(int desired){
            changingOptions=true;
            try{
                int max=OutputCamera(InputCamera()).MaxRate;
                outputRate.Items.Clear();
                foreach(int f in outputRates){
                    if(f>max)break;
                    outputRate.Items.Add(f==0?"跟随输入":f+" fps");
                }
                int index=Array.IndexOf(outputRates,Math.Min(max,desired));
                outputRate.SelectedIndex=index>=0?index:Array.IndexOf(outputRates,30);
            }finally{changingOptions=false;}
        }
        void ChooseCamera(bool system){
            if(system==systemMode)return;
            windowsCamera.Stop();
            // Switching back never immediately exposes the input to an existing
            // DirectShow consumer. The user explicitly enables it again.
            ChangeRoute(system,true);
        }
        void ChangeRoute(bool system,bool paused){
            if(Native.vl_route(system?2u:paused?0u:1u)<0){Panic();return;}
            systemMode=system;normalPaused=paused;
            if(!prefs.Put("cameraMode",system?"system":paused?"paused":"normal")){
                Panic();Explain("无法保存模式，已锁定传输。请检查配置目录。");return;
            }
            UpdateView();
        }
        void StopCamera(){
            windowsCamera.Stop();
            if(!systemMode && !normalPaused)ChangeRoute(false,true);
            else UpdateView();
        }
        bool NeedsInstaller(CameraMode mode){
            if(component==WindowsCamera.Component.Missing)return true;
            return component==WindowsCamera.Component.Legacy && !mode.Legacy;
        }
        void CameraAction(){
            if(windowsCamera.Active){StopCamera();return;}
            if(!systemMode){
                ChangeRoute(false,!normalPaused);
                return;
            }
            if(cameraInstaller!=null || locked)return;
            var input=InputCamera();
            var output=OutputCamera(input);
            if(!sandbox)component=WindowsCamera.Detect();
            if(NeedsInstaller(output)){
                if(sandbox)return;
                if(component==WindowsCamera.Component.Legacy && WindowsCamera.SourceLoaded){
                    Explain("旧组件仍在使用。请从托盘退出 VeilLink，重新打开后先更新组件，再开启相机。");
                    return;
                }
                string verb=component==WindowsCamera.Component.Missing?"安装":"更新";
                if(Confirm(verb+" VeilLink Windows Camera？\n\n需要管理员确认。请先关闭其他使用系统相机的程序。组件位于 Program Files，可从「已安装的应用」卸载。完成后仍需手动开启。")){
                    try{
                        installMessage="";
                        cameraInstaller=WindowsCamera.Install();
                    }catch(Exception e){Explain(e.Message);}
                }
            }else if(input.Width>0 && output.Valid && prefs.Text("target")==""){
                installMessage="";
                windowsCamera.Start(output);
            }
            UpdateView();
        }
        void CheckInstaller(long now){
            if(cameraInstaller!=null && cameraInstaller.HasExited){
                int code=cameraInstaller.ExitCode;
                cameraInstaller.Dispose();cameraInstaller=null;
                component=WindowsCamera.Detect();lastComponentCheck=now;
                installMessage=code==0?"":code==1602?"已取消安装":code==3010?"请重启电脑完成更新":"安装失败，错误码 "+code;
            }else if(!sandbox && cameraInstaller==null && systemMode && !windowsCamera.Active && now-lastComponentCheck>=3000){
                component=WindowsCamera.Detect();lastComponentCheck=now;
            }
        }
        void UpdateCameraView(long now){
            CheckInstaller(now);
            bool active=windowsCamera.Active;
            var input=InputCamera();
            var mode=active?windowsCamera.Output:OutputCamera(input);
            if(!active && (outputRate.Items.Count==outputRates.Length)!=(mode.MaxRate==120)){
                RebuildRates(prefs.Number("systemFps",component==WindowsCamera.Component.Current?0:30,0,120));
                mode=OutputCamera(input);
            }
            cameraModeButton.Mark(!systemMode);
            systemModeButton.Mark(systemMode);
            normalSettings.Visible=!systemMode;
            normalSettings.Text=camInstalled?"相机设置":"注册相机";
            outputSize.Visible=outputRate.Visible=systemMode;
            outputSize.Enabled=outputRate.Enabled=!active && cameraInstaller==null;
            bool install=systemMode && NeedsInstaller(mode);
            bool stopping=active && windowsCamera.Current==WindowsCamera.Status.Stopping;
            bool stop=active || (!systemMode && !normalPaused);
            cameraAction.Enabled=!stopping && (stop || (!locked && cameraInstaller==null &&
                (!systemMode || install || (input.Width>0 && mode.Valid && prefs.Text("target")==""))));
            cameraAction.Text=stopping?"正在停止…":active?"停止系统相机":
                !systemMode?(normalPaused?"开启普通输出":"停止普通输出"):
                cameraInstaller!=null?"正在安装…":install?(component==WindowsCamera.Component.Legacy?"更新组件":"安装组件"):"开启系统相机";
            cameraAction.Background=stop?DarkRed:cameraAction.Enabled?Mint:Soft;
            cameraAction.Label=stop?Red:Deep;
        }
        string CameraStatus(bool video){
            if(locked)return "紧急锁定";
            if(!systemMode){
                if(windowsCamera.Active)return "正在停止";
                return normalPaused?"已停止":!camInstalled?"未注册":video?"正在输出":"已注册";
            }
            if(cameraInstaller!=null)return "正在安装";
            if(prefs.Text("target")!="")return "已限制读取";
            if(!windowsCamera.Active && NeedsInstaller(OutputCamera(InputCamera())))
                return component==WindowsCamera.Component.Legacy?"需更新组件":"未安装";
            switch(windowsCamera.Current){
                case WindowsCamera.Status.Starting:return "正在开启";
                case WindowsCamera.Status.Ready:return "等待读取";
                case WindowsCamera.Status.InUse:return "应用读取中";
                case WindowsCamera.Status.Waiting:return "已开启 · 黑屏";
                case WindowsCamera.Status.Cut:return "共享已停止";
                case WindowsCamera.Status.Busy:return "设备占用";
                case WindowsCamera.Status.Stopping:return "正在停止";
                case WindowsCamera.Status.Unavailable:return "系统不支持";
                case WindowsCamera.Status.Error:return "启动失败";
                default:return !video?"等待视频":"已关闭";
            }
        }
        string CameraHint(CameraMode input,CameraMode output){
            if(locked)return "相机黑屏，解锁后需手动开启系统相机。";
            if(cameraInstaller!=null)return "正在配置 Windows 组件，完成后请手动开启。";
            if(installMessage!="")return installMessage;
            if(prefs.Text("target")!="")return "已限定面捕程序。请使用普通模式，或在设置中解除限制。";
            if(NeedsInstaller(output))return component==WindowsCamera.Component.Legacy?
                "高清档需更新组件。旧组件支持 640 × 480 的 20 或 30 帧。":
                "首次安装需要管理员确认，安装完成后请手动开启。";
            switch(windowsCamera.Current){
                case WindowsCamera.Status.Error:return "错误 0x"+windowsCamera.Error.ToString("X8")+"，请检查相机权限或更换档位。";
                case WindowsCamera.Status.Waiting:return "正在等待视频。要取消自动恢复，请停止系统相机。";
                case WindowsCamera.Status.Cut:return "共享已停止，请手动开启系统相机。";
                case WindowsCamera.Status.Busy:return "其他 VeilLink 窗口正在使用系统相机。";
                case WindowsCamera.Status.Unavailable:return "系统相机需要 Windows 11。";
            }
            if(media.VideoError!="")return media.VideoError;
            if(input.Width==0)return "请先在发送端开始传输画面。";
            string pair="输入 "+input.Summary+"    →    输出 "+output.Summary;
            if(windowsCamera.Active)return pair;
            if(input.Rate>output.MaxRate && SelectedRate()==0)return pair+"  ·  已限帧";
            if(output.Rate>input.Rate)return "实际输入 "+input.Rate+" fps，选更高帧率会重复画面。";
            if(output.Width*output.Height>input.Width*input.Height)return "实际输入 "+input.Size+"，放大不会增加画面细节。";
            if(output.Width*output.Height>1920*1080 || output.Rate>60)
                return "输出 "+output.Summary+"，高负载时请降低分辨率或帧率。";
            return pair;
        }
        void DrawCamera(Graphics g,bool video){
            Box(g,PaintKit.Panel,24,184,456,312);
            DrawDeviceHeading(g,44,false,"虚拟摄像头");
            bool active=windowsCamera.Active;
            var input=InputCamera();
            var output=active?windowsCamera.Output:OutputCamera(input);
            DrawBadge(g,460,CameraStatus(video),locked?Red:active || !systemMode && camInstalled && !normalPaused?Mint:Muted);
            T(g,"在软件中选择",44,326,88,26,13,Dim);
            T(g,(systemMode?systemModeButton:cameraModeButton).Device,138,326,322,26,14,Ink,true);
            if(systemMode){
                T(g,"输出分辨率",44,357,160,22,12,Dim,true);
                T(g,"输出帧率",215,357,107,22,12,Dim,true);
                T(g,active?"停止后可换档":"",322,357,138,22,12,Dim,false,true);
                T(g,CameraHint(input,output),44,435,416,22,13,locked || media.VideoError!=""?Red:Muted);
                T(g,"重连会恢复已开启的共享。直播时请只采集模型。",44,460,416,22,13,Gold);
            }else{
                T(g,"DirectShow",322,326,138,26,12,Dim,false,true);
                string guide=!camInstalled?"首次使用请先注册普通相机。":prefs.Text("target")!=""?
                    "已指定面捕程序，系统相机暂不可用。":"游玩 VRChat 或应用打不开普通相机时，建议使用系统相机。";
                T(g,guide,44,357,416,22,13,Dim);
                string line=locked?"已锁定  ·  黑屏":media.VideoError!=""?media.VideoError:video?
                    "输入 "+input.Summary+"    "+(input.Height>input.Width?"竖屏":"横屏")+"  ·  丢帧 "+media.Lost:
                    "无视频输入  ·  输出黑屏";
                T(g,line,44,435,416,22,13,locked || media.VideoError!=""?Red:Muted);
                string hint=normalPaused?"普通输出已暂停，开启后才会传送画面。":!camInstalled?
                    "直播建议注册时选择「只允许此程序并注册」。":prefs.Text("target")!=""?
                    "已限制读取，其他程序只能收到黑屏。":"其他程序也能读取。直播前可在「相机设置」中指定面捕程序。";
                T(g,hint,44,460,416,22,13,normalPaused || !camInstalled?Dim:prefs.Text("target")!=""?Mint:Gold);
            }
        }
    }
}
