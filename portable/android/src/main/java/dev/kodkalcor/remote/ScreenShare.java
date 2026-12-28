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
    private Handler frames;
    private int density;
    private boolean closed;
    private final MediaProjection.Callback changes = new MediaProjection.Callback() {
        @Override public void onStop() { stopSelf(); }
        @Override public void onCapturedContentResize(int width, int height) {
            if (display != null) resize(width, height);
        }
    };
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
            projection.registerCallback(changes, new Handler(Looper.getMainLooper()));
            DisplayMetrics m = metrics();
            capture = new HandlerThread("Approved screen sharing");
            capture.start();
            frames = new Handler(capture.getLooper());
            resize(m.widthPixels, m.heightPixels);
            if (display == null) stopSelf();
            else if (DesktopActivity.selected!=null) {
                Intent launch = getPackageManager().getLaunchIntentForPackage(DesktopActivity.selected);
                if(launch!=null)startActivity(launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
        } catch (RuntimeException error) { stopSelf(); }
        return START_NOT_STICKY;
    }
    private DisplayMetrics metrics() {
        DisplayMetrics m = new DisplayMetrics();
        getSystemService(android.view.WindowManager.class).getDefaultDisplay().getRealMetrics(m);
        return m;
    }
    @Override public void onConfigurationChanged(android.content.res.Configuration config) {
        super.onConfigurationChanged(config);
        if (display != null && Build.VERSION.SDK_INT < 34) {
            DisplayMetrics m = metrics();
            resize(m.widthPixels, m.heightPixels);
        }
    }
    // A projection token creates exactly one display, including across rotations.
    // Suspend gesture delivery until the new surface has produced its first frame.
    private synchronized void resize(int width, int height) {
        if (closed || token != DesktopActivity.pending || DesktopActivity.stopped ||
            width <= 0 || height <= 0 || projection == null) return;
        int dpi = metrics().densityDpi;
        if (reader != null && width == DesktopActivity.width &&
            height == DesktopActivity.height && density == dpi) return;
        DesktopActivity.ready = false;
        DesktopActivity.frame.set(null);
        float ratio = Math.min(1f, 1920f / Math.max(width, height));
        int w = Math.max(1, Math.round(width * ratio)), h = Math.max(1, Math.round(height * ratio));
        ImageReader next = null;
        try {
            next = ImageReader.newInstance(w, h, PixelFormat.RGBA_8888, 3);
            next.setOnImageAvailableListener(this::read, frames);
            if (display == null) {
                display = projection.createVirtualDisplay("Remote Desktop", w, h, dpi,
                    DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, next.getSurface(), null, null);
                if (display == null) throw new IllegalStateException("Display unavailable");
            } else {
                display.resize(w, h, dpi);
                display.setSurface(next.getSurface());
            }
            if (reader != null) {
                reader.setOnImageAvailableListener(null, null);
                reader.close();
            }
            reader = next;
            DesktopActivity.width = width;
            DesktopActivity.height = height;
            density = dpi;
            last = 0;
        } catch (RuntimeException error) {
            if (next != null) next.close();
            stopSelf();
        }
    }
    private synchronized void read(ImageReader source) {
        if (closed || source != reader) return;
        try (Image im = source.acquireLatestImage()) {
            if (im == null || DesktopActivity.frame.get()!=null || DesktopActivity.stopped ||
                token != DesktopActivity.pending || SystemClock.elapsedRealtime()-last < 32) return;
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
        } catch (IllegalStateException | IndexOutOfBoundsException error) { stopSelf(); }
    }
    @Override public synchronized void onDestroy() {
        closed = true;
        if (projection != null) projection.unregisterCallback(changes);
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
