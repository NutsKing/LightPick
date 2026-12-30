#pragma once
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include "movie.hpp"
namespace lp {
// Load only on demand so the ordinary viewer also works without Media
// Foundation.
struct MediaRuntime {
  HMODULE platform =
      LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  HMODULE readers =
      LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  bool running = false;
  template <class F> static F symbol(HMODULE module, const char *name) {
    FARPROC p = module ? GetProcAddress(module, name) : nullptr;
    F fn = nullptr;
    static_assert(sizeof(p) == sizeof(fn));
    std::memcpy(&fn, &p, sizeof(p));
    return fn;
  }
  using StreamFn = HRESULT(WINAPI *)(IStream *, IMFByteStream **);
  decltype(&MFStartup) startup =
      symbol<decltype(&MFStartup)>(platform, "MFStartup");
  decltype(&MFShutdown) shutdown =
      symbol<decltype(&MFShutdown)>(platform, "MFShutdown");
  decltype(&MFCreateAttributes) attrs =
      symbol<decltype(&MFCreateAttributes)>(platform, "MFCreateAttributes");
  decltype(&MFCreateMediaType) media =
      symbol<decltype(&MFCreateMediaType)>(platform, "MFCreateMediaType");
  StreamFn stream = symbol<StreamFn>(platform, "MFCreateMFByteStreamOnStream");
  decltype(&MFCreateSourceReaderFromByteStream) reader =
      symbol<decltype(&MFCreateSourceReaderFromByteStream)>(
          readers, "MFCreateSourceReaderFromByteStream");
  MediaRuntime() {
    running = startup && shutdown && attrs && media && stream && reader &&
              SUCCEEDED(startup(MF_VERSION, MFSTARTUP_FULL));
  }
  ~MediaRuntime() {
    if (running)
      shutdown();
    if (readers)
      FreeLibrary(readers);
    if (platform)
      FreeLibrary(platform);
  }
};
inline bool embeddedFrames(const Bytes &data, const Send &send) {
  using Microsoft::WRL::ComPtr;
  Clip clip = embeddedMovie(data);
  if (!clip.len)
    return false;
  MediaRuntime api;
  if (!api.running)
    return false;
  ComPtr<IStream> memory;
  memory.Attach(SHCreateMemStream(data.data() + clip.start, UINT(clip.len)));
  ComPtr<IMFByteStream> bytes;
  ComPtr<IMFAttributes> attrs;
  if (!memory || FAILED(api.stream(memory.Get(), &bytes)) ||
      FAILED(api.attrs(&attrs, 2)))
    return false;
  ComPtr<IMFAttributes> meta;
  if (SUCCEEDED(bytes.As(&meta)))
    meta->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"video/mp4");
  attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  ComPtr<IMFSourceReader> reader;
  if (FAILED(api.reader(bytes.Get(), attrs.Get(), &reader)))
    return false;
  constexpr DWORD video = MF_SOURCE_READER_FIRST_VIDEO_STREAM;
  reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
  if (FAILED(reader->SetStreamSelection(video, TRUE)))
    return false;
  ComPtr<IMFMediaType> type;
  if (FAILED(api.media(&type)))
    return false;
  type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  if (FAILED(reader->SetCurrentMediaType(video, nullptr, type.Get())))
    return false;
  bool got = false;
  for (int n = 0; n < 60000; n++) {
    DWORD flags = 0;
    LONGLONG time = 0;
    ComPtr<IMFSample> sample;
    if (FAILED(reader->ReadSample(video, 0, nullptr, &flags, &time, &sample)) ||
        (flags & MF_SOURCE_READERF_ERROR))
      return false;
    if (sample) {
      ComPtr<IMFMediaType> actual;
      UINT64 dims = 0;
      if (FAILED(reader->GetCurrentMediaType(video, &actual)) ||
          FAILED(actual->GetUINT64(MF_MT_FRAME_SIZE, &dims)))
        return false;
      int w = int(dims >> 32), h = int(dims & 0xffffffffu);
      if (!frameSize(w, h))
        return false;
      UINT32 strideVal = 0;
      if (FAILED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideVal)))
        strideVal = UINT32(w * 4);
      int64_t stride = LONG(strideVal);
      ComPtr<IMFMediaBuffer> buffer;
      if (FAILED(sample->ConvertToContiguousBuffer(&buffer)))
        return false;
      auto pic = std::make_shared<DIB>();
      pic->w = pic->sourceWidth = w;
      pic->h = pic->sourceHeight = h;
      pic->data.resize(size_t(w) * h * 4);
      BYTE *src = nullptr;
      DWORD len = 0;
      if (FAILED(buffer->Lock(&src, nullptr, &len)))
        return false;
      auto pitch = std::abs(stride);
      bool valid = src && pitch >= 4 * w && pitch * (h - 1) + 4 * w <= len;
      if (valid)
        for (int y = 0; y < h; y++)
          std::memcpy(pic->data.data() + size_t(y) * 4 * w,
                      src + (stride < 0 ? h - 1 - y : y) * pitch,
                      size_t(w) * 4);
      buffer->Unlock();
      if (!valid)
        return false;
      LONGLONG duration = 0;
      if (FAILED(sample->GetSampleDuration(&duration)) || duration <= 0)
        duration = 333333;
      got = true;
      if (!send(std::move(pic),
                int(std::clamp<LONGLONG>(duration / 10000, 10, 60000))))
        return true;
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
      break;
  }
  return got;
}
} // namespace lp
