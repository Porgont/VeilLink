using System;
using System.IO;
using System.Net;
using System.Threading;

namespace VeilLink {
    // Only compiled by the test runner. Binds exclusively to localhost.
    static class Headless {
        static void Check(bool ok) {if(!ok) throw new Exception("Audio self-test failed");}
        static void Main(string[] args) {
            byte[] seq={0x80,0x3e,0x30,0xf8,0xff,0x7f,0x00,0x80};
            short[] stereo=new short[8];
            int n=Stereo.Convert(seq,2,100,stereo,out int l,out int r);
            Check(n==4 && l==32767 && r==32768 && stereo[0]==16000 && stereo[1]==-2000);
            Check(stereo[2]==32767 && stereo[3]==-32768);
            n=Stereo.Convert(seq,1,200,stereo,out l,out r);
            Check(n==8 && stereo[0]==32000 && stereo[1]==32000 && stereo[2]==-4000 && stereo[3]==-4000);
            Check(stereo[4]==32767 && stereo[7]==-32768);
            Console.WriteLine("Stereo, mono, gain and clipping OK");
            if(args.Length==0) return;
            string path=args[0];
            using(var pair=new Pairing(path))
            using(var m=new Media())
            using(var host=new Transport(pair,m,IPAddress.Loopback)) {
                File.WriteAllText(Path.Combine(path,"test.code"),pair.Code("127.0.0.1"));
                host.PairingPage=true;
                int t=0;
                while(!File.Exists(Path.Combine(path,"stop"))) {
                    if(File.Exists(Path.Combine(path,"approve"))) {
                        string code=File.ReadAllText(Path.Combine(path,"approve")).Trim();
                        File.Delete(Path.Combine(path,"approve"));
                        host.Decide(code,true);
                    }
                    if(File.Exists(Path.Combine(path,"cut")) && !host.Locked) host.Lock();
                    if(!File.Exists(Path.Combine(path,"cut")) && host.Locked) {host.Unlock();host.PairingPage=true;}
                    if(!string.IsNullOrEmpty(host.PendingCode))
                        File.WriteAllText(Path.Combine(path,"request"),host.PendingCode);
                    if(t++%10==0) {
                        Console.WriteLine("{0} connected={1} video={2}x{3} rate={4} ch={5}/{6} L={7} R={8} frames={9} drop={10} {11}",
                            t, host.Connected,m.Width,m.Height,m.Rate,m.Channels,m.InChannels,m.PeakLeft,m.PeakRight,
                            m.Frames,m.Lost,m.VideoError);
                    }
                    Thread.Sleep(100);
                }
            }
        }
    }
}
