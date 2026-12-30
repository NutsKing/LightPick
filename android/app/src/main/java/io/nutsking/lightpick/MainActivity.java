package io.nutsking.lightpick;

import static io.nutsking.lightpick.Catalog.*;
import static io.nutsking.lightpick.Deck.*;

import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.*;
import android.graphics.drawable.*;
import android.net.Uri;
import android.os.*;
import android.provider.MediaStore;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.*;
import android.widget.*;
import java.text.SimpleDateFormat;
import java.util.*;
import java.util.concurrent.*;

public final class MainActivity extends Activity {
  static final int BG = 0xff0d1014,
      PANEL = 0xff1d2229,
      FG = 0xfff1f5f8,
      MUTED = 0xffa4adb8,
      GREEN = 0xffb5f5d2,
      INK = 0xff123928,
      RED = 0xffffa7a5,
      DARKRED = 0xff40272b;
  static final int F = -1,
      W = -2,
      HOME = 0,
      REVIEW = 1,
      BIN = 2,
      DETAIL = 3,
      PERMISSION = 42,
      TRASH = 43;
  static final String READ = "android.permission.READ_MEDIA_IMAGES",
      PARTIAL = "android.permission.READ_MEDIA_VISUAL_USER_SELECTED",
      OLD = "android.permission.READ_EXTERNAL_STORAGE";
  final ExecutorService worker = Executors.newSingleThreadExecutor();
  FrameLayout root;
  Journal journal;
  SharedPreferences prefs;
  Loader loader;
  Catalog catalog;

  Album album;
  Deck deck;
  int page = HOME, returnPage = HOME, epoch = 0, gridPos = 0;
  boolean reverse, minimal, autoNext, oldest, ready, busy = false, resumed = false;
  int removeMask = 0;
  static final int CANDIDATES = -1;
  int groupView = 0;
  final Set<String> exceptions = new HashSet<>();
  final TextView[] keepOptions = new TextView[4], trashOptions = new TextView[4];
  TextView reviewSelection, selectionInfo;
  int frameId;
  Motion motion;
  Meter meter;
  Bitmap displayed;
  TextView upButton, downButton, marker;
  int markToken;
  boolean controls;
  Viewer viewer;
  String last, version = "";
  int access = -1;
  ArrayList<String> pending = new ArrayList<>();
  GridView grid;
  TextView title, name, hint, status, stamp;
  LinearLayout toolbar, footer;

  Toast toast;

  @Override
  public void onCreate(Bundle b) {
    super.onCreate(b);
    prefs = getSharedPreferences("prefs", MODE_PRIVATE);
    last = prefs.getString("last", ALL);
    reverse = prefs.getBoolean("reverse", false);
    minimal = prefs.getBoolean("minimal", true);
    autoNext = prefs.getBoolean("autoNext", false);
    oldest = prefs.getBoolean("oldest", false);
    if (b != null) {
      page = b.getInt("page");
      returnPage = b.getInt("return");
      // After process death ask for a fresh selection, never revive an incomplete deletion plan.
      groupView = 0;
      if (b.containsKey("pending")) pending = b.getStringArrayList("pending");
    }
    root = new FrameLayout(this);
    getWindow().setDecorFitsSystemWindows(false);
    root.setOnApplyWindowInsetsListener(
        (v, i) -> {
          Insets in =
              i.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
          v.setPadding(in.left, in.top, in.right, in.bottom);
          return i;
        });
    setContentView(root);
    journal = new Journal(this);
    loader = new Loader(getContentResolver());
  }

  @Override
  protected void onSaveInstanceState(Bundle b) {
    super.onSaveInstanceState(b);
    b.putInt("page", page == DETAIL ? BIN : page);
    b.putInt("return", returnPage);

    b.putStringArrayList("pending", pending);
  }

  int permission() {
    if (checkSelfPermission(Build.VERSION.SDK_INT >= 33 ? READ : OLD)
        == PackageManager.PERMISSION_GRANTED) return 2;
    return Build.VERSION.SDK_INT >= 34
            && checkSelfPermission(PARTIAL) == PackageManager.PERMISSION_GRANTED
        ? 1
        : 0;
  }

  @Override
  protected void onResume() {
    super.onResume();
    resumed = true;
    if (busy) return;
    int now = permission();
    if (now == 0) {
      access = 0;
      welcome();
      return;
    }
    if (now != access || now == 1 || catalog == null || !version.equals(mediaVersion())) load();
  }

  String mediaVersion() {
    try {
      StringBuilder v = new StringBuilder();
      for (String vol : new TreeSet<>(MediaStore.getExternalVolumeNames(this)))
        v.append(vol)
            .append(MediaStore.getVersion(this, vol))
            .append(MediaStore.getGeneration(this, vol));
      return v.toString();
    } catch (Exception e) {
      return Long.toString(System.nanoTime());
    }
  }

  @Override
  protected void onPause() {
    resumed = false;
    super.onPause();
  }

  @Override
  protected void onDestroy() {
    epoch++;
    loader.close();
    worker.execute(() -> journal.close());
    worker.shutdown();
    super.onDestroy();
  }

  @Override
  public void onConfigurationChanged(Configuration c) {
    super.onConfigurationChanged(c);
    if (!busy && catalog != null && permission() > 0 && page == REVIEW) review();
  }

  void request() {
    prefs.edit().putBoolean("asked", true).apply();
    requestPermissions(
        Build.VERSION.SDK_INT >= 34
            ? new String[] {READ, PARTIAL}
            : new String[] {Build.VERSION.SDK_INT == 33 ? READ : OLD},
        PERMISSION);
  }

  void load() {
    access = permission();
    if (access == 0) {
      welcome();
      return;
    }
    busy = true;
    int generation = ++epoch;
    version = mediaVersion();
    message("正在读取相册…");
    worker.execute(
        () -> {
          try {
            Catalog c = new Catalog(getContentResolver(), oldest);
            journal.populate(c);
            runOnUiThread(
                () -> {
                  if (epoch != generation) return;
                  busy = false;
                  if (permission() == 0) {
                    welcome();
                    return;
                  }
                  catalog = c;

                  album = c.albums.get(last);
                  if (album == null) {
                    album = c.albums.get(ALL);
                    last = ALL;
                    page = HOME;
                  }
                  if (album.list.isEmpty()) page = HOME;
                  if (page == REVIEW) start(album);
                  else if (page == BIN || page == DETAIL) bin();
                  else home();
                });
          } catch (Exception ex) {
            runOnUiThread(
                () -> {
                  if (generation == epoch) {
                    busy = false;
                    error("读取失败，请检查相册权限后重试");
                  }
                });
          }
        });
  }

  int dp(float v) {
    return Math.round(v * getResources().getDisplayMetrics().density);
  }

  GradientDrawable shape(int color, int r) {
    GradientDrawable d = new GradientDrawable();
    d.setColor(color);
    d.setCornerRadius(dp(r));
    return d;
  }

  LinearLayout line(boolean vertical) {
    LinearLayout l = new LinearLayout(this);
    l.setOrientation(vertical ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
    l.setGravity(Gravity.CENTER_VERTICAL);
    return l;
  }

  void pad(View v, int x, int y) {
    v.setPadding(dp(x), dp(y), dp(x), dp(y));
  }

  void add(LinearLayout l, View v, int w, int h, float weight) {
    l.addView(v, new LinearLayout.LayoutParams(w > 0 ? dp(w) : w, h > 0 ? dp(h) : h, weight));
  }

  void gap(LinearLayout l, int n) {
    add(l, new Space(this), n, n, 0);
  }

  TextView label(String t, int size, int color, boolean bold) {
    TextView v = new TextView(this);
    v.setText(t);
    v.setTextSize(size);
    v.setTextColor(color);
    v.setGravity(Gravity.CENTER_VERTICAL);
    if (bold) v.setTypeface(Typeface.DEFAULT_BOLD);
    return v;
  }

  TextView single(String t, int size, int color, boolean bold) {
    TextView v = label(t, size, color, bold);
    v.setSingleLine(true);
    v.setEllipsize(TextUtils.TruncateAt.END);
    return v;
  }

  TextView button(String t, int fg, int bg, Runnable action) {
    TextView v = single(t, 15, fg, true);
    v.setGravity(Gravity.CENTER);
    pad(v, 10, 0);
    v.setBackground(
        new RippleDrawable(
            android.content.res.ColorStateList.valueOf(0x335a9581),
            shape(bg, 16),
            shape(0xffffffff, 16)));
    v.setOnClickListener(
        x -> {
          if (!busy) action.run();
        });
    v.setFocusable(true);
    return v;
  }

  LinearLayout screen(int p) {
    frameId++;
    if (motion != null) motion.clear();
    motion = null;
    displayed = null;
    page = p;
    viewer = null;
    grid = null;
    ready = false;
    loader.clearTasks();
    root.removeAllViews();
    LinearLayout l = line(true);
    root.addView(l, new FrameLayout.LayoutParams(F, F));
    return l;
  }

  void note(String text) {
    if (toast != null) toast.cancel();
    toast = Toast.makeText(this, text, Toast.LENGTH_SHORT);
    toast.show();
  }

  void message(String s) {
    root.removeAllViews();
    TextView v = label(s, 16, MUTED, false);
    v.setGravity(Gravity.CENTER);
    root.addView(v);
  }

  void error(String s) {
    LinearLayout l = screen(HOME);
    pad(l, 24, 0);
    add(l, label(s, 17, FG, true), F, W, 0);
    gap(l, 16);
    add(l, button("重新读取", INK, GREEN, this::load), F, 54, 0);
  }

  void welcome() {
    catalog = null;
    access = 0;
    LinearLayout l = screen(HOME);
    pad(l, 28, 12);
    ImageView logo = new ImageView(this);
    logo.setImageResource(R.drawable.icon);
    add(l, logo, 70, 70, 0);
    gap(l, 24);
    add(l, label("轻选", 32, FG, true), F, W, 0);
    gap(l, 12);
    TextView intro = label("左右翻页，上下滑标记。\n随时退出，下次从原处继续。", 19, FG, false);
    intro.setLineSpacing(dp(5), 1);
    add(l, intro, F, W, 0);
    gap(l, 24);
    TextView sub =
        label("照片只在本机读取。上下滑分成两组，重复同方向滑动取消标记。三组已审照片可分别处理。未审核的照片不会加入待删列表。", 15, MUTED, false);
    sub.setLineSpacing(dp(4), 1);
    add(l, sub, F, W, 0);
    gap(l, 32);
    add(l, button("允许访问照片", INK, GREEN, this::request), F, 56, 0);
    if (prefs.getBoolean("asked", false)) {
      gap(l, 10);
      add(
          l,
          button(
              "打开权限设置",
              FG,
              PANEL,
              () ->
                  startActivity(
                      new Intent(
                          Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                          Uri.parse("package:" + getPackageName())))),
          F,
          48,
          0);
    }
  }

  void choose(Album a) {
    album = a;
    last = a.id;
    gridPos = 0;
    prefs.edit().putString("last", last).apply();
  }

  void home() {
    LinearLayout l = screen(HOME);
    pad(l, 18, 0);

    LinearLayout top = line(false);
    ImageView logo = new ImageView(this);
    logo.setImageResource(R.drawable.icon);
    add(top, logo, 34, 34, 0);
    gap(top, 10);
    add(top, label("轻选", 24, FG, true), 0, 52, 1);
    add(top, button("设置", MUTED, PANEL, this::settings), 64, 40, 0);
    add(l, top, F, 68, 0);
    if (access == 1) {
      add(l, button("仅显示授权照片   ·   重新选择", GREEN, PANEL, this::request), F, 44, 0);
      gap(l, 10);
    }
    if (catalog.images.isEmpty()) {
      add(l, label("没有可读取的本地照片", 17, MUTED, false), F, 0, 1);
      add(l, button("刷新相册", INK, GREEN, this::load), F, 52, 0);
      gap(l, 16);
      return;
    }
    ListView list = new ListView(this);
    list.setDivider(null);
    list.setVerticalScrollBarEnabled(false);
    LinearLayout head = line(true);
    LinearLayout card = line(true);
    pad(card, 18, 16);
    card.setBackground(shape(0xff192924, 22));
    LinearLayout r = line(false);
    add(r, single(album.title, 21, FG, true), 0, 34, 1);
    add(r, label("已审 " + album.done() + " / " + album.list.size(), 13, GREEN, true), W, 32, 0);
    add(card, r, F, W, 0);
    gap(card, 10);
    Meter progress = new Meter(this);
    progress.update(album, -1);
    add(card, progress, F, 36, 0);
    gap(card, 10);
    add(
        card,
        button(
            album.done() == 0 ? "开始审片   →" : album.remaining() == 0 ? "回看照片   →" : "继续审片   →",
            INK,
            GREEN,
            () -> start(album)),
        F,
        52,
        0);
    if (album.done() > 0) {
      gap(card, 8);
      add(card, button("查看分组与处理", GREEN, 0xff293c36, () -> openBin(HOME)), F, 44, 0);
    }
    add(head, card, F, W, 0);
    gap(head, 18);
    LinearLayout h = line(false);
    add(h, label("选择相册", 18, FG, true), 0, 44, 1);
    add(h, button(oldest ? "最早优先 ⇅" : "最新优先 ⇅", MUTED, 0, this::order), W, 44, 0);
    add(head, h, F, W, 0);
    list.addHeaderView(head, null, false);
    ArrayList<Album> rows = new ArrayList<>(catalog.albums.values());
    list.setAdapter(
        new BaseAdapter() {
          public int getCount() {
            return rows.size();
          }

          public Object getItem(int i) {
            return rows.get(i);
          }

          public long getItemId(int i) {
            return i;
          }

          public View getView(int i, View reuse, ViewGroup parent) {
            Album a = rows.get(i);
            LinearLayout row = line(false);
            pad(row, 0, 9);
            ImageView thumb = new ImageView(MainActivity.this);
            thumb.setScaleType(ImageView.ScaleType.CENTER_CROP);
            thumb.setBackground(shape(PANEL, 12));
            thumb.setClipToOutline(true);
            add(row, thumb, 60, 60, 0);
            loader.thumbnail(catalog.images.get(a.list.get(0)), thumb);
            gap(row, 14);
            LinearLayout info = line(true);
            add(info, single(a.title, 17, FG, true), F, 27, 0);
            add(
                info,
                single(
                    a.list.size()
                        + " 张    ·    "
                        + (a.remaining() > 0 ? "未审 " + a.remaining() : "已审完")
                        + (a.upper + a.lower > 0
                            ? "    ·    ↑ " + a.upper + "   ↓ " + a.lower
                            : ""),
                    13,
                    MUTED,
                    false),
                F,
                24,
                0);
            add(row, info, 0, W, 1);
            add(row, label("›", 24, MUTED, false), 24, 50, 0);
            return row;
          }
        });
    list.setOnItemClickListener(
        (p, v, i, id) -> {
          if (!busy && i > 0) start(rows.get(i - 1));
        });
    add(l, list, F, 0, 1);
  }

  void settings() {
    String[] items = {"审片时仅显示进度（单击呼出工具）", "打标后自动前进一张", "左滑回到上一张，右滑前进", "按拍摄时间从早到晚排列"};
    boolean[] state = {minimal, autoNext, reverse, oldest};
    new AlertDialog.Builder(this)
        .setTitle("审片设置")
        .setMultiChoiceItems(items, state, (d, i, on) -> state[i] = on)
        .setPositiveButton(
            "保存",
            (d, i) -> {
              minimal = state[0];
              autoNext = state[1];
              reverse = state[2];
              boolean changed = oldest != state[3];
              oldest = state[3];
              prefs
                  .edit()
                  .putBoolean("minimal", minimal)
                  .putBoolean("autoNext", autoNext)
                  .putBoolean("reverse", reverse)
                  .putBoolean("oldest", oldest)
                  .apply();
              if (changed) reorder();
              else if (page == REVIEW) review();
              else home();
            })
        .setNegativeButton("取消", null)
        .setNeutralButton("刷新相册", (d, i) -> load())
        .show();
  }

  void order() {
    oldest = !oldest;
    prefs.edit().putBoolean("oldest", oldest).apply();
    reorder();
  }

  void reorder() {
    // Changing sort order starts at the appropriate end of the remaining photos.
    journal.getWritableDatabase().delete("anchor", null, null);
    load();
  }

  void start(Album a) {
    choose(a);
    if (a.list.isEmpty()) {
      home();
      return;
    }
    deck = new Deck(a, journal.current(a.id));
    if (save(deck.index, null, UNSEEN)) review();
  }

  boolean save(int pos, String key, int state) {
    try {
      journal.save(album.id, deck.at(pos), key, state);
      if (key != null) album.set(key, state);
      deck.index = pos;
      return true;
    } catch (Exception e) {
      note("进度保存失败，正在恢复记录");
      load();
      return false;
    }
  }

  void review() {
    if (deck == null || deck.current() == null) {
      home();
      return;
    }
    LinearLayout l = screen(REVIEW);
    l.setBackgroundColor(0xff080a0c);
    boolean wide =
        getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;
    toolbar = line(false);
    pad(toolbar, 6, 0);
    add(toolbar, button("‹ 相册", FG, 0, this::home), W, 44, 0);
    title = single(album.title, 16, FG, true);
    title.setGravity(Gravity.CENTER);
    add(toolbar, title, 0, 44, 1);
    add(toolbar, button("设置", MUTED, 0, this::settings), W, 42, 0);
    add(toolbar, button("分组", GREEN, PANEL, () -> openBin(REVIEW)), 60, 40, 0);
    add(l, toolbar, F, wide ? 44 : 54, 0);
    meter = new Meter(this);
    meter.setOnClickListener(
        v -> {
          if (!busy) openBin(REVIEW);
        });
    add(l, meter, F, 36, 0);
    FrameLayout stage = new FrameLayout(this);
    ImageView back = new ImageView(this);
    back.setScaleType(ImageView.ScaleType.FIT_CENTER);
    back.setVisibility(View.INVISIBLE);
    stage.addView(back, new FrameLayout.LayoutParams(F, F));
    viewer =
        new Viewer(
            this,
            true,
            new Viewer.Listener() {
              boolean live() {
                return viewer != null
                    && motion != null
                    && motion.image == viewer
                    && viewer.getParent() == stage
                    && page == REVIEW
                    && !busy;
              }

              public void begin() {
                if (live()) motion.clear();
              }

              public void drag(float x, float y, float threshold) {
                if (!live()) return;
                int dir = direction(x < 0 ? LEFT : RIGHT, reverse);
                String neighbor = deck.at(deck.index + dir);
                if (!ready && Math.abs(y) > Math.abs(x)) return;
                motion.drag(
                    x,
                    y,
                    threshold,
                    deck.state(),
                    neighbor != null,
                    neighbor == null ? null : loader.cache.get(neighbor));
              }

              public void signal(int a, boolean commit) {
                if (!live()) return;
                if (!commit || a == 0) {
                  motion.settle(false, false, 1);
                  return;
                }
                if (a == LEFT || a == RIGHT) step(direction(a, reverse), a == LEFT ? -1 : 1);
                else toggleMark(a == UP ? -1 : 1);
              }

              public void tap() {
                if (live()) showControls(!controls);
              }
            });
    stage.addView(viewer, new FrameLayout.LayoutParams(F, F));
    status = label("", 15, MUTED, false);
    status.setGravity(Gravity.CENTER);
    stage.addView(status, new FrameLayout.LayoutParams(W, W, Gravity.CENTER));
    stamp = label("", 18, 0xff34230a, true);
    stamp.setGravity(Gravity.CENTER);
    stamp.setVisibility(View.INVISIBLE);
    stamp.setBackground(shape(Meter.GOLD, 24));
    stage.addView(stamp, new FrameLayout.LayoutParams(dp(136), dp(48), Gravity.CENTER));
    marker = corner(stage, false);
    motion = new Motion(viewer, back, stamp, dp(1));
    add(l, stage, F, 0, 1);
    footer = line(true);
    pad(footer, 12, wide ? 2 : 6);
    name = single("", 13, MUTED, false);
    name.setGravity(Gravity.CENTER);
    add(footer, name, F, wide ? 24 : 32, 0);
    LinearLayout keys = line(false);
    add(keys, button("上一张", FG, PANEL, () -> step(-1, reverse ? -1 : 1)), 0, 48, 1);
    gap(keys, 6);
    upButton = button("↑ 上滑", 0xff281c04, Meter.GOLD, () -> toggleMark(-1));
    downButton = button("↓ 下滑", 0xff24153d, Meter.VIOLET, () -> toggleMark(1));
    add(keys, upButton, 0, 48, 1.08f);
    gap(keys, 6);
    add(keys, downButton, 0, 48, 1.08f);
    gap(keys, 6);
    add(keys, button("下一张", FG, PANEL, () -> step(1, reverse ? 1 : -1)), 0, 48, 1);
    add(footer, keys, F, 54, 0);
    if (!wide) {
      hint = single("左右翻页    同向取消标记    反向换组", 12, MUTED, false);
      hint.setGravity(Gravity.CENTER);
      add(footer, hint, F, 29, 0);
    }
    add(l, footer, F, W, 0);
    showControls(!minimal);
    display();
  }

  void showControls(boolean visible) {
    controls = visible;
    toolbar.setVisibility(visible ? View.VISIBLE : View.GONE);
    footer.setVisibility(visible ? View.VISIBLE : View.GONE);
  }

  TextView corner(FrameLayout parent, boolean compact) {
    TextView badge = single("", compact ? 15 : 14, 0xff12151b, true);
    badge.setGravity(Gravity.CENTER);
    badge.setClickable(false);
    badge.setVisibility(View.GONE);
    int h = dp(compact ? 25 : 32);
    FrameLayout.LayoutParams params =
        new FrameLayout.LayoutParams(compact ? h : dp(88), h, Gravity.TOP | Gravity.END);
    params.topMargin = params.rightMargin = dp(compact ? 5 : 12);
    parent.addView(badge, params);
    return badge;
  }

  void setTagLabel(TextView tag, int state, boolean compact) {
    tag.setVisibility(state != UNSEEN || compact ? View.VISIBLE : View.GONE);
    String description = state == PLAIN ? "已审未标记" : LABEL[state];
    if (!compact) {
      ViewGroup.LayoutParams lp = tag.getLayoutParams();
      int width = dp(state == PLAIN ? 110 : 88);
      if (lp.width != width) {
        lp.width = width;
        tag.setLayoutParams(lp);
      }
    }
    tag.setText(compact ? SYMBOL[state] : SYMBOL[state] + " " + description);
    tag.setContentDescription("当前照片：" + description);
    GradientDrawable chip = shape(Meter.color(state), 18);
    chip.setStroke(Math.max(1, dp(1)), 0x60000000);
    tag.setBackground(chip);
    tag.setElevation(dp(2));
  }

  void updateMeter() {
    int state = deck.state();
    meter.update(album, deck.index);
    setTagLabel(marker, state, false);
    upButton.setText(state == UPPER ? "↑ 取消" : "↑ 上滑");
    downButton.setText(state == LOWER ? "↓ 取消" : "↓ 下滑");
    upButton.setAlpha(ready ? 1 : .5f);
    downButton.setAlpha(ready ? 1 : .5f);
  }

  // An unloaded, backgrounded or immediately bypassed frame is not eligible for cleanup.
  void seenAfterDwell() {
    if (!ready || page != REVIEW || viewer == null || deck.state() != UNSEEN) return;
    int frame = frameId;
    viewer.postDelayed(
        () -> {
          if (frame == frameId
              && resumed
              && !busy
              && page == REVIEW
              && ready
              && deck.state() == UNSEEN
              && viewer != null
              && viewer.isShown()
              && !isFinishing()
              && !isDestroyed()
              && hasWindowFocus()) {
            if (save(deck.index, deck.current(), PLAIN)) updateMeter();
          }
        },
        500);
  }

  @Override
  public void onWindowFocusChanged(boolean focus) {
    super.onWindowFocusChanged(focus);
    if (focus) seenAfterDwell();
  }

  void display() {
    int frame = ++frameId;
    String key = deck.current();
    Photo p = catalog.images.get(key);
    ready = false;
    displayed = null;
    viewer.show(null);
    status.setText("加载中…");
    name.setText(p.name + "     " + p.width + " × " + p.height);
    updateMeter();
    loader.get(
        p,
        bmp -> {
          if (frame != frameId || page != REVIEW || busy || isDestroyed()) return;
          displayed = bmp;
          ready = bmp != null;
          status.setText(ready ? "" : "无法解码，请左右翻页");
          viewer.show(bmp);
          updateMeter();
          seenAfterDwell();
          for (int delta : new int[] {1, -1}) {
            String id = deck.at(deck.index + delta);
            if (id != null) loader.get(catalog.images.get(id), null);
          }
        });
  }

  void toggleMark(int sign) {
    if (!ready || busy) {
      motion.settle(false, false, sign);
      return;
    }
    int value = toggle(deck.state(), sign);
    if (!save(deck.index, deck.current(), value)) return;
    updateMeter();
    root.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
    boolean advance = autoNext && tagged(value) && deck.index + 1 < deck.size();
    int token = ++markToken;
    motion.settle(true, tagged(value), sign, advance);
    if (advance) {
      int frame = frameId;
      Viewer target = viewer;
      int touch = target.touches;
      target.postDelayed(
          () -> {
            if (frame == frameId
                && token == markToken
                && autoNext
                && resumed
                && !busy
                && page == REVIEW
                && ready
                && deck.state() == value
                && target.touches == touch
                && hasWindowFocus()) step(1, reverse ? 1 : -1, true);
          },
          Motion.AUTO_DELAY_MS);
    }
  }

  void step(int delta, int sign) {
    step(delta, sign, false);
  }

  void step(int delta, int sign, boolean automatic) {
    if (busy || page != REVIEW) return;
    int pos = deck.index + delta;
    String seen = ready && deck.state() == UNSEEN ? deck.current() : null;
    if (deck.at(pos) == null) {
      if (seen != null) {
        if (!save(deck.index, seen, PLAIN)) return;
        updateMeter();
      }
      motion.settle(false, false, sign);
      if (delta > 0 && album.remaining() == 0) openBin(REVIEW);
      else note(delta < 0 ? "已是第一张" : "已到末尾，点进度栏可跳到未审核照片");
      return;
    }
    Bitmap old = displayed;
    float offset = viewer.getTranslationX();
    if (offset * sign < 0) offset = 0;
    if (!save(pos, seen, PLAIN)) return;
    motion.clear();
    display();
    motion.turn(old, offset, sign, automatic);
  }

  void resetAlbum() {
    Album target = album;
    new AlertDialog.Builder(this)
        .setTitle("重新审片？")
        .setMessage("清除「" + target.title + "」中可见照片的标记和进度。其他相册不受影响，原图不会改变。")
        .setNegativeButton("取消", null)
        .setPositiveButton(
            "清除记录",
            (d, i) -> {
              busy = true;
              message("正在重置记录…");
              worker.execute(
                  () -> {
                    try {
                      journal.reset(target.id, target.list);
                    } catch (Exception e) {
                      runOnUiThread(() -> note("重置失败"));
                    }
                    runOnUiThread(
                        () -> {
                          if (!isDestroyed()) {
                            page = REVIEW;
                            load();
                          }
                        });
                  });
            })
        .show();
  }

  void openBin(int origin) {
    returnPage = origin;
    gridPos = 0;
    removeMask = 0;
    groupView = 0;
    exceptions.clear();
    bin();
  }

  void backFromBin() {
    if (groupView != 0) {
      groupView = 0;
      bin();
    } else if (returnPage == REVIEW) start(album);
    else home();
  }

  void group(int value) {
    groupView = value;
    gridPos = 0;
    bin();
  }

  void jumpUnseen() {
    deck = new Deck(album, journal.current(album.id));
    if (deck.current() == null) {
      home();
      return;
    }
    int next = deck.state() == UNSEEN ? deck.index : deck.nextUnseen();
    if (next >= 0 && save(next, null, UNSEEN)) review();
  }

  // Plan only the visible, reviewed groups. Flags do not imply a deletion policy.
  void chooseRemoval(int g, boolean remove) {
    if (bit(g) == 0 || album.count(g) == 0) return;
    if (remove) removeMask |= bit(g);
    else removeMask &= ~bit(g);
    refreshSelection();
  }

  boolean candidate(String key) {
    return selected(removeMask, album.state(key)) && !exceptions.contains(key);
  }

  int removalCount() {
    int n = 0;
    for (int g : REVIEWED) if (selected(removeMask, g)) n += album.count(g);
    for (String key : exceptions) if (selected(removeMask, album.state(key))) n--;
    return n;
  }

  void refreshSelection() {
    for (int g : REVIEWED) {
      boolean del = selected(removeMask, g), available = album.count(g) > 0;
      TextView keep = keepOptions[g], trash = trashOptions[g];
      keep.setEnabled(available);
      trash.setEnabled(available);
      keep.setText(del ? "保留" : "✓ 保留");
      trash.setText(del ? "✓ 待删" : "待删");
      keep.setTextColor(del ? MUTED : INK);
      keep.setBackground(shape(del ? PANEL : GREEN, 13));
      trash.setTextColor(del ? DARKRED : MUTED);
      trash.setBackground(shape(del ? RED : PANEL, 13));
      keep.setSelected(!del);
      trash.setSelected(del);
    }
    int remove = removalCount();
    selectionInfo.setText(
        "保留 "
            + (album.done() - remove)
            + "     ·     待删 "
            + remove
            + "     ·     未审核 "
            + album.remaining());
    reviewSelection.setText(remove == 0 ? "完成，全部保留" : "复核待删的 " + remove + " 张   →");
    reviewSelection.setBackground(shape(remove == 0 ? GREEN : RED, 16));
    reviewSelection.setTextColor(remove == 0 ? INK : DARKRED);
  }

  void plan(LinearLayout l) {
    ScrollView scroll = new ScrollView(this);
    LinearLayout col = line(true);
    scroll.addView(col);
    pad(col, 2, 6);
    add(l, scroll, F, 0, 1);
    add(col, label("分别选择每组的去留", 21, FG, true), F, 48, 0);
    add(col, label("点组名查看照片。未审核的照片始终不处理。", 14, MUTED, false), F, W, 0);
    gap(col, 18);
    for (int g : REVIEWED) {
      LinearLayout row = line(false);
      pad(row, 9, 10);
      row.setBackground(shape(0xff171c22, 18));
      LinearLayout heading = line(true);
      pad(heading, 4, 0);
      add(heading, single(SYMBOL[g] + " " + LABEL[g] + "  ›", 16, Meter.color(g), true), F, 26, 0);
      add(heading, single(album.count(g) + " 张", 13, MUTED, false), F, 22, 0);
      heading.setOnClickListener(
          v -> {
            if (!busy && album.count(g) > 0) group(g);
          });
      add(row, heading, 0, W, 1.35f);
      keepOptions[g] = button("保留", INK, GREEN, () -> chooseRemoval(g, false));
      trashOptions[g] = button("待删", MUTED, PANEL, () -> chooseRemoval(g, true));
      for (TextView option : new TextView[] {keepOptions[g], trashOptions[g]}) {
        option.setAutoSizeTextTypeUniformWithConfiguration(
            11, 15, 1, android.util.TypedValue.COMPLEX_UNIT_SP);
        pad(option, 4, 0);
        gap(row, 5);
        add(row, option, 0, 44, 1);
      }
      if (album.count(g) == 0) row.setAlpha(.46f);
      add(col, row, F, W, 0);
      gap(col, 10);
    }
    if (!exceptions.isEmpty()) {
      add(
          col,
          button(
              "已单独保留 " + exceptions.size() + " 张  ·  撤销例外",
              MUTED,
              PANEL,
              () -> {
                exceptions.clear();
                bin();
              }),
          F,
          42,
          0);
      gap(col, 8);
    }
    if (album.remaining() > 0) {
      add(
          col,
          button("继续查看未审核的 " + album.remaining() + " 张   →", FG, PANEL, this::jumpUnseen),
          F,
          48,
          0);
      gap(col, 8);
    }
    add(col, button("重置本相册的审片记录", MUTED, 0, this::resetAlbum), F, 44, 0);
    selectionInfo = single("", 14, FG, true);
    selectionInfo.setGravity(Gravity.CENTER);
    add(l, selectionInfo, F, 40, 0);
    reviewSelection =
        button(
            "",
            INK,
            GREEN,
            () -> {
              if (removalCount() > 0) group(CANDIDATES);
              else home();
            });
    add(l, reviewSelection, F, 52, 0);
    gap(l, 14);
    refreshSelection();
  }

  void bin() {
    LinearLayout l = screen(BIN);
    pad(l, 14, 0);
    LinearLayout top = line(false);
    add(top, button("‹ 返回", FG, PANEL, this::backFromBin), W, 42, 0);
    gap(top, 12);
    String title = groupView == 0 ? "分组处理" : groupView == CANDIDATES ? "复核待删" : LABEL[groupView];
    add(top, single(title, 19, FG, true), 0, 44, 1);
    TextView caption = single(album.title, 13, MUTED, false);
    caption.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
    add(top, caption, 110, 42, 0);
    add(l, top, F, 58, 0);
    Meter summary = new Meter(this);
    summary.update(album, -1);
    add(l, summary, F, 36, 0);
    if (groupView == 0) {
      plan(l);
      return;
    }
    boolean deleting = groupView == CANDIDATES;
    ArrayList<Photo> items = new ArrayList<>();
    long bytes = 0;
    List<String> keys =
        deleting
            ? album.candidates(removeMask, exceptions)
            : album.candidates(bit(groupView), Collections.emptySet());
    for (String key : keys) {
      Photo p = catalog.images.get(key);
      items.add(p);
      bytes += p.size;
    }
    if (items.isEmpty()) {
      TextView empty = label(deleting ? "没有待删照片" : "这一组没有照片", 18, MUTED, false);
      empty.setGravity(Gravity.CENTER);
      add(l, empty, F, 0, 1);
      add(l, button("返回分组", FG, PANEL, this::backFromBin), F, 52, 0);
      gap(l, 16);
      return;
    }
    String info =
        items.size() + " 张   ·   " + android.text.format.Formatter.formatShortFileSize(this, bytes);
    add(
        l,
        single(info + (deleting ? "    点缩略图可单独保留" : "    点缩略图可更改分组"), 13, MUTED, false),
        F,
        34,
        0);
    grid = new GridView(this);
    grid.setNumColumns(3);
    grid.setVerticalSpacing(dp(4));
    grid.setHorizontalSpacing(dp(4));
    grid.setAdapter(
        new BaseAdapter() {
          public int getCount() {
            return items.size();
          }

          public Object getItem(int i) {
            return items.get(i);
          }

          public long getItemId(int i) {
            return i;
          }

          public View getView(int i, View old, ViewGroup parent) {

            FrameLayout box = (FrameLayout) old;
            if (box == null) {
              box = new FrameLayout(MainActivity.this);
              ImageView img = new ImageView(MainActivity.this);
              img.setBackground(shape(PANEL, 8));
              img.setClipToOutline(true);
              img.setScaleType(ImageView.ScaleType.CENTER_CROP);
              box.addView(img, new FrameLayout.LayoutParams(F, F));
              corner(box, true);
            }
            box.setLayoutParams(
                new AbsListView.LayoutParams(F, Math.max(dp(80), (parent.getWidth() - dp(8)) / 3)));
            Photo photo = items.get(i);
            ImageView image = (ImageView) box.getChildAt(0);
            image.setContentDescription(photo.name);
            setTagLabel((TextView) box.getChildAt(1), album.state(photo.key), true);
            loader.thumbnail(photo, image);
            return box;
          }
        });
    grid.setOnItemClickListener(
        (p, v, i, id) -> {
          if (!busy) {
            gridPos = grid.getFirstVisiblePosition();
            detail(items.get(i));
          }
        });
    grid.setSelection(Math.min(gridPos, items.size() - 1));
    add(l, grid, F, 0, 1);
    gap(l, 8);
    if (!deleting) {
      add(l, button("返回分组", FG, PANEL, this::backFromBin), F, 50, 0);
      gap(l, 12);
      return;
    }
    int n = Math.min(300, items.size());
    ArrayList<Photo> batch = new ArrayList<>(items.subList(0, n));
    String action = items.size() > n ? "前 " + n + " 张移入回收站" : "移入系统回收站  ·  " + n + " 张";
    add(l, button(action, DARKRED, RED, () -> confirmBatch(batch)), F, 50, 0);
    TextView tip = single(batchDescription(batch), 13, MUTED, false);
    tip.setGravity(Gravity.CENTER);
    add(l, tip, F, 35, 0);
  }

  String batchDescription(List<Photo> batch) {
    int[] n = new int[4];
    for (Photo p : batch) n[album.state(p.key)]++;
    StringJoiner summary = new StringJoiner("   ·   ");
    for (int g : REVIEWED) if (n[g] > 0) summary.add(LABEL[g] + " " + n[g] + " 张");
    return summary.toString();
  }

  void confirmBatch(List<Photo> batch) {
    if (batch.isEmpty() || groupView != CANDIDATES) return;
    for (Photo p : batch)
      if (!candidate(p.key)) {
        note("分组已改变，请重新核对");
        bin();
        return;
      }
    String warning = removalCount() == album.done() ? "你选择了全部已审照片。\n\n" : "";
    new AlertDialog.Builder(this)
        .setTitle("移入回收站？")
        .setMessage(
            warning
                + "「"
                + album.title
                + "」本次将移走 "
                + batch.size()
                + " 张。\n\n"
                + batchDescription(batch)
                + "\n\n未审核的 "
                + album.remaining()
                + " 张不会移动。")
        .setPositiveButton("继续到系统确认", (d, i) -> trash(batch))
        .setNegativeButton("取消", null)
        .show();
  }

  void protect(Photo p) {
    if (groupView == CANDIDATES && candidate(p.key)) {
      exceptions.add(p.key);
      bin();
    }
  }

  void reclassify(Photo p, int value) {
    if (groupView <= 0 || bit(value) == 0 || album.state(p.key) == UNSEEN) return;
    try {
      journal.save(album.id, journal.current(album.id), p.key, value);
      album.set(p.key, value);
      bin();
    } catch (Exception e) {
      note("保存失败，请重试");
    }
  }

  void detail(Photo p) {
    LinearLayout l = screen(DETAIL);
    LinearLayout top = line(false);
    pad(top, 12, 0);
    add(top, button("‹ 返回", FG, PANEL, this::bin), W, 44, 0);
    gap(top, 12);
    add(top, single(p.name, 15, FG, true), 0, 46, 1);
    add(l, top, F, 64, 0);
    Viewer target =
        new Viewer(
            this,
            false,
            new Viewer.Listener() {
              public void signal(int a, boolean b) {}

              public void tap() {}
            });
    viewer = target;
    FrameLayout stage = new FrameLayout(this);
    stage.addView(target, new FrameLayout.LayoutParams(F, F));
    setTagLabel(corner(stage, false), album.state(p.key), false);
    add(l, stage, F, 0, 1);
    TextView text = label("加载中…", 13, MUTED, false);
    text.setGravity(Gravity.CENTER);
    add(l, text, F, 38, 0);
    loader.get(
        p,
        b -> {
          if (viewer == target) {
            target.show(b);
            text.setText(
                b == null
                    ? "无法显示照片"
                    : new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.CHINA)
                            .format(new Date(p.date))
                        + "    "
                        + p.width
                        + " × "
                        + p.height);
          }
        });
    LinearLayout buttons = line(false);
    pad(buttons, 12, 10);

    if (groupView == CANDIDATES) {
      add(buttons, button("维持待删", FG, PANEL, this::bin), 0, 52, 1);
      gap(buttons, 10);
      add(buttons, button("本次保留", INK, GREEN, () -> protect(p)), 0, 52, 1);
    } else {
      for (int g : REVIEWED) {
        if (buttons.getChildCount() > 0) gap(buttons, 6);
        TextView action =
            button(
                SYMBOL[g] + " " + LABEL[g],
                album.state(p.key) == g ? BG : Meter.color(g),
                album.state(p.key) == g ? Meter.color(g) : PANEL,
                () -> reclassify(p, g));
        pad(action, 3, 0);
        add(buttons, action, 0, 48, 1);
      }
    }
    add(l, buttons, F, W, 0);
  }

  void trash(List<Photo> batch) {
    busy = true;
    message("正在核对 " + batch.size() + " 张照片…");
    worker.execute(
        () -> {
          try {
            ArrayList<Uri> uris = new ArrayList<>();
            for (Photo p : batch) {
              if (!Catalog.unchanged(getContentResolver(), p)) throw new IllegalStateException();
              uris.add(p.uri);
            }
            PendingIntent confirmation =
                MediaStore.createTrashRequest(getContentResolver(), uris, true);
            runOnUiThread(
                () -> {
                  if (isDestroyed()) return;
                  if (!resumed) {
                    busy = false;
                    load();
                    return;
                  }
                  try {
                    pending.clear();
                    for (Photo item : batch) pending.add(item.key);
                    startIntentSenderForResult(
                        confirmation.getIntentSender(), TRASH, null, 0, 0, 0);
                  } catch (Exception e) {
                    pending.clear();
                    busy = false;
                    note("系统无法打开回收站确认");
                    load();
                  }
                });
          } catch (Exception e) {
            runOnUiThread(
                () -> {
                  if (!isDestroyed()) {
                    busy = false;
                    note("照片已变化或不可访问，本次未提交");
                    load();
                  }
                });
          }
        });
  }

  @Override
  protected void onActivityResult(int request, int result, Intent data) {
    super.onActivityResult(request, result, data);
    if (request == TRASH) {
      busy = false;
      catalog = null;
      page = BIN;
      gridPos = 0;
      // A photo restored later must not automatically return to the reject list.
      if (result == RESULT_OK && !pending.isEmpty()) {
        ArrayList<String> confirmed = new ArrayList<>(pending);
        worker.execute(
            () -> {
              try {
                journal.reset(null, confirmed);
              } catch (Exception e) {
                runOnUiThread(() -> note("未能清除旧标记，请核对待删列表"));
              }
            });
      }
      pending.clear();
      note(result == RESULT_OK ? "系统已处理，正在刷新相册" : "已取消，标记仍然保留");
    }
  }

  @Override
  public void onBackPressed() {
    if (busy) {
      moveTaskToBack(true);
      return;
    }
    if (viewer != null && viewer.reset()) return;
    if (page == DETAIL) bin();
    else if (page == BIN) backFromBin();
    else if (page == REVIEW) home();
    else super.onBackPressed();
  }
}
