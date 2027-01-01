using System;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Threading;
using System.IO;
using System.Security.Authentication;

namespace VeilLink {
    internal sealed class Packet {
        internal int Type, Flags, Fps, A, B, Generation;
        internal long Pts;
        internal byte[] Bytes;
        internal long Arrival;
        internal static int U32(byte[] b,int i) {
            return b[i]<<24|b[i+1]<<16|b[i+2]<<8|b[i+3];
        }
        internal static void ReadExact(Stream s, byte[] b) {
            int offset=0;
            while(offset<b.Length) {
                int n=s.Read(b,offset,b.Length-offset);
                if(n<=0) throw new EndOfStreamException();
                offset+=n;
            }
        }
        internal static Packet Read(Stream s, byte[] h) {
            ReadExact(s,h);
            var p=new Packet {
                Type=h[0], Flags=h[1], Fps=h[2]*256+h[3], A=U32(h,16), B=U32(h,20),
                Pts=((long)U32(h,8)<<32)|(uint)U32(h,12)
            };
            int len=U32(h,4);
            if(len<0 || p.Pts<0) throw new InvalidDataException();
            switch(p.Type) {
                case 1:
                    if(p.A<48 || p.B<48 || p.A>4096 || p.B>2304 || ((p.A|p.B)&1)!=0 ||
                       p.Fps<1 || p.Fps>480 || len<4 || len>8388608 || p.Flags>15)
                        throw new InvalidDataException();
                    break;
                case 2:
                    if((p.Flags!=1 && p.Flags!=2) || (p.A!=48000 && p.A!=44100) ||
                       len<2*p.Flags || len>p.A/10*2*p.Flags || len%(2*p.Flags)!=0)
                        throw new InvalidDataException();
                    break;
                case 3: case 4:
                    if(len!=0) throw new InvalidDataException();
                    break;
                default: throw new InvalidDataException();
            }
            p.Bytes=new byte[len];
            ReadExact(s,p.Bytes);
            p.Arrival=EnvironmentTick.Now;
            return p;
        }
    }
    internal static class EnvironmentTick {
        static readonly System.Diagnostics.Stopwatch Watch=System.Diagnostics.Stopwatch.StartNew();
        internal static long Now { get{return Watch.ElapsedMilliseconds;} }
    }
    internal sealed class Transport : IDisposable {
        readonly object gate=new object();
        readonly TcpListener server;
        readonly Pairing pairing;
        readonly Media media;
        readonly SemaphoreSlim slots=new SemaphoreSlim(4);
        volatile bool done;
        TcpClient active;
        object webOwner;
        internal volatile string Peer="";
        internal volatile bool Locked;
        internal volatile bool Online;
        internal volatile bool PairingPage;
        internal volatile string PendingCode="";
        internal volatile string PendingAddress="";
        readonly ManualResetEventSlim decision=new ManualResetEventSlim(false);
        bool approved;
        long lastPairAttempt=-5000;
        internal volatile string Error="";
        internal volatile int RoundTrip=-1;
        internal bool Connected { get{return Peer.Length>0;} }
        internal Transport(Pairing p,Media m,IPAddress address=null) {
            pairing=p;media=m;
            server=new TcpListener(address??IPAddress.Any,p.Port);
            server.ExclusiveAddressUse=true;
            server.Start(5); Online=true;
            new Thread(Listen){IsBackground=true,Name="VeilLink listener"}.Start();
        }
        void Listen() {
            while(!done) {
                try {
                    var c=server.AcceptTcpClient();
                    if(done || Locked || !Pairing.Local(((IPEndPoint)c.Client.RemoteEndPoint).Address) || !slots.Wait(0)) {
                        c.Close();continue;
                    }
                    ThreadPool.QueueUserWorkItem(_=>{try{Serve(c);}finally{slots.Release();}});
                } catch(SocketException){ if(!done) Thread.Sleep(100); }
                  catch(ObjectDisposedException){return;}
            }
        }
        // Manual pairing is only possible while the user has the pairing panel
        // open. Verify this code on both displays before releasing the credential.
        void Pair(SslStream tls,byte[] hello,string ip,Socket peerSocket) {
            string code;
            using(var hash=System.Security.Cryptography.SHA256.Create()) {
                var der=pairing.Cert.RawData;
                var all=new byte[der.Length+24];
                Buffer.BlockCopy(der,0,all,0,der.Length);
                Buffer.BlockCopy(hello,4,all,der.Length,24);
                var digest=hash.ComputeHash(all);
                var hex=BitConverter.ToString(digest,0,6).Replace("-","");
                code=hex.Substring(0,4)+" "+hex.Substring(4,4)+" "+hex.Substring(8,4);
            }
            bool canPair=false;
            lock(gate) {
                var now=EnvironmentTick.Now;
                if(PairingPage && !done && !Locked && active==null && webOwner==null && PendingCode=="" && now-lastPairAttempt>=2000) {
                    lastPairAttempt=now; decision.Reset(); approved=false;
                    PendingAddress=ip; PendingCode=code; canPair=true;
                }
            }
            if(!canPair){tls.WriteByte(0xB2);return;}
            try {
                tls.WriteByte(0xB0);
                bool answered=false;
                long until=EnvironmentTick.Now+60000;
                while(EnvironmentTick.Now<until) {
                    if(decision.Wait(180)){answered=true;break;}
                    if(peerSocket.Poll(0,SelectMode.SelectRead))return;
                }
                bool accepted=false;
                lock(gate) {
                    accepted=answered && approved && !done && !Locked && PairingPage && active==null && webOwner==null && PendingCode==code;
                }
                tls.WriteByte(accepted?(byte)0xB1:(byte)0xB2);
                if(accepted) tls.Write(pairing.Token,0,pairing.Token.Length);
            } finally {
                lock(gate) { PendingCode="";PendingAddress="";approved=false; }
            }
        }
        internal void Decide(string expected,bool yes) {
            lock(gate) {
                if(PendingCode!="" && PendingCode==expected && !decision.IsSet) {
                    approved=yes; decision.Set();
                }
            }
        }
        internal void EndPairing() {
            lock(gate) { PairingPage=false;approved=false;decision.Set(); }
        }
        void Serve(TcpClient c) {
            bool owns=false;
            try {
                c.NoDelay=true; c.ReceiveTimeout=5000; c.SendTimeout=2500;
                var ip=((IPEndPoint)c.Client.RemoteEndPoint).Address.ToString();
                using(var tls=new SslStream(c.GetStream(),false)) {
                    tls.AuthenticateAsServer(pairing.Cert,false,SslProtocols.Tls12,false);
                    var hello=new byte[Pairing.TokenSize+5];
                    Packet.ReadExact(tls,hello);
                    if(hello[0]=='V' && hello[1]=='L' && hello[2]=='P' && hello[3]=='1') {
                        Pair(tls,hello,ip,c.Client);return;
                    }
                    var lanes=hello[hello.Length-1];
                    if(!pairing.Matches(hello) || lanes<1 || lanes>3) {tls.WriteByte(0xA0);return;}
                    lock(gate) {
                        if(!done && !Locked && active==null && webOwner==null) {
                            owns=true; active=c; Peer=ip; Error=""; RoundTrip=-1;
                            media.NewSession();
                        }
                    }
                    tls.WriteByte(owns?(byte)0xA1:(byte)0xA2);
                    if(!owns)return;
                    c.ReceiveTimeout=2700;
                    var header=new byte[24]; var pong=new byte[9];pong[0]=0x33;
                    while(!done) {
                        var p=Packet.Read(tls,header);
                        if(p.Type==3) {
                            Buffer.BlockCopy(header,8,pong,1,8);
                            tls.Write(pong,0,9);
                        }
                        lock(gate) {
                            if(active!=c || Locked || done) break;
                            if(p.Type==3) {RoundTrip=Math.Max(-1,Math.Min(p.A,10000));continue;}
                            if(p.Type==4) {
                                if((p.Flags&1)!=0) media.ClearVideo(keepSystemDevice:true);
                                if((p.Flags&2)!=0) media.ClearAudio();
                                continue;
                            }
                            if((lanes & p.Type)==0) throw new InvalidDataException();
                            media.Push(p);
                        }
                    }
                }
            } catch(Exception e) when (e is IOException || e is AuthenticationException ||
                      e is SocketException || e is ObjectDisposedException || e is InvalidOperationException ||
                      e is InvalidDataException || e is System.Security.Cryptography.CryptographicException) {
                if(owns && !Locked && !done) Error="连接已断开，等待手机";
            } finally {
                lock(gate) {
                    if(active==c) {active=null;Peer="";media.Disconnect();}
                }
                c.Close();
            }
        }
        // Browser sessions cannot take over the Android TLS session or survive
        // a privacy cut. The desktop creates the owner object, never page data.
        internal bool BeginWeb(object owner) {
            lock(gate) {
                if(owner==null || active!=null || webOwner!=null || Locked || done || PairingPage)return false;
                media.NewSession();webOwner=owner;Peer="网页接收  ·  WebRTC";Error="";RoundTrip=-1;
                return true;
            }
        }
        internal void EndWeb(object owner) {
            lock(gate) {
                if(webOwner==null || owner!=webOwner)return;
                webOwner=null;Peer="";RoundTrip=-1;media.Disconnect();
            }
        }
        internal bool WebData(object owner,Action<Media> apply) {
            lock(gate) {
                if(owner==null || owner!=webOwner || Locked || done)return false;
                apply(media);
                return true;
            }
        }
        internal void Lock() {
            TcpClient c;
            lock(gate) {
                Locked=true; c=active; active=null; webOwner=null; Peer=""; Error=""; EndPairing();
                media.Cut();
            }
            if(c!=null)c.Close();
        }
        internal void Unlock(){lock(gate){if(!done)Locked=false;}}
        public void Dispose(){done=true;Online=false;Lock();server.Stop();}
    }
}
