using System;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Collections.Generic;

namespace VeilLink {
    internal sealed class Pairing : IDisposable {
        internal const int DefaultPort=47382;
        internal readonly int Port;
        internal const int TokenSize=24;
        internal readonly X509Certificate2 Cert;
        internal readonly byte[] Token;
        internal readonly string Pin;
        readonly string path;
        internal static string Base64(byte[] b) {
            return Convert.ToBase64String(b).TrimEnd('=').Replace('+','-').Replace('/','_');
        }
        internal Pairing(string directory,int port=DefaultPort) {
            Port=port;
            Directory.CreateDirectory(directory);
            path=Path.Combine(directory,"pair.dat");
            if(File.Exists(path)) {
                try {
                    byte[] raw=ProtectedData.Unprotect(File.ReadAllBytes(path),null,DataProtectionScope.CurrentUser);
                    try {
                        Token=raw.Take(TokenSize).ToArray();
                        Cert=Open(raw.Skip(TokenSize).ToArray());
                        if(Cert.NotAfter<DateTime.Now.AddDays(1) || !Cert.HasPrivateKey) {
                            Cert.Dispose(); Cert=null;
                        }
                    } finally { Array.Clear(raw,0,raw.Length); }
                } catch(CryptographicException) { Cert=null; }
            }
            if(Cert==null) {
                Token=new byte[TokenSize];
                using(var rng=RandomNumberGenerator.Create()) rng.GetBytes(Token);
                using(var rsa=new RSACng(2048)) {
                    var req=new CertificateRequest("CN=VeilLink",rsa,HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1);
                    req.CertificateExtensions.Add(new X509BasicConstraintsExtension(false,false,0,true));
                    req.CertificateExtensions.Add(new X509KeyUsageExtension(
                        X509KeyUsageFlags.DigitalSignature|X509KeyUsageFlags.KeyEncipherment,true));
                    req.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension(
                        new OidCollection{new Oid("1.3.6.1.5.5.7.3.1")},false));
                    using(var cert=req.CreateSelfSigned(DateTimeOffset.UtcNow.AddDays(-1),DateTimeOffset.UtcNow.AddYears(5))) {
                        var pfx=cert.Export(X509ContentType.Pfx,"");
                        var raw=Token.Concat(pfx).ToArray();
                        Cert=Open(pfx);
                        var enc=ProtectedData.Protect(raw,null,DataProtectionScope.CurrentUser);
                        Array.Clear(raw,0,raw.Length);
                        File.WriteAllBytes(path,enc);
                    }
                }
            }
            using(var sha=SHA256.Create()) Pin=Base64(sha.ComputeHash(Cert.RawData));
        }
        static X509Certificate2 Open(byte[] pfx) {
            try { return new X509Certificate2(pfx,"",X509KeyStorageFlags.UserKeySet); }
            finally { Array.Clear(pfx,0,pfx.Length); }
        }
        internal void Revoke() {
            File.Delete(path);
            Array.Clear(Token,0,Token.Length);
        }
        internal string Code(string ip) {return "VL1|"+ip+"|"+Port+"|"+Pin+"|"+Base64(Token);}
        internal bool Matches(byte[] hello) {
            if(hello.Length!=TokenSize+5) return false;
            int different=0;
            for(int i=0;i<TokenSize;i++) different|=hello[4+i]^Token[i];
            return different==0 && hello[0]=='V' && hello[1]=='L' && hello[2]=='0' && hello[3]=='1';
        }
        internal static bool Local(IPAddress address) {
            if(address.AddressFamily!=AddressFamily.InterNetwork) return false;
            byte[] b=address.GetAddressBytes();
            return b[0]==10 || b[0]==127 || (b[0]==192 && b[1]==168) ||
                   (b[0]==172 && b[1]>=16 && b[1]<=31) || (b[0]==169 && b[1]==254);
        }
        internal static List<string> Addresses() {
            var addresses=new List<string>();
            foreach(var nic in NetworkInterface.GetAllNetworkInterfaces()
                    .Where(n=>n.OperationalStatus==OperationalStatus.Up && n.NetworkInterfaceType!=NetworkInterfaceType.Loopback)
                    .OrderBy(n=>n.GetIPProperties().GatewayAddresses.Count==0)) {
                foreach(var entry in nic.GetIPProperties().UnicastAddresses)
                    if(Local(entry.Address)) addresses.Add(entry.Address.ToString());
            }
            addresses.Add("127.0.0.1");
            return addresses.Distinct().ToList();
        }
        public void Dispose() {Cert.Dispose();Array.Clear(Token,0,Token.Length);}
    }
}
