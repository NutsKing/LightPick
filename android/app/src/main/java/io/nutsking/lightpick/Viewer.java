package io.nutsking.lightpick;

import android.content.Context;
import android.graphics.*;
import android.view.*;
import android.widget.ImageView;

/** Fit the entire frame. After a second pointer touches, block decisions until all fingers lift. */
final class Viewer extends ImageView {
  interface Listener {
    void signal(int action, boolean commit);

    void tap();

    default void drag(float x, float y, float threshold) {}

    default void begin() {}
  }

  final Listener listener;
  final ScaleGestureDetector pinch;
  final GestureDetector taps;
  float zoom = 1, tx, ty, downX, downY, prevX, prevY;
  boolean multi, pan, interactive, startedWithImage;
  int touches;

  Viewer(Context c, boolean interactive, Listener callback) {
    super(c);
    this.interactive = interactive;
    listener = callback;
    setScaleType(ScaleType.MATRIX);
    setContentDescription("审片预览，双击放大或还原");
    pinch =
        new ScaleGestureDetector(
            c,
            new ScaleGestureDetector.SimpleOnScaleGestureListener() {
              @Override
              public boolean onScale(ScaleGestureDetector d) {
                scale(zoom * d.getScaleFactor(), d.getFocusX(), d.getFocusY());
                return true;
              }
            });
    pinch.setQuickScaleEnabled(false);
    taps =
        new GestureDetector(
            c,
            new GestureDetector.SimpleOnGestureListener() {
              @Override
              public boolean onDown(MotionEvent e) {
                return true;
              }

              @Override
              public boolean onDoubleTap(MotionEvent e) {
                multi = true;
                scale(zoom > 1 ? 1 : 3, e.getX(), e.getY());
                return true;
              }

              @Override
              public boolean onSingleTapConfirmed(MotionEvent e) {
                listener.tap();
                return true;
              }
            });
    taps.setIsLongpressEnabled(false);
  }

  void show(Bitmap b) {

    zoom = 1;
    tx = ty = 0;
    setImageBitmap(b);
    layoutImage();
  }

  boolean reset() {
    if (zoom == 1) return false;
    zoom = 1;
    tx = ty = 0;
    layoutImage();
    return true;
  }

  void scale(float newZoom, float fx, float fy) {
    float next = Math.max(1, Math.min(7, newZoom));
    float dx = fx - getWidth() / 2f, dy = fy - getHeight() / 2f;
    tx = dx + (tx - dx) * next / zoom;
    ty = dy + (ty - dy) * next / zoom;
    zoom = next;
    layoutImage();
  }

  static float clamp(float x, float edge) {
    return Math.max(-edge, Math.min(x, edge));
  }

  void layoutImage() {
    if (getDrawable() == null || getWidth() == 0) return;
    float w = getDrawable().getIntrinsicWidth(), h = getDrawable().getIntrinsicHeight();
    if (w <= 0 || h <= 0) return;
    float s = zoom * Math.min(getWidth() / w, getHeight() / h);
    float x = (getWidth() - s * w) / 2, y = (getHeight() - s * h) / 2;
    tx = clamp(tx, Math.max(0, -x));
    ty = clamp(ty, Math.max(0, -y));
    Matrix m = new Matrix();
    m.setScale(s, s);
    m.postTranslate(x + tx, y + ty);
    setImageMatrix(m);
  }

  @Override
  protected void onSizeChanged(int w, int h, int ow, int oh) {
    super.onSizeChanged(w, h, ow, oh);
    layoutImage();
  }

  @Override
  public boolean onTouchEvent(MotionEvent e) {

    float x = e.getX(), y = e.getY();
    int type = e.getActionMasked();
    if (type == MotionEvent.ACTION_DOWN) {
      touches++;
      listener.begin();
      startedWithImage = getDrawable() != null && getDrawable().getIntrinsicWidth() > 0;
      multi = false;
      pan = zoom > 1;
      downX = e.getRawX();
      downY = e.getRawY();
      prevX = x;
      prevY = y;
    }
    if (e.getPointerCount() > 1) multi = true;
    pinch.onTouchEvent(e);
    taps.onTouchEvent(e);
    if (multi || type == MotionEvent.ACTION_CANCEL) {
      listener.signal(0, false);
      return true;
    }
    if (pan) {
      if (type == MotionEvent.ACTION_MOVE) {
        tx += x - prevX;
        ty += y - prevY;
        layoutImage();
      }
      prevX = x;
      prevY = y;
      return true;
    }
    if (interactive && (type == MotionEvent.ACTION_MOVE || type == MotionEvent.ACTION_UP)) {
      float d = getResources().getDisplayMetrics().density;
      float dx = e.getRawX() - downX, dy = e.getRawY() - downY;
      float threshold = Math.min(68 * d, Math.max(42 * d, getWidth() * .12f));
      int a = Deck.action(dx, dy, threshold);
      if (!startedWithImage && (a == Deck.UP || a == Deck.DOWN)) a = 0;
      if (!startedWithImage && Math.abs(dy) > Math.abs(dx)) dy = 0;
      if (type == MotionEvent.ACTION_MOVE) {
        if (Math.max(Math.abs(dx), Math.abs(dy)) > 5 * d) listener.drag(dx, dy, threshold);
      } else listener.signal(a, true);
    }
    return true;
  }
}
