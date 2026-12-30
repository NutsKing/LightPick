#pragma once
// Anonymous mappings and events, one persistent child for each active loader.
// The UI never opens an image for preview. Only the worker thread owns the
// child and only that thread can discard it. No waits while holding queue
// locks.
namespace lp {
struct ScopedHandle {
  HANDLE h = nullptr;
  ScopedHandle() = default;
  ScopedHandle(const ScopedHandle &) = delete;
  void reset() {
    if (h)
      CloseHandle(h);
    h = nullptr;
  }
  ~ScopedHandle() { reset(); }
};
struct View {
  void *ptr = nullptr;
  void reset() {
    if (ptr)
      UnmapViewOfFile(ptr);
    ptr = nullptr;
  }
  ~View() { reset(); }
};
struct DecodePacket {
  wchar_t path[32768];
  int level, mode, w, h, sw, sh, movie;
  unsigned frames;
  int heif, turbo, ok;
  volatile LONG phase;
  HANDLE pixels;
};
inline size_t pixelBytes(int w, int h) {
  return w > 0 && h > 0 && uint64_t(w) * h <= 48000000 ? size_t(w) * h * 4 : 0;
}
inline Image childPicture(DecodePacket &p,
                          ComPtr<IWICImagingFactory> &factory) {
  fs::path file(p.path);
  auto ext = file.extension().wstring();
  for (auto &c : ext)
    if (c >= L'A' && c <= L'Z')
      c += 32;
  if (p.mode != 2 && (ext == L".jpeg" || ext == L".jpg" || ext == L".jpe" ||
                      ext == L".jfif")) {
    InterlockedExchange(&p.phase, 1);
    auto bytes = readPicture(file);
    InterlockedExchange(&p.phase, 2);
    auto image = jpegDecode(bytes, p.level);
    if (image || p.mode == 1)
      return image;
  }
  InterlockedExchange(&p.phase, 3);
  if (!factory)
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&factory));
  std::atomic_bool cancel{false};
  return decode(factory.Get(), file, p.level, &cancel);
}
inline int decoderChild(const wchar_t *args) {
  SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS |
               SEM_NOOPENFILEERRORBOX);
  std::wistringstream stream(args);
  uintptr_t map, request, reply, parent;
  if (!(stream >> map >> request >> reply >> parent))
    return 2;
  View control;
  control.ptr =
      MapViewOfFile(HANDLE(map), FILE_MAP_WRITE, 0, 0, sizeof(DecodePacket));
  if (!control.ptr)
    return 3;
  auto &p = *static_cast<DecodePacket *>(control.ptr);
  HANDLE events[] = {HANDLE(parent), HANDLE(request)};
  auto next = [&]() {
    return WaitForMultipleObjects(2, events, FALSE, INFINITE) ==
           WAIT_OBJECT_0 + 1;
  };
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  heif_init(nullptr);
  ComPtr<IWICImagingFactory> factory;
  while (next()) {
    Image image;
    try {
      image = childPicture(p, factory);
    } catch (...) {
    }
    p.ok = image && pixelBytes(image->w, image->h) &&
           image->data.size() == pixelBytes(image->w, image->h);
    if (!p.ok) {
      if (!SetEvent(HANDLE(reply)))
        break;
      continue;
    }
    p.w = image->w;
    p.h = image->h;
    p.sw = image->sourceWidth;
    p.sh = image->sourceHeight;
    p.heif = image->details.heif;
    p.turbo = image->details.jpegTurbo;
    p.frames = image->details.webpFrames;
    p.movie = int(image->movie);
    InterlockedExchange(&p.phase, 4);
    if (!SetEvent(HANDLE(reply)) || !next())
      break;
    {
      ScopedHandle pixels;
      pixels.h = p.pixels;
      View data;
      data.ptr =
          MapViewOfFile(pixels.h, FILE_MAP_WRITE, 0, 0, image->data.size());
      p.ok = data.ptr != nullptr;
      if (p.ok)
        memcpy(data.ptr, image->data.data(), image->data.size());
    }
    image.reset();
    if (!SetEvent(HANDLE(reply)))
      break;
  }
  factory.Reset();
  heif_deinit();
  if (SUCCEEDED(hr))
    CoUninitialize();
  return 0;
}
class DecoderProcess {
  ScopedHandle process, control, request, reply;
  View view;
  void discard() {
    if (process.h && WaitForSingleObject(process.h, 0) != WAIT_OBJECT_0)
      TerminateProcess(process.h, 1);
    process.reset();
    view.reset();
    control.reset();
    request.reset();
    reply.reset();
  }
  bool start(bool small) {
    if (process.h && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT)
      return true;
    discard();
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    control.h =
        CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0,
                           sizeof(DecodePacket), nullptr);
    request.h = CreateEventW(&inherit, FALSE, FALSE, nullptr);
    reply.h = CreateEventW(&inherit, FALSE, FALSE, nullptr);
    ScopedHandle parent;
    HANDLE self = GetCurrentProcess();
    if (!control.h || !request.h || !reply.h ||
        !DuplicateHandle(self, self, self, &parent.h, SYNCHRONIZE, TRUE, 0))
      return false;
    view.ptr =
        MapViewOfFile(control.h, FILE_MAP_WRITE, 0, 0, sizeof(DecodePacket));
    if (!view.ptr)
      return false;
    wchar_t file[32768];
    auto n = GetModuleFileNameW(nullptr, file, 32768);
    if (!n || n >= 32768)
      return false;
    HANDLE pass[] = {control.h, request.h, reply.h, parent.h};
    std::wstring cmd = L"\"" + std::wstring(file) + L"\" --lp-decode";
    for (auto h : pass)
      cmd += L" " + std::to_wstring(uintptr_t(h));
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    if (!size)
      return false;
    std::vector<unsigned char> storage(size);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.lpAttributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size))
      return false;
    PROCESS_INFORMATION pi{};
    bool ok = UpdateProcThreadAttribute(si.lpAttributeList, 0,
                                        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass,
                                        sizeof(pass), nullptr, nullptr) &&
              CreateProcessW(file, cmd.data(), nullptr, nullptr, TRUE,
                             EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW |
                                 (small ? BELOW_NORMAL_PRIORITY_CLASS : 0),
                             nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok)
      return false;
    CloseHandle(pi.hThread);
    process.h = pi.hProcess;
    return true;
  }
  Image perform(Request &r, int mode) {
    r.error = LoadError::Worker;
    if (r.file.native().size() >= 32768 || !start(!r.key.level))
      return {};
    auto &p = *static_cast<DecodePacket *>(view.ptr);
    p.level = r.key.level;
    p.mode = mode;
    p.ok = 0;
    p.phase = 0;
    std::copy_n(r.file.c_str(), r.file.native().size() + 1, p.path);
    const auto deadline = clockMs() + decodeBudget(p.level);
    auto exchange = [&]() {
      if (!SetEvent(request.h))
        return false;
      HANDLE events[] = {process.h, reply.h};
      while (!r.cancelled->load()) {
        auto result = WaitForMultipleObjects(2, events, FALSE, 40);
        if (result == WAIT_OBJECT_0 + 1)
          return true;
        if (result != WAIT_TIMEOUT)
          return false;
        if (clockMs() >= deadline) {
          r.error = timeoutStage(InterlockedCompareExchange(&p.phase, 0, 0));
          return false;
        }
      }
      return false;
    };
    if (!exchange())
      return {};
    if (!p.ok) {
      r.error = LoadError::Invalid;
      return {};
    }
    auto image = std::make_shared<DIB>();
    image->w = p.w;
    image->h = p.h;
    image->sourceWidth = p.sw;
    image->sourceHeight = p.sh;
    image->details = {bool(p.heif), p.frames, bool(p.turbo)};
    image->movie = MovieKind(p.movie);
    size_t size = pixelBytes(image->w, image->h);
    if (!size || !image->sourceWidth || !image->sourceHeight || p.movie < 0 ||
        p.movie > 3)
      return {};
    ScopedHandle pixels;
    pixels.h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                  0, DWORD(size), nullptr);
    if (!pixels.h ||
        !DuplicateHandle(GetCurrentProcess(), pixels.h, process.h, &p.pixels, 0,
                         FALSE, DUPLICATE_SAME_ACCESS))
      return {};
    if (!exchange() || !p.ok)
      return {};
    View data;
    data.ptr = MapViewOfFile(pixels.h, FILE_MAP_READ, 0, 0, size);
    if (!data.ptr)
      return {};
    image->data.resize(size);
    memcpy(image->data.data(), data.ptr, size);
    r.error = LoadError::None;
    return image;
  }

public:
  ~DecoderProcess() { discard(); }
  Image read(Request &r, int mode) {
    Image out;
    try {
      out = perform(r, mode);
    } catch (...) {
      r.error = LoadError::Worker;
    }
    if (!out && r.error != LoadError::Invalid)
      discard();
    return out;
  }
};
} // namespace lp
