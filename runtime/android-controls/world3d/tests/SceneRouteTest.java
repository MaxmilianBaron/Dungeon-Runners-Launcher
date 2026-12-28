package com.termux.x11;

import java.io.*;
import java.nio.file.*;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.zip.InflaterInputStream;
import java.nio.charset.StandardCharsets;

public final class SceneRouteTest {
    private static final String START = "ZoneClient::EnterLoading Starting load of ";
    private static final String CONNECT = "ClientEntityManager::processMessage(385) Now connected";
    static void check(boolean ok) {
        if (!ok) throw new AssertionError("Unexpected route");
    }
    static void append(File f, String text) throws IOException {
        Files.write(f.toPath(), text.getBytes(StandardCharsets.US_ASCII), StandardOpenOption.APPEND);
    }
    // Check routes against the package on disk without relying on a fixture's
    // handful of known names. Only accepted destinations generate test events.
    static void sweep(File folder, SceneIndex index, List<String> accepted) throws IOException {
        ByteArrayOutputStream data = new ByteArrayOutputStream();
        try (DataInputStream src = new DataInputStream(new FileInputStream(new File(folder,"game.pki")))) {
            src.readFully(new byte[24]);
            try (InputStream z = new InflaterInputStream(src)) {
                byte[] chunk = new byte[16384];
                for (int n; (n=z.read(chunk)) != -1;) {
                    check(n>0 && data.size() + n <= 12*1024*1024);
                    data.write(chunk, 0, n);
                }
            }
        }
        byte[] raw = data.toByteArray();
        ByteBuffer table = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN);
        int total = 0, first = 0, count = 0;
        for (int i=0; i<21; ++i) {
            int rows=table.getInt();
            if (i==16) { first=total; count=rows; }
            total += rows;
        }
        int names = 88+total*44;
        HashSet<Integer> surfaces = new HashSet<>();
        SceneRoute test = new SceneRoute(index);
        int hubs = 0;
        for (int i=0; i<count; ++i) {
            int start=names+table.getInt(84+(first+i)*44), end=start;
            while(raw[end]!=0) ++end;
            String name=new String(raw,start,end-start,StandardCharsets.US_ASCII);
            SceneIndex.Zone zone=index.find(name);
            if(zone==null) continue;
            check(zone.surfaceKey!=0 && surfaces.add(zone.surfaceKey));
            if(zone.hub) ++hubs;
            accepted.add(Integer.toUnsignedString(zone.surfaceKey)+" "+(zone.hub ? "1" : "0"));
            // Direct teleport, re-entry and a cancelled connection to the same zone.
            for(int j=0;j<3;j++) {
                int epoch=test.epoch();
                test.event(START+(j==1 ? name.toUpperCase(Locale.ROOT) : name)+(j==0 ? "" : "."));
                check(test.epoch()!=epoch && test.zone()==null);
                if(j==1) test.event("ZoneClient::Leave");
                test.event(CONNECT);
                check(test.zone()==(j==1 ? null : zone));
            }
        }
        check(surfaces.size()==index.size() && hubs==index.hubs());
        System.out.printf("Route sweep: %d surfaces, %d transitions, no stale selections.%n",
                          surfaces.size(), surfaces.size()*3);
    }
    public static void main(String[] args) throws Exception {
        SceneIndex index = SceneIndex.load(new File(args[0]));
        List<String> accepted=new ArrayList<>();
        sweep(new File(args[0]),index,accepted);
        if(args.length>2)java.nio.file.Files.write(new File(args[2]).toPath(),accepted,StandardCharsets.US_ASCII);
        check("Townston".equals(index.find("Town").label));
        check("Pwnston".equals(index.find("pvp_start").label) && index.find("pvp_start").hub);
        check("Dew Valley Forest".equals(index.find("dungeon00_level01").label));
        check(index.find("Tutorial").hub);
        check(index.find("pvp_hub") == null && index.find("DeathMatch01") == null);
        check(SceneIndex.parse("unknown", "Label = \"Name\"; PvPType = 1;") == null);
        check(SceneIndex.parse("pvp_start", "Label = \"Pwnston\"; IsTown = true; PVPType = 1;") == null);
        check(SceneIndex.parse("abcd", "Label=\"Valid\"; // PVPType = 1;\nIsTown=true;") != null);
        SceneRoute route = new SceneRoute(index);
        File f = File.createTempFile("route-", ".txt", new File(args[1]));
        try {
            append(f, START + "town.\n" + CONNECT + "\n");
            route.begin(f);
            check(route.poll(f) == null);
            append(f, CONNECT + "\n");
            check(route.poll(f) == null);
            append(f, START + "town.\r\n" + CONNECT.substring(0, 20));
            check(route.poll(f) == null);
            append(f, CONNECT.substring(20) + "\r\n");
            check(route.poll(f) == index.find("town"));
            int epoch = route.epoch();
            append(f, "World::attachObjects\nDRAuthClient::CancelIntern");
            check(route.poll(f) == index.find("town"));
            append(f, "al\n");
            check(route.poll(f) == index.find("town") && route.epoch() == epoch);
            append(f, "DRAuthClient::CancelInternal\n");
            check(route.poll(f) == index.find("town") && route.epoch() == epoch);
            append(f, "World::attachObjects\nWorld::attachObjects\nItemFinder::initialize\n");
            check(route.poll(f) == null && route.epoch() != epoch);
            append(f, START + "town.\n" + CONNECT + "\nWorld::attachObjects\n");
            check(route.poll(f) == index.find("town"));
            append(f, "ZoneClient::Leave\n");
            check(route.poll(f) == null);
            append(f, START + "town.\nDRAuthClient::CancelInternal\n" + CONNECT + "\n");
            check(route.poll(f) == null);
            append(f, START + "town.\n" + CONNECT + "\n");
            check(route.poll(f) == index.find("town"));
            append(f, "DRAuthClient::CancelInternal\nDRAuthClient::RecvLoginOk\n");
            check(route.poll(f) == null);
            epoch = route.epoch();
            append(f, "ZoneClient::Leave\n" + START + "town.\n" + CONNECT + "\n");
            check(route.poll(f) == index.find("town") && route.epoch() != epoch);
            route.event(START + "PVP_START.");
            check(route.zone() == null);
            route.event(CONNECT);
            check(route.zone() == index.find("pvp_start"));
            route.event(START + "dungeon00_level01");
            check(route.zone() == null);
            route.event(CONNECT);
            check(route.zone() == index.find("dungeon00_level01"));
            route.event(START + "does_not_exist.");
            route.event(CONNECT);
            check(route.zone() == null);
            route.event(START + "Tutorial.");
            route.event("ZoneClient::Leave");
            route.event(CONNECT);
            check(route.zone() == null);
            try (RandomAccessFile r = new RandomAccessFile(f, "rw")) { r.setLength(0); }
            check(route.poll(f) == null);
            System.out.printf("Verified %d local area definitions, %d marked as hubs. Entry, exit, reset, filters OK.%n",index.size(),index.hubs());
        } finally {
            Files.deleteIfExists(f.toPath());
        }
    }
}
