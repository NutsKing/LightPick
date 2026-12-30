#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif
#include "review.hpp"
#include "rotation.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace lp;
int main() {
  auto root =
      fs::temp_directory_path() /
      ("LightPick-tests-" +
       to_string(chrono::steady_clock::now().time_since_epoch().count()));
  if (!fs::create_directory(root))
    return 2;
  auto album = root / fs::u8path("相册 1"), store = root / "data";
  fs::create_directory(album);
  fs::create_directory(store);
  for (string file : {"图 10.jpg", "图 2.jpg", "图 3.JPG", "图 4.CR3",
                      "图 4.JPG", "图 4.JpEg", "图 4.nef", "图 4.xmp",
                      "图 4.JPEG.CR3", "图 2.xmp", "foo.txt"})
    ofstream(album / fs::u8path(file)) << "content";
  fs::create_directories(album / "inside");
  ofstream(album / "inside" / "more.jpg") << "x";
  for (string name :
       {"x.JpG", "x.JPEG", "X.JpEg", "y.z.jpeg", "x.png", "x.gif", "x.JFIF",
        "x.TIFF", "x.HEIC", "x.HeIF", "x.HIF", "x.BMP", "x.avif", "x.WEBp"})
    assert(supported(name));
  for (string name : {"x.jpg.CR3", "x.cr3", "x.NEF", "x.Dng", "x.cr2", "x.ARW",
                      "x.raf", "x.raw", "x.rw2", "x.orf", "x.XMP", "x.jpg.tmp"})
    assert(!supported(name));
  Album a;
  a.read(album, store);
  assert(a.size() == 5 && a.count[Unseen] == 5 && a.pos == 0 &&
         a.files[0].name == "图 2.jpg" && a.files.back().name == "图 10.jpg");
  assert(toggled(Up, Up) == Plain && toggled(Down, Down) == Plain &&
         toggled(Down, Up) == Up && toggled(Up, Down) == Down);
  assert(a.save(0, Up) && a.save(1, Plain) && a.save(2, Down) &&
         a.save(3, Up) && a.save(1, Down) && a.save(1, Plain));
  assert(a.count[Up] == 2 && a.count[Down] == 1 && a.count[Plain] == 1 &&
         a.count[Unseen] == 1 && a.nextUnseen(5) == 4);
  for (int m = 0; m < 8; m++) {
    auto ids = a.select((m << 1) | 1);
    assert(ids.size() == size_t(bool(m & 1) * 2 + bool(m & 2) + bool(m & 4)));
    for (int i : ids)
      assert(i != 4 && (bit(a.files[i].state) & (m << 1)));
  }
  assert(a.select(14, {0, 1}).size() == 2);
  ofstream(album / "1.jpg") << "new";
  ofstream(a.log, ios::app) << "\n2 1 garbage";
  auto rawPath = album / fs::u8path("图 4.CR3");
  ofstream(a.log, ios::app)
      << "\n1 " << fs::file_size(rawPath) << " "
      << fs::last_write_time(rawPath).time_since_epoch().count() << " "
      << quoted(rawPath.filename().u8string()) << " !\n";
  Album b;
  b.read(album, store);
  assert(b.pos == 2 && b.files[2].state == Plain && b.count[Unseen] == 2);
  assert(b.nextUnseen(1) == 5 && b.nextUnseen(6) == 0);
  assert(b.save(2, Plain));
  ofstream(b.files[2].file, ios::app) << "new bytes";
  fs::create_directory(album / "existing");
  bool refused = false;
  try {
    moveBatch(b, 14, {}, "existing");
  } catch (...) {
    refused = true;
  }
  assert(refused && fs::exists(b.files[1].file));
  auto result = moveBatch(b, 15, {4}, "pending");
  assert(result.moved == 2 && result.skipped == 1 &&
         fs::exists(b.files[2].file) && fs::exists(b.files[4].file));
  assert(fs::exists(album / fs::u8path("图 2.xmp")) &&
         fs::exists(result.location / fs::u8path("图 4.JpEg")) &&
         fs::exists(rawPath) && fs::exists(album / fs::u8path("图 4.xmp")) &&
         fs::exists(album / fs::u8path("图 4.nef")) &&
         !fs::exists(result.location / fs::u8path("图 4.CR3")));
  Album c;
  c.read(album, store);
  assert(c.size() == 4 && c.count[Plain] == 0 && c.count[Unseen] == 3 &&
         c.count[Up] == 1);
  Album d;
  d.read(album / "inside", store);
  assert(d.size() == 1 && d.count[Unseen] == 1 && d.log != c.log);
  cout << "PASS: sorting, 4 states, 8 policies, folder resume, stale files, "
          "exclusions and batch move\n";
  auto mixed = root / "mixed";
  fs::create_directory(mixed);
  for (auto f : {"IMG_1.CR3", "IMG_1.dng", "IMG_1.ARW", "IMG_1.xmp"})
    ofstream(mixed / f) << "raw";
  Album m;
  m.read(mixed, store);
  assert(m.size() == 0 && m.select(15).empty() && m.nextUnseen(0) == -1);
  for (auto f : {"IMG_1.HEIC", "IMG_1.PNG", "IMG_1.webp", "IMG_2.heif",
                 "IMG_3.gif", "IMG_4.bmp", "IMG_5.tiff", "IMG_6.avif"})
    ofstream(mixed / f) << "picture";
  m.read(mixed, store);
  assert(m.size() == 8 && m.count[Unseen] == 8);
  assert(m.save(0, Up) && m.save(1, Plain) && m.save(2, Down));
  m.read(mixed, store);
  assert(m.pos == 2 && m.count[Up] == 1 && m.count[Down] == 1 &&
         m.count[Plain] == 1 && m.count[Unseen] == 5);
  auto sorted = moveBatch(m, bit(Up) | bit(Down), {}, "marked");
  assert(sorted.moved == 2 && sorted.skipped == 0);
  assert(fs::exists(sorted.location / "IMG_1.HEIC") &&
         fs::exists(sorted.location / "IMG_1.webp"));
  for (auto f :
       {"IMG_1.CR3", "IMG_1.dng", "IMG_1.ARW", "IMG_1.xmp", "IMG_1.PNG",
        "IMG_2.heif", "IMG_3.gif", "IMG_4.bmp", "IMG_5.tiff", "IMG_6.avif"})
    assert(fs::exists(mixed / f));
  m.read(mixed, store);
  assert(m.size() == 6 && m.count[Plain] == 1 && m.count[Unseen] == 5);
  cout << "PASS: HEIC, WebP, PNG and other mixed formats, older progress "
          "records, RAW exclusion, exact subset moved.\n";
  auto original = m.files[0];
  auto stamp = fs::last_write_time(original.file);
  assert(m.save(0, Up, 1));
  assert(m.save(1, Plain, 3, false));
  m.read(mixed, store);
  assert(m.pos == 0 && m.files[0].state == Up && m.files[0].quarter == 1 &&
         m.files[1].quarter == 3);
  assert(m.save(0, Down));
  m.read(mixed, store);
  assert(m.files[0].state == Down && m.files[0].quarter == 1);
  assert(!m.save(0, Down, 4));
  assert(m.save(0, Down, 0));
  m.read(mixed, store);
  assert(m.files[0].quarter == 0 && m.files[1].quarter == 3);
  assert(fs::last_write_time(original.file) == stamp && original.same());
  string untouched;
  ifstream(original.file) >> untouched;
  assert(untouched == "picture");
  ofstream(original.file, ios::app) << " replacement";
  m.read(mixed, store);
  assert(m.files[0].quarter == 0 && m.files[0].state == Unseen);
  auto image = make_shared<DIB>();
  image->w = 3;
  image->h = 2;
  image->sourceWidth = 300;
  image->sourceHeight = 200;
  for (unsigned char i = 1; i <= 6; ++i)
    image->data.insert(image->data.end(), {i, 3, 7, 255});
  auto clockwise = rotated(image, 1), counter = rotated(image, -1);
  assert(clockwise->w == 2 && clockwise->h == 3 &&
         clockwise->sourceWidth == 200 && clockwise->sourceHeight == 300);
  int cw[] = {4, 1, 5, 2, 6, 3}, cc[] = {3, 6, 2, 5, 1, 4};
  for (int n = 0; n < 6; n++)
    assert(clockwise->data[n * 4] == cw[n] && counter->data[n * 4] == cc[n]);
  assert(rotated(clockwise, -1)->data == image->data);
  for (int w : {1, 31, 32, 33, 166})
    for (int h : {1, 7, 33, 90}) {
      image->w = w;
      image->h = h;
      image->data.resize(w * h * 4);
      for (size_t i = 0; i < image->data.size(); i++)
        image->data[i] = static_cast<unsigned char>(i * 23 + i / 256);
      for (int q = 0; q < 4; q++) {
        auto tmp = rotated(image, q);
        assert(rotated(tmp, 4 - q)->data == image->data);
        assert(rotated(tmp, 1)->data == rotated(image, q + 1)->data);
      }
    }
  cout << "PASS: per-image orientation, anchor and flags, original files "
          "intact, lossless pixel rotation across tile boundaries.\n";
  fs::remove_all(root);
}
