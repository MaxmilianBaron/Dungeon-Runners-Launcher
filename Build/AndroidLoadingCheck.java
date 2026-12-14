package com.termux.x11;

import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.TimeUnit;

public final class AndroidLoadingCheck {
    private static void require(boolean ok, String reason) {
        if (!ok) throw new AssertionError(reason);
    }

    private static void health(RuntimeStatus status, long time, int cpu, int response) {
        require(status.sample("AARDVARK_GAME_HEALTH " + cpu + " 500000 -1 " + response, time), "health sample");
    }

    private static RuntimeStatus loading(Path root) throws IOException {
        Path file = Files.createDirectories(root.resolve("game/logs")).resolve("DungeonRunners.log");
        Files.writeString(file, "0:\tStarting load of Test\n1:\tFinished load of Test\n2:\t*** Compiling shader effects/2.0/Test.fx\n");
        RuntimeStatus status = new RuntimeStatus(root.resolve("game").toFile(), root.resolve("reports").toFile(), 0);
        require(status.details().contains("Preparing shader Test.fx"), "progress");
        return status;
    }

    private static void checkProgress(Path root) throws Exception {
        RuntimeStatus status = loading(root);
        for (int i = 0; i <= 55; i += 5) health(status, i, 45000, 0);
        require(!status.firstLoadStalled(55), "early restart");
        health(status, 60, 45000, 0);
        require(status.firstLoadStalled(60), "frozen window with constant CPU");
        require(!status.firstLoadStalled(71), "stale sample");
        health(status, 65, 45000, 1);
        require(!status.firstLoadStalled(65), "recovered between polls");

        for (int signal = 0; signal < 5; signal++) {
            status = loading(root);
            for (int t = 0; t <= 75; t += 5) {
                if (signal == 4 && t > 20 && t < 50) continue;
                health(status, t, signal == 0 ? 123 + t : signal == 1 ? -1 : 123,
                    signal == 2 ? -1 : signal == 3 && t == 30 ? 1 : 0);
            }
            require(!status.firstLoadStalled(75), "changing or missing observations " + signal);
        }

        status = loading(root);
        for (int t = 0; t <= 60; t += 5) health(status, t, 80, 0);
        Path file = root.resolve("game/logs/DungeonRunners.log");
        Files.writeString(file, "3:\t*** Compiling shader effects/2.0/Other.fx\n", StandardOpenOption.APPEND);
        require(!status.firstLoadStalled(60), "changed stage");
        Files.writeString(file, "4:\tZoneLoadTime: 123. Test\n5:\tFinished load of Next\n", StandardOpenOption.APPEND);
        status.details();
        for (int t = 65; t <= 140; t += 5) health(status, t, 95, 0);
        require(!status.firstLoadStalled(140), "already entered the world");
        String report = "Runtime\nProfile: arm64-v8a\nRenderer: Vulkan (VirGL/ANGLE)\nStage: Running game\n" + status.details();
        require(report.contains("World entered: yes") && !GraphicsRecovery.stalled(report), "saved report after entry");
        require(GraphicsRecovery.stalled(report.replace("World entered: yes\n", "")), "previous launcher report");

        status = loading(root);
        for (int t = 0; t <= 60; t += 5) health(status, t, 99, 0);
        Files.delete(file);
        require(!status.firstLoadStalled(60), "missing log");
    }

    private static void checkModes(Path root) {
        require(GraphicsRecovery.automatic("arm64-v8a", "Automatic", "Automatic"), "ARM64 auto");
        for (String id : List.of("armeabi-v7a", "x86_64"))
            require(!GraphicsRecovery.automatic(id, "Automatic", "Automatic"), "unaffected ABI");
        require(!GraphicsRecovery.automatic("arm64-v8a", "Software", "Automatic"), "manual graphics");
        require(!GraphicsRecovery.automatic("arm64-v8a", "Automatic", "Performance"), "manual queue");
        GraphicsRecovery.Mode sync = GraphicsRecovery.retry(false, false, true, false);
        require(sync == GraphicsRecovery.Mode.SYNCHRONOUS, "initial fallback");
        require(GraphicsRecovery.retry(true, false, true, false) == GraphicsRecovery.Mode.NATIVE, "second profile");
        require(GraphicsRecovery.retry(true, false, true, true) == GraphicsRecovery.Mode.DEFAULT, "retry limit");
        require(GraphicsRecovery.retry(true, true, true, false) == GraphicsRecovery.Mode.DEFAULT, "avoid identical retry");
        require(GraphicsRecovery.retry(true, false, false, false) == GraphicsRecovery.Mode.DEFAULT, "software");
        require(GraphicsRecovery.strictMemory("arm64-v8a", sync, "Automatic"), "stronger ordering");
        require(!GraphicsRecovery.strictMemory("armeabi-v7a", sync, "Automatic"), "Box86 unchanged");
        require(!GraphicsRecovery.strictMemory("arm64-v8a", GraphicsRecovery.Mode.DEFAULT, "Automatic"), "healthy device");
        var recovery = new GraphicsRecovery(root.toFile());
        String hash = "ab".repeat(32);
        recovery.remember(sync, hash);
        require(new GraphicsRecovery(root.toFile()).select("arm64-v8a", hash) == sync, "mode persistence");
        require(recovery.select("arm64-v8a", "dc".repeat(32)) == GraphicsRecovery.Mode.DEFAULT, "other client");
    }

    private static void checkRetiringProcess(Path root) throws Exception {
        Process process = new ProcessBuilder(Path.of(System.getProperty("java.home"), "bin", "java").toString(),
            "-cp", System.getProperty("java.class.path"), AndroidLoadingCheck.class.getName(), "fixture").start();
        try {
            List<String> events = Collections.synchronizedList(new ArrayList<>());
            RuntimeSession session = new RuntimeSession(process, events::add);
            session.begin("play", root.resolve("game.log").toFile());
            require(!session.detachForRetry(() -> false), "late progress must cancel retry");
            require(session.detachForRetry(() -> true), "detach stalled session");
            require(!session.detachForRetry(() -> true), "duplicate retry");
            try {
                session.sendAction(1);
                throw new AssertionError("input accepted during retry");
            } catch (IOException expected) { }
            session.finishInput();
            require(session.await(10000) && session.result() == 0, "old game exit");
            session.join();
            require(process.waitFor(5, TimeUnit.SECONDS) && process.exitValue() == 0, "old game stopped");
            require(events.isEmpty(), "old game closed the new session");
        } finally { process.destroyForcibly(); }
    }

    public static void main(String[] args) throws Exception {
        if (args.length > 0) {
            var commands = new BufferedReader(new InputStreamReader(System.in));
            require("play".equals(commands.readLine()) && commands.read() == -1, "commands");
            System.out.println("AARDVARK_GAME_EXITED 0");
            System.out.println("AARDVARK_SESSION_DONE play 0");
            return;
        }
        Path root = Files.createTempDirectory("loading-check-");
        try {
            checkProgress(root);
            checkModes(root);
            checkRetiringProcess(root);
        } finally {
            try (var files = Files.walk(root)) {
                for (Path path : files.sorted(Comparator.reverseOrder()).toList()) Files.deleteIfExists(path);
            }
        }
        System.out.println("PASS: initial load, live progress, retry limit, Android profiles and retired session events");
    }
}
