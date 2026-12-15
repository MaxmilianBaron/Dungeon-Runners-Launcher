package com.termux.x11;

import java.util.Arrays;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Per-launch policy. Never switch the active graphics stack underneath a game. */
final class AdaptivePerformance {
    private static final long MIB = 1024L * 1024;
    private static final Pattern BATCH = Pattern.compile(
        "^GRAPHICS_BATCH_US ([0-9]{1,7}) ([0-9]{1,7}) ([0-9]{1,7})\\r?$", Pattern.MULTILINE);
    final boolean automatic;
    final boolean compact;
    final boolean smallTextures;
    final boolean compactEffects;
    private boolean constrained;
    private int coolSamples;

    AdaptivePerformance(boolean automatic, long total, long available, long threshold,
                        boolean lowMemory, int thermal) {
        this.automatic = automatic;
        observe(available, threshold, lowMemory, thermal);
        compact = automatic && (LowMemoryTextures.enabled(total) || lowMemory);
        // Keep detail on 2 GB devices unless Android reports memory pressure.
        smallTextures = compact && ((total > 0 && total <= 1536 * MIB) || lowMemory);
        compactEffects = automatic && !smallTextures && total > 0 && total <= 2048 * MIB;
    }

    // Sample at the runtime's existing observation cadence. A single cold
    // reading after throttling is insufficient to return to the normal rate.
    void observe(long available, long threshold, boolean lowMemory, int thermal) {
        if (lowMemory || thermal >= 2 || (threshold > 0 && available > 0 && available < threshold + 64 * MIB)) {
            constrained = true;
            coolSamples = 0;
        } else if (constrained && ++coolSamples >= 3) {
            constrained = false;
        }
    }

    boolean canCompare(boolean vulkan, boolean tested, boolean gpu, boolean synchronous) {
        return vulkan && !tested && canContinue(gpu, synchronous);
    }

    boolean canContinue(boolean gpu, boolean synchronous) {
        return automatic && gpu && !synchronous && !constrained;
    }

    long checkpointInterval(boolean foreground) {
        return !foreground || constrained ? 120000 : 60000;
    }

    static int batchMicros(String output) {
        Matcher m = BATCH.matcher(output);
        if (!m.find()) return 0;
        int[] values = {Integer.parseInt(m.group(1)), Integer.parseInt(m.group(2)), Integer.parseInt(m.group(3))};
        Arrays.sort(values);
        if (m.find() || values[0] < 100 || values[2] > 1500000 || values[2] > 2 * values[0]) return 0;
        return values[1];
    }

    static boolean preferAlternative(int first, int other) {
        // Keep the known backend unless the improvement exceeds normal run-to-run jitter.
        return first > 0 && other > 0 && 100L * other <= 85L * first;
    }
}
