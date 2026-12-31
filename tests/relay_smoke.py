"""Follow android_smoke.py on the same disposable AVD and loopback instance.

Run with the same flags. Uses the AVD rear camera as a test pattern. Requires
the x64 build, FFmpeg, and no installed VeilLink filter. No frames are saved.
"""
import ctypes
import os
from pathlib import Path
import subprocess
import winreg

from android_smoke import tap, state, controls, sh


def select(prefix):
    items=controls()
    label=next(t for t,_ in items if t.startswith(prefix))
    tap(label,items)


def camera_frame():
    return subprocess.check_output([
        "ffmpeg","-nostdin","-v","error","-f","dshow","-pixel_format","bgr24",
        "-video_size","640x480","-framerate","30","-i","video=VeilLink Camera",
        "-frames:v","3","-vf","scale=80:60","-pix_fmt","gray","-f","rawvideo","pipe:1"
    ],timeout=10)


def run():
    assert sh("getprop","ro.kernel.qemu").strip()=="1"
    home=controls()
    assert any(t=="127.0.0.1:47382" for t,_ in home)
    assert any(t=="开始音视频传输" for t,_ in home)
    tap("麦克风",home)
    tap("设置  ›")
    select("镜头")
    select("后置")
    assert any("变焦   1×" in t for t,_ in controls())
    select("分辨率")
    tap("640 × 480")
    tap("完成")
    tap("开始传输画面")
    state("video=480x640 rate=0 ch=0")
    assert max(camera_frame())>32, "No pattern received through DirectShow"
    tap("手机取景")
    tap("关闭取景")
    assert max(camera_frame())>32, "Closing phone viewfinder stopped the virtual camera"
    tap("停止传输")
    state("connected=False")
    assert max(camera_frame())<4, "Stopped video should be black"
    print("Rear camera, no audio, 640x480 portrait, preview close and DirectShow blackout OK")
    tap("设置  ›")
    select("镜头")
    select("前置")
    camera=controls()
    assert any(t.endswith("1280 × 720") for t,_ in camera)
    assert any("变焦   2×" in t for t,_ in camera)
    tap("完成",camera)
    tap("摄像头")
    tap("麦克风")
    tap("开始传输声音")
    state("video=0x0 rate=48000")
    assert all(t!="手机取景" for t,_ in controls())
    assert max(camera_frame())<4, "Audio-only must never publish video"
    tap("停止传输")
    state("connected=False")
    tap("摄像头")
    print("Front profile restored and microphone-only session stayed black")


if __name__=="__main__":
    path=r"Software\Classes\CLSID\{B354CEB9-E8A3-4266-ACFD-5A572FBC7F64}"
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,path):
            raise SystemExit("Existing camera found, skipped.")
    except FileNotFoundError: pass
    cam=ctypes.WinDLL(str(Path(os.environ["VEILLINK_WORK"])/"bin"/"VeilCamera.dll"))
    assert cam.DllRegisterServer()==0
    try:
        run()
    finally:
        assert cam.DllUnregisterServer()==0
