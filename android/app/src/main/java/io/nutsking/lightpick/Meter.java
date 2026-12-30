package io.nutsking.lightpick;

import static io.nutsking.lightpick.Deck.*;

import android.content.Context;
import android.graphics.*;
import android.view.View;

/** Four disjoint states, with a persistent position cue independent of other controls. */
final class Meter extends View {
  static final int GOLD = 0xffffd181, VIOLET = 0xffc7b5ff, JADE = 0xff87e6cc, GREY = 0xff9caabf;
  static final int[] palette = {GREY, JADE, GOLD, VIOLET};

  static int color(int group) {
    return palette[group];
  }

  static final int[] order = {UPPER, LOWER, PLAIN, UNSEEN};
  final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  final float d;
  final int[] counts = new int[4];
  int index, state, total;

  Meter(Context c) {
    super(c);
    d = getResources().getDisplayMetrics().density;
    setClickable(false);
  }

  void update(Catalog.Album a, int pos) {
    index = pos;
    total = a.list.size();
    StringBuilder info = new StringBuilder();
    for (int g : order) {
      counts[g] = a.count(g);
      info.append(LABEL[g]).append(" ").append(counts[g]).append("，");
    }
    state = pos < 0 ? UNSEEN : a.state(a.list.get(pos));
    info.append("共 ").append(total).append(" 张");
    if (pos >= 0)
      info.append("，第 ").append(pos + 1).append(" 张，").append(LABEL[state]).append("。点击分组处理");
    setContentDescription(info);
    invalidate();
  }

  @Override
  protected void onDraw(Canvas c) {
    super.onDraw(c);
    float pad = 12 * d, w = getWidth() - 2 * pad;
    if (w <= 0 || total == 0) return;
    String position = index < 0 ? "" : (index + 1) + "/" + total;
    String[] titles = {"未审核 ", "未标记 ", "↑ ", "↓ "};
    paint.setTypeface(Typeface.DEFAULT_BOLD);
    paint.setTextSize(13 * d);
    float width = paint.measureText(position);
    for (int g : order) width += paint.measureText(titles[g] + counts[g]);
    if (width + 32 * d > w) {
      titles[0] = "未审 ";
      titles[1] = "无标 ";
      width = paint.measureText(position);
      for (int g : order) width += paint.measureText(titles[g] + counts[g]);
    }
    float scale = Math.min(1f, (w - 24 * d) / Math.max(width, 1));
    paint.setTextSize(Math.max(1, 13 * d * scale));
    float gap = (w - width * scale) / (index >= 0 ? 4 : 3), x = pad;
    for (int g : order) {
      String label = titles[g] + counts[g];
      paint.setColor(color(g));
      c.drawText(label, x, 17 * d, paint);
      x += paint.measureText(label) + gap;
    }
    if (index >= 0) {
      paint.setColor(color(state));
      c.drawText(position, pad + w - paint.measureText(position), 17 * d, paint);
    }
    float end = pad;
    int seen = 0;
    for (int g : order) {
      seen += counts[g];
      float to = pad + w * seen / total;
      if (to > end) {
        float sep = Math.min((to - end) * .12f, d);
        paint.setColor(color(g));
        c.drawRoundRect(end + sep, 24 * d, to - sep, 28 * d, 2 * d, 2 * d, paint);
      }
      end = to;
    }
  }
}
