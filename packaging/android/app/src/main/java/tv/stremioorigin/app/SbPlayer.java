package tv.stremioorigin.app;

import android.animation.ValueAnimator;
import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.FrameLayout;

import androidx.annotation.NonNull;
import androidx.media3.common.C;
import androidx.media3.common.ColorInfo;
import androidx.media3.common.Format;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MimeTypes;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.Player;
import androidx.media3.common.Timeline;
import androidx.media3.common.TrackGroup;
import androidx.media3.common.TrackSelectionOverride;
import androidx.media3.common.TrackSelectionParameters;
import androidx.media3.common.Tracks;
import androidx.media3.common.VideoSize;
import androidx.media3.common.text.CueGroup;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.datasource.DefaultHttpDataSource;
import androidx.media3.datasource.HttpDataSource;
import androidx.media3.exoplayer.DefaultLoadControl;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.analytics.AnalyticsListener;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.media3.ui.SubtitleView;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicInteger;

/* The player behind src/platform/android/video_android.c. ExoPlayer lives on the main thread; the C side
   calls these static methods from SDL's thread, so every command is posted, and what the C side reads is a
   snapshot (poll) refreshed here every 50 ms. Rectangles arrive as fractions of the 16:9 box. */
@androidx.annotation.OptIn(markerClass = androidx.media3.common.util.UnstableApi.class)
public final class SbPlayer {
    static final String TAG = "StremioOrigin";
    static final Handler ui = new Handler(Looper.getMainLooper());
    static Context ctx;
    static FrameLayout clip;          // the window (or a crop's destination), clipping
    static SurfaceView surface;       // the picture, sized and placed inside the clip
    static SubtitleView subs;
    static ExoPlayer player;
    static ViewGroup box;

    // the snapshot (guarded by SbPlayer.class)
    static final double[] snap = new double[14];
    static int flags;                 // 1 tracks changed, 2 error changed, 4 HDR changed
    static String err = "", hdr = "", audioList = "", textList = "";
    // on the main thread
    static boolean everReady, firstFrame, seeking, hasError, audioOff;   // audioOff: the sound was switched off because it can't be played here
    static int loadId;                // the C side's number for the load now (the snapshot carries it)
    static boolean startRejected;     // this load's start place was dropped (past the end, or the end came before the length): it began at 0
    static long startMs;              // where the last load was asked to begin (0: at the start); checked against the length once known
    static boolean seekRetried;       // the seek in flight already had its one second try after a network error
    static int vw, vh; static float fps;
    static float[] win = { 0, 0, 1, 1 }; static float[] crop;    // crop: src x,y,w,h (of the frame), dst x,y,w,h (of the box)
    static final List<int[]> audioMap = new ArrayList<>(), textMap = new ArrayList<>();   // our index -> { group, track }
    static ValueAnimator volAnim;
    static int textSel = -1;

    // ---- diagnostics: "[exo]" lines around a seek, for the shared log ----
    // Log.i would only reach logcat; the log a user shares is what the process writes to stderr, so the lines wait here
    // (guarded by SbPlayer.class, at most 100) until video_pump on the C side asks for them (flag 8 of poll) and writes them.
    static final StringBuilder xq = new StringBuilder(); static int xqLines;
    static int seekSeq; static long seekTargetMs, seekAt; static boolean watching;   // on the main thread: the seek being watched, where it was aimed, when
    static final java.util.concurrent.atomic.AtomicInteger frames = new java.util.concurrent.atomic.AtomicInteger();   // video frames handed to the screen (counted on the playback thread)
    static boolean afterSeek() { return watching && android.os.SystemClock.uptimeMillis() - seekAt < 15000; }
    static final Object seekProbeToken = new Object();
    static void endSeek() {
        watching = monitorSeek = false;
        ui.removeCallbacksAndMessages(seekProbeToken);
    }
    static void xlog(String s) {
        synchronized (SbPlayer.class) {
            if (xqLines >= 100) { int k = xq.indexOf("\n"); if (k >= 0) { xq.delete(0, k + 1); xqLines--; } }
            xq.append("[exo] ").append(s).append('\n'); xqLines++; flags |= 8;
        }
    }
    public static String logLines() { synchronized (SbPlayer.class) { String s = xq.toString(); xq.setLength(0); xqLines = 0; return s; } }
    static String sec(long ms) { return String.format(Locale.US, "%.1f", ms / 1000.0); }
    static String stateName(int s) {
        switch (s) { case Player.STATE_IDLE: return "IDLE"; case Player.STATE_BUFFERING: return "BUFFERING"; case Player.STATE_READY: return "READY";
            case Player.STATE_ENDED: return "ENDED"; default: return "?" + s; }
    }
    // where the player stands: position, buffered up to, state, loading, playWhenReady
    static String where(ExoPlayer p) {
        return "pos=" + sec(p.getCurrentPosition()) + " buf=" + sec(p.getBufferedPosition()) + " " + stateName(p.getPlaybackState())
            + " loading=" + p.isLoading() + " play=" + p.getPlayWhenReady();
    }
    // 1.5 s and 5 s after a seek: how far the position is from the target and how many frames the renderer released since the seek reached the playback thread (a frozen picture is one with none)
    static void seekCheck(int seq, long after, AtomicInteger baseline) {
        ui.postAtTime(() -> {
            if (player == null || !afterSeek() || seq != seekSeq) return;
            int start = baseline.get();
            String attempts = start < 0 ? "pending" : Integer.toString(frames.get() - start);
            xlog("seek#" + seq + " +" + (after / 1000.0) + "s targetOffsetMs=" + (player.getCurrentPosition() - seekTargetMs) + " releaseAttempts=" + attempts + " " + where(player));
        }, seekProbeToken, seekAt + after);
    }

    static final int HTTP_READ_TIMEOUT_MS = 30000;
    static final long SEEK_QUIET_MS = 10000;
    static boolean monitorSeek;

    static boolean canProbeSeek(ExoPlayer p, int seq) {
        // a TV keeps playing behind Home (no surface, no frames): that is not a frozen picture
        return p != null && p == player && watching && seq == seekSeq && !hasError && p.getPlayWhenReady() && MainActivity.resumed
            && p.getPlaybackSuppressionReason() == Player.PLAYBACK_SUPPRESSION_REASON_NONE;
    }

    // Sample the seek's own buffering and frames. Once it reaches READY, a later rebuffer does not count.
    // Timeline: a sample at 5 s, a check SEEK_QUIET_MS later (10 s), +20 s more if the load is still running, then the item
    // is reopened once; the same again with a whole HTTP read timeout (30 s) for the check, so a dead stream shows an error
    // after about 70 s at most.
    static void seekWatchdog(int seq, AtomicInteger baseline, boolean mayRetry) {
        ui.postAtTime(() -> {
            ExoPlayer p = player;
            if (!canProbeSeek(p, seq)) return;
            long buffered = p.getBufferedPosition(), duration = p.getTotalBufferedDuration();
            probeSeek(p, seq, baseline, mayRetry, buffered, duration, mayRetry ? SEEK_QUIET_MS : HTTP_READ_TIMEOUT_MS);
        }, seekProbeToken, android.os.SystemClock.uptimeMillis() + 5000);
    }

    static void probeSeek(ExoPlayer p, int seq, AtomicInteger baseline, boolean mayRetry, long buffered,
                          long duration, long waitMs) {
        ui.postAtTime(() -> {
            if (!canProbeSeek(p, seq)) return;
            int start = baseline.get();
            if (start < 0 || frames.get() != start) return;
            int state = p.getPlaybackState();
            boolean stuckBuffering = seeking && state == Player.STATE_BUFFERING
                && p.getBufferedPosition() <= buffered && p.getTotalBufferedDuration() <= duration;
            boolean stoppedVideo = state == Player.STATE_READY && p.getVideoFormat() != null;
            if (!stuckBuffering && !stoppedVideo) return;
            if (stuckBuffering && p.isLoading() && waitMs == SEEK_QUIET_MS) {
                probeSeek(p, seq, baseline, mayRetry, buffered, duration, HTTP_READ_TIMEOUT_MS - SEEK_QUIET_MS);
                return;
            }
            if (mayRetry) {
                xlog("seek#" + seq + " stalled: reopening at " + sec(seekTargetMs));
                retrySeekOnce(p, seekTargetMs, true);
                return;
            } else {
                xlog("seek#" + seq + " stalled after retry " + where(p));
                endSeek();
                seeking = false;
                fail("ERROR_CODE_TIMEOUT");   // before stop(): its IDLE callback refreshes, and must already see the error
                p.stop();
            }
            refresh();
        }, seekProbeToken, android.os.SystemClock.uptimeMillis() + waitMs);
    }

    // the seek's one second try; reopen = stop() first, so a load that is stuck is dropped and not just asked again
    static void retrySeekOnce(ExoPlayer p, long posMs, boolean reopen) {
        seekRetried = true;
        seeking = true;
        if (reopen) p.stop();
        p.seekTo(posMs);
        p.prepare();
        watchRetry(p);
        refresh();
    }
    // the error the C side reads as a unit: the flag, the text and the state
    static void fail(String m) {
        hasError = true;
        synchronized (SbPlayer.class) { err = m; flags |= 2; }
        refresh();
    }

    static void watchRetry(ExoPlayer p) {
        if (!monitorSeek) return;
        ui.removeCallbacksAndMessages(seekProbeToken);
        AtomicInteger baseline = new AtomicInteger(-1);
        p.createMessage((type, payload) -> baseline.set(frames.get())).send();
        seekWatchdog(seekSeq, baseline, false);
    }

    static void attach(Context c, ViewGroup b) {
        ctx = c; box = b;
        clip = new FrameLayout(c); clip.setClipChildren(true);
        surface = new SurfaceView(c);
        clip.addView(surface, new FrameLayout.LayoutParams(0, 0));
        subs = new SubtitleView(c); subs.setUserDefaultStyle(); subs.setUserDefaultTextSize();
        // the clip goes in a full-box frame so it can be placed anywhere inside
        FrameLayout holder = new FrameLayout(c) {
            @Override protected void onLayout(boolean ch, int l, int t, int r, int bt) { super.onLayout(ch, l, t, r, bt); place(); }
        };
        holder.addView(clip, new FrameLayout.LayoutParams(0, 0));
        b.addView(holder, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        b.addView(subs, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        clip.setVisibility(View.INVISIBLE);
        ui.post(tick);
    }
    static void release() { ui.removeCallbacksAndMessages(null); if (player != null) { player.release(); player = null; } }

    static boolean playerPreview; // the player was made for a preview (a trailer behind a card): its small buffer
    static ExoPlayer make(boolean preview) {
        DefaultHttpDataSource.Factory http = new DefaultHttpDataSource.Factory()
            .setAllowCrossProtocolRedirects(true).setConnectTimeoutMs(15000).setReadTimeoutMs(HTTP_READ_TIMEOUT_MS)
            .setUserAgent("StremioOrigin (Android; native)");
        DefaultRenderersFactory rf = new DefaultRenderersFactory(ctx).setEnableDecoderFallback(true)
            .setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_PREFER);
        ExoPlayer.Builder b = new ExoPlayer.Builder(ctx, rf).setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(ctx, http)));
        // a preview buffers 10 s at most, not the default 50 s: it downloaded several MB at full speed the moment a card
        // was rested on, and the posters of the rows being scrolled waited behind it (3x slower in the scroll test)
        if (preview) b.setLoadControl(new DefaultLoadControl.Builder().setBufferDurationsMs(4000, 10000, 1500, 3000).build());
        playerPreview = preview;
        ExoPlayer p = b.build();
        p.setVideoSurfaceView(surface);
        p.addListener(new Player.Listener() {
            @Override public void onPlaybackStateChanged(int s) {
                if (s == Player.STATE_READY || s == Player.STATE_ENDED) checkStart();
                if (s == Player.STATE_READY) { everReady = true; seeking = false; }
                if (player != null) xlog("state " + stateName(s) + " pos=" + sec(player.getCurrentPosition()));
                refresh(); }
            @Override public void onTimelineChanged(@NonNull Timeline t, int reason) { checkStart(); }
            @Override public void onPositionDiscontinuity(@NonNull Player.PositionInfo o, @NonNull Player.PositionInfo n, int reason) {
                if (reason == Player.DISCONTINUITY_REASON_SEEK || reason == Player.DISCONTINUITY_REASON_SEEK_ADJUSTMENT)
                    xlog((reason == Player.DISCONTINUITY_REASON_SEEK ? "seek position discontinuity" : "seek adjustment discontinuity") + ": " + sec(o.positionMs) + " -> " + sec(n.positionMs)); }
            @Override public void onIsLoadingChanged(boolean loading) { if (player != null && afterSeek()) xlog("loading="+ loading + " buf=" + sec(player.getBufferedPosition())); }
            @Override public void onPlayWhenReadyChanged(boolean play, int reason) { xlog("play=" + play + " reason=" + reason); }   // 1 user, 2 focus lost, 3 noisy, 4 remote, 5 end of item, 6 suppressed too long
            @Override public void onPlaybackSuppressionReasonChanged(int r) { xlog("suppression=" + r); }   // 0 none, 1 transient focus loss
            @Override public void onIsPlayingChanged(boolean playing) { keepOn(playing); refresh(); }
            @Override public void onRenderedFirstFrame() { firstFrame = true; clip.setVisibility(View.VISIBLE); refresh(); }
            @Override public void onVideoSizeChanged(@NonNull VideoSize v) { vw = v.width; vh = v.height; place(); refresh(); }
            @Override public void onTracksChanged(@NonNull Tracks t) { tracksChanged(t); }
            @Override public void onPlayerError(@NonNull PlaybackException e) {
                // the sound alone can't be played (a codec this device lacks): the picture goes on without it, as the TV's own
                // player does; the app sees "audio unsupported" and offers what it can (another track, another stream)
                String all = String.valueOf(e.getMessage()) + " " + (e.getCause() != null ? e.getCause().toString() : "");
                if (!audioOff && player != null && (all.contains("AudioRenderer") || e.errorCode == PlaybackException.ERROR_CODE_AUDIO_TRACK_INIT_FAILED || e.errorCode == PlaybackException.ERROR_CODE_AUDIO_TRACK_WRITE_FAILED)) {
                    Log.w(TAG, "player: the sound can't be played here (" + e.getErrorCodeName() + "): the picture goes on without it");
                    audioOff = true; long pos = player.getCurrentPosition();
                    player.setTrackSelectionParameters(player.getTrackSelectionParameters().buildUpon().setTrackTypeDisabled(C.TRACK_TYPE_AUDIO, true).build());
                    player.seekTo(pos); player.prepare(); player.play(); refresh(); return; }
                if (retrySeek(e)) return;
                String m = e.getErrorCodeName() + (e.getMessage() != null ? ": " + e.getMessage() : "");
                Throwable c = e.getCause(); if (c != null && c.getMessage() != null) m += " (" + c.getMessage() + ")";
                Log.w(TAG, "player error " + m); fail(m); }
            @Override public void onCues(@NonNull CueGroup g) { subs.setCues(g.cues); }
        });
        p.setVideoFrameMetadataListener((long pts, long releaseNs, @NonNull androidx.media3.common.Format f, android.media.MediaFormat mf) -> frames.incrementAndGet());
        p.addAnalyticsListener(new AnalyticsListener() {
            @Override public void onVideoDecoderInitialized(@NonNull AnalyticsListener.EventTime t, @NonNull String name, long at, long initMs) { xlog("video decoder " + name + " ready in " + initMs + " ms"); }
            @Override public void onDroppedVideoFrames(@NonNull AnalyticsListener.EventTime t, int dropped, long elapsedMs) { if (dropped > 0 && afterSeek()) xlog("dropped " + dropped + " video frames in " + elapsedMs + " ms"); }
        });
        return p;
    }
    // a seek past what is buffered opens a new request, and the server may refuse or drop it (a busy link, a second connection to it,
    // a reset): the same seek is asked once more instead of ending the film. Only while that seek has not landed, only for network
    // errors that can pass (a codec or format error, or a 4xx, would fail again), and once per seek, so it can't loop
    static boolean retrySeek(PlaybackException e) {
        if (player == null || !seeking || seekRetried) return false;
        int c = e.errorCode;
        if (c != PlaybackException.ERROR_CODE_IO_UNSPECIFIED && c != PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED
            && c != PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT && c != PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS) return false;
        if (c == PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS) {
            // a 4xx other than 429 (401, 403, 404, 416) gets the same answer next time, and every prepare() restarts the whole retry cycle
            Throwable t = e.getCause();
            int st = t instanceof HttpDataSource.InvalidResponseCodeException ? ((HttpDataSource.InvalidResponseCodeException) t).responseCode : 0;
            if (st != 0 && st != 429 && st < 500) return false;
        }
        Log.w(TAG, "player: " + e.getErrorCodeName() + " while seeking: the seek is tried once more");
        retrySeekOnce(player, player.getCurrentPosition(), false);
        return true;
    }
    static void keepOn(boolean on) {
        MainActivity a = MainActivity.self; if (a == null) return;
        if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    // ---- commands from C ----
    public static void load(String url, double startSec, int id) {
        ui.post(() -> {
            loadId = id; startRejected = false;
            String lu0 = url.toLowerCase();
            boolean preview = lu0.contains("imdb-video.") || lu0.contains("media-imdb.com");
            endSeek();
            if (player != null && playerPreview != preview) { player.release(); player = null; } // (the other buffer size)
            if (player == null) player = make(preview);
            everReady = firstFrame = seeking = hasError = audioOff = seekRetried = false; vw = vh = 0; fps = 0; textSel = -1;
            clip.setVisibility(View.INVISIBLE); subs.setCues(new ArrayList<>());
            synchronized (SbPlayer.class) { err = ""; hdr = ""; audioList = ""; textList = ""; flags |= 7; }
            audioMap.clear(); textMap.clear();
            MediaItem.Builder mb = new MediaItem.Builder().setUri(Uri.parse(url));
            String lu = url.toLowerCase();
            if (lu.contains(".m3u8") || lu.contains("/hls/") || lu.contains("format=m3u8")) mb.setMimeType(MimeTypes.APPLICATION_M3U8);
            else if (lu.contains(".mpd")) mb.setMimeType(MimeTypes.APPLICATION_MPD);
            player.setTrackSelectionParameters(player.getTrackSelectionParameters().buildUpon().clearOverrides()
                .setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).setTrackTypeDisabled(C.TRACK_TYPE_AUDIO, false).build());
            // the place the film is resumed at goes in with the media item: the first request already asks for it (progressive: a
            // range, HLS / DASH: the segment there), so the picture comes up at the place and nothing is seeked afterwards
            startMs = startSec > 0 && startSec <= 7 * 86400.0 ? (long) (startSec * 1000) : 0;
            player.setMediaItem(mb.build(), startMs > 0 ? startMs : C.TIME_UNSET);
            // a fade left from the last video (a preview's sound coming up or going, frozen while the app was away) must
            // not carry on over this one: it held a film silent for seconds
            if (volAnim != null) { volAnim.cancel(); volAnim = null; }
            player.setVolume(1f);
            player.setPlaybackParameters(new androidx.media3.common.PlaybackParameters(rate));   // the speed chosen for this film (another source keeps it)
            player.prepare(); player.setPlayWhenReady(true);
            refresh();
        });
    }
    public static void unload() { ui.post(() -> { endSeek(); if (volAnim != null) { volAnim.cancel(); volAnim = null; } if (player != null) { player.stop(); player.clearMediaItems(); } clip.setVisibility(View.INVISIBLE); subs.setCues(new ArrayList<>()); keepOn(false); everReady = firstFrame = false; refresh(); }); }
    static volatile float rate = 1;   // the app sets 1 when a film opens or closes
    public static void setRate(final float r) { rate = r; ui.post(() -> { if (player != null) player.setPlaybackParameters(new androidx.media3.common.PlaybackParameters(r)); }); }
    public static void play() { ui.post(() -> { if (player != null) player.play(); }); }
    public static void pause() { ui.post(() -> { if (player != null) player.pause(); }); }
    public static void seek(double sec, boolean userInitiated) { ui.post(() -> { if (player != null) {
        if (userInitiated) startMs = 0;
        endSeek();
        int seq = ++seekSeq; seekTargetMs = (long) (sec * 1000); seekAt = android.os.SystemClock.uptimeMillis(); watching = true;
        xlog("seek#" + seq + " to " + sec(seekTargetMs) + " from " + where(player));
        AtomicInteger baseline = new AtomicInteger(-1);
        seeking = true; seekRetried = false; player.seekTo(seekTargetMs);
        player.createMessage((type, payload) -> baseline.set(frames.get())).send();
        seekCheck(seq, 1500, baseline); seekCheck(seq, 5000, baseline);
        monitorSeek = userInitiated && !playerPreview;
        if (monitorSeek) seekWatchdog(seq, baseline, true);
        refresh(); } }); }
    public static void setVolume(int pct, int easeMs) {
        ui.post(() -> {
            if (player == null) return; if (volAnim != null) volAnim.cancel();
            float to = Math.max(0, Math.min(100, pct)) / 100f;
            if (easeMs <= 0) { player.setVolume(to); return; }
            volAnim = ValueAnimator.ofFloat(player.getVolume(), to); volAnim.setDuration(easeMs);
            volAnim.addUpdateListener(a -> { if (player != null) player.setVolume((float) a.getAnimatedValue()); }); volAnim.start();
        });
    }
    public static void setWindow(float x, float y, float w, float h) { ui.post(() -> { win = new float[] { x, y, w, h }; crop = null; place(); }); }
    public static boolean setCrop(float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh) {
        ui.post(() -> { crop = new float[] { sx, sy, sw, sh, dx, dy, dw, dh }; place(); }); return true; }
    public static void selectAudio(int idx) { ui.post(() -> { audioOff = false; select(C.TRACK_TYPE_AUDIO, audioMap, idx); }); }   // another track chosen: tried again
    public static void selectText(int idx) { ui.post(() -> { textSel = idx; if (idx < 0) { if (player != null) player.setTrackSelectionParameters(player.getTrackSelectionParameters().buildUpon().setTrackTypeDisabled(C.TRACK_TYPE_TEXT, true).build()); subs.setCues(new ArrayList<>()); } else select(C.TRACK_TYPE_TEXT, textMap, idx); }); }
    public static String tracks(int kind) { synchronized (SbPlayer.class) { return kind == 0 ? audioList : textList; } }
    public static String error() { synchronized (SbPlayer.class) { return err; } }
    public static String hdr() { synchronized (SbPlayer.class) { return hdr; } }
    public static int poll(double[] out) { synchronized (SbPlayer.class) { System.arraycopy(snap, 0, out, 0, snap.length); int f = flags; flags = 0; return f; } }

    // a start place past the end of what was loaded (another file's saved place) is no place in this one: the start.
    // Pending until the length is known (it can come after the first ready); decided at the latest when the end is reached
    static void checkStart() {
        if (startMs <= 0 || player == null) return;
        long d = player.getDuration();
        if (d == C.TIME_UNSET && player.getPlaybackState() != Player.STATE_ENDED) return;
        long at = startMs; startMs = 0;
        if (d == C.TIME_UNSET || at >= d) { Log.w(TAG, "player: start place " + at + " ms is past the end: from the start"); startRejected = true; player.seekTo(0); }
    }

    static void select(int type, List<int[]> map, int idx) {
        if (player == null || idx < 0 || idx >= map.size()) return;
        int[] gt = map.get(idx); Tracks t = player.getCurrentTracks(); int gi = 0;
        for (Tracks.Group g : t.getGroups()) { if (g.getType() != type) continue;
            if (gi++ == gt[0]) { player.setTrackSelectionParameters(player.getTrackSelectionParameters().buildUpon()
                    .setTrackTypeDisabled(type, false).setOverrideForType(new TrackSelectionOverride(g.getMediaTrackGroup(), gt[1])).build()); return; } }
    }

    // ---- the snapshot ----
    static final Runnable tick = new Runnable() { @Override public void run() { refresh(); ui.postDelayed(this, 50); } };
    static void refresh() {
        double st = 0, t = 0, dur = 0, buf = 0; boolean media = false; double audioBad = 0, audioCur = -1;
        if (player != null) {
            int s = player.getPlaybackState(); media = s != Player.STATE_IDLE;
            if (hasError) st = 6;
            else if (s == Player.STATE_IDLE) st = 0;
            else if (s == Player.STATE_BUFFERING) st = everReady ? 4 : 1;
            else if (s == Player.STATE_READY) st = player.getPlayWhenReady() ? 2 : 3;
            else if (s == Player.STATE_ENDED) st = 5;
            t = Math.max(0, player.getCurrentPosition() / 1000.0);
            long d = player.getDuration(); dur = d == C.TIME_UNSET || d <= 0 ? 0 : d / 1000.0;
            buf = player.getBufferedPosition() / 1000.0;
            int ai = 0; boolean anyAudio = false, audioOn = false, audioOk = true;
            for (Tracks.Group g : player.getCurrentTracks().getGroups()) {
                if (g.getType() != C.TRACK_TYPE_AUDIO) continue;
                for (int i = 0; i < g.length; i++) { anyAudio = true;
                    if (g.isTrackSelected(i)) { audioCur = ai; audioOn = true; audioOk = g.isTrackSupported(i); } ai++; } }
            if ((everReady && anyAudio && (!audioOn || !audioOk)) || audioOff) audioBad = 1;
        }
        synchronized (SbPlayer.class) {
            snap[0] = st; snap[1] = t; snap[2] = dur; snap[3] = buf; snap[4] = vw; snap[5] = vh; snap[6] = fps;
            snap[7] = firstFrame ? 1 : 0; snap[8] = media ? 1 : 0; snap[9] = seeking ? 1 : 0; snap[10] = audioBad; snap[11] = audioCur; snap[12] = loadId; snap[13] = startRejected ? 1 : 0;
        }
    }
    static String codec(String mime) {
        if (mime == null) return "";
        switch (mime) {
            case MimeTypes.AUDIO_AC3: return "ac3"; case MimeTypes.AUDIO_E_AC3: case MimeTypes.AUDIO_E_AC3_JOC: return "eac3";
            case MimeTypes.AUDIO_DTS: case MimeTypes.AUDIO_DTS_HD: case MimeTypes.AUDIO_DTS_EXPRESS: case MimeTypes.AUDIO_DTS_X: return "dts";
            case MimeTypes.AUDIO_TRUEHD: return "truehd"; case MimeTypes.AUDIO_AAC: return "aac"; case MimeTypes.AUDIO_OPUS: return "opus";
            case MimeTypes.AUDIO_FLAC: return "flac"; case MimeTypes.AUDIO_MPEG: return "mp3"; case MimeTypes.AUDIO_VORBIS: return "vorbis";
            case MimeTypes.TEXT_SSA: return "ass"; case MimeTypes.APPLICATION_SUBRIP: return "srt"; case MimeTypes.TEXT_VTT: return "webvtt";
            case MimeTypes.APPLICATION_PGS: return "pgs"; case MimeTypes.APPLICATION_VOBSUB: return "vobsub";
            default: int k = mime.indexOf('/'); return k >= 0 ? mime.substring(k + 1) : mime;
        }
    }
    static String clean(String s) { return s == null ? "" : s.replace('\t', ' ').replace('\n', ' '); }
    static void tracksChanged(Tracks t) {
        StringBuilder a = new StringBuilder(), x = new StringBuilder(); audioMap.clear(); textMap.clear();
        int ga = 0, gx = 0; String h = "";
        for (Tracks.Group g : t.getGroups()) {
            TrackGroup mg = g.getMediaTrackGroup();
            if (g.getType() == C.TRACK_TYPE_VIDEO) {
                for (int i = 0; i < g.length; i++) if (g.isTrackSelected(i)) { Format f = g.getTrackFormat(i);
                    if (f.frameRate > 0) fps = f.frameRate;
                    ColorInfo ci = f.colorInfo;
                    if (MimeTypes.VIDEO_DOLBY_VISION.equals(f.sampleMimeType)) h = "DolbyVision";
                    else if (ci != null && ci.colorTransfer == C.COLOR_TRANSFER_ST2084) h = "HDR10";
                    else if (ci != null && ci.colorTransfer == C.COLOR_TRANSFER_HLG) h = "HLG";
                    else h = "none"; }
            } else if (g.getType() == C.TRACK_TYPE_AUDIO || g.getType() == C.TRACK_TYPE_TEXT) {
                boolean au = g.getType() == C.TRACK_TYPE_AUDIO; List<int[]> map = au ? audioMap : textMap; StringBuilder sb = au ? a : x;
                for (int i = 0; i < g.length; i++) { Format f = g.getTrackFormat(i);
                    int idx = map.size(); map.add(new int[] { au ? ga : gx, i });
                    String name = f.label != null ? f.label : f.language != null ? f.language : "";
                    sb.append(idx).append('\t').append(clean(f.language)).append('\t').append(clean(name)).append('\t').append(clean(codec(f.sampleMimeType)))
                      .append('\t').append((f.selectionFlags & C.SELECTION_FLAG_FORCED) != 0 ? 1 : 0).append('\t').append(Math.max(0, f.channelCount)).append('\n'); }
                if (au) ga++; else gx++;
            }
        }
        synchronized (SbPlayer.class) { audioList = a.toString(); textList = x.toString(); flags |= 1; if (!h.equals(hdr)) { hdr = h; flags |= 4; } }
        refresh();
    }

    /* the clip at the window (or the crop's destination); the picture inside it fitted to its shape, or scaled so
       the crop's source part fills the destination */
    static void place() {
        if (clip == null || box == null) return;
        int W = box.getWidth(), H = box.getHeight(); if (W <= 0 || H <= 0) return;
        // the box's own child area is the 16:9 rectangle: use the holder's size
        View holder = (View) clip.getParent(); if (holder != null && holder.getWidth() > 0) { W = holder.getWidth(); H = holder.getHeight(); }
        int cx, cy, cw, ch, sx, sy, sw, sh;
        if (crop != null && vw > 0 && vh > 0) {
            cx = Math.round(crop[4] * W); cy = Math.round(crop[5] * H); cw = Math.round(crop[6] * W); ch = Math.round(crop[7] * H);
            sw = Math.round(cw / crop[2]); sh = Math.round(ch / crop[3]); sx = -Math.round(crop[0] * sw); sy = -Math.round(crop[1] * sh);
        } else {
            cx = Math.round(win[0] * W); cy = Math.round(win[1] * H); cw = Math.round(win[2] * W); ch = Math.round(win[3] * H);
            sw = cw; sh = ch; sx = 0; sy = 0;
            if (vw > 0 && vh > 0 && cw > 0 && ch > 0) { double ar = (double) vw / vh;
                if ((double) cw / ch > ar) { sw = (int) Math.round(ch * ar); sx = (cw - sw) / 2; } else { sh = (int) Math.round(cw / ar); sy = (ch - sh) / 2; } }
        }
        FrameLayout.LayoutParams lc = (FrameLayout.LayoutParams) clip.getLayoutParams();
        if (lc.leftMargin != cx || lc.topMargin != cy || lc.width != cw || lc.height != ch) { lc.leftMargin = cx; lc.topMargin = cy; lc.width = Math.max(1, cw); lc.height = Math.max(1, ch); clip.setLayoutParams(lc); }
        FrameLayout.LayoutParams ls = (FrameLayout.LayoutParams) surface.getLayoutParams();
        if (ls.leftMargin != sx || ls.topMargin != sy || ls.width != sw || ls.height != sh) { ls.leftMargin = sx; ls.topMargin = sy; ls.width = Math.max(1, sw); ls.height = Math.max(1, sh); surface.setLayoutParams(ls); }
    }
}
