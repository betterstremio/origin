package tv.stremioorigin.app;

import android.Manifest;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import java.nio.charset.StandardCharsets;

/* New episodes, said by the phone on the day they come out (core/epnotes.c lists them, plat.h says how). The list is kept
   here, with one alarm for the first of them: it wakes this receiver with the app closed, which says what is due and sets
   the next. An alarm is lost when the phone restarts, or the app is updated: set again then, and when the clock is moved. */
public final class SbEpNotes extends BroadcastReceiver {
    static final int ASK = 733;
    private static final String FILE = "epnotes", LIST = "list", DUE = "tv.stremioorigin.app.EPISODE", CHANNEL = "episodes";
    static final long LATE = 36 * 3600;   // (a phone that was off for longer: Continue Watching has it, no old news)
    private static volatile int allowed = -1;

    // from the C side
    public static void list(byte[] utf8) {
        final String l = new String(utf8, StandardCharsets.UTF_8);
        final Context c = SbPlayer.ctx;
        if (c != null) SbPlayer.ui.post(() -> { prefs(c).edit().putString(LIST, l).apply(); next(c, l, now()); });
    }
    public static int allowed() { return allowed; }
    public static void ask() {
        allowed = -1;
        SbPlayer.ui.post(() -> {
            MainActivity a = MainActivity.self;
            if (a == null) return;
            if (Build.VERSION.SDK_INT >= 33 && a.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
                a.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, ASK);
            else answered(a);
        });
    }
    static void answered(Context c) { allowed = c.getSystemService(NotificationManager.class).areNotificationsEnabled() ? 1 : 0; }

    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences(FILE, Context.MODE_PRIVATE); }
    private static long now() { return System.currentTimeMillis() / 1000; }
    private static PendingIntent alarm(Context c) {
        return PendingIntent.getBroadcast(c, 0, new Intent(DUE, null, c, SbEpNotes.class), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }
    private static long at(String[] f) {
        try { return f.length == 4 ? Long.parseLong(f[1]) : 0; } catch (NumberFormatException e) { return 0; }
    }
    /* the alarm for the first one after `from`, or none */
    static void next(Context c, String list, long from) {
        AlarmManager m = c.getSystemService(AlarmManager.class);
        if (m == null) return;
        long first = 0;
        for (String line : list.split("\n")) {
            long t = at(line.split("\t"));
            if (t > from && (first == 0 || t < first)) first = t;
        }
        try {
            if (first == 0) m.cancel(alarm(c));
            else m.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, first * 1000, alarm(c));   // (to the minute or so: no permission for exact alarms is asked)
        } catch (RuntimeException e) { Log.w(MainActivity.TAG, "episodes: " + e); }
    }

    @Override public void onReceive(Context c, Intent i) {
        String l = prefs(c).getString(LIST, "");
        if (l.isEmpty()) return;
        long now = now();
        long said = Math.min(prefs(c).getLong("said", 0), now);   // (a clock that was ahead)
        String[] lines = l.split("\n");
        for (int k = 1; k < lines.length; k++) {
            String[] f = lines[k].split("\t");
            long t = at(f);
            if (t > 0 && t <= now && t > said && now - t < LATE) say(c, lines[0], f);
        }
        prefs(c).edit().putLong("said", now).apply();
        next(c, l, now);
    }
    private static void say(Context c, String kind, String[] f) {
        NotificationManager m = c.getSystemService(NotificationManager.class);
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            m.createNotificationChannel(new NotificationChannel(CHANNEL, kind, NotificationManager.IMPORTANCE_DEFAULT));
            b = new Notification.Builder(c, CHANNEL);
        } else b = new Notification.Builder(c);
        Intent open = new Intent(Intent.ACTION_VIEW, Uri.parse("origin://detail/series/" + f[0]), c, MainActivity.class);
        try {
            m.notify(f[0], ASK, b.setSmallIcon(android.R.drawable.ic_media_play).setContentTitle(f[2]).setContentText(f[3]).setAutoCancel(true)
                    .setCategory(Notification.CATEGORY_REMINDER).setWhen(at(f) * 1000).setShowWhen(true)
                    .setContentIntent(PendingIntent.getActivity(c, 0, open, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT)).build());
        } catch (RuntimeException e) { Log.w(MainActivity.TAG, "episodes: " + e); }
    }
}
