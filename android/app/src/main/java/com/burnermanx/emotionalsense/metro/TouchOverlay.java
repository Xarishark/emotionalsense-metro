package com.burnermanx.emotionalsense.metro;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;

/**
 * Basic on-screen PSP button layout for the test harness (D-pad, face buttons, L/R, START/SELECT).
 * It is a plain Android View above the SDL surface; each pointer is mapped to one PSP button bit and
 * the combined mask goes to the host through GameActivity.nativeSetTouchState (psp_window_set_touch_state).
 * It is off during scripted routes so measurements are not affected by the overlay.
 */
public class TouchOverlay extends View {

    private static final int B_SELECT = 0x0001;
    private static final int B_START  = 0x0008;
    private static final int B_UP     = 0x0010;
    private static final int B_RIGHT  = 0x0020;
    private static final int B_DOWN   = 0x0040;
    private static final int B_LEFT   = 0x0080;
    private static final int B_L      = 0x0100;
    private static final int B_R      = 0x0200;
    private static final int B_TRI    = 0x1000;
    private static final int B_CIR    = 0x2000;
    private static final int B_CROSS  = 0x4000;
    private static final int B_SQ     = 0x8000;

    private static final class Btn {
        final RectF r = new RectF();
        final int bit;
        final String label;
        final boolean round;
        Btn(int bit, String label, boolean round) { this.bit = bit; this.label = label; this.round = round; }
    }

    private final ArrayList<Btn> btns = new ArrayList<>();
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int mask;
    private int width, height;

    /** Release every pressed button (the activity pauses or hides the pad). */
    public void resetState() {
        mask = 0;
        GameActivity.nativeSetTouchState(0, 128, 128, 0);
        invalidate();
    }

    public TouchOverlay(Context c) {
        super(c);
        setWillNotDraw(false);
        fill.setStyle(Paint.Style.FILL);
        fill.setColor(Color.argb(75, 20, 24, 30));
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(4f);
        stroke.setColor(Color.argb(170, 235, 240, 245));
        text.setColor(Color.argb(230, 245, 248, 250));
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        btns.add(new Btn(B_UP, "▲", true));
        btns.add(new Btn(B_DOWN, "▼", true));
        btns.add(new Btn(B_LEFT, "◀", true));
        btns.add(new Btn(B_RIGHT, "▶", true));
        btns.add(new Btn(B_TRI, "△", true));
        btns.add(new Btn(B_CIR, "○", true));
        btns.add(new Btn(B_CROSS, "✕", true));
        btns.add(new Btn(B_SQ, "□", true));
        btns.add(new Btn(B_L, "L", false));
        btns.add(new Btn(B_R, "R", false));
        btns.add(new Btn(B_SELECT, "SEL", false));
        btns.add(new Btn(B_START, "START", false));
    }

    private static void set(RectF r, float cx, float cy, float half) {
        r.set(cx - half, cy - half, cx + half, cy + half);
    }

    private void layoutButtons() {
        float s = Math.min(width, height) * 0.145f;     // button half-size / circle radius
        float margin = s * 0.55f;
        float pad = s * 1.55f;
        // D-pad, bottom-left
        float dx = margin + s + pad, dy = height - margin - s - pad;
        int k = 0; // same order as the constructor
        set(btns.get(k++).r, dx, dy - pad, s);
        set(btns.get(k++).r, dx, dy + pad, s);
        set(btns.get(k++).r, dx - pad, dy, s);
        set(btns.get(k++).r, dx + pad, dy, s);
        // Face buttons, bottom-right diamond
        float fx = width - margin - s - pad, fy = height - margin - s - pad;
        set(btns.get(k++).r, fx, fy - pad, s);
        set(btns.get(k++).r, fx + pad, fy, s);
        set(btns.get(k++).r, fx, fy + pad, s);
        set(btns.get(k++).r, fx - pad, fy, s);
        // Shoulders and Start/Select along the top (leave center gap for the title-screen overlay buttons)
        float sw = s * 2.2f, sh = s * 1.25f, top = margin * 0.6f;
        btns.get(k++).r.set(margin, top, margin + sw, top + sh);
        btns.get(k++).r.set(width - margin - sw, top, width - margin, top + sh);
        btns.get(k++).r.set(width * 0.5f - sw * 1.55f, top, width * 0.5f - sw * 0.55f, top + sh);
        btns.get(k++).r.set(width * 0.5f + sw * 0.55f, top, width * 0.5f + sw * 1.55f, top + sh);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        width = w; height = h;
        layoutButtons();
    }

    private int bitAt(float x, float y) {
        for (Btn b : btns) {
            if (b.r.contains(x, y)) return b.bit;
        }
        // generous hit areas for the small circles
        for (Btn b : btns) {
            if (!b.round) continue;
            float cx = b.r.centerX(), cy = b.r.centerY();
            float r = b.r.width() * 0.7f;
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) return b.bit;
        }
        return 0;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_CANCEL) {
            int upIndex = e.getActionIndex();
            int newMask = 0;
            for (int i = 0; i < e.getPointerCount(); i++) {
                if (i == upIndex && action != MotionEvent.ACTION_CANCEL) continue;
                newMask |= bitAt(e.getX(i), e.getY(i));
            }
            mask = newMask;
        } else {
            int newMask = 0;
            for (int i = 0; i < e.getPointerCount(); i++) newMask |= bitAt(e.getX(i), e.getY(i));
            mask = newMask;
        }
        GameActivity.nativeSetTouchState(mask, 128, 128, 0);
        invalidate();
        return true;
    }

    @Override
    protected void onDraw(Canvas c) {
        super.onDraw(c);
        text.setTextSize(Math.min(width, height) * 0.048f);
        for (Btn b : btns) {
            boolean down = (mask & b.bit) != 0;
            fill.setColor(down ? Color.argb(165, 40, 180, 150) : Color.argb(75, 20, 24, 30));
            if (b.round) {
                c.drawCircle(b.r.centerX(), b.r.centerY(), b.r.width() * 0.5f, fill);
                c.drawCircle(b.r.centerX(), b.r.centerY(), b.r.width() * 0.5f, stroke);
            } else {
                float rr = b.r.height() * 0.35f;
                c.drawRoundRect(b.r, rr, rr, fill);
                c.drawRoundRect(b.r, rr, rr, stroke);
            }
            float ty = b.r.centerY() - (text.ascent() + text.descent()) * 0.5f;
            c.drawText(b.label, b.r.centerX(), ty, text);
        }
    }
}
