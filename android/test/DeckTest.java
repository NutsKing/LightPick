package io.nutsking.lightpick;

import static io.nutsking.lightpick.Deck.*;

import java.util.*;

public class DeckTest {
  static void check(boolean value) {
    if (!value) throw new AssertionError();
  }

  public static void main(String[] args) {
    Catalog.Album a = new Catalog.Album("test", "test");
    for (int i = 0; i < 100000; i++) a.list.add("frame" + i);
    Deck d = new Deck(a, null);
    check(d.index == 0);
    for (int i = 0; i < 90000; i++) a.set(d.at(i), REVIEWED[i % 3]);
    check(a.upper == 30000 && a.lower == 30000 && a.plain == 30000 && a.remaining() == 10000);
    check(d.nextUnseen() == 90000);
    Set<String> exceptions = new HashSet<>(Arrays.asList(d.at(1), d.at(11), d.at(95000)));
    for (int i = 0; i < 8; i++) {
      int mask = i << 1;
      int expected = 30000 * Integer.bitCount(mask);
      if (selected(mask, LOWER)) expected--;
      if (selected(mask, PLAIN)) expected--;
      List<String> results = a.candidates(mask, exceptions);
      check(results.size() == expected);
      for (String id : results) check(!exceptions.contains(id) && a.state(id) != UNSEEN);
    }
    d = new Deck(a, "frame430");
    check(d.index == 430);
    for (int i = 89999; i >= 0; i--) {
      String key = d.at(i);
      a.set(key, toggle(a.state(key), -1));
      check(a.upper + a.lower + a.plain + a.remaining() == 100000);
    }
    check(a.count(UPPER) == 60000 && a.count(LOWER) == 0 && a.plain == 30000);
    check(toggle(UPPER, 1) == LOWER && toggle(LOWER, 1) == PLAIN && toggle(LOWER, -1) == UPPER);
    check(toggle(UNSEEN, 1) == LOWER && toggle(UNSEEN, -1) == UPPER);
    a.list.add(0, "new");
    d = new Deck(a, "frame430");
    check(d.index == 431 && a.remaining() == 10001);
    check(action(-90, 0, 50) == LEFT && action(0, 90, 50) == DOWN);
    check(action(0, -90, 50) == UP && action(90, 0, 50) == RIGHT);
    check(action(95, -100, 50) == 0 && action(49, 0, 50) == 0);
    check(direction(LEFT, true) == -1 && direction(RIGHT, true) == 1);
    System.out.println(
        "PASS: 100000 images, all 8 group combinations, individual exclusions, reclassification,"
            + " resume, directions and thresholds.");
  }
}
