package com.termux.x11;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;

final class GamePad extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final GameMovement movement;
    private final boolean camera;
    private final Path symbol;
    private Shader knob;
    private int pointer = -1;
    private int dx, dy;

    GamePad(Context context, boolean turns, GameMovement.Sink sink) {
        super(context);
        camera = turns;
        symbol = TouchStyle.symbol(camera ? "Camera" : "Move");
        movement = new GameMovement(sink);
        setContentDescription(turns ? "Camera turn and zoom" : "Movement pad");
        setFocusable(false);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        release();
        if (w > 0) knob = new RadialGradient(0, -.04f*w, .25f*w, 0xff906436, 0xff301d0d, Shader.TileMode.CLAMP);
    }

    void release() {
        if (pointer == -1) return;
        pointer = -1;
        dx = dy = 0;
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
        int point = movement.stick(event.getX(index), event.getY(index), getWidth());
        int nextX = (short)point, nextY = point >> 16;
        if (dx != nextX || dy != nextY || action == MotionEvent.ACTION_DOWN) {
            dx = nextX;
            dy = nextY;
            postInvalidateOnAnimation();
        }
        return true;
    }

    @Override protected void onDraw(Canvas c) {
        float mid = getWidth() / 2f, outer = mid - Math.max(2f, mid*.018f);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(pointer == -1 ? 0xca20150b : 0xe12a1a0e);
        c.drawCircle(mid, mid, outer, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(1, mid * .021f));
        paint.setColor(0xd8bc925a);
        c.drawCircle(mid, mid, outer, paint);
        paint.setColor(0x55d79d49);
        paint.setStrokeWidth(Math.max(1, mid * .012f));
        c.drawCircle(mid,mid,outer*.94f,paint);
        paint.setStrokeWidth(Math.max(1.4f, mid * .026f));
        paint.setColor(0xffe6be76);
        float a = mid * .12f, b = mid * .73f;
        for (int i = 0; i < 4; i++) {
            c.save();
            c.rotate(i * 90, mid, mid);
            int along = i % 2 == 0 ? dy : dx;
            boolean active = (i == 0 || i == 3 ? -along : along) > mid*.12f;
            paint.setColor(active ? 0xfffff1b3 : 0xffe6be76);
            if (camera && i % 2 == 0) {
                c.drawLine(mid - a, mid - b, mid + a, mid - b, paint);
                if (i == 0) c.drawLine(mid, mid - b - a, mid, mid - b + a, paint);
            } else {
                c.drawLine(mid - a, mid - b + a, mid, mid - b, paint);
                c.drawLine(mid, mid - b, mid + a, mid - b + a, paint);
            }
            c.restore();
        }
        paint.setColor(0xff624327);
        c.drawCircle(mid, mid, mid*.52f, paint);
        c.save();
        c.translate(mid+dx, mid+dy);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xffffffff);
        paint.setShader(knob);
        c.drawCircle(0, 0, mid*.46f, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(pointer == -1 ? 0xffbc904d : TouchStyle.CREAM);
        c.drawCircle(0, 0, mid*.46f, paint);
        c.scale(mid/42, mid/42);
        c.translate(-12,-12);
        paint.setColor(TouchStyle.CREAM);
        paint.setStrokeWidth(1.7f);
        c.drawPath(symbol, paint);
        c.restore();
    }
}
