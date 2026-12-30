// Shortcut handling and view state. This file is included inside App.
int screen() const {
  return !a.size()            ? StartScreen
         : mode == Groups     ? GroupScreen
         : mode == Previewing ? CheckScreen
                              : ViewerScreen;
}
bool showRail() const { return rail && (!minimal || mode == Previewing); }
bool showBar() const { return mode == Previewing || (header && !minimal); }
bool hot(int x, int y, int width, int height) const {
  return mouse.x >= x && mouse.y >= y && mouse.x < x + width &&
         mouse.y < y + height;
}
void saveOptions() {
  ofstream out(store / "options.txt");
  Prefs::save(out);
  out.flush();
  if (!out)
    note(L"偏好未保存，请检查磁盘空间");
}
wstring keyName(int v) const {
  wstring name;
  if (v & Ctrl)
    name += L"Ctrl + ";
  if (v & Shift)
    name += L"Shift + ";
  int k = v & 255;
  switch (k) {
  case 27:
    return name + L"Esc";
  case 32:
    return name + L"空格";
  case 13:
    return name + L"Enter";
  case 9:
    return name + L"Tab";
  case 37:
    return name + L"←";
  case 38:
    return name + L"↑";
  case 39:
    return name + L"→";
  case 40:
    return name + L"↓";
  case 188:
    return name + L",";
  case 36:
    return name + L"Home";
  case 35:
    return name + L"End";
  }
  if (k >= 112 && k <= 122)
    return name + L"F" + to_wstring(k - 111);
  if ((k >= 48 && k <= 57) || (k >= 65 && k <= 90))
    return name + wchar_t(k);
  wchar_t buffer[96] = {};
  UINT scan = MapVirtualKeyW(k, MAPVK_VK_TO_VSC);
  GetKeyNameTextW((scan << 16) | ((k >= 33 && k <= 46) ? (1 << 24) : 0), buffer,
                  96);
  return name + (*buffer ? wstring(buffer) : to_wstring(k));
}
wstring shortcut(Action op) const { return keyName(keys[op]); }
void stopAnimation() {
  turn = 0;
  flashAt = turnAt = 0;
  pendingNext = false;
  KillTimer(win, 2);
}
void layoutChanged() {
  buttons.clear();
  viewport = {};
  wheel = {};
  stopAnimation();
  hint.clear();
  plan();
  redraw();
}
void focusMode(bool state) {
  if (state == minimal)
    return;
  minimal = state;
  if (state) {
    restoreFull = full;
    if (!full)
      fullscreen();
  } else if (full != restoreFull)
    fullscreen();
  layoutChanged();
  saveOptions();
}
void option(int i) {
  if ((i == 0 || i == 1) && minimal) {
    focusMode(false);
    if (config < 0 && ((i == 0 && header) || (i == 1 && rail)))
      return;
  }
  switch (i) {
  case 0:
    header = !header;
    break;
  case 1:
    rail = !rail;
    break;
  case 2:
    deck = !deck;
    break;
  case 3:
    motion = !motion;
    break;
  case 4:
    advance = !advance;
    break;
  case 5:
    invert = !invert;
    break;
  }
  layoutChanged();
  saveOptions();
}
void prefsPage(int tab) {
  stopMovie();
  commitNumber();
  config = tab;
  capture = -1;
  page = 0;
  layoutChanged();
  seenAt = GetTickCount64();
}
void toggleZoom() {
  if (!ready)
    return;
  manualScale = 1.;
  zoom = !zoom;
  panX = panY = 0;
  layoutChanged();
}
void rotateView(int delta) {
  int i = index();
  const auto &pic = a.files[i];
  int next = delta ? (pic.quarter + delta + 4) % 4 : 0;
  if (next == pic.quarter)
    return;
  if (!a.save(i, pic.state, next, mode == Browse)) {
    note(L"无法保存旋转角度");
    return;
  }
  double savedScale = manualScale;
  bool originalScale = zoom;
  resetView();
  if (originalScale) {
    manualScale = savedScale;
    zoom = true;
    plan();
  }
}
void undoMark() {
  if (history.empty()) {
    note(L"没有可以撤销的标记");
    return;
  }
  auto [i, previous] = history.back();
  if (i != a.pos && !viewed())
    return;
  if (!a.save(i, previous)) {
    note(L"无法保存撤销结果");
    return;
  }
  history.pop_back();
  if (i != a.pos)
    travel = i > a.pos ? 1 : -1;
  a.pos = i;
  resetView();
  pulse(previous, false);
}
void pulse(int state, bool forward) {
  flashState = state;
  flashAt = GetTickCount64();
  pendingNext = forward;
  SetTimer(win, 2, 16, nullptr);
  redraw();
}
void animate() {
  auto now = GetTickCount64();
  if (turnAt && now - turnAt >= 210) {
    turnAt = 0;
    turn = 0;
  }
  if (flashAt && now - flashAt >= (pendingNext ? 165u : 325u)) {
    bool forward = pendingNext;
    pendingNext = false;
    flashAt = 0;
    if (forward && mode == Browse && !busy && !modal && config < 0 &&
        GetForegroundWindow() == win) {
      go(a.pos + 1);
      return;
    }
  }
  if (!turnAt && !flashAt)
    KillTimer(win, 2);
  redraw();
}
void pageBy(int n) {
  if ((config != 1 && config != 3) || capture >= 0)
    return;
  page = clamp(page + n, 0, pageLimit);
  buttons.clear();
  redraw();
}
void wheelMove(int delta) {
  if (busy || modal || drag)
    return;
  int steps = wheel.feed(delta, config < 0 && invert);
  if (!steps)
    return;
  if (config >= 0) {
    pageBy(steps > 0 ? 1 : -1);
    return;
  }
  if (mode == Groups || !a.size())
    return;
  int k = clamp(position() + steps, 0, total() - 1);
  if (k != position())
    go(k);
  else {
    stopAnimation();
    redraw();
  }
}
void copyPicture() {
  if (!ready || !total() || mode == Groups) {
    note(L"图片尚未显示，未复制");
    return;
  }
  const auto &file = a.files[index()];
  if (!file.same()) {
    note(L"文件已变更或无法访问，请重新打开文件夹");
    return;
  }
  if (copyOriginal(win, file.file))
    note(L"已复制图片文件", 1250);
  else
    note(L"写入剪贴板失败，请重试");
}
void pictureInfo() {
  if (!total() || mode == Groups)
    return;
  auto im = loader->get(imageKey(index(), 1));
  if (!im || !ready) {
    note(L"图片尚未显示");
    return;
  }
  const auto &file = a.files[index()];
  wstring msg = file.file.filename().wstring() + L"\n\n";
  if (im->details.jpegTurbo)
    msg += L"JPEG  ·  libjpeg-turbo";
  else if (im->details.webpFrames)
    msg += L"WebP  ·  " + to_wstring(im->details.webpFrames) + L" 帧";
  else if (im->details.heif)
    msg += L"HEIF / HEIC";
  else
    msg += file.file.extension().wstring() + L"  ·  Windows 解码";
  msg += L"\n" + to_wstring(im->sourceWidth) + L" × " +
         to_wstring(im->sourceHeight) + L" 像素  ·  " + to_wstring(file.bytes) +
         L" 字节\n\n";
  switch (im->movie) {
  case MovieKind::Sequence:
    msg += L"已检测到 HEIF 动态序列";
    break;
  case MovieKind::Embedded:
    msg += L"已检测到内嵌视频，播放依赖系统解码器";
    break;
  case MovieKind::WebP:
    msg += L"已检测到动态 WebP";
    break;
  default:
    if (im->details.webpFrames == 1)
      msg += L"仅有一帧静态图像";
    else if (im->details.heif)
      msg += L"未检测到支持的动态序列或内嵌视频";
    else
      msg += L"当前使用静态预览";
  }
  if (im->movie != MovieKind::Still)
    msg += L"\n静止后单击大图可重播";
  if (firstShown && im->finished && viewStart) {
    auto wait = std::max<int64_t>(0, im->started - viewStart);
    auto load =
        std::max<int64_t>(0, im->finished - std::max(im->started, viewStart));
    auto draw =
        std::max<int64_t>(0, firstShown - std::max(im->finished, viewStart));
    msg += L"\n\n首屏用时  " +
           to_wstring(std::max<int64_t>(0, firstShown - viewStart)) + L" 毫秒";
    if (im->finished <= viewStart)
      msg += L"  ·  已缓存";
    else if (im->started < viewStart)
      msg += L"  ·  已提前加载部分数据";
    msg += L"\n排队 " + to_wstring(wait) + L"  ·  读取与解码 " +
           to_wstring(load) + L"  ·  绘制 " + to_wstring(draw) + L"  (毫秒)";
  }
  modal = true;
  MessageBoxW(win, msg.c_str(), L"图片信息", MB_OK);
  modal = false;
  redraw();
}
void doAction(Action op) {
  if (op == None)
    return;
  if (pendingNext || flashAt) {
    stopAnimation();
    redraw();
  }
  if (op == Back) {
    if (zoom)
      toggleZoom();
    else if (mode == Previewing)
      groups();
    else if (mode == Groups) {
      mode = Browse;
      resetView();
    } else if (minimal)
      focusMode(false);
    else if (full)
      fullscreen();
    return;
  }
  switch (op) {
  case CopyPicture:
    copyPicture();
    break;
  case PictureInfo:
    pictureInfo();
    break;
  case Full:
    if (minimal)
      focusMode(false);
    else
      fullscreen();
    break;
  case Help:
    prefsPage(3);
    break;
  case Settings:
    prefsPage(0);
    break;
  case Pick:
    pick();
    break;
  case Resume:
    if (last.empty())
      pick();
    else
      open(last);
    break;
  case Prev:
    go(position() - 1);
    break;
  case Next:
    go(position() + 1);
    break;
  case FirstPic:
    go(0);
    break;
  case LastPic:
    go(total() - 1);
    break;
  case TagUp:
    mark(Up);
    break;
  case TagDown:
    mark(Down);
    break;
  case RotateCW:
    rotateView(1);
    break;
  case RotateCCW:
    rotateView(-1);
    break;
  case ResetAngle:
    rotateView(0);
    break;
  case UndoTag:
    undoMark();
    break;
  case NextFresh: {
    if (!viewed())
      break;
    int i = a.nextUnseen(a.pos + 1);
    if (i >= 0)
      go(i);
    else
      note(L"本文件夹已全部审核");
    break;
  }
  case Header:
    option(0);
    break;
  case Rail:
    option(1);
    break;
  case Deck:
    option(2);
    break;
  case Focus:
    focusMode(!minimal);
    break;
  case AutoNext:
    option(4);
    note(advance ? L"打标后自动翻页" : L"打标后停留当前照片");
    break;
  case Refresh:
    open(a.folder);
    break;
  case Organize:
    groups();
    break;
  case ZoomPic:
  case CheckZoom:
    toggleZoom();
    break;
  case GroupUp:
    row = row == Up ? Plain : row - 1;
    redraw();
    break;
  case GroupDown:
    row = row == Plain ? Up : row + 1;
    redraw();
    break;
  case Leave:
    choose(row, false);
    break;
  case Quarantine:
    choose(row, true);
    break;
  case SwitchGroup:
    choose(row, !(mask & bit(row)));
    break;
  case ContinueGroup:
    preview();
    break;
  case Exclude:
    exempt();
    break;
  case MoveConfirm:
    confirm();
    break;
  default:
    break;
  }
}
void key(int k, bool repeat) {
  if (busy || modal || drag || k == VK_SHIFT || k == VK_CONTROL ||
      k == VK_MENU || k == VK_LWIN || k == VK_RWIN)
    return;
  int v = k | ((GetKeyState(VK_CONTROL) & 0x8000) ? Ctrl : 0) |
          ((GetKeyState(VK_SHIFT) & 0x8000) ? Shift : 0);
  if (config >= 0) {
    if (config == 2 && performanceKey(k))
      return;
    if (repeat)
      return;
    if (capture >= 0) {
      if (k == VK_ESCAPE) {
        capture = -1;
        hint.clear();
        redraw();
        return;
      }
      if (!assignable(v)) {
        note(L"请用字母、数字、方向键或功能键，可配合 Ctrl、Shift");
        return;
      }
      Action conflictKey = conflict(capture, v);
      if (conflictKey != None) {
        note(wstring(L"此键已用于「") + defaults[conflictKey].name +
             L"」，请换一个键");
        return;
      }
      keys[capture] = v;
      capture = -1;
      hint.clear();
      saveOptions();
      redraw();
    } else if (k == VK_ESCAPE || v == keys[Back] || v == keys[Settings])
      prefsPage(-1);
    else if (k == VK_TAB)
      prefsPage((config + 1) % 4);
    else if (k == VK_RIGHT || k == VK_NEXT)
      pageBy(1);
    else if (k == VK_LEFT || k == VK_PRIOR)
      pageBy(-1);
    else if (v == keys[Help])
      prefsPage(3);
    return;
  }
  Action op = k == VK_ESCAPE ? Back : find(v, screen());
  if (repeat && op != Prev && op != Next)
    return;
  doAction(op);
}
void menu(POINT pt) {
  if (busy || modal || drag || config >= 0)
    return;
  stopAnimation();
  redraw();
  HMENU popup = CreatePopupMenu();
  auto item = [&](Action op, wstring title, bool checked = false) {
    if (!(defaults[op].screen & screen()))
      return;
    title += L"\t" + shortcut(op);
    AppendMenuW(popup, MF_STRING | (checked ? MF_CHECKED : 0), op + 1,
                title.c_str());
  };
  if (a.size() && mode != Groups) {
    item(CopyPicture, L"复制图片文件");
    item(PictureInfo, L"图片信息");
    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
  }
  item(Pick, L"打开文件夹");
  item(UndoTag, L"撤销打标");
  item(Organize, L"整理照片");
  if (a.size() && mode != Groups) {
    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
    item(RotateCW, L"顺时针旋转 90°");
    item(RotateCCW, L"逆时针旋转 90°");
    item(ResetAngle, L"恢复原方向");
    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
    item(Header, L"顶部信息栏", showBar());
    item(Rail, L"左侧缩略图", showRail());
    item(Deck, L"卡片模式", deck);
    item(Focus, L"沉浸模式", minimal);
  }
  item(Full, L"全屏", full);
  AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
  item(Settings, L"设置");
  item(Help, L"操作指引");
  ClientToScreen(win, &pt);
  modal = true;
  int pick = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y,
                            0, win, nullptr);
  DestroyMenu(popup);
  modal = false;
  if (pick > 0)
    doAction(Action(pick - 1));
}
