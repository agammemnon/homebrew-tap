#pragma once
#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>
// File identities are included in the view name so that replacement never
// reuses an old FUSE inode or cached decoded frames.
static inline int source_id(char *out, size_t len, const struct stat *s) {
  return snprintf(out, len, "%llx-%llx-%llx-%llx-%lx-%llx-%lx", (unsigned long long)s->st_dev,
                  (unsigned long long)s->st_ino, (unsigned long long)s->st_size,
                  (unsigned long long)s->st_mtim.tv_sec, (unsigned long)s->st_mtim.tv_nsec,
                  (unsigned long long)s->st_ctim.tv_sec, (unsigned long)s->st_ctim.tv_nsec);
}
