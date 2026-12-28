package com.termux.x11;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Shared touch dialogs keep their action row reachable while the content scrolls. */
class TouchPanel {
    final Activity activity;
    final Dialog dialog;
    final LinearLayout actions;
    private final LinearLayout content;
    private final int gap, width, buttonHeight;

    TouchPanel(Activity owner, String title) {
        activity = owner;
        float density = owner.getResources().getDisplayMetrics().density;
        gap = Math.max(1, Math.round(density * 6));
        buttonHeight = (int)Math.ceil(density * 48);
        width = Math.min(owner.getWindow().getDecorView().getWidth() - 6*gap, 92*gap);
        LinearLayout panel = new LinearLayout(owner);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(2*gap, gap, 2*gap, gap);
        GradientDrawable frame = new GradientDrawable();
        frame.setColor(0xff17110c);
        frame.setStroke(Math.max(1, gap/4), 0xffc48d48);
        frame.setCornerRadius(gap);
        panel.setBackground(frame);
        ScrollView scroll = new ScrollView(owner);
        content = new LinearLayout(owner);
        content.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(content);
        panel.addView(scroll, new LinearLayout.LayoutParams(-1, -2, 1));
        actions = new LinearLayout(owner);
        panel.addView(actions);
        dialog = new Dialog(owner);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(panel);
        dialog.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
        label(title);
    }

    final void open() {
        dialog.show();
        dialog.getWindow().setLayout(width, LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    final int skillColumns() { return width - 4*gap >= 8*(buttonHeight + gap) ? 8 : 4; }

    final LinearLayout row() {
        LinearLayout row = new LinearLayout(activity);
        row.setGravity(Gravity.CENTER);
        content.addView(row);
        return row;
    }

    final void label(String text) { text(text, Gravity.CENTER, TouchStyle.GOLD); }

    private void text(String text, int gravity, int color) {
        TextView view = new TextView(activity);
        view.setText(text);
        view.setTextSize(16);
        view.setTypeface(TouchStyle.font(activity));
        view.setTextColor(color);
        view.setGravity(gravity);
        view.setPadding(gap, gap, gap, gap);
        content.addView(view);
    }

    final GameTile tile(LinearLayout row, String title, boolean skill) {
        GameTile view = new GameTile(activity, title, title, null, skill, false);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, buttonHeight, 1);
        params.setMargins(gap/2, gap/2, gap/2, gap/2);
        row.addView(view, params);
        return view;
    }

    private void tip(String text) { text(text, Gravity.START, TouchStyle.CREAM); }

    static void guide(Activity owner, boolean classic, Runnable switchLayout) {
        TouchPanel panel = new TouchPanel(owner, "Touch controls");
        panel.tip("Move with the left pad. Turn and zoom with the right. Use More > Reset to center the camera.");
        panel.tip("Tap to move, attack or talk. Hold still to inspect or aim, then slide to adjust your aim.");
        panel.label("Skills and shortcuts");
        panel.tip("Use 1–8 for your hotbar. On smaller screens, Slots and More reveal extra buttons. Hold L or R for the side slots.");
        panel.tip("More > Assist tracks a target as you move or turn. Turn off L and R to use only numbered skills. Tap Stop to end the session.");
        panel.label("Items and menus");
        panel.tip("Hold Loot to show item labels. Open Bag and drag immediately to move or equip an item. Tap R once for a right click or again to cancel.");
        panel.tip("Buy and sell in the vendor window. Check the item and price before confirming. Hold over a list and use Up or Down to scroll.");
        panel.tip("Map, Quests and Skills open their windows. Esc closes menus. Hold Chat to enlarge messages. Tap Chat to type and Keys for the keyboard.");
        panel.tile(panel.actions, classic ? "Thumb layout" : "Classic layout", false).setOnClickListener(v -> {
            panel.dialog.dismiss();
            switchLayout.run();
        });
        GameTile close = panel.tile(panel.actions, "Close", false);
        close.setSelected(true);
        close.setOnClickListener(v -> panel.dialog.dismiss());
        panel.open();
    }
}
