#ifdef _WIN32
#include "base.hpp"
#else
#include "clipboard.hpp"
#endif
#include <cassert>
#include <string>
#include <iostream>
using namespace lp;
int main() {
  for (auto path : {std::u16string(uR"(C:\Photos\人像 2026\风景 🌲.heic)"),
                    std::u16string(uR"(\\album\share\café 01.webp)"),
                    std::u16string(900, u'A')}) {
    auto data = fileDrop(path);
    assert(data.size() == 20 + 2 * (path.size() + 2));
    uint32_t fields[5]{};
    std::memcpy(fields, data.data(), 20);
    assert(fields[0] == 20 && fields[1] == 0 && fields[2] == 0 &&
           fields[3] == 0 && fields[4] == 1);
    std::u16string text(path.size() + 2, u'?');
    std::memcpy(text.data(), data.data() + 20, text.size() * 2);
    assert(text.substr(0, path.size()) == path && text[path.size()] == 0 &&
           text.back() == 0);
#ifdef _WIN32
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, data.size());
    assert(mem);
    auto dest = GlobalLock(mem);
    assert(dest);
    std::memcpy(dest, data.data(), data.size());
    GlobalUnlock(mem);
    HDROP drop = reinterpret_cast<HDROP>(mem);
    assert(DragQueryFileW(drop, 0xffffffff, nullptr, 0) == 1);
    std::wstring name(path.size() + 1, L'\0');
    assert(DragQueryFileW(drop, 0, name.data(), UINT(name.size())) ==
           path.size());
    assert(!std::memcmp(name.data(), path.data(), path.size() * 2));
    GlobalFree(mem);
#endif
  }
  assert(fileDrop(u"").empty());
  assert(fileDrop(std::u16string_view(u"a\0b", 3)).empty());
  std::cout << "PASS Unicode, UNC, long paths, 1-file CF_HDROP layout and "
               "termination\n";
}
