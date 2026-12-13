package com.termux.x11;

import java.util.Locale;

final class GameDisplay {
    static final int WIDTH = 800, HEIGHT = 600;
    static final class Layout {
        final int top, pad, gap, cellWidth, cellHeight, panelWidth, panelHeight;
        Layout(int availableWidth, int availableHeight, int inset, int preferredWidth, boolean pads) {
            gap = Math.max(1, Math.min(inset, Math.min(availableWidth / 12, availableHeight / 30)));
            cellWidth = Math.max(1, Math.min(preferredWidth, (availableWidth - 3 * gap) / 2));
            panelWidth = cellWidth * 2 + gap;
            pad = pads ? Math.min(panelWidth, Math.max(1, (availableHeight - 7 * gap) / 3)) : 0;
            cellHeight = Math.max(1, Math.min(cellWidth, (availableHeight - pad - (pads ? 7 : 6) * gap) / 5));
            panelHeight = cellHeight * 5 + gap * 4;
            top = (availableHeight - panelHeight - (pads ? gap + pad : 0)) / 2;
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
