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
        require(!status.areaStalled(55), "early restart");
        health(status, 60, 45000, 0);
        require(status.areaStalled(60), "frozen window with constant CPU");
        require(!status.areaStalled(71), "stale sample");
        health(status, 65, 45000, 1);
        require(!status.areaStalled(65), "recovered between polls");

        for (int signal = 0; signal < 5; signal++) {
            status = loading(root);
            for (int t = 0; t <= 75; t += 5) {
                if (signal == 4 && t > 20 && t < 50) continue;
                health(status, t, signal == 0 ? 123 + t : signal == 1 ? -1 : 123,
                    signal == 2 ? -1 : signal == 3 && t == 30 ? 1 : 0);
            }
            require(!status.areaStalled(75), "changing or missing observations " + signal);
        }

        status = loading(root);
        for (int t = 0; t <= 60; t += 5) health(status, t, 80, 0);
        Path file = root.resolve("game/logs/DungeonRunners.log");
        Files.writeString(file, "3:\t*** Compiling shader effects/2.0/Other.fx\n", StandardOpenOption.APPEND);
        require(!status.areaStalled(60), "changed stage");
        Files.writeString(file, "4:\tZoneLoadTime: 123. Test\n5:\t*** Compiling shader effects/2.0/Hud.fx\n", StandardOpenOption.APPEND);
        status.details();
        for (int t = 65; t <= 140; t += 5) health(status, t, 95, 0);
        require(!status.areaStalled(140) && !status.preparingShaders(), "gameplay shader outside a load");
        String report = report(status);
        require(report.contains("World entered: yes") && !GraphicsRecovery.stalled(report), "saved report after entry");

        status = loading(root);
        for (int t = 0; t <= 60; t += 5) health(status, t, 99, 0);
        Files.delete(file);
        require(!status.areaStalled(60), "missing log");
    }

    private static String report(RuntimeStatus status) {
        return "Runtime\nProfile: arm64-v8a\nRenderer: Vulkan (VirGL/ANGLE)\nStage: Running game\n" + status.details();
    }

    private static void checkTransitions(Path root) throws Exception {
        String zone = "12/01 12:00:00.000\t123:\tZoneClient::EnterLoading ";
        String start = zone + "Starting load of TestArea.\r\n";
        String ready = zone + "Finished load of TestArea.\r\n";
        String complete = zone + "ZoneLoadTime: 50.  Zone TestArea\r\n";
        String shader = "10:\t*** Compiling shader effects/2.0/ZonePortal.fx\r\n";
        Path log = root.resolve("game/logs/DungeonRunners.log");
        Files.writeString(log, start + ready + shader);
        RuntimeStatus status = new RuntimeStatus(root.resolve("game").toFile(), root.resolve("reports").toFile(), 0);
        require(status.details().contains("Area load: initial"), "native initial load");
        require(!status.retryPending(false) && status.retryPending(true), "one retry per unfinished load");
        for (int t = 0; t <= 60; t += 5) health(status, t, 200, 0);
        require(status.areaStalled(60) && GraphicsRecovery.stalled(report(status)), "initial frozen scene");
        Files.writeString(log, complete + shader, StandardOpenOption.APPEND);
        require(!status.areaStalled(60) && !status.retryPending(true), "completion cancels pending recovery");
        require(status.details().contains("Zone load completed (50 ms)"), "native completion");

        Files.writeString(log, start + ready + shader, StandardOpenOption.APPEND);
        require(!status.areaStalled(61) && !GraphicsRecovery.stalled(report(status)), "old samples after teleport");
        for (int t = 65; t <= 125; t += 5) health(status, t, 200, 0);
        require(status.areaStalled(125), "teleport stall");
        String saved = report(status);
        require(saved.contains("Area load: transition") && !saved.contains("TestArea")
            && GraphicsRecovery.stalled(saved), "post-login report");
        String legacy = saved.replace("Area load: transition\nArea stalled: yes\n", "");
        require(!GraphicsRecovery.stalled(legacy), "ambiguous legacy in-game report");
        require(GraphicsRecovery.stalled(legacy.replace("World entered: yes\n", "")), "legacy first load");

        // The last shader and CPU value can be identical across a round trip.
        Files.writeString(log, complete + start + ready + shader, StandardOpenOption.APPEND);
        require(!status.areaStalled(125) && !GraphicsRecovery.stalled(report(status)), "same stage in a new area");
        for (int t = 130; t <= 190; t += 5) {
            health(status, t, 200, 0);
            Files.writeString(log, "11:\tUnrelated message\r\n", StandardOpenOption.APPEND);
            require(status.areaStalled(t) == (t == 190), "unrelated log activity during transfer");
        }
        Files.writeString(log, complete.substring(0, complete.length() - 3), StandardOpenOption.APPEND);
        require(!status.areaStalled(190), "partial completion before detach");
        Files.writeString(log, complete.substring(complete.length() - 3), StandardOpenOption.APPEND);
        require(status.details().contains("Area load: idle"), "split completion");
        Files.writeString(log, start, StandardOpenOption.APPEND);
        require(status.details().contains("Loading zone data"), "teleport data stage");
        for (int t = 195; t <= 255; t += 5) health(status, t, 210, 0);
        require(status.areaStalled(255) && GraphicsRecovery.stalled(report(status)), "stall before zone data ready");
        Files.writeString(log, ready, StandardOpenOption.APPEND);
        require(!status.areaStalled(255), "data became ready");
        for (int t = 260; t <= 320; t += 5) health(status, t, 210, 0);
        require(status.areaStalled(320), "cached shaders");
        status.resetObservations();
        require(!status.areaStalled(320) && !GraphicsRecovery.stalled(report(status)), "paused game");
        Files.writeString(log, "12:\t" + "x".repeat(70000) + "\n" + start + ready + complete, StandardOpenOption.APPEND);
        require(status.details().contains("Area load: idle"), "large log");
        Files.writeString(log, start + ready);
        require(status.details().contains("Area load: transition"), "truncated log");
        for (int t = 325; t <= 385; t += 5) health(status, t, 240, 0);
        Files.writeString(log, "14:\t" + "x".repeat(200) + "\n" + shader);
        require(!status.areaStalled(385) && status.details().contains("Area load: idle"), "replaced log");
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
        require(GraphicsRecovery.retry(true, true, true, false) == GraphicsRecovery.Mode.SOFTWARE_ONCE, "last GPU option exhausted");
        require(GraphicsRecovery.retry(true, true, true, true) == GraphicsRecovery.Mode.DEFAULT, "avoid software restart loop");
        require(GraphicsRecovery.retry(true, false, false, false) == GraphicsRecovery.Mode.DEFAULT, "software");
        require(GraphicsRecovery.strictMemory("arm64-v8a", sync, "Automatic"), "stronger ordering");
        require(!GraphicsRecovery.strictMemory("armeabi-v7a", sync, "Automatic"), "Box86 unchanged");
        require(!GraphicsRecovery.strictMemory("arm64-v8a", GraphicsRecovery.Mode.DEFAULT, "Automatic"), "healthy device");
        var recovery = new GraphicsRecovery(root.toFile());
        String hash = "ab".repeat(32);
        recovery.remember(GraphicsRecovery.Mode.SOFTWARE_ONCE, hash);
        require(recovery.select("arm64-v8a", hash) == GraphicsRecovery.Mode.DEFAULT, "software choice not persisted");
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
            checkTransitions(root);
            checkModes(root);
            checkRetiringProcess(root);
        } finally {
            try (var files = Files.walk(root)) {
                for (Path path : files.sorted(Comparator.reverseOrder()).toList()) Files.deleteIfExists(path);
            }
        }
        System.out.println("PASS: initial load, area transfers, current stage, retry limit, Android profiles and retired session events");
    }
}
