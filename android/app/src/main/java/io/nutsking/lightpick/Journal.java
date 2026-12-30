package io.nutsking.lightpick;

import android.content.Context;
import android.database.*;
import android.database.sqlite.*;
import java.util.*;

/** Review records are independent for each folder and the combined library. */
final class Journal extends SQLiteOpenHelper {
  Journal(Context c) {
    super(c, "review.db", null, 2);
    setWriteAheadLoggingEnabled(true);
  }

  private void marks(SQLiteDatabase db) {
    db.execSQL(
        "CREATE TABLE marks(album TEXT NOT NULL,photo TEXT NOT NULL,flag INTEGER NOT NULL,PRIMARY"
            + " KEY(album,photo))");
    db.execSQL("CREATE INDEX photoIndex ON marks(photo)");
  }

  public void onCreate(SQLiteDatabase db) {
    db.execSQL("CREATE TABLE anchor(album TEXT PRIMARY KEY, photo TEXT)");
    db.execSQL("CREATE TABLE legacy(photo TEXT PRIMARY KEY, vote INTEGER NOT NULL)");
    marks(db);
  }

  public void onUpgrade(SQLiteDatabase db, int before, int after) {
    if (before < 2) {
      db.execSQL("ALTER TABLE votes RENAME TO legacy");
      marks(db);
    }
  }

  // Migrate only visible files. Keep inaccessible rows for a subsequent permission change.
  void populate(Catalog catalog) {
    SQLiteDatabase db = getWritableDatabase();
    db.beginTransaction();
    try {
      List<String> migrated = new ArrayList<>();
      try (Cursor c = db.rawQuery("SELECT photo,vote FROM legacy", null)) {
        while (c.moveToNext()) {
          String k = c.getString(0);
          Catalog.Photo p = catalog.images.get(k);
          if (p == null) continue;
          for (String album : new String[] {Catalog.ALL, p.albumId()})
            db.execSQL(
                "INSERT OR IGNORE INTO marks VALUES(?,?,?)", new Object[] {album, k, c.getInt(1)});
          migrated.add(k);
        }
      }
      for (String k : migrated) db.delete("legacy", "photo=?", new String[] {k});
      db.setTransactionSuccessful();
    } finally {
      db.endTransaction();
    }
    try (Cursor c = db.rawQuery("SELECT album,photo,flag FROM marks", null)) {
      while (c.moveToNext()) {
        String a = c.getString(0), key = c.getString(1);
        Catalog.Photo p = catalog.images.get(key);
        if (p != null && (a.equals(Catalog.ALL) || a.equals(p.albumId())))
          catalog.albums.get(a).set(key, c.getInt(2));
      }
    }
  }

  String current(String album) {
    try (Cursor c =
        getReadableDatabase()
            .rawQuery("SELECT photo FROM anchor WHERE album=?", new String[] {album})) {
      return c.moveToFirst() ? c.getString(0) : null;
    }
  }

  void save(String album, String next, String photo, int value) {
    SQLiteDatabase db = getWritableDatabase();
    db.beginTransaction();
    try {
      if (photo != null)
        db.execSQL(
            "INSERT OR REPLACE INTO marks VALUES(?,?,?)", new Object[] {album, photo, value});
      db.execSQL(
          "INSERT OR REPLACE INTO anchor(album,photo) VALUES(?,?)", new Object[] {album, next});
      db.setTransactionSuccessful();
    } finally {
      db.endTransaction();
    }
  }

  void reset(String album, Collection<String> photos) {
    SQLiteDatabase db = getWritableDatabase();
    db.beginTransaction();
    try {
      for (String key : photos) {
        if (album == null) db.delete("marks", "photo=?", new String[] {key});
        else db.delete("marks", "photo=? AND album=?", new String[] {key, album});
      }
      if (album != null) db.delete("anchor", "album=?", new String[] {album});
      db.setTransactionSuccessful();
    } finally {
      db.endTransaction();
    }
  }
}
