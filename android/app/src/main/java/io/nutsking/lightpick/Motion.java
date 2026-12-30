package io.nutsking.lightpick;

import static io.nutsking.lightpick.Deck.*;

import android.graphics.*;
import android.view.*;
import android.view.animation.*;
import android.widget.*;

/** Gesture feedback lives on the image, never on a full-screen overlay. */
final class Motion {
  static final int AUTO_DELAY_MS = 90, AUTO_TURN_MS = 110;
  final Viewer image;
  final ImageView adjacent;
  final TextView badge;
  final int densityUnit;

  Motion(Viewer front, ImageView back, TextView tag, int dp) {
    image = front;
    adjacent = back;
    badge = tag;
    densityUnit = dp;
  }

  void clear() {
    image.animate().cancel();
    adjacent.animate().cancel();
    badge.animate().cancel();
    image.setTranslationX(0);
    image.setTranslationY(0);
    image.setScaleX(1);
    image.setScaleY(1);
    image.setRotation(0);
    image.setAlpha(1f);
    adjacent.setVisibility(View.INVISIBLE);
    adjacent.setImageDrawable(null);
    badge.setAlpha(0);
    badge.setVisibility(View.INVISIBLE);
  }

  void drag(float dx, float dy, float threshold, int previous, boolean exists, Bitmap neighbor) {
    float w = image.getWidth();
    if (Math.abs(dx) > Math.abs(dy) * 1.25f) {
      float distance = Math.signum(dx) * Math.min(Math.abs(dx), w) * (exists ? 1f : .18f);
      image.setTranslationX(distance);
      image.setTranslationY(0);
      image.setRotation(0);
      image.setScaleX(1);
      image.setScaleY(1);
      badge.setVisibility(View.INVISIBLE);
      if (exists && neighbor != null) {
        adjacent.setTranslationX(distance - Math.signum(dx) * w);
        adjacent.setTranslationY(0);
        adjacent.setImageBitmap(neighbor);
        adjacent.setVisibility(View.VISIBLE);
      } else adjacent.setVisibility(View.INVISIBLE);
    } else if (Math.abs(dy) > Math.abs(dx) * 1.25f) {
      adjacent.setVisibility(View.INVISIBLE);
      float part = Math.min(1, Math.abs(dy) / threshold);
      float lift = Math.min(1.7f * threshold, Math.abs(dy) * .73f);
      image.setTranslationX(0);
      image.setTranslationY(Math.copySign(lift, dy));
      image.setScaleX(1 - .065f * part);
      image.setScaleY(1 - .065f * part);
      image.setRotation(Math.copySign(1.6f * part, dy));
      int group = target(dy < 0 ? -1 : 1);
      tint(group);
      badge.setText(previous == group ? "取消标记" : SYMBOL[group] + "  " + LABEL[group]);
      badge.setVisibility(View.VISIBLE);
      badge.setAlpha(.28f + .72f * part);
      badge.setScaleX(.80f + .2f * part);
      badge.setScaleY(.80f + .2f * part);
      badge.setTranslationY(
          Math.copySign(Math.min(image.getHeight() * .25f, 140 * densityUnit), -dy));
    } else clear();
  }

  private void tint(int group) {
    badge.getBackground().setTint(Meter.color(group));
  }

  void settle(boolean changed, boolean nowMarked, int sign) {
    settle(changed, nowMarked, sign, false);
  }

  void settle(boolean changed, boolean nowMarked, int sign, boolean automatic) {
    adjacent.setVisibility(View.INVISIBLE);
    adjacent.setImageDrawable(null);
    if (changed) {
      if (Math.abs(image.getTranslationY()) < 2) {
        image.setTranslationY(sign * 32 * densityUnit);
        image.setScaleX(.96f);
        image.setScaleY(.96f);
      }
      int group = target(sign);
      tint(group);
      badge.setText(nowMarked ? SYMBOL[group] + "  " + LABEL[group] : "已取消标记");
      badge.setVisibility(View.VISIBLE);
      badge.setAlpha(1);
      badge.setScaleX(1);
      badge.setScaleY(1);
      badge.setTranslationY(-sign * 64 * densityUnit);
    }
    image
        .animate()
        .setStartDelay(0)
        .translationX(0)
        .translationY(0)
        .rotation(0)
        .scaleX(1)
        .scaleY(1)
        .setDuration(automatic ? AUTO_DELAY_MS : changed ? 245 : 155)
        .setInterpolator(automatic ? new DecelerateInterpolator() : new OvershootInterpolator(changed ? 1.12f : .35f))
        .start();
    badge.animate()
        .setStartDelay(automatic ? 50 : changed ? 190 : 0)
        .alpha(0)
        .setDuration(automatic ? 40 : 125)
        .start();
  }

  void turn(Bitmap old, float offset, int sign, boolean automatic) {
    float w = image.getWidth();
    if (w < 1) return;
    adjacent.setImageBitmap(old);
    adjacent.setVisibility(View.VISIBLE);
    adjacent.setTranslationX(offset);
    adjacent.setTranslationY(0);
    image.setTranslationX(offset - sign * w);
    int ms = automatic ? AUTO_TURN_MS : (int) (105 + 95 * (1 - Math.min(1, Math.abs(offset) / w)));
    adjacent
        .animate()
        .translationX(sign * w)
        .setDuration(ms)
        .setInterpolator(new DecelerateInterpolator())
        .start();
    image
        .animate()
        .translationX(0)
        .setDuration(ms)
        .setInterpolator(new DecelerateInterpolator())
        .start();
  }
}
