package com.termux.x11;

import android.app.ActivityManager;
import android.content.Context;
import android.content.res.AssetManager;

import android.os.SystemClock;
import java.io.*;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

/** The client owns the session. A renderer may attach or detach without signing in again. */
final class WorldEngine implements AutoCloseable, GameMouse.FrameClock {
    private static volatile WorldEngine current;
    final ByteBuffer buffer;
    final String originals, index;
    private final File exchange;
    private final ActivityManager memory;
    private final SceneRoute route;
    private final SceneWarmup warmup;
    private volatile Thread watcher;
    volatile SceneIndex.Zone active;
    volatile int epoch;

    static WorldEngine current() { return current; }
    // Aligned single-word frame stamp. Only the native reader accesses mesh data.
    @Override public int zone() { return epoch; }
    @Override public int frameStamp() { return buffer.getInt(32); }
    int composerStamp() { return buffer.getInt(2128); }
    private static native int length();
    private static native int prepareActors(String source, String cache);
    private static native boolean prepare(ByteBuffer b, int seed);
    private static native void setPressure(ByteBuffer buffer,int pressure);
    private static native void setZone(ByteBuffer b, int epoch, int features, int surfaceKey);
    static native long create(ByteBuffer b, AssetManager assets, String index, String originals);
    static native void size(long renderer, int width, int height);
    static native int hud(android.graphics.Bitmap bitmap);
    static native void reader(long renderer, boolean active);
    static native int render(long renderer);
    static native boolean needsFrame(long renderer);
    static native void destroy(long renderer, boolean resources);

    static WorldEngine install(Context context, File base, File game) {
        try {
            android.app.ActivityManager am = context.getSystemService(android.app.ActivityManager.class);
            if (am == null || am.getDeviceConfigurationInfo().reqGlEsVersion < 0x30000) return null;
            System.loadLibrary("world3d");
            return new WorldEngine(context, base, game);
        } catch (IOException | LinkageError | RuntimeException | OutOfMemoryError unavailable) {
            android.util.Log.w("WorldDisplay", "Could not initialize the drawing surface (" +
                    unavailable.getClass().getSimpleName() + ")");
            return null;
        }
    }

    // Upgrades keep the existing game package and the player's configuration.
    static File gameFolder(File base) {
        File legacy = new File(base, "sprite-game");
        return legacy.isDirectory() ? legacy : new File(base, "world-game");
    }

    private WorldEngine(Context context, File base, File game) throws IOException {
        memory = context.getSystemService(ActivityManager.class);
        route = new SceneRoute(SceneIndex.load(game));
        originals = new File(game, "game.pkg").getPath();
        index = new File(gameFolder(base), "materials.idx").getPath();
        File home = new File(base, "world3d");
        if (!home.isDirectory() && !home.mkdirs()) throw new IOException("Graphics directory");
        File staged = new File(home, "device.tmp");
        try (InputStream src = context.getAssets().open("world3d/world3d.bin")) {
            Files.copy(src, staged.toPath(), StandardCopyOption.REPLACE_EXISTING);
            if (staged.length() < 4096) throw new IOException("Graphics adapter");
            Files.move(staged.toPath(), adapter(home).toPath(), StandardCopyOption.ATOMIC_MOVE,
                    StandardCopyOption.REPLACE_EXISTING);
        } finally { staged.delete(); }
        exchange = new File(home, "scene.dat");
        Files.deleteIfExists(exchange.toPath());
        int bytes = length();
        if (bytes <= 0 || bytes > 128*1024*1024 || home.getUsableSpace() < bytes+64L*1024*1024)
            throw new IOException("Graphics allocation");
        try (RandomAccessFile out = new RandomAccessFile(exchange, "rw")) {
            out.setLength(bytes);
            // Reserve real pages before mapping. A full volume must not SIGBUS the reader.
            try { android.system.Os.posix_fallocate(out.getFD(), 0, bytes); }
            catch (android.system.ErrnoException err) {
                if (err.errno != android.system.OsConstants.EOPNOTSUPP &&
                    err.errno != android.system.OsConstants.ENOSYS) throw new IOException(err);
            }
            buffer = out.getChannel().map(FileChannel.MapMode.READ_WRITE, 0, bytes);
            buffer.order(java.nio.ByteOrder.LITTLE_ENDIAN);
            if (!prepare(buffer, (int)SystemClock.elapsedRealtimeNanos())) throw new IOException("Graphics startup");
            warmup = new SceneWarmup(() -> prepareLinks(game), () -> prepareActors(originals, index + ".actors"));
        } catch (IOException | RuntimeException | Error failed) {
            exchange.delete();
            throw failed;
        }
    }
    private void prepareLinks(File game) throws IOException {
        try { MaterialLinks.prepare(game,new File(index+".lights")); }
        catch (InterruptedIOException cancelled) {throw cancelled;}
        catch (IOException optional) {
            Files.deleteIfExists(new File(index+".lights").toPath());
        }
    }
    private static File adapter(File home) { return new File(home, "device.bin"); }
    String mount() { return adapter(exchange.getParentFile()).getPath()+":/root/game/d3d9.dll"; }

    synchronized void begin(File folder) {
        stopWatching();
        File log = new File(folder, "logs/DungeonRunners.log");
        route.begin(log);
        current = this;
        watcher = new Thread(() -> {
            int id = 0;
            long nextCheck=0;
            ActivityManager.MemoryInfo info=new ActivityManager.MemoryInfo();
            while (!Thread.currentThread().isInterrupted()) {
                synchronized (this) {
                    if (watcher != Thread.currentThread()) return;
                    SceneIndex.Zone zone = route.poll(log);
                    // Keep the route current even during a cold load. A changed
                    // or cancelled area must never flash when the index is ready.
                    if (warmup.failed()) return;
                    int next = zone == null || !warmup.ready() ? 0 : route.epoch();
                    if (next != id) {
                        active = zone;
                        epoch = id = next;
                        setZone(buffer, id, 6, zone==null?0:zone.surfaceKey);
                    }
                }
                long now=SystemClock.uptimeMillis();
                if (memory!=null && id!=0 && now>=nextCheck) {
                    nextCheck=now+1800;
                    try {
                        memory.getMemoryInfo(info);
                        long spare=info.availMem-info.threshold;
                        int level=info.lowMemory || spare<32L*1024*1024 ? 2 :
                                spare<128L*1024*1024 || info.totalMem<=2L*1024*1024*1024 ? 1 : 0;
                        setPressure(buffer,level);
                    } catch (RuntimeException ignored) {
                        setPressure(buffer,1);
                    }
                }
                try { Thread.sleep(id == 0 ? 160 : 90); }
                catch (InterruptedException done) {return;}
            }
        }, "world-display");
        watcher.setDaemon(true);
        watcher.start();
    }
    synchronized void detail(boolean full) {
        if (current == this && active != null) setZone(buffer, epoch, full ? 7 : 6, active.surfaceKey);
    }
    private synchronized void stopWatching() {
        if (watcher != null) watcher.interrupt();
        watcher = null;
        if (current == this) current = null;
        active = null;
        epoch = 0;
        setZone(buffer, 0, 0, 0);
    }
    @Override public synchronized void close() {
        stopWatching();
        warmup.close();
        exchange.delete();
    }
}
