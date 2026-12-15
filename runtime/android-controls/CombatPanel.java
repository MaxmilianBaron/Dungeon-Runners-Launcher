package com.termux.x11;

import android.app.Activity;
import android.content.SharedPreferences;
import android.widget.LinearLayout;
import java.util.function.Consumer;

/** Keep preferences, never the active session, across restarts. */
final class CombatPanel extends TouchPanel {
    CombatPanel(Activity owner) { super(owner, "Combat Assist"); }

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
        int columns = skillColumns();
        LinearLayout line = row();
        for (int i = 0; i < slots.length; ++i) {
            if (i == columns) line = row();
            slots[i] = option(line, Integer.toString(i+1), (mask & (1 << i)) != 0, true);
        }
        GameTile cancel = tile(actions, "Cancel", false), run = tile(actions, "Start", false);
        run.setSelected(true);
        open();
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
