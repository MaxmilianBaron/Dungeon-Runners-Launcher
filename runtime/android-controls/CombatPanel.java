package com.termux.x11;

import android.app.Activity;
import android.app.Dialog;
import android.content.SharedPreferences;
import android.graphics.drawable.GradientDrawable;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.function.Consumer;

/** Keep preferences, never the active session, across restarts. */
final class CombatPanel {
    private final Activity activity;
    private final LinearLayout body;
    private final int gap;

    CombatPanel(Activity owner) {
        activity = owner;
        gap = Math.round(owner.getResources().getDisplayMetrics().density * 6);
        body = new LinearLayout(owner);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(2*gap, gap, 2*gap, gap);
        GradientDrawable panel = new GradientDrawable();
        panel.setColor(0xff17110c);
        panel.setStroke(Math.max(1, gap/4), 0xffc48d48);
        panel.setCornerRadius(gap);
        body.setBackground(panel);
    }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(activity);
        row.setGravity(Gravity.CENTER);
        body.addView(row);
        return row;
    }

    private void label(String text) {
        TextView view = new TextView(activity);
        view.setText(text);
        view.setTextSize(16);
        view.setTypeface(Typeface.SERIF);
        view.setTextColor(0xffffd681);
        view.setGravity(Gravity.CENTER);
        view.setPadding(0, gap, 0, gap);
        body.addView(view);
    }

    private GameTile tile(LinearLayout row, String title, boolean skill) {
        GameTile view = new GameTile(activity, title, title, null, skill, false);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, 8*gap, 1);
        params.setMargins(gap/2, gap/2, gap/2, gap/2);
        row.addView(view, params);
        return view;
    }

    private GameTile option(LinearLayout row, String title, boolean on, boolean skill) {
        GameTile view = tile(row, title, skill);
        view.setSelected(on);
        if (!skill) view.label(title + (on ? " · On" : " · Off"));
        view.setOnClickListener(v -> {
            view.setSelected(!view.isSelected());
            if (!skill) view.label(title + (view.isSelected() ? " · On" : " · Off"));
        });
        return view;
    }

    void show(SharedPreferences prefs, Consumer<CombatAssist> start) {
        label("Combat Assist");
        LinearLayout supplies = row();
        GameTile health = option(supplies, "HP ≤ 55%", prefs.getBoolean("assist.health", false), false);
        GameTile mana = option(supplies, "Mana ≤ 40%", prefs.getBoolean("assist.mana", false), false);
        LinearLayout attack = row();
        GameTile left = option(attack, "L slot", prefs.getBoolean("assist.basic", true), false);
        GameTile right = option(attack, "R slot", prefs.getBoolean("assist.right", false), false);
        boolean fast = prefs.getBoolean("assist.quick", true);
        GameTile speed = tile(attack, fast ? "Interval   0.5 s" : "Interval   0.9 s", false);
        speed.setSelected(fast);
        speed.setOnClickListener(v -> {
            speed.setSelected(!speed.isSelected());
            speed.label(speed.isSelected() ? "Interval   0.5 s" : "Interval   0.9 s");
        });
        label("Skills in order  ·  L / R alternate between skills");
        int mask = prefs.getInt("assist.slots", 0);
        GameTile[] slots = new GameTile[8];
        LinearLayout line = row();
        for (int i = 0; i < slots.length; ++i)
            slots[i] = option(line, Integer.toString(i+1), (mask & (1 << i)) != 0, true);
        LinearLayout actions = row();
        GameTile cancel = tile(actions, "Cancel", false), run = tile(actions, "Start", false);
        run.setSelected(true);
        ScrollView scroll = new ScrollView(activity);
        scroll.addView(body);
        Dialog dialog = new Dialog(activity);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(scroll);
        dialog.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
        dialog.show();
        int width = Math.min(activity.getWindow().getDecorView().getWidth() - 6*gap, 92*gap);
        dialog.getWindow().setLayout(width, LinearLayout.LayoutParams.WRAP_CONTENT);
        cancel.setOnClickListener(v -> dialog.dismiss());
        run.setOnClickListener(v -> {
            int selected = 0;
            for (int i = 0; i < slots.length; ++i) if (slots[i].isSelected()) selected |= 1 << i;
            CombatAssist mode = new CombatAssist(health.isSelected(), mana.isSelected(), left.isSelected(),
                    right.isSelected(), selected, speed.isSelected() ? 500 : 900);
            if (mode.request == 4) {
                android.widget.Toast.makeText(activity, "Select an action first.", android.widget.Toast.LENGTH_SHORT).show();
                return;
            }
            prefs.edit().putBoolean("assist.health", health.isSelected()).putBoolean("assist.mana", mana.isSelected())
                .putBoolean("assist.basic", left.isSelected()).putBoolean("assist.right", right.isSelected())
                .putInt("assist.slots", selected)
                .putBoolean("assist.quick", speed.isSelected()).apply();
            dialog.dismiss();
            start.accept(mode);
        });
    }
}
