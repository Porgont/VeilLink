"""Local integration test. Reads only generated video; doesn't access a physical camera."""
import ctypes as c
import subprocess as sp
import time
import sys
import os
import shutil
import winreg
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor

import av
import numpy as np

BIN = Path(sys.argv[1] if len(sys.argv) > 1 else os.environ["VEILLINK_WORK"] + "/bin").resolve()
REG = r"Software\Classes\CLSID\{B354CEB9-E8A3-4266-ACFD-5A572FBC7F64}\InprocServer32"
try:
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG):
        raise SystemExit("Unregister the installed VeilLink filter first. The test will not overwrite it.")
except FileNotFoundError:
    pass
dll = c.WinDLL(str(BIN/"VeilCamera.dll"))
core = c.CDLL(str(BIN/"VeilCore.dll"))
core.vl_target.argtypes = [c.c_wchar_p]
core.vl_video.argtypes = [c.c_char_p, c.c_int, c.c_int64] + [c.c_int] * 5
c.windll.ole32.CoInitializeEx(None,0)


def capture(count, pixel="bgr24", size="640x480"):
    r = sp.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "dshow", "-video_size", size,
                "-framerate", "30", "-pixel_format", pixel, "-i", "video=VeilLink Camera",
                "-frames:v", str(count), "-f", "rawvideo", "-pix_fmt", "bgr24", "pipe:1"],
               capture_output=True, timeout=12)
    assert r.returncode == 0, r.stderr.decode(errors="replace")
    w,h = map(int, size.split("x"))
    return np.frombuffer(r.stdout,np.uint8).reshape(count,h,w,3)


def check():
    stream = sp.check_output(["ffmpeg","-v","error","-f","lavfi","-i","color=red:size=1280x720:rate=30",
                              "-frames:v","30","-c:v","libx264","-tune","zerolatency","-preset","ultrafast",
                              "-g","15","-pix_fmt","yuv420p","-f","h264","pipe:1"])
    parser = av.CodecContext.create("h264","r")
    units = [bytes(u) for u in parser.parse(stream) + parser.parse(None)]
    assert len(units)==30
    assert core.vl_start()==0
    assert not np.any(capture(3))
    print("Unpaired -> black")
    for pix,rotation in (("bgr24",0), ("yuyv422",1), ("nv12",4)):
        core.vl_reset_decoder()
        epoch = core.vl_black()
        with ThreadPoolExecutor(1) as pool:
            job = pool.submit(capture, 30, pix)
            count=0
            for i in range(48):
                data = units[i%30]
                rc = core.vl_video(data,len(data),i*33333,1280,720,30,(8 if i%15==0 else 0)|rotation,epoch)
                assert rc>=0, "Decoder HRESULT " + hex(rc & 0xffffffff)
                count += rc
                time.sleep(.031)
            frames = job.result()
        reds = (frames[:,240,320,2]>190).sum()
        print(pix, "decoder output",count,"red centre",reds,"/ 30")
        assert reds>=25
        assert (frames[-1,240,50,2] < 10) == (rotation==1)
    for program, show in ((sys.executable,False),(shutil.which("ffmpeg"),True)):
        assert core.vl_target(program)==0
        core.vl_reset_decoder()
        with ThreadPoolExecutor(1) as pool:
            job = pool.submit(capture, 10)
            for i in range(25):
                d=units[i]
                assert core.vl_video(d,len(d),i*33333,1280,720,30,8 if i%15==0 else 0,epoch)>=0
                time.sleep(.03)
            data=job.result()
        assert bool(data.max()>100)==show
        print('Process selection: FFmpeg', 'allowed' if show else 'blocked')
    time.sleep(.56)
    assert not np.any(capture(2))
    print("No traffic for 500 ms -> black")
    core.vl_black()
    core.vl_reset_decoder()
    for i,d in enumerate(units):
        core.vl_video(d,len(d),i*33333,1280,720,30,8 if i%15==0 else 0,epoch)
    assert not np.any(capture(2))
    print("Old session rejected after cut")
    core.vl_stop()


if __name__ == "__main__":
    assert dll.DllRegisterServer()==0
    try:
        check()
    finally:
        dll.DllUnregisterServer()
        c.windll.ole32.CoUninitialize()
