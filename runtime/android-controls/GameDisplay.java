package com.termux.x11;

import java.util.Locale;

final class GameDisplay {
    static final int WIDTH = 800, HEIGHT = 600;
    static final class Layout {
        final int top, pad, gap, cellWidth, cellHeight, panelWidth, panelHeight, columns, rows;

        Layout(int availableWidth, int availableHeight, int inset, int preferredWidth, boolean pads) {
            this(availableWidth, availableHeight, inset, preferredWidth, pads, 0);
        }

        static Layout fit(int width, int height, float density, boolean pads, boolean classic) {
            return new Layout(width, height, Math.round(5*density), Math.round(83*density),
                    pads, classic ? 0 : density);
        }

        private Layout(int availableWidth, int availableHeight, int inset, int preferredWidth,
                       boolean pads, float density) {
            int space = Math.max(1, Math.min(inset, Math.min(availableWidth / 12, availableHeight / 30)));
            int width = Math.max(1, Math.min(preferredWidth, (availableWidth - 3 * space) / 2));
            int stick = pads ? Math.min(width * 2 + space, Math.max(1, (availableHeight - 7 * space) / 3)) : 0;
            int reserved = pads ? 2 : 1;
            int height = Math.max(1, Math.min(width, (availableHeight - stick - (5 + reserved) * space) / 5));
            int target = (int)Math.ceil(48*density);
            int across = 2, down = 5;
            if (Math.min(width, height) < target) {
                int minGap = (int)Math.ceil(2*density);
                int minPad = pads ? Math.min(availableWidth - 2*minGap, (int)Math.ceil(80*density)) : 0;
                // Give touch targets priority over decorative space. Never resize the game.
                if (availableWidth < 2*target + 3*minGap) across = 1;
                int capacity = (availableHeight - minPad - reserved*minGap) / (target + minGap);
                down = Math.max(across == 2 ? 2 : 3, Math.min(10 / across, capacity));
                space = Math.min(Math.round(4*density), Math.min(
                        (availableWidth - across*target) / (across+1),
                        (availableHeight - minPad - down*target) / (down+reserved)));
                space = Math.max(1, Math.min(Math.max(space, minGap),
                        Math.min(availableWidth / 10, availableHeight / 24)));
                width = Math.max(1, Math.min(preferredWidth, (availableWidth - (across+1)*space) / across));
                int maxStick = availableHeight - down*target - (down+reserved)*space;
                int remaining = availableHeight - (down+reserved)*space;
                stick = pads ? Math.max(1, Math.min(across*width + (across-1)*space,
                        maxStick >= minPad ? Math.min(stick, maxStick)
                                : Math.min(minPad, Math.max(remaining / (down+1), maxStick)))) : 0;
                height = Math.max(1, Math.min(width, (remaining - stick) / down));
            }
            columns = across;
            rows = down;
            gap = space;
            cellWidth = width;
            cellHeight = height;
            pad = stick;
            panelWidth = columns * cellWidth + (columns - 1) * gap;
            panelHeight = cellHeight * rows + gap * (rows - 1);
            top = (availableHeight - panelHeight - (pads ? gap + pad : 0)) / 2;
        }

        int slots() { return columns * rows; }

        // The last three positions keep More/Slots and the two thumb actions in reach.
        int position(int index) {
            if (index >= 7) return slots() - 10 + index;
            return index < slots() - 3 ? index : -1;
        }
    }

    static int coordinate(float value, int span, int pixels) {
        return Math.max(0, Math.min(pixels - 1, (int) (value * pixels / Math.max(1, span))));
    }

    static final String RESOLUTION = WIDTH + "x" + HEIGHT;
    private static final String SETTINGS = "Fullscreen = false\nWindowedWidth = 800\nWindowedHeight = 600\nWindowedX = 0\nWindowedY = 0\n";

    static String configure(String original) {
        StringBuilder result = new StringBuilder();
        boolean display = false, written = false;
        for (String line : original.split("\r?\n", -1)) {
            String value = line.trim();
            if (value.startsWith("[") && value.endsWith("]")) {
                display = value.equalsIgnoreCase("[Display]");
                result.append(line).append('\n');
                if (display && !written) { result.append(SETTINGS); written = true; }
                continue;
            }
            if (display && value.contains("=")) {
                String key = value.substring(0, value.indexOf('=')).trim().toLowerCase(Locale.ROOT);
                if (key.equals("fullscreen") || key.equals("windowedwidth") || key.equals("windowedheight")
                    || key.equals("windowedx") || key.equals("windowedy")) continue;
            }
            result.append(line).append('\n');
        }
        if (!written) result.append("[Display]\n").append(SETTINGS);
        while (result.length() > 0 && result.charAt(result.length() - 1) == '\n') result.setLength(result.length() - 1);
        return result.append('\n').toString();
    }
}
