#pragma once
#include "movie.hpp"
#include <thread>
#include <deque>
#include <mutex>
#include <condition_variable>
namespace lp {
struct TimedPic {
  Image image;
  int ms = 0;
};
// Only one active decoder. Invalidation drops queued frames, wakes any
// blocked producer, and prevents frames from an old photo being displayed.
class Player {
  using Decoder = std::function<bool(const Bytes &, const Send &)>;
  struct Job {
    std::filesystem::path file;
    MovieKind kind = MovieKind::Still;
    int quarter = 0;
  };
  Decoder embedded;
  std::mutex guard;
  std::condition_variable cv;
  std::deque<TimedPic> queue;
  uint64_t serial = 0;
  Job pending;
  bool shutdown = false, requested = false, done = true, error = false;
  std::thread worker;
  void run() {
#ifdef _WIN32
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    for (;;) {
      Job job;
      uint64_t token;
      {
        std::unique_lock<std::mutex> l(guard);
        cv.wait(l, [&] { return shutdown || requested; });
        if (shutdown)
          break;
        requested = false;
        token = serial;
        job = pending;
      }
      bool ok = false;
      try {
        auto input = readPicture(job.file);
        Send push = [&](Image frame, int ms) {
          {
            std::unique_lock<std::mutex> l(guard);
            size_t cap = std::clamp<size_t>(
                (48u << 20) / std::max<size_t>(1, frame->data.size()), 1, 3);
            cv.wait(l, [&] {
              return shutdown || token != serial || queue.size() < cap;
            });
            if (shutdown || token != serial)
              return false;
          }
          frame = rotated(frame, job.quarter);
          std::lock_guard<std::mutex> l(guard);
          if (shutdown || token != serial || !frame)
            return false;
          queue.push_back({std::move(frame), ms});
          return true;
        };
        if (job.kind == MovieKind::Sequence)
          ok = heicMovie(input, push);
        if (job.kind == MovieKind::WebP)
          ok = webpMovie(input, push);
        if (job.kind == MovieKind::Embedded && embedded)
          ok = embedded(input, push);
      } catch (...) {
      }
      {
        std::lock_guard<std::mutex> l(guard);
        if (token == serial) {
          done = true;
          error = !ok;
        }
      }
    }
#ifdef _WIN32
    if (SUCCEEDED(co))
      CoUninitialize();
#endif
  }

public:
  explicit Player(Decoder mp4 = {})
      : embedded(std::move(mp4)), worker([this] { run(); }) {}
  ~Player() {
    {
      std::lock_guard<std::mutex> l(guard);
      shutdown = true;
    }
    cv.notify_all();
    worker.join();
  }
  void start(const std::filesystem::path &path, MovieKind kind, int quarter) {
    std::lock_guard<std::mutex> l(guard);
    ++serial;
    pending = {path, kind, quarter};
    requested = true;
    done = error = false;
    queue.clear();
    cv.notify_all();
  }
  void cancel() {
    std::lock_guard<std::mutex> l(guard);
    ++serial;
    requested = false;
    done = true;
    error = false;
    queue.clear();
    cv.notify_all();
  }
  enum Result { Waiting, Frame, End, Failed };
  Result pop(TimedPic &pic) {
    std::lock_guard<std::mutex> l(guard);
    if (queue.empty())
      return done ? (error ? Failed : End) : Waiting;
    pic = std::move(queue.front());
    queue.pop_front();
    cv.notify_all();
    return Frame;
  }
};
} // namespace lp
