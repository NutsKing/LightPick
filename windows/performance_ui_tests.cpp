#include "preferences.hpp"
#include "queue.hpp"
#include <iostream>
#include <functional>
#include <cassert>
using namespace std;
using namespace lp;
enum {
  VK_ESCAPE = 27,
  VK_RETURN = 13,
  VK_TAB = 9,
  VK_SHIFT = 16,
  VK_BACK = 8,
  VK_UP = 38,
  VK_DOWN = 40,
  VK_NUMPAD0 = 96,
  VK_NUMPAD9 = 105,
  accent,
  muted,
  fg,
  surface,
  soft,
  DT_LEFT,
  DT_RIGHT
};
int GetKeyState(int) { return 0; }
int RGB(int, int, int) { return 0; }
struct MockLoader : LoadQueue {
  void tune(Performance t) { configure(t); }
};
struct ScreenTest : Prefs {
  int editing = -1, saves = 0, width = 0, height = 0, scale = 100;
  wstring digits, hint;
  unique_ptr<MockLoader> loader = make_unique<MockLoader>();
  vector<function<void()>> buttons;
  int p(int n) { return (n * scale + 50) / 100; }
  void plan() {}
  void changeJPEG(){jpegMode=(jpegMode+1)%3;}
  void note(wstring) {}
  void saveOptions() { saves++; }
  void redraw() {}
  bool hot(int, int, int, int) { return false; }
  void check(int x, int y, int w, int h) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= width &&
           y + h <= height);
  }
  void target(int x, int y, int w, int h, function<void()> fn) {
    check(x, y, w, h);
    buttons.push_back(fn);
  }
  void button(int x, int y, int w, int h, wstring, function<void()> fn) {
    target(x, y, w, h, fn);
  }
  void fill(int x, int y, int w, int h, int, int = 0) { check(x, y, w, h); }
  void label(int x, int y, int w, int h, wstring, int, int = 14, bool = false,
             int = 0) {
    check(x, y, w, h);
  }
#include "performance_ui.inc"
  void paint(int w, int h) {
    buttons.clear();
    width = p(w);
    height = p(h);
    performanceView(0, 0, width, height);
  }
  void test() {
    for (scale = 100; scale <= 250; scale += 25)
      for (int w : {618, 714, 820})
        for (int h : {345, 451, 550})
          paint(w, h);
    assert(buttons.size() == 14);
    buttons.back()(); assert(jpegMode==1);
    buttons[2]();
    assert(tuning.current().mib == 2048);
    buttons[6]();
    for (int k : {'1', '5', '3', '6'})
      performanceKey(k);
    performanceKey(VK_TAB);
    assert(editing == 1 && tuning.custom.mib == 1536);
    performanceKey('0');
    performanceKey(VK_TAB);
    performanceKey('8');
    performanceKey(VK_RETURN);
    assert(tuning.current().workers == 8 && tuning.current().ahead == 0 &&
           tuning.profile == 3);
    buttons[1]();
    assert(tuning.current().workers == 4);
    buttons[3]();
    assert(tuning.current().workers == 8);
    buttons[6]();
    performanceKey('2');
    performanceKey(VK_ESCAPE);
    assert(tuning.current().mib == 1536);
    nudge(1, 1);
    assert(tuning.custom.ahead == 1);
    cout << "PASS controls, 63 layouts, all numeric inputs, presets, "
            "cancellation and custom recall\n";
  }
};
int main() {
  ScreenTest s;
  s.test();
}
