package com.termux.x11;

final class GameMouse {
    interface Sink { void send(int button, boolean down, boolean relative); }
    interface Scheduler {
        void post(Runnable action, int delay);
        void cancel(Runnable action);
    }

    private final Sink sink;
    private final Scheduler scheduler;
    private final Runnable[] pending = new Runnable[4];
    private final boolean[] relative = new boolean[4];

    GameMouse(Sink sink, Scheduler scheduler) { this.sink = sink; this.scheduler = scheduler; }

    void click(int button, boolean mode) {
        click(button, mode, 180);
    }

    void attack(boolean right) {
        // The game processes a held side-slot action on its interaction tick.
        click(right ? 3 : 1, false, 360);
    }

    interface FrameClock {
        int frameStamp();
        int zone();
    }

    void tap(int button, FrameClock frames) {
        if (frames == null || frames.zone() == 0) click(button, false);
        else schedule(button, false, 80, frames);
    }

    private void click(int button, boolean mode, int duration) {
        schedule(button, mode, duration, null);
    }

    private void schedule(int button, boolean mode, int duration, FrameClock frames) {
        if (button < 1 || button > 3 || pending[button] != null) return;
        relative[button] = mode;
        // The game samples button state once per client frame. The first
        // frame may already have passed the input stage. Never turn a tap
        // into a long press, even if the device or a location stalls.
        Runnable release = new Runnable() {
            final int zone = frames == null ? 0 : frames.zone();
            final int down = frames == null ? 0 : frames.frameStamp();
            int retries;
            @Override public void run() {
                if (pending[button] != this) return;
                int passed=frames==null?2:frames.frameStamp()-down;
                // Keep a single edge alive through one late sampling cycle.
                // No retries of the click itself, and no extension on a stall.
                int bound=passed==1?23:17;
                if (frames!=null && frames.zone()==zone && passed>=0 && passed<2 && retries<bound) {
                    retries++;
                    scheduler.post(this, 16);
                    return;
                }
                pending[button] = null;
                sink.send(button, false, mode);
            }
        };
        pending[button] = release;
        sink.send(button, true, mode);
        scheduler.post(release, duration);
    }

    void event(int button) {
        if (button < 1 || button > 3) return;
        Runnable action = pending[button];
        pending[button] = null;
        if (action != null) scheduler.cancel(action);
    }

    void releaseAll() {
        for (int button = 1; button <= 3; button++) {
            if (pending[button] == null) continue;
            event(button);
            sink.send(button, false, relative[button]);
        }
    }
}
