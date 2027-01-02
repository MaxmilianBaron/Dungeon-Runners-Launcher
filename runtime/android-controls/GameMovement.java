package com.termux.x11;

final class GameMovement {
    interface Sink { void send(int direction, boolean down); }
    private final Sink sink;
    private final boolean[] held = new boolean[4];
    private static native long sample(float x, float y, int width, int held);
    private static native int directions(float x, float y, int held);
    private static boolean loadInput() {
        try {
            System.loadLibrary("world3d");
            return directions(0, 0, 0) == 0 && sample(0, 0, 0, 0) == 0;
        } catch (LinkageError unavailable) {
            return false;
        }
    }
    private static final boolean NATIVE = loadInput();

    private int mask() {
        return (held[0] ? 1 : 0) | (held[1] ? 2 : 0) | (held[2] ? 4 : 0) | (held[3] ? 8 : 0);
    }

    GameMovement(Sink sink) { this.sink = sink; }

    // Java-only builds use the same event contract as the native input module.
    int stick(float px, float py, int width) {
        if (width <= 0 || width > 32768) { releaseAll(); return 0; }
        if (NATIVE) {
            long point = sample(px, py, width, mask());
            apply((int)(point >>> 32));
            return (int)point;
        }
        float radius = Math.max(1, width * .38f);
        float x = (px - width * .5f) / radius;
        float y = (py - width * .5f) / radius;
        float squared = x*x + y*y;
        if (!Float.isFinite(squared)) { releaseAll(); return 0; }
        if (squared > 1) {
            float length = (float)Math.sqrt(squared);
            x /= length;
            y /= length;
        }
        update(x,y);
        return (Math.round(y * width * .24f) << 16) | (Math.round(x * width * .24f) & 0xffff);
    }

    void update(float x, float y) {
        if (NATIVE) { apply(directions(x, y, mask())); return; }
        boolean moving = held[0] || held[1] || held[2] || held[3];
        if (!Float.isFinite(x) || !Float.isFinite(y) || x * x + y * y < (moving ? 0.04f : 0.0784f)) { releaseAll(); return; }
        float horizontalThreshold = held[2] || held[3] ? 0.363970f : moving ? 0.466308f : 0.414214f;
        float verticalThreshold = held[0] || held[1] ? 0.363970f : moving ? 0.466308f : 0.414214f;
        boolean horizontal = Math.abs(x) >= Math.abs(y) * horizontalThreshold;
        boolean vertical = Math.abs(y) >= Math.abs(x) * verticalThreshold;
        int next = (vertical && y < 0 ? 1 : 0) | (vertical && y > 0 ? 2 : 0)
            | (horizontal && x < 0 ? 4 : 0) | (horizontal && x > 0 ? 8 : 0);
        apply(next);
    }

    private void apply(int next) {
        for (int i = 0; i < held.length; i++)
            if (held[i] && (next & 1 << i) == 0) { held[i] = false; sink.send(i, false); }
        for (int i = 0; i < held.length; i++)
            if (!held[i] && (next & 1 << i) != 0) { held[i] = true; sink.send(i, true); }
    }

    void releaseAll() { apply(0); }
}
