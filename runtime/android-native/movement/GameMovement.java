package com.termux.x11;

final class GameMovement {
    static { System.loadLibrary("world3d"); }
    interface Sink { void send(int direction, boolean down); }
    private final Sink sink;
    private int held;
    private static native int directions(float x, float y, int held);
    private static native long sample(float x, float y, int width, int held);

    GameMovement(Sink sink) { this.sink = sink; }
    int stick(float x, float y, int width) {
        long point = sample(x, y, width, held);
        apply((int)(point >>> 32));
        return (int)point;
    }
    void update(float x, float y) { apply(directions(x, y, held)); }
    void releaseAll() { apply(0); }
    private void apply(int next) {
        int changed = held ^ next;
        if (changed == 0) return;
        held = next;
        for (int i = 0; i < 4; ++i)
            if ((changed & ~next & (1 << i)) != 0) sink.send(i, false);
        for (int i = 0; i < 4; ++i)
            if ((changed & next & (1 << i)) != 0) sink.send(i, true);
    }
}
