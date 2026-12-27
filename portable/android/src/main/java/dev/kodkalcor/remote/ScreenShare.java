package dev.kodkalcor.remote;

import android.app.*;
import android.content.Intent;
import android.graphics.PixelFormat;
import android.hardware.display.*;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.*;
import android.os.*;
import android.util.DisplayMetrics;
import java.nio.ByteBuffer;

public final class ScreenShare extends Service {
    private MediaProjection projection;
    private VirtualDisplay display;
    private ImageReader reader;
    private HandlerThread capture;
    private int token;
    private long last;
    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        if (intent == null || "stop".equals(intent.getAction())) {
            DesktopActivity.stopped=true;DesktopActivity.ready=false;
            stopSelf(); return START_NOT_STICKY;
        }
        token = intent.getIntExtra("request", 0);
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("sharing", "Screen sharing",
            NotificationManager.IMPORTANCE_LOW));
        PendingIntent stop = PendingIntent.getService(this, 0,
            new Intent(this, ScreenShare.class).setAction("stop"), PendingIntent.FLAG_IMMUTABLE);
        startForeground(23, new Notification.Builder(this,"sharing")
            .setSmallIcon(R.drawable.sharing)
            .setContentIntent(PendingIntent.getActivity(this,1,new Intent(this,DesktopActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP|Intent.FLAG_ACTIVITY_CLEAR_TOP),PendingIntent.FLAG_IMMUTABLE))
            .setContentTitle(DesktopActivity.selected==null?"Remote Desktop · показ экрана":"Remote Desktop · показ и управление")
            .setOngoing(true).addAction(android.R.drawable.ic_delete, "Остановить", stop).build());
        if (token != DesktopActivity.pending || DesktopActivity.stopped || projection != null) {
            stopSelf();return START_NOT_STICKY;
        }
        try {
            Intent grant = intent.getParcelableExtra("grant");
            projection = getSystemService(MediaProjectionManager.class)
                .getMediaProjection(Activity.RESULT_OK,grant);
            projection.registerCallback(new MediaProjection.Callback(){
                @Override public void onStop(){stopSelf();}
            }, new Handler(Looper.getMainLooper()));
            DisplayMetrics m = new DisplayMetrics();
            getSystemService(android.view.WindowManager.class).getDefaultDisplay().getRealMetrics(m);
            DesktopActivity.width=m.widthPixels;DesktopActivity.height=m.heightPixels;
            float ratio = Math.min(1f, 1920f/Math.max(m.widthPixels,m.heightPixels));
            int w = (int)(m.widthPixels*ratio), h = (int)(m.heightPixels*ratio);
            capture = new HandlerThread("Approved screen sharing");
            capture.start();
            reader = ImageReader.newInstance(w,h,PixelFormat.RGBA_8888,2);
            reader.setOnImageAvailableListener(this::read, new Handler(capture.getLooper()));
            display = projection.createVirtualDisplay("Remote Desktop", w,h,m.densityDpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, reader.getSurface(),null,null);
            if (display == null) stopSelf();
            else if (DesktopActivity.selected!=null) {
                Intent launch = getPackageManager().getLaunchIntentForPackage(DesktopActivity.selected);
                if(launch!=null)startActivity(launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
        } catch (RuntimeException error) { stopSelf(); }
        return START_NOT_STICKY;
    }
    private void read(ImageReader source) {
        try (Image im = source.acquireLatestImage()) {
            if (im == null || DesktopActivity.frame.get()!=null || DesktopActivity.stopped ||
                token != DesktopActivity.pending || SystemClock.elapsedRealtime()-last < 55) return;
            last = SystemClock.elapsedRealtime();
            Image.Plane p = im.getPlanes()[0];
            ByteBuffer b = p.getBuffer();
            int w=im.getWidth(),h=im.getHeight(),dx=p.getPixelStride(),dy=p.getRowStride();
            byte[] out = new byte[4+w*h*3];
            out[0]=(byte)(w>>8);out[1]=(byte)w;out[2]=(byte)(h>>8);out[3]=(byte)h;
            int pos=4;
            for(int y=0;y<h;y++)for(int x=0;x<w;x++){
                int offset=y*dy+x*dx;
                out[pos++]=b.get(offset);out[pos++]=b.get(offset+1);out[pos++]=b.get(offset+2);
            }
            if (!DesktopActivity.stopped && token == DesktopActivity.pending) {
                DesktopActivity.frame.compareAndSet(null,out);
                DesktopActivity.ready=true;
            }
        } catch (IllegalStateException closed) { stopSelf(); }
    }
    @Override public void onDestroy() {
        if (token == DesktopActivity.pending) {
            DesktopActivity.stopped=true;DesktopActivity.ready=false;
            DesktopActivity.selected=null;DesktopActivity.allowed=java.util.Collections.emptySet();DesktopActivity.frame.set(null);
        }
        if(display!=null)display.release();
        if(reader!=null)reader.close();
        if(capture!=null)capture.quitSafely();
        if(projection!=null)projection.stop();
        super.onDestroy();
    }
}
