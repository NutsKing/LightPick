// Included in App. Changes are applied in-place without clearing the album.
void applyTuning(Tuning next) {
  try {
    loader->tune(next.current());
  } catch (...) {
    note(L"无法增加解码线程，已保留原设置");
    return;
  }
  tuning = next;
  hint.clear();
  plan();
  saveOptions();
  redraw();
}
void commitNumber() {
  if (editing < 0)
    return;
  int row = editing;
  editing = -1;
  if (!digits.empty()) {
    int n = stoi(digits);
    Tuning next = tuning;
    next.change(row, n);
    applyTuning(next);
    if (next.custom.value(row) != n)
      note(L"已调整至允许范围内");
  }
  digits.clear();
  redraw();
}
void nudge(int row, int direction) {
  Tuning next = tuning;
  next.change(row, tuning.current().value(row) + direction * (row ? 1 : 128));
  applyTuning(next);
}
bool performanceKey(int key) {
  if (editing < 0)
    return false;
  if (key == VK_ESCAPE) {
    editing = -1;
    digits.clear();
  } else if (key == VK_RETURN) {
    commitNumber();
  } else if (key == VK_TAB) {
    int row = editing;
    commitNumber();
    editing = (row + ((GetKeyState(VK_SHIFT) & 0x8000) ? 2 : 1)) % 3;
  } else if (key == VK_BACK) {
    if (!digits.empty())
      digits.pop_back();
  } else if (key == VK_UP || key == VK_DOWN) {
    int row = editing;
    commitNumber();
    nudge(row, key == VK_UP ? 1 : -1);
    editing = row;
  } else {
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
      key = '0' + key - VK_NUMPAD0;
    if (key >= '0' && key <= '9' && digits.size() < 5)
      digits += wchar_t(key);
  }
  redraw();
  return true;
}
void performanceView(int x, int y, int width, int end) {
  const wchar_t *names[] = {L"节省内存", L"均衡", L"极速审片", L"自定义"};
  int gap = p(8), cw = (width - gap * 3) / 4, ch = p(60);
  for (int j = 0; j < 4; j++) {
    int bx = x + j * (cw + gap);
    bool active = tuning.profile == j;
    auto t = j == 3 ? tuning.custom : profiles[j];
    fill(bx, y, cw, ch,
         active               ? RGB(37, 66, 59)
         : hot(bx, y, cw, ch) ? soft
                              : surface,
         10);
    label(bx, y + p(5), cw, p(26), names[j], active ? accent : fg, 15, true);
    wstring mem = t.mib % 1024 == 0 ? to_wstring(t.mib / 1024) + L" GB"
                                    : to_wstring(t.mib) + L" MB";
    label(bx, y + p(29), cw, p(25),
          mem + L" · " + to_wstring(t.ahead) + L" 张 · " +
              to_wstring(t.workers) + L" 线程",
          active ? accent : muted, 11);
    target(bx, y, cw, ch, [this, j] {
      Tuning next = tuning;
      next.profile = j;
      applyTuning(next);
    });
  }
  y += ch + p(6);
  label(x + p(6), y, width - p(220), p(27),
        editing < 0
            ? L"点击数值输入，或用 − / + 微调，修改后自动保存。"
            : L"直接输入新数值，Enter 确认，Esc 取消，Tab 切换到下一项。",
        editing < 0 ? muted : accent, 12, false, DT_LEFT);
  const wchar_t *decoders[] = {L"JPEG · 自动（优先 Turbo）",
                               L"JPEG · 仅 libjpeg-turbo",
                               L"JPEG · 仅 Windows WIC"};
  y += p(28);
  auto perf = tuning.current();
  const wchar_t *titles[] = {L"图片缓存", L"预加载照片", L"大图解码线程"};
  const wchar_t *descriptions[] = {
      L"256 – 8192 MB，缓存按需使用，不含解码临时内存",
      L"0 – 64 张，沿翻页方向预读。设为 0 关闭大图预读",
      L"1 – 8 个，缩略图另用一个线程。线程越多，峰值内存越高"};
  const wchar_t *units[] = {L" MB", L" 张", L" 个"};
  int dy = (end - y - p(66)) / 3;
  for (int j = 0; j < 3; j++) {
    int row = y + j * dy, mid = row + dy / 2;
    if (j)
      fill(x + p(5), row, width - p(10), 1, soft);
    int sx = x + width - p(198), by = mid - p(17);
    label(x + p(6), mid - p(21), sx - x - p(14), p(23), titles[j], fg, 15, true,
          DT_LEFT);
    label(x + p(6), mid + p(2), sx - x - p(14), p(20), descriptions[j], muted,
          12, false, DT_LEFT);
    int n = perf.value(j);
    for (int dir : {-1, 1}) {
      int bx = sx + (dir > 0 ? p(158) : 0);
      bool enabled =
          dir < 0 ? n > Performance::minimum[j] : n < Performance::maximum[j];
      if (enabled)
        button(bx, by, p(34), p(34), dir < 0 ? L"−" : L"+",
               [this, j, dir] { nudge(j, dir); });
      else
        label(bx, by, p(34), p(34), dir < 0 ? L"−" : L"+", muted);
    }
    int nx = sx + p(40), nw = p(112);
    bool focus = editing == j;
    fill(nx, by, nw, p(34),
         focus                    ? RGB(37, 66, 59)
         : hot(nx, by, nw, p(34)) ? soft
                                  : surface,
         7);
    label(nx, by, nw, p(34),
          focus && !digits.empty() ? digits + L"│" : to_wstring(n) + units[j],
          focus ? accent : fg, 14, true);
    if (focus)
      fill(nx + p(7), by + p(32), nw - p(14), p(2), accent);
    target(nx, by, nw, p(34), [this, j] {
      editing = j;
      digits.clear();
      redraw();
    });
  }
  button(x + width - p(198), y - p(28), p(192), p(26), decoders[jpegMode],
         [this] { changeJPEG(); });
  auto s = loader->stats();
  int base = end - p(61);
  fill(x, base, width, p(60), surface, 10);
  auto usage = L"缓存  " + to_wstring(s.bytes >> 20) + L" / " +
               to_wstring(perf.mib) + L" MB";
  label(x + p(15), base + p(4), p(210), p(32), usage, accent, 13, true,
        DT_LEFT);
  label(x + p(222), base + p(4), width - p(237), p(32),
        L"已缓存大图 " + to_wstring(s.previews) + L" 张    ·    解码中 " +
            to_wstring(s.active) + L"    ·    等待 " + to_wstring(s.pending),
        muted, 13, false, DT_RIGHT);
  int track = width - p(30);
  fill(x + p(15), base + p(39), track, p(6), soft, 3);
  int used = int(min(1., double(s.bytes) / perf.bytes()) * track);
  if (used)
    fill(x + p(15), base + p(39), used, p(6), accent, 3);
}
