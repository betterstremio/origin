package tv.stremioorigin.app;

import android.content.Context;
import android.media.AudioFormat;
import android.media.AudioTimestamp;
import android.media.AudioTrack;

import androidx.annotation.Nullable;
import androidx.media3.common.AudioAttributes;
import androidx.media3.common.util.Util;
import androidx.media3.exoplayer.audio.AudioSink;
import androidx.media3.exoplayer.audio.DefaultAudioSink;

// Sound handed to the TV as it is (Dolby Digital, Digital Plus: "passthrough") goes through a "direct" AudioTrack. On some TVs
// (a MediaTek sound HAL, #373 and #43) the HAL shares one set of position counters between the tracks of that output, and a
// new track made soon after the last one (a resume start, a seek) reads the previous track's count, or sees it fall back to
// zero. The player takes a count that goes back for a 32-bit wrap (adds 2^32 frames), or counts frames it never played, and
// either the clock stops or the player waits for ever (Media3 issue 3407; fixed in 1.12, not in 1.11).
// This track keeps what the player reads sane: the first count it reads is its baseline (a new track starts at zero), and a
// count that goes back continues from the last one reported. A track that behaves reads the same numbers as before.
// Only passthrough tracks (not decoded sound, not tunnelled, not offloaded) are made here; every other track is Media3's own.
@SuppressWarnings("deprecation")   // AudioTrackProvider is deprecated in 1.11 with no hook of this kind in its place
final class SbPassthroughTrack extends AudioTrack {
    static final DefaultAudioSink.AudioTrackProvider PROVIDER = new DefaultAudioSink.AudioTrackProvider() {
        @Override public AudioTrack getAudioTrack(AudioSink.AudioTrackConfig c, AudioAttributes attrs, int sessionId, @Nullable Context ctx) {
            if (!Util.isEncodingLinearPcm(c.encoding) && !c.tunneling && !c.offload) {
                try {
                    AudioFormat f = Util.getAudioFormat(c.sampleRate, c.channelConfig, c.encoding);
                    return new SbPassthroughTrack(attrs.getPlatformAudioAttributes(), f, c.bufferSize, sessionId);
                } catch (RuntimeException e) {   // not made this way (a device that refuses): Media3's own track, as it would have been
                    SbPlayer.xlog("passthrough track: " + e + ", using the default one");
                }
            }
            return DefaultAudioSink.AudioTrackProvider.DEFAULT.getAudioTrack(c, attrs, sessionId, ctx);
        }
    };

    private static final int MAX_LOGS = 6;   // a track that keeps going back must not fill the log
    private SbHeadCount count = new SbHeadCount();
    private int logs;

    private SbPassthroughTrack(android.media.AudioAttributes a, AudioFormat f, int bufferBytes, int sessionId) {
        super(a, f, bufferBytes, MODE_STREAM, sessionId);
    }

    // the count in frames as the player should see it (monotonic, from the track's own start)
    private synchronized long position() {
        long cur = count.update(0xFFFFFFFFL & super.getPlaybackHeadPosition());
        String n = count.takeNote();
        if (n != null && logs++ < MAX_LOGS) SbPlayer.xlog("passthrough head position " + n);
        return cur;
    }

    @Override public int getPlaybackHeadPosition() { return (int) position(); }

    // a flush starts the track's count again at zero, and so the player's (AudioTrackAudioOutput.flush resets its tracker)
    @Override public void flush() {
        super.flush();
        synchronized (this) { count = new SbHeadCount(); }
    }

    // a timestamp counts frames in the same way as the head position: moved by the same baseline and offset
    @Override public boolean getTimestamp(AudioTimestamp ts) {
        if (!super.getTimestamp(ts)) return false;
        position();
        synchronized (this) { ts.framePosition = count.shift(ts.framePosition); }
        return true;
    }
}
