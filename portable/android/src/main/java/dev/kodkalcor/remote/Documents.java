package dev.kodkalcor.remote;

import android.app.Activity;
import android.content.Intent;
import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.*;
import java.util.concurrent.atomic.AtomicInteger;

/** The user chooses each individual file. Never request all-files or directory access. */
final class Documents {
    private static final AtomicInteger next=new AtomicInteger(30300);
    private final Activity owner;
    private volatile int request;
    private volatile String result;
    private File local;
    private boolean picking;
    Documents(Activity a){owner=a;}

    synchronized int start(int op,String path,String name){
        if(op==3){
            if(picking){request=0;result=null;if(local!=null)local.delete();}
            return 1;
        }
        if(request!=0)return 0;
        int ticket=next.updateAndGet(n->n>=60999?30301:n+1);
        request=ticket;local=new File(path);picking=op==1;result=null;
        Intent intent=new Intent(picking?Intent.ACTION_OPEN_DOCUMENT:Intent.ACTION_CREATE_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(picking?"*/*":name.endsWith(".avi")?"video/x-msvideo":name.endsWith(".jpg")?"image/jpeg":"application/octet-stream");
        if(!picking)intent.putExtra(Intent.EXTRA_TITLE,name);
        owner.runOnUiThread(()->{
            if(request!=ticket)return;
            try {owner.startActivityForResult(intent,ticket);}
            catch(RuntimeException denied){complete(ticket,"");}
        });
        return 1;
    }
    synchronized String poll(){
        if(request!=0)return null;
        String s=result;result=null;return s==null?"":s;
    }
    private synchronized void complete(int ticket,String value){
        if(ticket!=request)return;
        if(!picking||value.isEmpty())local.delete();
        result=value;request=0;
    }
    synchronized boolean finish(int code,int status,Intent data){
        if(code!=request||code==0)return false;
        Uri uri=data==null?null:data.getData();
        if(status!=Activity.RESULT_OK||uri==null||!"content".equals(uri.getScheme())){
            complete(code,"");return true;
        }
        final boolean read=picking;
        final File file=local;
        new Thread(()->{
            String name="file.bin";
            ContentResolver resolver=owner.getContentResolver();
            try {
                if(read){
                    try(Cursor c=resolver.query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)){
                        if(c!=null&&c.moveToFirst()&&!c.isNull(0))name=c.getString(0);
                    }
                    if(name.isEmpty()||name.getBytes("UTF-8").length>255)throw new IOException();
                }
                try(InputStream in=read?resolver.openInputStream(uri):new FileInputStream(file);
                    OutputStream out=read?new FileOutputStream(file):resolver.openOutputStream(uri,"wt")){
                    if(in==null||out==null)throw new IOException();
                    long total=0;byte[] buf=new byte[65536];int n;
                    while((n=in.read(buf))!=-1) {
                        total+=n;
                        if(code!=request||(read&&total>256L*1024*1024))throw new IOException();
                        out.write(buf,0,n);
                    }
                }
                complete(code,read?name:"saved");
            }catch(Exception e){file.delete();complete(code,"");}
        },"Document copy").start();
        return true;
    }
}
