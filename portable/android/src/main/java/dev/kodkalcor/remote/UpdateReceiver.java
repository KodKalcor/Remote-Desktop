package dev.kodkalcor.remote;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.widget.Toast;
import java.io.*;
import java.net.*;
import javax.net.ssl.HttpsURLConnection;

/** PackageInstaller still controls user approval. The native caller verifies
 * the publisher's signed metadata and the entire APK before this handoff. */
public final class UpdateReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context ctx,Intent result){
        int status=result.getIntExtra(PackageInstaller.EXTRA_STATUS,PackageInstaller.STATUS_FAILURE);
        if(status==PackageInstaller.STATUS_PENDING_USER_ACTION){
            Intent prompt=result.getParcelableExtra(Intent.EXTRA_INTENT);
            if(prompt!=null){
                try{ctx.startActivity(prompt.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));}
                catch(RuntimeException e){Toast.makeText(ctx,"Откройте настройки обновлений",Toast.LENGTH_LONG).show();}
            }
        }else if(status!=PackageInstaller.STATUS_SUCCESS){
            Toast.makeText(ctx,"Обновление не установлено",Toast.LENGTH_SHORT).show();
        }
    }
    private static boolean allowed(String host){
        return host.equals("github.com")||host.equals("raw.githubusercontent.com")||
            host.equals("release-assets.githubusercontent.com")||host.equals("objects.githubusercontent.com");
    }
    private static int fetch(String url,File to,int limit) throws IOException {
        URL next=new URL(url);
        for(int hops=0;hops<4;hops++){
            if(!"https".equals(next.getProtocol())||!allowed(next.getHost())||
               next.getUserInfo()!=null||(next.getPort()!=-1&&next.getPort()!=443))return -1;
            HttpsURLConnection c=(HttpsURLConnection)next.openConnection();
            c.setConnectTimeout(10000);c.setReadTimeout(30000);
            c.setUseCaches(false);c.setInstanceFollowRedirects(false);
            c.setRequestProperty("Accept-Encoding","identity");
            c.setRequestProperty("User-Agent","RemoteDesktop-Android");
            try{
                int code=c.getResponseCode();
                if(code==301||code==302||code==303||code==307||code==308){
                    next=new URL(next,c.getHeaderField("Location"));continue;
                }
                if(code!=200||c.getContentLengthLong()>limit){
                    android.util.Log.w("RDUpdate","HTTP response "+code);
                    return -1;
                }
                try(InputStream in=c.getInputStream();FileOutputStream out=new FileOutputStream(to)){
                    byte[] b=new byte[32768];int n,used=0;
                    while((n=in.read(b))!=-1){if(n>limit-used)return -1;out.write(b,0,n);used+=n;}
                    return used>0?0:-1;
                }
            }finally{c.disconnect();}
        }
        return -1;
    }
    static int process(DesktopActivity context,int action,String url,String path,int limit){
        try {
            if(action==3)return context.getPackageManager().canRequestPackageInstalls()?0:-2;
            File file=new File(path);
            if(action==0)return fetch(url,file,limit);
            if(!context.getPackageManager().canRequestPackageInstalls()){
                if(action==2)return -2;
                context.runOnUiThread(()->{
                    Intent page=new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,Uri.parse("package:"+context.getPackageName()));
                    if(page.resolveActivity(context.getPackageManager())!=null)context.startActivity(page);
                });
                return -2;
            }
            PackageInstaller pi=context.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams sp=new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            sp.setAppPackageName(context.getPackageName());sp.setSize(limit);
            if(Build.VERSION.SDK_INT>=31)sp.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
            int id=pi.createSession(sp);
            boolean submitted=false;
            try(PackageInstaller.Session session=pi.openSession(id)){
                try(FileInputStream in=new FileInputStream(file);OutputStream out=session.openWrite("base.apk",0,limit)){
                    byte[] b=new byte[32768];int n;
                    while((n=in.read(b))!=-1)out.write(b,0,n);
                    session.fsync(out);
                }
                int flags=PendingIntent.FLAG_UPDATE_CURRENT;
                if(Build.VERSION.SDK_INT>=31)flags|=PendingIntent.FLAG_MUTABLE;
                Intent dest=new Intent(context,UpdateReceiver.class);
                PendingIntent receipt=PendingIntent.getBroadcast(context,id,dest,flags);
                session.commit(receipt.getIntentSender());submitted=true;
                return 0;
            }finally{if(!submitted)pi.abandonSession(id);}
        }catch(IOException|RuntimeException ex){
            // Report the kind of failure without URLs, user data or server addresses.
            android.util.Log.w("RDUpdate","Operation "+action+" failed ("+ex.getClass().getSimpleName()+")");
            return -1;
        }
    }
}
