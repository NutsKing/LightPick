// These methods run on the window thread only. Neighbours, thumbnails and
// the loading screen never start playback or consume the first view.
void stopMovie() {
  KillTimer(win, 3);
  KillTimer(win, 4);
  replayPending = clickCandidate = false;
  if (playing && player)
    player->cancel();
  playing = false;
  movieFrame.reset();
}
bool inViewer() const {
  return !busy && !modal && config < 0 && mode != Groups && total() > 0 &&
         !IsIconic(win) && GetForegroundWindow() == win;
}
void startMovie() {
  if (!inViewer() || !player || movieKind == MovieKind::Still)
    return;
  stopMovie();
  const auto &pic = a.files[index()];
  player->start(pic.file, movieKind, pic.quarter);
  playing = true;
  nextFrame = 0;
  SetTimer(win, 3, 10, nullptr);
}
void autoMovie(const Image &im) {
  movieKind = im->movie;
  if (checkedMovie || movieKind == MovieKind::Still || turnAt || !inViewer())
    return;
  checkedMovie = true;
  const auto &pic = a.files[index()];
  movieKey = pic.file.u8string() + "|" + to_string(pic.bytes) + "|" +
             to_string(pic.stamp);
  if (!played.count(movieKey))
    startMovie();
}
void movieTick() {
  if (!playing)
    return;
  if (!inViewer()) {
    stopMovie();
    redraw();
    return;
  }
  auto now = GetTickCount64();
  if (now < nextFrame)
    return;
  TimedPic frame;
  auto status = player->pop(frame);
  if (status == Player::Waiting)
    return;
  if (status == Player::Frame) {
    if (!movieFrame)
      played.insert(movieKey);
    movieFrame = move(frame.image);
    nextFrame =
        (!nextFrame || now - nextFrame > 60 ? now : nextFrame) + frame.ms;
  } else {
    stopMovie();
    if (status == Player::Failed)
      note(L"动态内容无法解码，显示静态图");
  }
  redraw();
}
void wheelZoom(POINT at, int delta) {
  wheel = {};
  if (!delta || !inViewer() || drag || !ready || !PtInRect(&viewport, at))
    return;
  auto img = loader->get(imageKey(index(), 1));
  if (!img || !img->sourceWidth || !img->sourceHeight)
    return;
  stopAnimation();
  KillTimer(win, 4);
  replayPending = clickCandidate = false;
  int width = viewport.right - viewport.left,
      height = viewport.bottom - viewport.top;
  double fit = min(width * (deck ? .825 : 1.) / img->sourceWidth,
                   height * (deck ? .975 : 1.) / img->sourceHeight);
  double old = zoom ? manualScale : fit;
  double value = wheelScale(old, fit, delta);
  panX = anchored(panX, at.x - viewport.left - width / 2, old, value,
                  img->sourceWidth, width);
  panY = anchored(panY, at.y - viewport.top - height / 2, old, value,
                  img->sourceHeight, height);

  zoom = value != fit;
  manualScale = value;
  if (!zoom)
    panX = panY = 0;
  plan();
  redraw();
}
