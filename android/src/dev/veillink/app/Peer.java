package dev.veillink.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.*;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Arrays;
import java.util.Locale;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;
import javax.net.ssl.*;

final class Peer {
    static final String TAG="veil-pair-v1";
    final String ip;
    final int port;
    final byte[] pin, key;
    Peer(String ip,int port,byte[] pin,byte[] key) {
        if(!isLocal(ip) || port<1 || port>65535 || pin.length!=32 || key.length!=24)
            throw new IllegalArgumentException("请输入局域网 IPv4 地址和有效端口");
        this.ip=ip;this.port=port;this.pin=pin;this.key=key;
    }
    static boolean isLocal(String ip) {
        if(ip==null || !ip.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}")) return false;
        String[] fields=ip.split("\\.");
        for(String f:fields) if(Integer.parseInt(f)>255 || !Integer.toString(Integer.parseInt(f)).equals(f))return false;
        int a=Integer.parseInt(fields[0]), b=Integer.parseInt(fields[1]);
        return a==10 || a==127 || a==192&&b==168 || a==172&&b>=16&&b<=31 || a==169&&b==254;
    }
    private static String b64(byte[] b) {
        return Base64.encodeToString(b,Base64.NO_WRAP|Base64.NO_PADDING|Base64.URL_SAFE);
    }
    private static byte[] un64(String s) {return Base64.decode(s,Base64.URL_SAFE|Base64.NO_WRAP);}
    static Peer parse(String text) {
        String[] f=text.trim().split("\\|");
        if(f.length!=5 || !f[0].equals("VL1") || text.length()>240) throw new IllegalArgumentException("无效的配对码");
        return new Peer(f[1],Integer.parseInt(f[2]),un64(f[3]),un64(f[4]));
    }
    String address(){return ip+":"+port;}
    private static SharedPreferences prefs(Context c){return c.getSharedPreferences("trust",0);}
    private static synchronized SecretKey secret() throws Exception {
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");store.load(null);
        if(store.containsAlias(TAG))return (SecretKey)store.getKey(TAG,null);
        KeyGenerator g=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(TAG,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256).build());
        return g.generateKey();
    }
    void save(Context c) throws Exception {
        String s="VL1|"+ip+"|"+port+"|"+b64(pin)+"|"+b64(key);
        Cipher enc=Cipher.getInstance("AES/GCM/NoPadding");
        enc.init(Cipher.ENCRYPT_MODE,secret());
        byte[] out=enc.doFinal(s.getBytes(StandardCharsets.UTF_8));
        if(!prefs(c).edit().putString("data",b64(enc.getIV())+"."+b64(out)).commit())
            throw new IOException("本机无法保存配对信息");
    }
    static Peer load(Context c) {
        String s=prefs(c).getString("data",null); if(s==null)return null;
        try {
            String[] bits=s.split("\\.");
            Cipher enc=Cipher.getInstance("AES/GCM/NoPadding");
            enc.init(Cipher.DECRYPT_MODE,secret(),new GCMParameterSpec(128,un64(bits[0])));
            return parse(new String(enc.doFinal(un64(bits[1])),StandardCharsets.UTF_8));
        } catch(Exception error){return null;}
    }
    static void forget(Context c){prefs(c).edit().clear().apply();}

    static final class Denied extends IOException {Denied(String msg){super(msg);}}
    static final class Link implements Closeable {
        final SSLSocket socket;
        final DataOutputStream out;
        final DataInputStream in;
        final byte[] der;
        // An unpinned handshake is used only for first-pair confirmation.
        // No camera data, microphone data or existing token is sent in that mode.
        Link(String ip,int port,byte[] expected) throws Exception {
            if(!isLocal(ip) || port<1 || port>65535)throw new Denied("无效的地址或端口");
            X509TrustManager checker=new X509TrustManager() {
                public X509Certificate[] getAcceptedIssuers(){return new X509Certificate[0];}
                public void checkClientTrusted(X509Certificate[] chain,String type)throws CertificateException{
                    throw new CertificateException("Client certificates not supported");
                }
                public void checkServerTrusted(X509Certificate[] chain,String type)throws CertificateException {
                    if(chain==null || chain.length!=1)throw new CertificateException("Invalid chain");
                    if(expected!=null && !MessageDigest.isEqual(expected,sha(chain[0].getEncoded())))
                        throw new CertificateException("Peer changed");
                }
            };
            SSLContext tls=SSLContext.getInstance("TLS");
            tls.init(null,new TrustManager[]{checker},new SecureRandom());
            socket=(SSLSocket)tls.getSocketFactory().createSocket();
            try {
                socket.setTcpNoDelay(true);
                socket.setSoTimeout(5500);
                socket.connect(new InetSocketAddress(ip,port),3800);
                socket.setEnabledProtocols(new String[]{"TLSv1.2"});
                socket.startHandshake();
                der=socket.getSession().getPeerCertificates()[0].getEncoded();
                if(expected!=null && !MessageDigest.isEqual(expected,sha(der)))throw new Denied("电脑身份已变更，请重新配对");
                in=new DataInputStream(socket.getInputStream());
                out=new DataOutputStream(new BufferedOutputStream(socket.getOutputStream(),32768));
            } catch(Exception e) {close();throw e;}
        }
        public void close(){try{socket.close();}catch(IOException ignored){}}
    }
    static byte[] sha(byte[] bytes) {
        try{return MessageDigest.getInstance("SHA-256").digest(bytes);}
        catch(Exception no){throw new AssertionError(no);}
    }
    Link open(int flags) throws Exception {
        Link l=new Link(ip,port,pin);
        try {
            l.out.writeBytes("VL01");l.out.write(key);l.out.writeByte(flags);l.out.flush();
            int result=l.in.readUnsignedByte();
            if(result!=0xA1)throw new Denied(result==0xA2?"电脑正忙或已锁定":"配对已失效，请重新配对");
            l.socket.setSoTimeout(3600);
            return l;
        } catch(Exception e) {l.close();throw e;}
    }
    interface Code {void show(String code);}
    static Peer request(String ip,int port,java.util.function.Consumer<Link> onOpen,Code show) throws Exception {
        try(Link l=new Link(ip,port,null)) {
            onOpen.accept(l);
            byte[] nonce=new byte[24];new SecureRandom().nextBytes(nonce);
            l.out.writeBytes("VLP1");l.out.write(nonce);l.out.writeByte(0);l.out.flush();
            if(l.in.readUnsignedByte()!=0xB0)throw new Denied("请先在电脑打开「配对手机」，并确认未在传输");
            byte[] all=Arrays.copyOf(l.der,l.der.length+24);
            System.arraycopy(nonce,0,all,l.der.length,24);
            byte[] hash=sha(all);StringBuilder code=new StringBuilder();
            for(int i=0;i<6;i++) {
                if(i==2 || i==4) code.append(' ');
                code.append(String.format(Locale.US,"%02X",hash[i]&255));
            }
            show.show(code.toString());
            l.socket.setSoTimeout(64000);
            if(l.in.readUnsignedByte()!=0xB1)throw new Denied("配对已取消或超时");
            byte[] key=new byte[24];l.in.readFully(key);
            return new Peer(ip,port,sha(l.der),key);
        }
    }
}
