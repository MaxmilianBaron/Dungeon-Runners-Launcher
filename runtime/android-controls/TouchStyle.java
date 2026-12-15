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
            case "Bag":
                p.addRoundRect(3, 6, 21, 21, 3, 3, Path.Direction.CW);
                line(p, 9,6,9,3,15,3,15,6);
                line(p, 3,10,12,14,21,10);
                line(p, 12,13,12,16);
                break;
            case "Quests":
                line(p, 12,6,3,4,3,19,12,21,21,19,21,4,12,6,12,21);
                line(p, 6,9,9,10);
                line(p, 15,10,18,9);
                break;
            case "Map":
                line(p, 2,5,9,3,15,6,22,4,22,19,15,21,9,18,2,20,2,5);
                line(p, 9,3,9,18);
                line(p, 15,6,15,21);
                break;
            case "Skills":
                line(p, 12,2,14,9,22,12,14,15,12,22,10,15,2,12,10,9,12,2);
                line(p, 19,2,19,7);
                line(p, 17,4,21,4);
                break;
            case "Esc":
                line(p, 12,3,4,3,4,21,12,21);
                line(p, 10,12,22,12,17,7);
                line(p, 22,12,17,17);
                break;
            case "Loot":
                p.addRoundRect(3, 5, 21, 20, 2, 2, Path.Direction.CW);
                line(p, 3,11,21,11);
                line(p, 7,5,7,20);
                line(p, 17,5,17,20);
                line(p, 12,11,12,14);
                break;
            case "More":
                for (int x = 4; x <= 20; x += 8) p.addCircle(x, 12, 1, Path.Direction.CW);
                break;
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
