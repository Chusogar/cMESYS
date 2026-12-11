package com.chusogar.cmesys.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/** The on-screen joystick: a stick at the bottom left (8 ways) and two fire
 *  buttons at the bottom right, see-through over the picture. It gives the pad
 *  buttons of Machine (P_UP ... P_B), which the machine maps as a game pad's
 *  (padActions: its joystick, or keys). Touches away from it fall through to
 *  the picture (the trackpad). Optionally a small button that swaps the port
 *  (the C64's joystick 1 / 2). */
final class JoystickView extends View {
    interface Listener {
        void onPad(int button, boolean down);

        void onSwap();
    }

    private Listener listener;
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG),
            knob = new Paint(Paint.ANTI_ALIAS_FLAG), pressed = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);

    // the stick
    private float cx, cy, baseR, knobR, kx, ky;
    private int stickId = -1;
    private final boolean[] dir = new boolean[4];          // up, down, left, right
    // the buttons: fire (P_A) and the second (P_B); the swap button
    private final float[] bx = new float[2], by = new float[2];
    private float btnR;
    private final int[] btnId = {-1, -1};
    private float sx, sy, swapR;
    private String swapLabel;

    JoystickView(Context c) {
        super(c);
        ring.setStyle(Paint.Style.STROKE);
        ring.setColor(Color.argb(150, 255, 255, 255));
        fill.setColor(Color.argb(45, 255, 255, 255));
        knob.setColor(Color.argb(120, 230, 230, 235));
        pressed.setColor(Color.argb(150, 230, 90, 70));
        text.setColor(Color.argb(210, 255, 255, 255));
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
    }

    void setListener(Listener l) { listener = l; }

    /** The swap button's label (e.g. "1⇄2", the port in use first), or null: none. */
    void setSwapLabel(String label) {
        swapLabel = label;
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        float unit = Math.min(w, h), margin = unit * 0.06f;
        baseR = unit * 0.17f;
        knobR = baseR * 0.45f;
        cx = margin + baseR;
        cy = h - margin - baseR;
        kx = cx;
        ky = cy;
        btnR = unit * 0.085f;
        bx[0] = w - margin - btnR;
        by[0] = h - margin - btnR * 2.2f;
        bx[1] = bx[0] - btnR * 2.5f;
        by[1] = by[0] + btnR * 1.1f;
        swapR = btnR * 0.75f;
        sx = bx[0];
        sy = by[0] - btnR * 2.8f;
        ring.setStrokeWidth(Math.max(2f, unit * 0.006f));
        text.setTextSize(btnR * 0.62f);
    }

    @Override
    protected void onDraw(Canvas c) {
        c.drawCircle(cx, cy, baseR, fill);
        c.drawCircle(cx, cy, baseR, ring);
        c.drawCircle(kx, ky, knobR, stickId >= 0 ? pressed : knob);
        c.drawCircle(kx, ky, knobR, ring);
        String[] labels = {"A", "B"};
        for (int i = 0; i < 2; i++) {
            c.drawCircle(bx[i], by[i], btnR, btnId[i] >= 0 ? pressed : fill);
            c.drawCircle(bx[i], by[i], btnR, ring);
            c.drawText(labels[i], bx[i], by[i] - (text.descent() + text.ascent()) / 2, text);
        }
        if (swapLabel != null) {
            c.drawCircle(sx, sy, swapR, fill);
            c.drawCircle(sx, sy, swapR, ring);
            float size = text.getTextSize();
            text.setTextSize(size * 0.8f);
            c.drawText(swapLabel, sx, sy - (text.descent() + text.ascent()) / 2, text);
            text.setTextSize(size);
        }
    }

    private static float dist(float x1, float y1, float x2, float y2) {
        return (float) Math.hypot(x1 - x2, y1 - y2);
    }

    /** Takes a finger that lands on a control; false: not on one. */
    private boolean down(int id, float x, float y) {
        if (stickId < 0 && dist(x, y, cx, cy) <= baseR * 1.5f) {
            stickId = id;
            move(x, y);
            return true;
        }
        for (int i = 0; i < 2; i++) {
            if (btnId[i] < 0 && dist(x, y, bx[i], by[i]) <= btnR * 1.35f) {
                btnId[i] = id;
                send(Machine.P_A + i, true);
                invalidate();
                return true;
            }
        }
        if (swapLabel != null && dist(x, y, sx, sy) <= swapR * 1.4f) {
            if (listener != null) listener.onSwap();
            return true;
        }
        return false;
    }

    private void move(float x, float y) {
        float dx = x - cx, dy = y - cy, len = (float) Math.hypot(dx, dy);
        float max = baseR - knobR * 0.5f;
        float f = len > max ? max / len : 1f;
        kx = cx + dx * f;
        ky = cy + dy * f;
        boolean[] now = new boolean[4];
        if (len > baseR * 0.25f) {                          // 8 ways: 22.5 degrees each side
            float s = 0.38f * len;
            now[0] = dy < -s;
            now[1] = dy > s;
            now[2] = dx < -s;
            now[3] = dx > s;
        }
        for (int i = 0; i < 4; i++) {
            if (now[i] != dir[i]) {
                dir[i] = now[i];
                send(Machine.P_UP + i, now[i]);
            }
        }
        invalidate();
    }

    private void up(int id) {
        if (id == stickId) {
            stickId = -1;
            move(cx, cy);
        }
        for (int i = 0; i < 2; i++) {
            if (btnId[i] == id) {
                btnId[i] = -1;
                send(Machine.P_A + i, false);
                invalidate();
            }
        }
    }

    private boolean holds(int id) { return id == stickId || id == btnId[0] || id == btnId[1]; }

    private void send(int button, boolean down) {
        if (listener != null) listener.onPad(button, down);
    }

    /** Lets everything go (hidden, or the activity paused). */
    void releaseAll() {
        if (stickId >= 0) up(stickId);
        for (int i = 0; i < 2; i++) if (btnId[i] >= 0) up(btnId[i]);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked(), i = e.getActionIndex();
        switch (a) {
            case MotionEvent.ACTION_DOWN:
                return down(e.getPointerId(0), e.getX(0), e.getY(0));   // (false: to the picture)
            case MotionEvent.ACTION_POINTER_DOWN:
                down(e.getPointerId(i), e.getX(i), e.getY(i));
                return true;
            case MotionEvent.ACTION_MOVE:
                for (int p = 0; p < e.getPointerCount(); p++) {
                    if (e.getPointerId(p) == stickId) move(e.getX(p), e.getY(p));
                }
                return true;
            case MotionEvent.ACTION_POINTER_UP:
                up(e.getPointerId(i));
                return true;
            case MotionEvent.ACTION_UP:
                up(e.getPointerId(i));
                return true;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                return true;
            default:
                return holds(e.getPointerId(i));
        }
    }
}
