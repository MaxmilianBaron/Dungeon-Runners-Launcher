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
        require(!status.stableWorld(), "first entry needs a checkpoint");
        status.publish("Runtime", "Running game", file.getParent().toFile());
        require(status.stableWorld(), "allow coalescing during normal gameplay");
        Files.writeString(file, "6:\tStarting load of A\n7:\tZoneLoadTime: 123\n", StandardOpenOption.APPEND);
        require(!status.stableWorld(), "record even a teleport completed between polls");
        status.publish("Runtime", "Running game", file.getParent().toFile());
        require(status.stableWorld(), "checkpoint for completed teleport");
        Files.writeString(file, "8:\tStarting load of B\n", StandardOpenOption.APPEND);
        require(!status.stableWorld(), "do not defer while loading");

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
        require(status.claimLoadAction(0, true) == RuntimeStatus.LoadAction.NONE, "no early retry");
        for (int t = 0; t <= 60; t += 5) health(status, t, 200, 0);
        require(status.areaStalled(60) && GraphicsRecovery.stalled(report(status)), "initial frozen scene");
        Files.writeString(log, complete + shader, StandardOpenOption.APPEND);
        require(status.claimLoadAction(60, true) == RuntimeStatus.LoadAction.NONE, "completion cancels pending recovery");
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

    private static void checkUncertainHistory(Path root) throws IOException {
        String start = "0:\tStarting load of A\n", data = "1:\tFinished load of A\n";
        Path log = root.resolve("game/logs/DungeonRunners.log");
        for (String text : List.of(data, start + start, "x".repeat(68000) + "\n" + start, "replace")) {
            RuntimeStatus status = loading(root);
            if (text.equals("replace")) Files.writeString(log, start + data);
            else {
                Files.writeString(log, text);
                status = new RuntimeStatus(root.resolve("game").toFile(), root.resolve("reports").toFile(), 0);
            }
            status.details();
            for (int t = 0; t <= 60; t += 5) health(status, t, 22, 0);
            require(status.claimLoadAction(60, true) == RuntimeStatus.LoadAction.REFRESH, "uncertain history");
        }
        RuntimeStatus replacement = loading(root);
        for (int t = 0; t <= 60; t += 5) health(replacement, t, 90, 0);
        require(replacement.claimLoadAction(60, false) == RuntimeStatus.LoadAction.REFRESH, "no second restart");
    }

    private static void checkLiveTransfers(Path root) throws Exception {
        Process process = new ProcessBuilder(Path.of(System.getProperty("java.home"), "bin", "java").toString(),
            "-cp", System.getProperty("java.class.path"), AndroidLoadingCheck.class.getName(), "travel").start();
        try {
            List<String> events = Collections.synchronizedList(new ArrayList<>());
            RuntimeSession session = new RuntimeSession(process, events::add);
            session.begin("play", root.resolve("travel.log").toFile());
            RuntimeStatus status = loading(root);
            Path log = root.resolve("game/logs/DungeonRunners.log");
            String complete = "2:\tZoneClient::EnterLoading ZoneLoadTime: 123\n";
            Files.writeString(log, complete, StandardOpenOption.APPEND);
            for (int i = 0; i < 2; i++) {
                Files.writeString(log, "3:\tZoneClient::EnterLoading Starting load of A\n", StandardOpenOption.APPEND);
                require(status.details().contains("Area load: transition"), "in-game transfer");
                int now = 100 * i;
                for (int t = now; t <= now + 60; t += 5) health(status, t, 220, 0);
                require(session.handleStall(status, now + 60, true, () -> false) == RuntimeStatus.LoadAction.NONE, "background");
                require(session.handleStall(status, now + 60, true, () -> true) == RuntimeStatus.LoadAction.REFRESH, "keep game");
                health(status, now + 65, 220, 0);
                require(session.handleStall(status, now + 65, true, () -> true) == RuntimeStatus.LoadAction.NONE, "one refresh");
                Files.writeString(log, "4:\tFinished load of A\n" + complete, StandardOpenOption.APPEND);
                require(status.details().contains("Loads completed after refresh request: " + (i + 1)), "resumed");
                session.sendAction(i + 1);
            }
            session.finishInput();
            require(session.await(10000) && session.result() == 0, "travel process result");
            session.join();
            require(process.waitFor(5, TimeUnit.SECONDS) && process.exitValue() == 0, "same process");
            require(events.equals(List.of("AARDVARK_TOUCH_RESULT 1", "AARDVARK_TOUCH_RESULT 1",
                "AARDVARK_GAME_EXITED 0")), "input and exit still connected");
        } finally { process.destroyForcibly(); }
    }

    private static void checkPackageRecovery(Path root) throws Exception {
        String hash = "45".repeat(32);
        String auto = "Automatic";
        RuntimeStatus status = loading(root);
        Path log = root.resolve("game/logs/DungeonRunners.log");
        Files.writeString(log, "3:\tZoneLoadTime: 50\n4:\tZoneClient::EnterLoading Starting load of A.\n"
            + "5:\tFILE_ERROR: PackageReader::MemReader::Open(8:Test.dds):  Failed to map view of file. LastWinError: (998:Test)\n"
            + "6:\tZoneClient::EnterLoading Finished load of A.\n", StandardOpenOption.APPEND);
        require(status.details().contains("Area load: transition") && status.packageMappingFailed(), "package fault during transfer");
        for (int time = 0; time <= 45; time += 5) health(status, time, 150, 0);
        require(!status.areaStalled(45), "package selection must not shorten the live timeout");
        String frozen = "Runtime\nGraphics setting: Automatic\nRendering setting: Automatic\nTexture profile: Original\n"
            + "Client SHA256: " + hash + "\nArea loading retries: 1\nStage: Running game\n" + status.details();
        for (String id : List.of("arm64-v8a", "armeabi-v7a", "x86_64")) {
            File base = Files.createDirectory(root.resolve(id)).toFile();
            GraphicsRecovery recovery = new GraphicsRecovery(base);
            String report = "Runtime\nProfile: " + id + "\nRenderer: software\n" + frozen;
            for (String other : List.of(
                    report.replace("998", "none recorded"),
                    report.replace("Area loading retries: 1", "Area loading retries: 0"),
                    report.replace("Area load: transition", "Area load: idle"),
                    report.replace("45s ui_thread_cpu_ms=150", "45s ui_thread_cpu_ms=151"),
                    report.replace("20s ui_thread_cpu_ms=150", "20s ui_thread_cpu_ms=-1"),
                    report.replace("window_response=0", "window_response=1"),
                    report.replace("Texture profile: Original", "Texture profile: compact"),
                    report.replace("Graphics setting: Automatic", "Graphics setting: Hardware"),
                    report.replace("Client SHA256: ", "Client SHA256: wrong"),
                    "Runtime\n[renderer.log]\n" + report))
                require(!recovery.compactPackage(id, hash, auto, auto, other), "healthy or unrelated report for " + id);
            require(recovery.compactPackage(id, hash, auto, auto, "", report.replace("\n", "\r\n")), "automatic compact profile " + id);
            require(new GraphicsRecovery(base).compactPackage(id, hash, auto, auto), "retained package " + id);
            require(!recovery.compactPackage(id, hash, "Hardware", auto, report), "explicit graphics");
            require(!recovery.compactPackage(id, hash, auto, "Performance", report), "explicit rendering");
            require(!recovery.compactPackage(id, "37".repeat(32), auto, auto), "different game");
            require(!recovery.compactPackage("other", hash, auto, auto, report), "different runtime");
        }
        for (int t = 50; t <= 60; t += 5) health(status, t, 150, 0);
        require(status.claimLoadAction(60, true) == RuntimeStatus.LoadAction.REFRESH, "never replace the running transfer");
        String first = "Runtime\nProfile: arm64-v8a\nRenderer: OpenGL ES (VirGL/native)\n"
            + frozen.substring(0, frozen.indexOf("Game progress:")).replace("retries: 1", "retries: 0") + status.details();
        require(new GraphicsRecovery(root.toFile()).compactPackage("arm64-v8a", hash, auto, auto, first),
            "confirmed stall with mapping error on a hardware renderer");
        status.resetObservations();
        String paused = first.replace("Area stalled: yes", "Area stalled: no");
        require(new GraphicsRecovery(Files.createDirectory(root.resolve("paused")).toFile())
            .compactPackage("arm64-v8a", hash, auto, auto, paused), "saved full wait after focus loss");
        require(!status.areaStalled(60), "saved samples cannot restart a background game");
        Files.writeString(log, "7:\tZoneLoadTime: 50\n8:\tZoneClient::EnterLoading Starting load of B.\n",
            StandardOpenOption.APPEND);
        require(status.details().contains("Area load: transition") && !status.packageMappingFailed(), "old area error cleared");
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
            RuntimeStatus status = loading(root);
            for (int t = 0; t <= 60; t += 5) health(status, t, 11, 0);
            health(status, 61, 12, 1);
            require(session.handleStall(status, 61, true, () -> true) == RuntimeStatus.LoadAction.NONE, "late progress");
            for (int t = 65; t <= 125; t += 5) health(status, t, 12, 0);
            require(session.handleStall(status, 125, true, () -> true) == RuntimeStatus.LoadAction.RETRY_INITIAL, "initial retry");
            require(session.handleStall(status, 125, true, () -> true) == RuntimeStatus.LoadAction.NONE, "duplicate retry");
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

    private static void checkPendingCopy(Path root) throws Exception {
        byte[] bytes = new byte[262147];
        new Random(7).nextBytes(bytes);
        Path source = Files.write(root.resolve("source.bin"), bytes);
        Path pending = root.resolve("copy.pending");
        var digest = java.security.MessageDigest.getInstance("SHA-256");
        long length = RuntimeFiles.copyPending(source.toFile(), pending.toFile(), digest);
        require(length == bytes.length && Files.mismatch(source, pending) == -1, "multi-block copy");
        require(Arrays.equals(digest.digest(), digest.digest(bytes)), "copy checksum");
        try {
            Thread.currentThread().interrupt();
            RuntimeFiles.copyPending(source.toFile(), pending.toFile(), null);
            throw new AssertionError("interrupted copy continued");
        } catch (InterruptedIOException expected) {
            require(Thread.currentThread().isInterrupted(), "lost interrupt");
        } finally { Thread.interrupted(); }
        require(RuntimeFiles.copyPending(source.toFile(), pending.toFile(), null) == bytes.length
            && Files.mismatch(source, pending) == -1, "retry without checksum");
    }

    public static void main(String[] args) throws Exception {
        if (args.length > 0) {
            var commands = new BufferedReader(new InputStreamReader(System.in));
            require("play".equals(commands.readLine()), "one login session");
            if (args[0].equals("travel")) {
                for (int i = 1; i <= 2; i++) {
                    require(commands.read() == '@' && commands.read() == i, "refresh and fresh input only");
                    System.out.println("AARDVARK_TOUCH_RESULT 1");
                }
            }
            require(commands.read() == -1, "unexpected commands");
            System.out.println("AARDVARK_GAME_EXITED 0");
            System.out.println("AARDVARK_SESSION_DONE play 0");
            return;
        }
        Path root = Files.createTempDirectory("loading-check-");
        try {
            checkPendingCopy(root);
            checkProgress(root);
            checkTransitions(root);
            checkUncertainHistory(root);
            checkLiveTransfers(root);
            checkPackageRecovery(root);
            checkModes(root);
            checkRetiringProcess(root);
        } finally {
            try (var files = Files.walk(root)) {
                for (Path path : files.sorted(Comparator.reverseOrder()).toList()) Files.deleteIfExists(path);
            }
        }
        System.out.println("PASS: initial retry, live transfers, input continuity, incomplete logs, compact package recovery, Android profiles and exit events");
    }
}
