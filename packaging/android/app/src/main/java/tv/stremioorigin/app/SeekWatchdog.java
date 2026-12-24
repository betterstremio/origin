package tv.stremioorigin.app;

import android.os.Handler;
import android.os.SystemClock;

import androidx.media3.common.Player;
import androidx.media3.exoplayer.ExoPlayer;

import java.util.concurrent.atomic.AtomicInteger;

/**
 * Watches a user seek for a frozen picture or a stopped clock: samples the seek's buffering, frames and position, and when nothing moves it reopens the
 * item once, then fails with a timeout. Main thread only. SbPlayer owns the player and the error state (its package-private statics are used
 * directly); everything about the seek in flight (its number, target, retry, pending checks) lives here.
 */
@androidx.annotation.OptIn(markerClass = androidx.media3.common.util.UnstableApi.class)
final class SeekWatchdog {
    private static final long HTTP_READ_TIMEOUT_MS = SbPlayer.HTTP_READ_TIMEOUT_MS;
    static final long SEEK_QUIET_MS = 10000;
    static final long FROZEN_MS = 3000;

    private final Handler ui = SbPlayer.ui;
    private final AtomicInteger frames = SbPlayer.frames;   // video frames handed to the screen (counted on the playback thread)
    private final Object token = new Object();

    int seq; long targetMs, at; boolean watching;   // the seek being watched, where it was aimed, when
    boolean monitor;                                // the seek in flight is watched for a stall (a user seek, not a preview)
    boolean retried;                                // the seek in flight already had its one second try after a network error
    boolean hardSeeks;                              // this film's seeks reopen the item: a plain one stopped the clock (set back by load)

    boolean afterSeek() { return watching && SystemClock.uptimeMillis() - at < 15000; }

    void end() {
        watching = monitor = retried = false;
        ui.removeCallbacksAndMessages(token);
    }

    // a new seek to targetMs, watched for a stall when monitor: returns its number
    int begin(long targetMs, boolean monitor) {
        seq++; this.targetMs = targetMs; at = SystemClock.uptimeMillis(); watching = true;
        this.monitor = monitor; retried = false;
        return seq;
    }

    // 1.5 s and 5 s after a seek: how far the position is from the target and how many frames the renderer released since the seek reached the playback thread (a frozen picture is one with none)
    void check(int seq, long after, AtomicInteger baseline) {
        ui.postAtTime(() -> {
            ExoPlayer player = SbPlayer.player;
            if (player == null || !afterSeek() || seq != this.seq) return;
            int start = baseline.get();
            String attempts = start < 0 ? "pending" : Integer.toString(frames.get() - start);
            SbPlayer.xlog("seek#" + seq + " +" + (after / 1000.0) + "s targetOffsetMs=" + (player.getCurrentPosition() - targetMs) + " releaseAttempts=" + attempts + " " + SbPlayer.where(player) + " " + SbPlayer.mem());
        }, token, at + after);
    }

    boolean canProbe(ExoPlayer p, int seq) {
        // a TV keeps playing behind Home (no surface, no frames): that is not a frozen picture
        return p != null && p == SbPlayer.player && watching && seq == this.seq && !SbPlayer.hasError && p.getPlayWhenReady() && MainActivity.resumed
            && p.getPlaybackSuppressionReason() == Player.PLAYBACK_SUPPRESSION_REASON_NONE;
    }

    // Sample the seek's own buffering and frames. Once it reaches READY, a later rebuffer does not count.
    // Timeline: a sample at 5 s, a check SEEK_QUIET_MS later (10 s), +20 s more if the load is still running, then the item
    // is reopened once; the same again with a whole HTTP read timeout (30 s) for the check, so a dead stream shows an error
    // after about 70 s at most.
    void start(int seq, AtomicInteger baseline, boolean mayRetry) {
        ui.postAtTime(() -> {
            ExoPlayer p = SbPlayer.player;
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
            boolean stuckBuffering = SbPlayer.seeking && state == Player.STATE_BUFFERING
                && p.getBufferedPosition() <= buffered && p.getTotalBufferedDuration() <= duration;
            boolean stoppedVideo = state == Player.STATE_READY && p.getVideoFormat() != null;
            if (!stuckBuffering && !stoppedVideo) return;
            if (stuckBuffering && p.isLoading() && waitMs == SEEK_QUIET_MS) {
                probe(p, seq, baseline, mayRetry, buffered, duration, HTTP_READ_TIMEOUT_MS - SEEK_QUIET_MS);
                return;
            }
            if (mayRetry) {
                SbPlayer.xlog("seek#" + seq + " stalled: reopening at " + SbPlayer.sec(targetMs));
                retryOnce(p, targetMs, true);
                return;
            }
            SbPlayer.xlog("seek#" + seq + " stalled after retry " + SbPlayer.where(p));
            end();
            SbPlayer.seeking = false;
            SbPlayer.fail("ERROR_CODE_TIMEOUT");   // before stop(): its IDLE callback refreshes, and must already see the error
            p.stop();
        }, token, SystemClock.uptimeMillis() + waitMs);
    }

    // the seek's one second try; reopen = stop() first, so a load that is stuck is dropped and not just asked again
    void retryOnce(ExoPlayer p, long posMs, boolean reopen) {
        retried = true;
        SbPlayer.seeking = true;
        if (reopen) p.stop();
        p.seekTo(posMs);
        p.prepare();
        watchRetry(p);
        SbPlayer.refresh();
    }

    private void watchRetry(ExoPlayer p) {
        if (!monitor) return;
        at = SystemClock.uptimeMillis();   // (the retry gets a whole watch of its own)
        ui.removeCallbacksAndMessages(token);
        AtomicInteger baseline = new AtomicInteger(-1);
        p.createMessage((type, payload) -> baseline.set(frames.get())).send();
        start(seq, baseline, false);
        watchClock(seq);
    }

    // The clock stopped: READY and playing, yet neither the position nor the frames moved for FROZEN_MS. On a TCL TV the
    // sound output takes its first buffer after a seek and then no more, and the picture waits on the sound's clock (#43).
    // The item is reopened once (new decoders and sound output), and the film's later seeks reopen it straight away. A sound
    // passed to that TV as it is (passthrough) froze again after the reopen (#373): then it is decoded here from now on, and
    // the reopen plays. Sampled every half second until the seek's watch ends.
    void watchClock(int seq) { clockTick(seq, -1, -1, SystemClock.uptimeMillis()); }

    private void clockTick(int seq, long pos, int n, long since) {
        ui.postAtTime(() -> {
            ExoPlayer p = SbPlayer.player;
            if (p == null || !afterSeek() || seq != this.seq) return;
            long now = SystemClock.uptimeMillis(), at = p.getCurrentPosition();
            int f = frames.get();
            if (!canProbe(p, seq) || p.getPlaybackState() != Player.STATE_READY) { clockTick(seq, -1, -1, now); return; }
            if (at != pos || f != n) { clockTick(seq, at, f, now); return; }
            if (now - since < FROZEN_MS) { clockTick(seq, pos, n, since); return; }
            // (with the sound passed to the TV as it is, a reopen froze the same way: it is decoded from now on, and the
            // seek gets its reopen even after a retry, once, as the switch is made once)
            boolean dropped = SbPlayer.dropPassthrough(p, "seek#" + seq, targetMs);
            if (!retried || dropped) {
                SbPlayer.xlog("seek#" + seq + " clock stopped at " + SbPlayer.sec(at) + ": reopening at " + SbPlayer.sec(targetMs));
                if (!dropped) hardSeeks = true;
                retryOnce(p, targetMs, true);
                return;
            }
            SbPlayer.xlog("seek#" + seq + " clock stopped after retry " + SbPlayer.where(p));
            end();
            SbPlayer.seeking = false;
            SbPlayer.fail("ERROR_CODE_TIMEOUT");
            p.stop();
        }, token, SystemClock.uptimeMillis() + 500);
    }
}
