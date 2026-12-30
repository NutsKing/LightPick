#pragma once
#include "performance.hpp"
#include <array>
#include <algorithm>
#include <istream>
#include <ostream>
#include <cmath>
#include <string>
namespace lp {
// Shortcut IDs are stable across releases. Operations may share a key only
// when their active screens do not overlap.
enum Screen {
  StartScreen = 1,
  ViewerScreen = 2,
  GroupScreen = 4,
  CheckScreen = 8,
  AllScreens = 15
};
enum Action {
  Prev,
  Next,
  TagUp,
  TagDown,
  UndoTag,
  NextFresh,
  FirstPic,
  LastPic,
  ZoomPic,
  AutoNext,
  Header,
  Rail,
  Deck,
  Focus,
  Full,
  Settings,
  Help,
  Pick,
  Refresh,
  Organize,
  Back,
  GroupUp,
  GroupDown,
  Leave,
  Quarantine,
  SwitchGroup,
  ContinueGroup,
  CheckZoom,
  Exclude,
  MoveConfirm,
  Resume,
  RotateCW,
  RotateCCW,
  ResetAngle,
  CopyPicture,
  PictureInfo,
  ActionCount,
  None
};
constexpr int Ctrl = 256, Shift = 512;
struct Binding {
  const wchar_t *name;
  int key, screen;
};
constexpr Binding defaults[] = {
    {L"上一张", 37, 10},
    {L"下一张", 39, 10},
    {L"上键组", 38, 2},
    {L"下键组", 40, 2},
    {L"撤销打标", Ctrl + 'Z', 2},
    {L"下一张未审核", 'N', 2},
    {L"第一张", 36, 10},
    {L"最后一张", 35, 10},
    {L"放大 / 适屏", 32, 2},
    {L"自动翻页", 'A', 2},
    {L"顶部信息栏", 'H', 2},
    {L"左侧缩略图", 'T', 10},
    {L"卡片模式", 'C', 10},
    {L"沉浸模式", 9, 2},
    {L"全屏", 122, 15},
    {L"设置", Ctrl + 188, 15},
    {L"操作指引", 112, 15},
    {L"打开文件夹", Ctrl + 'O', 3},
    {L"刷新文件夹", 116, 2},
    {L"整理照片", 13, 2},
    {L"返回 / 退出", 27, 15},
    {L"整理 · 上一组", 38, 4},
    {L"整理 · 下一组", 40, 4},
    {L"整理 · 保留", 37, 4},
    {L"整理 · 待删", 39, 4},
    {L"整理 · 切换", 32, 4},
    {L"整理 · 继续", 13, 4},
    {L"复核 · 放大", 'Z', 8},
    {L"复核 · 排除", 32, 8},
    {L"复核 · 确认", 13, 8},
    {L"首页 · 继续", 13, 1},
    {L"顺时针旋转", 'R', 10},
    {L"逆时针旋转", Shift + 'R', 10},
    {L"恢复原方向", '0', 10},
    {L"复制图片文件", Ctrl + 'C', ViewerScreen | CheckScreen},
    {L"图片信息", 'I', ViewerScreen | CheckScreen}};
static_assert(sizeof(defaults) / sizeof(Binding) == ActionCount);
inline bool assignable(int k) {
  int b = k & 255;
  return k >= 0 && k < 1024 &&
         ((b >= 48 && b <= 57) || (b >= 65 && b <= 90) ||
          (b >= 96 && b <= 122) || (b >= 186 && b <= 192) ||
          (b >= 219 && b <= 222) || (b >= 32 && b <= 40) || b == 8 || b == 9 ||
          b == 13 || b == 45 || b == 46 || k == 27);
}
struct Prefs {
  Tuning tuning;
  int jpegMode = 0;
  bool advance = true, minimal = false, header = true, rail = true,
       deck = false, motion = true, invert = false;
  std::array<int, ActionCount> keys{};
  Prefs() { restore(); }
  void restore() {
    for (int i = 0; i < ActionCount; ++i)
      keys[i] = defaults[i].key;
  }
  Action find(int chord, int screen) const {
    for (int i = 0; i < ActionCount; i++)
      if ((screen & defaults[i].screen) && keys[i] == chord)
        return Action(i);
    return None;
  }
  Action conflict(int index, int chord) const {
    for (int i = 0; i < ActionCount; ++i)
      if (i != index && keys[i] == chord &&
          (defaults[i].screen & defaults[index].screen))
        return Action(i);
    return None;
  }
  bool valid() const {
    for (int i = 0; i < ActionCount; ++i)
      if (!assignable(keys[i]) || conflict(i, keys[i]) != None ||
          (keys[i] == 27 && i != Back))
        return false;
    return true;
  }
  void save(std::ostream &out) const {
    out << advance << " " << minimal << " LP15 " << header << " " << rail << " "
        << deck << " " << motion << " " << invert << "\n";
    for (int k : keys)
      out << k << " ";
    out << "\nPERF1 " << tuning.profile << " " << tuning.custom.mib << " "
        << tuning.custom.ahead << " " << tuning.custom.workers << "\nJPEG1 "
        << jpegMode << "\n";
  }
  bool load(std::istream &in) {
    Prefs q;
    if (!(in >> q.advance >> q.minimal))
      return false;
    std::string version;
    if (in >> version) {
      if ((version != "LP13" && version != "LP15") ||
          !(in >> q.header >> q.rail >> q.deck >> q.motion >> q.invert))
        return false;
      const int stored = version == "LP13" ? CopyPicture : ActionCount;
      for (int i = 0; i < stored; ++i)
        if (!(in >> q.keys[i]))
          return false;
      // Preserve older custom bindings, even if they took a new default.
      for (int i = stored; i < ActionCount; ++i) {
        if (q.conflict(i, q.keys[i]) == None)
          continue;
        for (int chord = Ctrl + Shift + 'A'; chord <= Ctrl + Shift + 'Z';
             ++chord)
          if (q.conflict(i, chord) == None) {
            q.keys[i] = chord;
            break;
          }
        if (q.conflict(i, q.keys[i]) != None)
          for (int chord = Ctrl + 'A'; chord <= Ctrl + 'Z'; ++chord)
            if (q.conflict(i, chord) == None) {
              q.keys[i] = chord;
              break;
            }
      }
      if (!q.valid())
        return false;
      // Extensions are optional. A damaged performance record must not
      // discard existing shortcuts or display preferences.
      std::string ext;
      Tuning t;
      if (in >> ext && ext == "PERF1" &&
          in >> t.profile >> t.custom.mib >> t.custom.ahead >>
              t.custom.workers &&
          t.profile >= 0 && t.profile <= 3 && t.custom.valid())
        q.tuning = t;
      int jpeg = 0;
      if (in >> ext && ext == "JPEG1" && in >> jpeg && jpeg >= 0 && jpeg <= 2)
        q.jpegMode = jpeg;
    }
    *this = q;
    return true;
  }
};
struct WheelInput {
  int pending = 0;
  int feed(int delta, bool reverse) {
    if ((pending < 0 && delta > 0) || (pending > 0 && delta < 0))
      pending = 0;
    pending += delta;
    int stops = pending / 120;
    pending %= 120;
    return reverse ? stops : -stops;
  }
};
struct CardBox {
  int left, top, width, height;
  double light;
};
inline CardBox cardBox(int x, int y, int width, int height, int iw, int ih,
                       double lane) {
  double distance = std::min(1., std::abs(lane));
  double scale =
      std::min(width * .825 / iw, height * .975 / ih) * (1. - .19 * distance);
  int cw = std::max(1, int(std::round(iw * scale))),
      ch = std::max(1, int(std::round(ih * scale)));
  double centre = x + width * (.5 + .445 * lane);
  return {int(std::round(centre - cw * .5)), y + (height - ch) / 2, cw, ch,
          1. - .66 * distance};
}
} // namespace lp
