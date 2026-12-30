#pragma once
#include "rotation.hpp"
#include "performance.hpp"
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
enum class LoadError {
  None,
  Invalid,
  Worker,
  StartTimeout,
  ReadTimeout,
  JpegTimeout,
  CodecTimeout,
  TransferTimeout
};
inline int decodeBudget(int level) {
  return level == 0 ? 4000 : level == 1 ? 6000 : 12000;
}
inline LoadError timeoutStage(int phase) {
  switch (phase) {
  case 1:
    return LoadError::ReadTimeout;
  case 2:
    return LoadError::JpegTimeout;
  case 3:
    return LoadError::CodecTimeout;
  case 4:
    return LoadError::TransferTimeout;
  default:
    return LoadError::StartTimeout;
  }
}
struct Request {
  Key key;
  std::filesystem::path file;
  std::shared_ptr<std::atomic_bool> cancelled{};
  bool keepOnly = false;
  LoadError error = LoadError::None;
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
// (e.g. original resolution) are foreground too. With three or more
// workers, reserve one foreground slot when filling the lookahead window.
class LoadQueue {
  struct Entry {
    Image data;
    uint64_t used;
    LoadError error;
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
  size_t budget;
  int parallelism = 4;
  std::map<Key, int> ranks;
  int rank(Key k) const {
    auto it = ranks.find(k);
    return it == ranks.end() ? 100000 : it->second;
  }
  // Estimate the space left after the more important images. Far requests
  // should not constantly displace nearby ones on low-memory profiles.
  bool hasRoom(Key k) const {
    if (bytes < budget / 2)
      return true;
    const int priority = rank(k);
    size_t protectedBytes = 0, estimate = 0;
    for (const auto &item : cache) {
      if (!item.second.data || rank(item.first) > priority)
        continue;
      auto n = item.second.data->data.size();
      protectedBytes += n;
      if (item.first.index == focus && item.first.level == 1)
        estimate = n;
    }
    return protectedBytes < budget && estimate <= budget - protectedBytes;
  }
  void trim() {
    while (bytes > budget || cache.size() > 240) {
      auto least = cache.end();
      for (auto it = cache.begin(); it != cache.end(); ++it) {
        if (pinned.count(it->first))
          continue;
        if (least == cache.end() || rank(it->first) > rank(least->first) ||
            (rank(it->first) == rank(least->first) &&
             it->second.used < least->second.used))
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
    int running = 0, background = 0;
    if (!small) {
      for (const auto &job : active)
        if (job.first.level) {
          ++running;
          if (!pinned.count(job.first))
            ++background;
        }
      if (running >= parallelism)
        return false;
    }
    for (auto it = jobs.begin(); it != jobs.end();) {
      Key key = it->key;
      if ((key.level == 0) != small) {
        ++it;
        continue;
      }
      if (!small && key.index != focus) {
        if (parallelism >= 3 && background >= parallelism - 1) {
          ++it;
          continue;
        }
        if (!hasRoom(key)) {
          // Drop only queued work. The next navigation rebuilds priorities.
          it = jobs.erase(it);
          continue;
        }
      }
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
              })))) {
          ++it;
          continue;
        }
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
  explicit LoadQueue(size_t limit = 1024ull << 20) : budget(limit) {}
  struct Stats {
    size_t bytes = 0;
    int previews = 0, active = 0, pending = 0;
  };
  Stats stats() {
    std::lock_guard<std::mutex> l(guard);
    Stats s;
    s.bytes = bytes;
    for (auto &c : cache)
      if (c.first.level == 1 && c.second.data)
        ++s.previews;
    for (auto &c : active)
      if (c.first.level)
        ++s.active;
    for (auto &c : jobs)
      if (c.key.level)
        ++s.pending;
    return s;
  }
  void configure(Performance perf) {
    if (!perf.valid())
      return;
    {
      std::lock_guard<std::mutex> l(guard);
      parallelism = perf.workers;
      budget = perf.bytes();
      trim();
    }
    wake.notify_all();
  }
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
    ranks.clear();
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
      int oldFocus = focus;
      focus = list.empty() ? -1 : list.front().key.index;
      ranks.clear();
      int priority = 0;
      for (auto &req : list) {
        Key k = req.key;
        if (req.keepOnly && !cache.count(k))
          continue;
        if (k.epoch != epoch || !wanted.insert(k).second)
          continue;
        if (k.index == focus) {
          pinned.insert(k);
          // A transient background failure should not poison a later visit.
          auto it = cache.find(k);
          if (focus != oldFocus && it != cache.end() && !it->second.data &&
              it->second.error != LoadError::Invalid)
            cache.erase(it);
        }
        ranks[k] = k.index == focus ? 0 : (k.level ? ++priority : 1);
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
  // Called only for a slow on-screen request. A previous plan can have
  // filled all slots before this photo became the foreground. Preempt
  // enough other work to let it run, even with a one-worker setting.
  enum class Progress { Missing, Queued, Running, Finished };
  Progress prioritize(Key key) {
    std::lock_guard<std::mutex> l(guard);
    if (cache.count(key))
      return Progress::Finished;
    if (active.count(key))
      return Progress::Running;
    auto task = std::find_if(jobs.begin(), jobs.end(), [&](const Request &r) {
      return !(r.key < key) && !(key < r.key);
    });
    if (task == jobs.end())
      return Progress::Missing;
    std::rotate(jobs.begin(), task, task + 1);
    int running = 0;
    for (const auto &item : active)
      if (item.first.level && !item.second->load())
        ++running;
    while (running >= parallelism) {
      auto worst = active.end();
      for (auto it = active.begin(); it != active.end(); ++it)
        if (it->first.level && !it->second->load() &&
            (worst == active.end() || rank(it->first) > rank(worst->first)))
          worst = it;
      if (worst == active.end())
        break;
      worst->second->store(true);
      --running;
    }
    wake.notify_all();
    return Progress::Queued;
  }
  void retry(Key key) {
    std::lock_guard<std::mutex> l(guard);
    auto it = cache.find(key);
    if (it != cache.end() && !it->second.data)
      cache.erase(it);
  }
  Image get(Key key, bool *known = nullptr, LoadError *error = nullptr) {
    std::lock_guard<std::mutex> l(guard);
    auto it = cache.find(key);
    if (known)
      *known = it != cache.end();
    if (it == cache.end())
      return {};
    if (error)
      *error = it->second.error;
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
          cache[req.key] = {img, ++seq, req.error};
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
