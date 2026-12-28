package com.termux.x11;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.HapticFeedbackConstants;
import android.view.View;

/** Measure text, icons and borders only when content or bounds change. */
final class GameTile extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF rect = new RectF(), inset = new RectF(), art = new RectF();
    private final Bitmap icon;
    private final boolean skill, action;
    private final float density;
    private String label, caption;
    private boolean docked;
    private TouchGlyph symbol;
    private final Rect bounds = new Rect();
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
        symbol = TouchGlyph.forAction(label);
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
        rect.set(stroke, stroke, w-stroke, h-stroke);
        inset.set(rect);
        inset.inset(2*stroke, 2*stroke);
        measureLabel(w, h);
    }

    void docked(boolean value) {
        if (docked == value) return;
        docked = value;
        if (action || skill) { invalidate(); return; }
        if (getWidth() > 0) measureLabel(getWidth(), getHeight());
        invalidate();
    }

    private void measureLabel(int w, int h) {
        if (action) {
            // Reserve room for both the mouse and the letter even in the compact rail.
            boolean wide = w >= h * 1.12f;
            float side = Math.min(w, h) * (wide ? .53f : .49f);
            caption = label;
            paint.setTextSize(100);
            paint.getTextBounds(label, 0, label.length(), bounds);
            float scale = Math.min(h*(wide ? .39f : .30f)/Math.max(1,bounds.height()),
                    w*.29f/Math.max(1,bounds.width()));
            textSize = scale*100;
            float gap = Math.min(w,h)*.062f;
            float x = wide ? (w - bounds.width()*scale - gap)*.5f : w*.5f;
            float y = wide ? h*.5f : (h - bounds.height()*scale - gap)*.5f;
            art.set(x-side/2, y-side/2, x+side/2, y+side/2);
            alignCaption(wide ? (w+side+gap)*.5f : w*.5f, wide ? h*.5f : (h+side+gap)*.5f);
            return;
        }
        float inner = Math.max(1, w - 9*stroke);
        boolean picture = icon != null || symbol != null;
        float size = Math.min(h * (skill ? .57f : .36f), (skill ? 29 : 17)*density);
        float side = picture ? Math.min(Math.min(w,h)*.58f, (icon == null ? 21 : 28)*density) : 0;
        float space = picture ? 3*density : 0;
        paint.setTextSize(size);
        float width = paint.measureText(label);
        float scale = Math.min(1, (inner - side - space) / Math.max(1,width));
        caption = label;
        if (picture && (docked || scale*size < 12*density)) {
            caption = "";
            side = Math.min(Math.min(w,h)*.73f, (icon == null ? 32 : 34)*density);
            space = width = 0;
            scale = 1;
        }
        textSize = size*scale;
        float start = (w - side - space - width*scale)/2;
        art.set(start, (h-side)/2, start+side, (h+side)/2);
        if (!caption.isEmpty()) alignCaption((w+side+space)/2, h*.5f);
    }

    // Ink bounds keep serif digits and mixed-case labels optically centred.
    private void alignCaption(float x, float y) {
        paint.setTextSize(textSize);
        paint.getTextBounds(caption, 0, caption.length(), bounds);
        center = x + paint.measureText(caption)*.5f - bounds.exactCenterX();
        baseline = y - bounds.exactCenterY();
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
        symbol = TouchGlyph.forAction(label);
        setContentDescription(value);
        if (getWidth() > 0) measureLabel(getWidth(), getHeight());
        invalidate();
    }

    private void drawMouse(Canvas c) {
        c.save();
        c.translate(art.centerX(), art.centerY());
        c.scale(art.width()/32, art.height()/32);
        paint.setStyle(Paint.Style.FILL);
        for (int sign = -1; sign <= 1; sign += 2) {
            paint.setColor(0xffffd78d);
            c.drawCircle(sign*9, -6, 6.7f, paint);
            paint.setColor(0xffdb7560);
            c.drawCircle(sign*9, -6, 4.4f, paint);
        }
        paint.setColor(0xffffe2a8);
        c.drawOval(-11, -9, 11, 12, paint);
        paint.setColor(0xfffff0ce);
        c.drawOval(-7, 3, 7, 12, paint);
        for (int sign = -1; sign <= 1; sign += 2) {
            float x = sign*4.9f;
            paint.setColor(0xff311914);
            c.drawCircle(x, 0, 2.25f, paint);
            paint.setColor(0xffffffff);
            c.drawCircle(x-.6f, -.7f, .8f, paint);
            paint.setStrokeWidth(1.25f);
            paint.setColor(0xffffd78d);
            c.drawLine(sign*9, 4, sign*15, 2, paint);
            c.drawLine(sign*9, 6, sign*14, 8, paint);
        }
        paint.setColor(0xff49211d);
        c.drawOval(-2.5f, 3, 2.5f, 6.8f, paint);
        c.restore();
    }

    @Override protected void onDraw(Canvas c) {
        boolean lit = isSelected() || isPressed();
        // Only shrink the artwork. The whole cell remains a touch target.
        if (docked) c.scale(.94f, .94f, getWidth()*.5f, getHeight()*.5f);
        paint.setShader(lit ? pushed : normal);
        paint.setAlpha(docked && !lit ? (action ? 240 : 215) : 255);
        paint.setStyle(Paint.Style.FILL);
        c.drawRoundRect(rect, radius, radius, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(stroke);
        paint.setColor(lit ? 0xffffdf7c : action ? 0xffd69a47 : 0xffaa7e40);
        c.drawRoundRect(rect, radius, radius, paint);
        paint.setColor(lit ? 0x88ffe9ab : 0x38daac57);
        paint.setStrokeWidth(stroke*.68f);
        c.drawRoundRect(inset, radius*.8f, radius*.8f, paint);
        if (action) drawMouse(c);
        else if (icon != null) {
            paint.setColor(0xffffffff);
            c.drawBitmap(icon, null, art, paint);
        } else if (symbol != null) {
            c.save();
            c.translate(art.left, art.top);
            c.scale(art.width()/32, art.height()/32);
            symbol.draw(c, paint);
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
