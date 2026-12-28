package com.termux.x11;

import java.io.IOException;
import java.util.Arrays;

final class RuntimeProfile {
    final String id;
    final String triplet;
    final String loader;
    final String translator;

    private RuntimeProfile(String id, String triplet, String loader, String translator) {
        this.id = id;
        this.triplet = triplet;
        this.loader = loader;
        this.translator = translator;
    }

    private static final String[] PROFILES = {"x86_64", "x86", "armeabi-v7a", "arm64-v8a"};
    interface Inventory { boolean contains(String path) throws IOException; }

    static RuntimeProfile installed(int api, String[] abis, String requested, long pageSize, Inventory inventory) throws IOException {
        java.util.List<String> usable = new java.util.ArrayList<>();
        for (String id : PROFILES) {
            if (!Arrays.asList(abis).contains(id)) continue;
            String folder = id.equals("armeabi-v7a") ? "dungeon-runtime" : "dungeon-runtime/" + id;
            if (inventory.contains(folder)) usable.add(id);
        }
        return select(api, usable.toArray(new String[0]), requested, true, pageSize);
    }

    static RuntimeProfile select(int api, String[] abis, String requested) throws IOException {
        return select(api, abis, requested, false);
    }

    static RuntimeProfile select(int api, String[] abis, String requested, boolean intel32) throws IOException {
        return select(api, abis, requested, intel32, 4096);
    }

    static RuntimeProfile select(int api, String[] abis, String requested, boolean intel32, long pageSize) throws IOException {
        if (api < 26) throw new IOException("Playing requires Android 8 or later.");
        String selected = null;
        for (String abi : PROFILES)
            if ((!abi.equals("x86") || intel32) && Arrays.asList(abis).contains(abi)) { selected = abi; break; }
        if (pageSize > 4096 && "armeabi-v7a".equals(selected) && Arrays.asList(abis).contains("arm64-v8a"))
            selected = "arm64-v8a";
        if (selected == null || requested != null && !requested.equals(selected))
            throw new IOException("This device has no compatible game runtime.");
        if (selected.equals("x86")) return new RuntimeProfile(selected, "i386-linux-gnu", "ld-linux.so.2", "");
        if (selected.equals("armeabi-v7a")) return new RuntimeProfile(selected, "arm-linux-gnueabihf", "ld-linux-armhf.so.3", "box86");
        if (selected.equals("arm64-v8a")) return new RuntimeProfile(selected, "aarch64-linux-gnu", "ld-linux-aarch64.so.1", "box64");
        return new RuntimeProfile(selected, "x86_64-linux-gnu", "ld-linux-x86-64.so.2", "");
    }

    boolean win32() { return legacy() || id.equals("x86"); }
    boolean legacy() { return id.equals("armeabi-v7a"); }
    String rootName() { return legacy() ? "rootfs" : "rootfs-" + id; }
    String assets() { return legacy() ? "dungeon-runtime" : "dungeon-runtime/" + id; }
    String wineArch() { return win32() ? "win32" : "win64"; }
    String softwareDriver() { return legacy() ? "softpipe" : "llvmpipe"; }
    String windowsLibraries() { return win32() ? "system32" : "syswow64"; }
    String command(String binary) {
        return (translator.isEmpty() ? "" : "/usr/local/bin/" + translator + " ") + "/opt/aardvark/wine/bin/" + binary;
    }
}
