package dev.veillink.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Size;

final class Settings {
    String camera;
    int w,h,fps,mbps,rotation,channels,source;
    boolean video,audio,mirror,ns,aec,retry;
    Settings(Context context) {
        SharedPreferences p=context.getSharedPreferences("settings",0);
        camera=p.getString("camera","");
        w=p.getInt("width",1280); h=p.getInt("height",720);
        fps=p.getInt("fps",30);mbps=p.getInt("mbps",0);
        rotation=p.getInt("rotate",-1);mirror=p.getBoolean("mirror",false);
        video=p.getBoolean("video",true);audio=p.getBoolean("audio",false);
        channels=p.getInt("channels",0);source=p.getInt("source",0);
        ns=p.getBoolean("ns",false);aec=p.getBoolean("aec",false);
        retry=p.getBoolean("retry",true);
    }
    void save(Context c) {
        c.getSharedPreferences("settings",0).edit()
          .putString("camera",camera).putInt("width",w).putInt("height",h)
          .putInt("fps",fps).putInt("mbps",mbps).putInt("rotate",rotation)
          .putBoolean("mirror",mirror).putBoolean("video",video).putBoolean("audio",audio)
          .putInt("channels",channels).putInt("source",source)
          .putBoolean("ns",ns).putBoolean("aec",aec).putBoolean("retry",retry).apply();
    }
    int bitrate() {
        if(mbps>0) return mbps*1000000;
        return (int)Math.max(600000,Math.min(90000000, (long)w*h*fps/7));
    }
    String sizeLabel(){return w+" × "+h;}
    Size size(){return new Size(w,h);}
}
