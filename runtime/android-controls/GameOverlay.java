package com.termux.x11;

import android.graphics.Insets;
import android.graphics.Rect;
import android.util.Rational;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import java.util.ArrayList;

/** Size the rails around the actual game surface, including in resizable desktop windows. */
final class GameOverlay extends FrameLayout {
    final ArrayList<GameTile> left = new ArrayList<>(), more = new ArrayList<>(), right = new ArrayList<>();
    private final MainActivity owner;
    private final FrameLayout root;
    private final View surface, shade;
    private final GamePad move, camera;
    private final Runnable release, clearSurface;
    private final Rect safe = new Rect(), window = new Rect(), game = new Rect();
    private final Rect lastSafe = new Rect(), lastGame = new Rect();
    private final int[] origin = new int[2], location = new int[2];
    private final Runnable layoutTask = this::arrange;
    private GameTile hideKeys, enter, slots;
    private boolean scheduled, tools, skills, typing, pads, classic;
    private int keyboardHeight, lastMode = -1;
    private float lastDensity;

    GameOverlay(MainActivity owner, FrameLayout root, View surface, GamePad move, GamePad camera,
                Runnable release, Runnable clearSurface) {
        super(owner);
        this.owner = owner;
        this.root = root;
        this.surface = surface;
        this.move = move;
        this.camera = camera;
        this.release = release;
        this.clearSurface = clearSurface;
        setMotionEventSplittingEnabled(true);
        setVisibility(GONE);
        addView(surface);
        shade = new View(owner);
        shade.setBackgroundColor(0x64140e09);
        shade.setContentDescription("Close shortcuts");
        shade.setOnClickListener(v -> closeTray());
        shade.setVisibility(GONE);
        addView(shade);
        addView(move);
        addView(camera);
        root.addView(this, new LayoutParams(-1, -1));
    }

    void bind(GameTile hideKeys, GameTile enter, GameTile slots) {
        this.hideKeys = hideKeys;
        this.enter = enter;
        this.slots = slots;
    }

    void page(boolean tools, boolean skills) {
        release.run();
        this.tools = tools;
        this.skills = skills;
        schedule();
    }

    void toggleTools() { page(!tools, false); }
    void toggleSkills() {
        clearSurface.run();
        tools = false;
        skills = !skills;
        schedule();
    }

    void closeTray() {
        if (shade.getVisibility() != VISIBLE) return;
        tools = skills = false;
        schedule();
    }

    void releasePads() {
        move.release();
        camera.release();
    }

    void refresh(boolean enabled, int keyboard, boolean pads, boolean classic) {
        if (!enabled || !owner.getLorieView().connected() || owner.isInPictureInPictureMode()) {
            hide();
            return;
        }
        if (keyboard > 0 && !typing) {
            release.run();
            tools = skills = false;
        }
        this.typing = keyboard > 0;
        this.keyboardHeight = keyboard;
        this.pads = pads && !typing;
        this.classic = classic;
        schedule();
    }

    private void schedule() {
        if (scheduled) return;
        scheduled = true;
        root.postOnAnimation(layoutTask);
    }

    private void hide() {
        if (scheduled) root.removeCallbacks(layoutTask);
        scheduled = tools = skills = false;
        lastMode = -1;
        if (getVisibility() == VISIBLE) {
            setVisibility(GONE);
            release.run();
        }
    }

    static boolean gameBounds(MainActivity owner, FrameLayout root, Rect game) {
        Rational aspect = owner.getLorieView().getScreenAspectRatio();
        if (aspect == null || aspect.getNumerator() <= 0 || aspect.getDenominator() <= 0) return false;
        game.set(owner.getLorieView().getAvailableRect());
        root.offsetDescendantRectToMyCoords(owner.getLorieView(), game);
        int w = Math.min(game.width(), game.height()*aspect.getNumerator()/aspect.getDenominator());
        int h = Math.min(game.height(), game.width()*aspect.getDenominator()/aspect.getNumerator());
        if (w <= 0 || h <= 0) return false;
        int x = game.left + (game.width()-w)/2, y = game.top + (game.height()-h)/2;
        game.set(x, y, x+w, y+h);
        return true;
    }

    private boolean measureArea() {
        int width = root.getWidth(), height = root.getHeight();
        if (width <= height || height - keyboardHeight < dp(50)) return false;
        if (!gameBounds(owner, root, game)) return false;

        root.getWindowVisibleDisplayFrame(safe);
        root.getLocationOnScreen(origin);
        safe.offset(-origin[0], -origin[1]);
        if (!safe.intersect(0, 0, width, height - keyboardHeight)) return false;
        View decor = owner.getWindow().getDecorView();
        decor.getLocationOnScreen(location);
        window.set(0, 0, decor.getWidth(), decor.getHeight());
        window.offset(location[0] - origin[0], location[1] - origin[1]);
        WindowInsets insets = decor.getRootWindowInsets();
        if (insets != null) {
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsetsIgnoringVisibility(WindowInsets.Type.navigationBars() | WindowInsets.Type.displayCutout());
                window.left += bars.left;
                window.right -= bars.right;
                window.top += bars.top;
                window.bottom -= bars.bottom;
            } else {
                window.left += insets.getStableInsetLeft();
                window.right -= insets.getStableInsetRight();
                window.bottom -= insets.getStableInsetBottom();
            }
        }
        return safe.intersect(window) && safe.height() >= dp(50)
                && Math.min(game.left - safe.left, safe.right - game.right) >= 24;
    }

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }

    private static void place(View view, int x, int y, int w, int h) {
        LayoutParams p = (LayoutParams)view.getLayoutParams();
        view.setVisibility(VISIBLE);
        if (p.width == w && p.height == h && p.leftMargin == x && p.topMargin == y) return;
        p.width = w;
        p.height = h;
        p.leftMargin = x;
        p.topMargin = y;
        p.gravity = Gravity.TOP | Gravity.LEFT;
        view.setLayoutParams(p);
    }

    private void arrange() {
        scheduled = false;
        if (!owner.getLorieView().connected() || owner.isInPictureInPictureMode() || !measureArea()) {
            hide();
            return;
        }
        View front = root.getChildAt(root.getChildCount() - 1);
        if (front != this && !(front instanceof LoginKeyboard)) bringToFront();
        float density = getResources().getDisplayMetrics().density;
        int mode = (typing ? 1 : 0) | (pads ? 2 : 0) | (tools ? 4 : 0) | (skills ? 8 : 0) | (classic ? 16 : 0);
        if (mode == lastMode && density == lastDensity && safe.equals(lastSafe) && game.equals(lastGame)) return;
        if (!game.equals(lastGame)) clearSurface.run();
        lastGame.set(game);
        lastSafe.set(safe);
        lastDensity = density;
        lastMode = mode;
        setVisibility(VISIBLE);
        place(surface, game.left, game.top, game.width(), game.height());
        int lw = game.left - safe.left, rw = safe.right - game.right;
        GameDisplay.Layout layout = GameDisplay.Layout.fit(Math.min(lw, rw), safe.height(), density, pads, classic);
        int x1 = safe.left + layout.edge(lw);
        int x2 = safe.right - layout.panelWidth - layout.edge(rw);
        int y = safe.top + layout.top;
        if (pads) {
            int padY = safe.top + layout.padTop(safe.height(), game.bottom - safe.bottom);
            place(move, safe.left + layout.padEdge(lw), padY, layout.pad, layout.pad);
            place(camera, safe.right - layout.padEdge(rw) - layout.pad, padY, layout.pad, layout.pad);
        } else {
            releasePads();
            move.setVisibility(GONE);
            camera.setVisibility(GONE);
        }
        if (typing) {
            int h = Math.min(dp(54), safe.height()/2);
            place(hideKeys, x1, safe.centerY()-h/2, layout.panelWidth, h);
            place(enter, x2, safe.centerY()-h/2, layout.panelWidth, h);
        } else {
            hideKeys.setVisibility(GONE);
            enter.setVisibility(GONE);
        }
        arrangeButtons(layout, x1, x2, y);
    }

    private void cell(GameTile tile, GameDisplay.Layout l, int x, int y, int slot) {
        tile.docked(!classic);
        place(tile, x + (slot % l.columns) * (l.cellWidth + l.gap),
                y + (slot / l.columns) * (l.cellHeight + l.gap), l.cellWidth, l.cellHeight);
    }

    private static final int[] CLASSIC_ORDER = {0, 1, 2, 3, 8, 9, 4, 6, 5, 7};

    private void arrangeButtons(GameDisplay.Layout l, int x1, int x2, int y) {
        boolean compact = l.slots() < 10;
        if (!compact) skills = false;
        boolean showTray = compact && !typing && (tools || skills);
        if (showTray) place(shade, game.left, safe.top, game.width(), safe.height());
        else shade.setVisibility(GONE);
        int visible = l.slots() - 3;
        Tray tray = showTray ? new Tray(skills ? 8 - visible : 7 - visible + more.size()) : null;
        for (int i = 0; i < 10; ++i) {
            int slot = l.position(i);
            GameTile a = left.get(classic ? CLASSIC_ORDER[i] : i), b = right.get(i), extra = more.get(i);
            if (typing) {
                a.setVisibility(GONE);
                b.setVisibility(GONE);
                extra.setVisibility(GONE);
                continue;
            }
            if (slot >= 0 && (compact || !tools)) cell(a, l, x1, y, slot);
            else if (showTray && tools) tray.placeTile(a, i - visible);
            else a.setVisibility(GONE);
            if (tools && !compact) cell(extra, l, x1, y, i);
            else if (showTray && tools) tray.placeTile(extra, i + 7 - visible);
            else extra.setVisibility(GONE);
            int rightSlot = l.rightPosition(i);
            if (rightSlot >= 0 && !(compact && i == 7)) cell(b, l, x2, y, rightSlot);
            else if (showTray && skills) tray.placeTile(b, i - visible);
            else b.setVisibility(GONE);
        }
        if (compact && !typing) {
            slots.setSelected(skills);
            cell(slots, l, x2, y, l.rightPosition(7));
        } else slots.setVisibility(GONE);
    }

    /** Extra keys temporarily cover the middle only when the player opens them. */
    private final class Tray {
        final int count, columns, gap, x, y, w, h;
        Tray(int count) {
            this.count = count;
            gap = Math.max(1, Math.min(dp(5), Math.min(game.width(), safe.height())/32));
            int rows = Math.max(1, (safe.height()-gap)/(dp(48)+gap));
            int preferred = skills ? 1 : Math.min(4, Math.max(1, game.width()/dp(78)));
            columns = Math.min(count, Math.max(preferred, (count+rows-1)/rows));
            rows = (count+columns-1)/columns;
            w = Math.max(1, Math.min(dp(skills ? 60 : 88), (game.width()-gap)/columns - gap));
            h = Math.max(1, Math.min(dp(55), (safe.height()-gap)/rows - gap));
            x = skills ? game.right - (w+gap)*columns : game.left + gap;
            y = safe.top + (safe.height() - (h+gap)*rows + gap)/2;
        }
        void placeTile(GameTile tile, int index) {
            tile.docked(false);
            int row = skills ? GameDisplay.skillRow(index, count, columns) : index/columns;
            int missing = Math.max(0, columns*(index/columns + 1) - count);
            place(tile, x + missing*(w+gap)/2 + (index%columns)*(w+gap), y + row*(h+gap), w, h);
        }
    }
}
