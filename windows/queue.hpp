#pragma once
#include "rotation.hpp"
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <atomic>
#include <cmath>
#include <thread>
#include <tuple>
#include <cstdint>

namespace lp {
struct Key {
  int epoch, index, level, quarter;
  bool operator<(const Key &k) const {
    return std::tie(epoch, index, level, quarter) <
           std::tie(k.epoch, k.index, k.level, k.quarter);
  }
};
struct Request {
  Key key;
  std::filesystem::path file;
  std::shared_ptr<std::atomic_bool> cancelled{};
};
// Use an already oriented preview for the filmstrip. Do not retain the full
// pixel buffer in the thumbnail cache. Four samples per axis limit aliasing.
inline Image railPreview(const Image &src) {
  if (!src || src->w <= 0 || src->h <= 0 ||
      src->data.size() != size_t(src->w) * src->h * 4)
    return {};
  auto out = std::make_shared<DIB>();
  double factor = std::min(1., 180. / std::max(src->w, src->h));
  out->w = std::max(1, int(std::round(src->w * factor)));
  out->h = std::max(1, int(std::round(src->h * factor)));
  out->sourceWidth = src->sourceWidth;
  out->sourceHeight = src->sourceHeight;
  out->details = src->details;
  out->movie = src->movie;
  if (factor == 1) {
    out->data = src->data;
    return out;
  }
  out->data.resize(size_t(out->w) * out->h * 4);
  int taps = std::clamp(int(1 / factor + .5), 2, 4);
  for (int y = 0; y < out->h; ++y)
    for (int x = 0; x < out->w; ++x) {
      int sum[3]{};
      for (int j = 0; j < taps; ++j) {
        int sy = ((2 * (y * taps + j) + 1) * src->h) / (2 * out->h * taps);
        for (int i = 0; i < taps; ++i) {
          int sx = ((2 * (x * taps + i) + 1) * src->w) / (2 * out->w * taps);
          const auto *pix = &src->data[4 * (size_t(sy) * src->w + sx)];
          for (int c = 0; c < 3; c++)
            sum[c] += pix[c];
        }
      }
      auto *dst = &out->data[4 * (y * out->w + x)];
      for (int c = 0; c < 3; c++)
        dst[c] = uint8_t(sum[c] / (taps * taps));
      dst[3] = 255;
    }
  return out;
}
// The first request is the screen image. Other jobs for the same index
// (e.g. original resolution) are foreground too. Never speculate in both
// full-size slots. A slow prefetch must leave a route to the current photo.
class LoadQueue {
  struct Entry {
    Image data;
    uint64_t used;
  };
  std::map<Key, Entry> cache;
  std::vector<Request> jobs;
  std::map<Key, std::shared_ptr<std::atomic_bool>> active;
  std::set<Key> wanted, pinned;
  std::mutex guard;
  std::condition_variable wake;
  bool stop = false;
  int epoch = 0, focus = -1;
  uint64_t seq = 0;
  size_t bytes = 0;
  const size_t budget;
  void trim() {
    while (bytes > budget || cache.size() > 240) {
      auto least = cache.end();
      for (auto it = cache.begin(); it != cache.end(); ++it) {
        if (pinned.count(it->first))
          continue;
        if (least == cache.end() || it->second.used < least->second.used)
          least = it;
      }
      if (least == cache.end())
        break;
      if (least->second.data)
        bytes -= least->second.data->data.size();
      cache.erase(least);
    }
  }
  bool next(bool small, Request &req) {
    if (stop)
      return true;
    bool occupied = false;
    for (const auto &k : active)
      if (k.first.level != 0)
        occupied = true;
    for (auto it = jobs.begin(); it != jobs.end(); ++it) {
      Key key = it->key;
      if ((key.level == 0) != small)
        continue;
      if (!small && occupied && key.index != focus)
        continue;
      if (small) {
        Key big = key;
        big.level = 1;
        // Allow other thumbnails to proceed while the full preview decodes.
        auto ext = it->file.extension().u8string();
        for (char &c : ext)
          if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        bool expensive = ext == ".heic" || ext == ".heif" || ext == ".heics" ||
                         ext == ".heifs" || ext == ".hif" || ext == ".webp";
        if (expensive &&
            (active.count(big) ||
             (!cache.count(big) && wanted.count(big) &&
              std::any_of(jobs.begin(), jobs.end(), [&](const Request &r) {
                return !(big < r.key) && !(r.key < big);
              }))))
          continue;
      }
      req = std::move(*it);
      jobs.erase(it);
      req.cancelled = std::make_shared<std::atomic_bool>(false);
      active.emplace(key, req.cancelled);
      return true;
    }
    return false;
  }

public:
  explicit LoadQueue(size_t limit = 256ull << 20) : budget(limit) {}
  void shutdown() {
    {
      std::lock_guard<std::mutex> l(guard);
      stop = true;
      for (auto &job : active)
        job.second->store(true);
    }
    wake.notify_all();
  }
  void clear(int value) {
    std::lock_guard<std::mutex> l(guard);
    epoch = value;
    for (auto &job : active)
      job.second->store(true);
    focus = -1;
    jobs.clear();
    cache.clear();
    pinned.clear();
    wanted.clear();
    bytes = 0;
  }
  void plan(std::vector<Request> list) {
    {
      std::lock_guard<std::mutex> l(guard);
      jobs.clear();
      pinned.clear();
      wanted.clear();
      focus = list.empty() ? -1 : list.front().key.index;
      for (auto &req : list) {
        Key k = req.key;
        if (k.epoch != epoch || !wanted.insert(k).second)
          continue;
        if (k.index == focus)
          pinned.insert(k);
        if (!cache.count(k) && !active.count(k))
          jobs.push_back(std::move(req));
      }
      for (auto &job : active)
        if (!wanted.count(job.first))
          job.second->store(true);
      trim();
    }
    wake.notify_all();
  }
  Image get(Key key, bool *known = nullptr) {
    std::lock_guard<std::mutex> l(guard);
    auto it = cache.find(key);
    if (known)
      *known = it != cache.end();
    if (it == cache.end())
      return {};
    it->second.used = ++seq;
    return it->second.data;
  }
  template <class Decode, class Notify>
  void run(bool small, Decode decode, Notify notify) {
    for (;;) {
      Request req;
      Image source, preview;
      int prior = 0;
      {
        std::unique_lock<std::mutex> l(guard);
        wake.wait(l, [&] { return next(small, req); });
        if (stop)
          return;
        Key sibling = req.key;
        if (small) {
          Key big = req.key;
          big.level = 1;
          auto hit = cache.find(big);
          if (hit != cache.end())
            preview = hit->second.data;
        }
        for (int angle = 0; angle < 4; ++angle) {
          sibling.quarter = angle;
          auto hit = cache.find(sibling);
          if (hit != cache.end() && hit->second.data) {
            prior = angle;
            source = hit->second.data;
            break;
          }
        }
      }
      Image img;
      auto start = clockMs();
      bool fromCache = bool(source);
      try {
        if (!source && preview) {
          source = railPreview(preview);
          prior = req.key.quarter;
        }
        if (!source)
          source = decode(req);
        img = rotated(source, req.key.quarter - prior);
        if (img && (!fromCache || img != source)) {
          img->started = start;
          img->finished = clockMs();
        }
      } catch (...) {
      }
      bool deliver = false;
      {
        std::lock_guard<std::mutex> l(guard);
        active.erase(req.key);
        if (!stop && wanted.count(req.key) && req.key.epoch == epoch) {
          if (req.cancelled->load()) {
            // It was requested again while cancellation was in flight.
            if (req.key.index == focus)
              jobs.insert(jobs.begin(), std::move(req));
            else
              jobs.push_back(std::move(req));
            wake.notify_all();
            continue;
          }
          if (img)
            bytes += img->data.size();
          cache[req.key] = {img, ++seq};
          trim();
          deliver = cache.count(req.key) > 0;
        }
      }
      wake.notify_all();
      if (deliver)
        notify(req.key);
    }
  }
};
} // namespace lp
