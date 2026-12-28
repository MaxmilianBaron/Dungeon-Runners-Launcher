package com.termux.x11;

import java.io.*;
import java.util.Locale;
import java.util.zip.*;

/** Select existing mip levels without transcoding or decompressing pixels. */
final class LowMemoryTextures implements Closeable {
    private static final int HEADER = 128;
    private static final int MAX_BYTES = 2 * 1024 * 1024;
    private final int limit;
    private final boolean compactEffects;
    private final byte[] scratch = new byte[MAX_BYTES];
    private final Inflater inflater = new Inflater();
    private final Deflater deflater = new Deflater(Deflater.BEST_SPEED);
    int decodedSize;
    // The device material resolver uses this level only as an exact lookup key.
    int levelKey, levelCheck;
    private final java.util.zip.CRC32 crc = new java.util.zip.CRC32();
    private final java.util.zip.Adler32 adler = new java.util.zip.Adler32();
    long savedBytes;
    int count;

    LowMemoryTextures() { this(128); }

    LowMemoryTextures(int limit) {
        this(limit, false);
    }

    LowMemoryTextures(int limit, boolean compactEffects) {
        if (limit != 128 && limit != 64) throw new IllegalArgumentException("Invalid texture limit.");
        this.limit = limit;
        this.compactEffects = compactEffects;
    }

    static boolean enabled(long memoryBytes) {
        return memoryBytes > 0 && memoryBytes <= 3L * 1024 * 1024 * 1024;
    }

    // The working package is prepared before the graphics backend on warm starts.
    static int limitFor(String renderingSetting) {
        return "Performance".equals(renderingSetting) ? 64 : 128;
    }

    private static boolean interfaceAsset(String s) {
        return s.startsWith("ui") || s.contains("ingameui") || s.contains("newui")
            || s.contains("font") || s.contains("icon") || s.contains("minimap") || s.contains("_map")
            || s.startsWith("load_") || s.startsWith("adframe") || s.startsWith("adbackground")
            || s.contains("menu") || s.contains("cursor") || s.contains("overlay") || s.contains("logo")
            || s.contains("panel") || s.contains("hud") || s.contains("interface") || s.contains("button")
            || s.contains("splash") || s.contains("login") || s.contains("atlas") || s.contains("dialog");
    }

    // Keep base color and geometry detail. Scale secondary effect maps only.
    int textureLimit(String name) {
        String s = name.toLowerCase(Locale.ROOT);
        if (interfaceAsset(s)) return 0;
        if (compactEffects && (s.startsWith("effect_") || s.contains("_effect_")
                || s.endsWith("_glow") || s.endsWith("_spec") || s.endsWith("_shadow")
                || s.endsWith("_normal"))) return 64;
        return limit;
    }

    // A zero return leaves the stored record byte-for-byte identical.
    int reduce(String name, byte[] stored, int length, int unpacked, int flags) throws IOException {
        if (unpacked <= 5616 || unpacked > MAX_BYTES || length > MAX_BYTES || (flags != 0 && flags != 1)) return 0;
        int selected = textureLimit(name);
        if (selected == 0 || (selected == 128 && unpacked <= 21972)) return 0;
        byte[] image = stored;
        if (flags == 1) {
            inflater.reset();
            inflater.setInput(stored, 0, length);
            try {
                if (inflater.inflate(scratch) != unpacked || !inflater.finished() || inflater.getRemaining() != 0)
                    throw new IOException("Incomplete compressed texture.");
            } catch (DataFormatException bad) {
                throw new IOException("Invalid compressed texture.", bad);
            }
            image = scratch;
        } else if (length != unpacked) return 0;
        int size = skipLevels(image, unpacked, selected);
        if (size == 0) return 0;
        int top = (get(image, 16) >> 2) * (get(image, 12) >> 2) *
                (get(image, 84) == 0x31545844 ? 8 : 16);
        if (top < 8 || top > size - HEADER) throw new IOException("Invalid mip chain");
        crc.reset(); crc.update(image, HEADER, top);
        adler.reset(); adler.update(image, HEADER, top);
        levelKey = (int)crc.getValue();
        levelCheck = (int)adler.getValue();
        int result = size;
        if (flags == 1) {
            deflater.reset();
            deflater.setInput(image, 0, size);
            deflater.finish();
            result = deflater.deflate(stored);
            if (!deflater.finished()) throw new IOException("Texture cache buffer too small.");
        }
        count++;
        decodedSize = size;
        savedBytes += unpacked - size;
        return result;
    }

    private static int skipLevels(byte[] dds, int length, int limit) {
        if (get(dds, 0) != 0x20534444 || get(dds, 4) != 124 || get(dds, 76) != 32 ||
            (get(dds, 80) & 4) == 0 || get(dds, 112) != 0 || get(dds, 24) > 1) return 0;
        int format = get(dds, 84);
        int block = format == 0x31545844 ? 8 : format == 0x33545844 ? 16 : 0;
        int w = get(dds, 16), h = get(dds, 12), levels = get(dds, 28);
        if (block == 0 || w < 1 || h < 1 || w > 2048 || h > 2048 ||
            Integer.bitCount(w) != 1 || Integer.bitCount(h) != 1 ||
            levels != 32 - Integer.numberOfLeadingZeros(Math.max(w, h))) return 0;
        int position = HEADER, start = HEADER, skip = 0;
        for (int i = 0; i < levels; i++) {
            int width = Math.max(1, w >> i), height = Math.max(1, h >> i);
            position += ((width + 3) / 4) * ((height + 3) / 4) * block;
            if (Math.max(width, height) > limit) {
                start = position;
                skip++;
            }
        }
        if (position != length || skip == 0 || (Math.min(w, h) >> skip) < 4) return 0;
        w >>= skip;
        h >>= skip;
        put(dds, 12, h);
        put(dds, 16, w);
        if ((get(dds, 8) & 0x80000) != 0) put(dds, 20, w / 4 * (h / 4) * block);
        put(dds, 28, levels - skip);
        System.arraycopy(dds, start, dds, HEADER, length - start);
        return HEADER + length - start;
    }

    static int get(byte[] a, int p) {
        return (a[p] & 255) | ((a[p + 1] & 255) << 8) | ((a[p + 2] & 255) << 16) | (a[p + 3] << 24);
    }

    static void put(byte[] a, int p, int value) {
        for (int i = 0; i < 4; i++) a[p + i] = (byte)(value >>> (i * 8));
    }

    @Override public void close() {
        inflater.end();
        deflater.end();
    }
}
