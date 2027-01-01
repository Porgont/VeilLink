using System;
using System.Drawing;
using System.Threading.Tasks;
using static VeilLink.PaintKit;

namespace VeilLink {
    internal sealed partial class Dashboard {
        OutputModeButton directMic,systemMic;
        ActionButton micOutput;
        string micMode;
        bool directMicReady, systemMicReady, installingMic;

        void BuildMicControls(){
            directMic=new OutputModeButton(sc,"普通麦克风","适合 DirectShow 应用","只需注册，无需安装驱动",
                "VeilLink Microphone",()=>ChooseMic(Native.DirectId)){Bounds=R(516,240,203,78)};
            systemMic=new OutputModeButton(sc,"系统麦克风","玩游戏或语音通话时选用","显示在 Windows 输入列表",
                "麦克风 (VeilLink)",()=>ChooseMic(Native.SystemMicId)){Bounds=R(729,240,203,78)};
            Controls.Add(directMic);Controls.Add(systemMic);
            micOutput=ButtonAt("",819,386,113,40,Mint,Deep,MicOutputClick,true);
            micButton.AccessibleName="接收端麦克风静音";
        }

        void CheckMicDevices(){
            var devices=Native.Cables();
            directMicReady=devices.ContainsKey(Native.DirectId);
            systemMicReady=devices.ContainsKey(Native.SystemMicId);
        }

        internal bool SetMicOutput(string device){
            device=device=="off"?"":device;
            if(device=="")media.Select("");
            if(!prefs.Put("device",device==""?"off":device)){
                Explain("无法保存麦克风设置，请检查配置目录的写入权限。");
                return false;
            }
            if(device!="")media.Select(device);
            if(device==Native.DirectId || device==Native.SystemMicId){
                micMode=device;
                prefs.Put("micMode",micMode);
            }
            return true;
        }

        void ChooseMic(string mode){
            if(mode==micMode)return;
            if(media.Device!="" && !SetMicOutput("")){UpdateView();return;}
            micMode=mode;
            prefs.Put("micMode",mode);
            UpdateView();
        }

        async void MicOutputClick(){
            if(installingMic)return;
            if(media.Device!=""){
                SetMicOutput("");UpdateView();return;
            }
            if(locked)return;
            CheckMicDevices();
            if(micMode==Native.DirectId){
                if(directMicReady){SetMicOutput(micMode);UpdateView();return;}
                if(Confirm("为当前用户注册普通麦克风？注册后，请点「开启输出」，再在支持 DirectShow 的应用里选择 VeilLink Microphone。")){
                    try{Platform.Camera(true,true);}
                    catch(Exception error){Explain(error.Message);}
                }
                CheckMicDevices();UpdateView();return;
            }
            if(systemMicReady){SetMicOutput(micMode);UpdateView();return;}
            if(!Platform.HasSystemMicSetup){
                Explain("请解压完整的 Windows 版。当前目录缺少系统麦克风安装组件。");
                return;
            }
            if(!Confirm("首次使用需要安装微软签名的 USB/IP 驱动。系统会要求管理员确认，安装期间 USB 设备可能短暂重连。继续安装？"))return;
            installingMic=true;UpdateView();
            try {
                int code=await Task.Run(()=>Platform.SetupSystemMic());
                if(IsDisposed)return;
                CheckMicDevices();
                if(code!=0 && code!=3010)
                    Explain("Windows 未完成驱动安装，错误代码 "+code.ToString("X8")+"。");
                else if(!systemMicReady)
                    Explain("驱动已安装。请重启 Windows，然后在首页开启系统麦克风。");
                else
                    Explain("驱动已安装。请点「开启输出」，再到 Windows「声音 → 输入」选择「麦克风 (VeilLink)」。");
            } catch(System.ComponentModel.Win32Exception error) when(error.NativeErrorCode==1223) {
                // The Windows elevation prompt was cancelled.
            } catch(Exception error) {
                if(!IsDisposed)Explain(error.Message);
            } finally {
                if(!IsDisposed){
                    installingMic=false;
                    if(inSettings){RefreshCables();audioChoice.Enabled=true;}
                    UpdateView();
                }
            }
        }

        bool SystemMicSelected { get {return micMode==Native.SystemMicId;} }

        void UpdateMicControls(){
            directMic.Mark(!SystemMicSelected);
            systemMic.Mark(SystemMicSelected);
            directMic.Enabled=systemMic.Enabled=!installingMic;
            micOutput.Enabled=!installingMic && (!locked || media.Device!="");
            micOutput.Text=installingMic?"正在安装…":media.Device!=""?"停止输出":
                SystemMicSelected?(systemMicReady?"开启输出":"安装驱动"):
                directMicReady?"开启输出":"注册麦克风";
            micOutput.Background=media.Device==""?Mint:DarkRed;
            micOutput.Label=media.Device==""?Deep:Red;
            micButton.Enabled=!locked && media.Device!="";
            micButton.Text=media.Muted?"解除静音":"立即静音";
        }

        void DrawMicrophone(Graphics g){
            Box(g,PaintKit.Panel,496,184,456,312);
            DrawDeviceHeading(g,516,true,"虚拟麦克风");
            bool input=media.Hearing && !locked && !media.Muted;
            bool output=media.Device!="" && input && media.AudioError=="";
            string state=locked?"已锁定":media.Muted?"已静音":media.Device==""?"仅显示电平":
                output?"输出中":media.AudioError!=""?"输出异常":"等待声音";
            DrawBadge(g,932,state,locked || media.AudioError!=""?Red:output?Mint:Muted);
            bool cable=media.Device!="" && media.Device!=Native.DirectId && media.Device!=Native.SystemMicId;
            T(g,cable?"当前输出":SystemMicSelected?"在系统中选择":"在软件中选择",516,326,88,26,13,Dim);
            T(g,cable?"设置中的音频线":SystemMicSelected?systemMic.Device:directMic.Device,610,326,319,26,14,Ink,true);
            string guide=cable?"切换麦克风模式会停止音频线输出。":SystemMicSelected?
                "打开 Windows 设置 → 系统 → 声音 → 输入，选择上面的设备。":
                "在应用的 DirectShow 音频采集设备列表中选择上面的设备。";
            T(g,guide,516,357,416,22,13,Dim);
            Meter(g,393,"L",left);Meter(g,412,"R",right);
            bool ready=SystemMicSelected?systemMicReady:directMicReady;
            string step=media.Device!=""?"请在发送端打开麦克风。":
                ready?"点「开启输出」后，在发送端打开麦克风。":
                SystemMicSelected?"首次使用点「安装驱动」，完成后再点「开启输出」。":"先点「注册麦克风」，完成后再点「开启输出」。";
            string info=input?(media.Rate==48000?"48":"44.1")+" kHz   ·   "+(media.Channels==2?"双声道":"单声道"):"未收到声音";
            T(g,media.AudioError!=""?media.AudioError:input && media.Device!=""?info:step,516,435,416,22,13,media.AudioError==""?Muted:Red);
            string mute=locked?"已锁定，所有音频输出保持静音。":media.Muted?"接收端已静音，点「解除静音」后恢复。":
                media.Device==""?(input?info+"   ·   当前仅显示电平":"输出关闭时不会将声音送入其他应用。"):
                "断开连接时自动静音。"+(hotMute?"  Ctrl + Shift + F11 快速静音":"");
            T(g,mute,516,460,416,22,13,Dim);
        }
    }
}
