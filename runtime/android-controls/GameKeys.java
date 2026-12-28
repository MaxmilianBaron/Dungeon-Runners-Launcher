package com.termux.x11;

// UI-thread only. Each shortcut owns its release callback for the life of the controls.
final class GameKeys {
    interface Sink { void send(int code, boolean down); }
    private final Sink sink;
    private final GameMouse.Scheduler scheduler;
    private final java.util.HashMap<Integer, Key> keys = new java.util.HashMap<>();

    GameKeys(Sink sink, GameMouse.Scheduler scheduler) {
        this.sink = sink;
        this.scheduler = scheduler;
    }

    private final class Key implements Runnable {
        final int code;
        boolean down, timed;

        Key(int code) { this.code = code; }

        @Override public void run() {
            if (!timed) return;
            timed = false;
            release();
        }

        void release() {
            if (!down) return;
            if (timed) scheduler.cancel(this);
            down = timed = false;
            sink.send(code, false);
        }
    }

    boolean press(int code, boolean timed) {
        Key key = keys.get(code);
        if (key == null) {
            key = new Key(code);
            keys.put(code, key);
        }
        if (key.down) return false;
        key.down = true;
        key.timed = timed;
        sink.send(code, true);
        if (timed && key.timed) scheduler.post(key, 180);
        return true;
    }

    void release(int code) {
        Key key = keys.get(code);
        if (key != null && !key.timed) key.release();
    }

    void releaseAll() {
        for (Key key : keys.values()) key.release();
    }
}
