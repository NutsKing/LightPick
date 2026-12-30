package io.nutsking.lightpick;

import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.provider.MediaStore;
import java.util.*;

final class Catalog {
  static final String ALL = "*";
  static final String[] FIELDS = {
    "_id",
    "volume_name",
    "relative_path",
    "_display_name",
    "_size",
    "date_modified",
    "generation_added",
    "width",
    "height",
    "datetaken"
  };

  static class Photo {
    String albumId() {
      return volume + "/" + folder;
    }

    final String key, name, folder, volume;
    final long size, date;
    final int width, height;
    final Uri uri;

    Photo(Cursor c) {
      volume = c.getString(1);
      uri = ContentUris.withAppendedId(MediaStore.Images.Media.getContentUri(volume), c.getLong(0));
      name = c.getString(3);
      folder = c.getString(2) == null ? "根目录" : c.getString(2);
      size = c.getLong(4);
      key =
          volume
              + ":"
              + c.getLong(0)
              + ":"
              + c.getLong(6)
              + ":"
              + size
              + ":"
              + c.getLong(5)
              + ":"
              + name;
      width = c.getInt(7);
      height = c.getInt(8);
      date = c.getLong(9) > 0 ? c.getLong(9) : c.getLong(5) * 1000;
    }
  }

  static class Album {
    final String id, title;
    final List<String> list = new ArrayList<>();
    final Map<String, Integer> states = new HashMap<>();
    int upper, lower, plain;

    Album(String id, String title) {
      this.id = id;
      this.title = title;
    }

    int state(String key) {
      return states.getOrDefault(key, Deck.UNSEEN);
    }

    void set(String key, int value) {
      int old = state(key);
      if (old == value) return;
      if (old == Deck.UPPER) upper--;
      if (old == Deck.LOWER) lower--;
      if (old == Deck.PLAIN) plain--;
      if (value == Deck.UPPER) upper++;
      if (value == Deck.LOWER) lower++;
      if (value == Deck.PLAIN) plain++;
      if (value == Deck.UNSEEN) states.remove(key);
      else states.put(key, value);
    }

    int done() {
      return plain + upper + lower;
    }

    int remaining() {
      return list.size() - done();
    }

    int count(int group) {
      switch (group) {
        case Deck.UPPER:
          return upper;
        case Deck.LOWER:
          return lower;
        case Deck.PLAIN:
          return plain;
        default:
          return remaining();
      }
    }

    List<String> candidates(int mask, Set<String> exceptions) {
      List<String> result = new ArrayList<>();
      for (String key : list)
        if (Deck.selected(mask, state(key)) && !exceptions.contains(key)) result.add(key);
      return result;
    }
  }

  final LinkedHashMap<String, Album> albums = new LinkedHashMap<>();
  final HashMap<String, Photo> images = new HashMap<>();

  Catalog(ContentResolver resolver, boolean oldest) {
    Album all = new Album(ALL, "全部照片");
    albums.put(ALL, all);
    try (Cursor c =
        resolver.query(
            MediaStore.Images.Media.EXTERNAL_CONTENT_URI,
            FIELDS,
            "is_trashed=0 AND is_pending=0 AND _size>0",
            null,
            "_id DESC")) {
      if (c == null) throw new IllegalStateException();
      while (c.moveToNext()) {
        if (Thread.currentThread().isInterrupted()) throw new IllegalStateException();
        Photo p = new Photo(c);
        images.put(p.key, p);
        all.list.add(p.key);
      }
    }
    Comparator<String> byDate = Comparator.comparingLong(key -> images.get(key).date);
    all.list.sort(oldest ? byDate : byDate.reversed());
    for (String key : all.list) {
      Photo p = images.get(key);
      String id = p.albumId();
      Album a = albums.get(id);
      if (a == null) {
        String path = p.folder.replaceAll("/+$", "");
        a = new Album(id, path.substring(path.lastIndexOf('/') + 1));
        albums.put(id, a);
      }
      a.list.add(key);
    }
  }

  static boolean unchanged(ContentResolver resolver, Photo p) {
    try (Cursor c = resolver.query(p.uri, FIELDS, "is_trashed=0 AND is_pending=0", null, null)) {
      return c != null && c.moveToFirst() && new Photo(c).key.equals(p.key);
    }
  }
}
