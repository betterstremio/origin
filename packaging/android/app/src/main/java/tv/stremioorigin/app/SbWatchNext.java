package tv.stremioorigin.app;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.media.tv.TvContract;
import android.media.tv.TvContract.WatchNextPrograms;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.LinkedHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/* Android TV's own row of films to go on with, on the launcher (Android 8+): the C side's list (core/watchnext.c), given to
   the system's TV provider. The app sees and changes only its own entries there. One the viewer took off the row with the
   launcher's menu stays off until that title is watched again. */
final class SbWatchNext {
    private SbWatchNext() {}
    static final ExecutorService work = Executors.newSingleThreadExecutor(r -> { Thread t = new Thread(r, "watch-next"); t.setDaemon(true); return t; });
    static int ok = -1;

    // from the C side: this device has the row (Fire TV has the provider, and a launcher that never reads it)
    public static boolean has() {
        if (ok >= 0) return ok == 1;
        Context c = SbPlayer.ctx; if (c == null) return false;
        boolean y = false;
        if (!MainActivity.touch && Build.VERSION.SDK_INT >= 26 && !"Amazon".equalsIgnoreCase(Build.MANUFACTURER))
            y = c.getPackageManager().resolveContentProvider(TvContract.AUTHORITY, 0) != null;
        ok = y ? 1 : 0;
        return y;
    }
    public static void list(byte[] utf8) {
        final String l = new String(utf8, StandardCharsets.UTF_8);
        work.execute(() -> { try { tell(SbPlayer.ctx, l); } catch (RuntimeException e) { Log.w(MainActivity.TAG, "watch next: " + e); } });
    }
    static void tell(Context c, String l) {
        LinkedHashMap<String, ContentValues> want = new LinkedHashMap<>();
        for (String s : l.split("\n"))
            try { if (!s.isEmpty()) want.put(s.substring(0, s.indexOf('\t')), values(c, s)); }
            catch (RuntimeException e) { Log.w(MainActivity.TAG, "watch next: one title left out: " + e.getClass().getSimpleName()); }   // (a field missing, a number too large)
        ContentResolver r = c.getContentResolver();
        int put = 0, gone = 0;
        try (Cursor q = r.query(WatchNextPrograms.CONTENT_URI, new String[] { WatchNextPrograms._ID, WatchNextPrograms.COLUMN_INTERNAL_PROVIDER_ID, WatchNextPrograms.COLUMN_BROWSABLE,
                WatchNextPrograms.COLUMN_LAST_ENGAGEMENT_TIME_UTC_MILLIS, WatchNextPrograms.COLUMN_INTERNAL_PROVIDER_FLAG1 }, null, null, null)) {
            while (q != null && q.moveToNext()) {
                Uri row = TvContract.buildWatchNextProgramUri(q.getLong(0));
                ContentValues v = want.get(q.getString(1));
                if (v != null) {
                    boolean off = q.getInt(2) == 0, same = q.getInt(4) == v.getAsInteger(WatchNextPrograms.COLUMN_INTERNAL_PROVIDER_FLAG1);
                    if (same || (off && v.getAsLong(WatchNextPrograms.COLUMN_LAST_ENGAGEMENT_TIME_UTC_MILLIS) <= q.getLong(3))) { want.remove(q.getString(1)); continue; }
                    if (!off) { r.update(row, v, null, null); put++; want.remove(q.getString(1)); continue; }
                }
                r.delete(row, null, null); gone++;   // (off the row, and watched since: a new entry)
            }
        }
        for (ContentValues v : want.values()) { r.insert(WatchNextPrograms.CONTENT_URI, v); put++; }
        Log.i(MainActivity.TAG, "[watchnext] " + put + " put, " + gone + " taken off");
    }
    /* id, link, title, picture, last watched, then numbers: film, next episode, wide picture, season, episode, place and length in ms */
    static ContentValues values(Context c, String s) {
        String[] f = s.split("\t", -1);
        boolean film = f[5].equals("1"), next = f[6].equals("1"), wide = f[7].equals("1");
        ContentValues v = new ContentValues();
        v.put(WatchNextPrograms.COLUMN_INTERNAL_PROVIDER_ID, f[0]);
        v.put(WatchNextPrograms.COLUMN_INTERNAL_PROVIDER_FLAG1, s.hashCode());
        v.put(WatchNextPrograms.COLUMN_INTENT_URI, new Intent(Intent.ACTION_VIEW, Uri.parse(f[1]), c, MainActivity.class).toUri(Intent.URI_INTENT_SCHEME));
        v.put(WatchNextPrograms.COLUMN_TYPE, film ? WatchNextPrograms.TYPE_MOVIE : WatchNextPrograms.TYPE_TV_EPISODE);
        v.put(WatchNextPrograms.COLUMN_WATCH_NEXT_TYPE, next ? WatchNextPrograms.WATCH_NEXT_TYPE_NEXT : WatchNextPrograms.WATCH_NEXT_TYPE_CONTINUE);
        v.put(WatchNextPrograms.COLUMN_TITLE, f[2]);
        v.put(WatchNextPrograms.COLUMN_POSTER_ART_URI, f[3].isEmpty() ? null : f[3]);
        v.put(WatchNextPrograms.COLUMN_POSTER_ART_ASPECT_RATIO, wide ? WatchNextPrograms.ASPECT_RATIO_16_9 : WatchNextPrograms.ASPECT_RATIO_2_3);
        long at = 0; try { at = Instant.parse(f[4]).toEpochMilli(); } catch (RuntimeException e) { /* no date: the oldest */ }
        v.put(WatchNextPrograms.COLUMN_LAST_ENGAGEMENT_TIME_UTC_MILLIS, at);
        if (!f[8].equals("0")) v.put(WatchNextPrograms.COLUMN_SEASON_DISPLAY_NUMBER, f[8]);
        if (!f[9].equals("0")) v.put(WatchNextPrograms.COLUMN_EPISODE_DISPLAY_NUMBER, f[9]);
        v.put(WatchNextPrograms.COLUMN_LAST_PLAYBACK_POSITION_MILLIS, Integer.parseInt(f[10]));
        v.put(WatchNextPrograms.COLUMN_DURATION_MILLIS, Integer.parseInt(f[11]));
        return v;
    }
}
