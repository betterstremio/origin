package tv.stremioorigin.app;

import android.content.Context;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

/* TalkBack on a phone or a tablet. The app draws its pages itself, so the system sees one surface and nothing in it.
   core/reader.c keeps the list of what is on the screen (with its own numbers, kept while a page scrolls); here each item
   is a virtual view of SDL's surface. What the person does with one goes back to the app, which does it before its next
   frame. All of it on the UI thread. */
final class SbReader extends AccessibilityNodeProvider implements View.OnHoverListener {
    private static final int BUTTON = 1, ON = 2, HOLD = 4, ADJUST = 8, FIELD = 16; /* READ_* in core/reader.h */
    private static final int TAP = 0, HELD = 1, UP = 2, DOWN = 3, SEEN = 6; /* READ_DO_* */
    private static final int NONE = Integer.MIN_VALUE;
    private static final int UNIT = 10000; /* places come in parts of the surface */
    private static final class Item { int id, flags, x, y, w, h; String label; }

    final View host;
    private final AccessibilityManager am;
    private ArrayList<Item> items = new ArrayList<>();
    private String more = "", position = "";
    private int focused = NONE, hovered = NONE;
    private boolean told;

    SbReader(View host) {
        this.host = host;
        am = (AccessibilityManager) host.getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
        host.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        host.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View v) {
                return items.isEmpty() ? null : SbReader.this; /* (no list, no reader: the surface as it always was) */
            }
        });
        host.setOnHoverListener(this);
    }

    /* the list, a line for each thing: number, flags, place, words; before them the words of a held finger's action and of
       the film's bar. null: the reader went. how: 1 things moved or read otherwise, 2 some came or went, 3 another page */
    void set(byte[] b, int how) {
        ArrayList<Item> l = new ArrayList<>();
        if (b != null) {
            String[] line = new String(b, StandardCharsets.UTF_8).split("\n");
            for (int i = 0; i < line.length; i++) {
                if (i == 0) { more = line[0]; continue; }
                if (i == 1) { position = line[1]; continue; }
                String[] f = line[i].split(" ", 7);
                if (f.length < 7) continue;
                try {
                    Item t = new Item();
                    t.id = Integer.parseInt(f[0]); t.flags = Integer.parseInt(f[1]);
                    t.x = Integer.parseInt(f[2]); t.y = Integer.parseInt(f[3]);
                    t.w = Integer.parseInt(f[4]); t.h = Integer.parseInt(f[5]);
                    t.label = f[6];
                    l.add(t);
                } catch (NumberFormatException e) { /* (no such line is written) */ }
            }
        }
        items = l;
        if (focused != NONE && find(focused) == null) focused = NONE;
        if (hovered != NONE && find(hovered) == null) hovered = NONE;
        if (how == 3) {
            host.sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED);
        } else if (!told) { /* a page that scrolls has a new list every frame: told a few times a second */
            told = true;
            host.postDelayed(() -> { told = false; changed(); }, 120);
        }
    }
    private void changed() {
        if (!am.isEnabled() || host.getParent() == null) return;
        AccessibilityEvent e = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
        host.onInitializeAccessibilityEvent(e);
        e.setSource(host);
        e.setContentChangeTypes(AccessibilityEvent.CONTENT_CHANGE_TYPE_SUBTREE);
        host.getParent().requestSendAccessibilityEvent(host, e);
    }
    private Item find(int id) {
        for (Item t : items) if (t.id == id) return t;
        return null;
    }
    private Rect place(Item t) { /* in the surface's view */
        int w = host.getWidth(), h = host.getHeight();
        return new Rect(t.x * w / UNIT, t.y * h / UNIT, (t.x + t.w) * w / UNIT, (t.y + t.h) * h / UNIT);
    }
    /* what lies there: the smallest, so a button on a card is found and not the card */
    private int at(float x, float y) {
        int best = NONE; long size = Long.MAX_VALUE;
        for (Item t : items) {
            Rect r = place(t);
            long s = (long) r.width() * r.height();
            if (r.contains((int) x, (int) y) && s < size) { best = t.id; size = s; }
        }
        return best;
    }
    private void event(int id, int type) {
        Item t = find(id);
        if (t == null || !am.isEnabled() || host.getParent() == null) return;
        AccessibilityEvent e = AccessibilityEvent.obtain(type);
        e.setPackageName(host.getContext().getPackageName());
        e.setClassName(kind(t));
        e.getText().add(t.label);
        e.setEnabled(true);
        e.setSource(host, id);
        host.getParent().requestSendAccessibilityEvent(host, e);
    }
    private static String kind(Item t) {
        return (t.flags & ADJUST) != 0 ? "android.widget.SeekBar" : (t.flags & FIELD) != 0 ? "android.widget.EditText"
            : (t.flags & BUTTON) != 0 ? "android.widget.Button" : "android.widget.TextView";
    }

    @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
        if (id == HOST_VIEW_ID) {
            AccessibilityNodeInfo n = AccessibilityNodeInfo.obtain(host);
            host.onInitializeAccessibilityNodeInfo(n);
            for (Item t : items) n.addChild(host, t.id);
            return n;
        }
        Item t = find(id);
        if (t == null) return null;
        AccessibilityNodeInfo n = AccessibilityNodeInfo.obtain(host, id);
        n.setPackageName(host.getContext().getPackageName());
        n.setClassName(kind(t));
        n.setParent(host);
        n.setContentDescription((t.flags & ADJUST) != 0 ? position + ", " + t.label : t.label);
        Rect r = place(t);
        n.setBoundsInParent(r);
        int[] o = new int[2];
        host.getLocationOnScreen(o);
        r.offset(o[0], o[1]);
        n.setBoundsInScreen(r);
        n.setEnabled(true);
        n.setVisibleToUser(true);
        n.setImportantForAccessibility(true);
        n.setSelected((t.flags & ON) != 0);
        if ((t.flags & BUTTON) != 0) {
            n.setClickable(true);
            n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        }
        if ((t.flags & HOLD) != 0) {
            n.setLongClickable(true);
            n.addAction(new AccessibilityNodeInfo.AccessibilityAction(AccessibilityNodeInfo.ACTION_LONG_CLICK, more));
        }
        if ((t.flags & ADJUST) != 0) {
            n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
            n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
        }
        n.setAccessibilityFocused(id == focused);
        n.addAction(id == focused ? AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS
                                  : AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS);
        return n;
    }
    @Override public AccessibilityNodeInfo findFocus(int focus) {
        return focus == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY && focused != NONE ? createAccessibilityNodeInfo(focused) : null;
    }
    @Override public boolean performAction(int id, int action, Bundle args) {
        if (id == HOST_VIEW_ID) return host.performAccessibilityAction(action, args);
        Item t = find(id);
        if (t == null) return false;
        switch (action) {
        case AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS:
            if (focused == id) return false;
            if (focused != NONE) event(focused, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
            focused = id;
            event(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
            MainActivity.nativeReaderDo(SEEN, id); /* (a list brings it in from its edge) */
            return true;
        case AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS:
            if (focused != id) return false;
            focused = NONE;
            event(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
            return true;
        case AccessibilityNodeInfo.ACTION_CLICK:
            if ((t.flags & BUTTON) == 0) return false;
            MainActivity.nativeReaderDo(TAP, id);
            event(id, AccessibilityEvent.TYPE_VIEW_CLICKED);
            return true;
        case AccessibilityNodeInfo.ACTION_LONG_CLICK:
            if ((t.flags & HOLD) == 0) return false;
            MainActivity.nativeReaderDo(HELD, id);
            event(id, AccessibilityEvent.TYPE_VIEW_LONG_CLICKED);
            return true;
        case AccessibilityNodeInfo.ACTION_SCROLL_FORWARD:
        case AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD:
            if ((t.flags & ADJUST) == 0) return false;
            MainActivity.nativeReaderDo(action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD ? UP : DOWN, id);
            return true;
        }
        return false;
    }

    /* with TalkBack a finger that goes over the glass comes as a mouse that hovers: the thing under it is told */
    @Override public boolean onHover(View v, MotionEvent e) {
        if (items.isEmpty() || !am.isTouchExplorationEnabled()) return false;
        int a = e.getActionMasked(), id = a == MotionEvent.ACTION_HOVER_EXIT ? NONE : at(e.getX(), e.getY());
        if (id != hovered) {
            int was = hovered;
            hovered = id;
            if (id != NONE) event(id, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
            if (was != NONE) event(was, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
        }
        return true;
    }
}
