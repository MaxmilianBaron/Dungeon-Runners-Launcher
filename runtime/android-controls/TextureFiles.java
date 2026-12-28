package com.termux.x11;

import java.io.*;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.*;
import java.util.concurrent.TimeUnit;
import java.util.regex.Pattern;
import java.util.zip.Adler32;
import static com.termux.x11.LowMemoryTextures.get;

// Use the game's file-backed TexBuf loader if the guest cannot map package
// views. Only the private working copy changes. Cursor names are read through
// the package file manager, which has its own (overlapping) namespace.
final class TextureFiles {
    private static final int MIB = 1024 * 1024;
    private static final Pattern NAME = Pattern.compile("[a-zA-Z0-9_(). '-]{1,96}");
    private static final String PACKED = "Class = PkgTexBufResourceLoader;";

    static void enable(File folder) throws IOException {
        File config = new File(folder, "config/resourcemanager.cfg");
        String text = new String(ShaderCache.read(config, MIB), StandardCharsets.ISO_8859_1);
        if (!text.contains("FileRootDir = game;") || !text.contains("DefaultInputFileType = PkgFile;")
                || !text.contains(PACKED) || text.indexOf(PACKED) != text.lastIndexOf(PACKED))
            throw new IOException("Unexpected texture loader configuration.");
        File directory = new File(folder, "game");
        if (Files.isSymbolicLink(directory.toPath()) || (!directory.isDirectory() && !directory.mkdir()))
            throw new IOException("Texture cache unavailable.");
        byte[] index = ShaderCache.read(new File(folder, "game.pki"), 2 * MIB);
        if (index.length <= 24 || get(index, 0) != 3 || get(index, 4) != 1)
            throw new IOException("Invalid texture index.");
        byte[] records = ShaderCache.inflate(Arrays.copyOfRange(index, 24, index.length), 8 * MIB);
        prepare(folder, directory, index, records);
        // Never switch loaders while there are missing or incomplete files.
        MobilePackage.cancelled();
        ShaderCache.atomic(config, text.replace(PACKED, "Class = TexBufResourceLoader;").getBytes(StandardCharsets.ISO_8859_1));
    }

    private static void prepare(File folder, File directory, byte[] index, byte[] records) throws IOException {
        if (records.length < 88) throw new IOException("Incomplete texture index.");
        int count = 0, start = 0, textures = 0;
        for (int type = 0; type < 21; type++) {
            int amount = get(records, type * 4);
            if (amount < 0 || amount > 100000 - count) throw new IOException("Invalid texture inventory.");
            if (type == 2) { start = count; textures = amount; }
            count += amount;
        }
        int strings = 88 + count * 44;
        if (strings > records.length || get(records, strings - 4) != records.length - strings || textures > 10000)
            throw new IOException("Invalid texture string table.");
        // The compact package itself was verified by MobilePackage. Avoid
        // rereading every extracted texture on each cold start.
        File stamp = new File(folder, "textures.ready");
        byte[] identity = ShaderCache.hash(index).getBytes(StandardCharsets.US_ASCII);
        ByteBuffer current = ByteBuffer.allocate(identity.length + textures * 8).put(identity);
        byte[] cached = stamp.isFile() && stamp.length() == current.capacity() ? ShaderCache.read(stamp, current.capacity()) : null;
        ByteBuffer previous = cached != null && Arrays.equals(Arrays.copyOf(cached, identity.length), identity)
            ? ByteBuffer.wrap(cached) : null;
        Set<String> names = new HashSet<>();
        long decoded = 0, remaining = folder.getUsableSpace() - 128L * MIB;
        Path pending = new File(folder, ".texture.pending").toPath();
        Files.deleteIfExists(pending);
        try (RandomAccessFile data = new RandomAccessFile(new File(folder, "game.pkg"), "r")) {
            for (int item = 0; item < textures; item++) {
                MobilePackage.cancelled();
                int row = 84 + (start + item) * 44, offset = get(records, row);
                if (offset < 0 || offset >= records.length - strings) throw new IOException("Invalid texture name.");
                int begin = strings + offset, end = begin;
                while (end < records.length && records[end] != 0 && end - begin < 128) end++;
                if (end == records.length || records[end] != 0) throw new IOException("Invalid texture name length.");
                String name = new String(records, begin, end - begin, StandardCharsets.US_ASCII).replace('\\', '/');
                String key = name.toLowerCase(Locale.ROOT);
                if (key.startsWith("ui/cursors/")) continue;
                if (!NAME.matcher(name).matches() || name.contains("..") || !names.add(key))
                    throw new IOException("Invalid or duplicate texture.");
                int size = get(records, row + 16);
                decoded += size;
                if (size < 128 || size > 2 * MIB || decoded > 192L * MIB)
                    throw new IOException("Invalid texture size.");
                Path file = directory.toPath().resolve(name + ".dds");
                int pos = identity.length + 8 * item;
                if (previous != null) {
                    long time = timestamp(file, size);
                    if (time > 0 && previous.getLong(pos) == time) { current.putLong(pos, time); continue; }
                }
                remaining -= size;
                if (remaining < 0) throw new IOException("Texture cache storage is full.");
                byte[] image = readTexture(data, records, row, size);
                Files.write(pending, image, StandardOpenOption.CREATE_NEW);
                Files.move(pending, file, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                current.putLong(pos, timestamp(file, size));
            }
        } finally { Files.deleteIfExists(pending); }
        String[] files = directory.list();
        if (!names.contains("blank") || files == null || files.length != names.size())
            throw new IOException("Unexpected texture inventory.");
        if (!Arrays.equals(cached, current.array())) ShaderCache.atomic(stamp, current.array());
    }

    private static long timestamp(Path file, int size) throws IOException {
        try {
            BasicFileAttributes info = Files.readAttributes(file, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
            if (!info.isRegularFile()) throw new IOException("Invalid texture file.");
            return info.size() == size ? info.lastModifiedTime().to(TimeUnit.NANOSECONDS) : 0;
        } catch (NoSuchFileException missing) { return 0; }
    }

    private static byte[] readTexture(RandomAccessFile data, byte[] records, int row, int size) throws IOException {
        int length = get(records, row + 8), offset = get(records, row + 12), flags = get(records, row + 20);
        if (length <= 0 || length > 2 * MIB || offset < 16 || (long)offset + length > data.length() || (flags & ~1) != 0)
            throw new IOException("Invalid texture range.");
        byte[] bytes = new byte[length];
        data.seek(offset);
        data.readFully(bytes);
        Adler32 checksum = new Adler32();
        checksum.update(bytes);
        if ((int)checksum.getValue() != get(records, row + 4)) throw new IOException("Texture checksum differs.");
        byte[] image = flags == 1 ? ShaderCache.inflate(bytes, size) : bytes;
        if (image.length != size || get(image, 0) != 0x20534444 || get(image, 4) != 124)
            throw new IOException("Invalid DDS texture.");
        return image;
    }
}
