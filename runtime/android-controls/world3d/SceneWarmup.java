package com.termux.x11;

import java.io.IOException;

/**
 * Builds the optional material and character indexes alongside the launcher.
 * The scene can only attach to a complete index for this launch. Restarting
 * Play must never leave two writers using the same temporary files.
 */
final class SceneWarmup implements AutoCloseable {
    interface Job { void run() throws IOException; }

    private enum State { RUNNING, READY, FAILED, CLOSED }
    private static final Object WRITER = new Object();
    private final Thread worker;
    private volatile State state = State.RUNNING;

    SceneWarmup(Job materials, Job poses) {
        worker = new Thread(() -> run(materials, poses), "scene-index");
        worker.setDaemon(true);
        worker.setPriority(Thread.NORM_PRIORITY - 1);
        try {
            worker.start();
        } catch (IllegalThreadStateException | SecurityException | OutOfMemoryError unavailable) {
            // The caller already runs outside the UI thread.
            run(materials, poses);
        }
    }

    private boolean running() {
        return state == State.RUNNING && !Thread.currentThread().isInterrupted();
    }

    private void run(Job materials, Job poses) {
        boolean done = false;
        try {
            synchronized (WRITER) {
                if (!running()) return;
                materials.run();
                if (!running()) return;
                poses.run();
                done = running();
            }
        } catch (IOException | RuntimeException | LinkageError | OutOfMemoryError unavailable) {
            // The original client still presents while the native layer is inactive.
        } finally {
            synchronized (this) {
                if (state == State.RUNNING) state = done ? State.READY : State.FAILED;
            }
        }
    }

    boolean ready() { return state == State.READY; }
    boolean failed() { return state == State.FAILED; }

    @Override public synchronized void close() {
        if (state == State.CLOSED) return;
        state = State.CLOSED;
        worker.interrupt();
    }
}
