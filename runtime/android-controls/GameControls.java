package com.termux.x11;

import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Insets;
import android.graphics.Rect;
import android.os.Handler;
import android.os.Looper;
import android.util.Rational;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.Toast;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Set;

public final class GameControls {
    private final MainActivity activity;
    private final FrameLayout root, layer;
    private final GamePad move, camera;
    private final Surface surface;
    private final SharedPreferences settings;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final GameMouse mouse;
    private final Set<Integer> held = new HashSet<>();
    private final Set<Runnable> releases = new HashSet<>();
    private final Bitmap[] icons = new Bitmap[3];
    private final ArrayList<GameTile> left = new ArrayList<>(), more = new ArrayList<>(), right = new ArrayList<>();
    private final GameTile keys, enter, alternate, menu;
    private CombatAssist assist;
    private final Runnable sample = () -> poll(false);
    private final Runnable beginAssist = () -> poll(true);
    private final Runnable timeout = () -> stopAssist(true);
    private long startDeadline;
    private int lateSamples;
    private int keyboardHeight;
    private boolean tools, attacking;

    public GameControls(MainActivity owner) {
        activity = owner;
        mouse = new GameMouse(this::sendButton, new GameMouse.Scheduler() {
            @Override public void post(Runnable action, int delay) { handler.postDelayed(action, delay); }
            @Override public void cancel(Runnable action) { handler.removeCallbacks(action); }
        });
        settings = owner.getSharedPreferences("dungeon-controls", 0);
        String[] names = {"health", "mana", "scroll"};
        for (int i = 0; i < icons.length; i++) {
            try (java.io.InputStream stream = owner.getAssets().open("dungeon-controls/" + names[i] + ".png")) {
                icons[i] = BitmapFactory.decodeStream(stream);
            } catch (IOException error) { throw new IllegalStateException("Missing game control icon: " + names[i], error); }
            if (icons[i] == null) throw new IllegalStateException("Invalid game control icon: " + names[i]);
        }
        root = (FrameLayout) ((ViewGroup) owner.findViewById(android.R.id.content)).getChildAt(0);
        layer = new FrameLayout(owner);
        layer.setMotionEventSplittingEnabled(true);
        layer.setVisibility(View.GONE);
        root.addView(layer, new FrameLayout.LayoutParams(-1, -1));
        surface = new Surface();
        layer.addView(surface);
        move = pad(false, KeyEvent.KEYCODE_W, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_E);
        camera = pad(true, KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_PAGE_DOWN, KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_D);
        shortcut(left, "Bag", "Inventory", KeyEvent.KEYCODE_I);
        shortcut(left, "Quests", "Quest log", KeyEvent.KEYCODE_T);
        shortcut(left, "Map", "World map", KeyEvent.KEYCODE_TAB);
        shortcut(left, "Skills", "Skill book", KeyEvent.KEYCODE_P);
        add(left, "Health", "Health potion", icons[0], false, false, () -> consumable(1));
        add(left, "Mana", "Mana potion", icons[1], false, false, () -> consumable(2));
        add(left, "Scroll", "Return scroll", icons[2], false, false, () -> consumable(3));
        holdKey(add(left, "Loot", "Show item labels", null, false, false, null), KeyEvent.KEYCODE_Z);
        shortcut(left, "Esc", "Escape", KeyEvent.KEYCODE_ESCAPE);
        menu = button(left, "More", () -> page(true));
        button(more, "Chat", () -> key(KeyEvent.KEYCODE_ENTER));
        button(more, "Keys", this::keyboard);
        shortcut(more, "Hero", "Character stats", KeyEvent.KEYCODE_C);
        shortcut(more, "Reset", "Reset camera", KeyEvent.KEYCODE_V);
        button(more, "Up", () -> activity.getLorieView().sendMouseWheelEvent(0, -120));
        button(more, "Down", () -> activity.getLorieView().sendMouseWheelEvent(0, 120));
        button(more, "Guide", this::guide);
        button(more, "Pads", () -> {
            settings.edit().putBoolean("movement", !pads()).apply();
            refresh();
        });
        button(more, "Assist", this::combat);
        button(more, "Back", () -> page(false));
        for (int i = 1; i <= 8; i++) {
            int code = KeyEvent.KEYCODE_1 + i - 1;
            add(right, Integer.toString(i), "Use skill slot " + i, null, true, false, () -> key(code));
        }
        GameTile attack = add(right, "L Attack", "Hold to use the left hotbar slot at the cursor", null, false, true, null);
        attack.setOnTouchListener((v, e) -> {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN && ready() && !surface.dragging && !attacking) {
                stopAssist(false);
                disarm();
                surface.touch.aim();
                mouse.releaseAll();
                attacking = true;
                v.setPressed(true);
                sendButton(1, true, false);
            } else if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
                v.setPressed(false);
                stopAttack();
            }
            return true;
        });
        alternate = add(right, "R Skill", "Hold to use the right hotbar slot, tap to arm a right click", null, false, true, this::arm);
        alternate.setOnLongClickListener(v -> {
            if (!ready() || surface.dragging || attacking) return true;
            stopAssist(false);
            disarm();
            surface.touch.aim();
            mouse.releaseAll();
            mouse.attack(true);
            return true;
        });
        enter = button(null, "Enter", () -> key(KeyEvent.KEYCODE_ENTER));
        keys = button(null, "Hide", this::keyboard);
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob) -> refresh());
        applyIntent();
        refresh();
    }

    private GamePad pad(boolean turn, int... keys) {
        GamePad view = new GamePad(activity, turn, (direction, down) -> {
            if (ready() || !down) activity.getLorieView().sendKeyEvent(0, keys[direction], down);
        });
        layer.addView(view);
        return view;
    }

    private boolean ready() { return enabled() && activity.hasWindowFocus() && activity.getLorieView().connected(); }

    public void applyIntent() {
        if (activity.getIntent().hasExtra("dungeon_runners_controls"))
            settings.edit().putBoolean("enabled", activity.getIntent().getBooleanExtra("dungeon_runners_controls", false)).apply();
    }

    public boolean enabled() { return settings.getBoolean("enabled", false); }
    private boolean pads() { return settings.getBoolean("movement", true); }
    private int dp(float value) { return Math.round(value * activity.getResources().getDisplayMetrics().density); }
    public int gutter() {
        int w = root.getWidth();
        return enabled() && w > root.getHeight() ? Math.min(w / 6, dp(108)) : 0;
    }

    private GameTile add(ArrayList<GameTile> group, String text, String description, Bitmap icon,
                         boolean skill, boolean action, Runnable click) {
        GameTile tile = new GameTile(activity, text, description, icon, skill, action);
        if (click != null) tile.setOnClickListener(v -> {
            if (!ready()) return;
            if (assist != null) {
                boolean stopping = tile == menu;
                stopAssist(false);
                if (stopping) return;
            }
            if (tile != alternate) disarm();
            surface.touch.aim();
            click.run();
        });
        if (group != null) group.add(tile);
        layer.addView(tile);
        return tile;
    }

    private GameTile button(ArrayList<GameTile> list, String text, Runnable click) {
        return add(list, text, text, null, false, false, click);
    }

    private void shortcut(ArrayList<GameTile> list, String text, String desc, int code) {
        add(list, text, desc, null, false, false, () -> key(code));
    }

    private void page(boolean value) {
        tools = value;
        releaseAll();
        refresh();
    }

    private void keyboard() {
        releaseAll();
        activity.getLorieView().toggleKeyboardVisible();
    }

    private void guide() {
        releaseAll();
        new AlertDialog.Builder(activity)
            .setTitle("Touch controls")
            .setMessage("Left pad moves. Right pad turns and zooms. Reset restores the camera.\n\n"
                + "Tap to move, attack a monster or talk to a vendor. Hold still to inspect or aim without clicking. Slide after the hold to adjust your aim.\n\n"
                + "Use 1–8 for the matching hotbar slot. Hold L Attack or R Skill for the side slots. Hold Loot for item labels.\n\n"
                + "Bag opens inventory. Drag immediately to move an item or equip it in a slot. Tap R Skill to arm one right click. Tap it again to cancel.\n\n"
                + "Use the vendor window to buy or sell. Check the item and price before confirming. Hold over a list, then use Up or Down to scroll.\n\n"
                + "More > Assist tracks one enemy while you move or turn. Attacks and targeted skills fire automatically. "
                + "Turn off L and R for numbered skills only. Stop ends the session.\n\n"
                + "Map, Quests and Skills open their game windows. Esc closes menus. Chat opens the chat line, Keys opens the keyboard.")
            .setPositiveButton("Close", null).show();
    }

    private void combat() {
        releaseAll();
        new CombatPanel(activity).show(settings, mode -> {
            page(false);
            assist = mode;
            menu.label("Stop");
            menu.setSelected(true);
            lateSamples = 0;
            startDeadline = android.os.SystemClock.elapsedRealtime() + 500;
            handler.post(beginAssist);
        });
    }

    private void stopAssist(boolean unavailable) {
        if (assist == null) return;
        assist = null;
        handler.removeCallbacks(beginAssist);
        handler.removeCallbacks(sample);
        handler.removeCallbacks(timeout);
        menu.setSelected(false);
        menu.label("More");
        mouse.releaseAll();
        if (unavailable) hint("Combat Assist stopped. Return to the game and start again.");
    }

    private void poll(boolean begin) {
        CombatAssist active = assist;
        if (active == null) return;
        if (begin && !activity.hasWindowFocus() && android.os.SystemClock.elapsedRealtime() < startDeadline) {
            handler.postDelayed(beginAssist, 20);
            return;
        }
        if (!ready() || keyboardHeight > 0 || surface.pointer >= 0 || attacking || !layer.isShown()) {
            stopAssist(false);
            return;
        }
        long sent = android.os.SystemClock.elapsedRealtime();
        handler.postDelayed(timeout, 1200);
        if (!GameRuntimeService.sendAction(begin ? CombatAssist.BEGIN : active.request, value ->
                handler.post(() -> updateAssist(active, begin, sent, value)))) stopAssist(true);
    }

    private void updateAssist(CombatAssist active, boolean begin, long sent, int value) {
        if (assist != active) return;
        handler.removeCallbacks(timeout);
        long now = android.os.SystemClock.elapsedRealtime();
        if (!ready() || keyboardHeight > 0 || surface.pointer >= 0 || attacking || !layer.isShown()) {
            stopAssist(false);
            return;
        }
        if (CombatAssist.late(value, now - sent)) {
            traceAssist(now - sent, CombatAssist.LATE, 0);
            active.forgetPoint();
            if (++lateSamples > 3) { stopAssist(true); return; }
            handler.postDelayed(begin ? beginAssist : sample, 60);
            return;
        }
        lateSamples = 0;
        if (begin && value == 0) { handler.post(sample); return; }
        int action = active.decide(value, now);
        traceAssist(now - sent, value, action);
        if (action == CombatAssist.STOP) { stopAssist(true); return; }
        if (action == CombatAssist.CANCEL_AIM) {
            key(KeyEvent.KEYCODE_ESCAPE);
        } else if (CombatAssist.x(value) != 0 && active.request >= 8) {
            surface.move(CombatAssist.x(value), CombatAssist.y(value));
            if (action == CombatAssist.ATTACK || action == CombatAssist.RIGHT) mouse.attack(action == CombatAssist.RIGHT);
            else if (action == CombatAssist.CONFIRM) mouse.click(1, false);
            else if (action != 0) key(KeyEvent.KEYCODE_1 + action - 1);
        }
        handler.postDelayed(sample, active.delay(value, action));
    }

    // Optional on-device timing diagnostics. Never log positions, game data or identifiers.
    private static void traceAssist(long elapsed, int sample, int action) {
        if (!android.util.Log.isLoggable("DRControls", android.util.Log.DEBUG)) return;
        String state = sample == CombatAssist.LATE ? "late" : sample < 0 ? "stop" :
                sample == 0 ? "idle" : (sample & CombatAssist.PICKER) != 0 ?
                ((sample & CombatAssist.READY) == 0 ? "aim" : "valid") :
                ((sample & CombatAssist.READY) == 0 ? "track" : "ready");
        android.util.Log.d("DRControls", state + " " + elapsed + "ms action=" + action);
    }

    private final Runnable expire = this::disarm;

    private void disarm() {
        handler.removeCallbacks(expire);
        if (alternate != null) alternate.setSelected(false);
    }

    private void arm() {
        if (alternate.isSelected()) { disarm(); return; }
        if (attacking || surface.dragging) return;
        alternate.setSelected(true);
        hint("Tap a target to right-click. Tap R Skill again to cancel.");
        handler.postDelayed(expire, 8000);
    }

    public void setKeyboardHeight(int height) {
        keyboardHeight = Math.max(0, height);
        refresh();
    }

    private void place(View v, int x, int y, int w, int h) {
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) v.getLayoutParams();
        if (p.width == w && p.height == h && p.leftMargin == x && p.topMargin == y) return;
        p.width = w; p.height = h; p.leftMargin = x; p.topMargin = y;
        p.gravity = Gravity.TOP | Gravity.LEFT;
        v.setLayoutParams(p);
    }

    private void panel(ArrayList<GameTile> tiles, int x, int y, GameDisplay.Layout layout, boolean visible) {
        for (int i = 0; i < tiles.size(); i++) {
            GameTile v = tiles.get(i);
            v.setVisibility(visible ? View.VISIBLE : View.GONE);
            if (visible) place(v, x + (i % 2) * (layout.cellWidth + layout.gap),
                y + (i / 2) * (layout.cellHeight + layout.gap), layout.cellWidth, layout.cellHeight);
        }
    }

    private void hide() {
        layer.setVisibility(View.GONE);
        releaseAll();
    }

    public void refresh() {
        int width = root.getWidth(), height = root.getHeight();
        if (!enabled() || !activity.getLorieView().connected() || activity.isInPictureInPictureMode()
                || width <= height || height - keyboardHeight < dp(50)) { hide(); return; }
        Rational aspect = activity.getLorieView().getScreenAspectRatio();
        Rect area = activity.getLorieView().getAvailableRect();
        root.offsetDescendantRectToMyCoords(activity.getLorieView(), area);
        if (aspect == null || area.width() <= 0 || area.height() <= 0) { hide(); return; }
        int pw = Math.min(area.width(), area.height() * aspect.getNumerator() / aspect.getDenominator());
        int ph = Math.min(area.height(), area.width() * aspect.getDenominator() / aspect.getNumerator());
        int px = area.left + (area.width() - pw) / 2, py = area.top + (area.height() - ph) / 2;
        Rect safe = new Rect();
        int[] location = new int[2];
        root.getWindowVisibleDisplayFrame(safe);
        root.getLocationOnScreen(location);
        safe.offset(-location[0], -location[1]);
        if (!safe.intersect(0, 0, width, height - keyboardHeight)) { hide(); return; }
        View decor = activity.getWindow().getDecorView();
        decor.getLocationOnScreen(location);
        int[] origin = new int[2];
        root.getLocationOnScreen(origin);
        Rect frame = new Rect(location[0] - origin[0], location[1] - origin[1],
            location[0] - origin[0] + decor.getWidth(), location[1] - origin[1] + decor.getHeight());
        WindowInsets insets = decor.getRootWindowInsets();
        if (insets != null) {
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsetsIgnoringVisibility(WindowInsets.Type.navigationBars() | WindowInsets.Type.displayCutout());
                frame.left += bars.left;
                frame.right -= bars.right;
                frame.top += bars.top;
                frame.bottom -= bars.bottom;
            } else {
                frame.left += insets.getStableInsetLeft();
                frame.right -= insets.getStableInsetRight();
                frame.bottom -= insets.getStableInsetBottom();
            }
        }
        if (!safe.intersect(frame)) { hide(); return; }
        int lw = px - safe.left, rw = safe.right - px - pw;
        if (Math.min(lw, rw) < 24 || pw < 1 || ph < 1) { hide(); return; }
        layer.setVisibility(View.VISIBLE);
        if (root.indexOfChild(layer) != root.getChildCount() - 1) layer.bringToFront();
        boolean typing = keyboardHeight > 0;
        boolean sticks = pads() && !typing;
        if (!surface.getBounds().equals(new Rect(px, py, px + pw, py + ph))) surface.clear();
        place(surface, px, py, pw, ph);
        GameDisplay.Layout layout = new GameDisplay.Layout(Math.min(lw, rw), safe.height(), dp(5), dp(83), sticks);
        int x1 = safe.left + (lw - layout.panelWidth) / 2;
        int x2 = safe.right - (rw + layout.panelWidth) / 2;
        int y = safe.top + layout.top;
        panel(left, x1, y, layout, !typing && !tools);
        panel(more, x1, y, layout, !typing && tools);
        panel(right, x2, y, layout, !typing);
        move.setVisibility(sticks ? View.VISIBLE : View.GONE);
        camera.setVisibility(sticks ? View.VISIBLE : View.GONE);
        if (sticks) {
            int padY = y + layout.panelHeight + layout.gap, s = layout.pad;
            place(move, x1 + (layout.panelWidth - s) / 2, padY, s, s);
            place(camera, x2 + (layout.panelWidth - s) / 2, padY, s, s);
        } else {
            move.release(); camera.release();
        }
        keys.setVisibility(typing ? View.VISIBLE : View.GONE);
        enter.setVisibility(typing ? View.VISIBLE : View.GONE);
        if (typing) {
            releaseAll();
            int h = Math.min(dp(54), safe.height() / 2);
            place(keys, x1, safe.centerY() - h / 2, layout.panelWidth, h);
            place(enter, x2, safe.centerY() - h / 2, layout.panelWidth, h);
        }
    }

    private void later(Runnable release) {
        Runnable action = new Runnable() {
            @Override public void run() { releases.remove(this); release.run(); }
        };
        releases.add(action);
        handler.postDelayed(action, 180);
    }

    private void key(int code) {
        if (!held.add(code)) return;
        activity.getLorieView().sendKeyEvent(0, code, true);
        later(() -> { activity.getLorieView().sendKeyEvent(0, code, false); held.remove(code); });
    }

    private void holdKey(View v, int code) {
        v.setOnTouchListener((tile, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN && ready() && held.add(code)) {
                disarm();
                tile.setPressed(true);
                activity.getLorieView().sendKeyEvent(0, code, true);
            } else if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
                tile.setPressed(false);
                if (held.remove(code)) activity.getLorieView().sendKeyEvent(0, code, false);
            }
            return true;
        });
    }

    private void hint(String value) { Toast.makeText(activity, value, Toast.LENGTH_SHORT).show(); }
    private void consumable(int action) {
        if (!GameRuntimeService.sendAction(action)) hint("Game controls are not ready yet.");
    }

    private void sendButton(int button, boolean down, boolean relative) {
        activity.getLorieView().sendMouseEvent(0, 0, button, down, relative);
    }

    private void stopAttack() {
        if (attacking) { attacking = false; sendButton(1, false, false); }
    }

    public void releaseAll() {
        stopAssist(false);
        disarm();
        move.release();
        camera.release();
        surface.clear();
        stopAttack();
        mouse.releaseAll();
        for (Runnable action : releases) handler.removeCallbacks(action);
        releases.clear();
        for (int code : held) activity.getLorieView().sendKeyEvent(0, code, false);
        held.clear();
        for (int i = 0; i < layer.getChildCount(); i++) {
            View v = layer.getChildAt(i);
            if (v.isPressed()) v.setPressed(false);
        }
    }

    boolean mouseClick(int button, boolean relative) {
        if (!ready()) return false;
        mouse.click(button, relative);
        return true;
    }

    void mouseEvent(int button) { mouse.event(button); }

    private final class Surface extends View implements GameTouch.Pointer {
        final GameTouch touch = new GameTouch(this);
        private final int slop;
        private int pointer = -1;
        private float startX, startY;
        private boolean dragging;

        Surface() {
            super(activity);
            slop = ViewConfiguration.get(activity).getScaledTouchSlop();
            setFocusable(false);
        }

        Rect getBounds() { return new Rect(getLeft(), getTop(), getRight(), getBottom()); }

        void clear() {
            pointer = -1;
            touch.cancel();
        }

        @Override public void move(int x, int y) {
            activity.getLorieView().sendMouseEvent(x, y, 0, false, false);
        }
        @Override public void click(int button) { mouse.click(button, false); }
        @Override public void drag(boolean down) {
            dragging = down;
            sendButton(1, down, false);
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            int a = event.getActionMasked();
            if (a == MotionEvent.ACTION_CANCEL || !ready()) { clear(); return true; }
            if (a == MotionEvent.ACTION_DOWN) {
                stopAssist(false);
                if (event.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) return false;
                mouse.releaseAll();
                pointer = event.getPointerId(0);
                startX = event.getX();
                startY = event.getY();
                touch.begin(horizontal(startX), vertical(startY), event.getEventTime(), alternate.isSelected());
                disarm();
                if (attacking) touch.aim();
                return true;
            }
            if (pointer < 0) return true;
            int index = event.findPointerIndex(pointer);
            if (index < 0) { clear(); return true; }
            float x = event.getX(index), y = event.getY(index);
            float dx = x - startX, dy = y - startY;
            boolean crossed = dx * dx + dy * dy > slop * slop;
            if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_POINTER_UP && index == event.getActionIndex()) {
                touch.end(horizontal(x), vertical(y), event.getEventTime(), crossed);
                pointer = -1;
            } else if (a == MotionEvent.ACTION_MOVE) {
                touch.move(horizontal(x), vertical(y), event.getEventTime(), crossed);
            }
            return true;
        }

        private int horizontal(float x) { return GameDisplay.coordinate(x, getWidth(), GameDisplay.WIDTH); }
        private int vertical(float y) { return GameDisplay.coordinate(y, getHeight(), GameDisplay.HEIGHT); }
    }
}
