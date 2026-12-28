package com.termux.x11;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.DigestOutputStream;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.zip.Adler32;

import static com.termux.x11.LowMemoryTextures.get;
import static com.termux.x11.LowMemoryTextures.put;

/** Derived only from the verified game and shader caches. The installer owns the originals. */
final class MobilePackage {
    final File data, index;
    private final File ready, originals;
    private final int textureLimit;
    private final boolean compactEffects;
    private static final int MIB = 1024 * 1024;
    private static final int RECORD = 44;
    String description;

    MobilePackage(File folder) { this(folder, 128); }

    MobilePackage(File folder, int textureLimit) {
        this(folder, textureLimit, false);
    }

    MobilePackage(File folder, int textureLimit, boolean compactEffects) {
        this.textureLimit = textureLimit;
        this.compactEffects = compactEffects;
        data = new File(folder, "game.pkg");
        index = new File(folder, "game.pki");
        ready = new File(folder, "ready");
        originals = new File(folder, "materials.idx");
    }

    boolean prepare(File original, File sourceIndex, String gameIdentity) throws Exception {
        return prepare(original, sourceIndex, gameIdentity, null);
    }

    boolean prepare(File original, File sourceIndex, String gameIdentity, File extension) throws Exception {
        if (extension != null && (!extension.isFile() || extension.length()<1 || extension.length()>8*MIB))
            throw new IOException("Missing compiled effects.");
        long total = original.length() + (extension == null ? 0 : extension.length());
        File folder = data.getParentFile();
        if (!folder.mkdirs() && !folder.isDirectory()) return false;
        byte[] source = ShaderCache.read(sourceIndex, 2 * MIB);
        String identity = "4-map-" + (compactEffects ? "3-fx-" + textureLimit + "-" : textureLimit == 128 ? "1-" : "2-" + textureLimit + "-")
            + gameIdentity + "-" + ShaderCache.hash(source);
        if (ready.isFile() && ready.length() > 0 && ready.length() < 1024 && data.isFile() && index.isFile()) {
            String[] fields = new String(Files.readAllBytes(ready.toPath()), StandardCharsets.US_ASCII).split("\n");
            if (fields.length == 6 && originals.isFile() && originals.length() <= 4L * MIB
                && fields[5].equals(sha256(originals)) && fields[0].equals(identity) && fields[1].equals(Long.toString(data.length()))
                && fields[2].equals(sha256(data)) && fields[3].equals(sha256(index))) {
                description = fields[4];
                return true;
            }
        }
        File pending = new File(folder, "game.pkg.pending");
        Files.deleteIfExists(pending.toPath());
        // The compact package can be much smaller than its source. Reserve
        // space for the index and the game, then bound the actual output.
        long budget = folder.getUsableSpace() - 136L * MIB;
        if (budget < Math.min(original.length(), 64L * MIB)) return false;
        if (source.length < 25 || get(source, 0) != 3 || get(source, 4) != 1 || total > Integer.MAX_VALUE)
            throw new IOException("Unsupported package format.");
        byte[] records = ShaderCache.inflate(Arrays.copyOfRange(source, 24, source.length), 8 * MIB);
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        ByteArrayOutputStream map = new ByteArrayOutputStream();
        try {
            try (FileInputStream sourceData = new FileInputStream(original);
                 FileInputStream extra = extension == null ? null : new FileInputStream(extension);
                 DataInputStream input = new DataInputStream(new BufferedInputStream(
                     extra == null ? sourceData : new SequenceInputStream(sourceData, extra), 131072));
                 FileOutputStream file = new FileOutputStream(pending);
                 OutputStream out = new BufferedOutputStream(new DigestOutputStream(file, digest), 131072);
                 LowMemoryTextures textures = new LowMemoryTextures(textureLimit, compactEffects)) {
                byte[] id = new byte[16];
                input.readFully(id);
                if (!Arrays.equals(id, Arrays.copyOfRange(source, 8, 24))) throw new IOException("Package identity differs.");
                out.write(id);
                repack(input, out, total, records, textures, budget, new DataOutputStream(map));
                if (textures.count == 0) return false;
                description = textures.count + " textures, " + textureLimit + "px" + (compactEffects ? " (effects 64px)" : "")
                    + ", " + textures.savedBytes / MIB + " MiB smaller across package";
                out.flush();
                file.getFD().sync();
            }
            ByteArrayOutputStream packed = new ByteArrayOutputStream();
            packed.write(source, 0, 24);
            packed.write(ShaderCache.compress(records));
            byte[] updated = packed.toByteArray();
            cancelled();
            Files.deleteIfExists(ready.toPath());
            Files.move(pending.toPath(), data.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            ShaderCache.atomic(index, updated);
            byte[] surfaceIndex = map.toByteArray();
            ShaderCache.atomic(originals, surfaceIndex);
            String stamp = identity + "\n" + data.length() + "\n" + hex(digest.digest()) + "\n" +
                ShaderCache.hash(updated) + "\n" + description + "\n" + ShaderCache.hash(surfaceIndex);
            ShaderCache.atomic(ready, stamp.getBytes(StandardCharsets.US_ASCII));
            return true;
        } finally { Files.deleteIfExists(pending.toPath()); }
    }

    private static void repack(DataInputStream input, OutputStream out, long length, byte[] records,
                               LowMemoryTextures textures, long budget, DataOutputStream map) throws IOException {
        if (records.length < 88) throw new IOException("Missing package table.");
        int count = 0, first = 0, last = 0;
        for (int type = 0; type < 21; type++) {
            int amount = get(records, type * 4);
            if (amount < 0 || amount > 100000 - count) throw new IOException("Invalid group size.");
            if (type == 2) { first = 84 + count * RECORD; last = first + amount * RECORD; }
            count += amount;
        }
        int strings = 88 + count * RECORD;
        if (strings > records.length || get(records, strings - 4) != records.length - strings)
            throw new IOException("Invalid package string table.");
        // Original records are grouped by type, and precompiled effects are appended out of order.
        long[] order = new long[count];
        for (int i = 0; i < count; i++) {
            int row = 84 + i * RECORD;
            order[i] = ((long)get(records, row + 12) << 32) | row;
        }
        Arrays.sort(order);
        byte[] buffer = new byte[2 * MIB];
        Adler32 checksum = new Adler32();
        int at = 16, written = 16;
        for (long entry : order) {
            cancelled();
            int row = (int)entry, offset = (int)(entry >> 32), size = get(records, row + 8);
            if (offset < at || size <= 0 || offset + (long)size > length)
                throw new IOException("Invalid or overlapping package range.");
            skip(input, offset - at);
            at = offset + size;
            put(records, row + 12, written);
            if (row >= first && row < last && size <= buffer.length) {
                int name = get(records, row);
                if (name < 0 || name >= records.length - strings) throw new IOException("Invalid texture name.");
                int begin = strings + name, end = begin;
                while (end < records.length && records[end] != 0 && end - begin <= 1024) end++;
                if (end == records.length || records[end] != 0) throw new IOException("Invalid texture name length.");
                input.readFully(buffer, 0, size);
                checksum.reset();
                checksum.update(buffer, 0, size);
                if ((int)checksum.getValue() != get(records, row + 4)) throw new IOException("Texture checksum differs.");
                int small = textures.reduce(new String(records, begin, end - begin, StandardCharsets.UTF_8),
                    buffer, size, get(records, row + 16), get(records, row + 20));
                if (small > 0) {
                    // CRC and Adler identify the small mip. The renderer additionally
                    // compares every byte with the source before promoting it.
                    map.writeInt(Integer.reverseBytes(textures.levelKey));
                    map.writeInt(Integer.reverseBytes(textures.levelCheck));
                    map.writeInt(Integer.reverseBytes(offset));
                    map.writeInt(Integer.reverseBytes(size));
                    map.writeInt(Integer.reverseBytes(get(records, row + 16)));
                    map.writeInt(Integer.reverseBytes(get(records, row + 20)));
                    map.writeInt(Integer.reverseBytes(get(records, row + 4)));
                    checksum.reset();
                    checksum.update(buffer, 0, small);
                    size = small;
                    put(records, row + 4, (int)checksum.getValue());
                    put(records, row + 8, size);
                    put(records, row + 16, textures.decodedSize);
                }
                checkBudget(written, size, budget);
                out.write(buffer, 0, size);
            } else {
                checkBudget(written, size, budget);
                for (int left = size; left > 0; ) {
                    int n = Math.min(buffer.length, left);
                    input.readFully(buffer, 0, n);
                    out.write(buffer, 0, n);
                    left -= n;
                }
            }
            written = Math.addExact(written, size);
        }
    }

    static void checkBudget(int written, int size, long budget) throws IOException {
        if ((long) written + size > budget) throw new IOException("Not enough space for compact game data.");
    }

    private static void skip(DataInputStream input, int bytes) throws IOException {
        while (bytes > 0) {
            int skipped = input.skipBytes(bytes);
            if (skipped <= 0) throw new EOFException();
            bytes -= skipped;
        }
    }

    static String sha256(File file) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        byte[] buffer = new byte[131072];
        try (InputStream source = new FileInputStream(file)) {
            int n;
            while ((n = source.read(buffer)) != -1) {
                cancelled();
                digest.update(buffer, 0, n);
            }
        }
        return hex(digest.digest());
    }

    private static String hex(byte[] bytes) {
        StringBuilder text = new StringBuilder(64);
        for (byte b : bytes) text.append(Integer.toHexString((b & 255) + 256).substring(1));
        return text.toString();
    }

    static void cancelled() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException("Game preparation cancelled.");
    }
}
