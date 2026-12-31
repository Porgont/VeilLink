"""Run against tests/Headless.cs with the same temporary directory."""
from pathlib import Path
import base64, ssl, socket, struct, sys, time, secrets, hashlib
case=Path(sys.argv[1])
for _ in range(60):
    if (case/"test.code").is_file():
        code=(case/"test.code").read_text().split("|")
        if len(code)==5 and len(code[-1])==32: break
    time.sleep(.1)
else: raise RuntimeError("Missing loopback host pairing data")
_,ip,port,pin,key=code
assert ip=='127.0.0.1'
key=base64.urlsafe_b64decode(key+'==')

def channel():
    tls=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    tls.check_hostname=False
    tls.verify_mode=ssl.CERT_NONE
    c=tls.wrap_socket(socket.create_connection((ip,int(port)),4),server_hostname="VeilLink")
    cert=c.getpeercert(True)
    assert base64.urlsafe_b64encode(hashlib.sha256(cert).digest()).decode().rstrip('=')==pin
    return c,cert

def read(c,n):
    block=b""
    while len(block)<n:
        chunk=c.recv(n-len(block))
        if not chunk: raise EOFError()
        block+=chunk
    return block

def packet(kind,flags,data=b"",a=0,b=0):
    return struct.pack("!BBHIQII",kind,flags,0,len(data),123,a,b)+data

def connect(secret):
    c,_=channel()
    c.sendall(b"VL01"+secret+b"\x03")
    return c,read(c,1)

if __name__=="__main__":
    status=case/(sys.argv[2] if len(sys.argv)>2 else 'status.txt')
    pos=status.stat().st_size
    c,response=connect(bytes(24))
    assert response==b"\xa0"
    c.close()
    c,cert=channel()
    nonce=secrets.token_bytes(24)
    c.sendall(b"VLP1"+nonce+b"\0")
    assert read(c,1)==b"\xb0"
    code=hashlib.sha256(cert+nonce).hexdigest()[:12].upper()
    display=' '.join(code[n:n+4] for n in (0,4,8))
    for trial in range(15):
        if (case/"request").exists() and (case/"request").read_text().strip()==display: break
        time.sleep(.12)
    assert (case/"request").read_text().strip()==display
    (case/"approve").write_text(display)
    assert read(c,25)==b"\xb1"+key
    c.close()
    print("TLS pin, invalid key rejection and manual approval OK")
    c,rc=connect(key)
    assert rc==b"\xa1"
    d,rc=connect(key)
    assert rc==b"\xa2"
    d.close()
    pcm=struct.pack("<hh",6000,-23100)*480
    for i in range(140):
        c.sendall(packet(2,2,pcm,48000,2))
        if i%50==0:
            c.sendall(packet(3,0))
            assert read(c,9)==b"\x33"+struct.pack("!Q",123)
        time.sleep(.01)
    with status.open("rb") as log:
        log.seek(pos)
        assert b"L=6000 R=23100" in log.read()
    print("Second sender rejected, stereo preserved, heartbeat OK")
    c.sendall(packet(2,3,b'X'*24,48000,3))
    try:
        assert c.recv(100)==b""
    except (EOFError,ConnectionError):pass
    c.close()
    time.sleep(.18)
    c,rc=connect(key)
    assert rc==b"\xa1"
    (case/"cut").touch()
    time.sleep(.35)
    try: assert c.recv(100)==b""
    except (EOFError,ConnectionError):pass
    c.close()
    try:
        connect(key)
    except (ssl.SSLError,ConnectionError,EOFError):pass
    else: raise AssertionError("Lock did not block connection")
    (case/"cut").unlink()
    print("Invalid channel count rejected, emergency lock OK")
