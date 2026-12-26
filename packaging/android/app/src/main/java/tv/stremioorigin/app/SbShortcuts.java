package tv.stremioorigin.app;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;

/* The long press on the app's icon, a phone's or a tablet's (Android 8+): what the C side lists (core/shortcuts.c), given to
   the system. A tap comes back as an intent, which another app could send too: what it opens is the C side's to decide,
   after the profile and its PIN. */
final class SbShortcuts {
    private SbShortcuts() {}
    static final String ACTION = "tv.stremioorigin.app.SHORTCUT";
    static native void nativeOpen(String what);

    static void take(Intent i) {
        if (i == null || !ACTION.equals(i.getAction()) || (i.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) return;   // (from the recent apps: the tap was long ago)
        try {
            String w = i.getStringExtra("open");
            if (w != null) nativeOpen(w);
        } catch (UnsatisfiedLinkError | RuntimeException e) { Log.w(MainActivity.TAG, "shortcut: " + e); }   // (the native library is not loaded; another app's odd extras)
    }

    // from the C side: a line each, what it opens, a tab, its name
    public static void list(byte[] utf8) {
        final String l = new String(utf8, StandardCharsets.UTF_8);
        if (MainActivity.touch && Build.VERSION.SDK_INT >= 26 && SbPlayer.ctx != null) SbPlayer.ui.post(() -> tell(SbPlayer.ctx, l));
    }
    static void tell(Context c, String l) {
        ShortcutManager m = c.getSystemService(ShortcutManager.class);
        if (m == null) return;
        ArrayList<ShortcutInfo> on = new ArrayList<>();
        try {
            for (String line : l.split("\n")) {
                int t = line.indexOf('\t'); if (t <= 0 || t == line.length() - 1) continue;
                String what = line.substring(0, t), name = line.substring(t + 1), id = what.startsWith("continue") || what.equals("-") ? "continue" : what;
                Intent i = new Intent(ACTION, null, c, MainActivity.class).putExtra("open", what.equals("-") ? "continue" : what);
                ShortcutInfo s = new ShortcutInfo.Builder(c, id).setShortLabel(name).setLongLabel(name).setIcon(icon(c, id)).setIntent(i).setRank(on.size()).build();
                if (what.equals("-")) m.updateShortcuts(Collections.singletonList(s));   // (one put on the home screen loses its title; the list does not have it)
                else on.add(s);
            }
            m.setDynamicShortcuts(on);
        } catch (RuntimeException e) { Log.w(MainActivity.TAG, "shortcuts: " + e); }
    }
    /* white on the app's dark page, as an adaptive icon (108 units, the middle 72 seen, in the launcher's shape) */
    static Icon icon(Context c, String id) {
        float k = c.getResources().getDisplayMetrics().density;
        int px = Math.round(108 * k);
        Bitmap b = Bitmap.createBitmap(px, px, Bitmap.Config.ARGB_8888);
        Canvas g = new Canvas(b); g.scale(px / 108f, px / 108f); g.drawColor(MainActivity.PAGE);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG); p.setColor(Color.WHITE); p.setStrokeWidth(4); p.setStrokeCap(Paint.Cap.ROUND); p.setStrokeJoin(Paint.Join.ROUND);
        Path a = new Path();
        if (id.equals("search")) {
            p.setStyle(Paint.Style.STROKE); g.drawCircle(51, 51, 12, p); g.drawLine(60, 60, 68, 68, p);
        } else if (id.equals("library")) {
            p.setStyle(Paint.Style.STROKE); a.moveTo(43, 39); a.lineTo(65, 39); a.lineTo(65, 69); a.lineTo(54, 61); a.lineTo(43, 69); a.close(); g.drawPath(a, p);
        } else {
            p.setStyle(Paint.Style.FILL_AND_STROKE); a.moveTo(47, 41); a.lineTo(68, 54); a.lineTo(47, 67); a.close(); g.drawPath(a, p);
        }
        return Icon.createWithAdaptiveBitmap(b);
    }
}
