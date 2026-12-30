#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>
namespace lp {
struct Performance {
  int mib = 1024, ahead = 12, workers = 4;
  static constexpr int minimum[3] = {256, 0, 1};
  static constexpr int maximum[3] = {8192, 64, 8};
  int value(int row) const {
    return row == 0 ? mib : row == 1 ? ahead : workers;
  }
  bool valid() const {
    for (int i = 0; i < 3; i++)
      if (value(i) < minimum[i] || value(i) > maximum[i])
        return false;
    return true;
  }
  void set(int row, int n) {
    (row == 0   ? mib
     : row == 1 ? ahead
                : workers) = std::clamp(n, minimum[row], maximum[row]);
  }
  size_t bytes() const { return size_t(mib) << 20; }
};
inline constexpr Performance profiles[] = {
    {256, 5, 2}, {1024, 12, 4}, {2048, 20, 6}};
struct Tuning {
  int profile = 1;
  Performance custom{};
  Performance current() const {
    return profile >= 0 && profile < 3 ? profiles[profile] : custom;
  }
  void change(int row, int n) {
    custom = current();
    custom.set(row, n);
    profile = 3;
  }
};
struct Neighbor {
  int offset;
  bool keepOnly;
};
// Keep up to five recent previews when turning back. Do not fetch unseen
// photos in the reverse direction except for the side cards.
inline std::vector<Neighbor> neighbors(int direction, int ahead, bool deck) {
  std::vector<Neighbor> out;
  for (int n = 1; n <= std::max(5, ahead); ++n) {
    if (n <= ahead)
      out.push_back({direction * n, false});
    if (n <= 5)
      out.push_back({-direction * n, !(deck && n <= std::min(2, ahead))});
  }
  return out;
}
} // namespace lp
