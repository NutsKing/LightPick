#pragma once
#include "codecs.hpp"
#include "queue.hpp"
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
inline Image decode(IWICImagingFactory *f, const fs::path &path, int level,
                    std::atomic_bool *cancel) {
  if (!f || cancel->load())
    return {};
  Rgba rgba;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICBitmapSource> source;
  int rotate = 0;
  if (bundledFrame(path, level == 0, rgba, cancel)) {
    if (cancel->load())
      return {};
    // Skip the WIC bitmap copy and format converter at native resolution.
    const int limit = level == 0 ? 180 : level == 1 ? 3000 : 16000;
    if (std::max(rgba.width, rgba.height) <= limit &&
        uint64_t(rgba.width) * rgba.height <= 32000000) {
      auto pic = std::make_shared<DIB>();
      pic->movie = rgba.movie;
      pic->details = rgba.details;
      pic->w = pic->sourceWidth = rgba.width;
      pic->h = pic->sourceHeight = rgba.height;
      pic->data = std::move(rgba.pixels);
      displayPixels(*pic);
      return pic;
    }
    ComPtr<IWICBitmap> memory;
    if (FAILED(f->CreateBitmapFromMemory(
            rgba.width, rgba.height, GUID_WICPixelFormat32bppRGBA,
            UINT(4 * rgba.width), UINT(rgba.pixels.size()), rgba.pixels.data(),
            &memory)))
      return {};
    source = memory;
    std::vector<uint8_t>().swap(rgba.pixels);
  } else {
    if (cancel->load())
      return {};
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
  pic->movie = rgba.movie;
  pic->details = rgba.details;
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
  if (cancel->load())
    return {};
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
class Loader : public LoadQueue {
  HWND wnd;
  std::vector<std::thread> pool;
  std::thread thumbs;
  void work(bool small) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (small)
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&f));
    run(
        small,
        [&](const Request &req) {
          return decode(f.Get(), req.file, req.key.level, req.cancelled.get());
        },
        [&](Key k) {
          PostMessageW(wnd, ImageReady, k.epoch, small ? -1 : k.index);
        });
    f.Reset();
    if (SUCCEEDED(co))
      CoUninitialize();
  }

public:
  explicit Loader(HWND w, Performance perf) : wnd(w) {
    try {
      pool.reserve(Performance::maximum[2]);
      tune(perf);
      thumbs = thread([this] { work(true); });
    } catch (...) {
      shutdown();
      for (auto &t : pool)
        t.join();
      throw;
    }
  }
  // Keep excess threads asleep on the condition variable. Lowering the
  // setting never blocks the UI waiting for synchronous system decoders.
  void tune(Performance perf) {
    if (!perf.valid())
      return;
    while (int(pool.size()) < perf.workers)
      pool.emplace_back([this] { work(false); });
    configure(perf);
  }
  ~Loader() {
    shutdown();
    for (auto &t : pool)
      t.join();
    thumbs.join();
  }
};
} // namespace lp
