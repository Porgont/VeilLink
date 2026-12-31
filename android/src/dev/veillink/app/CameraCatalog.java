package dev.veillink.app;

import android.content.Context;
import android.graphics.Rect;
import android.os.Build;
import android.util.SizeF;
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
        final String id,title,openId,physical;
        final float minZoom,maxZoom;
        final Rect sensorArea;
        final boolean ratioApi;
        final boolean front;
        final int sensor;
        final LinkedHashMap<Size,List<Mode>> modes=new LinkedHashMap<>();
        Lens(String openId,String physical,CameraCharacteristics cs) {
            this.openId=openId;this.physical=physical;
            this.id=physical==null?openId:openId+"/"+physical;
            sensorArea=cs.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE);
            Float digital=cs.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
            Range<Float> range=null;
            if(Build.VERSION.SDK_INT>=30 && physical==null)range=cs.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE);
            ratioApi=range!=null;
            minZoom=ratioApi?Math.max(.01f,range.getLower()):1f;
            maxZoom=ratioApi?range.getUpper():(digital!=null && sensorArea!=null?Math.max(1f,digital):1f);
            Integer facing=cs.get(CameraCharacteristics.LENS_FACING);
            front=facing!=null && facing==CameraCharacteristics.LENS_FACING_FRONT;
            Integer angle=cs.get(CameraCharacteristics.SENSOR_ORIENTATION);
            sensor=angle==null?0:angle;
            String spec="";
            float[] focal=cs.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS);
            SizeF sensorSize=cs.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE);
            if(focal!=null && focal.length>0 && sensorSize!=null && sensorSize.getWidth()>0 && focal[0]>0){
                double fov=Math.toDegrees(2*Math.atan(sensorSize.getWidth()/(2*focal[0])));
                spec=(fov>=95?"超广角  ":"")+Math.round(fov)+"°";
            }
            title=(front?"前置":facing!=null && facing==CameraCharacteristics.LENS_FACING_EXTERNAL?"外接":"后置")+
                "  "+id+(spec.isEmpty()?"":"   ·   "+spec);
        }
        float clampZoom(float z){return Math.max(minZoom,Math.min(maxZoom,z));}
        void applyZoom(CaptureRequest.Builder builder,float zoom) {
            float value=clampZoom(zoom);
            if(ratioApi && Build.VERSION.SDK_INT>=30) {
                builder.set(CaptureRequest.CONTROL_ZOOM_RATIO,value);
            } else if(sensorArea!=null && maxZoom>1) {
                int w=Math.max(2,Math.round(sensorArea.width()/value)&~1);
                int h=Math.max(2,Math.round(sensorArea.height()/value)&~1);
                int x=sensorArea.left+(sensorArea.width()-w)/2;
                int y=sensorArea.top+(sensorArea.height()-h)/2;
                builder.set(CaptureRequest.SCALER_CROP_REGION,new Rect(x,y,x+w,y+h));
            }
        }
        void normalize(Settings s) {
            if(!s.camera.equals(id))s.zoom=1f;
            s.camera=id;s.zoom=clampZoom(s.zoom);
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
            List<String> publicIds=Arrays.asList(manager.getCameraIdList());
            for(String id:publicIds) {
                try {
                    CameraCharacteristics cs=manager.getCameraCharacteristics(id);
                    Lens lens=inspect(id,null,cs);
                    if(lens!=null && !lens.modes.isEmpty())lenses.add(lens);
                    for(String child:cs.getPhysicalCameraIds()) {
                        if(publicIds.contains(child))continue;
                        try {
                            Lens physical=inspect(id,child,manager.getCameraCharacteristics(child));
                            if(physical!=null && !physical.modes.isEmpty())lenses.add(physical);
                        } catch(Exception unavailable){}
                    }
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
    private Lens inspect(String id,String child,CameraCharacteristics cs) {
        Lens lens=new Lens(id,child,cs);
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
            if(child==null && fast.contains(s)) {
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
