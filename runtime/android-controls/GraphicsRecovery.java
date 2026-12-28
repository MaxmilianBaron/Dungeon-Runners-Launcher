package com.termux.x11;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class GraphicsRecovery {
    enum Mode { DEFAULT, SYNCHRONOUS, NATIVE, SOFTWARE_ONCE }
    // Both the retained report and live observations use the same test. A
    // long wall-clock pause, missing counters or a busy shader compiler alone
    // are not evidence of a hang.
    static final class Stall {
        private long start, last, cpu;
        private int count;

        void reset() { count = 0; }

        void observe(long time, long currentCpu, boolean unresponsive) {
            if (!unresponsive || currentCpu < 0 || time < 0) { reset(); return; }
            if (count == 0 || currentCpu != cpu || time <= last || time - last > 15) {
                start = time;
                count = 0;
            }
            cpu = currentCpu;
            last = time;
            count++;
        }

        boolean stalled() { return unchangedFor(60); }
        boolean unchangedFor(long seconds) { return count >= 10 && last - start >= seconds; }
        boolean recent(long now) { return stalled() && now >= last && now - last <= 10; }
    }

    static boolean automatic(String profile, String graphics, String rendering) {
        return "arm64-v8a".equals(profile) && automaticSettings(graphics, rendering);
    }

    static boolean automaticSettings(String graphics, String rendering) {
        return "Automatic".equals(graphics) && "Automatic".equals(rendering);
    }

    static Mode retry(boolean synchronous, boolean nativeGpu, boolean gpu, boolean alreadyRetried) {
        if (alreadyRetried || !gpu) return Mode.DEFAULT;
        if (!synchronous) return Mode.SYNCHRONOUS;
        return nativeGpu ? Mode.SOFTWARE_ONCE : Mode.NATIVE;
    }

    static boolean strictMemory(String profile, Mode mode, String rendering) {
        return "arm64-v8a".equals(profile) && (mode != Mode.DEFAULT || "Compatibility".equals(rendering));
    }

    private static final Pattern SAMPLE = Pattern.compile("^([0-9]{1,10})s ui_thread_cpu_ms=(-1|[0-9]{1,16}) working_kib=-?[0-9]+ private_kib=-?[0-9]+ window_response=(-1|0|1)\\r?$", Pattern.MULTILINE);
    private final File marker;
    private final File nativeGpu;
    private final File legacySoftware;
    private final File compact;

    GraphicsRecovery(File base) {
        marker = new File(base, "graphics-serial-arm64");
        nativeGpu = new File(base, "graphics-native-arm64");
        legacySoftware = new File(base, "graphics-software-arm64");
        compact = new File(base, "compact-package");
    }

    // The guest is a 32-bit process even on phones with plenty of physical
    // RAM. A package mapping failure can recur across different renderers.
    boolean compactPackage(String profile, String clientHash, String graphics, String rendering, String... reports) {
        if (!automaticSettings(graphics, rendering) || !clientHash.matches("[0-9a-f]{64}")) return false;
        if (matches(compact, profile + "\n" + clientHash + "\n")) return true;
        for (String text : reports) {
            if (text == null || text.length() > 24576) continue;
            String report = text.replace("\r\n", "\n");
            int tail = report.indexOf("\n[");
            if (tail >= 0) report = report.substring(0, tail) + "\n";
            if (!report.contains("\nProfile: " + profile + "\n")
                    || !report.contains("\nClient SHA256: " + clientHash + "\n")
                    || !report.contains("\nStage: Running game\n")
                    || !report.contains("\nGraphics setting: Automatic\n")
                    || !report.contains("\nRendering setting: Automatic\n")
                    || !(report.contains("\nTexture profile: Original\n") || report.contains(" textures, 128px, "))
                    || !report.contains("\nPackage mapping error: 998\n")
                    || !loadingStage(report)) continue;
            boolean knownArea = report.contains("\nArea load: initial\n") || report.contains("\nArea load: transition\n");
            if (!knownArea && (report.contains("\nArea load: ") || report.contains("\nWorld entered: yes\n"))) continue;
            Stall samples = observations(report);
            // A report saved during a second frozen load may precede the
            // full restart threshold. This only changes the next launch.
            // Opening the report takes focus away from the game and can
            // reset the live stall flag. The saved samples still cover the
            // full wait. They may change a future launch, never a live one.
            boolean stalled = samples.stalled();
            boolean secondAttempt = knownArea && report.contains("\nArea loading retries: 1\n")
                && samples.unchangedFor(45);
            if (stalled || secondAttempt) {
                rememberCompact(profile, clientHash);
                return true;
            }
        }
        return false;
    }

    void rememberCompact(String profile, String clientHash) {
        if (clientHash.matches("[0-9a-f]{64}"))
            save(compact, ".compact-package.pending", profile + "\n" + clientHash + "\n");
    }

    Mode select(String profile, String clientHash, String... reports) {
        if (!profile.equals("arm64-v8a") || !clientHash.matches("[0-9a-f]{64}")) return Mode.DEFAULT;
        if (matches(nativeGpu, clientHash + "\n") || matches(legacySoftware, clientHash + "\n")) return Mode.NATIVE;
        boolean serial = matches(marker, clientHash + "\n") || matches(marker, "1\n");
        for (String report : reports) {
            if (report == null || report.length() > 24576) continue;
            report = report.replace("\r\n", "\n");
            if (!report.contains("\nClient SHA256: " + clientHash + "\n") || !stalled(report)) continue;
            if (report.contains("\nGraphics queue: synchronous compatibility\n")) {
                remember(Mode.NATIVE, clientHash);
                return Mode.NATIVE;
            }
            serial = true;
        }
        if (serial) {
            remember(Mode.SYNCHRONOUS, clientHash);
            return Mode.SYNCHRONOUS;
        }
        return Mode.DEFAULT;
    }

    void remember(Mode mode, String clientHash) {
        if (!clientHash.matches("[0-9a-f]{64}")) return;
        if (mode == Mode.SYNCHRONOUS) save(marker, ".graphics-serial.pending", clientHash + "\n");
        if (mode == Mode.NATIVE) save(nativeGpu, ".graphics-native.pending", clientHash + "\n");
    }

    private static boolean matches(File file, String value) {
        try {
            return !Files.isSymbolicLink(file.toPath()) && file.isFile() && file.length() == value.length()
                && new String(Files.readAllBytes(file.toPath()), StandardCharsets.US_ASCII).equals(value);
        } catch (IOException | SecurityException ignored) { return false; }
    }

    private static void save(File file, String pendingName, String value) {
        try {
            File pending = new File(file.getParentFile(), pendingName);
            if (Files.isSymbolicLink(file.toPath()) || Files.isSymbolicLink(pending.toPath()) || file.isDirectory() || pending.isDirectory()) return;
            Files.write(pending.toPath(), value.getBytes(StandardCharsets.US_ASCII));
            Files.move(pending.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException | SecurityException ignored) { }
    }

    static boolean stalled(String report) {
        if (report == null || report.length() > 24576) return false;
        report = report.replace("\r\n", "\n");
        if (!report.contains("\nProfile: arm64-v8a\n") || !report.contains("\nRenderer: Vulkan (VirGL/ANGLE)\n")
            || !report.contains("\nStage: Running game\n")) return false;
        // Legacy reports have no reliable boundary for subsequent area loads.
        // New reports must also confirm that the samples belong to this stage.
        if (report.contains("\nArea load: ")) {
            if (!report.contains("\nArea stalled: yes\n")
                || !(report.contains("\nArea load: initial\n") || report.contains("\nArea load: transition\n"))) return false;
        } else if (report.contains("\nWorld entered: yes\n") || report.contains("\nGame progress: Loading zone data\n")) return false;
        return loadingStage(report) && observations(report).stalled();
    }

    private static boolean loadingStage(String report) {
        return report.contains("\nGame progress: Preparing shader ") || report.contains("\nGame progress: Zone data ready\n")
            || report.contains("\nGame progress: Loading zone data\n");
    }

    private static Stall observations(String report) {
        Matcher samples = SAMPLE.matcher(report);
        Stall counter = new Stall();
        while (samples.find()) {
            counter.observe(Long.parseLong(samples.group(1)), Long.parseLong(samples.group(2)), samples.group(3).equals("0"));
        }
        return counter;
    }
}
