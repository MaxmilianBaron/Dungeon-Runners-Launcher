package com.termux.x11;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.nio.file.attribute.FileTime;
import java.util.*;
import java.util.zip.Adler32;
import static com.termux.x11.LowMemoryTextures.put;

public final class AndroidTextureCheck {
    private static final String CONFIG = "FileRootDir = game;\nDefaultInputFileType = PkgFile;\nClass = PkgTexBufResourceLoader;\n";

    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void fixture(Path folder, String... names) throws IOException {
        byte[] image = new byte[144];
        put(image, 0, 0x20534444);
        put(image, 4, 124);
        ByteArrayOutputStream data = new ByteArrayOutputStream(), strings = new ByteArrayOutputStream();
        data.write(new byte[16]);
        byte[] records = new byte[88 + 44 * names.length];
        put(records, 8, names.length);
        for (int i = 0; i < names.length; i++) {
            int row = 84 + 44 * i;
            image[128] = (byte)(i + 1);
            byte[] stored = i % 2 == 0 ? ShaderCache.compress(image) : image;
            Adler32 checksum = new Adler32();
            checksum.update(stored);
            put(records, row, strings.size());
            put(records, row + 4, (int)checksum.getValue());
            put(records, row + 8, stored.length);
            put(records, row + 12, data.size());
            put(records, row + 16, image.length);
            put(records, row + 20, i % 2 == 0 ? 1 : 0);
            strings.write(names[i].getBytes(StandardCharsets.US_ASCII));
            strings.write(0);
            data.write(stored);
        }
        put(records, records.length - 4, strings.size());
        ByteArrayOutputStream table = new ByteArrayOutputStream(), index = new ByteArrayOutputStream();
        table.write(records);
        table.write(strings.toByteArray());
        byte[] header = new byte[24];
        put(header, 0, 3);
        put(header, 4, 1);
        index.write(header);
        index.write(ShaderCache.compress(table.toByteArray()));
        Files.write(folder.resolve("game.pki"), index.toByteArray());
        Files.write(folder.resolve("game.pkg"), data.toByteArray());
        Files.writeString(Files.createDirectories(folder.resolve("config")).resolve("resourcemanager.cfg"), CONFIG);
    }

    private static void rejected(Path folder) throws Exception {
        try {
            TextureFiles.enable(folder.toFile());
            throw new AssertionError("Invalid cache was accepted");
        } catch (IOException expected) {
            require(Files.readString(folder.resolve("config/resourcemanager.cfg")).equals(CONFIG), "loader changed before commit");
        }
    }

    public static void main(String[] args) throws Exception {
        Path root = Files.createTempDirectory("android-textures-");
        try {
            Path folder = Files.createDirectory(root.resolve("cache"));
            fixture(folder, "Blank", "Other", "UI\\Cursors\\blank");
            Path cfg = folder.resolve("config/resourcemanager.cfg"), texture = folder.resolve("game/Blank.dds");
            byte[] before = Files.readAllBytes(folder.resolve("game.pkg"));
            TextureFiles.enable(folder.toFile());
            require(Files.readString(cfg).equals(CONFIG.replace("PkgTexBuf", "TexBuf")), "loader");
            require(Files.readAllBytes(texture)[128] == 1 && Files.readAllBytes(folder.resolve("game/Other.dds"))[128] == 2,
                "compressed, raw and cursor collision");
            FileTime time = Files.getLastModifiedTime(texture);
            Files.writeString(cfg, CONFIG);
            Files.delete(folder.resolve("game/Other.dds"));
            TextureFiles.enable(folder.toFile());
            require(Files.getLastModifiedTime(texture).equals(time) && Files.exists(folder.resolve("game/Other.dds")), "repair and reuse");
            require(Arrays.equals(before, Files.readAllBytes(folder.resolve("game.pkg"))), "package changed");
            for (String invalid : List.of("../outside", "bad/name", "blank", "C:\\outside")) {
                Path bad = Files.createTempDirectory(root, "bad-");
                fixture(bad, "Blank", invalid);
                rejected(bad);
            }
            Path damaged = Files.createDirectory(root.resolve("damage"));
            fixture(damaged, "Blank");
            Files.write(damaged.resolve("game.pkg"), new byte[30]);
            rejected(damaged);
            require(!Files.exists(root.resolve("outside.dds")), "unexpected export");
            System.out.println("PASS: file-backed textures, cursor separation, repair, package isolation and invalid records");
        } finally {
            try (var files = Files.walk(root)) {
                for (Path file : files.sorted(Comparator.reverseOrder()).toList()) Files.deleteIfExists(file);
            }
        }
    }
}
