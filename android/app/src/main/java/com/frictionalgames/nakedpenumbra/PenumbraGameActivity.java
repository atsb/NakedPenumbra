package com.frictionalgames.nakedpenumbra;

import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.IOException;

public class PenumbraGameActivity extends SDLActivity {
    private static final String TAG = "NakedPenumbraGame";
    private static final long SYSTEM_BARS_REVEAL_MS = 8000L;

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private final Runnable hideSystemBarsRunnable = this::hideSystemBars;

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        try {
            PenumbraBridge.extractBundledCoreAssets(this);
        } catch (IOException e) {
            Log.e(TAG, "Failed to stage bundled core assets", e);
        }

        File gameDataDir = PenumbraBridge.getGameDataDir(this);
        File coreDir = PenumbraBridge.getCoreDir(this);
        File userDataDir = PenumbraBridge.getUserDataDir(this);
        userDataDir.mkdirs();

        PenumbraBridge.ensureLibraryLoaded();
        PenumbraBridge.nativeSetPaths(
                gameDataDir.getAbsolutePath(),
                coreDir.getAbsolutePath(),
                userDataDir.getAbsolutePath()
        );

        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        hideSystemBars();
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemBars();
        }
    }

    @Override
    protected void onDestroy() {
        uiHandler.removeCallbacks(hideSystemBarsRunnable);
        super.onDestroy();
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (isTouchscreenEvent(ev)) {
            if (ev.getActionMasked() == MotionEvent.ACTION_UP) {
                revealSystemBarsTemporarily();
            }
            return true;
        }
        return super.dispatchTouchEvent(ev);
    }

    private boolean isTouchscreenEvent(MotionEvent ev) {
        if (ev == null) return false;
        int source = ev.getSource();
        boolean fromMouse = (source & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE
                || (source & InputDevice.SOURCE_MOUSE_RELATIVE) == InputDevice.SOURCE_MOUSE_RELATIVE;
        if (fromMouse) return false;
        if (ev.getPointerCount() > 0 && ev.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) {
            return false;
        }
        return (source & InputDevice.SOURCE_TOUCHSCREEN) == InputDevice.SOURCE_TOUCHSCREEN
                || (ev.getPointerCount() > 0 && ev.getToolType(0) == MotionEvent.TOOL_TYPE_FINGER);
    }

    private void revealSystemBarsTemporarily() {
        uiHandler.removeCallbacks(hideSystemBarsRunnable);
        showSystemBars();
        uiHandler.postDelayed(hideSystemBarsRunnable, SYSTEM_BARS_REVEAL_MS);
    }

    private void showSystemBars() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.show(WindowInsets.Type.systemBars());
            }
        } else {
            @SuppressWarnings("deprecation")
            View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        }
    }

    private void hideSystemBars() {
        uiHandler.removeCallbacks(hideSystemBarsRunnable);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            @SuppressWarnings("deprecation")
            View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN);
        }
    }
}
