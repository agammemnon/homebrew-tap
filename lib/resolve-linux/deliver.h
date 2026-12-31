// Resolve writes a Batch Renders XML before opening the corresponding movie.
// The launcher checks the job tag and exact destination before staging. Closing the
// video on the render thread waits for the final MP4, including in a queue.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <sys/socket.h>

static int delivery = -1;
static int (*realclose)(int);
static pthread_mutex_t metadata_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t encoder_lock = PTHREAD_MUTEX_INITIALIZER;
static char current_job[PATH_MAX];

struct pending {
  struct pending *next;
  int fd;
  dev_t device;
  ino_t inode;
};
static struct pending *pending_head;
static _Atomic unsigned pending_count;

static void enable_delivery(const char *value) {
  if (!value || !*value)
    return;
  char *end;
  long fd = strtol(value, &end, 10);
  int type;
  socklen_t size = sizeof type;
  if (!*end && fd >= 3 && fd <= INT_MAX &&
      !getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) && type == SOCK_SEQPACKET &&
      !fcntl(fd, F_SETFD, FD_CLOEXEC))
    delivery = (int)fd;
}

static int monitor_output(const char *path, int flags) {
  if (delivery < 0 || !path || path[0] != '/' || !(flags & O_CREAT) || !(flags & O_TRUNC) ||
      (flags & O_ACCMODE) != O_WRONLY)
    return 0;

  const char *base = strrchr(path, '/') + 1;
  const char *end = strstr(base, ".xml.resolve.new.");
  if (end && end - base == 36 && strstr(path, "/Batch Renders/")) {
    size_t n = end + 4 - path;
    if (n < sizeof current_job) {
      pthread_mutex_lock(&metadata_lock);
      memcpy(current_job, path, n);
      current_job[n] = 0;
      pthread_mutex_unlock(&metadata_lock);
    }
    return 0;
  }
  size_t len = strlen(base);
  return len > 4 && !strcasecmp(base + len - 4, ".mp4");
}

static int remember_output(int fd) {
  struct stat st;
  struct pending *p = calloc(1, sizeof *p);
  if (!p || fstat(fd, &st)) {
    int saved = errno;
    free(p);
    realclose(fd);
    errno = saved;
    return -1;
  }
  p->fd = fd;
  p->device = st.st_dev;
  p->inode = st.st_ino;
  pthread_mutex_lock(&metadata_lock);
  p->next = pending_head;
  pending_head = p;
  atomic_fetch_add(&pending_count, 1);
  pthread_mutex_unlock(&metadata_lock);
  return fd;
}

// -2 means a normal Resolve export. All other outcomes are file descriptors
// or real errors. The launcher creates a private temporary file only for
// tagged jobs. No user-selected destination is truncated by this path.
static int begin_output(const char *path) {
  char job[PATH_MAX];
  pthread_mutex_lock(&metadata_lock);
  strcpy(job, current_job);
  pthread_mutex_unlock(&metadata_lock);
  if (!*job || strlen(path) >= PATH_MAX)
    return -2;

  struct iovec args[2] = {{job, strlen(job) + 1}, {(void *)path, strlen(path) + 1}};
  struct msghdr request = {.msg_iov = args, .msg_iovlen = 2};
  char result = 0;
  struct iovec answer = {&result, 1};
  union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } control = {0};
  struct msghdr response = {.msg_iov = &answer, .msg_iovlen = 1, .msg_control = control.buf,
                            .msg_controllen = sizeof control.buf};
  ssize_t n;
  pthread_mutex_lock(&encoder_lock);
  do {
    n = sendmsg(delivery, &request, MSG_NOSIGNAL);
  } while (n < 0 && errno == EINTR);
  if (n > 0) {
    do {
      n = recvmsg(delivery, &response, MSG_CMSG_CLOEXEC);
    } while (n < 0 && errno == EINTR);
  }
  pthread_mutex_unlock(&encoder_lock);
  if (n == 1 && result == 'P')
    return -2;
  struct cmsghdr *c = CMSG_FIRSTHDR(&response);
  if (n == 1 && result == '1' && c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS &&
      c->cmsg_len == CMSG_LEN(sizeof(int))) {
    int fd;
    memcpy(&fd, CMSG_DATA(c), sizeof fd);
    return remember_output(fd);
  }
  errno = EIO;
  return -1;
}

static int finalize_output(struct pending *p) {
  // SCM_RIGHTS pins the exact file. No shell or executable name from a project.
  struct iovec data = {.iov_base = (void *)"C", .iov_len = 1};
  union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } control = {0};
  struct msghdr msg = {.msg_iov = &data, .msg_iovlen = 1, .msg_control = control.buf,
                       .msg_controllen = sizeof control.buf};
  struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
  c->cmsg_level = SOL_SOCKET;
  c->cmsg_type = SCM_RIGHTS;
  c->cmsg_len = CMSG_LEN(sizeof(int));
  memcpy(CMSG_DATA(c), &p->fd, sizeof p->fd);
  ssize_t n;
  char reply = 0;
  pthread_mutex_lock(&encoder_lock);
  do {
    n = sendmsg(delivery, &msg, MSG_NOSIGNAL);
  } while (n < 0 && errno == EINTR);
  if (n == (ssize_t)data.iov_len) {
    do {
      n = recv(delivery, &reply, 1, 0);
    } while (n < 0 && errno == EINTR);
  }
  pthread_mutex_unlock(&encoder_lock);
  return n == 1 && reply == '1';
}

int close(int fd) {
  if (!realclose)
    realclose = dlsym(RTLD_NEXT, "close");
  if (!atomic_load(&pending_count))
    return realclose(fd);
  pthread_mutex_lock(&metadata_lock);
  struct pending **it = &pending_head;
  while (*it && (*it)->fd != fd)
    it = &(*it)->next;
  struct pending *p = *it;
  if (p) {
    *it = p->next;
    atomic_fetch_sub(&pending_count, 1);
  }
  pthread_mutex_unlock(&metadata_lock);
  if (!p)
    return realclose(fd);
  struct stat st;
  int ok = !fstat(fd, &st) && st.st_dev == p->device && st.st_ino == p->inode && finalize_output(p);
  free(p);
  int rc = realclose(fd);
  if (!ok) {
    errno = EIO;
    return -1;
  }
  return rc;
}
