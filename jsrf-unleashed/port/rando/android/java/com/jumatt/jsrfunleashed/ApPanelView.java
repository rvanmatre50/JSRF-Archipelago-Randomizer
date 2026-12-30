package com.jumatt.jsrfunleashed;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;

/**
 * Archipelago fork: draws one of the client's portable layouts (the tracker's or Custom Graffiti's, from
 * port/rando/rando_android.c) and hands taps and drags back to it. Each item is 11 ints -- op, font, align, x, y, w,
 * h, radius, colour (0xRRGGBB), id, picture key -- with its text alongside; the ops are the layouts' own:
 * fill, round, dot (tracker) or picture (graffiti), text and hit (an invisible tap area).
 */
final class ApPanelView extends View {
    interface Source {
        Object[] layout(int w, int h, float scale);
        boolean tap(int x, int y, boolean twice);
        boolean scroll(int x, int y, int dy);
        Bitmap picture(int key);
    }

    private static final int FIELDS = 11;
    /* the tracker's ops (RT_*) and Custom Graffiti's (GV_*): fill and round are the same, then they differ */
    private static final int FILL = 0, ROUND = 1;

    private final Source mSource;
    private final boolean mGraffiti;
    private final float mScale;
    private final int mSlop;
    private final Paint mPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mBitmapPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final RectF mRect = new RectF();
    private final Rect mDst = new Rect();
    private int[] mF = new int[0];
    private String[] mT = new String[0];
    private boolean mDirty = true;
    private int mLaidW, mLaidH;

    private float mDownX, mDownY, mLastY;
    private boolean mMoved;
    private long mLastTapAt;
    private float mLastTapX, mLastTapY;

    /** graffiti: Custom Graffiti's layout (its ops 2 and 3 are text and picture; the tracker's are dot and text) */
    ApPanelView(Context c, Source s, boolean graffiti) {
        super(c);
        mSource = s;
        mGraffiti = graffiti;
        mScale = c.getResources().getDisplayMetrics().density;
        mSlop = ViewConfiguration.get(c).getScaledTouchSlop();
        Archipelago.setScale(mScale);
    }

    /** Lay it out again and draw it (new data, or a change made elsewhere). */
    void refresh() {
        mDirty = true;
        invalidate();
    }

    private void relayout() {
        Archipelago.setScale(mScale);
        Object[] r = mSource.layout(getWidth(), getHeight(), mScale);
        if (r != null && r.length == 2) {
            mF = (int[]) r[0];
            mT = (String[]) r[1];
        }
        mLaidW = getWidth();
        mLaidH = getHeight();
        mDirty = false;
    }

    @Override
    protected void onDraw(Canvas c) {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        if (mDirty || mLaidW != getWidth() || mLaidH != getHeight()) relayout();
        int n = mF.length / FIELDS;
        for (int i = 0; i < n; i++) {
            int o = i * FIELDS;
            int op = mF[o], font = mF[o + 1], align = mF[o + 2];
            int x = mF[o + 3], y = mF[o + 4], w = mF[o + 5], h = mF[o + 6], radius = mF[o + 7];
            int color = 0xFF000000 | mF[o + 8];
            mRect.set(x, y, x + w, y + h);
            mPaint.setStyle(Paint.Style.FILL);
            mPaint.setColor(color);
            if (op == FILL) {
                c.drawRect(mRect, mPaint);
            } else if (op == ROUND) {
                c.drawRoundRect(mRect, radius, radius, mPaint);
            } else if (!mGraffiti && op == 2) {                 /* RT_DOT */
                c.drawOval(mRect, mPaint);
            } else if (mGraffiti && op == 3) {                  /* GV_PICTURE */
                Bitmap b = mSource.picture(mF[o + 10]);
                if (b != null) {
                    mDst.set(x, y, x + w, y + h);
                    c.drawBitmap(b, null, mDst, mBitmapPaint);
                } else {
                    c.drawRect(mRect, mPaint);
                }
            } else if (op == (mGraffiti ? 2 : 3)) {             /* GV_TEXT / RT_TEXT */
                String s = i < mT.length ? mT[i] : null;
                if (s == null || s.isEmpty()) continue;
                Paint p = Archipelago.font(font);
                p.setColor(color);
                float tw = p.measureText(s);
                float tx = align == 1 ? x + (w - tw) / 2 : align == 2 ? x + w - tw : x;
                float ty = y + h / 2f - (p.ascent() + p.descent()) / 2f;
                c.save();
                c.clipRect(x, y, x + w, y + h);
                c.drawText(s, tx, ty, p);
                c.restore();
            }
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            mDownX = x;
            mDownY = y;
            mLastY = y;
            mMoved = false;
            return true;
        case MotionEvent.ACTION_MOVE:
            if (!mMoved && Math.abs(y - mDownY) > mSlop) mMoved = true;
            if (mMoved) {
                int dy = Math.round(mLastY - y);
                if (dy != 0) {
                    mLastY -= dy;
                    if (mSource.scroll((int) mDownX, (int) mDownY, dy)) refresh();
                }
            }
            return true;
        case MotionEvent.ACTION_UP:
            if (!mMoved) {
                long now = e.getEventTime();
                boolean twice = now - mLastTapAt < 400 && Math.abs(x - mLastTapX) < 24 * mScale
                        && Math.abs(y - mLastTapY) < 24 * mScale;
                mLastTapAt = twice ? 0 : now;
                mLastTapX = x;
                mLastTapY = y;
                if (mSource.tap((int) x, (int) y, twice)) refresh();
                performClick();
            }
            return true;
        default:
            return true;
        }
    }

    @Override
    public boolean performClick() {
        return super.performClick();
    }
}
