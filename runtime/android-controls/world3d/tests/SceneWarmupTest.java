package com.termux.x11;

import java.io.IOException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.locks.LockSupport;

public final class SceneWarmupTest {
    private static void waitFor(CountDownLatch latch) {
        try {
            if (!latch.await(5, TimeUnit.SECONDS)) throw new AssertionError("wait timeout");
        } catch (InterruptedException stopped) { Thread.currentThread().interrupt(); }
    }

    private static void finish(SceneWarmup job) {
        long start = System.nanoTime();
        while (!job.ready() && !job.failed()) {
            if (System.nanoTime() - start > 5_000_000_000L) throw new AssertionError("index timeout");
            LockSupport.parkNanos(100_000);
        }
    }

    public static void main(String[] args) {
        AtomicInteger order = new AtomicInteger();
        CountDownLatch materials = new CountDownLatch(1);
        CountDownLatch release = new CountDownLatch(1);
        try (SceneWarmup job = new SceneWarmup(() -> {
            assert order.compareAndSet(0, 1);
            materials.countDown();
            waitFor(release);
        }, () -> { assert order.compareAndSet(1, 2); })) {
            waitFor(materials);
            assert !job.ready() && !job.failed();
            release.countDown();
            finish(job);
            assert job.ready() && order.get() == 2;
        }
        try (SceneWarmup job = new SceneWarmup(() -> { throw new IOException("test"); }, order::incrementAndGet)) {
            finish(job);
            assert job.failed() && !job.ready() && order.get() == 2;
        }

        // A non-interruptible native reader may finish after a rapid Play restart.
        // Another launch must not enter the writer or publish the old scene.
        for (int i = 0; i < 80; i++) {
            CountDownLatch entered = new CountDownLatch(1);
            CountDownLatch gate = new CountDownLatch(1);
            order.set(0);
            SceneWarmup old = new SceneWarmup(() -> {
                order.set(1);
                entered.countDown();
                while (gate.getCount() != 0) {
                    try {
                        if (!gate.await(5,TimeUnit.SECONDS)) throw new AssertionError("gate timeout");
                    } catch (InterruptedException ignored) { /* Model native file I/O. */ }
                }
                order.set(2);
            }, () -> order.set(-1));
            waitFor(entered);
            old.close();
            old.close();
            SceneWarmup cancelled = new SceneWarmup(() -> order.set(-2), () -> order.set(-3));
            cancelled.close();
            try (SceneWarmup next = new SceneWarmup(() -> {
                if (!order.compareAndSet(2, 3)) throw new IOException("concurrent writer");
            }, () -> { assert order.compareAndSet(3, 4); })) {
                assert !next.ready() && !old.ready() && !cancelled.ready();
                gate.countDown();
                finish(next);
                assert next.ready() && order.get() == 4 && !old.ready() && !cancelled.ready();
            }
        }
        System.out.println("Scene index: ordered loads, I/O failure and 80 cancelled/restarted writers passed.");
    }
}
