package com.termux.x11;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.Arrays;

/** Login-only Android view. Keystrokes go straight to the focused game field. */
final class LoginKeyboard extends FrameLayout {
    private static native int keyAt(int page, int index);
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
        LoginKeyboard panel = new LoginKeyboard(owner, password, root.getWidth(), root.getHeight());
        root.addView(panel, new FrameLayout.LayoutParams(-1, -1));
        panel.requestFocus();
        return panel;
    }

    private LoginKeyboard(MainActivity activity, boolean secret, int w, int h) {
        super(activity);
        owner = activity;
        password = secret;
        setSaveEnabled(false);
        setFocusableInTouchMode(true);
        setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        setOnClickListener(v -> close());
        LinearLayout body = new LinearLayout(owner);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setBackground(tile(INK, 0xff916634));
        int gap = dp(3);
        body.setPadding(gap, gap, gap, gap);
        int height = Math.min(h / 2, dp(232));
        addView(body, new FrameLayout.LayoutParams(Math.min(w - 2*gap, dp(608)), height, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));
        LinearLayout top = row(body);
        preview = new Preview();
        top.addView(preview, cell(7));
        if (secret) {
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
        }
        key(top, "Space", 1.6f, () -> type(' '));
        key(top, "Done", 1.6f, this::close).setBackground(keys(0xff672014, 0xffbe803b));
        LinearLayout line = null;
        TextView caps = null, page = null;
        for (int i = 0; i < letters.length; i++) {
            if (i == 0 || i == 10 || i == 20 || i == 29) line = row(body);
            if (i == 29) page = key(line, "#+=", 1.5f, () -> { punctuation = !punctuation; labels(); });
            final int index = i;
            letters[i] = key(line, "", 1, () -> type((char)keyAt(page(), index)));
            if (i == 28) key(line, "⌫", 1.5f, this::erase).setContentDescription("Backspace");
            if (i == 35) caps = key(line, "⇧", 1.5f, () -> { upper = !upper; punctuation = false; labels(); });
        }
        shift = caps;
        symbols = page;
        shift.setContentDescription("Shift");
        labels();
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
        owner.getLorieView().sendTextEvent(new byte[]{(byte)c});
        typed[count++] = c;
        preview.invalidate();
        if (upper && !punctuation) { upper = false; labels(); }
    }

    private void erase() {
        owner.getLorieView().sendKeyEvent(0, KeyEvent.KEYCODE_DEL, true);
        owner.getLorieView().sendKeyEvent(0, KeyEvent.KEYCODE_DEL, false);
        if (count > 0) typed[--count] = 0;
        preview.invalidate();
    }

    void close() {
        if (getParent() instanceof FrameLayout) ((FrameLayout)getParent()).removeView(this);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP) close();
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
        v.setTextSize(TypedValue.COMPLEX_UNIT_DIP, weight == 1 ? 17 : 14);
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
