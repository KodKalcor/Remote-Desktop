package dev.kodkalcor.remote;

import android.content.Intent;
import android.app.AlertDialog;
import android.content.pm.ApplicationInfo;
import android.content.pm.ResolveInfo;
import android.media.projection.MediaProjectionConfig;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;
import java.util.ArrayList;
import android.media.projection.MediaProjectionManager;
import org.libsdl.app.SDLActivity;

public final class DesktopActivity extends SDLActivity {
    public int webDavCredentials(int op,byte[] data){return WebDav.credentials(this,op,data);}
    public int webDavTransfer(byte[] url,byte[] auth,byte[] upload,byte[] tag,byte[] dest,int[] size){
        return WebDav.transfer(url,auth,upload,tag,dest,size);
    }
    private final Documents documents=new Documents(this);
    private volatile int keyboardPortion;
    /* Publish a complete snapshot to SDL. The rendering thread must never
       query Views, and a rotation must not mix two different layouts. */
    private volatile int[] safeArea;
    public int[] safeArea(){return safeArea;}
    private void measureSurface(){
        View surface=mSurface,decor=getWindow().getDecorView();
        if(surface==null||surface.getWidth()<=0||surface.getHeight()<=0)return;
        WindowInsets root=decor.getRootWindowInsets();
        if(root==null)return;
        int left,top,right,bottom,ime;
        if(Build.VERSION.SDK_INT>=30){
            int types=WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|
                      WindowInsets.Type.mandatorySystemGestures();
            android.graphics.Insets edges=root.getInsetsIgnoringVisibility(types);
            left=edges.left;top=edges.top;right=edges.right;bottom=edges.bottom;
            ime=root.getInsets(WindowInsets.Type.ime()).bottom;
        }else{
            left=root.getStableInsetLeft();top=root.getStableInsetTop();
            right=root.getStableInsetRight();bottom=root.getStableInsetBottom();
            if(Build.VERSION.SDK_INT>=28&&root.getDisplayCutout()!=null){
                android.view.DisplayCutout cutout=root.getDisplayCutout();
                left=Math.max(left,cutout.getSafeInsetLeft());
                top=Math.max(top,cutout.getSafeInsetTop());
                right=Math.max(right,cutout.getSafeInsetRight());
                bottom=Math.max(bottom,cutout.getSafeInsetBottom());
            }
            if(Build.VERSION.SDK_INT>=29){
                android.graphics.Insets edges=root.getMandatorySystemGestureInsets();
                left=Math.max(left,edges.left);top=Math.max(top,edges.top);
                right=Math.max(right,edges.right);bottom=Math.max(bottom,edges.bottom);
            }
            android.graphics.Rect visible=new android.graphics.Rect();
            decor.getWindowVisibleDisplayFrame(visible);
            int[] origin=new int[2];decor.getLocationOnScreen(origin);
            ime=origin[1]+decor.getHeight()-visible.bottom;
        }
        // On older Android the OS may already have inset the SDL SurfaceView.
        int[] pos=new int[2];surface.getLocationInWindow(pos);
        int width=surface.getWidth(),height=surface.getHeight();
        int x=Math.max(0,left-pos[0]),y=Math.max(0,top-pos[1]);
        int endX=Math.min(width,decor.getWidth()-right-pos[0]);
        int endY=Math.min(height,decor.getHeight()-bottom-pos[1]);
        if(endX<=x||endY<=y)return;
        int covered=endY-(decor.getHeight()-ime-pos[1]);
        keyboardPortion=covered>height/6?Math.min(1000,covered*1000/(endY-y)):0;
        safeArea=new int[]{width,height,x,y,endX,endY};
    }
    private boolean darkBars;
    private void refreshBars(){
        android.view.Window window=getWindow();
        if(Build.VERSION.SDK_INT>=30){
            android.view.WindowInsetsController bars=window.getInsetsController();
            int flags=android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS|
                      android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            if(bars!=null)bars.setSystemBarsAppearance(darkBars?0:flags,flags);
        }else{
            android.view.View v=window.getDecorView();
            int flags=android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR|
                      android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
            v.setSystemUiVisibility((v.getSystemUiVisibility()&~flags)|(darkBars?0:flags));
        }
        if(Build.VERSION.SDK_INT<35){
            int bg=darkBars?0xff101924:0xfff5f7fb;
            window.setStatusBarColor(bg);window.setNavigationBarColor(bg);
        }
    }
    public void systemBars(boolean dark){
        runOnUiThread(()->{darkBars=dark;refreshBars();});
    }
    @Override public void onWindowFocusChanged(boolean focused){
        super.onWindowFocusChanged(focused);
        if(focused){refreshBars();measureSurface();}
    }
    @Override protected void onCreate(android.os.Bundle state){
        super.onCreate(state);
        refreshBars();
        View surface=mSurface;
        if(surface==null)return;
        surface.getViewTreeObserver().addOnGlobalLayoutListener(this::measureSurface);
        surface.setOnApplyWindowInsetsListener((view,insets)->{
            measureSurface();
            return view.onApplyWindowInsets(insets);
        });
        surface.requestApplyInsets();
    }
    public int updatePackage(int action,String url,String path,int limit){
        return UpdateReceiver.process(this,action,url,path,limit);
    }
    public int document(int op,String path,byte[] name){
        if(op==4)return keyboardPortion;
        return documents.start(op,path,new String(name,java.nio.charset.StandardCharsets.UTF_8));
    }
    public byte[] documentResult(){
        String s=documents.poll();
        return s==null?null:s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    }
    private int request,shareAction;
    @Override public void onRequestPermissionsResult(int code,String[] names,int[] results){
        if(code!=30071){super.onRequestPermissionsResult(code,names,results);return;}
        if(request!=pending||stopped)return;
        if(results.length==0||results[0]!=android.content.pm.PackageManager.PERMISSION_GRANTED){
            stopped=true;
            android.widget.Toast.makeText(this,"Для кнопки остановки показа разрешите уведомления",android.widget.Toast.LENGTH_LONG).show();
        } else if(shareAction==2)chooseApp(request);else askScreen(request);
    }
    private static volatile int next;
    static volatile int pending;
    static volatile boolean stopped = true;
    static volatile String selected;
    static volatile java.util.Set<String> allowed = java.util.Collections.emptySet();
    static volatile int width,height;
    public void configureTouch() {
        runOnUiThread(() -> new AlertDialog.Builder(this).setTitle("Управление с компьютера")
          .setMessage("Включите «Remote Desktop» в специальных возможностях Android. Во время показа экрана помощник сможет нажимать и прокручивать в выбранных вами приложениях. Остановить сеанс можно в уведомлении.")
          .setPositiveButton("Открыть настройки",(dialog,n)->{
              try {startActivity(new Intent(android.provider.Settings.ACTION_ACCESSIBILITY_SETTINGS));}
              catch(android.content.ActivityNotFoundException e) {
                  android.widget.Toast.makeText(this,"Откройте специальные возможности вручную",android.widget.Toast.LENGTH_LONG).show();
              }
          }).setNegativeButton("Отмена",null).show());
    }
    public void shareId(String id) {
        runOnUiThread(() -> startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND)
            .setType("text/plain").putExtra(Intent.EXTRA_TEXT,id),"Поделиться ID")));
    }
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
        if(ids.isEmpty()) {
            stopped=true;
            new AlertDialog.Builder(this).setMessage("Нет доступных приложений для управления. Выберите просмотр экрана.")
                .setPositiveButton("Закрыть",null).show();return;
        }
        java.util.LinkedHashSet<String> choices=new java.util.LinkedHashSet<>();
        AlertDialog confirm=new AlertDialog.Builder(this)
            .setTitle("Виден весь экран. Где разрешить касания?")
            .setMultiChoiceItems(labels.toArray(new String[0]),null,(d,n,checked)->{
                if(checked)choices.add(ids.get(n));else choices.remove(ids.get(n));
                ((AlertDialog)d).getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(!choices.isEmpty());
            }).setPositiveButton("Продолжить",(dialog,n)->{
                if(token!=pending||stopped||choices.isEmpty())return;
                allowed=java.util.Collections.unmodifiableSet(new java.util.HashSet<>(choices));
                selected=choices.iterator().next();
                askScreen(token);
            }).setNegativeButton("Отмена",(d,n)->{if(token==pending)stopped=true;})
            .setOnCancelListener(d->{if(token==pending)stopped=true;}).create();
        confirm.show();
        confirm.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(false);
    }
    static final java.util.concurrent.atomic.AtomicReference<byte[]> frame =
        new java.util.concurrent.atomic.AtomicReference<>();

    public byte[] projection(int action) {
        if (action == 0) return stopped ? new byte[0] : frame.getAndSet(null);
        ready=false;
        selected=null;
        allowed=java.util.Collections.emptySet();
        frame.set(null);
        stopped = action < 0;
        pending = action < 0 ? 0 : (++next % 30000 + 100);
        int token = pending;
        runOnUiThread(() -> {
            if (token == 0) {
                stopService(new Intent(this, ScreenShare.class));
            } else if (pending == token) {
                request = token;
                shareAction=action;
                if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)!=android.content.pm.PackageManager.PERMISSION_GRANTED){
                    requestPermissions(new String[]{android.Manifest.permission.POST_NOTIFICATIONS},30071);
                } else if(action==2)chooseApp(token);else askScreen(token);
            }
        });
        return null;
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if(documents.finish(code,result,data))return;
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
