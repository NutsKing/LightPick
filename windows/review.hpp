#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace lp {
namespace fs = std::filesystem;
using namespace std;
enum State { Unseen, Up, Down, Plain };
inline int bit(int s) { return s >= Up && s <= Plain ? 1 << s : 0; }
inline int toggled(int s, int dir) { return s == dir ? Plain : dir; }
inline bool supported(string name) {
  auto p = name.find_last_of('.');
  if (p == string::npos)
    return false;
  name.erase(0, p);
  for (auto &c : name)
    c = (char)tolower((unsigned char)c);
  static const unordered_set<string> types = {
      ".jpg",  ".jpeg", ".jpe", ".jfif", ".png",   ".apng",  ".bmp",  ".dib",
      ".gif",  ".tiff", ".tif", ".heic", ".heics", ".heifs", ".heif", ".hif",
      ".webp", ".avif", ".jxr", ".wdp",  ".hdp",   ".ico"};
  return types.count(name) != 0;
}
inline bool natural(const string &a, const string &b) {
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (isdigit((unsigned char)a[i]) && isdigit((unsigned char)b[j])) {
      size_t u = i, v = j;
      while (i < a.size() && isdigit((unsigned char)a[i]))
        ++i;
      while (j < b.size() && isdigit((unsigned char)b[j]))
        ++j;
      while (u < i && a[u] == '0')
        ++u;
      while (v < j && b[v] == '0')
        ++v;
      if (i - u != j - v)
        return i - u < j - v;
      int t = a.compare(u, i - u, b, v, j - v);
      if (t)
        return t < 0;
    } else {
      int x = tolower((unsigned char)a[i++]),
          y = tolower((unsigned char)b[j++]);
      if (x != y)
        return x < y;
    }
  }
  if (i < a.size() || j < b.size())
    return i == a.size();
  return a < b;
}
struct Photo {
  fs::path file;
  string name;
  uintmax_t bytes = 0;
  int64_t stamp = 0;
  int state = Unseen;
  int quarter = 0;
  bool same() const {
    error_code ec;
    auto t = fs::symlink_status(file, ec);
    if (ec || !fs::is_regular_file(t))
      return false;
    auto size = fs::file_size(file, ec);
    if (ec || size != bytes)
      return false;
    auto time = fs::last_write_time(file, ec);
    return !ec && time.time_since_epoch().count() == stamp;
  }
};
inline string idFor(const string &s) {
  uint64_t n = 14695981039346656037ull;
  for (unsigned char c : s)
    n = (n ^ c) * 1099511628211ull;
  ostringstream o;
  o << hex << n;
  return o.str();
}
// Append-only records: index is deliberately absent. A renamed, replaced or
// retouched file does not inherit the decision for an older file occupying the
// same position.
struct Album {
  fs::path folder, log;
  vector<Photo> files;
  array<int, 4> count{};
  int pos = 0;
  bool failed = false;
  int size() const { return (int)files.size(); }
  int nextUnseen(int from) const {
    for (int n = 0; n < size(); n++) {
      int i = (from + n) % size();
      if (files[i].state == Unseen)
        return i;
    }
    return -1;
  }
  void read(const fs::path &dir, const fs::path &store) {
    *this = Album{};
    folder = fs::canonical(dir);
    string token = folder.u8string();
    log = store / (idFor(token) + ".lp");
    error_code ec;
    for (const fs::directory_entry &e : fs::directory_iterator(folder)) {
      string name = e.path().filename().u8string();
      if (!supported(name) || !fs::is_regular_file(e.symlink_status(ec)) || ec)
        continue;
      auto bytes = e.file_size(ec);
      if (ec || !bytes)
        continue;
      auto stamp = e.last_write_time(ec);
      if (ec)
        continue;
      files.push_back(
          {e.path(), name, bytes, stamp.time_since_epoch().count(), Unseen});
    }
    sort(files.begin(), files.end(),
         [](auto &a, auto &b) { return natural(a.name, b.name); });
    unordered_map<string, int> ids;
    for (int i = 0; i < size(); ++i)
      ids.emplace(files[i].name, i);
    ifstream f(log, ios::binary);
    string buf;
    int last = -1;
    if (f) {
      getline(f, buf);
      if (buf != token)
        throw runtime_error("Wrong album journal");
      while (getline(f, buf)) {
        istringstream row(buf);
        int s;
        int64_t stamp;
        uintmax_t bytes;
        string name;
        char end;
        if (!(row >> s >> bytes >> stamp >> quoted(name) >> end) ||
            end != '!' || s < 0 || s > 3)
          continue;
        auto it = ids.find(name);
        if (it == ids.end())
          continue;
        auto &i = files[it->second];
        if (i.bytes != bytes || i.stamp != stamp)
          continue;
        i.state = s;
        int angle = 0, anchor = 1;
        if (row >> angle) {
          if (angle >= 0 && angle < 4)
            i.quarter = angle;
          if (!(row >> anchor))
            anchor = 1;
        }
        if (anchor)
          last = it->second;
      }
      if (f.bad())
        throw runtime_error("Unreadable journal");
    } else {
      if (fs::exists(log))
        throw runtime_error("Inaccessible journal");
      ofstream out(log, ios::binary);
      out << token << '\n';
      out.flush();
      if (!out)
        throw runtime_error("Cannot save progress");
    }
    for (const auto &i : files)
      ++count[i.state];
    pos = last >= 0 ? last : max(0, nextUnseen(0));
  }
  bool save(int index, int s, int quarter = -1, bool anchor = true) {
    if (index < 0 || index >= size() || s < 0 || s > 3)
      return false;
    auto &p = files[index];
    if (quarter == -1)
      quarter = p.quarter;
    if (quarter < 0 || quarter > 3)
      return false;
    ofstream out(log, ios::binary | ios::app);
    out << '\n'
        << s << ' ' << p.bytes << ' ' << p.stamp << ' ' << quoted(p.name)
        << " ! " << quarter << " " << int(anchor) << "\n";
    out.flush();
    if (!out) {
      failed = true;
      return false;
    }
    --count[p.state];
    p.state = s;
    p.quarter = quarter;
    ++count[s];
    failed = false;
    return true;
  }
  vector<int> select(int mask, const unordered_set<int> &excluded = {}) const {
    vector<int> ids;
    for (int i = 0; i < size(); i++)
      if ((mask & bit(files[i].state)) && !excluded.count(i))
        ids.push_back(i);
    return ids;
  }
};
struct Batch {
  fs::path location;
  int moved = 0, skipped = 0;
};
// Operate only on a fresh directory, with no overwrite and no delete fallback.
inline Batch moveBatch(const Album &a, int mask,
                       const unordered_set<int> &except,
                       const string &batchName) {
  Batch b;
  auto ids = a.select(mask, except);
  if (ids.empty())
    return b;
  if (batchName.empty() || batchName.find_first_of("/\\:") != string::npos ||
      batchName == "." || batchName == "..")
    throw invalid_argument("batch");
  b.location = a.folder / fs::u8path(batchName);
  if (!fs::create_directory(b.location))
    throw runtime_error("Batch already exists");
  for (int i : ids) {
    const Photo &p = a.files[i];
    if (!supported(p.file.filename().u8string()) || !p.same() ||
        p.file.parent_path() != a.folder) {
      b.skipped++;
      continue;
    }
    auto dest = b.location / p.file.filename();
#ifdef _WIN32
    if (GetFileAttributesW(p.file.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) {
      ++b.skipped;
      continue;
    }
    if (MoveFileW(p.file.c_str(), dest.c_str()))
      ++b.moved;
    else
      ++b.skipped;
#else
    error_code ec;
    if (fs::exists(dest, ec)) {
      b.skipped++;
      continue;
    }
    fs::rename(p.file, dest, ec);
    if (ec)
      ++b.skipped;
    else
      ++b.moved;
#endif
  }
  return b;
}
} // namespace lp
