package com.chusogar.cmesys.app;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;

/**
 * Android 15 (targetSdkVersion 35) draws every window edge to edge, behind
 * the status and navigation bars: the screens that are not full-screen
 * (the game list, the settings, the help) keep their content out of them,
 * padded by the system bars' insets (those the window's action bar has not
 * already taken).
 */
public final class EdgeInsets {
    private EdgeInsets() {}

    public static void apply(Activity a) {
        if (Build.VERSION.SDK_INT < 35) return;
        final View content = a.findViewById(android.R.id.content);
        if (content == null) return;
        content.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets in) {
                v.setPadding(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(),
                             in.getSystemWindowInsetRight(), in.getSystemWindowInsetBottom());
                return in;
            }
        });
        content.requestApplyInsets();
    }
}
