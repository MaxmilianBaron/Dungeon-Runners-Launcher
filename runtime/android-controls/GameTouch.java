package com.termux.x11;

/** One gesture owns the pointer. The two sticks and the skill keys use separate views. */
final class GameTouch {
    static final int HOLD_MS = 380;
    interface Pointer {
        void move(int x, int y);
        void click(int button);
        void drag(boolean down);
    }

    /** Hold only the click edge until the game has used the new pointer position.
     * Cancel on a map change or stall instead of clicking a different panel. */
    static final class PointerFrame {
        static final int CANCEL=-1, WAIT=0, READY=1;
        private long started;
        private int epoch,frame;
        void bind(long now,int zone,int tick){
            started=now; epoch=zone; frame=tick;
        }
        int state(long now,int zone,int tick){
            long time=now-started;
            if (zone!=epoch || time<0 || time>950) return CANCEL;
            if (zone==0) return READY;
            int sampled=tick-frame;
            // Do not queue a click on top of a stopped game. A slow but live
            // client can take two 350-450 ms frames to sample the new aim.
            if(sampled<0 || (sampled==0 && time>700))return CANCEL;
            // The frame in progress may have sampled the old X11 cursor before
            // Android delivered ACTION_DOWN. Wait for one complete input cycle.
            // Signed subtraction also covers a wrapped 32-bit frame counter.
            return time>=32 && sampled>=2 ? READY : WAIT;
        }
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
