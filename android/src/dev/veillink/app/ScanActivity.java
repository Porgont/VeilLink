package dev.veillink.app;

import android.app.Activity;
import android.content.Intent;
import android.graphics.*;
import android.hardware.Camera;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.*;
import android.widget.*;
import com.google.zxing.*;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;
import java.util.*;

/** QR-only camera. No network connection or recording is made here. */
@SuppressWarnings("deprecation")
public final class ScanActivity extends Activity implements TextureView.SurfaceTextureListener {
    private Camera camera;
    private TextureView texture;
    private TextView hint;
    private long previous;
    private final QRCodeReader reader=new QRCodeReader();
    @Override protected void onCreate(Bundle state){
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        FrameLayout root=new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        texture=new TextureView(this);
        texture.setSurfaceTextureListener(this);
        root.addView(texture);
        root.addView(new View(this) {
            final Paint line=new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas canvas) {
                float side=Math.min(getWidth(),getHeight())*.72f;
                float x=(getWidth()-side)/2,y=(getHeight()-side)/2;
                line.setStyle(Paint.Style.STROKE);line.setStrokeWidth(6);
                line.setColor(0xFF6CE5BC);
                canvas.drawRoundRect(x,y,x+side,y+side,40,40,line);
            }
        });
        hint=new TextView(this);
        hint.setText("扫描电脑上的VeilLink配对码");
        hint.setTextColor(Color.WHITE);hint.setTextSize(17);
        hint.setBackgroundColor(0x98000000);
        hint.setPadding(30,60,30,60);hint.setGravity(Gravity.CENTER);
        root.addView(hint,new FrameLayout.LayoutParams(-1,-2,Gravity.TOP));
        Button cancel=new Button(this);cancel.setText("返回手动连接");
        cancel.setOnClickListener(v->finish());
        FrameLayout.LayoutParams lp=new FrameLayout.LayoutParams(-2,-2,Gravity.BOTTOM|Gravity.CENTER_HORIZONTAL);
        lp.bottomMargin=120;root.addView(cancel,lp);setContentView(root);
    }
    private void start(SurfaceTexture s) {
        if(camera!=null)return;
        try {
            int chosen=0;
            Camera.CameraInfo info=new Camera.CameraInfo();
            for(int i=0;i<Camera.getNumberOfCameras();i++){
                Camera.getCameraInfo(i,info);
                if(info.facing==Camera.CameraInfo.CAMERA_FACING_BACK){chosen=i;break;}
            }
            Camera.getCameraInfo(chosen,info);
            camera=Camera.open(chosen);
            Camera.Parameters p=camera.getParameters();
            Camera.Size sz=Collections.min(p.getSupportedPreviewSizes(),Comparator.comparingInt(z->Math.abs(z.width-1280)+Math.abs(z.height-720)));
            p.setPreviewSize(sz.width,sz.height);p.setPreviewFormat(ImageFormat.NV21);
            if(p.getSupportedFocusModes().contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE))
                p.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
            int degrees=getWindowManager().getDefaultDisplay().getRotation()*90;
            int rotation=info.facing==Camera.CameraInfo.CAMERA_FACING_BACK?
                    (info.orientation-degrees+360)%360:(360-(info.orientation+degrees)%360)%360;
            camera.setParameters(p);camera.setDisplayOrientation(rotation);
            int w=texture.getWidth(),h=texture.getHeight();
            if(w>0 && h>0){
                float ar=(rotation%180==0)?sz.width/(float)sz.height:sz.height/(float)sz.width;
                float scale=ar*h/w;
                Matrix m=new Matrix();
                m.setScale(Math.max(1f,scale),Math.max(1f,1/scale),w/2f,h/2f);texture.setTransform(m);
            }
            camera.setPreviewTexture(s);
            camera.setPreviewCallback((data,c)->read(data,sz.width,sz.height));
            camera.startPreview();
        }catch(Exception error){release();hint.setText("扫码相机不可用，可改用 IP 连接");}
    }
    void read(byte[] data,int w,int h) {
        long now=SystemClock.elapsedRealtime(); if(now-previous<220 || isFinishing() || camera==null)return;
        previous=now;
        try {
            PlanarYUVLuminanceSource y=new PlanarYUVLuminanceSource(data,w,h,0,0,w,h,false);
            Result result=reader.decode(new BinaryBitmap(new HybridBinarizer(y)));
            Peer.parse(result.getText());
            setResult(RESULT_OK,new Intent().putExtra("qr",result.getText()));
            finish();
        }catch(ReaderException unrecognized){}
         catch(IllegalArgumentException invalid){hint.setText("请扫描VeilLink电脑端的配对码");}
        finally{reader.reset();}
    }
    void release(){
        if(camera!=null) {
            try { camera.setPreviewCallback(null);camera.stopPreview(); }catch(RuntimeException ignored){}
            camera.release();camera=null;
        }
    }
    @Override protected void onPause(){release();super.onPause();}
    @Override protected void onResume(){super.onResume();if(texture.isAvailable())start(texture.getSurfaceTexture());}
    @Override public void onSurfaceTextureAvailable(SurfaceTexture s,int w,int h){start(s);}
    @Override public void onSurfaceTextureSizeChanged(SurfaceTexture s,int w,int h){}
    @Override public void onSurfaceTextureUpdated(SurfaceTexture s){}
    @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture s){release();return true;}
}
