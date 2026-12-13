package com.termux.x11;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;

/** Fixed-size touch target in a side rail. No allocations in the rendering loop. */
final class GameTile extends View {
    private static final int GOLD = 0xfff2cd7a;
    private static final int CREAM = 0xffffe8b3;
    private static final Typeface FACE = Typeface.create("serif", Typeface.BOLD);
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF rect = new RectF();
    private String label;
    private final Bitmap icon;
    private final boolean skill, action;
    private Shader normal, pushed;
    private float textSize;

    GameTile(Context context, String label, String description, Bitmap icon, boolean skill, boolean action) {
        super(context);
        this.label = label;
        this.icon = icon;
        this.skill = skill;
        this.action = action;
        setContentDescription(description);
        setClickable(true);
        setFocusable(false);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(FACE);
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        int upper = action ? 0xff73301b : skill ? 0xff3f2918 : 0xff372a1d;
        int lower = action ? 0xff330d08 : skill ? 0xff1d100b : 0xff15100d;
        normal = new LinearGradient(0, 0, 0, h, upper, lower, Shader.TileMode.CLAMP);
        pushed = new LinearGradient(0, 0, 0, h, 0xff945726, 0xff482009, Shader.TileMode.CLAMP);
        measureLabel(w, h);
    }

    private void measureLabel(int w, int h) {
        paint.setTextSize(100);
        textSize = Math.min(Math.max(1, w - 12) * 100f / paint.measureText(label),
                h * (icon != null ? .22f : skill ? .48f : .31f));
    }

    @Override protected void drawableStateChanged() { super.drawableStateChanged(); invalidate(); }

    void label(String value) {
        if (label.equals(value)) return;
        label = value;
        setContentDescription(value);
        if (getWidth() > 0) measureLabel(getWidth(), getHeight());
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight(), s = Math.min(w, h);
        boolean lit = isSelected() || isPressed();
        float stroke = Math.max(1.5f, s * .021f), r = .1f * s;
        rect.set(stroke, stroke, w - stroke, h - stroke);
        paint.setShader(lit ? pushed : normal);
        paint.setStyle(Paint.Style.FILL);
        c.drawRoundRect(rect, r, r, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(stroke);
        paint.setColor(lit ? 0xffffdf7c : action ? 0xffc48d48 : 0xff986d37);
        c.drawRoundRect(rect, r, r, paint);
        paint.setColor(lit ? 0x55ffe9ab : 0x2affd177);
        paint.setStrokeWidth(1);
        rect.inset(stroke * 1.6f, stroke * 1.6f);
        c.drawRoundRect(rect, r * .8f, r * .8f, paint);
        paint.setStyle(Paint.Style.FILL);
        if (icon != null) {
            float side = s * .60f;
            rect.set((w - side) / 2, h * .35f - side/2, (w + side)/2, h * .35f + side/2);
            paint.setColor(Color.WHITE);
            c.drawBitmap(icon, null, rect, paint);
        }
        paint.setTextSize(textSize);
        float y = (icon != null ? .78f : .49f) * h - (paint.ascent() + paint.descent()) / 2;
        paint.setColor(0xff100906);
        c.drawText(label, w / 2, y + stroke, paint);
        paint.setColor(lit || action ? CREAM : GOLD);
        c.drawText(label, w / 2, y, paint);
    }
}
