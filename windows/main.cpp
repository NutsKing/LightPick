#include "base.hpp"
#include "zoom.hpp"
using namespace lp;
using namespace std;

constexpr COLORREF bg = RGB(15, 17, 21), surface = RGB(26, 29, 36),
                   soft = RGB(42, 46, 55), fg = RGB(242, 244, 249),
                   muted = RGB(166, 174, 190), accent = RGB(150, 225, 199),
                   danger = RGB(255, 157, 142);
const COLORREF tint[] = {RGB(81, 88, 103), RGB(255, 204, 105),
                         RGB(185, 162, 255), accent};
const wstring names[] = {L"未审核", L"↑ 上键组", L"↓ 下键组", L"未标记"};
enum Mode { Browse, Groups, Previewing };
struct Target {
  RECT area;
  function<void()> click;
};
struct App : Prefs {
  int config = -1, page = 0, pageLimit = 0, capture = -1;
  WheelInput wheel;
  bool restoreFull = false, pendingNext = false;
  ULONGLONG flashAt = 0, turnAt = 0;
  int flashState = Unseen, turn = 0;
  POINT mouse{-1, -1};
  vector<pair<int, int>> history;
  bool tracking = false;
  Action hoverIcon = None;
  ULONGLONG mouseAt = 0;
  struct Face {
    HBITMAP pic{};
    int iw = 0, ih = 0;
    weak_ptr<DIB> src;
    unsigned stamp = 0;
    ~Face() {
      if (pic)
        DeleteObject(pic);
    }
  };
  map<int, Face> faces;
  unsigned faceSeq = 0;

  HWND win{};
  HDC dc{};
  int w = 0, h = 0, dpi = 96;
  map<pair<int, bool>, HFONT> fonts;
  vector<Target> buttons;
  fs::path store, last;
  unique_ptr<Loader> loader;
  int epoch = 0;
  Album a, pending;
  Batch batch;
  thread job;
  bool busy = false, moving = false, failed = false, modal = false;
  wstring hint;
  ULONGLONG until = 0, seenAt = 0;
  bool stripDirty = false;
  bool ready = false, zoom = false, drag = false, full = false;
  int panX = 0, panY = 0;
  POINT down{}, press{};
  double manualScale = 1.;
  unique_ptr<Player> player;
  Image movieFrame;
  MovieKind movieKind = MovieKind::Still;
  unordered_set<string> played;
  string movieKey;
  bool playing = false, checkedMovie = false, clickCandidate = false,
       replayPending = false;
  ULONGLONG nextFrame = 0, waitingSince = 0;
  bool waitingPreview = false, loadFailed = false;
  bool queuedPreview = false;
  void changeJPEG() {
    jpegMode = (jpegMode + 1) % 3;
    loader->jpegMode = jpegMode;
    loader->clear(++epoch);
    faces.clear();
    if (!busy && total() && mode != Groups)
      resetView();
    saveOptions();
    redraw();
  }
  int64_t viewStart = 0, firstShown = 0;
  bool highDetail = false;
  int travel = 1, editing = -1;
  wstring digits;
  ULONGLONG lastPerfPaint = 0;
  RECT viewport{};
  WINDOWPLACEMENT saved{sizeof(WINDOWPLACEMENT)};
  Mode mode = Browse;
  int mask = 0, row = Up, previewPos = 0;
  vector<int> candidates;
  unordered_set<int> except;
  int p(int u) const { return MulDiv(u, dpi, 96); }
  int position() const { return mode == Previewing ? previewPos : a.pos; }
  int total() const {
    return mode == Previewing ? int(candidates.size()) : a.size();
  }
  int id(int k) const { return mode == Previewing ? candidates[k] : k; }
  int index() const { return id(position()); }
  void redraw() { InvalidateRect(win, nullptr, FALSE); }
  void note(wstring msg, int ms = 2000) {
    hint = move(msg);
    until = GetTickCount64() + ms;
    redraw();
  }
  void fill(int x, int y, int width, int height, COLORREF c, int radius = 0) {
    if (width <= 0 || height <= 0)
      return;
    auto brush = CreateSolidBrush(c);
    auto old = SelectObject(dc, brush);
    auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
    if (radius)
      RoundRect(dc, x, y, x + width, y + height, p(radius * 2), p(radius * 2));
    else {
      RECT box{x, y, x + width, y + height};
      FillRect(dc, &box, brush);
    }
    SelectObject(dc, pen);
    SelectObject(dc, old);
    DeleteObject(brush);
  }
  void label(int x, int y, int width, int height, const wstring &s,
             COLORREF color = fg, int size = 14, bool bold = false,
             UINT align = DT_CENTER) {
    if (width <= 0)
      return;
    auto &font = fonts[{p(size), bold}];
    if (!font)
      font = CreateFontW(-p(size), 0, 0, 0, bold ? 600 : 400, 0, 0, 0,
                         DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                         L"Microsoft YaHei UI");
    auto prev = SelectObject(dc, font);
    SetTextColor(dc, color);
    RECT r{x, y, x + width, y + height};
    DrawTextW(dc, s.c_str(), -1, &r,
              DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX |
                  align);
    SelectObject(dc, prev);
  }
  void target(int x, int y, int width, int height, function<void()> fn) {
    buttons.push_back({{x, y, x + width, y + height}, move(fn)});
  }
  void button(int x, int y, int width, int height, wstring s,
              function<void()> fn, COLORREF back = soft, COLORREF color = fg) {
    if (hot(x, y, width, height))
      back = mix(back, fg, 0.12);
    fill(x, y, width, height, back, 7);
    label(x, y, width, height, s, color, 14, true);
    target(x, y, width, height, move(fn));
  }
  void bitmap(const Image &im, int x, int y, int width, int height,
              bool crop = false, bool pixel = false) {
    if (!im || width <= 0 || height <= 0)
      return;
    BITMAPINFO info{};
    auto &bi = info.bmiHeader;
    bi.biSize = sizeof(bi);
    bi.biWidth = im->w;
    bi.biHeight = -im->h;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    const double sx = double(width) / im->w, sy = double(height) / im->h;
    double ratio = pixel ? manualScale * im->sourceWidth / im->w
                         : (crop ? max(sx, sy) : min(sx, sy));
    int dw = max(1, int(round(ratio * im->w))),
        dh = max(1, int(round(ratio * im->h)));
    int dx = x + (width - dw) / 2, dy = y + (height - dh) / 2;
    if (pixel) {
      int mx = max(0, (dw - width + 1) / 2), my = max(0, (dh - height + 1) / 2);
      panX = clamp(panX, -mx, mx);
      panY = clamp(panY, -my, my);
      dx += panX;
      dy += panY;
    }
    int state = SaveDC(dc);
    IntersectClipRect(dc, x, y, x + width, y + height);
    SetStretchBltMode(dc, pixel ? COLORONCOLOR : HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, dx, dy, dw, dh, 0, 0, im->w, im->h, im->data.data(),
                  &info, DIB_RGB_COLORS, SRCCOPY);
    RestoreDC(dc, state);
  }
  Key imageKey(int i, int level) const {
    return {epoch, i, level, a.files[i].quarter};
  }
  void plan() {
    if (!loader || busy || !total() || mode == Groups)
      return;
    vector<Request> req;
    auto add = [&](int diff, int level, bool keepOnly = false) {
      int k = position() + diff;
      if (k < 0 || k >= total())
        return;
      int i = id(k);
      req.push_back({imageKey(i, level), a.files[i].file, {}, keepOnly});
    };
    add(0, 1);
    highDetail = false;
    if (zoom) {
      auto base = loader->get(imageKey(index(), 1));
      highDetail = !base || manualScale * base->sourceWidth > base->w + .5 ||
                   manualScale * base->sourceHeight > base->h + .5;
      if (base && base->w == base->sourceWidth && base->h == base->sourceHeight)
        highDetail = false;
      if (highDetail)
        add(0, 2);
    }
    for (auto n : neighbors(travel, tuning.current().ahead, deck))
      add(n.offset, 1, n.keepOnly);
    if (showRail() || deck) {
      add(0, 0);
      for (int i = 1; i <= min(44, h / max(p(74), 1) + 2); i++) {
        add(i, 0);
        add(-i, 0);
      }
    }
    loader->plan(move(req));
  }
  void resetView() {
    stopMovie();
    movieKind = MovieKind::Still;
    checkedMovie = false;
    waitingSince = GetTickCount64();
    viewStart = clockMs();
    firstShown = 0;
    loadFailed = false;
    waitingPreview = false;
    manualScale = 1.;
    stopAnimation();
    buttons.clear();
    viewport = {};
    ready = false;
    seenAt = 0;
    zoom = false;
    panX = panY = 0;
    if (GetCapture() == win) {
      drag = false;
      ReleaseCapture();
    }
    hint.clear();
    plan();
    redraw();
  }
  bool setState(int s) {
    if (!a.save(a.pos, s)) {
      note(L"无法保存进度，请检查本地磁盘空间", 5000);
      return false;
    }
    redraw();
    return true;
  }
  bool viewed() {
    return mode != Browse || !ready || a.files[a.pos].state != Unseen ||
           setState(Plain);
  }
  void go(int k) {
    if (k < 0 || k >= total() || k == position())
      return;
    int direction = k - position();
    bool slide =
        deck && motion && !zoom && abs(direction) == 1 && ready && !turnAt;
    if (mode == Previewing)
      previewPos = k;
    else {
      if (!viewed())
        return;
      if (!a.save(k, a.files[k].state)) {
        note(L"进度保存失败");
        return;
      }
      a.pos = k;
    }
    travel = direction > 0 ? 1 : -1;
    resetView();
    if (slide && loader->get(imageKey(index(), 1))) {
      turn = direction;
      turnAt = GetTickCount64();
      SetTimer(win, 2, 16, nullptr);
    }
  }
  void mark(int dir) {
    if (!ready) {
      if (!turnAt)
        note(L"图片尚未显示，未打标");
      return;
    }
    int old = a.files[a.pos].state;
    int s = toggled(old, dir);
    if (!setState(s))
      return;
    history.emplace_back(a.pos, old == Unseen ? Plain : old);
    turnAt = 0;
    turn = 0;
    pulse(s, s != Plain && advance && a.pos + 1 < a.size());
  }
  void open(fs::path dir) {
    if (busy || dir.empty())
      return;
    stopAnimation();
    stopMovie();
    busy = true;
    moving = false;
    failed = false;
    hint.clear();
    redraw();
    job = thread([this, dir] {
      try {
        pending.read(dir, store);
      } catch (...) {
        failed = true;
      }
      PostMessageW(win, AlbumReady, 0, 0);
    });
  }
  void finishedOpen() {
    job.join();
    busy = false;
    if (failed) {
      if (moving) {
        a = {};
        mode = Browse;
        loader->clear(++epoch);
      }
      note(L"读取失败，请检查文件夹权限和本地进度目录", 5500);
      moving = false;
      return;
    }
    history.clear();
    faces.clear();
    a = move(pending);
    last = a.folder;
    ofstream(store / "last.txt", ios::binary) << last.u8string();
    loader->clear(++epoch);
    mode = Browse;
    travel = 1;
    moving = false;
    mask = 0;
    row = Up;
    candidates.clear();
    except.clear();
    SetWindowTextW(win, (L"LightPick   ·   " + a.folder.wstring()).c_str());
    resetView();
    if (a.size() && minimal && !full) {
      restoreFull = false;
      fullscreen();
    }
    if (!a.size())
      note(L"当前文件夹中没有支持的图片", 3500);
  }
  void pick() {
    stopAnimation();
    if (busy)
      return;
    stopMovie();
    modal = true;
    ComPtr<IFileOpenDialog> dialog;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                   CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog)))) {
      DWORD opts = 0;
      dialog->GetOptions(&opts);
      dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                         FOS_PATHMUSTEXIST);
      dialog->SetTitle(L"选择审片文件夹");
      ComPtr<IShellItem> dir;
      if (!last.empty() && SUCCEEDED(SHCreateItemFromParsingName(
                               last.c_str(), nullptr, IID_PPV_ARGS(&dir))))
        dialog->SetFolder(dir.Get());
      if (SUCCEEDED(dialog->Show(win))) {
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
          open(path);
          CoTaskMemFree(path);
        }
      }
    } else
      note(L"请将图片文件夹拖入窗口");
    modal = false;
  }
  void groups() {
    stopMovie();
    stopAnimation();
    if (mode == Browse && !viewed())
      return;
    if (mode == Browse) {
      mask = 0;
      except.clear();
      row = Up;
    }
    zoom = false;
    buttons.clear();
    viewport = {};
    mode = Groups;
    loader->plan({});
    hint.clear();
    redraw();
  }
  void choose(int i, bool take) {
    row = i;
    if (take)
      mask |= bit(i);
    else
      mask &= ~bit(i);
    redraw();
  }
  int amount() const {
    int n = 0;
    for (int s = Up; s <= Plain; s++)
      if (bit(s) & mask)
        n += a.count[s];
    return n;
  }
  void preview() {
    if (!amount()) {
      mode = Browse;
      resetView();
      note(L"所有照片均保留在原处");
      return;
    }
    candidates = a.select(mask);
    previewPos = 0;
    for (auto it = except.begin(); it != except.end();) {
      if (!(mask & bit(a.files[*it].state)))
        it = except.erase(it);
      else
        ++it;
    }
    travel = 1;
    mode = Previewing;
    resetView();
  }
  void exempt() {
    if (!except.erase(index()))
      except.insert(index());
    redraw();
  }
  void confirm() {
    int n = int(candidates.size() - except.size());
    if (!n) {
      note(L"已全部排除，按 Esc 返回");
      return;
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t dir[80];
    swprintf(dir, 80, L"LightPick_待删_%04d%02d%02d_%02d%02d%02d", now.wYear,
             now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    string dest = fs::path(dir).u8string();
    array<int, 4> count{};
    for (int i : candidates)
      if (!except.count(i))
        ++count[a.files[i].state];
    wstring msg = L"将移动 " + to_wstring(n) + L" 个原文件到以下子文件夹\n\n" +
                  (a.folder / dir).wstring() + L"\n\n";
    for (int s = Up; s <= Plain; s++)
      if (count[s])
        msg += names[s] + L"    " + to_wstring(count[s]) + L" 张\n";
    msg += L"\n未审核和已排除的照片会留在原处。可在资源管理器中移回原文件夹。\n"
           L"\n确定移动？";
    stopMovie();
    modal = true;
    int answer = MessageBoxW(win, msg.c_str(), L"确认整理",
                             MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING);
    modal = false;
    if (answer != IDYES)
      return;
    busy = moving = true;
    failed = false;
    loader->clear(++epoch);
    hint.clear();
    redraw();
    job = thread([this, dest] {
      try {
        batch = moveBatch(a, mask, except, dest);
      } catch (...) {
        failed = true;
      }
      PostMessageW(win, BatchReady, 0, 0);
    });
  }
  void finishedMove() {
    job.join();
    wstring msg = failed ? L"处理发生异常，请检查文件夹和写入权限。"
                         : L"已移动 " + to_wstring(batch.moved) +
                               L" 张，跳过 " + to_wstring(batch.skipped) +
                               L" 张。\n\n" + batch.location.wstring();
    if (!failed && batch.skipped)
      msg += L"\n\n文件可能已变动、被占用或没有写入权限。";
    stopMovie();
    modal = true;
    MessageBoxW(win, msg.c_str(), L"整理结果",
                MB_OK | (failed ? MB_ICONWARNING : MB_ICONINFORMATION));
    modal = false;
    busy = false;
    open(a.folder);
    moving = true;
  }
  void fullscreen() {
    if (!full) {
      GetWindowPlacement(win, &saved);
      MONITORINFO mi{sizeof(MONITORINFO)};
      GetMonitorInfoW(MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &mi);
      auto &r = mi.rcMonitor;
      SetWindowLongPtrW(win, GWL_STYLE,
                        GetWindowLongPtrW(win, GWL_STYLE) &
                            ~WS_OVERLAPPEDWINDOW);
      SetWindowPos(win, HWND_TOP, r.left, r.top, r.right - r.left,
                   r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
      SetWindowLongPtrW(win, GWL_STYLE,
                        GetWindowLongPtrW(win, GWL_STYLE) |
                            WS_OVERLAPPEDWINDOW);
      SetWindowPlacement(win, &saved);
      SetWindowPos(win, nullptr, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    full = !full;
  }
#include "playback.inc"
#include "performance_ui.inc"
#include "controls.inc"
#include "appearance.inc"
#include "preferences_ui.inc"
  void progress(int top, bool compact) {
    int x = 0, done = 0;
    for (int s : {Up, Down, Plain, Unseen}) {
      done += a.count[s];
      int edge = int(int64_t(w) * done / a.size());
      fill(x, top, edge - x, p(4), tint[s]);
      x = edge;
    }
    if (compact)
      return;
    int stride = min(w / 4, p(180));
    x = w / 2 - stride * 2;
    for (int s : {Up, Down, Plain, Unseen}) {
      label(x, top + p(5), stride, p(31),
            names[s] + L"   " + to_wstring(a.count[s]), s ? tint[s] : muted, 13,
            true);
      x += stride;
    }
  }
  void groupPage() {
    progress(0, false);
    int width = min(w - p(42), p(660)), x = (w - width) / 2,
        y = max(p(42), (h - p(396)) / 2);
    label(x, y, width, p(44), L"整理已审照片", fg, 25, true, DT_LEFT);
    label(x, y + p(45), width, p(24),
          L"已审 " + to_wstring(a.size() - a.count[0]) + L" / " +
              to_wstring(a.size()) + L"    ·    未审核的 " +
              to_wstring(a.count[0]) + L" 张始终留在原处",
          muted, 14, false, DT_LEFT);
    y += p(88);
    for (int i = Up; i <= Plain; i++) {
      bool take = mask & bit(i);
      fill(x, y, width, p(60), row == i ? soft : surface, 9);
      if (row == i)
        fill(x, y + p(12), p(4), p(36), tint[i], 2);
      label(x + p(22), y, width - p(296), p(60),
            names[i] + L"    " + to_wstring(a.count[i]) + L" 张", tint[i], 16,
            true, DT_LEFT);
      button(
          x + width - p(265), y + p(10), p(110), p(40), L"原处保留",
          [this, i] { choose(i, false); }, take ? bg : accent,
          take ? muted : bg);
      button(
          x + width - p(147), y + p(10), p(134), p(40), L"移至待删",
          [this, i] { choose(i, true); }, take ? danger : bg,
          take ? bg : muted);
      y += p(68);
    }
    label(x, y, width, p(32),
          L"待删文件会移到当前目录下的新文件夹，可手动移回。", muted, 14, false,
          DT_LEFT);
    y += p(46);
    button(x, y, p(132), p(43), L"返回", [this] {
      mode = Browse;
      resetView();
    });
    button(
        x + width - p(232), y, p(232), p(43),
        amount() ? L"复核 " + to_wstring(amount()) + L" 张" : L"全部保留",
        [this] { preview(); }, accent, bg);
  }
#include "viewer.inc"
  void paint() {
    PAINTSTRUCT ps{};
    HDC windowDC = BeginPaint(win, &ps);
    if (!w || !h) {
      EndPaint(win, &ps);
      return;
    }
    dc = CreateCompatibleDC(windowDC);
    auto back = CreateCompatibleBitmap(windowDC, w, h);
    auto prev = SelectObject(dc, back);
    SetBkMode(dc, TRANSPARENT);
    fill(0, 0, w, h, bg);
    buttons.clear();
    viewport = {};
    hoverIcon = None;
    if (busy)
      label(0, 0, w, h, moving ? L"正在整理文件…" : L"正在读取文件夹…", fg, 19,
            true);
    else if (config >= 0)
      settingsView();
    else if (!a.size())
      home();
    else if (mode == Groups)
      groupPage();
    else
      viewer();
    if (!busy && hoverIcon != None && config < 0) {
      int tw = p(192), th = p(32);
      int x = clamp(int(mouse.x) - tw / 2, p(5), max(p(5), w - tw - p(5)));
      int y = p(a.size() ? 56 : 58);
      fill(x, y, tw, th, soft, 8);
      label(x, y, tw, th,
            wstring(defaults[hoverIcon].name) + L"    " + shortcut(hoverIcon),
            fg, 13);
    }
    if (!hint.empty() && !busy) {
      int width = min(w - p(28), max(p(210), int(hint.size() + 2) * p(16)));
      int y = h - p(70);
      fill((w - width) / 2, y, width, p(40), soft, 9);
      label((w - width) / 2, y, width, p(40), hint, fg, 14);
    }
    BitBlt(windowDC, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, prev);
    DeleteObject(back);
    DeleteDC(dc);
    EndPaint(win, &ps);
  }
  void tick() {
    if (config == 2 && GetTickCount64() - lastPerfPaint >= 500) {
      lastPerfPaint = GetTickCount64();
      redraw();
    }
    if (minimal && config < 0 && !busy && !modal && mode == Browse &&
        tracking && !drag && GetForegroundWindow() == win &&
        GetTickCount64() - mouseAt > 1700) {
      POINT cursor;
      GetCursorPos(&cursor);
      if (WindowFromPoint(cursor) == win) {
        ScreenToClient(win, &cursor);
        if (PtInRect(&viewport, cursor))
          SetCursor(nullptr);
      }
    }
    if (!hint.empty() && GetTickCount64() >= until) {
      hint.clear();
      redraw();
    }
    if (!ready && !loadFailed && inViewer() &&
        GetTickCount64() - waitingSince >= 350) {
      auto progress = loader->prioritize(imageKey(index(), 1));
      if (progress == LoadQueue::Progress::Missing)
        plan();
      bool queued = progress == LoadQueue::Progress::Queued;
      if (!waitingPreview || queued != queuedPreview ||
          progress == LoadQueue::Progress::Finished)
        redraw();
      queuedPreview = queued;
      waitingPreview = true;
    }
    if (config < 0 && stripDirty && !busy && mode != Groups) {
      stripDirty = false;
      if (showRail() || deck)
        redraw();
    }
    if (config < 0 && !busy && !modal && mode == Browse && ready && a.size() &&
        !a.failed && GetForegroundWindow() == win && !IsIconic(win) &&
        GetTickCount64() - seenAt >= 500 && a.files[a.pos].state == Unseen)
      viewed();
  }
  void input(fs::path path) {
    error_code ec;
    if (fs::is_regular_file(path, ec))
      path = path.parent_path();
    open(path);
  }
  LRESULT event(UINT msg, WPARAM wp, LPARAM lp) {
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_CREATE: {
      dpi = GetDpiForWindow(win);
      PWSTR local = nullptr;
      if (FAILED(
              SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        return -1;
      store = fs::path(local) / "LightPick";
      CoTaskMemFree(local);
      error_code ec;
      fs::create_directories(store, ec);
      if (ec) {
        MessageBoxW(win, L"无法创建本地进度目录", L"LightPick", MB_ICONERROR);
        return -1;
      }
      string line;
      if (getline(ifstream(store / "last.txt", ios::binary), line))
        try {
          last = fs::u8path(line);
        } catch (...) {
        }
      ifstream settings(store / "options.txt");
      load(settings);
      BOOL dark = TRUE;
      DwmSetWindowAttribute(win, 20, &dark, sizeof(dark));
      loader = make_unique<Loader>(win, tuning.current());
      loader->jpegMode = jpegMode;
      player = make_unique<Player>(embeddedFrames);
      DragAcceptFiles(win, TRUE);
      SetTimer(win, 1, 100, nullptr);
      return 0;
    }
    case WM_SIZE:
      faces.clear();
      buttons.clear();
      w = LOWORD(lp);
      h = HIWORD(lp);
      plan();
      redraw();
      return 0;
    case WM_DPICHANGED: {
      dpi = LOWORD(wp);
      auto r = (RECT *)lp;
      SetWindowPos(win, nullptr, r->left, r->top, r->right - r->left,
                   r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      redraw();
      return 0;
    }
    case WM_GETMINMAXINFO:
      ((MINMAXINFO *)lp)->ptMinTrackSize = {p(700), p(530)};
      return 0;
    case WM_DROPFILES: {
      HDROP d = (HDROP)wp;
      vector<wchar_t> path(DragQueryFileW(d, 0, nullptr, 0) + 1);
      DragQueryFileW(d, 0, path.data(), UINT(path.size()));
      DragFinish(d);
      if (config < 0 && !busy && !modal && mode == Browse)
        input(path.data());
      return 0;
    }
    case WM_ACTIVATE:
      if (LOWORD(wp) == WA_INACTIVE) {
        stopMovie();
        stopAnimation();
        wheel = {};
        redraw();
      }
      if (LOWORD(wp) != WA_INACTIVE) {
        seenAt = GetTickCount64();
        redraw();
      }
      break;
    case WM_MOUSEWHEEL:
      if ((GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) && config < 0) {
        ScreenToClient(win, &pt);
        wheelZoom(pt, GET_WHEEL_DELTA_WPARAM(wp));
        return 0;
      }
      wheelMove(GET_WHEEL_DELTA_WPARAM(wp));
      return 0;
    case WM_RBUTTONUP:
      menu(pt);
      return 0;
    case WM_TIMER:
      if (wp == 3) {
        movieTick();
        return 0;
      }
      if (wp == 4) {
        KillTimer(win, 4);
        if (replayPending && ready && !playing)
          startMovie();
        replayPending = false;
        return 0;
      }
      if (wp == 2) {
        animate();
        return 0;
      }
      tick();
      return 0;
    case WM_SYSKEYDOWN:
      if (wp != VK_F10 || (lp & (1L << 29)))
        break;
      [[fallthrough]];
    case WM_KEYDOWN:
      key((int)wp, lp & (1L << 30));
      return 0;
    case WM_LBUTTONDOWN:
      if (busy || modal)
        return 0;
      if (pendingNext) {
        stopAnimation();
        redraw();
      }
      if (config == 2)
        commitNumber();
      for (auto &b : buttons)
        if (PtInRect(&b.area, pt)) {
          auto fn = b.click;
          fn();
          return 0;
        }
      clickCandidate = ready && !playing && movieKind != MovieKind::Still &&
                       PtInRect(&viewport, pt);
      if ((zoom || clickCandidate) && PtInRect(&viewport, pt)) {
        press = pt;
        drag = zoom;
        down = pt;
        SetCapture(win);
      }
      return 0;
    case WM_LBUTTONDBLCLK:
      if (config == 2)
        return event(WM_LBUTTONDOWN, wp, lp);
      KillTimer(win, 4);
      replayPending = clickCandidate = false;
      if (config < 0 && !busy && mode != Groups && PtInRect(&viewport, pt))
        toggleZoom();
      return 0;
    case WM_MOUSELEAVE:
      tracking = false;
      mouse = {-1, -1};
      redraw();
      return 0;
    case WM_MOUSEMOVE:
      mouseAt = GetTickCount64();
      if (!tracking) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, win, 0};
        TrackMouseEvent(&t);
        tracking = true;
      }
      for (auto &b : buttons)
        if (PtInRect(&b.area, pt) != PtInRect(&b.area, mouse)) {
          redraw();
          break;
        }
      mouse = pt;
      if (clickCandidate &&
          (abs(pt.x - press.x) > GetSystemMetrics(SM_CXDRAG) ||
           abs(pt.y - press.y) > GetSystemMetrics(SM_CYDRAG)))
        clickCandidate = false;
      if (drag) {
        panX += pt.x - down.x;
        panY += pt.y - down.y;
        down = pt;
        redraw();
      }
      return 0;
    case WM_LBUTTONUP:
      if (clickCandidate && PtInRect(&viewport, pt) &&
          abs(pt.x - press.x) <= GetSystemMetrics(SM_CXDRAG) &&
          abs(pt.y - press.y) <= GetSystemMetrics(SM_CYDRAG)) {
        replayPending = true;
        SetTimer(win, 4, GetDoubleClickTime(), nullptr);
      }
      clickCandidate = drag = false;
      if (GetCapture() == win)
        ReleaseCapture();
      return 0;
    case WM_CAPTURECHANGED:
      clickCandidate = false;
      drag = false;
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && !busy) {
        POINT point;
        GetCursorPos(&point);
        ScreenToClient(win, &point);
        for (auto &b : buttons)
          if (PtInRect(&b.area, point)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
          }
        if (zoom && PtInRect(&viewport, point)) {
          SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
          return TRUE;
        }
      }
      break;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
      paint();
      return 0;
    case ImageReady:
      if (config < 0 && (int)wp == epoch && !busy && mode != Groups &&
          total()) {
        bool nearCard = false;
        if (deck && lp >= 0)
          for (int delta : {-2, -1, 1, 2}) {
            int n = position() + delta;
            if (n >= 0 && n < total() && id(n) == lp)
              nearCard = true;
          }
        if (lp == index() || nearCard)
          redraw();
        else if (lp < 0)
          stripDirty = true;
      }
      return 0;
    case AlbumReady:
      finishedOpen();
      return 0;
    case BatchReady:
      finishedMove();
      return 0;
    case WM_CLOSE:
      if (config == 2)
        commitNumber();
      if (!busy && !modal)
        DestroyWindow(win);
      return 0;
    case WM_DESTROY:
      stopAnimation();
      faces.clear();
      KillTimer(win, 1);
      if (job.joinable())
        job.join();
      stopMovie();
      player.reset();
      loader.reset();
      for (auto &f : fonts)
        DeleteObject(f.second);
      PostQuitMessage(0);
      return 0;
    }
    return DefWindowProcW(win, msg, wp, lp);
  }
};
static App app;
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  if (!app.win)
    app.win = hwnd;
  return app.event(msg, w, l);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR args, int show) {
  constexpr wchar_t flag[] = L"--lp-decode ";
  if (args && !wcsncmp(args, flag, std::size(flag) - 1))
    return decoderChild(args + std::size(flag) - 1);
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
    return 1;
  struct LibraryScope {
    LibraryScope() { heif_init(nullptr); }
    ~LibraryScope() { heif_deinit(); }
  } scope;
  WNDCLASSW c{};
  c.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
  c.hInstance = instance;
  c.lpfnWndProc = WindowProc;
  c.lpszClassName = L"LightPickViewer";
  c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassW(&c);
  HWND win = CreateWindowExW(0, c.lpszClassName, L"LightPick   ·   轻选",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             1150, 770, nullptr, nullptr, instance, nullptr);
  if (!win) {
    CoUninitialize();
    return 1;
  }
  ShowWindow(win, show == SW_SHOWMINIMIZED ? show : SW_SHOWMAXIMIZED);
  UpdateWindow(win);
  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv && argc > 1)
    app.input(argv[1]);
  LocalFree(argv);
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return 0;
}
