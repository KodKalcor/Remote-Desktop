package dev.kodkalcor.remote;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
import javax.net.ssl.HttpsURLConnection;

final class WebDav {
    private static final String KEY="RemoteDesktop/WebDAV/v1";
    private WebDav() {}

    static int credentials(Context context,int operation,byte[] profile) {
        try {
            AtomicFile record=new AtomicFile(new File(context.getNoBackupFilesDir(),"webdav.dat"));
            KeyStore store=KeyStore.getInstance("AndroidKeyStore");
            store.load(null);
            if(operation==2){
                record.delete();
                if(store.containsAlias(KEY))store.deleteEntry(KEY);
                return 0;
            }
            SecretKey key=(SecretKey)store.getKey(KEY,null);
            Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
            if(operation==1){
                if(key==null){
                    KeyGenerator generator=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");
                    generator.init(new KeyGenParameterSpec.Builder(KEY,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                        .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setKeySize(256)
                        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
                    key=generator.generateKey();
                }
                cipher.init(Cipher.ENCRYPT_MODE,key);
                byte[] iv=cipher.getIV(),body=cipher.doFinal(profile);
                if(iv.length!=12)return -1;
                FileOutputStream f=record.startWrite();
                try{f.write(iv);f.write(body);record.finishWrite(f);}
                catch(Exception failure){record.failWrite(f);throw failure;}
            }else{
                if(key==null||record.getBaseFile().length()!=12+profile.length+16)return -1;
                byte[] data=record.readFully();
                cipher.init(Cipher.DECRYPT_MODE,key,new GCMParameterSpec(128,data,0,12));
                if(cipher.doFinal(data,12,data.length-12,profile,0)!=profile.length)return -1;
            }
            return 0;
        }catch(Exception failure){return -1;}
    }
    static int transfer(byte[] url,byte[] auth,byte[] upload,byte[] tag,byte[] dest,int[] received){
        HttpsURLConnection http=null;
        try{
            URL endpoint=new URL(new String(url,StandardCharsets.UTF_8));
            if(!"https".equals(endpoint.getProtocol()))return 0;
            http=(HttpsURLConnection)endpoint.openConnection();
            http.setInstanceFollowRedirects(false);
            http.setConnectTimeout(10000);http.setReadTimeout(20000);
            http.setUseCaches(false);
            http.setRequestProperty("Authorization",new String(auth,StandardCharsets.US_ASCII));
            http.setRequestProperty("Accept-Encoding","identity");
            if(upload!=null){
                http.setRequestMethod("PUT");http.setDoOutput(true);
                http.setFixedLengthStreamingMode(upload.length);
                http.setRequestProperty("Content-Type","application/json");
                int n=0;
                while(n<tag.length&&tag[n]!=0)n++;
                http.setRequestProperty(tag[0]=='*'?"If-None-Match":"If-Match",new String(tag,0,n,StandardCharsets.US_ASCII));
                try(OutputStream output=http.getOutputStream()){output.write(upload);}
            }
            int code=http.getResponseCode();
            if(upload!=null||code!=200)return code;
            String value=http.getHeaderField("ETag");
            if(value!=null&&value.length()<tag.length&&value.chars().allMatch(c->c>0&&c<128))
                System.arraycopy(value.getBytes(StandardCharsets.US_ASCII),0,tag,0,value.length());
            try(InputStream input=http.getInputStream()){
                int used=0,n;
                while(used<dest.length&&(n=input.read(dest,used,dest.length-used))>0)used+=n;
                if(used==dest.length&&input.read()!=-1)return 413;
                received[0]=used;
            }
            return code;
        }catch(Exception failure){return 0;}
        finally{
            Arrays.fill(auth,(byte)0);
            if(http!=null)http.disconnect();
        }
    }
}
