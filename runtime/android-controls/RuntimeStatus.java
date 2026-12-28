package com.termux.x11;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class RuntimeStatus {
    enum LoadAction { NONE, REFRESH, RETRY_INITIAL }
    private static final Pattern SAMPLE = Pattern.compile("AARDVARK_GAME_HEALTH (-1|[0-9]{1,16}) (-1|[0-9]{1,12}) (-1|[0-9]{1,12}) (-1|[01])");
    private static final Pattern SHADER = Pattern.compile("\\*\\*\\* Compiling shader effects/2\\.0/([A-Za-z0-9_]{1,64})\\.fx");
    private static final Pattern COMPLETE = Pattern.compile("ZoneLoadTime: ([0-9]{1,10})");
    private static final String ZONE_PREFIX = "ZoneClient::EnterLoading ";
    private static final String NO_PROGRESS = "No current game progress recorded";
    private static final int LOG_LIMIT = 65536;
    private static final Pattern OBSERVER = Pattern.compile("AARDVARK_GAME_WAIT_STATUS (monitoring|modules|suspend|context|stack|resume|threads|complete|failed) ([0-9]{1,10})");
    private final File game;
    private File observedGame;
    private final long started;
    private final ArrayDeque<String> samples = new ArrayDeque<>();
    private final ArrayDeque<String> waits = new ArrayDeque<>();
    private File currentLog;
    private long waitModified = -1, waitLength = -1;
    private long logModified = -1, logLength = -1;
    private long logOffset;
    private byte[] logAnchor = new byte[0];
    private volatile String progress = NO_PROGRESS;
    private final GraphicsRecovery.Stall loading = new GraphicsRecovery.Stall();
    private boolean enteredWorld, loadingArea, sawStart, uncertainHistory, refreshRequested;
    private long completedLoads, reportedLoads;
    private int refreshes, resumedLoads;
    private String mappingError = "none recorded";
    private String observer = "No status received";
    private final RuntimeReportStore saved;
    private final RuntimeReportStore shared;
    private volatile String latest = "";

    RuntimeStatus(File game, File reports, long started) {
        this.game = game;
        observedGame = game;
        this.started = started;
        saved = new RuntimeReportStore(reports);
        shared = new RuntimeReportStore(new File(game, "logs"));
    }

    String latest() { return latest; }

    synchronized void observeGame(File folder) {
        observedGame = folder;
        resetLog();
    }

    boolean preparingShaders() { return progress.startsWith("Preparing shader "); }

    synchronized void resetObservations() { loading.reset(); }

    // Keep every transition, including a complete teleport between two polls.
    synchronized boolean stableWorld() {
        refreshProgress();
        return currentLog != null && enteredWorld && !loadingArea && completedLoads == reportedLoads;
    }

    synchronized boolean packageMappingFailed() { return "998".equals(mappingError); }

    synchronized boolean areaStalled(long nowSeconds) {
        refreshProgress();
        return loadingArea && loading.recent(nowSeconds);
    }

    // A gap can hide the first ZoneLoadTime. Never turn missing evidence
    // into permission to retire an established game session.
    synchronized LoadAction claimLoadAction(long nowSeconds, boolean allowInitialRetry) {
        if (!areaStalled(nowSeconds) || refreshRequested) return LoadAction.NONE;
        if (allowInitialRetry && sawStart && !uncertainHistory && !enteredWorld)
            return LoadAction.RETRY_INITIAL;
        refreshRequested = true;
        refreshes++;
        return LoadAction.REFRESH;
    }

    synchronized void readWaits(File file) {
        try {
            if (!file.isFile() || file.length() == 0 || file.length() > 16384 || Files.isSymbolicLink(file.toPath())) return;
            long modified = file.lastModified(), length = file.length();
            if (modified == waitModified && length == waitLength) return;
            String text = new String(Files.readAllBytes(file.toPath()), StandardCharsets.US_ASCII);
            if (!text.endsWith("\n")) return;
            waits.clear();
            for (String line : text.split("[\\r\\n]+")) if (line.startsWith("AARDVARK_GAME_WAIT ") || line.startsWith("AARDVARK_GAME_WAIT_STATUS ")) sample(line, 0);
            waitModified = modified; waitLength = length;
        } catch (IOException | SecurityException ignored) { }
    }

    synchronized boolean sample(String event, long elapsedSeconds) {
        Matcher state = OBSERVER.matcher(event);
        if (state.matches()) {
            observer = state.group(1) + " (" + state.group(2) + ")";
            return true;
        }
        if (event.startsWith("AARDVARK_GAME_WAIT ")) {
            if (event.length() > 2048 || !event.matches("AARDVARK_GAME_WAIT (unavailable|(main|worker) [0-9a-f]{8} (ip|stack_candidates)( unavailable|( [A-Za-z0-9_.-]{1,63}\\+[0-9a-f]{8}){1,24}))")) return false;
            waits.addLast(event.substring("AARDVARK_GAME_WAIT ".length()));
            while (waits.size() > 26) waits.removeFirst();
            return true;
        }
        Matcher match = SAMPLE.matcher(event);
        if (!match.matches() || elapsedSeconds < 0) return false;
        if (loadingArea && logOffset == logLength) loading.observe(elapsedSeconds, Long.parseLong(match.group(1)), match.group(4).equals("0"));
        else loading.reset();
        samples.addLast(elapsedSeconds + "s ui_thread_cpu_ms=" + match.group(1) + " working_kib=" + match.group(2)
            + " private_kib=" + match.group(3) + " window_response=" + match.group(4));
        while (samples.size() > 16) samples.removeFirst();
        return true;
    }

    synchronized String details() {
        refreshProgress();
        StringBuilder value = new StringBuilder("Game progress: ").append(progress)
            .append("\nWorld entered: ").append(enteredWorld ? "yes" : "no")
            .append("\nArea load: ").append(loadingArea ? (enteredWorld ? "transition" : "initial") : "idle")
            .append("\nArea stalled: ").append(loadingArea && loading.stalled() ? "yes" : "no")
            .append("\nIn-session refresh requests: ").append(refreshes)
            .append("\nLoads completed after refresh request: ").append(resumedLoads)
            .append("\nPackage mapping error: ").append(mappingError)
            .append("\nWait observer: ").append(observer)
            .append("\nWindow response: 1=yes, 0=no response within 100 ms, -1=unavailable");
        if (samples.isEmpty()) value.append("\nNo game process samples yet");
        else for (String sample : samples) value.append('\n').append(sample);
        if (!waits.isEmpty()) {
            value.append("\nWait snapshot (code addresses only; stack candidates are not a verified call chain):");
            for (String wait : waits) value.append('\n').append(wait);
        }
        return value.toString();
    }

    void publish(String platform, String stage, File logs, String... privatePaths) {
        String status;
        synchronized (this) {
            status = details();
            reportedLoads = completedLoads;
        }
        String text = RuntimeDiagnostics.report("Runtime observation.",
            platform + "\n" + status, stage, logs, "graphics.log", privatePaths);
        save(text);
    }

    void save(String text) {
        latest = text;
        saved.write(text);
        boolean copied = false;
        try {
            File folder = new File(game, "logs");
            if (folder.getCanonicalFile().equals(new File(game.getCanonicalFile(), "logs"))) copied = shared.write(text);
        } catch (IOException | SecurityException ignored) { }
        if (!copied) {
            latest = "Download copy unavailable. This report is available in the launcher.\n\n" + text;
            saved.write(latest);
        }
    }

    private void resetLog() {
        if (currentLog != null) uncertainHistory = true;
        currentLog = null;
        logOffset = 0;
        logModified = logLength = -1;
        logAnchor = new byte[0];
        loadingArea = false;
        mappingError = "none recorded";
        progress = NO_PROGRESS;
        loading.reset();
    }

    private void refreshProgress() {
        try {
            File folder = new File(observedGame, "logs").getCanonicalFile();
            if (!folder.equals(new File(observedGame.getCanonicalFile(), "logs"))) { resetLog(); return; }
            File[] files = folder.listFiles((parent, name) -> name.matches("DungeonRunners(?:-[0-9]{1,3})?\\.log"));
            if (files == null) { resetLog(); return; }
            File selected = null;
            for (File file : files) {
                if (!file.isFile() || file.lastModified() < started || Files.isSymbolicLink(file.toPath())) continue;
                if (selected == null || file.lastModified() > selected.lastModified()) selected = file;
            }
            if (selected == null) { resetLog(); return; }
            long modified = selected.lastModified(), length = selected.length();
            if (selected.equals(currentLog) && modified == logModified && length == logLength) return;
            try (RandomAccessFile input = new RandomAccessFile(selected, "r")) {
                if (!selected.equals(currentLog) || length <= logLength || length - logOffset > LOG_LIMIT
                        || !sameLog(input)) resetLog();
                readProgress(input, length);
            }
            currentLog = selected; logModified = modified; logLength = length;
        } catch (IOException | SecurityException ignored) { resetLog(); }
    }

    private boolean sameLog(RandomAccessFile input) throws IOException {
        byte[] previous = new byte[logAnchor.length];
        input.seek(logLength - previous.length);
        input.readFully(previous);
        return Arrays.equals(previous, logAnchor);
    }

    // Process each complete line once. Two identical loads can start and end
    // between polls, and a partial completion must never trigger a restart.
    private void readProgress(RandomAccessFile input, long length) throws IOException {
        long start = Math.max(logOffset, length - LOG_LIMIT);
        byte[] bytes = new byte[(int)(length - start)];
        input.seek(start);
        input.readFully(bytes);
        boolean skip = false;
        if (start > logOffset) {
            uncertainHistory = true;
            input.seek(start - 1);
            skip = input.read() != '\n';
        }
        int line = 0;
        for (int i = 0; i < bytes.length; i++) {
            if (bytes[i] != '\n') continue;
            int end = i > line && bytes[i - 1] == '\r' ? i - 1 : i;
            if (!skip) acceptLine(new String(bytes, line, end - line, StandardCharsets.UTF_8));
            skip = false;
            line = i + 1;
        }
        logOffset = start + line;
        if (logOffset != length) loading.reset();
        logAnchor = Arrays.copyOfRange(bytes, Math.max(0, bytes.length - 64), bytes.length);
    }

    private void acceptLine(String line) {
        int marker = line.indexOf(":\t");
        if (marker < 0) return;
        String message = line.substring(marker + 2);
        if (message.startsWith(ZONE_PREFIX)) message = message.substring(ZONE_PREFIX.length());
        Matcher shader = SHADER.matcher(message), complete = COMPLETE.matcher(message);
        if (message.startsWith("Starting load of ")) {
            if (sawStart) uncertainHistory = true;
            mappingError = "none recorded";
            sawStart = true;
            refreshRequested = false;
            loadingArea = true;
            progress = "Loading zone data";
        } else if (message.startsWith("Finished load of ")) {
            // Only the data is ready. The client can still be building the scene.
            if (!loadingArea) uncertainHistory = true;
            loadingArea = true;
            progress = "Zone data ready";
        } else if (complete.lookingAt()) {
            if (refreshRequested) resumedLoads++;
            refreshRequested = false;
            enteredWorld = true;
            completedLoads++;
            loadingArea = false;
            progress = "Zone load completed (" + complete.group(1) + " ms)";
        } else if (loadingArea && shader.matches()) {
            progress = "Preparing shader " + shader.group(1) + ".fx";
        } else {
            if (message.startsWith("FILE_ERROR: PackageReader::MemReader::Open(") && message.contains("Failed to map view of file.")) {
                Matcher error = Pattern.compile("LastWinError: \\(([0-9]{1,10}):").matcher(message);
                if (error.find()) mappingError = error.group(1);
            }
            return;
        }
        loading.reset();
    }
}
