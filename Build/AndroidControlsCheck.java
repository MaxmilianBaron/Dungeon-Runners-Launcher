package com.termux.x11;

import java.util.ArrayList;
import java.util.List;

/** Exercise layout and gesture contracts without an Android device. Run with -ea. */
public final class AndroidControlsCheck {
    private static void layout(int width, int height, float scale, boolean pads) {
        GameDisplay.Layout l = GameDisplay.Layout.fit(width, height, scale, pads, false);
        assert l.top >= 0 && l.cellWidth > 0 && l.cellHeight > 0;
        assert l.panelWidth <= width && l.pad <= l.panelWidth;
        int margin = l.edge(width);
        assert margin >= 0 && Math.abs(width - l.panelWidth - 2*margin) <= 1;
        assert Math.abs(width+37 - l.panelWidth - 2*l.edge(width+37)) <= 1;
        assert margin*2 + l.panelWidth <= width;
        assert l.cellWidth <= Math.round(60*scale) && l.pad <= Math.round(122*scale);
        assert l.top + l.panelHeight + (pads ? l.gap+l.pad : 0) <= height;
        assert pads == (l.pad > 0);
        assert l.slots() >= 3 && l.slots() <= 10;
        int used = 0;
        for (int i = 0; i < 10; ++i) {
            int position = l.position(i);
            if (position < 0) {
                assert i >= l.slots()-3 && i < 7;
                continue;
            }
            assert position < l.slots() && (used & (1 << position)) == 0;
            used |= 1 << position;
        }
        assert used == (1 << l.slots()) - 1;
        assert l.position(7) == l.slots()-3;
        assert l.position(8) == l.slots()-2 && l.position(9) == l.slots()-1;
        hotbar(l);
        int target = (int)Math.ceil(48*scale), gap = (int)Math.ceil(2*scale);
        if (width >= 2*target+3*gap && height >= 5*target + (pads ? (int)Math.ceil(80*scale)+7*gap : 6*gap)) {
            assert l.slots() == 10 && l.cellWidth >= target && l.cellHeight >= target;
        }
        GameDisplay.Layout old = GameDisplay.Layout.fit(width, height, scale, pads, true);
        assert old.slots() == 10 && old.columns == 2;
        hotbar(old);
        assert old.edge(width) == (width-old.panelWidth)/2;
        if (pads) {
            centeredPads(l, width, height);
            centeredPads(old, width, height);
        }
        if (old.cellWidth >= target && old.cellHeight >= target) assert l.slots() == 10;
    }

    private static void centeredPads(GameDisplay.Layout l, int width, int height) {
        for (int rail : new int[]{width, width + 1, width + 37}) {
            int padAxis = 2*l.padEdge(rail) + l.pad;
            assert Math.abs(rail - padAxis) <= 1;
            assert Math.abs(2*l.edge(rail) + l.panelWidth - padAxis) <= 1;
        }
        int bottom = l.top + l.panelHeight;
        for (int overhang : new int[]{-20, 0, 1, 28, 100}) {
            int y = l.padTop(height, overhang);
            assert y >= bottom + l.gap && y + l.pad <= height;
            int above = y - bottom;
            int below = height + Math.max(0, overhang) - y - l.pad;
            if (above > below + 1) assert above == l.gap;
            if (below > above + 1) assert y + l.pad == height;
        }
    }

    private static void hotbar(GameDisplay.Layout l) {
        int used = 0;
        for (int i = 0; i < 10; ++i) {
            int cell = l.rightPosition(i);
            if (l.position(i) < 0) {
                assert cell == -1;
                continue;
            }
            assert cell >= 0 && cell < l.slots() && (used & (1 << cell)) == 0;
            used |= 1 << cell;
            if (i >= 8) assert cell == l.position(i);
            else {
                assert cell < l.slots() - 2;
                assert cell % l.columns == l.position(i) % l.columns;
                if (i >= l.columns && i < 7)
                    assert cell + l.columns == l.rightPosition(i - l.columns);
            }
        }
        assert used == (1 << l.slots()) - 1;
        if (l.slots() == 10 && l.columns == 2) {
            int[] topToBottom = {7, 8, 5, 6, 3, 4, 1, 2};
            for (int cell = 0; cell < topToBottom.length; ++cell)
                assert l.rightPosition(topToBottom[cell] - 1) == cell;
        } else if (l.slots() < 10) {
            assert l.rightPosition(7) == l.columns - 1; // Slots
        }
    }

    private static void touch() {
        List<String> events = new ArrayList<>();
        GameTouch pointer = new GameTouch(new GameTouch.Pointer() {
            public void move(int x, int y) { events.add(x + "," + y); }
            public void click(int button) { events.add("click" + button); }
            public void drag(boolean down) { events.add(down ? "down" : "up"); }
        });
        pointer.begin(1,2,0,false);
        pointer.end(1,2,379,false);
        pointer.begin(1,2,400,true);
        pointer.end(1,2,420,false);
        pointer.begin(1,2,500,false);
        pointer.end(1,2,880,false);
        assert events.equals(List.of("1,2","click1","1,2","click3","1,2"));
        events.clear();
        pointer.begin(1,2,1000,false);
        pointer.move(8,9,1010,true);
        pointer.move(8,9,1020,true);
        pointer.cancel();
        pointer.cancel();
        assert events.equals(List.of("1,2","1,2","down","8,9","up"));
        events.clear();
        GameMovement movement = new GameMovement((key, down) -> events.add(key + "/" + down));
        for (int i = 0; i < 2000; ++i) movement.update(1,0);
        movement.releaseAll();
        movement.releaseAll();
        assert events.equals(List.of("3/true","3/false"));
        events.clear();
        GameDisplay.Layout l = GameDisplay.Layout.fit(298, 692, 1.75f, true, false);
        int left = 43 + l.padEdge(298), top = l.padTop(692, 28);
        assert movement.stick(192-left, 585-top, l.pad) == 0;
        assert movement.stick(262-left, 585-top, l.pad) > 0;
        assert movement.stick(192-left, 585-top, l.pad) == 0;
        assert events.equals(List.of("3/true","3/false"));
        assert GameDisplay.coordinate(-1,960,800) == 0;
        assert GameDisplay.coordinate(960,960,800) == 799;
    }

    public static void main(String[] args) {
        int tests = 0;
        for (int h : new int[]{320,360,400,432,480,600,800})
            for (float aspect : new float[]{4/3f,1.6f,16/9f,2,20/9f,21/9f})
                for (float density : new float[]{1,1.5f,2,2.75f,3})
                    for (int cutout : new int[]{0,28})
                        for (int bar : new int[]{0,24})
                            for (boolean pads : new boolean[]{true,false}) {
                                int w = Math.round(h*aspect*density), height = Math.round(h*density);
                                int gutter = Math.min(w/6, Math.round(108*density));
                                int game = Math.min(w-2*gutter, height*4/3);
                                layout((w-game)/2-Math.round(cutout*density), height-Math.round(bar*density), density, pads);
                                tests++;
                            }
        layout(298,692,1.75f,true);
        layout(155,692,1.75f,true);
        layout(24,200,4,true);
        GameDisplay.Layout wide = GameDisplay.Layout.fit(320,720,2,true,false);
        assert wide.cellHeight >= 96 && wide.cellWidth == 120 && wide.pad == 212;
        GameDisplay.Layout phone = GameDisplay.Layout.fit(298,692,1.75f,true,false);
        assert phone.panelWidth == 215 && phone.cellHeight == 86 && phone.pad == 214;
        assert phone.edge(298) == 41 && phone.top == 11;
        assert phone.padEdge(298) == 42 && phone.padEdge(299) == 42;
        assert phone.padTop(692, 28) + phone.pad/2 == 585;
        GameDisplay.Layout classic = GameDisplay.Layout.fit(298,692,1.75f,true,true);
        assert classic.panelWidth == 279 && classic.pad == 209;
        assert GameDisplay.skillRow(0, 5, 2) == 2;
        assert GameDisplay.skillRow(3, 5, 2) == 1;
        assert GameDisplay.skillRow(4, 5, 2) == 0;
        assert GameDisplay.skillRow(7, 8, 1) == 0;
        touch();
        System.out.println("PASS: " + tests + " layouts, device profiles, hotbar positions and gestures");
    }
}
