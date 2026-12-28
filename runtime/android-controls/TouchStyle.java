package com.termux.x11;

import android.content.Context;
import android.graphics.Path;
import android.graphics.Typeface;

/** Shared art for the touch controls. Paths use a 24-unit square. */
final class TouchStyle {
    static final int GOLD = 0xfff6d186, CREAM = 0xffffe8b3;
    private static Typeface face;

    static Typeface font(Context context) {
        if (face == null) face = Typeface.createFromAsset(context.getAssets(), "Fonts/SourceSerif4-Regular.otf");
        return face;
    }

    private static void line(Path p, float... xy) {
        p.moveTo(xy[0], xy[1]);
        for (int i = 2; i < xy.length; i += 2) p.lineTo(xy[i], xy[i+1]);
    }

    static Path symbol(String name) {
        Path p = new Path();
        switch (name) {
            case "Move":
                line(p, 12,2,12,22);
                line(p, 2,12,22,12);
                line(p, 8,6,12,2,16,6);
                line(p, 6,8,2,12,6,16);
                line(p, 8,18,12,22,16,18);
                line(p, 18,8,22,12,18,16);
                break;
            case "Camera":
                p.moveTo(2, 12);
                p.quadTo(12, -2, 22, 12);
                p.quadTo(12, 26, 2, 12);
                p.addCircle(12, 12, 3, Path.Direction.CW);
                break;
            default: return null;
        }
        return p;
    }
}
