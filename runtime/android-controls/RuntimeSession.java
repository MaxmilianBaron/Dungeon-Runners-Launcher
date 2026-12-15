package com.termux.x11;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

final class RuntimeSession {
    private static final Set<String> ACTIONS = new HashSet<>(Arrays.asList("initialize", "check", "extract", "install", "shaders", "graphics", "measure", "play"));
    private final Process process;
    private final Consumer<String> events;
    private final Object monitor = new Object();
    private final Thread reader;
    private Step step;
    private boolean ended;
    private boolean inputClosed;
    private boolean detached;
    private IOException failure;

    RuntimeSession(Process process, Consumer<String> events) {
        this.process = process;
        this.events = events;
        reader = new Thread(this::capture, "dungeon-session-output");
        reader.start();
    }

    void begin(String action, File log) throws IOException {
        if (!ACTIONS.contains(action)) throw new IllegalArgumentException("Invalid runtime action.");
        synchronized (monitor) {
            if (step != null && step.result == null) throw new IllegalStateException("A runtime action is already running.");
            if (ended || inputClosed || !process.isAlive()) throw new IOException("The game runtime stopped before " + action + ".");
            step = new Step(action, log);
            try (FileOutputStream output = new FileOutputStream(log)) { output.getFD().sync(); }
            process.getOutputStream().write((action + "\n").getBytes(StandardCharsets.US_ASCII));
            process.getOutputStream().flush();
        }
    }

    boolean await(long milliseconds) throws IOException, InterruptedException {
        long until = System.nanoTime() + milliseconds * 1000000;
        synchronized (monitor) {
            if (step == null) throw new IllegalStateException("No runtime action is running.");
            while (step.result == null) {
                if (failure != null) throw failure;
                if (ended) throw new IOException("The game runtime stopped during " + step.action + ".");
                long remaining = until - System.nanoTime();
                if (remaining <= 0) return false;
                monitor.wait(Math.max(1, remaining / 1000000));
            }
            return true;
        }
    }

    int result() {
        synchronized (monitor) {
            if (step == null || step.result == null) throw new IllegalStateException("The runtime action has not finished.");
            return step.result;
        }
    }

    String output() {
        synchronized (monitor) { return step == null ? "" : new String(step.bytes(), StandardCharsets.UTF_8); }
    }

    void sendAction(int action) throws IOException {
        if (action < 1 || action > 12) throw new IllegalArgumentException("Invalid game control.");
        synchronized (monitor) {
            if (ended || inputClosed || step == null || !step.action.equals("play") || step.result != null)
                throw new IOException("Game controls are not ready.");
            process.getOutputStream().write(action);
            process.getOutputStream().flush();
        }
    }

    void finishInput() throws IOException {
        synchronized (monitor) {
            inputClosed = true;
            process.getOutputStream().close();
        }
    }

    // Serialize the decision with exit events and writes to the play pipe.
    // A refresh is independent of the touch request/reply protocol.
    RuntimeStatus.LoadAction handleStall(RuntimeStatus status, long nowSeconds,
                                          boolean allowInitialRetry, BooleanSupplier foreground) {
        synchronized (monitor) {
            if (ended || inputClosed || failure != null || step == null || !step.action.equals("play")
                || step.result != null || !process.isAlive() || !foreground.getAsBoolean())
                return RuntimeStatus.LoadAction.NONE;
            RuntimeStatus.LoadAction action = status.claimLoadAction(nowSeconds, allowInitialRetry);
            if (action == RuntimeStatus.LoadAction.RETRY_INITIAL) {
                detached = inputClosed = true;
            } else if (action == RuntimeStatus.LoadAction.REFRESH) {
                try {
                    process.getOutputStream().write('@');
                    process.getOutputStream().flush();
                } catch (IOException ignored) {
                    // A missing control channel must not close a live game.
                }
            }
            return action;
        }
    }

    void join() throws InterruptedException { reader.join(3000); }

    private void capture() {
        byte[] line = new byte[1024];
        int length = 0;
        boolean clipped = false;
        try (InputStream input = process.getInputStream()) {
            byte[] block = new byte[8192]; int count;
            while ((count = input.read(block)) != -1) {
                synchronized (monitor) {
                    for (int i = 0; i < count; i++) {
                        boolean recording = step != null && step.result == null;
                        if (!clipped && length == line.length && block[i] != '\n') {
                            if (recording) step.append(line, length);
                            clipped = true;
                        }
                        if (clipped) {
                            if (recording) step.append(block[i]);
                        } else if (block[i] == '\n') {
                            int chars = length > 0 && line[length-1] == '\r' ? length-1 : length;
                            String event = new String(line, 0, chars, StandardCharsets.ISO_8859_1);
                            if (recording && !event.startsWith("AARDVARK_TOUCH_AIM ")) {
                                step.append(line, length);
                                step.append((byte)'\n');
                            }
                            accept(event);
                        } else line[length++] = block[i];
                        if (block[i] == '\n') { length = 0; clipped = false; }
                    }
                    if (step != null) step.publish(false);
                }
            }
        } catch (IOException error) {
            synchronized (monitor) { failure = error; }
        } finally {
            synchronized (monitor) {
                if (step != null) {
                    if (!clipped && length != 0 && step.result == null) step.append(line, length);
                    step.publish(true);
                }
                ended = true;
                monitor.notifyAll();
            }
        }
    }

    private void accept(String line) {
        if (step == null || step.result != null) return;
        String prefix = "AARDVARK_SESSION_DONE " + step.action + " ";
        if (line.startsWith(prefix)) {
            String code = line.substring(prefix.length());
            if (!code.matches("[0-9]{1,3}")) return;
            int result = Integer.parseInt(code);
            if (result > 255) return;
            step.publish(true);
            step.result = result;
            monitor.notifyAll();
        } else if (!detached && step.action.equals("play") && line.startsWith("AARDVARK_")) {
            events.accept(line);
            if (line.startsWith("AARDVARK_GAME_")) step.publish(true);
        }
    }

    private static final class Step {
        final String action;
        final File log;
        final byte[] ring = new byte[262144];
        int position, length;
        boolean dirty;
        long published;
        Integer result;

        Step(String action, File log) { this.action = action; this.log = log; }
        void append(byte value) {
            ring[position] = value;
            position = (position + 1) % ring.length;
            length = Math.min(ring.length, length + 1);
            dirty = true;
        }
        void append(byte[] line, int count) {
            int first = Math.min(count, ring.length - position);
            System.arraycopy(line, 0, ring, position, first);
            System.arraycopy(line, first, ring, 0, count - first);
            position = (position + count) % ring.length;
            length = Math.min(ring.length, length + count);
            dirty = true;
        }
        byte[] bytes() {
            byte[] value = new byte[length];
            if (length < ring.length) System.arraycopy(ring, 0, value, 0, length);
            else {
                System.arraycopy(ring, position, value, 0, ring.length - position);
                System.arraycopy(ring, 0, value, ring.length - position, position);
            }
            return value;
        }
        void publish(boolean force) {
            long now = System.nanoTime();
            if (!force && (!dirty || now - published < 2000000000L)) return;
            try (FileOutputStream output = new FileOutputStream(log)) {
                if (length == ring.length) output.write(ring, position, length - position);
                output.write(ring, 0, position);
                dirty = false;
            }
            catch (IOException ignored) { }
            published = now;
        }
    }
}
