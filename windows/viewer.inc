// Cache a fitted copy, so repeated frames only move or blend screen-size
// bitmaps.
void renderFace(int i, const Image &im, int x, int y, int width, int height,
                double light, double fit) {
  if (!im || width < 1 || height < 1)
    return;
  int dw = max(1, int(round(im->w * fit))),
      dh = max(1, int(round(im->h * fit)));
  auto &entry = faces[i];
  entry.stamp = ++faceSeq;
  if (faces.size() > 5) {
    auto it = min_element(faces.begin(), faces.end(), [](auto &a, auto &b) {
      return a.second.stamp < b.second.stamp;
    });
    if (it != faces.end() && it->first != i)
      faces.erase(it);
  }
  HDC src = CreateCompatibleDC(dc);
  if (!src) {
    bitmap(im, x, y, width, height);
    return;
  }
  if (entry.iw != dw || entry.ih != dh || entry.src.lock() != im) {
    if (entry.pic)
      DeleteObject(entry.pic);
    entry.pic = CreateCompatibleBitmap(dc, dw, dh);
    if (!entry.pic) {
      DeleteDC(src);
      bitmap(im, x, y, width, height);
      return;
    }
    auto old = SelectObject(src, entry.pic);
    auto dest = dc;
    dc = src;
    fill(0, 0, dw, dh, RGB(7, 8, 10));
    bitmap(im, 0, 0, dw, dh);
    dc = dest;
    SelectObject(src, old);
    entry.iw = dw;
    entry.ih = dh;
    entry.src = im;
  }
  auto old = SelectObject(src, entry.pic);
  if (light > .999 && width == dw && height == dh)
    BitBlt(dc, x, y, dw, dh, src, 0, 0, SRCCOPY);
  else {
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, BYTE(clamp(light, 0., 1.) * 255), 0};
    AlphaBlend(dc, x, y, width, height, src, 0, 0, dw, dh, blend);
  }
  SelectObject(src, old);
  DeleteDC(src);
}
void strip(int top, int space) {
  int step = p(76), left = p(10), tw = space - 2 * left, th = step - p(12);
  fill(0, top, space, h - top, RGB(19, 22, 27));
  fill(space - 1, top, 1, h - top, soft);
  int num = min({total(), 42, max(1, (h - top - p(8)) / step)});
  int start = clamp(position() - num / 2, 0, total() - num),
      y = top + (h - top - num * step) / 2 + p(6);
  for (int k = start; k < start + num; k++, y += step) {
    int i = id(k), s = a.files[i].state;
    bool current = k == position();
    if (current || hot(0, y - p(5), space, step))
      fill(left - p(3), y - p(3), tw + p(6), th + p(6),
           current ? accent : muted, 9);
    fill(left - p(1), y - p(1), tw + p(2), th + p(2), bg, 7);
    auto im = loader->get(imageKey(i, 0));
    int state = SaveDC(dc);
    HRGN clip =
        CreateRoundRectRgn(left, y, left + tw + 1, y + th + 1, p(12), p(12));
    SelectClipRgn(dc, clip);
    DeleteObject(clip);
    fill(left, y, tw, th, soft);
    if (im)
      bitmap(im, left, y, tw, th, true);
    RestoreDC(dc, state);
    if (mode == Previewing || s != Unseen) {
      COLORREF c =
          mode == Previewing ? (except.count(i) ? accent : danger) : tint[s];
      dot(left + p(11), y + p(11), p(7), bg);
      dot(left + p(11), y + p(11), p(5), c);
    }
    target(0, y - p(5), space, step, [this, k] { go(k); });
  }
}
void bar(int height) {
  bool check = mode == Previewing;
  fill(0, 0, w, height, surface);
  int y = (height - p(34)) / 2;
  wstring n = to_wstring(position() + 1) + L" / " + to_wstring(total());
  if (check) {
    button(p(10), y, p(76), p(34), L"返回", [this] { groups(); });
    int right = w - p(269);
    bool keep = except.count(index());
    button(right, y, p(99), p(34), keep ? L"恢复移动" : L"排除此张",
           [this] { exempt(); });
    button(
        w - p(160), y, p(150), p(34),
        L"确认移动 " + to_wstring(candidates.size() - except.size()) + L" 张",
        [this] { confirm(); }, danger, bg);
    label(p(96), 0, right - p(106), height,
          L"复核    " + n + L"      " +
              a.files[index()].file.filename().wstring(),
          fg, 14, true);
    return;
  }
  iconButton(p(8), y, 0xE8B7, Pick);
  iconButton(p(46), y, 0xE8B3, Rail, rail);
  iconButton(p(84), y, 0xE8A9, Deck, deck);
  int right = w - p(238);
  iconButton(right, y, 0xE7AD, RotateCW);
  right += p(37);
  iconButton(right, y, 0xE7A7, UndoTag);
  iconButton(right + p(37), y, 0xE740, Focus);
  iconButton(right + p(74), y, 0xE713, Settings);
  button(w - p(84), y, p(74), p(34), L"整理", [this] { groups(); }, accent, bg);
  int counts = w > p(940) ? p(63) : p(48);
  int edge = right - counts * 4 - p(46);
  for (int state : {Up, Down, Plain, Unseen}) {
    int x = edge + (state ? state - 1 : 3) * counts;
    if (state == Up || state == Down)
      triangle(x + p(6), height / 2, p(5), state, tint[state]);
    else
      dot(x + p(6), height / 2, p(4), state ? tint[state] : muted);
    label(x + p(16), 0, counts - p(17), height, to_wstring(a.count[state]),
          state ? tint[state] : muted, 13, true, DT_LEFT);
  }
  int start = p(132);
  int space = edge - start - p(9);
  if (space > p(60)) {
    label(start, 0, space, height,
          n + (space > p(188)
                   ? L"      " + a.files[index()].file.filename().wstring()
                   : L""),
          fg, 13, true, DT_LEFT);
  }
}
void cards(int x, int y, int width, int height, const Image &centre) {
  double t =
      turnAt ? clamp(double(GetTickCount64() - turnAt) / 210., 0., 1.) : 1.;
  double shift = turn * (1. - t) * (1. - t) * (1. - t);
  struct Draw {
    int offset;
    double lane;
  };
  array<Draw, 5> order{};
  for (int i = -2; i <= 2; ++i)
    order[i + 2] = {i, i + shift};
  sort(order.begin(), order.end(),
       [](auto &a, auto &b) { return abs(a.lane) > abs(b.lane); });
  int savedDC = SaveDC(dc);
  IntersectClipRect(dc, x, y, x + width, y + height);
  for (auto card : order) {
    int k = position() + card.offset;
    if (k < 0 || k >= total() || abs(card.lane) >= 1.9)
      continue;
    int i = id(k);
    Image pic = card.offset ? loader->get(imageKey(i, 1)) : centre;
    if (!pic && card.offset)
      pic = loader->get(imageKey(i, 0));
    if (!pic)
      continue;
    auto box = cardBox(x, y, width, height, pic->w, pic->h, card.lane);
    int l = box.left, r = l + box.width, ty = box.top;
    if (r <= x || l >= x + width)
      continue;
    double fit = min(width * .825 / pic->w, height * .975 / pic->h);
    bool neighbor = card.offset && !turnAt;
    if (neighbor) {
      auto mainBox = cardBox(x, y, width, height, centre->w, centre->h, 0);
      int begin = card.offset < 0 ? max(l, x)
                                  : max(l, mainBox.left + mainBox.width + p(7));
      int end =
          card.offset < 0 ? min(r, mainBox.left - p(7)) : min(r, x + width);
      if (end > begin) {
        if (hot(begin, ty, end - begin, box.height))
          box.light += .16;
        target(begin, ty, end - begin, box.height, [this, k] { go(k); });
      }
    }
    fill(l - p(7), ty - p(7), box.width + p(14), box.height + p(14),
         RGB(7, 8, 10), 9);
    fill(l - p(1), ty - p(1), box.width + p(2), box.height + p(2),
         mix(bg, soft, box.light), 3);
    fill(l, ty, box.width, box.height, RGB(7, 8, 10));
    renderFace(i, pic, l, ty, box.width, box.height, box.light, fit);
  }
  RestoreDC(dc, savedDC);
}
void pulseOverlay(int x, int y, int width, int height) {
  if (!flashAt)
    return;
  double t = clamp(
      double(GetTickCount64() - flashAt) / (pendingNext ? 165. : 325.), 0., 1.);
  bool up = flashState == Up;
  auto c = tint[flashState];
  int thick = p(motion ? max(1, int(5 * (1. - t))) : 3);
  int cx = x + width / 2;
  int gap = p(56) + (motion ? int(p(28) * pow(1 - t, 2)) : 0);
  int cy = flashState == Plain ? y + height / 2
           : up                ? y + gap
                               : y + height - gap;
  int radius = p(25) + (motion ? int(p(5) * sin(t * 3.14159265)) : 0);
  fill(x, y, width, thick, c);
  fill(x, y + height - thick, width, thick, c);
  fill(x, y, thick, height, c);
  fill(x + width - thick, y, thick, height, c);
  dot(cx, cy, radius + p(3), bg);
  dot(cx, cy, radius, c);
  if (flashState == Plain)
    fill(cx - p(10), cy - p(2), p(20), p(4), bg, 2);
  else {
    int sign = up ? -1 : 1;
    triangle(cx, cy + sign * p(4), p(12), flashState, bg);
    fill(cx - p(3), cy - p(2) + (up ? 0 : -p(12)), p(6), p(16), bg, 1);
  }
}
void viewer() {
  int i = index(), s = a.files[i].state;
  bool check = mode == Previewing;
  int head = showBar() ? p(46) : 0, top = head + p(4);
  int left = showRail() ? p(110) : 0, width = w - left, height = h - top;
  if (head)
    bar(head);
  progress(head, true);
  if (width < 1 || height < 1)
    return;
  if (left)
    strip(top, left);
  viewport = {left, top, w, h};
  fill(left, top, width, height, RGB(7, 8, 10));
  bool known = false, large = false;
  LoadError error = LoadError::None;
  Image im = loader->get(imageKey(i, 1), &known, &error);
  loadFailed = known && !im;
  if (im)
    autoMovie(im);
  if (zoom && im && highDetail) {
    Image big = loader->get(imageKey(i, 2), &large);
    if (big)
      im = big;
    else if (large) {
      zoom = false;
      note(L"无法放大，已恢复适屏显示");
    }
  }
  if (im) {
    if (movieFrame) {
      movieFrame->sourceWidth = im->sourceWidth;
      movieFrame->sourceHeight = im->sourceHeight;
      im = movieFrame;
    }
    if (zoom)
      bitmap(im, left, top, width, height, false, true);
    else if (deck && !zoom)
      cards(left, top, width, height, im);
    else if (movieFrame)
      bitmap(im, left, top, width, height);
    else {
      double fit = min(double(width) / im->w, double(height) / im->h);
      int tw = max(1, int(round(fit * im->w))),
          th = max(1, int(round(fit * im->h)));
      renderFace(i, im, left + (width - tw) / 2, top + (height - th) / 2, tw,
                 th, 1., fit);
    }
    if (movieKind != MovieKind::Still && !playing) {
      int cx = w - p(24), cy = h - p(24);
      dot(cx, cy, p(14), RGB(22, 25, 30));
      label(cx - p(12), cy - p(13), p(25), p(26), L"▶", accent, 14);
    }
    if (!ready && (!turnAt || GetTickCount64() - turnAt >= 62)) {
      firstShown = clockMs();
      ready = true;
      seenAt = GetTickCount64();
    }
  } else {
    ready = false;
    Image thumb =
        waitingPreview && !known ? loader->get(imageKey(i, 0)) : Image{};
    if (thumb) {
      bitmap(thumb, left, top, width, height);
      fill(left + width / 2 - p(87), h - p(48), p(174), p(32), surface, 9);
      label(left + width / 2 - p(87), h - p(48), p(174), p(32),
            queuedPreview ? L"缩略预览 · 正在排队" : L"缩略预览 · 正在载入",
            muted, 13);
    } else if (known) {
      const wchar_t *reason = L"无法读取图片";
      switch (error) {
      case LoadError::Worker:
        reason = L"解码进程无法启动或已退出";
        break;
      case LoadError::StartTimeout:
        reason = L"解码进程启动超时";
        break;
      case LoadError::ReadTimeout:
        reason = L"读取 JPEG 文件超时";
        break;
      case LoadError::JpegTimeout:
        reason = L"libjpeg-turbo 解码超时";
        break;
      case LoadError::CodecTimeout:
        reason = L"系统或其他格式读图超时";
        break;
      case LoadError::TransferTimeout:
        reason = L"图像传输超时";
        break;
      default:
        break;
      }
      int mid = top + height / 2;
      label(left, mid - p(60), width, p(29), reason, fg, 16, true);
      label(left, mid - p(29), width, p(26), L"审核状态未变，可继续翻页", muted,
            13);
      button(left + width / 2 - p(56), mid + p(12), p(112), p(34), L"重新载入",
             [this, i] {
               if (total() && mode != Groups && i == index()) {
                 loader->retry(imageKey(i, 1));
                 resetView();
               }
             });
    } else if (waitingPreview)
      label(left, top, width, height,
            queuedPreview ? L"正在等待解码线程，可以继续翻页"
                          : L"正在载入图片，可以继续翻页",
            muted, 14);
    else
      for (int n = -1; n <= 1; n++)
        dot(left + width / 2 + n * p(13), top + height / 2, p(3),
            n ? soft : muted);
  }
  if (check) {
    bool keep = except.count(i);
    fill(w - p(102), top + p(12), p(90), p(31), keep ? accent : danger, 15);
    label(w - p(102), top + p(12), p(90), p(31), keep ? L"已排除" : L"待移动",
          bg, 14, true);
  } else {
    int cx = w - p(23), cy = top + p(21);
    dot(cx, cy, p(13), RGB(20, 22, 26));
    if (s == Up || s == Down)
      triangle(cx, cy, p(8), s, tint[s]);
    else
      dot(cx, cy, p(6), s == Plain ? accent : RGB(122, 130, 148));
  }
  if (zoom && head) {
    fill(left + p(12), top + p(12), p(96), p(30), surface, 7);
    label(left + p(12), top + p(12), p(96), p(30),
          to_wstring(max(1, int(round(100 * manualScale)))) + L"%", fg, 13);
  }
  pulseOverlay(left, top, width, height);
}
