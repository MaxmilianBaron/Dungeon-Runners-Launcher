package com.termux.x11;

import android.content.Context;
import android.graphics.*;
import android.opengl.GLSurfaceView;
import android.os.Handler;
import android.os.Looper;
import android.view.*;
import android.widget.FrameLayout;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/** One online viewport. The touch layer and the original game use identical hit coordinates. */
final class WorldBoard extends FrameLayout {
    private final MainActivity owner;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Runnable observe = this::observe;
    private final Hud bars;
    private final Rect viewport = new Rect();
    private Layer display;
    private boolean attached;
    private int epoch;
    private volatile boolean reading;

    void readChat(boolean active) {
        boolean enabled = active && attached && display != null && display.engine.epoch == epoch && epoch != 0;
        if (reading == enabled) return;
        reading = enabled;
        if (display != null) display.requestRender();
        bars.invalidate();
    }

    WorldBoard(MainActivity context) {
        super(context);
        owner = context;
        bars = new Hud(context);
        setFocusable(false);
        setClickable(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        addView(bars, new LayoutParams(-1,-1));
    }
    @Override public boolean dispatchTouchEvent(MotionEvent event) { return false; }
    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attached = true;
        main.post(observe);
    }
    @Override protected void onDetachedFromWindow() {
        attached = false;
        main.removeCallbacks(observe);
        drop();
        super.onDetachedFromWindow();
    }
    private void drop() {
        readChat(false);
        if (display != null) {
            Layer old = display;
            display = null;
            old.retire();
            removeView(old);
        }
        epoch = 0;
        bars.clear();
    }
    private void observe() {
        if (!attached) return;
        WorldEngine engine = WorldEngine.current();
        int id = engine != null ? engine.epoch : 0;
        if (id == 0 || !isShown()) {
            if (display != null) drop();
        } else if (GameOverlay.gameBounds(owner, (FrameLayout)getParent(), viewport)) {
            // The GL surface and touch area share the login viewport. Keep
            // the side controls outside the render targets even with a cutout.
            viewport.offset(-getLeft()-getPaddingLeft(), -getTop()-getPaddingTop());
            if (display == null || display.engine != engine) {
                drop();
                display = new Layer(engine);
                addView(display,0,viewportParams());
            } else {
                LayoutParams current = (LayoutParams)display.getLayoutParams();
                if (current.width != viewport.width() || current.height != viewport.height()
                        || current.leftMargin != viewport.left || current.topMargin != viewport.top) {
                    display.setLayoutParams(viewportParams());
                }
            }
            if (epoch != id) {
                readChat(false);
                epoch = id;
                bars.clear();
            }
            if (display.hudToken != 0) bars.refresh(display.hudToken);
            else if (bars.front != null) bars.clear();
        }
        main.postDelayed(observe,display == null ? 120 : 37);
    }
    private LayoutParams viewportParams() {
        LayoutParams params = new LayoutParams(viewport.width(), viewport.height(), Gravity.TOP | Gravity.LEFT);
        params.leftMargin = viewport.left;
        params.topMargin = viewport.top;
        return params;
    }
    private final class Layer extends GLSurfaceView implements GLSurfaceView.Renderer {
        final WorldEngine engine;
        private long handle;
        volatile int hudToken;
        private boolean zoomed;
        private volatile boolean retired;
        private volatile boolean nextFrame=true;
        private int lastStamp;
        private int lastSubmission;
        private long lastRequest;
        private final Runnable pulse = new Runnable() {
            @Override public void run() {
                if (retired || !isAttachedToWindow()) return;
                int stamp=engine.frameStamp();
                int submitted=engine.composerStamp();
                long now=android.os.SystemClock.uptimeMillis();
                // Keep the guest heartbeat alive on a stalled or paused scene.
                if (nextFrame || stamp!=lastStamp || submitted!=lastSubmission || now-lastRequest>=200) {
                    lastStamp=stamp;
                    lastSubmission=submitted;
                    lastRequest=now;
                    requestRender();
                }
                postOnAnimation(this);
            }
        };
        Layer(WorldEngine e) {
            super(owner);
            engine=e;
            setEGLContextClientVersion(3);
            setEGLConfigChooser(8,8,8,8,0,0);
            getHolder().setFormat(PixelFormat.TRANSLUCENT);
            setZOrderMediaOverlay(true);
            setRenderer(this);
            setRenderMode(RENDERMODE_WHEN_DIRTY);
        }
        @Override protected void onAttachedToWindow() {
            super.onAttachedToWindow();
            postOnAnimation(pulse);
        }
        void retire() {
            retired=true;
            queueEvent(() -> {
                if (handle != 0) WorldEngine.destroy(handle,true);
                handle=0;
            });
        }
        @Override protected void onDetachedFromWindow() {
            removeCallbacks(pulse);
            super.onDetachedFromWindow();
            // The GL thread has stopped. A queued retirement can be skipped
            // while Android is tearing down or replacing the surface.
            if (handle != 0) WorldEngine.destroy(handle,false);
            handle=0;
        }
        @Override public void onSurfaceCreated(GL10 ignored,EGLConfig config){
            if (handle!=0) WorldEngine.destroy(handle,false);
            zoomed=false;
            handle=retired?0:WorldEngine.create(engine.buffer,owner.getAssets(),engine.index,engine.originals);
        }
        @Override public void onSurfaceChanged(GL10 ignored,int w,int h){
            if (handle!=0) WorldEngine.size(handle,w,h);
        }
        @Override public void onDrawFrame(GL10 ignored){
            if (retired || handle == 0) return;
            boolean requested = reading;
            if (requested != zoomed) {
                WorldEngine.reader(handle, requested);
                zoomed = requested;
            }
            hudToken = WorldEngine.render(handle);
            nextFrame = WorldEngine.needsFrame(handle);
        }
    }
    private final class Hud extends View {
        private final Paint pixels=new Paint(Paint.FILTER_BITMAP_FLAG);
        private final Rect rect=new Rect();
        private final Rect history=new Rect();
        private final RectF target=new RectF();
        private final int[] a=new int[2],b=new int[2];
        private Bitmap front,back;
        private int seen,request;
        private boolean copying,panel;
        Hud(Context context) { super(context); }
        void clear() {
            ++request;seen=0;
            front=back=null;
            panel=false;invalidate();
        }
        void refresh(int token) {
            if (copying||seen==token||display==null) return;
            SurfaceView source=owner.getLorieView();
            if (source==null||!source.isAttachedToWindow()||!source.getHolder().getSurface().isValid())return;
            Rect bounds=source.getHolder().getSurfaceFrame();
            int h=Math.min(bounds.height(),bounds.width()*3/4);
            int w=h*4/3;
            if (h<120||w>4096) return;
            int x=(bounds.width()-w)/2,y=(bounds.height()-h)/2;
            rect.set(x,y,x+w,y+h);
            if (back==null||back.getWidth()!=w||back.getHeight()!=h) {
                back=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888);
                back.setHasAlpha(true);
            }
            Bitmap bitmap=back;
            int id=++request;
            copying=true;
            try {
                PixelCopy.request(source,rect,bitmap,result -> {
                    copying=false;
                    if (result!=PixelCopy.SUCCESS||id!=request||display==null||!attached) return;
                    bitmap.setHasAlpha(true);
                    int state=WorldEngine.hud(bitmap);
                    if (state<0)return;
                    if (panel!=(state==1)) {
                        panel=state==1;
                        display.engine.detail(panel);
                    }
                    seen=token;
                    back=front;front=bitmap;
                    invalidate();
                },main);
            } catch (IllegalArgumentException | IllegalStateException ignored) { copying=false; }
        }
        @Override protected void onDraw(Canvas canvas) {
            if (front==null||display==null||display.hudToken==0)return;
            SurfaceView source=owner.getLorieView();
            if (source==null)return;
            getLocationInWindow(a);
            source.getLocationInWindow(b);
            float w=source.getWidth(),h=source.getHeight();
            float width=Math.min(w,h*4f/3),height=width*.75f;
            float left=b[0]-a[0]+(w-width)*.5f,top=b[1]-a[1]+(h-height)*.5f;
            target.set(left,top,left+width,top+height);
            pixels.setFilterBitmap(front.getWidth()!=width||front.getHeight()!=height);
            canvas.drawBitmap(front,null,target,pixels);
            if (reading) {
                history.set(0, Math.round(front.getHeight()*338f/600),
                        Math.round(front.getWidth()*482f/800), Math.round(front.getHeight()*516f/600));
                float line = Math.max(1f, Math.round(height/360));
                target.inset(line,0);
                target.bottom = target.top + height*516f/600;
                target.top = target.bottom - target.width()*178f/482;
                int save = canvas.save();
                canvas.clipRect(target.left-line,target.top-line,target.right+line,target.bottom+line);
                canvas.drawColor(0xff9e6e30);
                canvas.clipRect(target);
                canvas.drawColor(0xff18120d);
                pixels.setFilterBitmap(true);
                canvas.drawBitmap(front,history,target,pixels);
                canvas.restoreToCount(save);
            }
        }
    }
}
