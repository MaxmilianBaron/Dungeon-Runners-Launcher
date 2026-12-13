package com.termux.x11;

/** Per-session decisions. Only fresh samples confirmed by the game can attack. */
final class CombatAssist {
    static final int BEGIN = 12, ATTACK = 9;
    final int request;
    private final boolean basic;
    private final int slots, interval;
    private int nextSlot, lastX, lastY;
    private long nextAction;
    private boolean useBasic;

    CombatAssist(boolean health, boolean mana, boolean basic, int slots, int interval) {
        this.basic = basic;
        this.slots = slots & 255;
        this.interval = Math.max(450, Math.min(2000, interval));
        request = 4 + (health ? 1 : 0) + (mana ? 2 : 0) + (basic || this.slots != 0 ? 4 : 0);
    }

    static int x(int sample) { return sample & 1023; }
    static int y(int sample) { return (sample >> 10) & 1023; }
    static boolean valid(int sample) {
        return sample == 0 || (sample >>> 21 == 0 && x(sample) >= 16 && x(sample) < 784 &&
                y(sample) >= 42 && y(sample) < 524);
    }

    int decide(int sample, long now) {
        if (sample == 0 || !valid(sample) || request < 8) {
            lastX = lastY = 0;
            return 0;
        }
        boolean steady = lastX != 0 && Math.abs(lastX - x(sample)) <= 20 && Math.abs(lastY - y(sample)) <= 20;
        lastX = x(sample);
        lastY = y(sample);
        if (!steady || (sample & (1 << 20)) == 0 || now < nextAction) return 0;
        nextAction = now + interval;
        if (basic && (slots == 0 || useBasic)) {
            useBasic = false;
            return ATTACK;
        }
        for (int i = 0; i < 8; ++i) {
            int slot = nextSlot;
            nextSlot = (nextSlot + 1) & 7;
            if ((slots & (1 << slot)) != 0) {
                useBasic = basic;
                return slot + 1;
            }
        }
        return 0;
    }
}
