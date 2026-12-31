package dev.veillink.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Size;

final class Settings {
    String camera;
    int w,h,fps,mbps,rotation,channels,source;
    boolean video,audio,mirror,ns,aec,retry;
    float zoom=1f;
    static volatile int visibleRotation;
    Settings(Context context) {
        SharedPreferences p=context.getSharedPreferences("settings",0);
        camera=p.getString("camera","");
        zoom=p.getFloat("zoom",1f);
        w=p.getInt("width",1280); h=p.getInt("height",720);
        fps=p.getInt("fps",30);mbps=p.getInt("mbps",0);
        rotation=p.getInt("rotate",-1);mirror=p.getBoolean("mirror",false);
        video=p.getBoolean("video",true);audio=p.getBoolean("audio",false);
        channels=p.getInt("channels",0);source=p.getInt("source",0);
        ns=p.getBoolean("ns",false);aec=p.getBoolean("aec",false);
        retry=p.getBoolean("retry",true);
    }
    void select(Context c,CameraCatalog.Lens lens) {
        save(c);
        camera=lens.id;
        SharedPreferences p=c.getSharedPreferences("settings",0);
        String prefix="lens."+camera+".";
        zoom=p.getFloat(prefix+"zoom",1f);mirror=p.getBoolean(prefix+"mirror",false);
        rotation=p.getInt(prefix+"rotation",-1);
        w=p.getInt(prefix+"width",1280);h=p.getInt(prefix+"height",720);
        fps=p.getInt(prefix+"fps",30);mbps=p.getInt(prefix+"mbps",0);
        lens.normalize(this);
    }
    void save(Context c) {
        String prefix="lens."+camera+".";
        c.getSharedPreferences("settings",0).edit()
          .putFloat(prefix+"zoom",zoom).putBoolean(prefix+"mirror",mirror)
          .putInt(prefix+"rotation",rotation).putInt(prefix+"fps",fps).putInt(prefix+"mbps",mbps)
          .putInt(prefix+"width",w).putInt(prefix+"height",h)
          .putString("camera",camera).putFloat("zoom",zoom).putInt("width",w).putInt("height",h)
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
