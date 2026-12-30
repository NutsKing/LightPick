#pragma once
#include "codecs.hpp"
#include "rotation.hpp"
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <wincodec.h>
#include <wrl/client.h>
namespace lp {
using Microsoft::WRL::ComPtr;
constexpr UINT ImageReady = WM_APP + 10, AlbumReady = WM_APP + 11,
               BatchReady = WM_APP + 12;
inline int orientation(IWICBitmapFrameDecode *frame) {
  ComPtr<IWICMetadataQueryReader> meta;
  if (FAILED(frame->GetMetadataQueryReader(&meta)))
    return 0;
  for (auto key : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
    PROPVARIANT v{};
    int value = 0;
    if (SUCCEEDED(meta->GetMetadataByName(key, &v)) && v.vt == VT_UI2)
      value = v.uiVal;
    PropVariantClear(&v);
    if (value >= 1 && value <= 8)
      return value;
  }
  return 0;
}
inline Image decode(IWICImagingFactory *f, const fs::path &path, int level) {
  if (!f)
    return {};
  Rgba rgba;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICBitmapSource> source;
  int rotate = 0;
  if (bundledFrame(path, level == 0, rgba)) {
    ComPtr<IWICBitmap> memory;
    if (FAILED(f->CreateBitmapFromMemory(
            rgba.width, rgba.height, GUID_WICPixelFormat32bppRGBA,
            UINT(4 * rgba.width), UINT(rgba.pixels.size()), rgba.pixels.data(),
            &memory)))
      return {};
    source = memory;
  } else {
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand,
                                            &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)))
      return {};
    rotate = orientation(frame.Get());
    source = frame;
  }
  UINT w = 0, h = 0;
  if (!source || FAILED(source->GetSize(&w, &h)) || !w || !h || w > 100000 ||
      h > 100000 || uint64_t(w) * h > 350000000)
    return {};
  auto pic = make_shared<DIB>();
  pic->sourceWidth = rotate >= 5 ? h : w;
  pic->sourceHeight = rotate >= 5 ? w : h;
  if (level == 0 && frame) {
    ComPtr<IWICBitmapSource> thumb;
    UINT a, b;
    if (SUCCEEDED(frame->GetThumbnail(&thumb)) && thumb &&
        SUCCEEDED(thumb->GetSize(&a, &b)) && a >= 96 && b >= 64) {
      w = a;
      h = b;
      source = thumb;
    }
  }
  const unsigned edge = level == 0 ? 180 : level == 1 ? 3000 : 16000;
  double ratio = min(1., double(edge) / max(w, h));
  if (level == 2)
    ratio = min(ratio, sqrt(48000000.0 / (double(w) * h)));
  if (ratio < 1.) {
    UINT tw = max(1u, UINT(w * ratio + .5)), th = max(1u, UINT(h * ratio + .5));
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(f->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(source.Get(), tw, th,
                                  level ? WICBitmapInterpolationModeFant
                                        : WICBitmapInterpolationModeLinear)))
      return {};
    source = scaler;
  }
  if (rotate > 1) {
    static const unsigned flags[] = {0, 0, 8, 2, 16, 9, 1, 17, 3};
    ComPtr<IWICBitmapFlipRotator> turn;
    if (SUCCEEDED(f->CreateBitmapFlipRotator(&turn)) &&
        SUCCEEDED(turn->Initialize(source.Get(),
                                   (WICBitmapTransformOptions)flags[rotate])))
      source = turn;
  }
  ComPtr<IWICFormatConverter> convert;
  if (FAILED(f->CreateFormatConverter(&convert)) ||
      FAILED(convert->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                                 WICBitmapDitherTypeNone, nullptr, 0,
                                 WICBitmapPaletteTypeCustom)) ||
      FAILED(convert->GetSize(&w, &h)) || !w || !h ||
      uint64_t(w) * h > 48000000)
    return {};
  pic->w = w;
  pic->h = h;
  pic->data.resize(size_t(w) * h * 4);
  if (FAILED(convert->CopyPixels(nullptr, 4 * w, (UINT)pic->data.size(),
                                 pic->data.data())))
    return {};
  // GDI ignores alpha. Composite premultiplied pixels onto a neutral checker.
  for (UINT y = 0; y < h; ++y)
    for (UINT x = 0; x < w; ++x) {
      auto pixel = pic->data.data() + 4 * (size_t(y) * w + x);
      if (pixel[3] == 255)
        continue;
      int base = (((x / 16) ^ (y / 16)) & 1) ? 96 : 128;
      int v = (base * (255 - pixel[3]) + 127) / 255;
      for (int c = 0; c < 3; c++)
        pixel[c] = BYTE(min(255, pixel[c] + v));
      pixel[3] = 255;
    }
  return pic;
}
struct Key {
  int epoch, index, level, quarter;
  bool operator<(const Key &k) const {
    return tie(epoch, index, level, quarter) <
           tie(k.epoch, k.index, k.level, k.quarter);
  }
};
struct Request {
  Key key;
  fs::path file;
};
class Loader {
  HWND wnd;
  struct Entry {
    Image data;
    uint64_t used;
  };
  map<Key, Entry> cache;
  thread worker, thumbs;
  vector<Request> jobs;
  mutex lock;
  condition_variable wake;
  bool stop = false;
  int current = 0;
  uint64_t seq = 0;
  size_t bytes = 0;
  void run(bool small) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&f));
    for (;;) {
      Request req;
      Image source;
      int prior = 0;
      {
        unique_lock<mutex> l(lock);
        wake.wait(l, [&] {
          if (stop)
            return true;
          for (auto it = jobs.begin(); it != jobs.end(); ++it)
            if ((it->key.level == 0) == small) {
              req = *it;
              jobs.erase(it);
              return true;
            }
          return false;
        });
        if (stop)
          break;
        if (cache.count(req.key))
          continue;
        Key sibling = req.key;
        for (int angle = 0; angle < 4; angle++) {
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
      try {
        if (!source)
          source = decode(f.Get(), req.file, req.key.level);
        img = rotated(source, req.key.quarter - prior);
      } catch (...) {
      }
      {
        lock_guard<mutex> l(lock);
        if (req.key.epoch != current || stop)
          continue;
        if (img)
          bytes += img->data.size();
        cache[req.key] = {img, ++seq};
        while (bytes > 384ull * 1024 * 1024 || cache.size() > 240) {
          auto least =
              min_element(cache.begin(), cache.end(), [](auto &a, auto &b) {
                return a.second.used < b.second.used;
              });
          if (least->second.data)
            bytes -= least->second.data->data.size();
          cache.erase(least);
        }
      }
      PostMessageW(wnd, ImageReady, req.key.epoch, small ? -1 : req.key.index);
    }
    f.Reset();
    CoUninitialize();
  }

public:
  explicit Loader(HWND w) : wnd(w) {
    worker = thread([this] { run(false); });
    thumbs = thread([this] { run(true); });
  }
  ~Loader() {
    {
      lock_guard<mutex> l(lock);
      stop = true;
    }
    wake.notify_all();
    worker.join();
    thumbs.join();
  }
  void clear(int epoch) {
    lock_guard<mutex> l(lock);
    current = epoch;
    jobs.clear();
    cache.clear();
    bytes = 0;
  }
  void plan(vector<Request> list) {
    {
      lock_guard<mutex> l(lock);
      jobs.clear();
      for (auto &j : list)
        if (!cache.count(j.key))
          jobs.push_back(move(j));
    }
    wake.notify_all();
  }
  Image get(Key key, bool *known = nullptr) {
    lock_guard<mutex> l(lock);
    auto it = cache.find(key);
    if (known)
      *known = it != cache.end();
    if (it == cache.end())
      return {};
    it->second.used = ++seq;
    return it->second.data;
  }
};
} // namespace lp
