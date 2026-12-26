package dev.kodkalcor.remote;

import android.accessibilityservice.AccessibilityService;
import android.accessibilityservice.GestureDescription;
import android.app.KeyguardManager;
import android.graphics.Path;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.DisplayMetrics;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;

/** Optional, foreground-package scoped pointer support. No content or key access. */
public final class TouchAssist extends AccessibilityService {
    static volatile TouchAssist service;
    private static final Handler ui=new Handler(Looper.getMainLooper());
    private String foreground;
    private int down, startX, startY;
    private long started;
    @Override protected void onServiceConnected(){service=this;}
    @Override public void onAccessibilityEvent(AccessibilityEvent event){
        if(event.getEventType()!=AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED)return;
        foreground=event.getPackageName()==null?null:event.getPackageName().toString();
        down=0;
    }
    @Override public void onInterrupt(){down=0;foreground=null;}
    @Override public void onDestroy(){
        if(service==this)service=null;
        if(DesktopActivity.selected!=null)DesktopActivity.stopped=true;
        super.onDestroy();
    }
    static void receive(int type,int x,int y){
        int token=DesktopActivity.pending;
        if(!DesktopActivity.ready || DesktopActivity.selected==null || DesktopActivity.stopped)return;
        ui.post(()->{if(service!=null)service.apply(token,type,x,y);});
    }
    private void apply(int token,int type,int x,int y){
        String allowed=DesktopActivity.selected;
        if(token==0 || token!=DesktopActivity.pending || DesktopActivity.stopped ||
           !DesktopActivity.ready || allowed==null || !allowed.equals(foreground) ||
           getSystemService(KeyguardManager.class).isDeviceLocked()){
            down=0;return;
        }
        DisplayMetrics m=new DisplayMetrics();
        getSystemService(WindowManager.class).getDefaultDisplay().getRealMetrics(m);
        int px=(int)(x*(m.widthPixels-1)/65535.0),py=(int)(y*(m.heightPixels-1)/65535.0);
        if(py<40*m.density || py>=m.heightPixels-48*m.density){down=0;return;}
        if(type==1){
            down=token;startX=px;startY=py;started=SystemClock.uptimeMillis();return;
        }
        if(type!=2 || down!=token){down=0;return;}
        down=0;
        long duration=SystemClock.uptimeMillis()-started;
        if(duration>2000)return;
        Path path=new Path();
        path.moveTo(startX,startY);
        if(px!=startX || py!=startY)path.lineTo(px,py);
        GestureDescription.StrokeDescription gesture=new GestureDescription.StrokeDescription(
            path,0,Math.min(700,Math.max(45,duration)));
        dispatchGesture(new GestureDescription.Builder().addStroke(gesture).build(),null,null);
    }
}
