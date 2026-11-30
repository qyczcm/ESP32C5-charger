package cn.wavemill.chargermonitor;

import android.os.Build;
import android.view.WindowInsets;
import android.widget.ScrollView;

/** Keep content clear of system bars when Android enforces edge-to-edge. */
final class SystemBarInsets {
    static void apply(ScrollView view) {
        if (Build.VERSION.SDK_INT >= 35) {
            view.setOnApplyWindowInsetsListener((v, insets) -> {
                android.graphics.Insets bars = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                return insets;
            });
        }
    }
    private SystemBarInsets() {}
}
