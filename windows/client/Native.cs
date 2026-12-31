using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
namespace VeilLink {
    internal static class Native {
        const string Dll = "VeilCore.dll";
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_start();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_black();
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        internal static extern int vl_target(string allowedProgram);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_reset_decoder();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_stop();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_video(
            byte[] bytes,int length,long us,int w,int h,int fps,int flags,int generation);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_qr(
            [MarshalAs(UnmanagedType.LPStr)] string text, byte[] bits,int capacity);
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        static extern int vl_cables(StringBuilder names,int size);
        [DllImport(Dll, CharSet=CharSet.Unicode, ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        internal static extern int vl_audio_open(string endpoint,int rate);
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern void vl_audio_close();
        [DllImport(Dll, CallingConvention=CallingConvention.Cdecl)] internal static extern int vl_audio_write(short[] pcm,int samples);
        internal static Dictionary<string,string> Cables() {
            var options=new Dictionary<string,string>();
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
