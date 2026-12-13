package com.termux.x11;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

final class GamePad extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final GameMovement movement;
    private final boolean camera;
    private int pointer = -1;
    private float x, y;

    GamePad(Context context, boolean turns, GameMovement.Sink sink) {
        super(context);
        camera = turns;
        movement = new GameMovement(sink);
        setContentDescription(turns ? "Camera turn and zoom" : "Movement pad");
        setFocusable(false);
        paint.setTextAlign(Paint.Align.CENTER);
    }

    void release() {
        if (pointer == -1) return;
        pointer = -1;
        x = y = 0;
        movement.releaseAll();
        invalidate();
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            if (!hasWindowFocus()) return false;
            pointer = event.getPointerId(0);
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL
            || action == MotionEvent.ACTION_POINTER_UP && event.getPointerId(event.getActionIndex()) == pointer) {
            release();
            return true;
        }
        int index = event.findPointerIndex(pointer);
        if (index < 0) { release(); return true; }
        float radius = Math.max(1, getWidth() * .38f);
        x = (event.getX(index) - getWidth() / 2f) / radius;
        y = (event.getY(index) - getHeight() / 2f) / radius;
        float length = (float) Math.sqrt(x*x + y*y);
        if (length > 1) { x /= length; y /= length; }
        movement.update(x, y);
        invalidate();
        return true;
    }

    @Override protected void onDraw(Canvas c) {
        float mid = getWidth() / 2f, outer = mid - 2;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.rgb(25, 19, 13));
        c.drawCircle(mid, mid, outer, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(1, mid * .021f));
        paint.setColor(0xffac7f42);
        c.drawCircle(mid, mid, outer, paint);
        paint.setColor(0xffe6be76);
        float a = mid * .12f, b = mid * .73f;
        for (int i = 0; i < 4; i++) {
            c.save();
            c.rotate(i * 90, mid, mid);
            if (camera && i % 2 == 0) {
                c.drawLine(mid - a, mid - b, mid + a, mid - b, paint);
                if (i == 0) c.drawLine(mid, mid - b - a, mid, mid - b + a, paint);
            } else {
                c.drawLine(mid - a, mid - b + a, mid, mid - b, paint);
                c.drawLine(mid, mid - b, mid + a, mid - b + a, paint);
            }
            c.restore();
        }
        paint.setStyle(Paint.Style.FILL);
        if (pointer == -1) {
            paint.setTextSize(mid * .192f);
            paint.setFakeBoldText(true);
            c.drawText(camera ? "Camera" : "Move", mid, mid - (paint.ascent() + paint.descent()) / 2, paint);
            paint.setFakeBoldText(false);
        } else {
            paint.setColor(0xffdba854);
            c.drawCircle(mid + x * mid * .53f, mid + y * mid * .53f, mid * .28f, paint);
        }
    }
}
