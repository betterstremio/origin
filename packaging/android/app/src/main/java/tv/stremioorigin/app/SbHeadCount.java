package tv.stremioorigin.app;

// The frame count of a passthrough AudioTrack, kept sane (see SbPassthroughTrack): the first count read is the baseline (a new track
// starts at zero, a higher first count is the sound output's last one), and a count that goes back continues from the last one
// reported. A count that behaves is passed on unchanged. No Android classes here: it is tried on its own.
final class SbHeadCount {
    private static final long WRAP = 1L << 32, HALF = 1L << 31;
    private boolean based;
    private long baseline, offset, last;
    private String note;

    // raw: the unsigned 32-bit count the track reported; the result never goes back
    long update(long raw) {
        if (!based) {
            based = true; baseline = raw;
            if (raw != 0) note = "starts at " + raw + " frames (the sound output's last count): counted from there";
        }
        long cur = raw - baseline + offset;
        if (cur < last) {
            if (last - cur < HALF) {   // went back: a reset, or the count of another track, not a wrap
                note = "went back from " + last + " to " + cur + " frames: continued from " + last;
                offset += last - cur; cur = last;
            } else { offset += WRAP; cur = raw - baseline + offset; }   // a real 32-bit wrap
        }
        last = cur;
        return cur;
    }

    // a timestamp's frame position, in the same terms as update()
    long shift(long frames) { return Math.max(0, frames - baseline + offset); }

    // what happened since the last call worth a log line, once
    String takeNote() { String n = note; note = null; return n; }
}
