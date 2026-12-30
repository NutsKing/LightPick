void settingsView() {
  int width = min(w - p(60), p(820)), x = (w - width) / 2,
      top = max(p(10), (h - p(660)) / 2);
  int end = min(h - p(12), top + p(660));
  label(x, top, width - p(95), p(45), L"设置", fg, 25, true, DT_LEFT);
  button(
      x + width - p(84), top + p(5), p(84), p(34), L"完成",
      [this] { prefsPage(-1); }, accent, bg);
  int y = top + p(56);
  fill(x, y, width, p(42), surface, 11);
  for (int i = 0; i < 4; i++) {
    int bx = x + i * width / 4;
    bool active = i == config;
    if (active || hot(bx, y, width / 4, p(42)))
      fill(bx + p(4), y + p(4), width / 4 - p(8), p(34),
           active ? RGB(44, 63, 61) : soft, 8);
    label(bx, y, width / 4, p(42),
          i == 0   ? L"外观与浏览"
          : i == 1 ? L"快捷键"
          : i == 2 ? L"性能"
                   : L"操作指引",
          active ? accent : muted, 14, true);
    target(bx, y, width / 4, p(42), [this, i] { prefsPage(i); });
  }
  y += p(54);
  if (config == 2) {
    performanceView(x, y, width, end);
    return;
  }
  if (config == 0) {
    const bool values[] = {header, rail, deck, motion, advance, invert};
    const wchar_t *titles[] = {L"顶部信息栏",     L"左侧缩略图",
                               L"卡片模式",       L"动效",
                               L"打标后自动翻页", L"反转滚轮方向"};
    const wchar_t *details[] = {L"隐藏后只保留进度条与当前照片的色标",
                                L"纵向排列，点击可跳到指定照片",
                                L"两侧显示暗化的相邻照片，点击可切换",
                                L"翻页时滑动卡片，打标时浮现方向提示",
                                L"加入任一标记组后前进，取消标记时停留",
                                L"默认上滚看上一张，下滚看下一张"};
    int dy = (end - y - p(36)) / 6;
    for (int i = 0; i < 6; i++) {
      int r = y + i * dy, mid = r + dy / 2;
      if (hot(x, r, width, dy))
        fill(x, r, width, dy - p(2), surface, 9);
      if (i > 0)
        fill(x + p(15), r, width - p(30), 1, soft);
      label(x + p(15), mid - p(22), width - p(98), p(23), titles[i], fg, 15,
            true, DT_LEFT);
      label(x + p(15), mid + p(1), width - p(98), p(21), details[i], muted, 12,
            false, DT_LEFT);
      int sx = x + width - p(62);
      fill(sx, mid - p(12), p(44), p(24), values[i] ? accent : RGB(70, 77, 91),
           13);
      dot(sx + (values[i] ? p(32) : p(12)), mid, p(8), values[i] ? bg : fg);
      target(x, r, width, dy, [this, i] { option(i); });
    }
    label(x, end - p(32), width, p(32),
          minimal ? L"正在沉浸浏览。调整信息栏或缩略图会退出沉浸模式。"
                  : L"偏好自动保存在这台电脑上",
          muted, 12);
    return;
  }
  int foot = end - p(40);
  if (config == 1) {
    label(x, y, width - p(126), p(34),
          capture < 0 ? L"点击操作后按下新快捷键，支持 Ctrl 和 Shift 组合"
                      : L"请按下新快捷键，Esc 取消",
          capture < 0 ? muted : accent, 13, false, DT_LEFT);
    button(x + width - p(112), y, p(112), p(32), L"恢复默认", [this] {
      modal = true;
      int choice = MessageBoxW(win, L"恢复全部默认快捷键？", L"快捷键",
                               MB_YESNO | MB_DEFBUTTON2);
      modal = false;
      if (choice == IDYES) {
        restore();
        capture = -1;
        saveOptions();
        redraw();
      }
    });
    y += p(44);
    int rows = clamp((foot - y) / p(48), 3, 9), per = rows * 2;
    pageLimit = (ActionCount - 1) / per;
    page = min(pageLimit, page);
    if (capture >= 0)
      page = capture / per;
    int dy = (foot - y) / rows, col = (width - p(14)) / 2;
    for (int j = 0; j < per && page * per + j < ActionCount; j++) {
      int i = page * per + j;
      int xx = x + (j % 2) * (col + p(14)), yy = y + (j / 2) * dy,
          hh = dy - p(6), kw = min(col / 2, p(155));
      bool active = capture == i;
      fill(xx, yy, col, hh,
           active                 ? RGB(40, 70, 62)
           : hot(xx, yy, col, hh) ? soft
                                  : surface,
           8);
      label(xx + p(12), yy, col - kw - p(19), hh, defaults[i].name, fg, 13,
            true, DT_LEFT);
      fill(xx + col - kw - p(7), yy + (hh - p(28)) / 2, kw, p(28),
           active ? accent : bg, 6);
      label(xx + col - kw - p(7), yy, kw, hh,
            active ? L"等待输入" : shortcut(Action(i)), active ? bg : accent,
            13, true);
      target(xx, yy, col, hh, [this, i] {
        capture = i == capture ? -1 : i;
        hint.clear();
        redraw();
      });
    }
  } else {
    using Line = pair<wstring, wstring>;
    vector<Line> help = {
        {L"滚轮 / 翻页", wstring(invert ? L"上滚下一张，下滚上一张"
                                        : L"上滚上一张，下滚下一张") +
                             L"。也可按 " + shortcut(Prev) + L" 和 " +
                             shortcut(Next)},
        {L"复制原文件",
         shortcut(CopyPicture) + L" 复制，去目标文件夹按 Ctrl + V 粘贴"},
        {L"图片信息",
         shortcut(PictureInfo) + L" 查看尺寸、文件大小和动态内容识别结果"},
        {L"性能",
         L"在性能页调整图片缓存、预加载张数和解码线程。翻页方向决定预读方向。"},
        {L"两组标记", shortcut(TagUp) + L" 加入金色组，" + shortcut(TagDown) +
                          L" 加入紫色组。重复取消，反向换组"},
        {L"撤销与跳转", shortcut(UndoTag) + L" 回到上次打标的照片，" +
                            shortcut(NextFresh) + L" 跳到下一张未审核"},
        {L"审片状态",
         L"看过未打标为薄荷绿，未审核为灰色。邻图与缩略图不计已审"},
        {L"沉浸浏览",
         shortcut(Focus) + L" 隐藏两栏并全屏，再按恢复。右键随时打开菜单"},
        {L"独立布局", shortcut(Header) + L" 信息栏，" + shortcut(Rail) +
                          L" 缩略图，" + shortcut(Deck) + L" 卡片模式，" +
                          shortcut(Full) + L" 全屏"},
        {L"旋转图片", shortcut(RotateCW) + L" 顺时针，" + shortcut(RotateCCW) +
                          L" 逆时针，" + shortcut(ResetAngle) +
                          L" 恢复。原文件保持不变"},
        {L"查看细节",
         shortcut(ZoomPic) + L" 或双击切换原始大小，Ctrl + 滚轮缩放，拖动平移"},
        {L"批量整理", shortcut(Organize) + L" 进入整理。" + shortcut(GroupUp) +
                          L" / " + shortcut(GroupDown) + L" 选组，" +
                          shortcut(Leave) + L" 保留，" + shortcut(Quarantine) +
                          L" 移至待删"},
        {L"逐张复核", shortcut(ContinueGroup) + L" 复核，" + shortcut(Exclude) +
                          L" 排除或恢复，" + shortcut(MoveConfirm) +
                          L" 打开最后确认窗口"},
        {L"找回照片", L"从原目录的 LightPick_待删_… 文件夹移回，再按 " +
                          shortcut(Refresh) + L" 刷新"},
        {L"动态照片", L"支持的 HEIC 和 WebP 首次查看播放一遍，静止后单击重播"},
        {L"读图异常", L"点击重新载入。设置 → 性能可切换 JPEG 解码器，按 " +
                          shortcut(PictureInfo) + L" 查看已加载图片的解码方式"},
        {L"支持格式", L"JPG、PNG、HEIC、WebP 等。跳过相机 RAW"},
        {L"设置与帮助", shortcut(Settings) + L" 设置，" + shortcut(Help) +
                            L" 查看指引。Esc 随时返回"},
        {L"LightPick 1.8",
         L"内置 libjpeg-turbo、libheif、libde265 和 libwebp，许可见源码包"}};
    int rows = clamp((foot - y) / p(47), 4, 13);
    pageLimit = (int(help.size()) - 1) / rows;
    page = min(page, pageLimit);
    int dy = (foot - y) / rows;
    for (int r = 0; r < rows && page * rows + r < int(help.size()); r++) {
      const auto &line = help[page * rows + r];
      int yy = y + r * dy;
      fill(x, yy + dy - p(3), width, 1, soft);
      label(x + p(6), yy, p(109), dy, line.first, accent, 14, true, DT_LEFT);
      RECT rect{x + p(122), yy + p(1), x + width - p(4), yy + dy - p(2)};
      label(0, 0, 1, 1, L"", muted, 13);
      auto old = SelectObject(dc, fonts[{p(13), false}]);
      SetTextColor(dc, fg);
      RECT temp = rect;
      DrawTextW(dc, line.second.c_str(), -1, &temp,
                DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
      rect.top +=
          max(0L, (rect.bottom - rect.top - temp.bottom + temp.top) / 2);
      DrawTextW(dc, line.second.c_str(), -1, &rect, DT_WORDBREAK | DT_NOPREFIX);
      SelectObject(dc, old);
    }
  }
  if (pageLimit > 0) {
    int mid = w / 2;
    if (page > 0)
      button(mid - p(143), foot + p(4), p(88), p(32), L"上一页",
             [this] { pageBy(-1); });
    if (page < pageLimit)
      button(mid + p(55), foot + p(4), p(88), p(32), L"下一页",
             [this] { pageBy(1); });
    label(mid - p(55), foot + p(4), p(110), p(32),
          to_wstring(page + 1) + L"  /  " + to_wstring(pageLimit + 1), muted);
  }
}
