package dev.veillink.app;

import android.content.Context;
import android.hardware.camera2.*;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.media.*;
import android.util.Range;
import android.util.Size;
import java.util.*;

final class CameraCatalog {
    static final String AVC=MediaFormat.MIMETYPE_VIDEO_AVC;
    static final class Mode {
        final int fps;
        final Range<Integer> ae;
        final boolean high;
        Mode(int v,Range<Integer> r,boolean h){fps=v;ae=r;high=h;}
        public String toString(){return fps+" fps"+(high?" · 高速":"");}
    }
    static final class Lens {
        final String id,title;
        final boolean front;
        final int sensor;
        final LinkedHashMap<Size,List<Mode>> modes=new LinkedHashMap<>();
        Lens(String id,CameraCharacteristics cs) {
            this.id=id;
            Integer facing=cs.get(CameraCharacteristics.LENS_FACING);
            front=facing!=null && facing==CameraCharacteristics.LENS_FACING_FRONT;
            Integer angle=cs.get(CameraCharacteristics.SENSOR_ORIENTATION);
            sensor=angle==null?0:angle;
            title=(front?"前置":facing!=null && facing==CameraCharacteristics.LENS_FACING_EXTERNAL?"外接":"后置")+"  ·  "+id;
        }
        void normalize(Settings s) {
            s.camera=id;
            Size choice=s.size();
            if(!modes.containsKey(choice)) {
                choice=Collections.min(modes.keySet(),Comparator.comparingLong(z->
                    Math.abs((long)z.getWidth()*z.getHeight()-(long)s.w*s.h)));
                s.w=choice.getWidth();s.h=choice.getHeight();
            }
            int old=s.fps;
            s.fps=Collections.min(modes.get(choice),Comparator.comparingInt(m->Math.abs(old-m.fps))).fps;
        }
        Mode mode(Settings s) {
            List<Mode> list=modes.get(s.size());
            if(list!=null)for(Mode m:list)if(m.fps==s.fps)return m;
            return null;
        }
        public String toString(){return title;}
    }
    final List<Lens> lenses=new ArrayList<>();
    private final List<MediaCodecInfo> encoders=new ArrayList<>();
    CameraCatalog(Context c) {
        try {
            for(MediaCodecInfo i:new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()) {
                if(!i.isEncoder() || i.isAlias())continue;
                try {
                    for(int f:i.getCapabilitiesForType(AVC).colorFormats)
                        if(f==MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface){encoders.add(i);break;}
                }catch(Exception unsupported){}
            }
            encoders.sort(Comparator.comparingInt(i->i.isHardwareAccelerated()?0:1));
            CameraManager manager=c.getSystemService(CameraManager.class);
            for(String id:manager.getCameraIdList()) {
                try {
                    Lens lens=inspect(id,manager.getCameraCharacteristics(id));
                    if(lens!=null && !lens.modes.isEmpty())lenses.add(lens);
                }catch(Exception ignored){}
            }
            lenses.sort(Comparator.comparingInt(l->l.front?0:1));
        } catch(Exception unavailable){}
    }
    Lens pick(String id) {
        for(Lens l:lenses)if(l.id.equals(id))return l;
        return lenses.isEmpty()?null:lenses.get(0);
    }
    MediaCodecInfo encoder(Size s,int fps) {
        for(MediaCodecInfo i:encoders) {
            try {
                MediaCodecInfo.VideoCapabilities cap=i.getCapabilitiesForType(AVC).getVideoCapabilities();
                if(cap.areSizeAndRateSupported(s.getWidth(),s.getHeight(),fps))return i;
            }catch(Exception unsupported){}
        }
        return null;
    }
    private Lens inspect(String id,CameraCharacteristics cs) {
        Lens lens=new Lens(id,cs);
        StreamConfigurationMap map=cs.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
        Range<Integer>[] ranges=cs.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
        if(map==null || ranges==null)return null;
        Size[] sizes=map.getOutputSizes(MediaCodec.class);
        if(sizes==null)return null;
        List<Size> fast=new ArrayList<>();
        try {fast.addAll(Arrays.asList(map.getHighSpeedVideoSizes()));}catch(Exception ignored){}
        Set<Size> both=new LinkedHashSet<>(Arrays.asList(sizes));both.addAll(fast);
        List<Size> sorted=new ArrayList<>(both);
        sorted.sort(Comparator.comparingLong(z->-(long)z.getWidth()*z.getHeight()));
        for(Size s:sorted) {
            int w=s.getWidth(),h=s.getHeight();
            if(w<48 || h<48 || w>4096 || h>2304 || ((w|h)&1)!=0)continue;
            TreeMap<Integer,Mode> modes=new TreeMap<>();
            if(Arrays.asList(sizes).contains(s)) {
                long ns=0;
                try {ns=map.getOutputMinFrameDuration(MediaCodec.class,s);}catch(Exception ignored){}
                int max=ns<=0?480:(int)Math.round(1000000000.0/ns);
                for(Range<Integer> r:ranges) {
                    int fps=r.getUpper();
                    if(fps<1 || fps>max || fps>480 || encoder(s,fps)==null)continue;
                    Mode prev=modes.get(fps);
                    if(prev==null || r.getLower()>prev.ae.getLower())modes.put(fps,new Mode(fps,r,false));
                }
            }
            if(fast.contains(s)) {
                for(Range<Integer> r:map.getHighSpeedVideoFpsRangesFor(s)) {
                    int fps=r.getUpper();
                    if(fps==r.getLower() && fps<=480 && fps>0 && encoder(s,fps)!=null)
                        modes.putIfAbsent(fps,new Mode(fps,r,true));
                }
            }
            if(!modes.isEmpty())lens.modes.put(s,new ArrayList<>(modes.values()));
        }
        return lens;
    }
}
