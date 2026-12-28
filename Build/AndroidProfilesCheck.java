package com.termux.x11;

import java.io.IOException;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public final class AndroidProfilesCheck {
    private static final String[] ABI = {"armeabi-v7a", "arm64-v8a", "x86", "x86_64"};
    private static final String[] FOLDER = {"dungeon-runtime", "dungeon-runtime/arm64-v8a",
                                          "dungeon-runtime/x86", "dungeon-runtime/x86_64"};

    private static int expected(int supported, int page) {
        if ((supported & 8) != 0) return 3;
        if ((supported & 4) != 0) return 2;
        if ((supported & 3) == 3) return page == 4096 ? 0 : 1;
        return supported == 0 ? -1 : supported - 1;
    }

    private static void test(int device, int installed, int page) throws IOException {
        List<String> hardware = new ArrayList<>();
        Set<String> inventory = new HashSet<>();
        for (int i = 3; i >= 0; i--) {
            if ((device & (1 << i)) != 0) hardware.add(ABI[i]);
            if ((installed & (1 << i)) != 0) inventory.add(FOLDER[i]);
        }
        hardware.add("unsupported");
        String[] abis = hardware.toArray(new String[0]);
        int choice = expected(device & installed, page);
        try {
            RuntimeProfile p = RuntimeProfile.installed(26, abis, null, page, inventory::contains);
            if (choice < 0 || !p.id.equals(ABI[choice]) || !p.assets().equals(FOLDER[choice])
                    || p.win32() != (choice == 0 || choice == 2)
                    || p.translator.isEmpty() != (choice >= 2)) {
                throw new AssertionError("Wrong ABI for " + device + "/" + installed + "/" + page);
            }
            RuntimeProfile.installed(36, abis, p.id, page, inventory::contains);
        } catch (IOException e) {
            if (choice >= 0) throw e;
            return;
        }
        try {
            RuntimeProfile.installed(36, abis, ABI[(choice + 1) % ABI.length], page, inventory::contains);
            throw new AssertionError("Launcher and runtime accepted different profiles");
        } catch (IOException expectedMismatch) {
            // An update may have replaced the family between selection and Play.
        }
    }

    public static void main(String[] args) throws IOException {
        for (int device = 0; device < 16; device++)
            for (int installed = 0; installed < 16; installed++)
                for (int page : new int[]{4096, 16384}) test(device, installed, page);
        try {
            RuntimeProfile.installed(25, ABI, null, 4096, folder -> true);
            throw new AssertionError("A pre-26 device must not start this runtime");
        } catch (IOException expectedVersion) {
            System.out.println("PASS: 512 device, installed profile and page size combinations, Android API floor");
        }
    }
}
