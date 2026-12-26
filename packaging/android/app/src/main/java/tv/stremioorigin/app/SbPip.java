package tv.stremioorigin.app;

import android.app.AppOpsManager;
import android.app.PendingIntent;
import android.app.PictureInPictureParams;
import android.app.RemoteAction;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.util.Log;
import android.util.Rational;

import java.util.ArrayList;

import org.libsdl.app.SDLActivity;

/* A phone's or a tablet's Picture in Picture (Android 8+): leaving the app while a film plays puts it in the system's small
   window, where it goes on. The activity is only paused there, not stopped, so SDL's thread, the player and the app's own
   loop run as in front: the place is saved, the next episode starts, a failed source is replaced. The layout is not made
   again for the small window: SDL's surface keeps its size, and Box draws everything at the scale at which the part of
   the screen the film takes (view) fills the window. So nothing of the app but the film and its subtitles shows (player.c
   draws no more than that), and coming back finds the player as it was. The C side says what the film allows (state);
   everything else here runs on the main thread. */
final class SbPip {
    private SbPip() {}
    static final int AUTO = 1, PLAYS = 2, SEEKS = 4, FILM = 8;   // plat.h PLAT_PIP_*
    static native void nativeOn(boolean on);

    static volatile boolean on;                            // in the small window (uiSafeArea asks on the app's thread)
    static int flags;                                      // the last state
    static String[] words = { "Play", "Pause", "", "" };   // the buttons' names, in the app's language
    static final RectF view = new RectF(0, 0, 1, 1);       // the film on the full screen, as fractions of the box

    static boolean has() {
        return MainActivity.touch && Build.VERSION.SDK_INT >= 26 && SbPlayer.ctx != null
            && SbPlayer.ctx.getPackageManager().hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE);
    }
    /* the phone's own switch for this app too (Settings > Apps > Special access > Picture-in-picture). Any thread */
    @SuppressWarnings("deprecation")
    public static boolean allowed() {
        if (!has()) return false;
        Context c = SbPlayer.ctx;
        AppOpsManager ops = (AppOpsManager) c.getSystemService(Context.APP_OPS_SERVICE);
        return ops == null || ops.checkOpNoThrow(AppOpsManager.OPSTR_PICTURE_IN_PICTURE, android.os.Process.myUid(), c.getPackageName()) == AppOpsManager.MODE_ALLOWED;
    }

    // ---- from the C side (bridge_android.c) ----
    public static void state(int f, String w) {
        SbPlayer.ui.post(() -> {
            flags = f;
            String[] s = w.split("\n", -1); if (s.length == 4) words = s;
            film(); update();
        });
    }
    public static void enter() { SbPlayer.ui.post(SbPip::go); }
    public static void close() { SbPlayer.ui.post(() -> { MainActivity a = MainActivity.self; if (on && a != null) a.moveTaskToBack(true); }); }

    static void go() {
        MainActivity a = MainActivity.self;
        if (a == null || on || !has()) return;
        film();
        try { a.enterPictureInPictureMode(params()); }
        catch (RuntimeException e) { Log.w(MainActivity.TAG, "picture in picture: " + e); }   // (refused: the film pauses as without it)
    }

    // ---- from MainActivity ----
    /* Home, or another app opened over this one: before Android 12 the app asks for the window itself (after, the system does: setAutoEnterEnabled) */
    static void leaving() { if (Build.VERSION.SDK_INT >= 26 && Build.VERSION.SDK_INT < 31 && (flags & AUTO) != 0) go(); }
    /* asked in onPause: the system says so by then, before onPictureInPictureModeChanged */
    static boolean entering() { return Build.VERSION.SDK_INT >= 26 && MainActivity.self.isInPictureInPictureMode(); }
    static void changed(boolean now) {
        if (now == on) return;
        on = now;
        try { nativeOn(now); } catch (UnsatisfiedLinkError e) { /* the native library is not loaded */ }
        SbPlayer.xlog("picture in picture " + (now ? "on" : "off"));
        MainActivity.keepSurface(now);
        if (MainActivity.box != null) MainActivity.box.requestLayout();
    }

    /* the film's part of the box: the player's window, or the part of the screen a filled or zoomed picture takes. Kept
       while the next episode loads: the small window must not change its shape for the loading screen */
    static void film() {
        if ((flags & FILM) == 0 || SbPlayer.vw <= 0) return;
        float[] c = SbPlayer.crop, w = SbPlayer.win;
        RectF v = c != null ? new RectF(c[4], c[5], c[4] + c[6], c[5] + c[7]) : new RectF(w[0], w[1], w[0] + w[2], w[1] + w[3]);
        if (v.width() <= 0 || v.height() <= 0 || v.equals(view)) return;
        view.set(v);
        if (on && MainActivity.box != null) MainActivity.box.requestLayout();
    }
    static void moved() { film(); update(); }   // (SbPlayer.place: the film's size or place changed)

    static RemoteAction action(int kind, int icon, String name) {
        Context c = SbPlayer.ctx;
        Intent i = new Intent(c, Buttons.class).putExtra("kind", kind);
        PendingIntent p = PendingIntent.getBroadcast(c, kind, i, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        return new RemoteAction(Icon.createWithResource(c, icon), name, name, p);
    }
    static PictureInPictureParams params() {
        PictureInPictureParams.Builder b = new PictureInPictureParams.Builder();
        MainActivity.Box x = MainActivity.box;
        if (x != null && x.fullW > 0 && x.fullH > 0) {
            float w = view.width() * x.fullW, h = view.height() * x.fullH, r = w / h;
            b.setAspectRatio(r > 2.39f ? new Rational(239, 100) : r < 1 / 2.39f ? new Rational(100, 239) : new Rational(Math.round(w), Math.round(h)));   // (the system takes no other shapes)
            if (!on) b.setSourceRectHint(new Rect(Math.round(view.left * x.fullW), Math.round(view.top * x.fullH), Math.round(view.right * x.fullW), Math.round(view.bottom * x.fullH)));
        }
        boolean plays = (flags & PLAYS) != 0, seeks = (flags & SEEKS) != 0;
        ArrayList<RemoteAction> l = new ArrayList<>();
        if (seeks) l.add(action(SbSession.SKIP_BACK, android.R.drawable.ic_media_rew, words[2]));
        l.add(action(plays ? SbSession.PAUSE : SbSession.PLAY, plays ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play, words[plays ? 1 : 0]));
        if (seeks) l.add(action(SbSession.SKIP_FWD, android.R.drawable.ic_media_ff, words[3]));
        b.setActions(l);
        if (Build.VERSION.SDK_INT >= 31) b.setAutoEnterEnabled((flags & AUTO) != 0);
        return b.build();
    }
    static boolean told;   // the system has been given something (nothing to take back before)
    static void update() {
        MainActivity a = MainActivity.self;
        if (a == null || !has() || (!told && flags == 0)) return;
        told = true;
        try { a.setPictureInPictureParams(params()); }
        catch (RuntimeException e) { Log.w(MainActivity.TAG, "picture in picture: " + e); }
    }

    /* the window's buttons: the media session's commands, run by the same queue on the C side */
    public static final class Buttons extends BroadcastReceiver {
        @Override public void onReceive(Context c, Intent i) {
            int k = i.getIntExtra("kind", -1);
            if (on && (k == SbSession.PLAY || k == SbSession.PAUSE || k == SbSession.SKIP_BACK || k == SbSession.SKIP_FWD)) SbSession.command(k, 0);
        }
    }
}
