package com.termux.x11;

import java.io.*;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** A private working directory keeps live Wine mappings independent of shared storage. */
final class GameCodeCache {
    private static final String[] BINARIES = {
        "DungeonRunners.exe", "fmodex.dll", "dbghelp.dll", "d3dx9_31.dll", "d3dx9_40.dll"
    };
    final File folder;
    private File user;
    private String before;

    GameCodeCache(File folder) { this.folder = folder; }

    List<File> prepare(File game, String clientHash) throws Exception {
        MobilePackage.cancelled();
        if ((!folder.mkdirs() && !folder.isDirectory()) || folder.getUsableSpace() < 128L * 1024 * 1024)
            return Collections.emptyList();
        List<File> files = new ArrayList<>();
        for (String name : BINARIES) {
            File source = new File(game, name), target = new File(folder, name);
            if (!source.isFile() && !name.equals(BINARIES[0])) {
                Files.deleteIfExists(target.toPath());
                continue;
            }
            if (!source.getCanonicalFile().equals(source.getAbsoluteFile()) || source.length() < 1 ||
                source.length() > 32L * 1024 * 1024) throw new IOException("Unexpected game binary.");
            String hash = name.equals(BINARIES[0]) ? clientHash : MobilePackage.sha256(source);
            if (name.equals(BINARIES[0]) && !hash.equals(MobilePackage.sha256(source)))
                throw new IOException("The game changed during preparation.");
            if (!target.isFile() || !hash.equals(MobilePackage.sha256(target))) {
                File pending = new File(folder, name + ".pending");
                try {
                    Files.copy(source.toPath(), pending.toPath(), StandardCopyOption.REPLACE_EXISTING);
                    if (!hash.equals(MobilePackage.sha256(pending))) throw new IOException("Game copy failed verification.");
                    Files.move(pending.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                } finally { Files.deleteIfExists(pending.toPath()); }
            }
            files.add(target);
        }
        return files;
    }

    boolean stage(File game, String clientHash) throws Exception {
        if (prepare(game, clientHash).isEmpty()) return false;
        File config = new File(folder, "config");
        Files.createDirectories(config.toPath());
        Files.createDirectories(new File(folder, "logs").toPath());
        Files.createDirectories(new File(folder, "DFData/cache/data").toPath());
        for (String name : new String[]{"DungeonRunners.cfg", "default.cfg", "resourcemanager.cfg", "User.cfg"}) {
            File original = new File(game, "config/" + name);
            if (!original.getCanonicalFile().equals(original.getAbsoluteFile())) throw new IOException("Invalid settings path.");
            byte[] content = ShaderCache.read(original, 1024 * 1024);
            ShaderCache.atomic(new File(config, name), content);
            if (name.equals("User.cfg")) {
                user = original;
                before = ShaderCache.hash(content);
            }
        }
        return true;
    }

    // Only copy back settings after a clean exit and if no external edit raced the game.
    boolean saveSettings() throws Exception {
        if (user == null) return true;
        byte[] current = ShaderCache.read(new File(folder, "config/User.cfg"), 1024 * 1024);
        if (before.equals(ShaderCache.hash(current))) return true;
        if (!user.getCanonicalFile().equals(user.getAbsoluteFile()) || !user.isFile()) return false;
        File pending = File.createTempFile(".mobile-user-", ".tmp", user.getParentFile());
        try {
            Files.write(pending.toPath(), current);
            if (!before.equals(MobilePackage.sha256(user))) return false;
            Files.move(pending.toPath(), user.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            return true;
        } finally { Files.deleteIfExists(pending.toPath()); }
    }
}
