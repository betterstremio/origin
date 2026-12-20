package tv.stremioorigin.app;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.SystemClock;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/* The film as Android sees it (src/platform/android/nowplaying_android.c): a MediaSession with its title, poster, length,
   place and whether it plays, so Google Assistant ("Ok Google, pause"), a Bluetooth remote or headset and the system's media
   controls reach the player. Their play, pause, seek, skip, next and previous come back to the C side's command queue
   (nativeCommand, any thread), which runs them as the player's own. Inactive while no film is open. Everything here runs on
   the main thread; the C side's calls are posted to it. */
final class SbSession {
    private SbSession() {}
    static void release() {
        if (session != null) session.release();
        session = null; title = poster = ""; art = null; durMs = -1;
    }

    // the C side's commands (NpqKind in platform/apple/nowplaying_queue.h)
    static final int PLAY = 0, PAUSE = 1, TOGGLE = 2, SKIP_BACK = 3, SKIP_FWD = 4, SEEK = 5, NEXT = 6, PREV = 7;
    static native void nativeCommand(int kind, double pos);

    static MediaSession session;
    static String title = "", poster = "";
    static long durMs = -1;
    static Bitmap art;     // the poster, once loaded (only for the poster address in `poster`)

    static void command(int kind, double pos) {
        try { nativeCommand(kind, pos); } catch (UnsatisfiedLinkError e) { /* the native library is not loaded */ }
    }

    // MainActivity, once: the session, inactive
    public static void init() {
        SbPlayer.ui.post(() -> {
            if (session != null || SbPlayer.ctx == null) return;
            try {
                session = new MediaSession(SbPlayer.ctx, "Origin");
            } catch (RuntimeException e) {
                SbPlayer.xlog("media session: " + e);
                return;
            }
            session.setCallback(new MediaSession.Callback() {
                @Override public void onPlay() { command(PLAY, 0); }
                @Override public void onPause() { command(PAUSE, 0); }
                @Override public void onStop() { command(PAUSE, 0); }   // (the film stays open: Back closes it)
                @Override public void onSeekTo(long ms) { command(SEEK, ms / 1000.0); }
                @Override public void onFastForward() { command(SKIP_FWD, 0); }
                @Override public void onRewind() { command(SKIP_BACK, 0); }
                @Override public void onSkipToNext() { command(NEXT, 0); }
                @Override public void onSkipToPrevious() { command(PREV, 0); }
            }, SbPlayer.ui);
        });
    }

    /* the C side, when something changed: state 0 nothing open, 1 loading, 2 playing, 3 paused; steps 1 a next episode,
       2 one before; seekable: the film takes a seek */
    public static void update(int state, String t, String p, double posSec, double durSec, float rate, boolean seekable, int steps) {
        SbPlayer.ui.post(() -> {
            if (session == null) return;
            if (state == 0) {
                if (session.isActive()) session.setActive(false);
                title = ""; poster = ""; durMs = -1; art = null;
                return;
            }
            long d = durSec > 0 ? (long) (durSec * 1000) : -1;
            if (!t.equals(title) || !p.equals(poster) || d != durMs) {
                if (!p.equals(poster)) { art = null; if (!p.isEmpty()) loadArt(p); }
                title = t; poster = p; durMs = d;
                metadata();
            }
            long actions = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP;
            if (seekable) actions |= PlaybackState.ACTION_SEEK_TO | PlaybackState.ACTION_FAST_FORWARD | PlaybackState.ACTION_REWIND;
            if ((steps & 1) != 0) actions |= PlaybackState.ACTION_SKIP_TO_NEXT;
            if ((steps & 2) != 0) actions |= PlaybackState.ACTION_SKIP_TO_PREVIOUS;
            int st = state == 2 ? PlaybackState.STATE_PLAYING : state == 3 ? PlaybackState.STATE_PAUSED : PlaybackState.STATE_BUFFERING;
            session.setPlaybackState(new PlaybackState.Builder().setActions(actions)
                .setState(st, (long) (Math.max(0, posSec) * 1000), state == 2 ? rate : 0, SystemClock.elapsedRealtime()).build());
            if (!session.isActive()) session.setActive(true);
        });
    }

    static void metadata() {
        MediaMetadata.Builder b = new MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, title)
            .putString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE, title);
        if (durMs > 0) b.putLong(MediaMetadata.METADATA_KEY_DURATION, durMs);
        if (!poster.isEmpty()) {
            b.putString(MediaMetadata.METADATA_KEY_ART_URI, poster);
            b.putString(MediaMetadata.METADATA_KEY_DISPLAY_ICON_URI, poster);
        }
        if (art != null) { b.putBitmap(MediaMetadata.METADATA_KEY_ART, art); b.putBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON, art); }
        session.setMetadata(b.build());
    }

    // the poster, fetched once on a thread of its own and made at most 512 px on its long side; a failure leaves the title alone
    static void loadArt(String url) {
        Thread th = new Thread(() -> {
            Bitmap bmp = null;
            HttpURLConnection c = null;
            try {
                c = (HttpURLConnection) new URL(url).openConnection();
                c.setConnectTimeout(8000); c.setReadTimeout(8000); c.setInstanceFollowRedirects(true);
                if (c.getResponseCode() / 100 != 2) return;
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buf = new byte[16384];
                try (InputStream in = c.getInputStream()) {
                    for (int n; (n = in.read(buf)) > 0; ) { out.write(buf, 0, n); if (out.size() > (4 << 20)) return; }   // (no poster is 4 MB)
                }
                byte[] data = out.toByteArray();
                BitmapFactory.Options o = new BitmapFactory.Options();
                o.inJustDecodeBounds = true;
                BitmapFactory.decodeByteArray(data, 0, data.length, o);
                int s = 1;
                while (Math.max(o.outWidth, o.outHeight) / s > 512) s *= 2;
                o = new BitmapFactory.Options();
                o.inSampleSize = s;
                bmp = BitmapFactory.decodeByteArray(data, 0, data.length, o);
            } catch (Exception | OutOfMemoryError e) {
                SbPlayer.xlog("media session poster: " + e);
            } finally {
                if (c != null) c.disconnect();
            }
            final Bitmap got = bmp;
            if (got != null) SbPlayer.ui.post(() -> { if (session != null && url.equals(poster)) { art = got; metadata(); } });
        }, "SbSessionArt");
        th.setDaemon(true);
        th.start();
    }
}
