#include "zoom.hpp"
#include "preferences.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace lp;
int main() {
  assert(wheelScale(.5, .5, 120) == .6);
  assert(wheelScale(.6, .5, -120) == .5);
  assert(wheelScale(.49, .5, 120) == .5);
  assert(wheelScale(16, .5, 120) == 16);
  assert(anchored(0, 200, .5, .6, 2000, 1000) == -40);
  assert(anchored(-40, 200, .6, .5, 2000, 1000) == 0);
  Prefs p;
  assert(p.valid() && p.header && p.rail && !p.minimal && !p.deck);
  for (int i = 0; i < ActionCount; i++)
    for (int screen : {StartScreen, ViewerScreen, GroupScreen, CheckScreen}) {
      if (screen & defaults[i].screen)
        assert(p.find(p.keys[i], screen) == i);
    }
  assert(p.find(13, StartScreen) == Resume &&
         p.find(13, ViewerScreen) == Organize &&
         p.find(13, CheckScreen) == MoveConfirm &&
         p.find(13, GroupScreen) == ContinueGroup);
  assert(p.conflict(TagUp, 39) == Next && p.conflict(TagUp, 38) == None);
  assert(p.conflict(TagUp, Ctrl + 'Z') == UndoTag);
  assert(!assignable(16) && !assignable(17) && !assignable(18) &&
         !assignable(91));
  p.keys[TagUp] = Ctrl + Shift + 'U';
  p.keys[Prev] = 'J';
  p.keys[Next] = 'K';
  p.keys[MoveConfirm] = Ctrl + 13;
  p.header = false;
  p.rail = false;
  p.deck = true;
  p.advance = false;
  p.minimal = true;
  p.motion = false;
  p.invert = true;
  assert(p.valid());
  std::stringstream data;
  p.save(data);
  Prefs q;
  assert(q.load(data) && q.keys == p.keys && !q.header && !q.rail && q.deck &&
         !q.advance && q.minimal && !q.motion && q.invert);
  assert(q.find(Ctrl + Shift + 'U', ViewerScreen) == TagUp &&
         q.find(38, ViewerScreen) == None);
  assert(q.find(38, GroupScreen) == GroupUp);
  q.restore();
  assert(q.valid() && q.keys[TagUp] == 38 && q.deck);
  p.keys[Prev] = 'K';
  assert(!p.valid());
  std::stringstream collision;
  p.save(collision);
  assert(!q.load(collision) && q.valid());
  std::istringstream bad("1 0 LP13 1 1 1");
  assert(!q.load(bad));
  std::istringstream legacy("0 1");
  assert(q.load(legacy) && !q.advance && q.minimal && q.rail && q.header);
  WheelInput wheel;
  assert(wheel.feed(120, false) == -1 && wheel.feed(-120, false) == 1);
  assert(wheel.feed(-240, true) == -2 && wheel.feed(120, true) == 1);
  for (int i = 0; i < 3; i++)
    assert(wheel.feed(-30, false) == 0);
  assert(wheel.feed(-30, false) == 1);
  assert(wheel.feed(60, false) == 0 && wheel.feed(-60, false) == 0 &&
         wheel.feed(-60, false) == 1);
  for (int w : {550, 768, 1280, 1920, 3840})
    for (int h : {420, 600, 1080, 2160})
      for (int iw : {450, 900, 4500})
        for (int ih : {500, 3000}) {
          auto base = cardBox(110, 50, w, h, iw, ih, 0);
          auto before = cardBox(110, 50, w, h, iw, ih, -1),
               after = cardBox(110, 50, w, h, iw, ih, 1);
          assert(base.width <= w && base.height <= h && base.light == 1.);
          assert(std::abs(base.left + base.width / 2. - (110 + w / 2.)) <= 1. &&
                 std::abs(base.top + base.height / 2. - (50 + h / 2.)) <= 1.);
          assert(before.light < .5 && after.light == before.light);
          assert(before.left + before.width > 110 && after.left < 110 + w);
          assert(before.left < base.left &&
                 after.left + after.width > base.left + base.width);
        }
  std::cout
      << "PASS: " << ActionCount
      << " actions, conflicts, roundtrip, migration, malformed preferences, "
         "normal and high-resolution wheels, 120 card layouts\n";
}
