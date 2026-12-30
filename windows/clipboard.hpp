#pragma once
#include <string_view>
#include <vector>
#include <cstdint>
#include <cstring>

namespace lp {
// CF_HDROP is a DROPFILES header followed by a double-NUL-terminated
// UTF-16 file list. Do not copy the displayed bitmap or a text path.
inline std::vector<uint8_t> fileDrop(std::u16string_view name) {
  if (name.empty() || name.size() > 32767 || name.find(u'\0') != name.npos)
    return {};
  constexpr uint32_t header[] = {20, 0, 0, 0, 1};
  std::vector<uint8_t> data(
      sizeof(header) + (name.size() + 2) * sizeof(char16_t), 0);
  std::memcpy(data.data(), header, sizeof(header));
  std::memcpy(data.data() + sizeof(header), name.data(),
              name.size() * sizeof(char16_t));
  return data;
}

#ifdef _WIN32
static_assert(sizeof(DROPFILES) == 20 && offsetof(DROPFILES, fWide) == 16);
class ClipboardMemory {
  HGLOBAL handle = nullptr;

public:
  ClipboardMemory(const void *data, size_t n) {
    handle = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!handle)
      return;
    void *dest = GlobalLock(handle);
    if (!dest) {
      GlobalFree(handle);
      handle = nullptr;
      return;
    }
    std::memcpy(dest, data, n);
    GlobalUnlock(handle);
  }
  ClipboardMemory(const ClipboardMemory &) = delete;
  ClipboardMemory &operator=(const ClipboardMemory &) = delete;
  ~ClipboardMemory() {
    if (handle)
      GlobalFree(handle);
  }
  bool ready() const { return handle != nullptr; }
  bool publish(UINT format) {
    if (!handle || !SetClipboardData(format, handle))
      return false;
    handle = nullptr; // Windows owns the memory after a successful transfer.
    return true;
  }
};
inline bool copyOriginal(HWND owner, const std::filesystem::path &path) {
  auto list = fileDrop(path.u16string());
  if (list.empty())
    return false;
  const DWORD copy = DROPEFFECT_COPY;
  const UINT format = RegisterClipboardFormatW(L"Preferred DropEffect");
  ClipboardMemory files(list.data(), list.size()), effect(&copy, sizeof(copy));
  if (!files.ready() || !effect.ready() || !format)
    return false;
  for (int n = 0; !OpenClipboard(owner); ++n) {
    if (n == 4)
      return false;
    Sleep(8);
  }
  bool ok = EmptyClipboard() && files.publish(CF_HDROP);
  if (ok)
    effect.publish(format);
  CloseClipboard();
  return ok;
}
#endif
} // namespace lp
