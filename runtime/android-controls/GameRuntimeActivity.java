package com.termux.x11;

import android.app.Activity;
import android.content.Intent;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;

public final class GameRuntimeActivity extends Activity {
    static volatile GameRuntimeActivity current;
    private static final int GOLD = Color.rgb(235, 195, 108);
    private Typeface font;
    private TextView status;
    private ProgressBar progress;
    private Button close;
    private Button copy;
    private String failure;
    private String diagnostics;
    private TextView elapsed;
    private long started;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable clock = new Runnable() {
        @Override public void run() {
            if (failure != null || isFinishing() || isDestroyed()) return;
            String message = GameRuntimeService.loadingMessage();
            if (message != null && !message.contentEquals(status.getText())) status.setText(message);
            updateElapsed();
            handler.postDelayed(this, 1000);
        }
    };

    private int dp(int size) { return Math.round(size * getResources().getDisplayMetrics().density); }

    private Button button(String text) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(text);
        button.setTypeface(font);
        button.setTextColor(GOLD);
        button.setMinWidth(dp(156));
        button.setMinHeight(dp(48));
        GradientDrawable frame = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
            new int[]{Color.rgb(127, 19, 10), Color.rgb(41, 4, 2), Color.rgb(81, 10, 5)});
        frame.setStroke(dp(1), Color.rgb(166, 129, 67));
        button.setBackground(frame);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, -2);
        params.topMargin = dp(12);
        button.setLayoutParams(params);
        return button;
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        current = this;
        started = saved == null ? SystemClock.elapsedRealtime() : saved.getLong("started", SystemClock.elapsedRealtime());
        font = Typeface.createFromAsset(getAssets(), "Fonts/SourceSerif4-Regular.otf");
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setFitsSystemWindows(true);
        scroll.setBackgroundColor(Color.rgb(15, 13, 10));
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER);
        column.setPadding(dp(24), dp(12), dp(24), dp(12));
        try (InputStream stream = getAssets().open("Art/AdFrame_DRLogo.png")) {
            ImageView logo = new ImageView(this);
            logo.setImageDrawable(Drawable.createFromStream(stream, null));
            logo.setScaleType(ImageView.ScaleType.FIT_CENTER);
            column.addView(logo, new LinearLayout.LayoutParams(-1, dp(68)));
        } catch (IOException ignored) { }
        status = new TextView(this);
        status.setKeepScreenOn(true);
        status.setTypeface(font);
        status.setTextColor(GOLD);
        status.setTextSize(20);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, dp(16), 0, dp(4));
        status.setText(saved == null ? "Preparing Dungeon Runners…" : saved.getString("status", "Preparing Dungeon Runners…"));
        column.addView(status);
        elapsed = new TextView(this);
        elapsed.setTypeface(font);
        elapsed.setTextColor(Color.rgb(220, 206, 178));
        elapsed.setTextSize(14);
        elapsed.setGravity(Gravity.CENTER);
        column.addView(elapsed);
        updateElapsed();
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(true);
        progress.setIndeterminateTintList(android.content.res.ColorStateList.valueOf(GOLD));
        column.addView(progress, new LinearLayout.LayoutParams(dp(220), dp(30)));
        copy = button("Copy details");
        copy.setVisibility(View.GONE);
        copy.setOnClickListener(view -> {
            if (diagnostics == null) return;
            getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Dungeon Runners diagnostics", diagnostics));
            Toast.makeText(this, "Details copied", Toast.LENGTH_SHORT).show();
        });
        column.addView(copy);
        close = button("Cancel");
        close.setOnClickListener(view -> finishAndRemoveTask());
        column.addView(close);
        scroll.addView(column);
        setContentView(scroll);
        if (android.os.Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::finishAndRemoveTask);
        if (saved != null && saved.getString("failure") != null)
            showError(saved.getString("failure"), saved.getString("diagnostics"));
        else if (!GameRuntimeService.isActive()) {
            if (getIntent().getBooleanExtra("resume_only", false)) finishAndRemoveTask();
            else if (saved != null || (getIntent().getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0)
                showError("The previous game session ended. Open the launcher and tap Play to try again.", null);
            else launch();
        }
    }

    private void launch() {
        Intent service = new Intent(this, GameRuntimeService.class);
        service.putExtra("play", getIntent().getBooleanExtra("play", true));
        service.putExtra("root", getIntent().getStringExtra("root"));
        service.putExtra("profile", getIntent().getStringExtra("profile"));
        startForegroundService(service);
    }

    static void message(String value) {
        GameRuntimeActivity activity = current;
        if (activity != null && value != null) activity.runOnUiThread(() -> {
            if (activity == current && activity.failure == null) activity.status.setText(value);
        });
    }

    static void close() {
        GameRuntimeActivity activity = current;
        if (activity != null) activity.runOnUiThread(activity::finishAndRemoveTask);
    }

    static void error(String value, String details) {
        GameRuntimeActivity activity = current;
        if (activity != null) activity.runOnUiThread(() -> activity.showError(value, details));
    }

    private void showError(String value, String details) {
        failure = value;
        diagnostics = details;
        handler.removeCallbacks(clock);
        status.setKeepScreenOn(false);
        status.setText(value);
        progress.setVisibility(View.GONE);
        elapsed.setVisibility(View.GONE);
        copy.setVisibility(details == null ? View.GONE : View.VISIBLE);
        close.setText("Close");
        close.setVisibility(View.VISIBLE);
    }

    @Override public void onSaveInstanceState(Bundle state) {
        state.putLong("started", started);
        state.putString("status", status.getText().toString());
        state.putString("failure", failure);
        state.putString("diagnostics", diagnostics);
        super.onSaveInstanceState(state);
    }

    @Override public void onBackPressed() { finishAndRemoveTask(); }

    private void updateElapsed() {
        long seconds = Math.max(0, SystemClock.elapsedRealtime() - started) / 1000;
        elapsed.setText(String.format(Locale.ROOT, "Elapsed %d:%02d", seconds / 60, seconds % 60));
    }

    @Override public void onResume() {
        super.onResume();
        if (failure == null) handler.post(clock);
    }

    @Override public void onPause() {
        handler.removeCallbacks(clock);
        super.onPause();
    }

    @Override public void onDestroy() {
        handler.removeCallbacks(clock);
        if (isFinishing() && !GameRuntimeService.isStopping()) stopService(new Intent(this, GameRuntimeService.class));
        if (current == this) current = null;
        super.onDestroy();
    }
}
