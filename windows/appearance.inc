COLORREF mix(COLORREF a, COLORREF b, double t) {
  auto blend = [t](int x, int y) { return int(x + (y - x) * t + .5); };
  return RGB(blend(GetRValue(a), GetRValue(b)),
             blend(GetGValue(a), GetGValue(b)),
             blend(GetBValue(a), GetBValue(b)));
}
void dot(int cx, int cy, int r, COLORREF col) {
  fill(cx - r, cy - r, 2 * r + 1, 2 * r + 1, col, 100);
}
void poly(initializer_list<POINT> points, COLORREF col) {
  auto brush = CreateSolidBrush(col);
  auto old = SelectObject(dc, brush);
  auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
  Polygon(dc, points.begin(), int(points.size()));
  SelectObject(dc, pen);
  SelectObject(dc, old);
  DeleteObject(brush);
}
void triangle(int x, int y, int r, int direction, COLORREF c) {
  int d = direction == Up ? -1 : 1;
  poly({{x, y + d * r},
        {x - r, y - d * r * 2 / 3},
        {x + r + 1, y - d * r * 2 / 3}},
       c);
}
void glyph(int x, int y, int size, wchar_t ch, COLORREF c, int height = 17) {
  auto &font = fonts[{-p(height), false}];
  if (!font)
    font = CreateFontW(-p(height), 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, 0, L"Segoe MDL2 Assets");
  auto old = SelectObject(dc, font);
  SetTextColor(dc, c);
  RECT r{x, y, x + size, y + size};
  DrawTextW(dc, &ch, 1, &r,
            DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
  SelectObject(dc, old);
}
void iconButton(int x, int y, wchar_t ch, Action action, bool on = false) {
  int side = p(34);
  bool over = hot(x, y, side, side);
  if (over)
    hoverIcon = action;
  if (over || on)
    fill(x, y, side, side, on ? RGB(35, 65, 58) : soft, 8);
  glyph(x, y, side, ch, on ? accent : over ? fg : muted);
  target(x, y, side, side, [this, action] { doAction(action); });
}
void home() {
  int mid = w / 2, cy = max(p(162), h / 2 - p(18));
  iconButton(w - p(98), p(14), 0xE897, Help);
  iconButton(w - p(54), p(14), 0xE713, Settings);
  // Three landscape prints share the same horizon.
  for (int k : {-1, 1, 0}) {
    int tw = p(132), th = p(90);
    int x = mid + k * p(88) - tw / 2, y = cy - p(152) + abs(k) * p(13);
    COLORREF sky = k < 0   ? RGB(134, 127, 185)
                   : k > 0 ? RGB(192, 127, 94)
                           : RGB(97, 173, 165);
    fill(x - p(5), y - p(5), tw + p(10), th + p(10), bg, 14);
    fill(x, y, tw, th, sky, 10);
    int state = SaveDC(dc);
    HRGN clip = CreateRoundRectRgn(x, y, x + tw, y + th, p(20), p(20));
    SelectClipRgn(dc, clip);
    DeleteObject(clip);
    for (int j = 0; j < th; j += 2)
      fill(x, y + j, tw, 2, mix(sky, RGB(246, 217, 172), double(j) / th));
    dot(x + (k > 0 ? p(99) : p(34)), y + p(27), p(12), RGB(255, 235, 191));
    poly({{x, y + p(58)},
          {x + p(46), y + p(36)},
          {x + p(74), y + p(54)},
          {x + p(105), y + p(31)},
          {x + tw, y + p(48)},
          {x + tw, y + th},
          {x, y + th}},
         mix(sky, bg, .32));
    poly({{x, y + p(47)},
          {x + p(56), y + p(73)},
          {x + p(90), y + p(64)},
          {x + tw, y + p(48)},
          {x + tw, y + th},
          {x, y + th}},
         mix(sky, bg, .65));
    poly({{x, y + p(72)},
          {x + p(72), y + p(82)},
          {x + tw, y + p(68)},
          {x + tw, y + th},
          {x, y + th}},
         mix(sky, bg, .84));
    RestoreDC(dc, state);
  }
  label(0, cy - p(43), w, p(56), L"LightPick", fg, 37, true);
  label(0, cy + p(16), w, p(30), L"拖入图片文件夹，开始审片", muted, 15);
  button(
      mid - p(115), cy + p(66), p(230), p(45), L"打开文件夹",
      [this] { pick(); }, accent, bg);
  if (!last.empty()) {
    button(mid - p(115), cy + p(120), p(230), p(42), L"继续上次审片",
           [this] { open(last); });
    label(p(30), cy + p(166), w - p(60), p(26), last.wstring(), muted, 13);
  }
  label(0, h - p(35), w, p(22), L"LightPick   1.6     ·     本地审片",
        RGB(118, 126, 142), 12);
}
