#define FUSE_USE_VERSION 35
#include "decoder.hpp"
#include "version.h"
#include <chrono>
#include <fuse.h>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <string_view>

using Clock = std::chrono::steady_clock;
struct Entry {
  Source src;
  Description info;
  std::mutex mutex;
  std::weak_ptr<Session> session;
  explicit Entry(const char *p) : src(p, true), info(src.fd) {}
  std::shared_ptr<Session> use() {
    std::lock_guard guard(mutex);
    auto s = session.lock();
    if (!s) {
      s = std::make_shared<Session>(src, info);
      session = s;
    }
    return s;
  }
};
// The handle owns the file for the full lifetime of the decoder, even if
// the entry falls out of the bounded metadata cache while the clip is open.
struct Handle {
  std::shared_ptr<Entry> entry;
  std::shared_ptr<Session> session;
};
struct Slot {
  std::mutex init;
  std::shared_ptr<Entry> entry;
  bool ready = false;
};
static std::string mountPath;
static constexpr std::string_view leaf = "/@frames.mov";
static std::shared_ptr<Entry> lookup(const char *path) {
  std::string name(path);
  if (!name.ends_with(leaf))
    return {};
  size_t slash = name.find('/', 1);
  if (slash == std::string::npos || slash > 158 || slash + leaf.size() + 4 >= name.size())
    return {};
  std::string file = name.substr(slash, name.size() - slash - leaf.size());
  if (strcasecmp(file.c_str() + file.size() - 4, ".mp4") || file.starts_with(mountPath + "/") ||
      file.starts_with("/proc/") || file.starts_with("/dev/") || file.starts_with("/sys/") ||
      file.find("/../") != std::string::npos || file.find("/./") != std::string::npos ||
      file.find("//") != std::string::npos)
    return {};
  static std::mutex cacheLock;
  static std::list<std::string> order;
  using Node = std::pair<std::shared_ptr<Slot>, std::list<std::string>::iterator>;
  static std::map<std::string, Node> cache;
  std::shared_ptr<Slot> slot;
  {
    std::lock_guard guard(cacheLock);
    auto i = cache.find(name);
    if (i == cache.end()) {
      slot = std::make_shared<Slot>();
      if (cache.size() >= 96) {
        cache.erase(order.back());
        order.pop_back();
      }
      order.push_front(name);
      cache.emplace(name, Node(slot, order.begin()));
    } else {
      slot = i->second.first;
      order.splice(order.begin(), order, i->second.second);
    }
  }
  std::lock_guard guard(slot->init);
  if (!slot->ready) {
    try {
      auto opened = std::make_shared<Entry>(file.c_str());
      char key[160];
      source_id(key, sizeof key, &opened->src.st);
      if (name.substr(1, slash - 1) != key)
        return {};
      slot->entry = opened;
      if (tracing)
        std::cerr << "MP4 view ready " << opened->info.frames << " frames, " << opened->info.channels
                  << " audio channels\n";
    } catch (const std::exception &e) {
      if (tracing)
        std::cerr << "Use original file: " << e.what() << "\n";
    }
    slot->ready = true;
  }
  return slot->entry;
}
static int attr(const char *path, struct stat *st, fuse_file_info *fi) {
  try {
    memset(st, 0, sizeof(*st));
    if (!std::string_view(path).ends_with(leaf)) {
      st->st_mode = S_IFDIR | 0500;
      st->st_nlink = 2;
      st->st_uid = getuid();
      st->st_gid = getgid();
      return 0;
    }
    auto f = fi && fi->fh ? reinterpret_cast<Handle *>(fi->fh)->entry : lookup(path);
    if (!f || !f->src.unchanged())
      return -ENOENT;
    *st = f->src.st;
    st->st_mode = S_IFREG | 0400;
    st->st_uid = getuid();
    st->st_gid = getgid();
    st->st_size = f->info.size;
    st->st_blocks = (st->st_size + 511) / 512;
    st->st_nlink = 1;
    return 0;
  } catch (...) {
    return -EIO;
  }
}
static int listing(const char *, void *buf, fuse_fill_dir_t add, off_t, fuse_file_info *,
                   fuse_readdir_flags) {
  auto flags = fuse_fill_dir_flags(0);
  add(buf, ".", nullptr, 0, flags);
  add(buf, "..", nullptr, 0, flags);
  return 0;
}
static int opened(const char *path, fuse_file_info *fi) {
  try {
    if ((fi->flags & O_ACCMODE) != O_RDONLY)
      return -EROFS;
    auto f = lookup(path);
    if (!f)
      return -ENOENT;
    if (!f->src.unchanged())
      return -ESTALE;
    fi->fh = reinterpret_cast<uint64_t>(new Handle{f, f->use()});
    fi->keep_cache = 1;
    return 0;
  } catch (...) {
    return -EIO;
  }
}
static int closed(const char *, fuse_file_info *fi) {
  delete reinterpret_cast<Handle *>(fi->fh);
  return 0;
}
static int readData(const char *, char *buf, size_t n, off_t off, fuse_file_info *fi) {
  if (off < 0)
    return -EINVAL;
  auto &s = *reinterpret_cast<Handle *>(fi->fh)->session;
  try {
    if (!s.source.unchanged())
      return -ESTALE;
    return s.read(buf, n, off);
  } catch (const std::exception &e) {
    fprintf(stderr, "MP4 read error: %s\n", e.what());
    return -EIO;
  }
}
int main(int argc, char **argv) {
  if (argc != 2 || argv[1][0] != '/')
    return 2;
  mountPath = argv[1];
  av_log_set_level(AV_LOG_ERROR);
  tracing = getenv("DAKOTA_TRACE") != nullptr;
  fuse_operations ops{};
  ops.getattr = attr;
  ops.readdir = listing;
  ops.open = opened;
  ops.release = closed;
  ops.read = readData;
  char flag[] = "-f", options[] = "-oro,nosuid,nodev,noexec,default_permissions,fsname=dakota-live-mp4";
  char *params[] = {argv[0], flag, options, argv[1], nullptr};
  return fuse_main(4, params, &ops, nullptr);
}
