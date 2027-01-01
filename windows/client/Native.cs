using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
namespace VeilLink {
    internal static class Native {
        const string Dll = "VeilCore.dll";
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_start();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_black();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_video_gap();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_prefer(uint format);
        [DllImport("VeilCamera.dll", ExactSpelling=true, CallingConvention=CallingConvention.Cdecl)]
        static extern IntPtr vl_camera_format(uint index,out uint code);
        internal static IEnumerable<KeyValuePair<uint,string>> CameraFormats(){
            yield return new KeyValuePair<uint,string>(0,"自动（推荐）");
            for(uint index=0;;++index){
                var name=vl_camera_format(index,out uint code);
                if(name==IntPtr.Zero)yield break;
                if(code==0)continue;
                string label=Marshal.PtrToStringAnsi(name);
                switch(label){
                    case "MJPG":label="MJPEG";break;
                    case "H264":label="H.264";break;
                    case "HEVC":label="HEVC / H.265";break;
                    case "VP80":label="VP8";break;
                    case "VP90":label="VP9";break;
                }
                yield return new KeyValuePair<uint,string>(code,label);
            }
        }
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        internal static extern int vl_target(string allowedProgram);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_route(uint mode);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_reset_decoder();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_stop();
        [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_web_frame(
            IntPtr data,int size,int format,int width,int height,int rate,int degrees,int generation);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_video(
            byte[] bytes,int length,long us,int w,int h,int fps,int flags,int generation);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_qr(
            [MarshalAs(UnmanagedType.LPStr)] string text, byte[] bits,int capacity);
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        internal static extern int vl_system_mic_start();
        [DllImport("VeilCore.dll",CallingConvention=CallingConvention.Cdecl)]
        internal static extern void vl_system_mic_stop();
        [DllImport("VeilCore.dll",CharSet=CharSet.Unicode,CallingConvention=CallingConvention.Cdecl)]
        static extern int vl_cables(StringBuilder names,int size);
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        internal static extern int vl_audio_open(string endpoint,int rate);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_audio_close();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_audio_write(short[] pcm,int samples);
        internal const string DirectId="veillink:microphone";
        internal const string SystemMicId="veillink:system-microphone";
        internal static Dictionary<string,string> Cables() {
            var options=new Dictionary<string,string>();
            if(Platform.Installed(false,true) && Platform.Installed(true,true))
                options[DirectId]="VeilLink Microphone · DirectShow";
            var b=new StringBuilder(32768);
            if(vl_cables(b,b.Capacity)!=0) return options;
            foreach(var line in b.ToString().Split('\n')) {
                var s=line.Split('\t');
                if(s.Length==2) options[s[0]]=s[1];
            }
            return options;
        }
    }
}
