package com.termux.x11;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.MessageDigest;

final class RuntimeCheckCache {
    private final File record;

    RuntimeCheckCache(File record) { this.record = record; }

    boolean matches(String identity) {
        try {
            return record.isFile() && record.length() == 64
                && identity.equals(new String(Files.readAllBytes(record.toPath()), StandardCharsets.US_ASCII));
        } catch (IOException ignored) { return false; }
    }

    void complete(String identity) {
        Path pending = null;
        try {
            if (!identity.matches("[0-9a-f]{64}")) throw new IllegalArgumentException("Invalid runtime identity.");
            pending = Files.createTempFile(record.getParentFile().toPath(), "runtime-check-", ".pending");
            Files.write(pending, identity.getBytes(StandardCharsets.US_ASCII));
            Files.move(pending, record.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException ignored) {
        } finally {
            if (pending != null) try { Files.deleteIfExists(pending); } catch (IOException ignored) { }
        }
    }

    void invalidate() { try { Files.deleteIfExists(record.toPath()); } catch (IOException ignored) { } }

    // Shared probes and scripts affect every runtime. ARMv7 has the root
    // payload. Intel 32 shares the Win32 data, but has its own ELF manifest.
    private static boolean usesAsset(String entry, String abi) {
        String prefix = "assets/dungeon-runtime/";
        if (!entry.startsWith(prefix)) return false;
        String asset = entry.substring(prefix.length());
        if (asset.startsWith("licenses/") || asset.equals("licenses.json")) return false;
        if (asset.startsWith("arm64-v8a/") || asset.startsWith("x86_64/") || asset.startsWith("x86/"))
            return asset.startsWith(abi + "/");
        if (asset.startsWith("wow64/")) return abi.equals("arm64-v8a") || abi.equals("x86_64");
        if (abi.equals("x86") && (asset.equals("data.json") || asset.equals("data.zip"))) return true;
        if (asset.equals("data.json") || asset.equals("data.zip") || asset.equals("files.json")
                || asset.equals("guest-code.bin") || asset.equals("guest-memory"))
            return abi.equals("armeabi-v7a");
        return true;
    }

    /** Version the guest graphics tests by their inputs, not by the launcher's install directory.
     * Entry CRCs are change detectors inside the Android-verified APK, never trust anchors. */
    static String packagedInputs(File apk, String abi) throws IOException {
        java.util.List<String> records = new java.util.ArrayList<>();
        try (java.util.zip.ZipFile zip = new java.util.zip.ZipFile(apk)) {
            java.util.Enumeration<? extends java.util.zip.ZipEntry> all = zip.entries();
            String libraries="lib/"+abi+"/";
            while (all.hasMoreElements()) {
                java.util.zip.ZipEntry entry=all.nextElement();
                String key=entry.getName();
                if (entry.isDirectory()) continue;
                if (usesAsset(key, abi) ||
                    (key.startsWith(libraries) && !key.endsWith("/libworld3d.so") && !key.endsWith("/libxamarin-app.so")
                        && !key.contains("monodroid") && !key.contains("libaot-")
                        && !key.contains("/libassemblies.") && !key.contains("/libmonosgen"))) {
                    records.add(key+"|"+entry.getSize()+"|"+entry.getCrc());
                }
            }
        }
        if (records.isEmpty()) throw new IOException("Missing graphics runtime metadata");
        java.util.Collections.sort(records);
        return String.join("\n",records);
    }

    static String identity(String platform, File... files) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        digest.update(platform.getBytes(StandardCharsets.UTF_8));
        for (File file : files) {
            digest.update(("\n" + file.getPath() + "\n" + file.length() + "\n" + file.lastModified()).getBytes(StandardCharsets.UTF_8));
        }
        StringBuilder value = new StringBuilder();
        for (byte part : digest.digest()) value.append(String.format(java.util.Locale.ROOT, "%02x", part & 255));
        return value.toString();
    }
}
