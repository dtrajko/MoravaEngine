package com.moravaengine.player;

import android.app.AlertDialog;
import android.content.pm.ApplicationInfo;
import android.graphics.Color;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.ProgressBar;

import androidx.activity.OnBackPressedCallback;

import com.google.androidgamesdk.GameActivity;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;

/**
 * The player's activity. The game is native (src/Platform/Android): this fills the whole screen, tells the surface's size and the
 * gamepads and the Back button, and shows the player's messages.
 */
public class MoravaActivity extends GameActivity {
    static {
        System.loadLibrary("MoravaPlayer"); // (so Java finds setSurfaceSize in it)
    }

    private static native void setSurfaceSize(int width, int height);
    private static native void gamepadsChanged();
    private static native void backPressed();

    private View loading; // over the game's surface until its first picture

    private final InputManager.InputDeviceListener devices = new InputManager.InputDeviceListener() {
        @Override
        public void onInputDeviceAdded(int device) {
            gamepadsChanged();
        }

        @Override
        public void onInputDeviceRemoved(int device) {
            gamepadsChanged();
        }

        @Override
        public void onInputDeviceChanged(int device) {
            gamepadsChanged();
        }
    };

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (!getArguments().isEmpty()) { // a test: on a phone that lies there with its screen off
            setTurnScreenOn(true);
            setShowWhenLocked(true);
        }
        getSystemService(InputManager.class).registerInputDeviceListener(devices, null);
        // Android 16 no longer sends the game a key for Back, only this; the library asks older versions in their own way
        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override
            public void handleOnBackPressed() {
                backPressed();
            }
        });
        showLoading();
    }

    @Override
    protected void onDestroy() {
        getSystemService(InputManager.class).unregisterInputDeviceListener(devices);
        super.onDestroy();
    }

    // The app's icon and a turning circle. The system's own thread draws them, so they move while the game loads
    private void showLoading() {
        final float density = getResources().getDisplayMetrics().density;
        final FrameLayout layout = new FrameLayout(this);
        layout.setBackgroundColor(Color.BLACK);
        final ImageView icon = new ImageView(this);
        icon.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
        layout.addView(icon, new FrameLayout.LayoutParams((int) (96 * density), (int) (96 * density), Gravity.CENTER));
        final FrameLayout.LayoutParams below = new FrameLayout.LayoutParams((int) (40 * density), (int) (40 * density), Gravity.CENTER);
        below.topMargin = (int) (104 * density);
        layout.addView(new ProgressBar(this), below);

        addContentView(layout, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        loading = layout;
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

    // GameActivity tells the game that memory is short whatever the level, and leaves onLowMemory out. This level only says that the
    // app has left the screen
    @Override
    public void onTrimMemory(int level) {
        if (level != TRIM_MEMORY_UI_HIDDEN) {
            super.onTrimMemory(level);
        }
    }

    @Override
    public void onLowMemory() {
        super.onLowMemory();
        super.onTrimMemory(TRIM_MEMORY_COMPLETE);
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
                ((ViewGroup) loading.getParent()).removeView(loading);
                loading = null;
            }
        });
    }

    public void moveToBack() {
        runOnUiThread(() -> moveTaskToBack(true));
    }

    // A test's options for the player; any app could send them, so only an app built for debugging takes them
    public String getArguments() {
        final boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        final String arguments = debuggable ? getIntent().getStringExtra("args") : null;
        return arguments != null ? arguments : "";
    }

    @SuppressWarnings("deprecation") // (its successor came with Android 11)
    public float getRefreshRate() {
        return getWindowManager().getDefaultDisplay().getRefreshRate();
    }

    // A line for each: its number and its name. Some phones call their fingerprint reader a gamepad: a real one has a stick or a hat too
    public String getGamepads() {
        final StringBuilder lines = new StringBuilder();
        for (int id : InputDevice.getDeviceIds()) {
            final InputDevice device = InputDevice.getDevice(id);
            if (device != null && !device.isVirtual() && device.supportsSource(InputDevice.SOURCE_GAMEPAD)
                && device.supportsSource(InputDevice.SOURCE_JOYSTICK)
                && (device.getMotionRange(MotionEvent.AXIS_X) != null || device.getMotionRange(MotionEvent.AXIS_HAT_X) != null)) {
                lines.append(id).append(' ').append(device.getName().replace('\n', ' ')).append('\n');
            }
        }
        return lines.toString();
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
