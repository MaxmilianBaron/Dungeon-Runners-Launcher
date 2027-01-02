package com.termux.x11;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.ContentProviderClient;
import android.content.Intent;
import android.os.Environment;
import android.os.IBinder;
import java.io.*;
import java.nio.channels.FileLock;
import java.util.Map;
import java.util.List;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.IntConsumer;

public final class GameRuntimeService extends Service {
    private static volatile boolean running;
    private static volatile GameRuntimeService current;
    private volatile boolean controlsReady;
    private final RuntimeProcesses processes = new RuntimeProcesses();
    private volatile Thread worker;
    private final ExecutorService inputs = Executors.newSingleThreadExecutor();
    private final AtomicReference<IntConsumer> inputPending = new AtomicReference<>();
    private volatile Process game;
    private volatile Process display;
    private volatile Process graphics;
    private Thread graphicsLog;
    private volatile boolean closing;
    private volatile boolean gameEnded;
    private NativeRuntime runtime;
    private RuntimeCheckCache checks;
    private GraphicsRecovery.Mode graphicsRecovery = GraphicsRecovery.Mode.DEFAULT;
    private boolean compactRecovery;
    private String graphicsSetting = "Automatic";
    private String renderingSetting = "Automatic";
    private boolean queueFallback;
    private String calibration = "not required";
    private boolean calibrate;
    private int loadingRetries;
    private volatile RuntimeSession session;
    private volatile GameStartup startup;
    private volatile String startupError;
    private String stage = "Preparing runtime";
    private String component = "";
    private volatile RuntimeStatus runtimeStatus;
    private volatile String failureReport;
    private long observedSince;
    public static boolean isActive() { return running; }
    public static boolean isStopping() {
        GameRuntimeService service = current;
        return running && (service == null || service.closing || service.gameEnded);
    }

    // The launcher, loading screen and display live in separate Android tasks.
    // Bring back the one that owns the session without starting Wine a second time.
    public static boolean resumeSession(android.app.Activity launcher) {
        GameRuntimeService service = current;
        if (service == null || !running || service.closing || service.gameEnded || service.failureReport != null)
            return false;
        GameStartup startup = service.startup;
        Intent target = startup != null && startup.ready()
            ? displayIntent(launcher)
            : new Intent(launcher, GameRuntimeActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                .putExtra("resume_only", true);
        launcher.startActivity(target);
        return true;
    }

    private static Intent displayIntent(android.content.Context owner) {
        return new Intent(owner, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            .putExtra("dungeon_runners_controls", true);
    }

    static String loadingMessage() {
        GameRuntimeService service = current;
        if (service == null || service.closing || service.gameEnded) return null;
        GameStartup startup = service.startup;
        RuntimeStatus status = service.runtimeStatus;
        return startup == null ? null : startup.loadingMessage(status != null && status.preparingShaders());
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("game-runtime", "Dungeon Runners", NotificationManager.IMPORTANCE_LOW));
        Notification notice = new Notification.Builder(this, "game-runtime")
            .setContentTitle("Dungeon Runners").setContentText("Game runtime is active")
            .setSmallIcon(android.R.drawable.ic_media_play).setOngoing(true)
            .addAction(new Notification.Action.Builder(android.R.drawable.ic_menu_info_details, "Diagnostics",
                android.app.PendingIntent.getActivity(this, 0, new Intent(this, RuntimeReportActivity.class),
                    android.app.PendingIntent.FLAG_IMMUTABLE | android.app.PendingIntent.FLAG_UPDATE_CURRENT)).build()).build();
        startForeground(104, notice);
        if (running) return START_NOT_STICKY;
        running = true;
        current = this;
        boolean play = intent != null && intent.getBooleanExtra("play", true);
        String root = intent == null ? null : intent.getStringExtra("root");
        String profile = intent == null ? null : intent.getStringExtra("profile");
        worker = new Thread(() -> runGame(root, profile, play), "dungeon-runtime");
        worker.start();
        return START_NOT_STICKY;
    }

    // On Android 12 the shared storage provider can be stopped if Downloads
    // dies while serving it. Keep the dependency for this session only. Never
    // query download records or tie the life of the app to a provider restart.
    private ContentProviderClient sessionDownloads(File game) {
        if (android.os.Build.VERSION.SDK_INT < 30) return null;
        try {
            File downloads = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS);
            if (!game.toPath().startsWith(downloads.getCanonicalFile().toPath())) return null;
            return getContentResolver().acquireUnstableContentProviderClient("downloads");
        } catch (IOException | SecurityException | IllegalArgumentException unavailable) {
            return null;
        }
    }

    private void runGame(String root, String profile, boolean play) {
        boolean success = false;
        Thread displayLog = null;
        try {
            runtime = new NativeRuntime(this, root, profile);
            String[] previousReports = RuntimeReportStore.readRecent(reportFolder(this));
            runtime.base.mkdirs();
            graphicsSetting = graphicsSetting(this);
            renderingSetting = renderingSetting(this);
            GraphicsRecovery recovery = new GraphicsRecovery(runtime.base);
            graphicsRecovery = GraphicsRecovery.automatic(runtime.profile.id, graphicsSetting, renderingSetting)
                ? recovery.select(runtime.profile.id, runtime.clientHash, previousReports) : GraphicsRecovery.Mode.DEFAULT;
            compactRecovery = recovery.compactPackage(runtime.profile.id,
                runtime.clientHash, graphicsSetting, renderingSetting, previousReports);
            runtime.choosePerformance(GraphicsRecovery.automaticSettings(graphicsSetting, renderingSetting)
                && !compactRecovery && graphicsRecovery == GraphicsRecovery.Mode.DEFAULT);
            observedSince = android.os.SystemClock.elapsedRealtime();
            if (play) runtimeStatus = new RuntimeStatus(runtime.game, reportFolder(this), System.currentTimeMillis());
            publishStatus();
            runtime.base.mkdirs();
            try (RandomAccessFile owner = new RandomAccessFile(new File(runtime.base, "session.lock"), "rw");
                 FileLock lock = owner.getChannel().tryLock();
                 ContentProviderClient downloads = play && lock != null && !runtime.lowMemory ? sessionDownloads(runtime.game) : null) {
                if (lock == null) throw new IOException("A game session is already running.");
                if (play) runtime.world3d = WorldEngine.install(this, runtime.base, runtime.game);
                runtime.prepare();
                if (closing) return;
                boolean compileShaders = runtime.prepareShaders();
                if (play && !compileShaders) prepareWorkingGame();
                if (closing) return;
                GraphicsChoice graphicsChoice = new GraphicsChoice(new File(runtime.base, "graphics-" + runtime.profile.id));
                String initialIdentity = runtime.checkIdentity();
                String savedGraphics = graphicsChoice.read(initialIdentity);
                RuntimeCheckCache queueCompatibility = new RuntimeCheckCache(new File(runtime.base, "queue-compatibility-" + runtime.profile.id));
                queueFallback = queueCompatibility.matches(initialIdentity);
                runtime.nativeGraphics = GraphicsChoice.preferNative(runtime.profile.id, savedGraphics, graphicsRecovery == GraphicsRecovery.Mode.NATIVE);
                runtime.gpu = graphicsSetting.equals("Hardware") || !graphicsSetting.equals("Software")
                    && !savedGraphics.equals("software");
                configureQueue();
                boolean primaryFailed = runtime.gpu && !startGraphics();
                if (primaryFailed) {
                    runtime.nativeGraphics = !runtime.nativeGraphics;
                    configureQueue();
                    runtime.gpu = startGraphics();
                }
                configureQueue();
                if (closing) return;
                stage = "Starting display";
                component = "display.log";
                display = processes.start(xserver());
                displayLog = capture(display, new File(logFolder(), "display.log"));
                File socket = new File(runtime.root, "tmp/.X11-unix/X7");
                for (int attempt = 0; attempt < 150 && !socket.exists() && display.isAlive() && !closing; attempt++) Thread.sleep(100);
                if (closing) return;
                if (!socket.exists() || !display.isAlive()) throw new IOException("Game display could not start.");
                boolean initialize = !runtime.prefixReady();
                if (initialize && !runtime.profile.win32()) {
                    stage = "Repairing Wine libraries";
                    component = "";
                    GameRuntimeActivity.message(stage + "…");
                    runtime.repairPrefix();
                    if (closing) return;
                }
                boolean requirementsReady = runtime.requirementsReady();
                runtime.samplePressure();
                calibrate = runtime.performance.canCompare(
                    getPackageManager().hasSystemFeature("android.hardware.vulkan.version", 0x401000),
                    primaryFailed || !savedGraphics.isEmpty(), runtime.gpu, runtime.serialGraphics);
                startSession();
                if (initialize) {
                    requirement("Initializing Wine", "initialize");
                    if (closing) return;
                    runtime.finishPrefix();
                }
                checks = new RuntimeCheckCache(new File(runtime.base, "checks-" + runtime.profile.id));
                boolean verify = initialize || !checks.matches(runtime.graphicsIdentity());
                if (verify) {
                    checks.invalidate();
                    runStep("Checking game compatibility", "check", "memory.log", 180000);
                    if (closing) return;
                    String expected = runtime.profile.legacy() ? "Guest memory checks passed" : "AARDVARK_RUNTIME_READY";
                    if (!session.output().contains(expected)) throw new IOException("The game compatibility check did not complete. Copy details to report the problem.");
                }
                if (!requirementsReady) {
                    verify = true;
                    checks.invalidate();
                    stage = "Preparing DirectX";
                    component = "";
                    GameRuntimeActivity.message("Installing game requirements…");
                    File setup = runtime.requirementInstaller();
                    requirement("Extracting DirectX", "extract");
                    if (closing) return;
                    runtime.selectRequirements(setup);
                    requirement("Installing DirectX", "install");
                    if (closing) return;
                    if (!runtime.requirementsReady()) throw new IOException("Game requirements did not finish installing.");
                    runtime.cleanRequirements(setup);
                    if (!runtime.requirementBindings.isEmpty()) {
                        stopSession();
                        if (closing) return;
                        startSession();
                    }
                }
                if (!closing && compileShaders) {
                    runtime.prepareShaderCompiler();
                    runStep("Preparing game graphics", "shaders", "shaders.log", 180000);
                    if (closing) return;
                    if (!session.output().contains("AARDVARK_SHADERS_READY 39 ")) throw new IOException("Game shader preparation did not complete.");
                    runtime.finishShaders();
                    stopSession();
                    if (closing) return;
                    if (play) prepareWorkingGame();
                    if (closing) return;
                    startSession();
                }
                if (verify && !closing) verifyGraphics(queueCompatibility);
                if (closing) return;
                rememberGraphics(graphicsChoice);
                getSharedPreferences("dungeon-controls", 0).edit().putInt("shaderPreparation", 2).apply();
                publishStatus();
                if (play && !closing) {
                    android.preference.PreferenceManager.getDefaultSharedPreferences(this).edit()
                        .putString("displayResolutionMode", "custom").putString("displayResolutionCustom", GameDisplay.RESOLUTION)
                        .putString("touchMode", "2").putBoolean("fullscreen", true).putBoolean("showAdditionalKbd", false)
                        .putBoolean("additionalKbdVisible", false).putBoolean("preferScancodes", true)
                        .putString("forceOrientation", "landscape").putBoolean("Reseed", true).apply();
                    getSharedPreferences("dungeon-controls", 0).edit().putBoolean("enabled", true).apply();
                    while (!closing && !playOnce()) {
                        recoverLoading(graphicsChoice, queueCompatibility);
                    }
                    if (closing) return;
                    if (runtime.privateGame != null && !runtime.privateGame.saveSettings())
                        throw new IOException("Game settings were changed outside the game. The existing settings were kept.");
                }
                success = true;
                java.nio.file.Files.deleteIfExists(new File(logFolder(), "error.log").toPath());
            }
        } catch (Exception error) {
            if (closing) return;
            if (checks != null) checks.invalidate();
            String message = error.getMessage() == null ? "Game runtime could not start." : error.getMessage();
            String platform = platformInfo() + launcherInfo();
            if (startup != null) {
                platform += "\nStartup: " + startup.description(android.os.SystemClock.elapsedRealtime());
                if (runtime != null && runtimeStatus != null)
                    platform += loadingProfile() + "\n" + runtimeStatus.details();
            }
            if (startupError != null) platform += "\nGame error: " + startupError;
            String details = RuntimeDiagnostics.report(message, platform, stage, logFolder(), component,
                root, getFilesDir().getPath(), getApplicationInfo().nativeLibraryDir);
            failureReport = details;
            if (runtimeStatus == null) new RuntimeReportStore(reportFolder(this)).write(details);
            GameRuntimeActivity.error(message, details);
            android.util.Log.e("DungeonRuntime", "Runtime stopped", error);
            try (PrintWriter output = new PrintWriter(new File(logFolder(), "error.log"))) { output.print(details); } catch (IOException ignored) { }
        } finally {
            publishStatus();
            sendBroadcast(new Intent(MainActivity.ACTION_STOP).setPackage(getPackageName()));
            if (success) GameRuntimeActivity.close();
            closeProcesses();
            if (runtime != null && runtime.world3d != null) runtime.world3d.close();
            if (session != null) try { session.join(); } catch (InterruptedException ignored) { }
            if (displayLog != null) try { displayLog.join(3000); } catch (InterruptedException ignored) { }
            if (graphicsLog != null) try { graphicsLog.join(3000); } catch (InterruptedException ignored) { }
            running = false;
            stopForeground(true);
            stopSelf();
        }
    }

    private boolean playOnce() throws Exception {
        component = "";
        startup = new GameStartup(android.os.SystemClock.elapsedRealtime());
        stage = startup.stage();
        GameRuntimeActivity.message(loadingMessage());
        LoginKeyboard.beginSession(runtime.workingGame());
        if (runtime.world3d != null) runtime.world3d.begin(runtime.workingGame());
        session.begin("play", new File(logFolder(), "session.log"));
        boolean shown = false;
        long nextObservation = 0;
        long nextCheckpoint = 0;
        while (!session.await(250) && !closing) {
            long now = android.os.SystemClock.elapsedRealtime();
            if (now >= nextObservation) {
                MainActivity window = shown ? MainActivity.getInstance() : null;
                boolean foreground = window != null && window.hasWindowFocus();
                if (!foreground) runtimeStatus.resetObservations();
                // Continue checking load progress even when a full diagnostic
                // snapshot and its two disk writes can be skipped.
                if (shown) runtime.samplePressure();
                if (!shown || now >= nextCheckpoint || !runtimeStatus.stableWorld()) {
                    publishStatus();
                    nextCheckpoint = now + runtime.performance.checkpointInterval(foreground);
                }
                if (foreground && retryInitialLoad(now, window)) return false;
                nextObservation = now + (shown && runtime.privateGame != null ? 15000 : 5000);
            }
            if (!display.isAlive()) { component = "display.log"; throw new IOException("The game display stopped."); }
            if (runtime.gpu && !graphics.isAlive()) { component = "renderer.log"; throw new IOException("The graphics runtime stopped. Copy details to report the problem."); }
            if (!stage.equals(startup.stage())) {
                stage = startup.stage();
                GameRuntimeActivity.message(loadingMessage());
            }
            if (!shown && startup.ready()) {
                shown = true;
                startActivity(displayIntent(this));
            }
            if (startup.expired(now)) throw new IOException(stage + " timed out. Copy details to report the problem.");
        }
        if (closing) return true;
        if (session.result() != 0) throw new IOException(RuntimeDiagnostics.failed(stage, session.result()));
        if (!shown) throw new IOException("The game closed before opening its window. Copy details to report the problem.");
        return true;
    }

    private boolean retryInitialLoad(long now, MainActivity window) {
        if (closing || gameEnded || !runtimeStatus.areaStalled((now - observedSince) / 1000)) return false;
        boolean automatic = GraphicsRecovery.automatic(runtime.profile.id, graphicsSetting, renderingSetting);
        GraphicsRecovery.Mode next = automatic
            ? GraphicsRecovery.retry(runtime.serialGraphics, runtime.nativeGraphics, runtime.gpu, false)
            : GraphicsRecovery.Mode.DEFAULT;
        boolean packageFailure = !compactRecovery && runtimeStatus.packageMappingFailed()
            && GraphicsRecovery.automaticSettings(graphicsSetting, renderingSetting);
        RuntimeStatus.LoadAction action = session.handleStall(runtimeStatus,
            (android.os.SystemClock.elapsedRealtime() - observedSince) / 1000,
            loadingRetries == 0 && (next != GraphicsRecovery.Mode.DEFAULT || (packageFailure && runtime.canPrepareTextures())),
            () -> !closing && !gameEnded && window.hasWindowFocus());
        if (action == RuntimeStatus.LoadAction.NONE) return false;
        GraphicsRecovery recovery = new GraphicsRecovery(runtime.base);
        if (packageFailure) {
            recovery.rememberCompact(runtime.profile.id, runtime.clientHash);
            // A transfer must keep its open files and active session.
            if (action == RuntimeStatus.LoadAction.RETRY_INITIAL) compactRecovery = true;
        }
        if (action == RuntimeStatus.LoadAction.REFRESH) {
            // The live renderer belongs to this game. Apply compatible GPU
            // settings only on a future launch of the same executable.
            recovery.remember(next, runtime.clientHash);
            return false;
        }
        if (action != RuntimeStatus.LoadAction.RETRY_INITIAL) return false;
        graphicsRecovery = next;
        return true;
    }

    private void recoverLoading(GraphicsChoice choice, RuntimeCheckCache queueCompatibility) throws Exception {
        loadingRetries++;
        controlsReady = false;
        startup = null;
        IntConsumer pending = inputPending.getAndSet(null);
        if (pending != null) pending.accept(CombatAssist.STOP);
        stage = "Retrying area loading";
        GameRuntimeActivity.message("Loading stalled. Restarting with compatible settings…");
        startActivity(new Intent(this, GameRuntimeActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            .putExtra("resume_only", true));
        new GraphicsRecovery(runtime.base).remember(graphicsRecovery, runtime.clientHash);
        Process previous = game;
        stopSession();
        if (closing) return;
        if (previous.isAlive()) throw new IOException("The previous game did not close. A second game was not started.");
        java.nio.file.Files.deleteIfExists(new File(runtime.base, "scripts/AardvarkWaits.log").toPath());
        if (compactRecovery && !runtime.fileTextures) {
            runtime.prepareMobileGame(renderingSetting, true);
            if (closing) return;
            // Try the smaller working set on the current GPU before
            // allocating a software framebuffer in the same address space.
            if (runtime.privateGame != null && graphicsRecovery == GraphicsRecovery.Mode.SOFTWARE_ONCE)
                graphicsRecovery = GraphicsRecovery.Mode.SYNCHRONOUS;
        }
        observedSince = android.os.SystemClock.elapsedRealtime();
        runtimeStatus = new RuntimeStatus(runtime.game, reportFolder(this), System.currentTimeMillis());
        if (runtime.privateGame != null) runtimeStatus.observeGame(runtime.workingGame());
        startupError = null;
        checks.invalidate();
        if (graphicsRecovery == GraphicsRecovery.Mode.SOFTWARE_ONCE) {
            stop(graphics);
            graphics = null;
            runtime.nativeGraphics = false;
            runtime.gpu = false;
        } else if (graphicsRecovery == GraphicsRecovery.Mode.NATIVE) {
            stop(graphics);
            if (closing) return;
            runtime.nativeGraphics = true;
            if (!startGraphics()) {
                runtime.nativeGraphics = false;
                runtime.gpu = startGraphics();
            }
        }
        if (closing) return;
        configureQueue();
        startSession();
        verifyGraphics(queueCompatibility);
        if (closing) return;
        rememberGraphics(choice);
        publishStatus();
    }

    private void rememberGraphics(GraphicsChoice choice) throws Exception {
        if (graphicsSetting.equals("Software") || graphicsRecovery == GraphicsRecovery.Mode.SOFTWARE_ONCE) return;
        try { choice.save(runtime.checkIdentity(), !runtime.gpu ? "software" : runtime.nativeGraphics ? "native" : "angle"); }
        catch (IOException ignored) { }
    }

    private void verifyGraphics(RuntimeCheckCache queueCompatibility) throws Exception {
        if (runtime.shadersReady) runtime.prepareShaderCompiler();
        boolean alternate = false;
        for (;;) {
            try { checkGraphics(); break; }
            catch (IOException error) {
                if (!runtime.gpu || closing) throw error;
                calibrate = false;
                GameRuntimeActivity.message("Selecting compatible graphics…");
                stopSession();
                stop(graphics);
                graphics = null;
                if (closing) return;
                if (!runtime.serialGraphics) {
                    queueFallback = true;
                    configureQueue();
                    runtime.gpu = startGraphics();
                } else if (!alternate) {
                    alternate = true;
                    runtime.nativeGraphics = !runtime.nativeGraphics;
                    configureQueue();
                    runtime.gpu = startGraphics();
                } else runtime.gpu = false;
                configureQueue();
                startSession();
            }
        }
        if (calibrate && !closing) compareGraphics();
        calibrate = false;
        if (closing) return;
        checks.complete(runtime.graphicsIdentity());
        if (runtime.gpu && queueFallback) queueCompatibility.complete(runtime.checkIdentity());
    }

    // Called only during preflight. There is never a second renderer or an
    // in-world graphics switch. A failing alternative must not become sticky.
    private void compareGraphics() throws Exception {
        int first = AdaptivePerformance.batchMicros(session.output());
        runtime.samplePressure();
        if (first == 0 || !runtime.performance.canContinue(runtime.gpu, runtime.serialGraphics)) {
            calibration = first == 0 ? "kept validated renderer (timing unavailable or unstable)"
                : "kept validated renderer (resource pressure)";
            return;
        }
        boolean original = runtime.nativeGraphics;
        int other = 0;
        try {
            if (selectGraphics(!original)) {
                other = AdaptivePerformance.batchMicros(session.output());
                runtime.samplePressure();
                if (runtime.performance.canContinue(runtime.gpu, runtime.serialGraphics)
                        && AdaptivePerformance.preferAlternative(first, other)) {
                    calibration = "selected alternative (" + first + " / " + other + " us per batch)";
                    return;
                }
            }
        } catch (IOException unavailable) {
            if (closing) return;
        }
        if (closing) return;
        calibrate = false;
        calibration = "kept first renderer (" + first + " / " + other + " us per batch)";
        if (!selectGraphics(original) && !closing) throw new IOException("Unable to restore the validated graphics runtime.");
    }

    private boolean selectGraphics(boolean nativeGraphics) throws Exception {
        stopSession();
        stop(graphics);
        graphics = null;
        if (closing) return false;
        runtime.nativeGraphics = nativeGraphics;
        configureQueue();
        if (!startGraphics() || closing) return false;
        startSession();
        checkGraphics();
        return !closing;
    }

    private void prepareWorkingGame() throws Exception {
        runtime.prepareMobileGame(renderingSetting, compactRecovery);
        if (runtime.privateGame != null && runtimeStatus != null) runtimeStatus.observeGame(runtime.workingGame());
    }

    private void requirement(String name, String action) throws Exception {
        runStep(name, action, "requirements.log", 600000);
    }

    private void startSession() throws IOException {
        game = processes.start(runtime.command("/bin/bash", "/runtime/scripts/session.sh", runtime.profile.legacy() ? "legacy" : "modern"));
        session = new RuntimeSession(game, this::gameEvent);
    }

    private void stopSession() {
        if (game != null) try { game.getOutputStream().close(); } catch (IOException ignored) { }
        stopWineServer();
        stop(game);
        if (session != null) try { session.join(); } catch (InterruptedException error) { Thread.currentThread().interrupt(); }
        game = null;
        session = null;
    }

    private void checkGraphics() throws Exception {
        runStep(calibrate ? "Measuring graphics performance" : "Checking graphics",
            calibrate ? "measure" : "graphics", "graphics.log", runtime.gpu ? 60000 : 180000);
        if (!closing && !session.output().contains("GRAPHICS_READY"))
            throw new IOException("The graphics check did not complete. Copy details to report the problem.");
    }

    private boolean startGraphics() throws Exception {
        File socket = new File(runtime.root, "tmp/.aardvark-gpu");
        java.nio.file.Files.deleteIfExists(socket.toPath());
        ProcessBuilder command = new ProcessBuilder(new File(runtime.libraries, "libaardvark-gpu.so").getPath(),
            "--no-fork", "--multi-clients", "--use-egl-surfaceless", "--use-gles", "--socket-path", socket.getPath());
        Map<String,String> env = command.environment();
        env.remove("LD_PRELOAD"); env.remove("VREND_DEBUG");
        env.put("LD_LIBRARY_PATH", runtime.libraries.getPath());
        String systemLibraries = runtime.profile.win32() ? "/system/lib/" : "/system/lib64/";
        env.put("AARDVARK_EGL", runtime.nativeGraphics ? systemLibraries + "libEGL.so" : new File(runtime.libraries, "libEGL_angle.so").getPath());
        env.put("AARDVARK_GLES", runtime.nativeGraphics ? systemLibraries + "libGLESv2.so" : new File(runtime.libraries, "libGLESv2_angle.so").getPath());
        File cache = new File(runtime.base, "graphics-cache");
        cache.mkdirs();
        env.put("XDG_CACHE_HOME", cache.getPath());
        command.redirectErrorStream(true);
        try {
            graphics = processes.start(command);
            graphicsLog = capture(graphics, new File(logFolder(), "renderer.log"));
            for (int attempt = 0; attempt < 50 && !socket.exists() && graphics.isAlive() && !closing; attempt++) Thread.sleep(100);
            if (!closing && socket.exists() && graphics.isAlive()) return true;
        } catch (IOException ignored) { }
        stop(graphics);
        graphics = null;
        return false;
    }

    private void runStep(String name, String action, String log, long timeout) throws Exception {
        if (closing) return;
        stage = name;
        component = log;
        GameRuntimeActivity.message(name + "…");
        session.begin(action, new File(logFolder(), log));
        long deadline = android.os.SystemClock.elapsedRealtime() + timeout;
        while (!session.await(250)) {
            if (closing) return;
            if ((action.equals("graphics") || action.equals("measure")) && runtime.gpu && (graphics == null || !graphics.isAlive()))
                throw new IOException("The graphics runtime stopped during its compatibility check.");
            if (android.os.SystemClock.elapsedRealtime() >= deadline)
                throw new IOException(stage + " timed out. Copy details to report the problem.");
        }
        if (session.result() != 0 && !closing) throw new IOException(RuntimeDiagnostics.failed(stage, session.result()));
    }

    private void gameEvent(String event) {
        if (event.startsWith("AARDVARK_TOUCH_")) {
            if (event.equals("AARDVARK_TOUCH_READY")) { controlsReady = !closing; return; }
            if (event.equals("AARDVARK_TOUCH_UNAVAILABLE") || event.equals("AARDVARK_TOUCH_UNSUPPORTED")) controlsReady = false;
            int point = event.equals("AARDVARK_TOUCH_RESULT 6") ? CombatAssist.LATE : CombatAssist.STOP;
            if (event.startsWith("AARDVARK_TOUCH_AIM ")) {
                try { point = Integer.parseInt(event.substring("AARDVARK_TOUCH_AIM ".length())); }
                catch (NumberFormatException ignored) { }
            }
            IntConsumer reply = inputPending.getAndSet(null);
            if (reply != null) reply.accept(point);
            return;
        }
        if (runtimeStatus != null && runtimeStatus.sample(event, (android.os.SystemClock.elapsedRealtime() - observedSince) / 1000)) return;
        if (startup != null) startup.accept(event, android.os.SystemClock.elapsedRealtime());
        if (event.matches("AARDVARK_GAME_EXITED [0-9]{1,10}")) {
            gameEnded = true;
            controlsReady = false;
            if (session != null) try { session.finishInput(); } catch (IOException ignored) { }
            sendBroadcast(new Intent(MainActivity.ACTION_STOP).setPackage(getPackageName()));
            if (event.equals("AARDVARK_GAME_EXITED 0") && startup != null && startup.ready()) GameRuntimeActivity.close();
            else GameRuntimeActivity.message("Closing game…");
        }
        if (event.matches("AARDVARK_GAME_ERROR [0-9]{1,10}")) startupError = event.substring("AARDVARK_GAME_ERROR ".length());
    }

    private String loadingProfile() {
        return "\nCPU translation: " + (runtime.profile.translator.isEmpty() ? "native" : runtime.profile.translator + (runtime.strictMemory ? " (strong ordering)" : " (default)"))
            + "\nArea loading retries: " + loadingRetries
            + "\nGraphics queue: " + (runtime.serialGraphics ? "synchronous compatibility" : "asynchronous rendering")
            + "\nClient SHA256: " + runtime.clientHash;
    }

    private String platformInfo() {
        String device = "Android API " + android.os.Build.VERSION.SDK_INT + " / " + android.os.Build.MODEL
            + "\nABI: " + String.join(", ", android.os.Build.SUPPORTED_ABIS);
        return device + "\nProfile: " + (runtime == null ? "unavailable" : runtime.profile.id + "\nRenderer: " + runtime.renderer());
    }

    private String launcherInfo() {
        try {
            android.content.pm.PackageInfo app = getPackageManager().getPackageInfo(getPackageName(), 0);
            long version = android.os.Build.VERSION.SDK_INT >= 28 ? app.getLongVersionCode() : app.versionCode;
            return "\nLauncher: " + app.versionName + " (" + version + ")"
                + "\nPage size: " + android.system.Os.sysconf(android.system.OsConstants._SC_PAGESIZE);
        } catch (Exception ignored) { return ""; }
    }

    private void publishStatus() {
        if (runtimeStatus == null || runtime == null) return;
        if (failureReport != null) { runtimeStatus.save(failureReport); return; }
        if (startup != null) runtimeStatus.readWaits(new File(runtime.base, "scripts/AardvarkWaits.log"));
        String platform = platformInfo()
            + "\nGraphics setting: " + graphicsSetting
            + "\nTexture profile: " + runtime.textureMode
            + "\nGame storage: " + (runtime.privateGame != null ? "Private working copy" : "Installed folder")
            + "\nDirectX recovery: " + (runtime.requirementBindings.isEmpty() ? "none" : "verified Wine libraries")
            + "\nRendering setting: " + renderingSetting
            + "\nAdaptive performance: " + (runtime.performance.automatic ? calibration : "manual or compatibility settings")
            + "\nARMv7 performance path: " + (runtime.fastArm ? "enabled" : "off")
            + loadingProfile()
            + "\nQueue recovery: " + (queueFallback ? "compatibility after a failed graphics check" : "none")
            + "\nGraphics recovery: " + (graphicsRecovery == GraphicsRecovery.Mode.NATIVE ? "native GPU after stalled synchronous rendering"
                : graphicsRecovery == GraphicsRecovery.Mode.SOFTWARE_ONCE ? "software for this session after a native GPU stall"
                : graphicsRecovery == GraphicsRecovery.Mode.SYNCHRONOUS ? "synchronous rendering after loading stall" : "none")
            + "\nShader cache: " + (runtime.shadersReady ? "ready" : "original effects")
            + "\nElapsed: " + ((android.os.SystemClock.elapsedRealtime() - observedSince) / 1000) + "s";
        platform += launcherInfo();
        runtimeStatus.publish(platform, stage, logFolder(), runtime.game.getPath(), getFilesDir().getPath(), getApplicationInfo().nativeLibraryDir);
    }

    private static File reportFolder(android.content.Context context) {
        return new File(context.getFilesDir(), "runtime-reports");
    }

    public static String report(android.content.Context context) {
        GameRuntimeService service = current;
        if (service != null) {
            if (service.failureReport != null) return service.failureReport;
            RuntimeStatus status = service.runtimeStatus;
            if (status != null && !status.latest().isEmpty()) return status.latest();
        }
        String saved = RuntimeReportStore.read(reportFolder(context));
        if (!saved.isEmpty()) return saved;
        File legacy = new File(android.os.Environment.getExternalStoragePublicDirectory(android.os.Environment.DIRECTORY_DOWNLOADS), "Dungeon Runners/logs");
        saved = RuntimeReportStore.read(legacy);
        if (!saved.isEmpty()) return saved;
        String platform = "Android API " + android.os.Build.VERSION.SDK_INT + " / " + android.os.Build.MODEL
            + "\nABI: " + String.join(", ", android.os.Build.SUPPORTED_ABIS);
        try {
            android.content.pm.PackageInfo app = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            long version = android.os.Build.VERSION.SDK_INT >= 28 ? app.getLongVersionCode() : app.versionCode;
            platform += "\nLauncher: " + app.versionName + " (" + version + ")";
        } catch (Exception ignored) { }
        return "Dungeon Runners runtime\n" + platform + "\nNo game session report yet. Start the game, then reopen Diagnostics.";
    }

    public static String graphicsSetting(android.content.Context context) {
        String value = context.getSharedPreferences("dungeon-controls", 0).getString("graphics", "Automatic");
        return "Hardware".equals(value) || "Software".equals(value) ? value : "Automatic";
    }

    public static void graphicsSetting(android.content.Context context, String value) {
        if (!value.equals("Automatic") && !value.equals("Hardware") && !value.equals("Software")) throw new IllegalArgumentException("Invalid graphics setting.");
        context.getSharedPreferences("dungeon-controls", 0).edit().putString("graphics", value).apply();
    }

    public static String renderingSetting(android.content.Context context) {
        String value = context.getSharedPreferences("dungeon-controls", 0).getString("rendering", "Automatic");
        return GraphicsQueue.valid(value) ? value : "Automatic";
    }

    public static void renderingSetting(android.content.Context context, String value) {
        if (!GraphicsQueue.valid(value)) throw new IllegalArgumentException("Invalid rendering setting.");
        context.getSharedPreferences("dungeon-controls", 0).edit().putString("rendering", value).apply();
    }

    private void configureQueue() {
        runtime.strictMemory = GraphicsRecovery.strictMemory(runtime.profile.id, graphicsRecovery, renderingSetting);
        runtime.serialGraphics = GraphicsQueue.synchronous(renderingSetting, runtime.gpu,
            queueFallback || graphicsRecovery != GraphicsRecovery.Mode.DEFAULT, !graphicsSetting.equals("Automatic"));
        runtime.fastArm = GraphicsQueue.fastArm(renderingSetting, runtime.profile.legacy(),
            runtime.gpu && runtime.nativeGraphics, runtime.serialGraphics);
    }

    private void stopWineServer() {
        if (runtime == null) return;
        Process end = null;
        try {
            end = runtime.command("/usr/local/bin/aardvark-wineserver", "-k").redirectOutput(new File("/dev/null")).start();
            end.waitFor(5, TimeUnit.SECONDS);
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
        } catch (Exception ignored) { }
        finally { stop(end); }
    }

    private synchronized void closeProcesses() {
        if (closing) return;
        closing = true;
        List<Process> owned = processes.drain();
        controlsReady = false;
        if (current == this) current = null;
        inputs.shutdownNow();
        Thread active = worker;
        if (active != null && active != Thread.currentThread()) active.interrupt();
        if (game != null) try { game.getOutputStream().close(); } catch (IOException ignored) { }
        stopWineServer();
        stop(game);
        stop(graphics);
        stop(display);
        for (int index = owned.size() - 1; index >= 0; index--) stop(owned.get(index));
    }

    private static void stop(Process process) {
        RuntimeProcesses.stop(process);
    }

    @Override public void onDestroy() {
        if (!closing) new Thread(this::closeProcesses, "dungeon-runtime-close").start();
        super.onDestroy();
    }

    private ProcessBuilder xserver() {
        ProcessBuilder command = new ProcessBuilder("/system/bin/app_process", "-Xnoimage-dex2oat", "/", "--nice-name=DungeonRunners-display", "com.termux.x11.CmdEntryPoint", ":7");
        Map<String,String> env = command.environment();
        env.remove("LD_PRELOAD"); env.remove("LD_LIBRARY_PATH");
        env.put("CLASSPATH", getApplicationInfo().sourceDir);
        env.put("DR_X11_LIBRARY", new File(getApplicationInfo().nativeLibraryDir, "libXlorie.so").getPath());
        env.put("TMPDIR", new File(runtime.root, "tmp").getPath());
        env.put("XDG_RUNTIME_DIR", new File(runtime.root, "tmp").getPath());
        env.put("XKB_CONFIG_ROOT", new File(runtime.root, "usr/share/X11/xkb").getPath());
        command.redirectErrorStream(true);
        return command;
    }

    private File logFolder() {
        File folder = getExternalFilesDir("runtime-logs");
        if (folder == null) folder = new File(getFilesDir(), "runtime-logs");
        folder.mkdirs();
        return folder;
    }

    static boolean sendAction(int action) {
        return action >= 1 && action <= 3 && sendAction(action, ignored -> {});
    }

    static boolean sendAction(int action, IntConsumer reply) {
        GameRuntimeService service = current;
        if (action < 1 || action > 12 || service == null || service.closing || !service.controlsReady || service.game == null || !service.game.isAlive()) return false;
        RuntimeSession requestedSession = service.session;
        if (requestedSession == null || !service.inputPending.compareAndSet(null, reply)) return false;
        long requested = android.os.SystemClock.elapsedRealtime();
        try {
            service.inputs.execute(() -> {
                try {
                    if (current == service && !service.closing && service.controlsReady && service.session == requestedSession) {
                        if (android.os.SystemClock.elapsedRealtime() - requested >= 250) {
                            if (service.inputPending.compareAndSet(reply, null))
                                reply.accept(action >= 4 ? CombatAssist.LATE : CombatAssist.STOP);
                            return;
                        }
                        requestedSession.sendAction(action);
                        return;
                    }
                } catch (IOException error) { if (service.session == requestedSession) service.controlsReady = false; }
                if (service.inputPending.compareAndSet(reply, null)) reply.accept(-1);
            });
        } catch (java.util.concurrent.RejectedExecutionException error) { service.inputPending.compareAndSet(reply, null); return false; }
        return true;
    }

    private Thread capture(Process process, File destination) {
        Thread thread = new Thread(() -> {
            byte[] ring = new byte[262144];
            int position = 0; int length = 0;
            long published = 0;
            publishLog(destination, ring, position, length);
            try (InputStream input = process.getInputStream()) {
                byte[] block = new byte[8192]; int count;
                while ((count = input.read(block)) != -1) {
                    int first = Math.min(count, ring.length - position);
                    System.arraycopy(block, 0, ring, position, first);
                    System.arraycopy(block, first, ring, 0, count - first);
                    position = (position + count) % ring.length;
                    length = Math.min(ring.length, length + count);
                    long now = android.os.SystemClock.elapsedRealtime();
                    if (now - published >= 2000 || (length < 4096 && block[count - 1] == '\n')) {
                        publishLog(destination, ring, position, length);
                        published = now;
                    }
                }
            } catch (IOException ignored) { }
            publishLog(destination, ring, position, length);
        }, "dungeon-runtime-log");
        thread.start();
        return thread;
    }

    private static void publishLog(File destination, byte[] ring, int position, int length) {
        try (FileOutputStream output = new FileOutputStream(destination)) {
            if (length == ring.length) output.write(ring, position, ring.length - position);
            output.write(ring, 0, length == ring.length ? position : length);
        } catch (IOException ignored) { }
    }
}
