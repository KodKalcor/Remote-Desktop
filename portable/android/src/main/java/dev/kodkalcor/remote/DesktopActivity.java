package dev.kodkalcor.remote;

import android.content.Intent;
import android.app.AlertDialog;
import android.content.pm.ApplicationInfo;
import android.content.pm.ResolveInfo;
import android.media.projection.MediaProjectionConfig;
import android.os.Build;
import java.util.ArrayList;
import android.media.projection.MediaProjectionManager;
import org.libsdl.app.SDLActivity;

public final class DesktopActivity extends SDLActivity {
    private int request;
    private static volatile int next;
    static volatile int pending;
    static volatile boolean stopped = true;
    static volatile String selected;
    static volatile boolean ready;
    public boolean touchAvailable() {return TouchAssist.service != null;}
    public void touch(int type,int x,int y) {TouchAssist.receive(type,x,y);}
    private void askScreen(int token) {
        if (token != pending || stopped) return;
        MediaProjectionManager m = getSystemService(MediaProjectionManager.class);
        Intent grant = selected!=null && Build.VERSION.SDK_INT>=34 ?
            m.createScreenCaptureIntent(MediaProjectionConfig.createConfigForDefaultDisplay()) :
            m.createScreenCaptureIntent();
        startActivityForResult(grant, token);
    }
    private void chooseApp(int token) {
        ArrayList<String> ids=new ArrayList<>(),labels=new ArrayList<>();
        Intent query=new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        for(ResolveInfo info:getPackageManager().queryIntentActivities(query,0)) {
            ApplicationInfo app=info.activityInfo.applicationInfo;
            if((app.flags&ApplicationInfo.FLAG_SYSTEM)!=0 || getPackageName().equals(app.packageName)
                || ids.contains(app.packageName))continue;
            ids.add(app.packageName);
            labels.add(info.loadLabel(getPackageManager())+"\n"+app.packageName);
        }
        new AlertDialog.Builder(this).setTitle("Share screen and allow taps in one app")
            .setItems(labels.toArray(new String[0]),(dialog,n)->{
                if(token!=pending||stopped)return;
                selected=ids.get(n);
                askScreen(token);
            }).setNegativeButton("Cancel",(d,n)->{if(token==pending)stopped=true;})
            .setOnCancelListener(d->{if(token==pending)stopped=true;}).show();
    }
    static final java.util.concurrent.atomic.AtomicReference<byte[]> frame =
        new java.util.concurrent.atomic.AtomicReference<>();

    public byte[] projection(int action) {
        if (action == 0) return stopped ? new byte[0] : frame.getAndSet(null);
        ready=false;
        selected=null;
        frame.set(null);
        stopped = action < 0;
        pending = action < 0 ? 0 : (++next % 30000 + 100);
        int token = pending;
        runOnUiThread(() -> {
            if (token == 0) {
                stopService(new Intent(this, ScreenShare.class));
            } else if (pending == token) {
                request = token;
                if(action==2)chooseApp(token);else askScreen(token);
            }
        });
        return null;
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (code != request || code != pending || stopped) return;
        if (result != RESULT_OK || data == null) { stopped = true; return; }
        startForegroundService(new Intent(this, ScreenShare.class)
            .putExtra("request", code).putExtra("grant", data));
    }
    @Override protected void onDestroy() {
        projection(-1);
        super.onDestroy();
    }
}
