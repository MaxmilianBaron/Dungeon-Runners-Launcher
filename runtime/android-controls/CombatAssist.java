package com.termux.x11;

/** Per-session decisions. Only fresh samples confirmed by the game can attack. */
final class CombatAssist {
    static final int BEGIN = 12, ATTACK = 9, CONFIRM = 10, RIGHT = 11, CANCEL_AIM = 13, STOP = -1, LATE = -2;
    static final int READY = 1 << 20, PICKER = 1 << 21;
    final int request;
    private final boolean left, right;
    private final int slots, interval;
    private int nextSlot, lastX, lastY, lateSamples;
    private long nextAction, skillStarted, cancellingUntil;
    private boolean useSide, nextRight, awaitingSkill, confirmed;

    CombatAssist(boolean health, boolean mana, boolean left, int slots, int interval) {
        this(health, mana, left, false, slots, interval);
    }

    CombatAssist(boolean health, boolean mana, boolean left, boolean right, int slots, int interval) {
        this.left = left;
        this.right = right;
        this.slots = slots & 255;
        this.interval = Math.max(450, Math.min(2000, interval));
        request = 4 + (health ? 1 : 0) + (mana ? 2 : 0) + (left || right || this.slots != 0 ? 4 : 0);
    }

    static int x(int sample) { return sample & 1023; }
    static int y(int sample) { return (sample >> 10) & 1023; }
    static boolean late(int sample, long elapsed) {
        return sample == LATE || (valid(sample) && (elapsed < 0 || elapsed > (sample == 0 ? 650 : 350)));
    }
    static boolean valid(int sample) {
        return sample == 0 || sample == PICKER || (sample >>> 22 == 0 && x(sample) >= 16 && x(sample) < 784 &&
                y(sample) >= 42 && y(sample) < 524);
    }

    void forgetPoint() { lastX = lastY = 0; }

    // Slow frames are not a lost session. Drop the point, keep polling the
    // foreground client for supplies and require a fresh lock to resume.
    int retryDelay(boolean begin) {
        forgetPoint();
        lateSamples = Math.min(4, lateSamples + 1);
        if (begin && lateSamples == 4) return STOP;
        return lateSamples < 3 ? 60 : 140;
    }

    int decide(int sample, long now) {
        if (!valid(sample)) return STOP;
        lateSamples = 0;
        boolean picker = (sample & PICKER) != 0;
        // The last enemy can die while a hotkey is in flight. Cancel only
        // our own verified picker once, then wait for the normal cursor.
        if (picker) {
            if (!awaitingSkill) return STOP;
            if (cancellingUntil != 0) return now > cancellingUntil ? STOP : 0;
            long age = now - skillStarted;
            if (age > 3000 || (x(sample) == 0 && age >= 1800)) {
                forgetPoint();
                cancellingUntil = now + 1500;
                nextAction = now + 190;
                return CANCEL_AIM;
            }
        } else if (confirmed || cancellingUntil != 0 || now >= nextAction) {
            awaitingSkill = confirmed = false;
            cancellingUntil = 0;
        }
        if (request < 8 || x(sample) == 0) {
            forgetPoint();
            return 0;
        }
        boolean steady = lastX != 0 && Math.abs(lastX - x(sample)) <= 12 && Math.abs(lastY - y(sample)) <= 12;
        lastX = x(sample);
        lastY = y(sample);
        if (!steady || (sample & READY) == 0) return 0;
        // A targeted hotkey arms a second game cursor. Confirm it once,
        // independent of the cadence of the next attack or skill.
        if (picker) {
            if (confirmed) return 0;
            confirmed = true;
            nextAction = Math.max(nextAction, now + 190);
            return CONFIRM;
        }
        if (now < nextAction) return 0;
        nextAction = now + interval;
        if ((left || right) && (slots == 0 || useSide)) {
            useSide = false;
            boolean secondary = right && (!left || nextRight);
            nextRight = !secondary;
            return secondary ? RIGHT : ATTACK;
        }
        for (int i = 0; i < 8; ++i) {
            int slot = nextSlot;
            nextSlot = (nextSlot + 1) & 7;
            if ((slots & (1 << slot)) != 0) {
                useSide = left || right;
                awaitingSkill = true;
                skillStarted = now;
                return slot + 1;
            }
        }
        return 0;
    }

    int delay(int sample, int action) {
        if (action == ATTACK || action == RIGHT) return 370;
        if (action == CONFIRM || action == CANCEL_AIM) return 190;
        if (request < 8 || sample == 0) return 210;
        return action > 0 || (sample & READY) == 0 || awaitingSkill ? 60 : 100;
    }
}
