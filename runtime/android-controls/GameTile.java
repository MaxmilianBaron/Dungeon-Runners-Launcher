package com.termux.x11;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.HapticFeedbackConstants;
import android.view.View;

/** Measure text, icons and borders only when content or bounds change. */
final class GameTile extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF rect = new RectF(), art = new RectF();
    private final Bitmap icon;
    private final boolean skill, action;
    private final float density;
    private String label, caption;
    private Path symbol;
    private Shader normal, pushed;
    private float textSize, baseline, center, stroke, radius;
    private int ink = TouchStyle.GOLD;

    GameTile(Context context, String label, String description, Bitmap icon, boolean skill, boolean action) {
        super(context);
        this.label = label;
        this.icon = icon;
        this.skill = skill;
        this.action = action;
        this.density = getResources().getDisplayMetrics().density;
        symbol = TouchStyle.symbol(label);
        setContentDescription(description);
        setClickable(true);
        setFocusable(false);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(TouchStyle.font(context));
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
    }

    private Shader gradient(int h, int top, int bottom) {
        return new LinearGradient(0, 0, 0, h, top, bottom, Shader.TileMode.CLAMP);
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        if (w == 0 || h == 0) return;
        if ("HP".equals(label)) {
            normal = gradient(h, 0xff672222, 0xff310f0d);
            ink = 0xffffb4a1;
        } else if ("MP".equals(label)) {
            normal = gradient(h, 0xff213956, 0xff0c192c);
            ink = 0xffb4d8ff;
        } else if (action) normal = gradient(h, 0xff8e2b1d, 0xff4b0d0a);
        else if (skill) normal = gradient(h, 0xff46311a, 0xff24160d);
        else normal = gradient(h, 0xff382619, 0xff170e09);
        pushed = gradient(h, 0xff945726, 0xff482009);
        stroke = Math.max(1, Math.min(w,h)*.021f);
        radius = Math.min(w,h)*.12f;
        measureLabel(w, h);
    }

    private void measureLabel(int w, int h) {
        float inner = Math.max(1, w - 9*stroke);
        boolean picture = icon != null || symbol != null;
        float size = Math.min(h * (skill ? .53f : .36f), (skill ? 27 : 17)*density);
        float side = picture ? Math.min(Math.min(w,h)*.58f, (icon == null ? 21 : 28)*density) : 0;
        float space = picture ? 3*density : 0;
        paint.setTextSize(size);
        float width = paint.measureText(label);
        float scale = Math.min(1, (inner - side - space) / Math.max(1,width));
        caption = label;
        if (picture && scale*size < 12*density) {
            caption = "";
            side = Math.min(Math.min(w,h)*.68f, (icon == null ? 26 : 32)*density);
            space = width = 0;
            scale = 1;
        } else if (action && scale*size < 11*density) {
            caption = label.substring(0,1);
            width = paint.measureText(caption);
            scale = Math.min(1, inner / width);
        }
        textSize = size*scale;
        float start = (w - side - space - width*scale)/2;
        art.set(start, (h-side)/2, start+side, (h+side)/2);
        center = (w+side+space)/2;
        paint.setTextSize(textSize);
        baseline = (h - paint.ascent() - paint.descent())/2;
    }

    @Override protected void drawableStateChanged() { super.drawableStateChanged(); invalidate(); }

    @Override public void setPressed(boolean pressed) {
        boolean changed = pressed != isPressed();
        super.setPressed(pressed);
        if (!changed) return;
        animate().cancel();
        if (!isShown()) {
            setScaleX(1);
            setScaleY(1);
            return;
        }
        if (pressed) {
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            setScaleX(.95f);
            setScaleY(.95f);
        } else {
            animate().scaleX(1).scaleY(1).setDuration(100).start();
        }
    }

    void label(String value) {
        if (label.equals(value)) return;
        label = value;
        symbol = TouchStyle.symbol(label);
        setContentDescription(value);
        if (getWidth() > 0) measureLabel(getWidth(), getHeight());
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        boolean lit = isSelected() || isPressed();
        rect.set(stroke, stroke, getWidth()-stroke, getHeight()-stroke);
        paint.setShader(lit ? pushed : normal);
        paint.setStyle(Paint.Style.FILL);
        c.drawRoundRect(rect, radius, radius, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(stroke);
        paint.setColor(lit ? 0xffffdf7c : action ? 0xffc69447 : 0xffa47c46);
        c.drawRoundRect(rect, radius, radius, paint);
        paint.setColor(lit ? 0x66ffe9ab : 0x36daac57);
        rect.inset(2*stroke, 2*stroke);
        c.drawRoundRect(rect, radius*.8f, radius*.8f, paint);
        if (icon != null) {
            paint.setColor(0xffffffff);
            c.drawBitmap(icon, null, art, paint);
        } else if (symbol != null) {
            paint.setColor(lit ? TouchStyle.CREAM : ink);
            paint.setStrokeWidth(1.7f);
            c.save();
            c.translate(art.left, art.top);
            c.scale(art.width()/24, art.height()/24);
            c.drawPath(symbol, paint);
            c.restore();
        }
        if (caption.isEmpty()) return;
        paint.setStyle(Paint.Style.FILL);
        paint.setTextSize(textSize);
        paint.setColor(0xff100906);
        c.drawText(caption, center, baseline+stroke, paint);
        paint.setColor(lit || action ? TouchStyle.CREAM : ink);
        c.drawText(caption, center, baseline, paint);
    }
}
