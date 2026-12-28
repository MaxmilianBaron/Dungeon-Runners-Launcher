package com.termux.x11;

import java.io.*;
import java.nio.*;
import java.nio.charset.*;
import java.util.*;
import java.util.regex.*;
import java.util.zip.*;

/** Read only the installed client's area definitions. No network or player data. */
final class SceneIndex {
    static final class Zone {
        final String key, label;
        final boolean hub;
        final int surfaceKey;
        Zone(String name, String title, boolean town) {
            key = name;
            int value=0x811c9dc5;
            for (int j=0;j<key.length();j++) {
                int c=key.charAt(j);
                if(c>='A'&&c<='Z')c+=32;
                value=(value^c)*16777619;
            }
            surfaceKey=value;
            label = title;
            hub = town;
        }
    }

    private static final Charset LOCAL = Charset.forName("windows-1252");
    private static final Pattern KEY = Pattern.compile("[a-z0-9_!.-]{1,96}");
    private static final Pattern LABEL = Pattern.compile("(?i)\\bLabel\\s*=\\s*\"([^\"\\r\\n]{1,132})\"");
    private static final Pattern TOWN = Pattern.compile("(?i)\\bIsTown\\s*=\\s*true\\b");
    private static final Pattern BATTLE = Pattern.compile(
        "(?i)\\bPVPType\\s*=\\s*(?!0\\s*;)|\\b(?:arena|pvp|duel|deathmatch)\\b");
    private static final Pattern RESERVED = Pattern.compile("(?i)pvp|arena|deathmatch|duel");
    private static final int CATEGORIES = 21, RECORD = 44, DEFINITION = 16;
    private static final int LIMIT = 12 * 1024 * 1024;
    private final Map<String,Zone> entries = new HashMap<>();

    Zone find(String key) { return entries.get(key.toLowerCase(Locale.ROOT)); }
    int size() { return entries.size(); }
    int hubs() {
        int n = 0;
        for (Zone z : entries.values()) if (z.hub) n++;
        return n;
    }

    static Zone parse(String key, String config) {
        key = key.toLowerCase(Locale.ROOT);
        if (!KEY.matcher(key).matches()) return null;
        String cleaned = config.replaceAll("(?m)//[^\\r\\n]*", "");
        boolean hub = TOWN.matcher(cleaned).find();
        Matcher title = LABEL.matcher(cleaned);
        if (!title.find() || BATTLE.matcher(cleaned).find()) return null;
        String name = title.group(1).trim();
        boolean lobby = key.equals("pvp_start") && name.equalsIgnoreCase("Pwnston") && hub;
        if (name.isEmpty() || (!lobby && RESERVED.matcher(key).find())) return null;
        return new Zone(key, name, hub);
    }

    private static void require(boolean valid) throws IOException {
        if (!valid) throw new IOException("Invalid area index in game data.");
    }

    private static byte[] readIndex(DataInputStream input) throws IOException {
        try (InflaterInputStream z = new InflaterInputStream(input);
             ByteArrayOutputStream out = new ByteArrayOutputStream(2 << 20)) {
            byte[] buf = new byte[32768];
            for (int n; (n = z.read(buf)) >= 0;) {
                require(n != 0 && out.size() <= LIMIT - n);
                out.write(buf, 0, n);
            }
            return out.toByteArray();
        }
    }

    static SceneIndex load(File folder) throws IOException {
        File index = new File(folder, "game.pki");
        File pack = new File(folder, "game.pkg");
        require(index.length() >= 24 && index.length() <= LIMIT);
        SceneIndex result = new SceneIndex();
        try (RandomAccessFile data = new RandomAccessFile(pack, "r");
             DataInputStream input = new DataInputStream(new BufferedInputStream(new FileInputStream(index)))) {
            byte[] signature = new byte[16], check = new byte[16];
            input.readLong();
            input.readFully(signature);
            data.readFully(check);
            require(Arrays.equals(signature, check));
            byte[] bytes = readIndex(input);
            require(bytes.length >= CATEGORIES * 4 + 4);
            ByteBuffer rows = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
            int total = 0, first = 0, end = 0;
            for (int kind = 0; kind < CATEGORIES; ++kind) {
                int count = rows.getInt();
                require(count >= 0 && count <= LIMIT / RECORD - total);
                if (kind == DEFINITION) { first = total; end = first + count; }
                total += count;
            }
            int base = CATEGORIES * 4;
            int names = base + RECORD * total + 4;
            require(names <= bytes.length && end > first && end - first < 16384);
            long length = data.length();
            Adler32 adler = new Adler32();
            for (int i = first; i < end; i++) {
                int row = base + i * RECORD;
                int nameOffset = rows.getInt(row);
                require(nameOffset >= 0 && nameOffset < bytes.length - names);
                int start = names + nameOffset, stop = start;
                while (stop < bytes.length && bytes[stop] != 0 && stop - start < 97) stop++;
                require(stop < bytes.length && bytes[stop] == 0);
                String key = new String(bytes, start, stop - start, StandardCharsets.US_ASCII);
                int stored = rows.getInt(row + 8);
                long pos = Integer.toUnsignedLong(rows.getInt(row + 12));
                int unpacked = rows.getInt(row + 16), deflated = rows.getInt(row + 20);
                require(pos >= 16 && stored > 0 && stored <= 65536 && pos <= length - stored);
                require(unpacked > 0 && unpacked <= 65536 && (deflated == 0 || deflated == 1));
                byte[] raw = new byte[stored];
                data.seek(pos);
                data.readFully(raw);
                adler.reset();
                adler.update(raw);
                require((int)adler.getValue() == rows.getInt(row + 4));
                if (deflated != 0) {
                    try (InputStream z = new InflaterInputStream(new ByteArrayInputStream(raw));
                         DataInputStream expanded = new DataInputStream(z)) {
                        raw = new byte[unpacked];
                        expanded.readFully(raw);
                        require(expanded.read() == -1);
                    }
                }
                require(raw.length == unpacked);
                Zone zone = parse(key, new String(raw, LOCAL));
                if (zone != null) require(result.entries.put(zone.key, zone) == null);
            }
        }
        require(result.size() > 0);
        return result;
    }
}
