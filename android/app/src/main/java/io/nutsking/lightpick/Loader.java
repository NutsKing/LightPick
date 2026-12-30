package io.nutsking.lightpick;

import android.content.*;
import android.graphics.*;
import android.media.ExifInterface;
import android.os.*;
import android.util.*;
import android.widget.ImageView;
import java.io.InputStream;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;

final class Loader {
  final ContentResolver resolver;
  final Handler ui = new Handler(Looper.getMainLooper());
  final ThreadPoolExecutor small = (ThreadPoolExecutor) Executors.newFixedThreadPool(2);
  final ExecutorService big = Executors.newSingleThreadExecutor();
  final Set<String> running = new HashSet<>();
  final HashMap<String, Consumer<Bitmap>> wanted = new HashMap<>();
  final LruCache<String, Bitmap> cache, thumbs;
  final int edge;
  boolean closed;

  static LruCache<String, Bitmap> memory(int size) {
    return new LruCache<String, Bitmap>(size) {
      @Override
      protected int sizeOf(String k, Bitmap b) {
        return b.getAllocationByteCount();
      }
    };
  }

  Loader(ContentResolver r) {
    resolver = r;
    int mb = (int) (Runtime.getRuntime().maxMemory() >> 20);
    edge = mb >= 256 ? 2560 : mb >= 160 ? 2048 : 1440;
    cache = memory(Math.min(96, mb / 3) << 20);
    thumbs = memory(Math.min(16, mb / 12) << 20);
  }

  // Some providers can stream an image but don't expose a usable image descriptor.
  Bitmap streamPreview(Catalog.Photo p, int limit) {
    try {
      BitmapFactory.Options opts = new BitmapFactory.Options();
      opts.inJustDecodeBounds = true;
      try (InputStream in = resolver.openInputStream(p.uri)) {
        BitmapFactory.decodeStream(in, null, opts);
      }
      if (opts.outWidth <= 0 || opts.outHeight <= 0) return null;
      opts.inJustDecodeBounds = false;
      opts.inSampleSize = 1;
      while (Math.max(opts.outWidth, opts.outHeight) / opts.inSampleSize > limit)
        opts.inSampleSize *= 2;
      Bitmap decoded;
      try (InputStream in = resolver.openInputStream(p.uri)) {
        decoded = BitmapFactory.decodeStream(in, null, opts);
      }
      if (decoded == null) return null;
      try (InputStream in = resolver.openInputStream(p.uri)) {
        int orientation = new ExifInterface(in).getAttributeInt(ExifInterface.TAG_ORIENTATION, 1);
        Matrix matrix = new Matrix();
        switch (orientation) {
          case 2:
            matrix.setScale(-1, 1);
            break;
          case 3:
            matrix.setRotate(180);
            break;
          case 4:
            matrix.setScale(1, -1);
            break;
          case 5:
            matrix.setRotate(90);
            matrix.postScale(-1, 1);
            break;
          case 6:
            matrix.setRotate(90);
            break;
          case 7:
            matrix.setRotate(-90);
            matrix.postScale(-1, 1);
            break;
          case 8:
            matrix.setRotate(-90);
            break;
          default:
            return decoded;
        }
        return Bitmap.createBitmap(
            decoded, 0, 0, decoded.getWidth(), decoded.getHeight(), matrix, true);
      } catch (Exception ignored) {
        return decoded;
      }
    } catch (Exception | OutOfMemoryError ignored) {
      return null;
    }
  }

  void thumbnail(Catalog.Photo p, ImageView dest) {
    dest.setTag(p.key);
    Bitmap found = thumbs.get(p.key);
    dest.setImageBitmap(found);
    if (found != null) return;
    small.execute(
        () -> {
          try {
            Bitmap loaded;
            try {
              loaded = resolver.loadThumbnail(p.uri, new Size(320, 320), null);
            } catch (Exception unavailable) {
              loaded = streamPreview(p, 320);
            }
            if (loaded == null) return;
            Bitmap bmp = loaded;
            thumbs.put(p.key, bmp);
            ui.post(
                () -> {
                  if (!closed && p.key.equals(dest.getTag())) dest.setImageBitmap(bmp);
                });
          } catch (Exception | OutOfMemoryError ignored) {
          }
        });
  }

  void clearTasks() {
    small.getQueue().clear();
    wanted.clear();
  }

  void get(Catalog.Photo p, Consumer<Bitmap> callback) {
    String id = p.key;
    Bitmap found = cache.get(id);
    if (found != null) {
      if (callback != null) callback.accept(found);
      return;
    }
    if (callback != null) wanted.put(id, callback);
    if (!running.add(id)) return;
    big.execute(
        () -> {
          Bitmap result = null;
          try {
            result =
                ImageDecoder.decodeBitmap(
                    ImageDecoder.createSource(resolver, p.uri),
                    (decoder, info, src) -> {
                      Size dim = info.getSize();
                      float ratio = (float) edge / Math.max(dim.getWidth(), dim.getHeight());
                      if (ratio < 1)
                        decoder.setTargetSize(
                            Math.max(1, Math.round(dim.getWidth() * ratio)),
                            Math.max(1, Math.round(dim.getHeight() * ratio)));
                      decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                    });
          } catch (Exception | OutOfMemoryError ignored) {
          }
          Bitmap done = result == null ? streamPreview(p, edge) : result;
          ui.post(
              () -> {
                if (closed) return;
                running.remove(id);
                if (done != null) cache.put(id, done);
                Consumer<Bitmap> show = wanted.remove(id);
                if (show != null) show.accept(done);
              });
        });
  }

  void close() {
    closed = true;
    clearTasks();
    big.shutdownNow();
    small.shutdownNow();
    cache.evictAll();
    thumbs.evictAll();
  }
}
