package com.termux.x11;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.EditText;
import android.text.InputFilter;
import android.text.InputType;
import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.charset.StandardCharsets;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.Arrays;

/** Username edits commit as a replacement. Password input goes directly to the game. */
final class LoginKeyboard extends FrameLayout {
    private static native int keyAt(int page, int index);
    private static native int editRange(int length, int start, int end, boolean erase);
    private static native long panelBounds(int width, int height, int maxWidth, int maxHeight);
    private final Rect game = new Rect();
    private final LinearLayout body;
    private static volatile String currentName = "";
    private EditText name;

    // Called on the runtime worker before each game process, never on a tap.
    static void beginSession(File game) {
        currentName = "";
        File config = new File(game, "config/User.cfg");
        if (!config.isFile() || config.length() > 1024 * 1024) return;
        try (BufferedReader reader = Files.newBufferedReader(config.toPath(), StandardCharsets.UTF_8)) {
            boolean login = false;
            for (String line; (line = reader.readLine()) != null;) {
                line = line.trim();
                if (line.startsWith("[")) login = line.equalsIgnoreCase("[Login]");
                int split = line.indexOf('=');
                if (login && split > 0 && line.substring(0,split).trim().equalsIgnoreCase("Username")) {
                    String value = line.substring(split+1).trim();
                    if (value.matches("[ -~]{0,128}")) currentName = value;
                    return;
                }
            }
        } catch (IOException | SecurityException ignored) {
            // A new installation may not have a saved username yet.
        }
    }
    private static final int GOLD = 0xffffcf78, INK = 0xff17110e, SECURE = WindowManager.LayoutParams.FLAG_SECURE;
    private final MainActivity owner;
    private final boolean password;
    private final char[] typed = new char[128];
    private final TextView[] letters = new TextView[36];
    private final Preview preview;
    private final TextView shift, symbols;
    private boolean upper, punctuation, reveal, protectedWindow;
    private int count;

    static LoginKeyboard open(MainActivity owner, FrameLayout root, boolean password) {
        LoginKeyboard panel = new LoginKeyboard(owner, password);
        root.addView(panel, new FrameLayout.LayoutParams(-1, -1));
        if (panel.name == null) panel.requestFocus();
        else {
            panel.name.requestFocus();
            panel.name.selectAll();
        }
        return panel;
    }

    private LoginKeyboard(MainActivity activity, boolean secret) {
        super(activity);
        owner = activity;
        password = secret;
        setSaveEnabled(false);
        setFocusableInTouchMode(true);
        setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        setOnClickListener(v -> finishEdit());
        body = new LinearLayout(owner);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setBackground(tile(INK, 0xff916634));
        int gap = dp(2);
        body.setPadding(gap, gap, gap, gap);
        addView(body, new FrameLayout.LayoutParams(1, 1, Gravity.TOP | Gravity.LEFT));
        LinearLayout top = row(body);
        preview = secret ? new Preview() : null;
        if (secret) {
            top.addView(preview, cell(7));
            Eye eye = new Eye();
            eye.setContentDescription("Show password");
            eye.setOnClickListener(v -> {
                reveal = !reveal;
                if (reveal && (owner.getWindow().getAttributes().flags & SECURE) == 0) {
                    owner.getWindow().addFlags(SECURE);
                    protectedWindow = true;
                }
                eye.setContentDescription(reveal ? "Hide password" : "Show password");
                eye.invalidate();
                preview.invalidate();
            });
            top.addView(eye, cell(1.2f));
        } else {
            name = new EditText(owner);
            name.setSingleLine(true);
            name.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
            name.setShowSoftInputOnFocus(false);
            name.setSaveEnabled(false);
            name.setFilters(new InputFilter[]{new InputFilter.LengthFilter(128),
                (s, a, b, d, x, y) -> s.subSequence(a,b).toString().matches("[ -~]*") ? null : ""});
            name.setBackground(tile(0xff0e0b09, 0xff674929));
            name.setTextColor(GOLD);
            name.setHighlightColor(0xff79502a);
            name.setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15);
            name.setTypeface(Typeface.MONOSPACE);
            name.setPadding(dp(9),0,dp(9),0);
            name.setHint("User name");
            name.setHintTextColor(0xffb49e7c);
            name.setText(currentName);
            top.addView(name, cell(7));
        }
        key(top, "Space", 1.6f, () -> type(' '));
        key(top, "Done", 1.6f, this::finishEdit).setBackground(keys(0xff672014, 0xffbe803b));
        LinearLayout line = null;
        TextView caps = null, page = null;
        for (int i = 0; i < letters.length; i++) {
            if (i == 0 || i == 10 || i == 20 || i == 29) line = row(body);
            if (i == 29) caps = key(line, "Shift", 1.5f, () -> { upper = !upper; punctuation = false; labels(); });
            final int index = i;
            letters[i] = key(line, "", 1, () -> type((char)keyAt(page(), index)));
            if (i == 28) key(line, "⌫", 1.5f, this::erase).setContentDescription("Backspace");
            if (i == 35) page = key(line, "#+=", 1.5f, () -> { punctuation = !punctuation; labels(); });
        }
        shift = caps;
        symbols = page;
        shift.setContentDescription("Shift");
        labels();
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        FrameLayout root = (FrameLayout)getParent();
        if (root == null || !GameOverlay.gameBounds(owner, root, game)
                || !game.intersect(0, 0, MeasureSpec.getSize(widthSpec), MeasureSpec.getSize(heightSpec))) {
            post(this::close);
        } else {
            long bounds = panelBounds(game.width(), game.height(), dp(608), dp(232));
            FrameLayout.LayoutParams params = (FrameLayout.LayoutParams)body.getLayoutParams();
            params.leftMargin = game.left + (int)(bounds >>> 48);
            params.topMargin = game.top + (int)(bounds >>> 32 & 65535);
            params.width = (int)(bounds >>> 16 & 65535);
            params.height = (int)(bounds & 65535);
        }
        super.onMeasure(widthSpec, heightSpec);
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN &&
                (event.getX() < body.getLeft() || event.getX() >= body.getRight()
                || event.getY() < body.getTop() || event.getY() >= body.getBottom())) {
            finishEdit();
            return false;
        }
        return super.dispatchTouchEvent(event);
    }

    private int page() { return punctuation ? 2 : upper ? 1 : 0; }
    private void labels() {
        for (int i = 0; i < letters.length; i++)
            letters[i].setText(String.valueOf((char)keyAt(page(), i)));
        symbols.setText(punctuation ? "ABC" : "#+=");
        shift.setTextColor(upper && !punctuation ? 0xffffffff : GOLD);
        shift.setActivated(upper && !punctuation);
    }

    private void type(char c) {
        if (count >= typed.length || c < 32 || c > 126) return;
        if (name != null) replaceSelection(String.valueOf(c));
        else {
            owner.getLorieView().sendTextEvent(new byte[]{(byte)c});
            typed[count++] = c;
            preview.invalidate();
        }
        if (upper && !punctuation) { upper = false; labels(); }
    }

    private void erase() {
        if (name != null) { replaceSelection(""); return; }
        owner.getLorieView().sendKeyEvent(0, KeyEvent.KEYCODE_DEL, true);
        owner.getLorieView().sendKeyEvent(0, KeyEvent.KEYCODE_DEL, false);
        if (count > 0) typed[--count] = 0;
        preview.invalidate();
    }

    private void replaceSelection(String replacement) {
        int range = editRange(name.length(), name.getSelectionStart(), name.getSelectionEnd(), replacement.isEmpty());
        if (range < 0) return;
        int start = range >>> 16;
        name.getText().replace(start, range & 65535, replacement);
        name.setSelection(Math.min(name.length(), start + replacement.length()));
    }

    private void finishEdit() {
        if (name != null && isAttachedToWindow() && owner.hasWindowFocus()) {
            String next = name.getText().toString();
            LorieView view = owner.getLorieView();
            if (!next.equals(currentName) && view.connected()) {
                // The original field can have its caret anywhere after the tap.
                press(view, KeyEvent.KEYCODE_MOVE_END);
                for (int i = 0; i < currentName.length(); ++i) press(view, KeyEvent.KEYCODE_DEL);
                if (!next.isEmpty()) view.sendTextEvent(next.getBytes(StandardCharsets.UTF_8));
                currentName = next;
            }
        }
        close();
    }

    private static void press(LorieView view, int code) {
        view.sendKeyEvent(0, code, true);
        view.sendKeyEvent(0, code, false);
    }

    void close() {
        if (getParent() instanceof FrameLayout) ((FrameLayout)getParent()).removeView(this);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP) finishEdit();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus) close();
    }

    @Override protected void onDetachedFromWindow() {
        Arrays.fill(typed, (char)0);
        count = 0;
        reveal = false;
        if (protectedWindow) owner.getWindow().clearFlags(SECURE);
        super.onDetachedFromWindow();
    }

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private LinearLayout row(LinearLayout parent) {
        LinearLayout row = new LinearLayout(owner);
        parent.addView(row, new LinearLayout.LayoutParams(-1, 0, 1));
        return row;
    }
    private LinearLayout.LayoutParams cell(float weight) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, -1, weight);
        int s = dp(1);
        p.setMargins(s,s,s,s);
        return p;
    }
    private GradientDrawable tile(int fill, int edge) {
        GradientDrawable tile = new GradientDrawable();
        tile.setColor(fill);
        tile.setStroke(1, edge);
        tile.setCornerRadius(dp(5));
        return tile;
    }
    private StateListDrawable keys(int fill, int edge) {
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, tile(0xff99522b, GOLD));
        states.addState(new int[]{android.R.attr.state_activated}, tile(0xff733721, GOLD));
        states.addState(new int[0], tile(fill, edge));
        return states;
    }
    private TextView key(LinearLayout row, String title, float weight, Runnable action) {
        TextView v = new TextView(owner);
        v.setText(title);
        v.setGravity(Gravity.CENTER);
        v.setIncludeFontPadding(false);
        v.setSingleLine();
        v.setTypeface(Typeface.SERIF);
        v.setAutoSizeTextTypeUniformWithConfiguration(8, weight == 1 ? 16 : 13, 1, TypedValue.COMPLEX_UNIT_DIP);
        v.setTextColor(weight == 1 ? 0xffffefd3 : GOLD);
        v.setBackground(keys(0xff30241b, 0xff694e32));
        v.setOnClickListener(ignored -> action.run());
        row.addView(v, cell(weight));
        return v;
    }

    private final class Eye extends View {
        private final Paint brush = new Paint(Paint.ANTI_ALIAS_FLAG);
        Eye() { super(owner); setBackground(keys(0xff30241b, 0xff694e32)); }
        @Override protected void onDraw(Canvas c) {
            float x = getWidth()/2f, y = getHeight()/2f, r = Math.min(x*.55f, y*.72f);
            brush.setColor(GOLD);
            brush.setStrokeWidth(dp(1));
            brush.setStyle(Paint.Style.STROKE);
            c.drawOval(x-r,y-r*.6f,x+r,y+r*.6f,brush);
            brush.setStyle(Paint.Style.FILL);
            c.drawCircle(x,y,r*.32f,brush);
            if (!reveal) c.drawLine(x-r,y-r*.85f,x+r,y+r*.85f,brush);
        }
    }

    private final class Preview extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        Preview() {
            super(owner);
            setBackground(tile(0xff0e0b09, 0xff674929));
            ink.setTextSize(dp(15));
            ink.setTypeface(Typeface.MONOSPACE);
        }
        @Override protected void onDraw(Canvas c) {
            float x = dp(9), y = (getHeight()-ink.ascent()-ink.descent())/2;
            float step = ink.measureText("M");
            int start = Math.max(0, count - Math.max(1,(int)((getWidth()-2*x)/step)));
            ink.setColor(GOLD);
            if (count == 0) {
                c.drawText(password ? "Password" : "User name",x,y,ink);
                return;
            }
            if (password && !reveal) {
                for (int i=start; i<count; i++) c.drawCircle(x+(i-start+.5f)*step,getHeight()/2f,dp(2),ink);
            } else c.drawText(typed,start,count-start,x,y,ink);
            x += (count-start)*step;
            c.drawRect(x,y+ink.ascent(),x+dp(1),y+ink.descent(),ink);
        }
    }
}
