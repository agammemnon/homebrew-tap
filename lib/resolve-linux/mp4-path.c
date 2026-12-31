// Process-local MP4 reader and optional Deliver integration for Resolve on x86-64 Linux.
#define _GNU_SOURCE
#include "version.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "deliver.h"

static char mountpoint[PATH_MAX];
static int active;
static __thread int inside;
static int (*realopen)(const char *, int, ...);
static int (*realat)(int, const char *, int, ...);
static FILE *(*realfile)(const char *, const char *);
static int (*realstat)(int, const char *, struct stat *, int);

__attribute__((constructor)) static void init(void) {
  realclose = dlsym(RTLD_NEXT, "close");
  realopen = dlsym(RTLD_NEXT, "open64");
  realat = dlsym(RTLD_NEXT, "openat64");
  realfile = dlsym(RTLD_NEXT, "fopen64");
  realstat = dlsym(RTLD_NEXT, "fstatat");
  const char *root = getenv("DAKOTA_MOVIE_VIEW");
  const char *install = getenv("RESOLVE_INSTALL_LOCATION");
  char expected[PATH_MAX];
  struct stat current, desired;
  if (!realopen || !realat || !realfile || !realstat || !realclose)
    return;
  const char *probe = getenv("DAKOTA_CHECK_VIEW");
  if (!probe) {
    if (!install || snprintf(expected, sizeof expected, "%s/bin/resolve", install) >= (int)sizeof expected)
      return;
    probe = expected;
  }
  if (realstat(AT_FDCWD, "/proc/self/exe", &current, 0) || realstat(AT_FDCWD, probe, &desired, 0) ||
      current.st_dev != desired.st_dev || current.st_ino != desired.st_ino)
    return;
  if (!getenv("DAKOTA_CHECK_VIEW"))
    enable_delivery(getenv("DAKOTA_DELIVER_FD"));
  unsetenv("DAKOTA_DELIVER_FD");
  if (root && !strncmp(root, "/tmp/resolve-mp4-", 17) && strlen(root) < sizeof mountpoint) {
    strcpy(mountpoint, root);
    active = 1;
  }
  // Scope the adapter to this program; restore the original launch environment
  // before the application can create helper processes.
  const char *saved = getenv("DAKOTA_PARENT_PRELOAD");
  if (saved && *saved)
    setenv("LD_PRELOAD", saved, 1);
  else
    unsetenv("LD_PRELOAD");
  unsetenv("DAKOTA_PARENT_PRELOAD");
  unsetenv("DAKOTA_MOVIE_VIEW");
  unsetenv("DAKOTA_CHECK_VIEW");
}

static int candidate(const char *p) {
  if (!active || inside || !p)
    return 0;
  size_t n = strlen(p);
  return n > 4 && !strcasecmp(p + n - 4, ".mp4");
}
static int route(int dir, const char *p, char path[PATH_MAX]) {
  char src[PATH_MAX], local[PATH_MAX], key[160];
  struct stat st, view;
  if (realstat(dir, p, &st, 0) || !S_ISREG(st.st_mode) || st.st_size < 12)
    return 0;
  if (*p != '/' && dir != AT_FDCWD) {
    if (snprintf(local, sizeof local, "/proc/self/fd/%d/%s", dir, p) >= (int)sizeof local)
      return 0;
    p = local;
  }
  if (!realpath(p, src) || !strncmp(src, mountpoint, strlen(mountpoint)) || !strncmp(src, "/proc/", 6) ||
      !strncmp(src, "/dev/", 5) || !strncmp(src, "/sys/", 5))
    return 0;
  source_id(key, sizeof key, &st);
  int len = snprintf(path, PATH_MAX, "%s/%s%s/@frames.mov", mountpoint, key, src);
  return len > 0 && len < PATH_MAX && !realstat(AT_FDCWD, path, &view, 0) && S_ISREG(view.st_mode);
}
static int redirected(int dir, const char *p, char path[PATH_MAX]) {
  if (!candidate(p))
    return 0;
  int saved = errno;
  inside = 1;
  int ok = route(dir, p, path);
  inside = 0;
  errno = saved;
  return ok;
}
static int opening(int dir, const char *p, int flags, mode_t mode) {
  if ((flags & O_ACCMODE) == O_RDONLY &&
      !(flags & (O_CREAT | O_TRUNC | O_DIRECTORY | O_PATH | O_APPEND | O_NOFOLLOW | O_DIRECT)) &&
      candidate(p)) {
    char path[PATH_MAX];
    if (redirected(dir, p, path)) {
      int saved = errno;
      int file = realopen(path, flags, mode);
      if (file >= 0)
        return file;
      errno = saved;
    }
  }
  if (monitor_output(p, flags)) {
    int fd = begin_output(p);
    if (fd != -2)
      return fd;
  }
  return dir == AT_FDCWD ? realopen(p, flags, mode) : realat(dir, p, flags, mode);
}
#define GET_MODE(flags)                                                                                 \
  mode_t mode = 0;                                                                                      \
  if (((flags) & O_CREAT) || (((flags) & O_TMPFILE) == O_TMPFILE)) {                                    \
    va_list ap;                                                                                         \
    va_start(ap, flags);                                                                                \
    mode = va_arg(ap, mode_t);                                                                          \
    va_end(ap);                                                                                         \
  }
int open(const char *p, int flags, ...) {
  if (!realopen)
    realopen = dlsym(RTLD_NEXT, "open64");
  GET_MODE(flags)
  return opening(AT_FDCWD, p, flags, mode);
}
int openat(int dir, const char *p, int flags, ...) {
  if (!realat)
    realat = dlsym(RTLD_NEXT, "openat64");
  if (!realopen)
    realopen = dlsym(RTLD_NEXT, "open64");
  GET_MODE(flags)
  return opening(dir, p, flags, mode);
}
FILE *fopen(const char *p, const char *mode) {
  if (!realfile)
    realfile = dlsym(RTLD_NEXT, "fopen64");
  if (mode[0] == 'r' && !strchr(mode, '+') && candidate(p)) {
    char path[PATH_MAX];
    if (redirected(AT_FDCWD, p, path)) {
      int saved = errno;
      FILE *f = realfile(path, mode);
      if (f)
        return f;
      errno = saved;
    }
  }
  return realfile(p, mode);
}
// On Dakota x86-64 these use the same off_t, struct stat and calling convention.
extern __typeof(open) open64 __attribute__((alias("open")));
extern __typeof(openat) openat64 __attribute__((alias("openat")));
extern __typeof(fopen) fopen64 __attribute__((alias("fopen")));
