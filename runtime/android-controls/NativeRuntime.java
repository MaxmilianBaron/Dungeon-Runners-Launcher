package com.termux.x11;

import android.content.Context;
import android.system.Os;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.*;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

final class NativeRuntime {
    final Context context;
    final File base;
    final File root;
    final File libraries;
    final File game;
    final String clientHash;
    final RuntimeProfile profile;
    boolean gpu;
    boolean nativeGraphics;
    boolean serialGraphics;
    boolean strictMemory;
    boolean fastArm;
    AdaptivePerformance performance;
    private final android.app.ActivityManager.MemoryInfo memory = new android.app.ActivityManager.MemoryInfo();
    ShaderCache shaders;
    boolean shadersReady;
    final boolean lowMemory;
    boolean fileTextures;
    GameCodeCache privateGame;
    WorldEngine world3d;
    private static final String CLIENT_ID = "4ef50ede46874148890d2ec11dcc43c3ab40b92b68fb2e7133183f3adf6844f6";
    private static final String PACKAGE_ID = "8b73647eefe1f202c3f162ad18e0a3b3a981b36c4d1fbf0df6496f315f1d6176";
    private JSONObject readOnlyPackage;
    private File packageFolder() { return readOnlyPackage == null ? new File(base, "package-data") : game; }
    private File packageFile() { return new File(packageFolder(), "game.pkg"); }
    String textureMode = "Original";
    final List<String> executableBindings = new ArrayList<>();
    final List<String> requirementBindings = new ArrayList<>();

    NativeRuntime(Context context, String gamePath, String selected) throws Exception {
        this.context = context;
        context.getSystemService(android.app.ActivityManager.class).getMemoryInfo(memory);
        lowMemory = LowMemoryTextures.enabled(memory.totalMem);
        profile = RuntimeProfile.installed(android.os.Build.VERSION.SDK_INT, android.os.Build.SUPPORTED_ABIS, selected,
            android.system.Os.sysconf(android.system.OsConstants._SC_PAGESIZE), folder -> {
                String[] shipped = context.getAssets().list(folder);
                return shipped != null && Arrays.asList(shipped).contains("files.json");
            });
        if (gamePath == null) throw new IOException("The game installation folder is missing.");
        game = new File(gamePath).getCanonicalFile();
        for (String name : new String[]{"DungeonRunners.exe", "game.pki", "game.pkg"})
            if (!new File(game, name).isFile()) throw new IOException("Install the game before starting it.");
        clientHash = hash(new File(game, "DungeonRunners.exe"));
        base = new File(context.getFilesDir(), "game-runtime");
        root = new File(base, profile.rootName());
        File preferred = new File(context.getApplicationInfo().nativeLibraryDir);
        libraries = profile.legacy() && android.os.Process.is64Bit() ? new File(preferred.getParentFile(), "arm") : preferred;
        if (!new File(libraries, "libproot.so").isFile()) throw new IOException("This device needs a compatible game runtime.");
    }

    private int thermalStatus() {
        return android.os.Build.VERSION.SDK_INT >= 29
            ? context.getSystemService(android.os.PowerManager.class).getCurrentThermalStatus() : 0;
    }

    void choosePerformance(boolean automatic) {
        performance = new AdaptivePerformance(automatic, memory.totalMem, memory.availMem,
            memory.threshold, memory.lowMemory, thermalStatus());
    }

    void samplePressure() {
        context.getSystemService(android.app.ActivityManager.class).getMemoryInfo(memory);
        performance.observe(memory.availMem, memory.threshold, memory.lowMemory, thermalStatus());
    }

    void prepare() throws Exception {
        GameRuntimeActivity.message("Preparing game requirements…");
        root.mkdirs();
        for (String name : new String[]{"tmp", "proc", "dev", "system", "apex", "usr/bin", "usr/lib/" + profile.triplet, "root", "root/game", "etc", "runtime"}) child(root, name).mkdirs();
        link("bin", "usr/bin");
        link("lib", "usr/lib");
        if (!profile.win32()) prepareData("dungeon-runtime/wow64", "wow64-" + profile.id);
        prepareData(profile.win32() ? "dungeon-runtime" : profile.assets(), profile.legacy() ? "data" : "data-" + profile.id);
        JSONArray entries;
        try (InputStream input = context.getAssets().open(profile.assets() + "/files.json")) {
            entries = new JSONArray(new String(read(input, 1024 * 1024), java.nio.charset.StandardCharsets.UTF_8));
        }
        for (int i = 0; i < entries.length(); i++) {
            cancelled();
            JSONObject item = entries.getJSONObject(i);
            String name = item.getString("file");
            if (!name.matches("lib[a-zA-Z0-9_-]+\\.so")) throw new IOException("Invalid runtime library name.");
            File library = new File(libraries, name);
            if (!library.isFile()) throw new IOException("A packaged game library is missing.");
            String path = item.getString("path");
            if (profile.translator.isEmpty() && path.startsWith("opt/aardvark/wine/")) {
                File target = child(root, path);
                target.getParentFile().mkdirs();
                if (!target.isFile() || target.length() != 0 || Files.isSymbolicLink(target.toPath())) {
                    Files.deleteIfExists(target.toPath());
                    Files.createFile(target.toPath());
                }
                executableBindings.add(library.getPath() + ":/" + path);
            } else link(path, library.getPath());
        }
        link("usr/lib/" + profile.loader, profile.triplet + "/" + profile.loader);
        if (profile.id.equals("x86_64")) {
            child(root, "usr/lib64").mkdirs();
            link("lib64", "usr/lib64");
            link("usr/lib64/" + profile.loader, "../lib/" + profile.triplet + "/" + profile.loader);
        }
        write(child(root, "etc/passwd"), "root:x:0:0:Game:/root:/bin/bash\n");
        write(child(root, "etc/group"), "root:x:0:\n");
        write(child(root, "etc/hosts"), "127.0.0.1 localhost\n::1 localhost\n");
        write(child(root, "etc/nsswitch.conf"), "passwd: files\ngroup: files\nhosts: files dns\n");
        write(child(root, "etc/resolv.conf"), "nameserver 1.1.1.1\nnameserver 8.8.8.8\n");
        File scripts = new File(base, "scripts");
        scripts.mkdirs();
        Files.deleteIfExists(new File(scripts, "AardvarkWaits.log").toPath());
        for (String name : new String[]{"play.sh", "command.sh", "supervise.sh", "session.sh"})
            try (InputStream input = context.getAssets().open("dungeon-runtime/" + name)) {
                Files.copy(input, new File(scripts, name).toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
        for (String name : new String[]{"guest-memory", "guest-code.bin", "AardvarkInput.exe", "AardvarkTouch.dll", "AardvarkRuntimeCheck.exe", "AardvarkGraphicsCheck.exe", "AardvarkShaders.exe"}) {
            File target = new File(scripts, name);
            try (InputStream input = context.getAssets().open("dungeon-runtime/" + name)) {
                Files.copy(input, target.toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
            Os.chmod(target.getPath(), 0700);
        }
        for (String command : new String[]{"wine", "wineserver"})
            write(child(root, "usr/local/bin/aardvark-" + command), "#!/bin/bash\nexec " + profile.command(command) + " \"$@\"\n");
        for (String command : new String[]{"aardvark-wine", "aardvark-wineserver"}) Os.chmod(child(root, "usr/local/bin/" + command).getPath(), 0700);
        preparePackages();
        new File(game, "logs").mkdirs();
        File user = new File(game, "config/User.cfg");
        if (user.length() > 1024 * 1024) throw new IOException("Game settings are too large.");
        String config = user.isFile() ? new String(Files.readAllBytes(user.toPath()), java.nio.charset.StandardCharsets.UTF_8) : "";
        File displayReady = new File(base, "display-ready");
        if (!displayReady.isFile() || !new String(Files.readAllBytes(displayReady.toPath()), java.nio.charset.StandardCharsets.UTF_8).trim().equals("2")) {
            if (!new File(base, "previous-display.cfg").exists()) write(new File(base, "previous-display.cfg"), config);
            String settings = "Fullscreen = false\nWindowedWidth = 800\nWindowedHeight = 600\nWindowedX = 0\nWindowedY = 0\nPipeline = VFPF\nBenchmarked = true\nAntiAlias = 0\nFoliageAmount = 0\nLightBloom = 0\nShadows = false\nSpecular = false\nVSynch = false\nUISize = 3";
            Set<String> keys = new HashSet<>();
            for (String setting : settings.split("\n")) keys.add(setting.split("=", 2)[0].trim().toLowerCase(Locale.ROOT));
            StringBuilder retained = new StringBuilder();
            boolean display = false;
            for (String line : config.split("\r?\n")) {
                String value = line.trim();
                if (value.startsWith("[") && value.endsWith("]")) display = value.equalsIgnoreCase("[Display]");
                if (display && keys.contains(value.split("=", 2)[0].trim().toLowerCase(Locale.ROOT))) continue;
                retained.append(line).append('\n');
                if (value.equalsIgnoreCase("[Display]")) retained.append(settings).append('\n');
            }
            config = retained.toString();
            if (!config.toLowerCase(Locale.ROOT).contains("[display]")) config += "\n[Display]\n" + settings + "\n";
            write(user, config);
            write(displayReady, "2\n");
        }
        String windowed = GameDisplay.configure(config);
        if (!windowed.equals(config)) write(user, windowed);
    }

    private void prepareData(String assets, String marker) throws Exception {
        JSONObject data;
        try (InputStream input = context.getAssets().open(assets + "/data.json")) {
            data = new JSONObject(new String(read(input, 4096), java.nio.charset.StandardCharsets.UTF_8));
        }
        String revision = data.getString("sha256");
        long expected = data.getLong("unpackedSize");
        if (!revision.matches("[0-9a-f]{64}") || expected <= 0 || expected > 1024L * 1024 * 1024)
            throw new IOException("Invalid runtime data revision.");
        File ready = new File(base, marker + "-ready");
        if (ready.isFile() && ready.length() <= 128 && new String(Files.readAllBytes(ready.toPath()), java.nio.charset.StandardCharsets.UTF_8).trim().equals(revision)) return;
        if (base.getUsableSpace() < expected + 128L * 1024 * 1024) throw new IOException("Game requirements need more free internal storage.");
        try (InputStream input = dataInput(assets, revision)) {
            java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
            byte[] block = new byte[131072]; int count;
            while ((count = input.read(block)) != -1) {
                cancelled();
                digest.update(block, 0, count);
            }
            StringBuilder value = new StringBuilder();
            for (byte part : digest.digest()) value.append(String.format(Locale.ROOT, "%02x", part & 255));
            if (!value.toString().equals(revision)) throw new IOException("Packaged game requirements are damaged. Reinstall the launcher.");
        }
        long total = 0;
        Set<String> names = new HashSet<>();
        try (ZipInputStream zip = new ZipInputStream(dataInput(assets, revision))) {
            ZipEntry entry;
            byte[] block = new byte[131072];
            while ((entry = zip.getNextEntry()) != null) {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                if (!names.add(entry.getName()) || names.size() > 20000) throw new IOException("Invalid runtime archive inventory.");
                File target = child(root, entry.getName());
                if (entry.isDirectory()) { target.mkdirs(); continue; }
                target.getParentFile().mkdirs();
                File pending = new File(target.getPath() + ".pending");
                try {
                    try (FileOutputStream output = new FileOutputStream(pending)) {
                        int count;
                        while ((count = zip.read(block)) != -1) {
                            cancelled();
                            total += count;
                            if (total > expected) throw new IOException("The runtime archive is too large.");
                            output.write(block, 0, count);
                        }
                    }
                    if (!target.isFile() || target.length() != pending.length() || !Arrays.equals(checksum(target), checksum(pending))) {
                        Files.move(pending.toPath(), target.toPath(), StandardCopyOption.REPLACE_EXISTING);
                        Os.chmod(target.getPath(), 0700);
                        if (entry.getTime() >= 0) target.setLastModified(entry.getTime());
                    }
                } finally { Files.deleteIfExists(pending.toPath()); }
            }
        }
        if (total != expected) throw new IOException("The runtime archive is incomplete.");
        write(ready, revision + "\n");
    }

    private InputStream dataInput(String assets, String revision) throws IOException {
        if (assets.equals("dungeon-runtime/wow64")) {
            File archive = new File(base, "downloads/" + revision + ".zip");
            if (!archive.getCanonicalFile().equals(new File(base.getCanonicalFile(), "downloads/" + revision + ".zip"))) throw new IOException("Invalid runtime download path.");
            return new FileInputStream(archive);
        }
        return context.getAssets().open(assets + "/data.zip");
    }

    ProcessBuilder wine(String... arguments) {
        ArrayList<String> values = new ArrayList<>();
        values.add("/bin/bash");
        values.add("/runtime/scripts/command.sh");
        values.addAll(Arrays.asList(arguments));
        return command(values.toArray(new String[0]));
    }

    ProcessBuilder preflight() {
        return profile.legacy() ? command("/usr/local/bin/box86", "/runtime/scripts/guest-memory", "/runtime/scripts/guest-code.bin")
            : wine("/runtime/scripts/AardvarkRuntimeCheck.exe");
    }

    boolean prefixReady() throws IOException {
        WinePrefix prefix = new WinePrefix(root);
        return profile.win32() ? prefix.legacyReady() : prefix.ready();
    }

    void repairPrefix() throws IOException { new WinePrefix(root).repair(); }

    void finishPrefix() throws IOException {
        if (!profile.win32()) new WinePrefix(root).finish();
        else if (!prefixReady()) throw new IOException("Wine initialization is incomplete. Reopen the launcher to retry.");
    }

    private String graphicsInputs;
    String checkIdentity() throws Exception {
        if (graphicsInputs == null) {
            File apk = new File(context.getApplicationInfo().sourceDir);
            try { graphicsInputs = RuntimeCheckCache.packagedInputs(apk, profile.id); }
            catch (IOException unreadable) { graphicsInputs = apk.getPath()+":"+apk.lastModified()+":"+apk.length(); }
        }
        String platform = "2:" + profile.id + ":" + android.os.Build.FINGERPRINT + ":" + graphicsInputs
            + ":" + Os.sysconf(android.system.OsConstants._SC_PAGESIZE);
        ArrayList<File> files = new ArrayList<>();
        for (String folder : new String[]{"system32", "syswow64"}) {
            File[] libraries = child(root, "root/.wine/drive_c/windows/" + folder).listFiles(
                file -> file.isFile() && (file.getName().endsWith(".dll") || file.getName().endsWith(".exe")));
            if (libraries != null) { Arrays.sort(libraries); files.addAll(Arrays.asList(libraries)); }
        }
        return RuntimeCheckCache.identity(platform, files.toArray(new File[0]));
    }

    String graphicsIdentity() throws Exception {
        return RuntimeCheckCache.identity(checkIdentity() + ":" + gpu + ":" + nativeGraphics + ":" + serialGraphics
            + ":" + fastArm + ":" + strictMemory + ":" + profile.softwareDriver()
            + (fileTextures ? ":texture-files" : privateGame == null ? "" : ":compact"));
    }

    String renderer() { return !gpu ? "software" : nativeGraphics ? "OpenGL ES (VirGL/native)" : "Vulkan (VirGL/ANGLE)"; }

    boolean requirementsReady() throws Exception {
        requirementBindings.clear();
        List<File> selected = GameRequirements.select(game, child(root, "root/.wine/drive_c/windows/" + profile.windowsLibraries()));
        if (selected == null) return false;
        for (File file : selected)
            if (!file.getParentFile().equals(game) && new File(game, file.getName()).exists())
                requirementBindings.add(file.getPath() + ":/root/game/" + file.getName());
        return true;
    }

    File requirementInstaller() throws Exception {
        String digest = "053f76dcbb28802e23341b6a787e3b0791c0fa5c8d4d011b1044172dbf89c73b";
        File archive = new File(base, "downloads/" + digest + ".zip");
        if (archive.length() != 100275120 || !hash(archive).equals(digest)) throw new IOException("Reopen the launcher to download the missing game requirements.");
        File executable = new File(base, "downloads/directx.exe");
        Files.deleteIfExists(executable.toPath());
        Os.symlink(archive.getName(), executable.getPath());
        File setup = child(root, "root/.wine/drive_c/AardvarkRequirements");
        clearRequirementStaging(setup);
        if (!setup.mkdirs()) throw new IOException("Cannot prepare game requirement staging.");
        return setup;
    }

    File selectRequirements(File setup) throws Exception {
        File selected = new File(setup, "required");
        selected.mkdirs();
        for (String name : new String[]{"DXSETUP.exe", "DSETUP.dll", "dsetup32.dll", "dxupdate.cab", "OCT2006_d3dx9_31_x86.cab", "Nov2008_d3dx9_40_x86.cab"}) {
            File file = new File(setup, name);
            if (!file.isFile() || file.length() == 0) throw new IOException("Game requirement extraction failed.");
            Files.copy(file.toPath(), new File(selected, name).toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        return selected;
    }

    void cleanRequirements(File setup) throws Exception {
        clearRequirementStaging(setup);
        Files.deleteIfExists(new File(base, "downloads/directx.exe").toPath());
        Files.deleteIfExists(new File(base, "downloads/053f76dcbb28802e23341b6a787e3b0791c0fa5c8d4d011b1044172dbf89c73b.zip").toPath());
    }

    private void clearRequirementStaging(File setup) throws Exception {
        File expected = child(root.getCanonicalFile(), "root/.wine/drive_c/AardvarkRequirements");
        if (!setup.getCanonicalFile().equals(expected)) throw new IOException("Invalid requirement staging folder.");
        if (!setup.exists()) return;
        try (java.util.stream.Stream<java.nio.file.Path> paths = Files.walk(setup.toPath())) {
            for (java.nio.file.Path path : paths.sorted(Comparator.reverseOrder()).toArray(java.nio.file.Path[]::new)) Files.delete(path);
        }
    }

    private static String hash(File file) throws Exception {
        StringBuilder value = new StringBuilder();
        for (byte part : checksum(file)) value.append(String.format(Locale.ROOT, "%02x", part & 255));
        return value.toString();
    }

    private void preparePackages() throws Exception {
        File folder = new File(base, "package-data");
        folder.mkdirs();
        // Keep the installed package read-only. Compiled shaders are stored as a small
        // suffix and appended to the input stream only while deriving the working set.
        if (world3d != null && CLIENT_ID.equals(clientHash) && ShaderCache.INDEX.equals(hash(new File(game,"game.pki")))) {
            File source = new File(game,"game.pkg");
            File record = new File(folder,"game.pkg.json");
            long length = source.length(), modified = source.lastModified();
            String digest = "";
            if (record.isFile() && record.length() <= 4096) {
                try {
                    JSONObject previous = new JSONObject(new String(Files.readAllBytes(record.toPath()),java.nio.charset.StandardCharsets.UTF_8));
                    if (source.getPath().equals(previous.optString("source")) && length == previous.optLong("length")
                        && modified == previous.optLong("modified")) digest = previous.optString("sha256");
                } catch (org.json.JSONException ignored) { }
            }
            if (!PACKAGE_ID.equals(digest)) digest = hash(source);
            if (source.length() != length || source.lastModified() != modified) throw new IOException("Game data changed during preparation.");
            if (PACKAGE_ID.equals(digest)) {
                readOnlyPackage = new JSONObject().put("source", source.getPath()).put("length",length).put("modified",modified).put("sha256",digest);
                if (!record.exists()) write(record,readOnlyPackage.toString());
                return;
            }
        }
        for (String name : new String[]{"game.pki", "game.pkg"}) {
            File source = new File(game, name);
            File target = new File(folder, name);
            File record = new File(folder, name + ".json");
            long length = source.length();
            long modified = source.lastModified();
            if (record.isFile() && record.length() <= 4096 && target.isFile()) {
                try {
                    JSONObject previous = new JSONObject(new String(Files.readAllBytes(record.toPath()), java.nio.charset.StandardCharsets.UTF_8));
                    long prepared = previous.optLong("preparedLength", length);
                    if (prepared >= length && prepared <= length + 8L * 1024 * 1024 && target.length() == prepared
                        && previous.getString("source").equals(source.getPath()) && previous.getLong("length") == length && previous.getLong("modified") == modified) continue;
                } catch (org.json.JSONException ignored) { }
            }
            GameRuntimeActivity.message("Preparing game data…");
            if (folder.getUsableSpace() < length + 128L * 1024 * 1024) throw new IOException("Game data needs more free internal storage.");
            File pending = new File(folder, name + ".pending");
            java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
            try {
            long copied = RuntimeFiles.copyPending(source, pending, digest);
                if (copied != length || source.length() != length || source.lastModified() != modified) throw new IOException("Game data changed while preparing it. Please retry.");
                Files.move(pending.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                Os.chmod(target.getPath(), 0600);
                StringBuilder checksum = new StringBuilder();
                for (byte value : digest.digest()) checksum.append(String.format(Locale.ROOT, "%02x", value & 255));
                JSONObject details = new JSONObject().put("source", source.getPath()).put("length", length).put("modified", modified).put("sha256", checksum.toString());
                write(record, details.toString());
            } finally {
                Files.deleteIfExists(pending.toPath());
            }
        }
    }

    boolean prepareShaders() throws Exception {
        File data = packageFolder();
        JSONObject packageRecord = readOnlyPackage != null ? readOnlyPackage : new JSONObject(new String(Files.readAllBytes(new File(data, "game.pkg.json").toPath()), java.nio.charset.StandardCharsets.UTF_8));
        if (!clientHash.equals(CLIENT_ID)
            || !packageRecord.getString("sha256").equals(PACKAGE_ID)
            || !hash(new File(data, "game.pki")).equals(ShaderCache.INDEX)) return false;
        String identity = ShaderCache.hash(("2:" + clientHash + ":" + ShaderCache.INDEX + ":" + packageRecord.getString("sha256")
            + ":" + packageRecord.getLong("length") + ":" + packageRecord.getLong("modified")).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        shaders = new ShaderCache(data, new File(base, "shader-cache"), identity,
                packageRecord.getLong("length"), ShaderCache.INDEX, readOnlyPackage != null);
        if (readOnlyPackage != null) shaders.migrate(new File(base, "package-data/game.pkg"));
        shadersReady = shaders.ready();
        if (shadersReady) return false;
        shaders.prepare();
        return true;
    }

    void prepareShaderCompiler() throws IOException {
        shaders.compiler(new File(game, "d3dx9_31.dll"), child(root, "root/.wine/drive_c/windows/" + profile.windowsLibraries() + "/d3dx9_31.dll"));
    }

    void finishShaders() throws Exception {
        shaders.complete();
        if (readOnlyPackage != null) { shadersReady = true; return; }
        File record = new File(base, "package-data/game.pkg.json");
        JSONObject details = new JSONObject(new String(Files.readAllBytes(record.toPath()), java.nio.charset.StandardCharsets.UTF_8));
        details.put("preparedLength", new File(base, "package-data/game.pkg").length());
        write(record, details.toString());
        shadersReady = true;
    }

    boolean canPrepareTextures() {
        long packageSize = privateGame == null ? packageFile().length() : 0;
        return shadersReady && !fileTextures && base.getUsableSpace() >= packageSize + 320L * 1024 * 1024;
    }

    void prepareMobileGame(String renderingSetting, boolean compactRecovery) throws Exception {
        if ((world3d == null && !lowMemory && !compactRecovery && !performance.compact) || !shadersReady) return;
        if (privateGame == null) prepareCompactGame(performance.smallTextures ? "Performance" : renderingSetting);
        if (!compactRecovery || privateGame == null || fileTextures) return;
        GameRuntimeActivity.message("Preparing compatible textures…");
        try {
            TextureFiles.enable(privateGame.folder);
            fileTextures = true;
            textureMode += " (file textures)";
        } catch (InterruptedIOException cancelled) {
            throw cancelled;
        } catch (IOException unavailable) {
            android.util.Log.w("DungeonRuntime", "Cannot prepare texture files", unavailable);
        }
    }

    private void prepareCompactGame(String renderingSetting) throws Exception {
        GameRuntimeActivity.message(world3d == null ? "Preparing graphics…" : "Preparing 3D graphics…");
        File folder = world3d == null ? new File(base, "compact-game") : WorldEngine.gameFolder(base);
        MobilePackage compact = world3d == null
                ? new MobilePackage(folder, LowMemoryTextures.limitFor(renderingSetting), performance.compactEffects)
                : new MobilePackage(folder, 128, false);
        try {
            if (!compact.prepare(packageFile(), shaders.index(), clientHash, shaders.extension())) {
                textureMode = "Original (cache unavailable)";
                return;
            }
        } catch (InterruptedIOException cancelled) {
            throw cancelled;
        } catch (IOException unavailable) {
            textureMode = "Original (cache verification failed)";
            android.util.Log.w("DungeonRuntime", "Cannot prepare low-memory graphics", unavailable);
            return;
        }
        GameCodeCache staged = new GameCodeCache(folder);
        if (!staged.stage(game, clientHash)) return;
        privateGame = staged;
        if (readOnlyPackage != null && shaders.ready()) {
            // Only discard the replaceable scratch file owned by the previous version.
            File old = new File(base, "package-data/game.pkg");
            if (old.isFile() && old.getAbsoluteFile().equals(old.getCanonicalFile())
                    && !old.getCanonicalFile().equals(packageFile().getCanonicalFile())
                    && old.length() == packageFile().length() + shaders.extension().length()) {
                old.delete();
            }
        }
        textureMode = world3d == null ? compact.description : "3D with original textures";
    }

    File workingGame() { return privateGame == null ? game : privateGame.folder; }

    private void link(String name, String value) throws Exception {
        File destination = child(root, name);
        destination.getParentFile().mkdirs();
        cancelled();
        try {
            if (Os.readlink(destination.getPath()).equals(value)) return;
        } catch (android.system.ErrnoException error) {
            if (error.errno != android.system.OsConstants.ENOENT && error.errno != android.system.OsConstants.EINVAL) throw error;
        }
        Files.deleteIfExists(destination.toPath());
        Os.symlink(value, destination.getPath());
    }

    ProcessBuilder command(String... task) {
        ArrayList<String> args = new ArrayList<>(Arrays.asList(new File(libraries, "libproot.so").getPath(), "--kill-on-exit", "--link2symlink", "-0", "-r", root.getPath(),
            "-b", "/dev", "-b", "/proc", "-b", "/system", "-b", "/apex", "-b", libraries.getPath(), "-b", workingGame().getPath() + ":/root/game",
            "-b", base.getPath() + ":/runtime", "-b", new File(root, "tmp").getPath() + ":/tmp", "-w", "/root/game",
            "/system/bin/env", "-i", "HOME=/root", "PATH=/usr/local/bin:/usr/bin:/bin:/system/bin", "LANG=C.UTF-8", "TMPDIR=/tmp",
            "DISPLAY=:7", "WINEPREFIX=/root/.wine", "WINEARCH=" + profile.wineArch(), "WINE_ANDROID_IMAGE_COPY=1", "BOX86_LOG=0", "BOX86_DYNAREC=1", "BOX86_LD_LIBRARY_PATH=/opt/aardvark/wine/lib",
            "BOX64_LOG=0", "BOX64_DYNAREC=1", "BOX64_DYNAREC_STRONGMEM=" + (strictMemory ? "3" : "1"), "BOX64_LD_LIBRARY_PATH=/opt/aardvark/wine/lib/wine/x86_64-unix:/opt/aardvark/wine/deps",
            "LIBGL_ALWAYS_SOFTWARE=1", "GALLIUM_DRIVER=" + (gpu ? "virpipe" : profile.softwareDriver()), "VTEST_SOCKET_NAME=/tmp/.aardvark-gpu", "LP_NUM_THREADS=2", "WINEDLLOVERRIDES=mscoree,mshtml=;winemenubuilder.exe=d;d3d9=b;d3dx9_31,d3dx9_40=n,b",
            "WINEDEBUG=-all,err+all", "WINELOADER=/usr/local/bin/aardvark-wine", "WINESERVER=/usr/local/bin/aardvark-wineserver"));
        if (new File("/linkerconfig").isDirectory()) args.addAll(1, Arrays.asList("-b", "/linkerconfig"));
        if (privateGame == null && readOnlyPackage == null) args.addAll(args.indexOf("-w"), Arrays.asList(
            "-b", new File(base, "package-data/game.pkg").getPath() + ":/root/game/game.pkg",
            "-b", (shadersReady ? shaders.index() : new File(base, "package-data/game.pki")).getPath() + ":/root/game/game.pki"));
        if (world3d != null) {
            args.addAll(args.indexOf("-w"), Arrays.asList("-b", world3d.mount()));
            args.add("DR_WORLD3D_RENDERER=1");
        }
        for (String binding : executableBindings) args.addAll(1, Arrays.asList("-b", binding));
        for (String binding : requirementBindings) args.addAll(args.indexOf("-w"), Arrays.asList("-b", binding));
        args.add("WINE_D3D_CONFIG=csmt=" + (serialGraphics ? "0" : "1"));
        if (fastArm) args.addAll(Arrays.asList("mesa_glthread=true", "vblank_mode=0"));
        if (lowMemory || privateGame != null) args.addAll(Arrays.asList("MALLOC_ARENA_MAX=2", "MALLOC_TRIM_THRESHOLD_=131072"));
        args.addAll(Arrays.asList(task));
        args.addAll(0, Arrays.asList(new File(libraries, "libtalloc.so").getPath()
            + ":" + new File(libraries, "libandroid-shmem.so").getPath(), libraries.getPath()));
        args.addAll(0, Arrays.asList("/system/bin/sh", new File(base, "scripts/supervise.sh").getPath()));
        ProcessBuilder process = new ProcessBuilder(args).directory(base).redirectErrorStream(true);
        Map<String,String> env = process.environment();
        env.put("PROOT_LOADER", new File(libraries, "libproot-loader.so").getPath());
        env.put("PROOT_TMP_DIR", new File(root, "tmp").getPath());
        env.remove("PROOT_NO_SECCOMP");
        env.remove("LD_PRELOAD");
        env.remove("LD_LIBRARY_PATH");
        return process;
    }

    private static File child(File root, String name) throws IOException {
        if (name.isEmpty() || name.startsWith("/") || name.contains("\\") || Arrays.asList(name.split("/")).contains("..")) throw new IOException("Invalid runtime path.");
        return new File(root, name);
    }

    private static void write(File path, String value) throws IOException {
        cancelled();
        path.getParentFile().mkdirs();
        byte[] bytes = value.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        if (path.isFile() && path.length() == bytes.length && Arrays.equals(Files.readAllBytes(path.toPath()), bytes)) return;
        File pending = new File(path.getPath() + ".pending");
        Files.write(pending.toPath(), bytes);
        Files.move(pending.toPath(), path.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private static byte[] read(InputStream input, int limit) throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        byte[] block = new byte[8192]; int count;
        while ((count = input.read(block)) != -1) {
            cancelled();
            if (output.size() + count > limit) throw new IOException("Runtime metadata is too large.");
            output.write(block, 0, count);
        }
        return output.toByteArray();
    }

    private static byte[] checksum(File file) throws Exception {
        java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
        try (InputStream input = new FileInputStream(file)) {
            byte[] block = new byte[32768];
            int count;
            while ((count = input.read(block)) != -1) {
                cancelled();
                digest.update(block, 0, count);
            }
        }
        return digest.digest();
    }

    private static void cancelled() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException("Game preparation was cancelled.");
    }
}
