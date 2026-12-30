#pragma once
#include <algorithm>
#include <cmath>
namespace lp {
inline double wheelScale(double old, double fit, int delta) {
  double next = std::clamp(old * std::pow(1.2, delta / 120.),
                           std::min(.05, fit * .1), std::max(16., fit * 4));
  if ((old < fit && next >= fit) || (old > fit && next <= fit) ||
      std::abs(next - fit) < 1e-10)
    return fit;
  return next;
}
inline int anchored(int pan, int cursor, double old, double next, int original,
                    int space) {
  int limit = std::max(0, (int(std::round(original * next)) - space + 1) / 2);
  return int(std::round(std::clamp(cursor - (cursor - pan) * next / old,
                                   -double(limit), double(limit))));
}
} // namespace lp
