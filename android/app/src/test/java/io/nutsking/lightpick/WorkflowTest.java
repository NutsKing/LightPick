package io.nutsking.lightpick;

import static io.nutsking.lightpick.Deck.*;
import static org.junit.Assert.*;

import android.content.*;
import android.database.*;
import android.graphics.*;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.util.*;
import org.junit.*;
import org.junit.runner.RunWith;
import org.robolectric.*;
import org.robolectric.annotation.*;
import org.robolectric.shadows.*;

@RunWith(RobolectricTestRunner.class)
@Config(
    sdk = {30, 35},
    qualifiers = "zh-rCN-w412dp-h850dp-xhdpi")
public class WorkflowTest {
  public static class Gallery extends ContentProvider {
    public boolean onCreate() {
      return true;
    }

    public Cursor query(Uri uri, String[] fields, String filter, String[] args, String order) {
      MatrixCursor c = new MatrixCursor(Catalog.FIELDS);
      for (int i = 1; i <= 5; i++)
        c.addRow(
            new Object[] {
              i,
              "external_primary",
              "DCIM/Camera/",
              "IMG_00" + i + ".jpg",
              i * 500,
              1680000000,
              22 + i,
              640,
              480,
              1680000000000L + i * 1000
            });
      return c;
    }

    public String getType(Uri uri) {
      return "image/jpeg";
    }

    public Uri insert(Uri u, ContentValues v) {
      throw new AssertionError();
    }

    public int delete(Uri u, String s, String[] a) {
      throw new AssertionError();
    }

    public int update(Uri u, ContentValues v, String s, String[] a) {
      throw new AssertionError();
    }
  }

  void idle() {
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  void sync(MainActivity a) throws Exception {
    a.worker.submit(() -> {}).get();
    idle();
    a.loader.big.submit(() -> {}).get();
    idle();
  }

  void swipe(View v, float x, float y) {
    long t = SystemClock.uptimeMillis();
    v.onTouchEvent(MotionEvent.obtain(t, t, 0, 350, 530, 0));
    v.onTouchEvent(MotionEvent.obtain(t, t + 100, 2, 350 + x, 530 + y, 0));
    v.onTouchEvent(MotionEvent.obtain(t, t + 150, 1, 350 + x, 530 + y, 0));
  }

  void prepare() {
    Gallery g = new Gallery();
    android.content.pm.ProviderInfo provider = new android.content.pm.ProviderInfo();
    provider.authority = "media";
    provider.exported = true;
    g.attachInfo(RuntimeEnvironment.getApplication(), provider);
    ShadowContentResolver.registerProviderInternal("media", g);
    Shadows.shadowOf(RuntimeEnvironment.getApplication())
        .grantPermissions(Build.VERSION.SDK_INT >= 33 ? MainActivity.READ : MainActivity.OLD);
  }

  void cache(MainActivity a) {
    Bitmap bmp = Bitmap.createBitmap(640, 480, Bitmap.Config.ARGB_8888);
    for (String key : a.catalog.images.keySet()) {
      a.loader.cache.put(key, bmp);
      a.loader.thumbs.put(key, bmp);
    }
  }

  void validate(Catalog.Album a) {
    assertEquals(a.list.size(), a.upper + a.lower + a.plain + a.remaining());
    for (int g : REVIEWED)
      assertEquals(a.count(g), a.candidates(bit(g), Collections.emptySet()).size());
    assertTrue(a.candidates(bit(UNSEEN), Collections.emptySet()).isEmpty());
    for (int i = 0; i < 8; i++) {
      int mask = i << 1, total = 0;
      for (int g : REVIEWED) if (selected(mask, g)) total += a.count(g);
      List<String> list = a.candidates(mask, Collections.emptySet());
      assertEquals(total, list.size());
      for (String key : list) assertNotEquals(UNSEEN, a.state(key));
    }
  }

  @Test
  public void reversiblePagingAndGroups() throws Exception {
    prepare();
    try (org.robolectric.android.controller.ActivityController<MainActivity> controller =
        Robolectric.buildActivity(MainActivity.class).setup()) {
      MainActivity a = controller.get();
      sync(a);
      cache(a);
      a.start(a.album);
      idle();
      assertEquals(View.GONE, a.footer.getVisibility());
      assertEquals(View.VISIBLE, a.meter.getVisibility());
      a.showControls(true);
      assertEquals(View.VISIBLE, a.footer.getVisibility());
      assertEquals(0, a.deck.index);
      swipe(a.viewer, 0, -300);
      assertEquals(255, a.viewer.getImageAlpha());
      assertEquals(1, a.album.upper);
      assertEquals(View.VISIBLE, a.marker.getVisibility());
      assertTrue(a.marker.getText().toString().contains("↑"));
      assertEquals(0, a.deck.index);
      swipe(a.viewer, 0, 290);
      assertEquals(0, a.album.upper);
      assertEquals(1, a.album.lower);
      assertTrue(a.marker.getText().toString().contains("↓"));
      swipe(a.viewer, 0, 290);
      assertEquals(0, a.album.lower);
      assertEquals(View.VISIBLE, a.marker.getVisibility());
      assertTrue(a.marker.getText().toString().contains("已审未标记"));
      assertEquals(1, a.album.plain);
      swipe(a.viewer, -350, 0);
      assertEquals(1, a.deck.index);
      swipe(a.viewer, -350, 0);
      assertEquals(2, a.deck.index);
      swipe(a.viewer, 350, 0);
      assertEquals(1, a.deck.index);
      swipe(a.viewer, 0, 300);
      assertEquals(Deck.LOWER, a.deck.state());
      swipe(a.viewer, -350, 0);
      assertEquals(2, a.deck.index);
      swipe(a.viewer, 350, 0);
      assertEquals(Deck.LOWER, a.deck.state());
      a.viewer.scale(2, 200, 200);
      swipe(a.viewer, 0, -300);
      assertEquals(Deck.LOWER, a.deck.state());
      a.viewer.reset();
      a.reverse = true;
      swipe(a.viewer, -350, 0);
      assertEquals(0, a.deck.index);
      swipe(a.viewer, -350, 0);
      assertEquals(0, a.deck.index);
      swipe(a.viewer, 350, 0);
      assertEquals(1, a.deck.index);
      a.reverse = false;
      assertEquals(1, a.album.lower);
      assertEquals(2, a.album.plain);
      assertEquals(2, a.album.remaining());
      validate(a.album);
      String key = a.deck.current();
      assertTrue(a.marker.getText().toString().contains("↓"));
      a.openBin(MainActivity.REVIEW);
      assertNull(a.grid);
      assertEquals(0, a.removalCount());
      a.trashOptions[PLAIN].performClick();
      a.trashOptions[LOWER].performClick();
      assertEquals(3, a.removalCount());
      a.reviewSelection.performClick();
      assertEquals(3, a.grid.getCount());
      a.protect(a.catalog.images.get(key));
      assertEquals(2, a.grid.getCount());
      assertFalse(a.candidate(key));
      assertEquals(LOWER, a.album.state(key));
      a.backFromBin();
      a.keepOptions[PLAIN].performClick();
      assertEquals(0, a.removalCount());
      a.group(LOWER);
      assertEquals(1, a.grid.getCount());
      a.reclassify(a.catalog.images.get(key), UPPER);
      assertEquals(1, a.album.upper);
      assertEquals(0, a.album.lower);
      a.group(UPPER);
      a.reclassify(a.catalog.images.get(key), LOWER);
      assertEquals(0, a.album.upper);
      assertEquals(1, a.album.lower);
      a.backFromBin();
      a.backFromBin();
      assertEquals(key, a.deck.current());
      a.home();
      a.journal.close();
      a.journal = new Journal(a);
      Catalog catalog = new Catalog(a.getContentResolver(), false);
      a.journal.populate(catalog);
      a.catalog = catalog;
      a.start(catalog.albums.get(Catalog.ALL));
      assertEquals(key, a.deck.current());
      assertEquals(Deck.LOWER, a.deck.state());
      Catalog.Album folder = catalog.albums.get(catalog.images.get(key).albumId());
      assertEquals(0, folder.done());
      a.start(folder);
      assertEquals(0, a.deck.index);
      a.ready = false;
      a.step(1, -1);
      assertEquals(5, folder.remaining());
      a.toggleMark(1);
      assertEquals(1, folder.lower);
      a.step(1, -1);
      a.step(1, -1);
      a.step(1, -1);
      a.step(1, -1);
      assertEquals(4, a.deck.index);
      assertEquals(1, folder.remaining());
      a.openBin(MainActivity.REVIEW);
      a.jumpUnseen();
      assertEquals(0, a.deck.index);
      validate(folder);
      a.toggleMark(-1);
      assertEquals(0, folder.remaining());
      for (int i = 0; i < 5; i++) a.step(1, -1);
      assertEquals(MainActivity.BIN, a.page);
      assertEquals(0, a.removalCount());
      a.backFromBin();
      assertEquals(4, a.deck.index);
    }
  }

  @Test
  public void upgradeLegacyDatabase() throws Exception {
    prepare();
    Context context = RuntimeEnvironment.getApplication();
    Catalog c = new Catalog(context.getContentResolver(), false);
    Catalog.Album a = c.albums.get(Catalog.ALL);
    String keep = a.list.get(0), reject = a.list.get(1), next = a.list.get(2);
    try (android.database.sqlite.SQLiteDatabase old =
        context.openOrCreateDatabase("review.db", 0, null)) {
      old.execSQL(
          "CREATE TABLE votes(seq INTEGER PRIMARY KEY AUTOINCREMENT,photo TEXT UNIQUE NOT NULL,vote"
              + " INTEGER NOT NULL)");
      old.execSQL("CREATE TABLE anchor(album TEXT PRIMARY KEY,photo TEXT)");
      old.execSQL("INSERT INTO votes(photo,vote) VALUES(?,1),(?,2)", new Object[] {keep, reject});
      old.execSQL("INSERT INTO anchor VALUES('*',?)", new Object[] {next});
      old.setVersion(1);
    }
    try (Journal j = new Journal(context)) {
      j.populate(c);
      assertEquals(Deck.PLAIN, a.state(keep));
      assertEquals(Deck.UPPER, a.state(reject));
      assertEquals(next, j.current(Catalog.ALL));
      validate(a);
      String id = c.images.get(keep).albumId();
      assertEquals(1, c.albums.get(id).upper);
      j.save(id, keep, reject, Deck.PLAIN);
      Catalog after = new Catalog(context.getContentResolver(), false);
      j.populate(after);
      assertEquals(Deck.PLAIN, after.albums.get(id).state(reject));
      assertEquals(Deck.UPPER, after.albums.get(Catalog.ALL).state(reject));
      j.reset(null, Collections.singletonList(reject));
      Catalog cleared = new Catalog(context.getContentResolver(), false);
      j.populate(cleared);
      assertEquals(Deck.UNSEEN, cleared.albums.get(id).state(reject));
      assertEquals(Deck.UNSEEN, cleared.albums.get(Catalog.ALL).state(reject));
    }
  }

  @Test
  public void visibleFrameAndAutoAdvance() throws Exception {
    prepare();
    try (org.robolectric.android.controller.ActivityController<MainActivity> controller =
        Robolectric.buildActivity(MainActivity.class).setup()) {
      MainActivity a = controller.get();
      sync(a);
      cache(a);
      a.start(a.album);
      controller.windowFocusChanged(true);
      idle();
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(600));
      assertEquals(1, a.album.plain);
      assertEquals(View.VISIBLE, a.marker.getVisibility());
      assertTrue(a.marker.getText().toString().contains("已审未标记"));
      assertEquals(4, a.album.remaining());
      a.autoNext = true;
      a.toggleMark(1);
      assertEquals(0, a.deck.index);
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(120));
      assertEquals(View.GONE, a.marker.getVisibility());
      assertEquals(1, a.deck.index);
      assertEquals(Deck.UNSEEN, a.deck.state());
      assertEquals(1, a.album.lower);
      a.openBin(MainActivity.REVIEW);
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(650));
      assertEquals(4, a.album.remaining());
      assertTrue(a.album.candidates(bit(PLAIN), Collections.emptySet()).isEmpty());
      a.backFromBin();
      a.minimal = false;
      a.review();
      assertEquals(View.VISIBLE, a.footer.getVisibility());
    }
  }

  @Test
  public void quickRevisitAndCancel() throws Exception {
    prepare();
    try (org.robolectric.android.controller.ActivityController<MainActivity> controller =
        Robolectric.buildActivity(MainActivity.class).setup()) {
      MainActivity a = controller.get();
      sync(a);
      cache(a);
      a.start(a.album);
      controller.windowFocusChanged(true);
      idle();
      assertEquals(View.GONE, a.marker.getVisibility());
      swipe(a.viewer, -350, 0);
      swipe(a.viewer, 350, 0);
      assertEquals(PLAIN, a.deck.state());
      assertEquals(View.VISIBLE, a.marker.getVisibility());
      assertTrue(a.marker.getText().toString().contains("已审未标记"));
      a.autoNext = true;
      a.toggleMark(-1);
      a.toggleMark(-1);
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(250));
      assertEquals(0, a.deck.index);
      assertEquals(PLAIN, a.deck.state());
      a.toggleMark(1);
      swipe(a.viewer, -350, 0);
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofMillis(250));
      assertEquals(1, a.deck.index);
      assertEquals(PLAIN, a.deck.state()); // Already visited while swiping back.
      assertEquals(View.VISIBLE, a.marker.getVisibility());
    }
  }

  @Test
  public void existingStarAndNewGroupsSurviveRestart() throws Exception {
    prepare();
    Context context = RuntimeEnvironment.getApplication();
    Catalog c = new Catalog(context.getContentResolver(), false);
    Catalog.Album all = c.albums.get(Catalog.ALL);
    String first = all.list.get(0), second = all.list.get(1), third = all.list.get(2);
    try (Journal db = new Journal(context)) {
      db.save(Catalog.ALL, second, first, 2); // 1.1 stars stored as integer 2
      db.save(Catalog.ALL, second, second, 1);
    }
    try (Journal db = new Journal(context)) {
      db.populate(c);
      assertEquals(UPPER, all.state(first));
      assertEquals(PLAIN, all.state(second));
      assertEquals(second, db.current(Catalog.ALL));
      db.save(Catalog.ALL, third, third, LOWER);
    }
    try (Journal db = new Journal(context)) {
      Catalog next = new Catalog(context.getContentResolver(), false);
      db.populate(next);
      Catalog.Album a = next.albums.get(Catalog.ALL);
      validate(a);
      assertEquals(LOWER, a.state(third));
      assertEquals(2, a.remaining());
      assertEquals(third, db.current(Catalog.ALL));
      assertEquals(1, a.upper);
      assertEquals(1, a.lower);
      assertEquals(1, a.plain);
    }
  }
}
