package io.nutsking.lightpick;

import java.util.*;

/** Stable album order, separate from the review state. Version 1 used 1=keep, 2=reject. */
final class Deck {
  static final int UNSEEN = 0, PLAIN = 1, UPPER = 2, LOWER = 3;
  static final int[] REVIEWED = {UPPER, LOWER, PLAIN};
  static final String[] LABEL = {"未审核", "未标记", "上滑组", "下滑组"};
  static final String[] SYMBOL = {"·", "○", "↑", "↓"};

  static int bit(int state) {
    return state >= PLAIN && state <= LOWER ? 1 << state : 0;
  }

  static boolean selected(int mask, int state) {
    return (mask & bit(state)) != 0;
  }

  static int target(int sign) {
    return sign < 0 ? UPPER : LOWER;
  }

  static boolean tagged(int state) {
    return state == UPPER || state == LOWER;
  }

  static final int UP = 1, DOWN = 2, RIGHT = 3, LEFT = 4;
  final Catalog.Album album;
  int index;

  Deck(Catalog.Album a, String anchor) {
    album = a;
    index = a.list.indexOf(anchor);
    if (index < 0) index = Math.max(0, nextUnseen());
  }

  int size() {
    return album.list.size();
  }

  String current() {
    return at(index);
  }

  String at(int pos) {
    return pos >= 0 && pos < size() ? album.list.get(pos) : null;
  }

  int state() {
    return album.state(current());
  }

  int nextUnseen() {
    for (int j = 1; j <= size(); j++) {
      int i = (index + j) % size();
      if (album.state(at(i)) == UNSEEN) return i;
    }
    return -1;
  }

  static int toggle(int state, int sign) {
    int group = target(sign);
    return state == group ? PLAIN : group;
  }

  static int direction(int action, boolean reverse) {
    return (action == LEFT ? 1 : -1) * (reverse ? -1 : 1);
  }

  static int action(float x, float y, float threshold) {
    if (Math.abs(y) >= threshold && Math.abs(y) > Math.abs(x) * 1.25f) return y < 0 ? UP : DOWN;
    if (Math.abs(x) >= threshold && Math.abs(x) > Math.abs(y) * 1.25f) return x > 0 ? RIGHT : LEFT;
    return 0;
  }
}
