"""Black-box test of a VeilLink APK on a disposable Android emulator only.

Use an AVD with the emulated camera, microphone passthrough disabled, no external
devices, and a new install of the app. Start Headless.exe <case> on loopback first.
No IP or pairing secret is taken from a production instance.
"""
import argparse
from pathlib import Path
import re
import subprocess as sp
import time
from xml.etree import ElementTree

pkg="dev.veillink.app"
parser=argparse.ArgumentParser()
parser.add_argument("--case",type=Path,required=True)
parser.add_argument("--serial",required=True)
parser.add_argument("--port",default="5037")
parser.add_argument("--qr",action="store_true",help="Emulated lens must show a fresh test QR")
parser.add_argument("--status",default="status.txt")
params=parser.parse_args()
assert re.fullmatch("emulator-[0-9]+",params.serial)
case=params.case
assert (case/"test.code").read_text().startswith("VL1|127.0.0.1|47382|")
cmd=["adb","-P",params.port,"-s",params.serial]


def adb(*args):
    return sp.check_output(cmd+list(args),timeout=20).decode("utf-8",errors="replace")


def sh(*args):
    return adb("shell",*args)


def controls():
    for attempt in range(4):
        data=adb("exec-out","uiautomator","dump","/dev/tty")
        if "<hierarchy" not in data or "</hierarchy>" not in data:
            time.sleep(.3)
            continue
        root=ElementTree.fromstring(data[data.index("<hierarchy"):data.index("</hierarchy>")+12])
        return [(n.get("text") or n.get("content-desc") or "",n.get("bounds")) for n in root.iter("node")]
    raise RuntimeError("The emulator accessibility service could not take a snapshot.")


def tap(label,items=None,occurrence=0):
    if items is None: items=controls()
    matches=[r for t,r in items if t==label]
    assert len(matches)>occurrence, "Missing control "+label
    x,y,x2,y2=map(int,re.findall(r"\d+",matches[occurrence]))
    sh("input","tap",str((x+x2)//2),str((y+y2)//2))
    time.sleep(.38)


def state(contains,timeout=8):
    until=time.monotonic()+timeout
    while time.monotonic()<until:
        lines=(case/params.status).read_text(errors="replace").splitlines()
        if lines and contains in lines[-1]:
            print(lines[-1],flush=True)
            return lines[-1]
        time.sleep(.2)
    raise AssertionError("Missing state "+contains)


def run():
    assert sh("getprop","ro.kernel.qemu").strip()=="1"
    print("Android",sh("getprop","ro.build.version.release").strip(),flush=True)
    adb("reverse","tcp:47382","tcp:47382")
    sh("settings","put","system","accelerometer_rotation","0")
    sh("settings","put","system","user_rotation","0")
    for p in ("android.permission.CAMERA","android.permission.RECORD_AUDIO"):
        sh("pm","grant",pkg,p)
    if int(sh("getprop","ro.build.version.sdk").strip())>=33:
        sh("pm","grant",pkg,"android.permission.POST_NOTIFICATIONS")
    sh("am","start","-W",pkg+"/.MainActivity")
    time.sleep(.65)
    home=controls()
    tap("配对电脑",home)
    if params.qr:
        tap("扫描电脑二维码")
        time.sleep(1.2)
        tap("保存")
    else:
        items=controls()
        tap("192.168.1.10",items)
        sh("input","text","127.0.0.1")
        time.sleep(.65);sh("input","keyevent","BACK");time.sleep(.5)
        tap("请求配对",items)
        prompt=controls()
        code=(case/"request").read_text().strip()
        assert re.fullmatch(r"[0-9A-F]{4}( [0-9A-F]{4}){2}",code)
        assert any(t.endswith(code) for t,_ in prompt)
        (case/"approve").write_text(code)
    time.sleep(1)
    tap("麦克风")  # The label toggles it even when old Android reports the switch as ON/OFF.
    tap("开始音视频传输")
    state("video=720x1280 rate=48000")
    tap("静音")
    state("rate=0 ch=0")
    tap("解除静音")
    state("rate=48000 ch=")
    sh("settings","put","system","user_rotation","1")
    state("video=1280x720 rate=48000")
    current=controls()
    tap("2×",current)
    tap("手机取景")
    time.sleep(.8)
    tap("关闭取景")
    sh("input","keyevent","HOME")
    time.sleep(2.5)
    state("video=1280x720 rate=48000",3)
    sh("am","start","-W",pkg+"/.MainActivity")
    sh("settings","put","system","user_rotation","0")
    state("video=720x1280 rate=48000")
    (case/"cut").touch()
    state("connected=False")
    (case/"cut").unlink()
    state("video=720x1280 rate=0 ch=0",12)
    tap("重新开麦")
    tap("开启")
    state("video=720x1280 rate=48000",12)
    time.sleep(.6)
    tap("停止传输")
    state("connected=False")
    print("PASS pair, video, mic, mute, rotation, zoom, preview, background, cut, reconnect")


if __name__=="__main__":
    run()
