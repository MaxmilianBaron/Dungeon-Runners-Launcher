package com.termux.x11;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Comparator;

public final class AndroidPerformanceCheck {
    private static final long MIB = 1024L * 1024;

    private static AdaptivePerformance profile(boolean auto, int ram) {
        return new AdaptivePerformance(auto, ram * MIB, 384 * MIB, 128 * MIB, false, 0);
    }

    public static void main(String[] args) throws Exception {
        AdaptivePerformance small = profile(true, 2048);
        assert small.compact && !small.smallTextures;
        assert profile(true, 1536).smallTextures && !profile(true, 2048).smallTextures;
        assert small.compactEffects && !profile(true, 3072).compactEffects;
        assert !profile(false, 2048).compactEffects && !profile(true, 1536).compactEffects;
        try (LowMemoryTextures mixed = new LowMemoryTextures(128, true);
                LowMemoryTextures original = new LowMemoryTextures(128)) {
            assert mixed.textureLimit("hero") == 128 && mixed.textureLimit("craise_road1") == 128;
            assert mixed.textureLimit("hero_GLOW") == 64 && original.textureLimit("hero_GLOW") == 128;
            assert mixed.textureLimit("Effect_lightning") == 64;
            assert mixed.textureLimit("UI_hero_glow") == 0 && mixed.textureLimit("hero_icon_spec") == 0;
        }
        assert profile(true, 3072).compact && !profile(true, 3072).smallTextures;
        assert !profile(true, 4096).compact && !profile(true, 0).compact;
        AdaptivePerformance manual = profile(false, 1024);
        assert !manual.compact && !manual.smallTextures && !manual.canCompare(true, false, true, false);
        assert small.canCompare(true, false, true, false);
        assert !small.canCompare(false, false, true, false);
        assert !small.canCompare(true, true, true, false);
        assert !small.canCompare(true, false, false, false);
        assert !small.canCompare(true, false, true, true);
        assert small.checkpointInterval(true) < small.checkpointInterval(false);
        small.observe(384 * MIB, 128 * MIB, false, 2);
        assert !small.canContinue(true, false);
        for (int i = 0; i < 2; i++) small.observe(384 * MIB, 128 * MIB, false, 0);
        assert !small.canContinue(true, false);
        small.observe(384 * MIB, 128 * MIB, false, 0);
        assert small.canContinue(true, false);
        small.observe(190 * MIB, 128 * MIB, false, 0);
        assert !small.canContinue(true, false);
        assert new AdaptivePerformance(true, 4096 * MIB, 0, 0, true, 0).smallTextures;

        String batch = "GRAPHICS_BATCH_US 4812 3680 4204\r\n";
        assert AdaptivePerformance.batchMicros("preflight\n" + batch + "GRAPHICS_READY\n") == 4204;
        for (String invalid : new String[] { "", batch + batch, "prefix " + batch, "GRAPHICS_BATCH_US 1 1 2",
                "GRAPHICS_BATCH_US 5000 5100 20000", "GRAPHICS_BATCH_US 2200000 2300000 2250000" })
            assert AdaptivePerformance.batchMicros(invalid) == 0;
        assert !AdaptivePerformance.preferAlternative(0, 0) && !AdaptivePerformance.preferAlternative(1000, 0);
        assert !AdaptivePerformance.preferAlternative(1000, 851) && AdaptivePerformance.preferAlternative(1000, 850);
        MobilePackage.checkBudget(16, 200, 216);
        try {
            MobilePackage.checkBudget(Integer.MAX_VALUE, 1, Integer.MAX_VALUE);
            throw new AssertionError("overflow");
        } catch (IOException expected) { }

        Path root = Files.createTempDirectory("prefix");
        try {
            WinePrefix prefix = new WinePrefix(root.toFile());
            assert !prefix.legacyReady();
            Files.createDirectories(root.resolve("root/.wine/drive_c/windows/system32"));
            assert !prefix.legacyReady();
            Files.writeString(root.resolve("root/.wine/system.reg"), "REGISTRY\n");
            assert prefix.legacyReady() && !prefix.ready();
        } finally {
            try (var paths = Files.walk(root)) {
                for (Path path : paths.sorted(Comparator.reverseOrder()).toList()) Files.delete(path);
            }
        }
    }
}
