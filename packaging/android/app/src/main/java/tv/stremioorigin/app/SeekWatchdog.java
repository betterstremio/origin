package tv.stremioorigin.app;

import android.os.Handler;
import android.os.SystemClock;

import androidx.media3.common.Player;
import androidx.media3.exoplayer.ExoPlayer;

import java.util.concurrent.atomic.AtomicInteger;

/**
 * Watches a user seek for a frozen picture: samples the seek's buffering and frames, and when nothing moves it reopens the
 * item once, then fails with a timeout. Main thread only. SbPlayer owns the player and the error state and is reached through
 * {@link Host}; everything about the seek in flight (its number, target, retry, pending checks) lives here.
 */
@androidx.annotation.OptIn(markerClass = androidx.media3.common.util.UnstableApi.class)
final class SeekWatchdog {
    /** What the watchdog needs from SbPlayer. */
    interface Host {
        ExoPlayer player();
        boolean seeking();
        void setSeeking(boolean v);
        boolean hasError();
        void fail(String message);   // sets the error the C side reads (before stop(): its IDLE callback must already see it)
        void refresh();
        void log(String line);
        String where(ExoPlayer p);
        String sec(long ms);
    }

    private static final long HTTP_READ_TIMEOUT_MS = SbPlayer.HTTP_READ_TIMEOUT_MS;
    static final long SEEK_QUIET_MS = 10000;

    private final Host host;
    private final Handler ui;
    private final AtomicInteger frames;   // video frames handed to the screen (counted on the playback thread)
    private final Object token = new Object();

    int seq; long targetMs, at; boolean watching;   // the seek being watched, where it was aimed, when
    boolean monitor;                                // the seek in flight is watched for a stall (a user seek, not a preview)
    boolean retried;                                // the seek in flight already had its one second try after a network error

    SeekWatchdog(Host host, Handler ui, AtomicInteger frames) { this.host = host; this.ui = ui; this.frames = frames; }

    boolean afterSeek() { return watching && SystemClock.uptimeMillis() - at < 15000; }

    void end() {
        watching = monitor = false;
        ui.removeCallbacksAndMessages(token);
    }

    // a new seek to targetMs: returns its number
    int begin(long targetMs) {
        seq++; this.targetMs = targetMs; at = SystemClock.uptimeMillis(); watching = true;
        return seq;
    }

    // 1.5 s and 5 s after a seek: how far the position is from the target and how many frames the renderer released since the seek reached the playback thread (a frozen picture is one with none)
    void check(int seq, long after, AtomicInteger baseline) {
        ui.postAtTime(() -> {
            ExoPlayer player = host.player();
            if (player == null || !afterSeek() || seq != this.seq) return;
            int start = baseline.get();
            String attempts = start < 0 ? "pending" : Integer.toString(frames.get() - start);
            host.log("seek#" + seq + " +" + (after / 1000.0) + "s targetOffsetMs=" + (player.getCurrentPosition() - targetMs) + " releaseAttempts=" + attempts + " " + host.where(player));
        }, token, at + after);
    }

    boolean canProbe(ExoPlayer p, int seq) {
        // a TV keeps playing behind Home (no surface, no frames): that is not a frozen picture
        return p != null && p == host.player() && watching && seq == this.seq && !host.hasError() && p.getPlayWhenReady() && MainActivity.resumed
            && p.getPlaybackSuppressionReason() == Player.PLAYBACK_SUPPRESSION_REASON_NONE;
    }

    // Sample the seek's own buffering and frames. Once it reaches READY, a later rebuffer does not count.
    // Timeline: a sample at 5 s, a check SEEK_QUIET_MS later (10 s), +20 s more if the load is still running, then the item
    // is reopened once; the same again with a whole HTTP read timeout (30 s) for the check, so a dead stream shows an error
    // after about 70 s at most.
    void start(int seq, AtomicInteger baseline, boolean mayRetry) {
        ui.postAtTime(() -> {
            ExoPlayer p = host.player();
            if (!canProbe(p, seq)) return;
            long buffered = p.getBufferedPosition(), duration = p.getTotalBufferedDuration();
            probe(p, seq, baseline, mayRetry, buffered, duration, mayRetry ? SEEK_QUIET_MS : HTTP_READ_TIMEOUT_MS);
        }, token, SystemClock.uptimeMillis() + 5000);
    }

    private void probe(ExoPlayer p, int seq, AtomicInteger baseline, boolean mayRetry, long buffered,
                       long duration, long waitMs) {
        ui.postAtTime(() -> {
            if (!canProbe(p, seq)) return;
            int start = baseline.get();
            if (start < 0 || frames.get() != start) return;
            int state = p.getPlaybackState();
            boolean stuckBuffering = host.seeking() && state == Player.STATE_BUFFERING
                && p.getBufferedPosition() <= buffered && p.getTotalBufferedDuration() <= duration;
            boolean stoppedVideo = state == Player.STATE_READY && p.getVideoFormat() != null;
            if (!stuckBuffering && !stoppedVideo) return;
            if (stuckBuffering && p.isLoading() && waitMs == SEEK_QUIET_MS) {
                probe(p, seq, baseline, mayRetry, buffered, duration, HTTP_READ_TIMEOUT_MS - SEEK_QUIET_MS);
                return;
            }
            if (mayRetry) {
                host.log("seek#" + seq + " stalled: reopening at " + host.sec(targetMs));
                retryOnce(p, targetMs, true);
                return;
            } else {
                host.log("seek#" + seq + " stalled after retry " + host.where(p));
                end();
                host.setSeeking(false);
                host.fail("ERROR_CODE_TIMEOUT");   // before stop(): its IDLE callback refreshes, and must already see the error
                p.stop();
            }
            host.refresh();
        }, token, SystemClock.uptimeMillis() + waitMs);
    }

    // the seek's one second try; reopen = stop() first, so a load that is stuck is dropped and not just asked again
    void retryOnce(ExoPlayer p, long posMs, boolean reopen) {
        retried = true;
        host.setSeeking(true);
        if (reopen) p.stop();
        p.seekTo(posMs);
        p.prepare();
        watchRetry(p);
        host.refresh();
    }

    private void watchRetry(ExoPlayer p) {
        if (!monitor) return;
        ui.removeCallbacksAndMessages(token);
        AtomicInteger baseline = new AtomicInteger(-1);
        p.createMessage((type, payload) -> baseline.set(frames.get())).send();
        start(seq, baseline, false);
    }
}
