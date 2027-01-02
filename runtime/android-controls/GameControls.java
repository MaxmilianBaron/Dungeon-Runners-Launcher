package com.termux.x11;

import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Rect;
import android.view.PixelCopy;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.Toast;
import java.io.IOException;
import java.util.ArrayList;

public final class GameControls {
    private final MainActivity activity;
    private final FrameLayout root;
    private final GameOverlay layer;
    private final Surface surface;
    private final SharedPreferences settings;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final GameMouse mouse;
    private final GameKeys shortcuts;
    private final Bitmap[] icons = new Bitmap[3];
    private final GameTile alternate, menu;
    private final WorldBoard board;
    private CombatAssist assist;
    private final Runnable sample = () -> poll(false);
    private final Runnable beginAssist = () -> poll(true);
    private final Runnable timeout = () -> stopAssist(true);
    private long startDeadline;
    private int keyboardHeight;
    private boolean attacking;
    private LoginKeyboard loginKeys;

    public GameControls(MainActivity owner) {
        activity = owner;
        GameMouse.Scheduler scheduler = new GameMouse.Scheduler() {
            @Override public void post(Runnable action, int delay) { handler.postDelayed(action, delay); }
            @Override public void cancel(Runnable action) { handler.removeCallbacks(action); }
        };
        mouse = new GameMouse(this::sendButton, scheduler);
        shortcuts = new GameKeys((code, down) -> activity.getLorieView().sendKeyEvent(0, code, down), scheduler);
        settings = owner.getSharedPreferences("dungeon-controls", 0);
        String[] names = {"health", "mana", "scroll"};
        for (int i = 0; i < icons.length; i++) {
            try (java.io.InputStream stream = owner.getAssets().open("dungeon-controls/" + names[i] + ".png")) {
                icons[i] = BitmapFactory.decodeStream(stream);
            } catch (IOException error) { throw new IllegalStateException("Missing game control icon: " + names[i], error); }
            if (icons[i] == null) throw new IllegalStateException("Invalid game control icon: " + names[i]);
        }
        root = (FrameLayout) ((ViewGroup) owner.findViewById(android.R.id.content)).getChildAt(0);
        surface = new Surface();
        GamePad move = pad(false, KeyEvent.KEYCODE_W, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_E);
        GamePad camera = pad(true, KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_PAGE_DOWN, KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_D);
        board = new WorldBoard(owner);
        root.addView(board, new FrameLayout.LayoutParams(-1, -1));
        layer = new GameOverlay(owner, root, surface, move, camera, this::releaseAll, surface::clear);
        ArrayList<GameTile> left = layer.left, more = layer.more, right = layer.right;
        shortcut(left, "Bag", "Inventory", KeyEvent.KEYCODE_I);
        shortcut(left, "Quests", "Quest log", KeyEvent.KEYCODE_T);
        shortcut(left, "Map", "World map", KeyEvent.KEYCODE_TAB);
        shortcut(left, "Skills", "Skill book", KeyEvent.KEYCODE_P);
        add(left, "Scroll", "Return scroll", icons[2], false, false, () -> consumable(3));
        shortcut(left, "Esc", "Escape", KeyEvent.KEYCODE_ESCAPE);
        holdKey(add(left, "Loot", "Show item labels", null, false, false, null), KeyEvent.KEYCODE_Z);
        menu = button(left, "More", layer::toggleTools);
        add(left, "HP", "Health potion", icons[0], false, false, () -> consumable(1));
        add(left, "MP", "Mana potion", icons[1], false, false, () -> consumable(2));
        GameTile chat = add(more, "Chat", "Tap to chat, hold to enlarge messages", null, false, false,
            () -> key(KeyEvent.KEYCODE_ENTER));
        chat.setOnLongClickListener(v -> {
            if (ready() && !surface.dragging && !attacking) board.readChat(true);
            return true;
        });
        chat.setOnTouchListener((v, event) -> {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) board.readChat(false);
            return false;
        });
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
        button(more, "Back", () -> layer.page(false, false));
        for (int i = 1; i <= 8; i++) {
            int code = KeyEvent.KEYCODE_1 + i - 1;
            add(right, Integer.toString(i), "Use skill slot " + i, null, true, false, () -> key(code));
        }
        GameTile attack = add(right, "L", "Left mouse button. Hold to use the left hotbar slot at the cursor", null, false, true, null);
        attack.setOnTouchListener((v, e) -> {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN && ready() && !surface.dragging && !attacking) {
                prepareMouseAction();
                attacking = true;
                v.setPressed(true);
                sendButton(1, true, false);
            } else if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
                v.setPressed(false);
                stopAttack();
            }
            return true;
        });
        alternate = add(right, "R", "Right mouse button. Hold to use the right hotbar slot, tap to arm a right click", null, false, true, this::arm);
        alternate.setOnLongClickListener(v -> {
            if (!ready() || surface.dragging || attacking) return true;
            prepareMouseAction();
            mouse.attack(true);
            return true;
        });
        GameTile enter = button(null, "Enter", () -> key(KeyEvent.KEYCODE_ENTER));
        GameTile keys = button(null, "Hide", this::keyboard);
        layer.bind(keys, enter, button(null, "Slots", layer::toggleSkills));
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob) -> refresh());
        applyIntent();
        refresh();
    }

    private final PadRepeat repeat = new PadRepeat();

    private GamePad pad(boolean turn, int... keys) {
        return new GamePad(activity, turn, (direction, down) -> {
            if (ready() || !down) {
                activity.getLorieView().sendKeyEvent(0, keys[direction], down);
                repeat.key(activity.getFilesDir(), keys[direction], down);
            }
        });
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

    private void keyboard() {
        releaseAll();
        activity.getLorieView().toggleKeyboardVisible();
    }

    private void guide() {
        releaseAll();
        TouchPanel.guide(activity, classic(), () -> {
            settings.edit().putBoolean("classicLayout", !classic()).apply();
            layer.page(false, false);
            refresh();
        });
    }

    private void combat() {
        releaseAll();
        new CombatPanel(activity).show(settings, mode -> {
            layer.page(false, false);
            assist = mode;
            menu.label("Stop");
            menu.setSelected(true);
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

    private boolean canAssist() {
        return ready() && keyboardHeight == 0 && surface.pointer < 0 && !attacking && layer.isShown();
    }

    private void poll(boolean begin) {
        CombatAssist active = assist;
        if (active == null) return;
        if (begin && !activity.hasWindowFocus() && android.os.SystemClock.elapsedRealtime() < startDeadline) {
            handler.postDelayed(beginAssist, 20);
            return;
        }
        if (!canAssist()) {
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
        if (!canAssist()) {
            stopAssist(false);
            return;
        }
        if (CombatAssist.late(value, now - sent)) {
            traceAssist(now - sent, CombatAssist.LATE, 0);
            int delay = active.retryDelay(begin);
            if (delay == CombatAssist.STOP) { stopAssist(true); return; }
            handler.postDelayed(begin ? beginAssist : sample, delay);
            return;
        }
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

    private void prepareMouseAction() {
        layer.closeTray();
        stopAssist(false);
        disarm();
        surface.touch.aim();
        mouse.releaseAll();
    }

    private void arm() {
        layer.closeTray();
        if (alternate.isSelected()) { disarm(); return; }
        if (attacking || surface.dragging) return;
        alternate.setSelected(true);
        hint("Tap a target to right-click. Tap R again to cancel.");
        handler.postDelayed(expire, 8000);
    }

    public void setKeyboardHeight(int height) {
        keyboardHeight = Math.max(0, height);
        refresh();
    }

    private boolean classic() { return settings.getBoolean("classicLayout", false); }

    public void refresh() {
        layer.refresh(enabled(), keyboardHeight, pads(), classic());
    }

    private void key(int code) {
        layer.closeTray();
        shortcuts.press(code, true);
    }

    private void holdKey(View v, int code) {
        v.setOnTouchListener((tile, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN && ready() && shortcuts.press(code, false)) {
                disarm();
                tile.setPressed(true);
            } else if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
                tile.setPressed(false);
                if (action == MotionEvent.ACTION_UP) layer.closeTray();
                shortcuts.release(code);
            }
            return true;
        });
    }

    private void hint(String value) { Toast.makeText(activity, value, Toast.LENGTH_SHORT).show(); }
    private void consumable(int action) {
        layer.closeTray();
        if (!GameRuntimeService.sendAction(action)) hint("Game controls are not ready yet.");
    }

    private void sendButton(int button, boolean down, boolean relative) {
        activity.getLorieView().sendMouseEvent(0, 0, button, down, relative);
    }

    private void stopAttack() {
        if (attacking) { attacking = false; sendButton(1, false, false); }
    }

    public void releaseAll() {
        if (loginKeys != null) loginKeys.close();
        board.readChat(false);
        stopAssist(false);
        disarm();
        layer.releasePads();
        surface.clear();
        stopAttack();
        mouse.releaseAll();
        shortcuts.releaseAll();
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

    private static native boolean loginField(int x, int y);
    private static native boolean loginButton(int left, int right);

    private final class Surface extends View implements GameTouch.Pointer {
        private int tapGeneration;

        private void showLoginKeyboard(int id, boolean password) {
            if (keyboardHeight != 0 || !ready() || id != tapGeneration) return;
            LorieView view = activity.getLorieView();
            Rect frame = view.getAvailableRect();
            int h = Math.min(frame.height(), frame.width() * 3 / 4);
            if (h < 120 || !view.getHolder().getSurface().isValid()) return;
            int x = frame.left + (frame.width() - h * 4 / 3) / 2;
            int y = frame.top + (frame.height() - h) / 2;
            // Only inspect the Login button. Never copy either input field.
            Rect button = new Rect(x + 618*h/600, y + 287*h/600,
                                   x + 704*h/600, y + 298*h/600);
            Bitmap sample = Bitmap.createBitmap(32, 4, Bitmap.Config.ARGB_8888);
            try {
                PixelCopy.request(view, button, sample, status -> {
                    try {
                        if (status == PixelCopy.SUCCESS && id == tapGeneration && ready()
                                && keyboardHeight == 0 && loginButton(sample.getPixel(3,2), sample.getPixel(28,2)))
                            loginKeys = LoginKeyboard.open(activity, root, password);
                    } catch (LinkageError unavailable) {
                        // Manual keyboard remains available with a legacy runtime.
                    } finally { sample.recycle(); }
                }, handler);
            } catch (IllegalArgumentException detached) { sample.recycle(); }
        }
        final GameTouch touch = new GameTouch(this);
        private final int slop;
        private int pointer = -1;
        private float startX, startY;
        private boolean dragging;
        private int pending;
        private final GameTouch.PointerFrame aim = new GameTouch.PointerFrame();
        private final Runnable commit = this::commitMouse;
        private WorldEngine target;

        private void cancelTap(){
            tapGeneration++;
            pending=0; target=null;
            handler.removeCallbacks(commit);
        }

        private void commitMouse(){
            if(pending==0) return;
            if(!ready() || target!=WorldEngine.current()) { cancelTap(); return; }
            int result=aim.state(android.os.SystemClock.uptimeMillis(),target==null?0:target.epoch,
                    target==null?0:target.frameStamp());
            if(result==GameTouch.PointerFrame.WAIT) { handler.postDelayed(commit,12); return; }
            int button=pending;
            WorldEngine sampled=target;
            cancelTap();
            if(result==GameTouch.PointerFrame.READY) {
                mouse.tap(button,sampled);
                if (button == 1 && keyboardHeight == 0) {
                    try {
                        if (loginField(horizontal(startX), vertical(startY))) {
                            int id = tapGeneration;
                            boolean password = vertical(startY) >= 238;
                            handler.postDelayed(() -> showLoginKeyboard(id, password), 200);
                        }
                    } catch (LinkageError unavailable) {
                        // The normal click was already delivered.
                    }
                }
            }
        }

        Surface() {
            super(activity);
            slop = ViewConfiguration.get(activity).getScaledTouchSlop();
            setFocusable(false);
        }

        void clear() {
            pointer = -1;
            cancelTap();
            touch.cancel();
        }

        @Override public void move(int x, int y) {
            activity.getLorieView().sendMouseEvent(x, y, 0, false, false);
        }
        @Override public void click(int button) { pending=button; commitMouse(); }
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
                cancelTap();
                mouse.releaseAll();
                target=WorldEngine.current();
                aim.bind(android.os.SystemClock.uptimeMillis(),target==null?0:target.epoch,
                         target==null?0:target.frameStamp());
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
