package com.termux.x11;

/** One gesture owns the pointer. The two sticks and the skill keys use separate views. */
final class GameTouch {
    static final int HOLD_MS = 380;
    interface Pointer {
        void move(int x, int y);
        void click(int button);
        void drag(boolean down);
    }

    private final Pointer pointer;
    private int startX, startY, lastX, lastY;
    private long started;
    private boolean down, dragging, secondary, aiming;

    GameTouch(Pointer pointer) { this.pointer = pointer; }

    void begin(int x, int y, long time, boolean rightClick) {
        cancel();
        down = true;
        secondary = rightClick;
        started = time;
        lastX = startX = x;
        lastY = startY = y;
        pointer.move(x, y);
    }

    void aim() {
        if (down && !dragging) aiming = true;
    }

    void move(int x, int y, long time, boolean beyondSlop) {
        if (!down) return;
        if (time - started >= HOLD_MS) aim();
        if (!dragging && !aiming) {
            if (!beyondSlop) return;
            if (secondary) { aiming = true; }
            else {
                dragging = true;
                pointer.move(startX, startY);
                pointer.drag(true);
            }
        }
        if (lastX == x && lastY == y) return;
        lastX = x; lastY = y;
        pointer.move(x, y);
    }

    void end(int x, int y, long time, boolean beyondSlop) {
        if (!down) return;
        move(x, y, time, beyondSlop);
        if (!dragging && !aiming) pointer.click(secondary ? 3 : 1);
        cancel();
    }

    void cancel() {
        if (dragging) pointer.drag(false);
        dragging = down = secondary = aiming = false;
    }
}
