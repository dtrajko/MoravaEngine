package com.moravaengine.player;

import android.app.AlertDialog;
import android.app.Dialog;
import android.app.NativeActivity;
import android.content.pm.ApplicationInfo;
import android.os.Bundle;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.ProgressBar;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;

/**
 * The player's activity. The game is native (src/Platform/Android): this fills the whole screen, tells the surface's size and shows
 * the player's messages.
 */
public class MoravaActivity extends NativeActivity {
    static {
        System.loadLibrary("MoravaPlayer"); // (so Java finds setSurfaceSize in it)
    }

    private static native void setSurfaceSize(int width, int height);

    private Dialog loading; // over the game's surface until its first picture

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (!getArguments().isEmpty()) { // a test: on a phone that lies there with its screen off
            setTurnScreenOn(true);
            setShowWhenLocked(true);
        }
        showLoading();
    }

    @Override
    protected void onDestroy() {
        if (loading != null) {
            loading.dismiss();
            loading = null;
        }
        super.onDestroy();
    }

    // The app's icon and a turning circle. The system's own thread draws them, so they move while the game loads
    private void showLoading() {
        final float density = getResources().getDisplayMetrics().density;
        final FrameLayout layout = new FrameLayout(this);
        final ImageView icon = new ImageView(this);
        icon.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
        layout.addView(icon, new FrameLayout.LayoutParams((int) (96 * density), (int) (96 * density), Gravity.CENTER));
        final FrameLayout.LayoutParams below = new FrameLayout.LayoutParams((int) (40 * density), (int) (40 * density), Gravity.CENTER);
        below.topMargin = (int) (104 * density);
        layout.addView(new ProgressBar(this), below);

        loading = new Dialog(this, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        loading.setContentView(layout);
        final Window window = loading.getWindow();
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE);
        window.getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        hideSystemBars(window);
        loading.show();
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        setSurfaceSize(width, height);
        super.surfaceChanged(holder, format, width, height);
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) {
            hideSystemBars(getWindow());
        }
    }

    // They come back with a swipe from the edge, for a moment
    @SuppressWarnings("deprecation") // (its successor came with Android 11)
    private static void hideSystemBars(Window window) {
        window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    // ---- Called by the game's thread (AndroidApp.cpp)

    public void hideLoading() {
        runOnUiThread(() -> {
            if (loading != null) {
                loading.dismiss();
                loading = null;
            }
        });
    }

    // A test's options for the player; any app could send them, so only an app built for debugging takes them
    public String getArguments() {
        final boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        final String arguments = debuggable ? getIntent().getStringExtra("args") : null;
        return arguments != null ? arguments : "";
    }

    // Waits for the answer: true for Yes. The texts are UTF-8
    public boolean showMessage(byte[] title, byte[] message, boolean question) {
        final CountDownLatch answered = new CountDownLatch(1);
        final boolean[] yes = { false };
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) {
                answered.countDown();
                return;
            }
            final AlertDialog.Builder dialog = new AlertDialog.Builder(this)
                .setTitle(new String(title, StandardCharsets.UTF_8))
                .setMessage(new String(message, StandardCharsets.UTF_8))
                .setPositiveButton(question ? android.R.string.yes : android.R.string.ok, (d, which) -> yes[0] = true)
                .setOnDismissListener(d -> answered.countDown());
            if (question) {
                dialog.setNegativeButton(android.R.string.no, null);
            }
            dialog.show();
        });
        try {
            answered.await();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return yes[0];
    }
}
