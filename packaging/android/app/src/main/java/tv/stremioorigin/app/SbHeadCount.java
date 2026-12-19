package tv.stremioorigin.app;

// The frame count of a passthrough AudioTrack, kept sane (see SbPassthroughTrack): the first count read is the baseline (a new track
// starts at zero, a higher first count is the sound output's last one), and a count that goes back continues from the last one
// reported. A count that behaves is passed on unchanged. No Android classes here: it is tried on its own.
final class SbHeadCount {
    // STEP: more frames than a track plays between two reads (93 minutes at 48 kHz); a fall larger than 2^32 - STEP is a wrap
    private static final long WRAP = 1L << 32, STEP = 1L << 28;
    private boolean based;
    private long baseline, offset, last, lastRaw;
    private String note;

    // raw: the unsigned 32-bit count the track reported; the result never goes back
    long update(long raw) {
        if (!based) {
            based = true; baseline = raw;
            if (raw != 0) note = "starts at " + raw + " frames (the sound output's last count): counted from there";
        }
        long cur = raw - baseline + offset;
        if (cur < last) {
            if (raw < lastRaw && raw + WRAP - lastRaw < STEP) { offset += WRAP; cur = raw - baseline + offset; }   // a real 32-bit wrap
            else {   // went back: a reset, or the count of another track (a fall from a count past 2^31 included), not a wrap
                note = "went back from " + last + " to " + cur + " frames: continued from " + last;
                offset += last - cur; cur = last;
            }
        }
        last = cur; lastRaw = raw;
        return cur;
    }

    // a timestamp's frame position, in the same terms as update()
    long shift(long frames) { return Math.max(0, frames - baseline + offset); }

    // what happened since the last call worth a log line, once
    String takeNote() { String n = note; note = null; return n; }
}
