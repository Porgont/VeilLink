from pathlib import Path
import subprocess as sp
import sys, re, time
exe=Path(sys.argv[1]).resolve()
def ff(*args):
    return sp.run(['ffmpeg','-nostdin','-hide_banner',*args],stdin=sp.DEVNULL,
                  stdout=sp.PIPE,stderr=sp.PIPE,creationflags=sp.CREATE_NO_WINDOW,timeout=9)
def listed():
    data=ff('-list_devices','true','-f','dshow','-i','dummy').stderr.decode('utf-8','replace')
    return re.findall(r'"(VeilLink Test[^"\r\n]*)" \(video\)',data)
assert not listed(),'Close the VeilLink test camera before running this test'
def check(rate):
    with sp.Popen([str(exe),str(rate),'20'],stdout=sp.PIPE,stderr=sp.STDOUT,
                  creationflags=sp.CREATE_NO_WINDOW,text=True) as app:
        header=app.stdout.readline().strip()
        print(header,flush=True)
        assert re.search(r'state=[23] HRESULT=00000000',header)
        names=[]
        for _ in range(8):
            names=listed()
            if names:break
            time.sleep(0.2)
        assert len(names)==1,names
        name=names[0]
        print('Device',name)
        options=ff('-list_options','true','-f','dshow','-i','video='+name)
        for line in options.stderr.decode('utf-8','replace').splitlines():
            if 'pixel_format=' in line:print(line.strip())
        result=ff('-v','error','-f','dshow','-video_size','640x480','-i','video='+name,
                  '-frames:v','8','-an','-pix_fmt','yuv420p','-f','rawvideo','pipe:1')
        remain,_=app.communicate(timeout=25)
        print(remain,flush=True)
        if result.returncode:
            raise RuntimeError(result.stderr.decode('utf-8','replace')[:500])
        n=640*480;size=n*3//2
        print('Capture bytes',len(result.stdout))
        assert len(result.stdout)==size*8
        samples=[tuple(result.stdout[i*size+p] for p in (n//2,n+n//8,n+n//4+n//8)) for i in range(8)]
        print('Synthetic values',samples)
        assert sum(all(abs(v-expected)<=3 for v,expected in zip(frame,(81,90,240))) for frame in samples)>=6
        assert app.returncode==0
    assert not listed()
for f in sys.argv[2:] or ['20','30']:
    check(int(f))
print('Windows Camera Frame Server to DirectShow passed. Test camera released.')
