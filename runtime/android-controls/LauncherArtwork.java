package com.termux.x11;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapRegionDecoder;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.TransitionDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;
import android.util.Log;
import android.widget.ImageView;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Decode the visible strip off the UI thread, keeping two slides only during a fade. */
public final class LauncherArtwork extends ImageView {
    private static final int DELAY = 5000, FADE = 220;
    private static final ExecutorService DECODER = Executors.newSingleThreadExecutor();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable advance = this::decodeNext;
    private final Runnable finish = this::finishFade;
    private Drawable current;
    private int index, generation;
    private boolean running;

    public LauncherArtwork(Context context, AttributeSet attrs) {
        super(context, attrs);
        setScaleType(ScaleType.FIT_CENTER);
    }

    @Override public void setEnabled(boolean enabled) {
        super.setEnabled(enabled);
        if (ui != null) sync();
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        sync();
    }

    @Override protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility == VISIBLE) sync();
        else stop(true);
    }

    @Override protected void onDetachedFromWindow() {
        stop(true);
        super.onDetachedFromWindow();
    }

    private void sync() {
        if (!isEnabled() || !isAttachedToWindow() || getWindowVisibility() != VISIBLE) {
            stop(false);
        } else if (!running) {
            running = true;
            ui.postDelayed(advance, current == null ? 0 : DELAY);
        }
    }

    private void stop(boolean unload) {
        running = false;
        generation++;
        ui.removeCallbacks(advance);
        ui.removeCallbacks(finish);
        if (unload) current = null;
        finishFade();
    }

    private void finishFade() { setImageDrawable(current); }

    private void decodeNext() {
        int next = index % 24 + 1, request = generation;
        DECODER.execute(() -> {
            try {
                Bitmap image = readStrip(next);
                ui.post(() -> {
                    if (generation == request && running) show(image, next);
                    else image.recycle();
                });
            } catch (IOException | RuntimeException error) {
                Log.w("LauncherArtwork", "Could not decode slide " + next, error);
                ui.post(() -> {
                    if (generation != request || !running) return;
                    index = next;
                    ui.postDelayed(advance, DELAY);
                });
            }
        });
    }

    @SuppressWarnings("deprecation") // The one-argument overload requires Android 12.
    private Bitmap readStrip(int number) throws IOException {
        String path = String.format(Locale.ROOT, "Art/Load_%02d.png", number);
        try (InputStream input = getContext().getAssets().open(path)) {
            BitmapRegionDecoder decoder = BitmapRegionDecoder.newInstance(input, false);
            if (decoder == null) throw new IOException("Missing image decoder");
            try {
                int h = decoder.getHeight(), top = h*224/1024;
                Rect strip = new Rect(0, top, decoder.getWidth(), top + h*548/1024);
                Bitmap result = decoder.decodeRegion(strip, null);
                if (result == null) throw new IOException("Empty image");
                return result;
            } finally { decoder.recycle(); }
        }
    }

    private void show(Bitmap image, int next) {
        Drawable previous = current;
        current = new BitmapDrawable(getResources(), image);
        index = next;
        if (previous != null && ValueAnimator.areAnimatorsEnabled()) {
            TransitionDrawable fade = new TransitionDrawable(new Drawable[]{previous, current});
            setImageDrawable(fade);
            fade.startTransition(FADE);
            ui.postDelayed(finish, FADE + 32);
        } else finishFade();
        ui.postDelayed(advance, DELAY);
    }
}
