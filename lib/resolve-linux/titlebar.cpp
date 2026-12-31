// Request GNOME's normal window frame only for this launch's Resolve editor.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <poll.h>
#include <string>
#include <unistd.h>
#include <vector>
using namespace std;
static Display *display;
static Window root;
static bool trace;
static int fail(Display *, XErrorEvent *) { return 0; } // windows may close during enumeration
static Atom atom(const char *name) { return XInternAtom(display, name, False); }
static vector<unsigned long> properties(Window w, Atom name) {
  unsigned char *p = nullptr;
  Atom type;
  int format = 0;
  unsigned long count = 0, after = 0;
  vector<unsigned long> result;
  if (!XGetWindowProperty(display, w, name, 0, 16384, False, AnyPropertyType, &type, &format, &count,
                          &after, &p) &&
      format == 32 && p) {
    auto data = reinterpret_cast<unsigned long *>(p);
    result.assign(data, data + count);
  }
  if (p)
    XFree(p);
  return result;
}
static string text(Window w, Atom name) {
  unsigned char *p = nullptr;
  Atom type;
  int format = 0;
  unsigned long count = 0, after = 0;
  string result;
  if (!XGetWindowProperty(display, w, name, 0, 128, False, AnyPropertyType, &type, &format, &count,
                          &after, &p) &&
      format == 8 && p)
    result.assign(reinterpret_cast<char *>(p), count);
  if (p)
    XFree(p);
  return result;
}
static void request(Window w, Atom state, long action, Atom first, Atom second = None) {
  XEvent x{};
  x.type = ClientMessage;
  x.xclient.window = w;
  x.xclient.message_type = state;
  x.xclient.format = 32;
  x.xclient.data.l[0] = action;
  x.xclient.data.l[1] = first;
  x.xclient.data.l[2] = second;
  x.xclient.data.l[3] = 1;
  XSendEvent(display, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &x);
}
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  unsigned long pid = strtoul(argv[1], nullptr, 10);
  if (!pid)
    return 2;
  trace = getenv("DAKOTA_TRACE") != nullptr;
  display = XOpenDisplay(nullptr);
  if (!display)
    return 1;
  XSetErrorHandler(fail);
  root = DefaultRootWindow(display);
  const auto clients = atom("_NET_CLIENT_LIST"), pidProp = atom("_NET_WM_PID"),
             name = atom("_NET_WM_NAME"), state = atom("_NET_WM_STATE"),
             full = atom("_NET_WM_STATE_FULLSCREEN"), v = atom("_NET_WM_STATE_MAXIMIZED_VERT"),
             h = atom("_NET_WM_STATE_MAXIMIZED_HORZ"), motif = atom("_MOTIF_WM_HINTS"),
             extents = atom("_NET_FRAME_EXTENTS");
  XSelectInput(display, root, PropertyChangeMask);
  map<Window, bool> watched;
  auto update = [&](Window w) {
    auto title = text(w, name);
    bool manager = !strcasecmp(title.c_str(), "Project Manager");
    bool editor = !strncasecmp(title.c_str(), "DaVinci Resolve - ", 18);
    if (!manager && !editor)
      return;
    auto hints = properties(w, motif);
    auto states = properties(w, state);
    bool isFull = find(states.begin(), states.end(), full) != states.end();
    XWindowAttributes a{};
    if (!XGetWindowAttributes(display, w, &a) || a.override_redirect || a.map_state != IsViewable)
      return;
    bool first = !watched[w];
    watched[w] = true;
    bool maximized = find(states.begin(), states.end(), v) != states.end() &&
                     find(states.begin(), states.end(), h) != states.end();
    if (trace) {
      auto ex = properties(w, extents);
      fprintf(stderr, "Editor %lu %dx%d maximized=%d fullscreen=%d hints=", w, a.width, a.height,
              maximized, isFull);
      for (auto x : hints)
        fprintf(stderr, "%lu ", x);
      fprintf(stderr, "extents=");
      for (auto x : ex)
        fprintf(stderr, "%lu ", x);
      fprintf(stderr, "\n");
    }
    if (hints.size() < 5)
      hints.resize(5);
    if ((hints[0] & 3) != 3 || hints[1] != 1 || hints[2] != 1) {
      hints[0] |= 3;
      hints[1] = 1;
      hints[2] = 1;
      XChangeProperty(display, w, motif, motif, 32, PropModeReplace, (unsigned char *)hints.data(), 5);
    }
    if (isFull)
      request(w, state, 0, full);
    if (editor && !maximized &&
        (isFull ||
         (first && a.width >= WidthOfScreen(a.screen) && a.height >= HeightOfScreen(a.screen))))
      request(w, state, 1, h, v);
    XFlush(display);
  };
  auto scan = [&]() {
    auto list = properties(root, clients);
    for (auto i = watched.begin(); i != watched.end();) {
      if (find(list.begin(), list.end(), i->first) == list.end())
        i = watched.erase(i);
      else
        ++i;
    }
    for (auto w : list) {
      if (watched.count(w))
        continue;
      auto id = properties(w, pidProp);
      if (id.size() != 1 || id[0] != pid)
        continue;
      auto cls = text(w, XA_WM_CLASS);
      if (strcasecmp(cls.c_str(), "resolve"))
        continue;
      watched[w] = false;
      XSelectInput(display, w, PropertyChangeMask | StructureNotifyMask);
      if (trace)
        fprintf(stderr, "Resolve window %lu for PID %lu\n", w, pid);
      update(w);
    }
  };
  scan();
  auto tick = chrono::steady_clock::now();
  for (;;) {
    bool rescan = false;
    map<Window, bool> pending;
    while (XPending(display)) {
      XEvent e;
      XNextEvent(display, &e);
      if (e.type == PropertyNotify) {
        auto w = e.xproperty.window;
        auto attr = e.xproperty.atom;
        if (w == root && attr == clients)
          rescan = true;
        else if (watched.count(w) && (attr == motif || attr == name || attr == state || attr == extents))
          pending[w] = true;
      }
      if (e.type == MapNotify && watched.count(e.xmap.window))
        pending[e.xmap.window] = true;
      if (e.type == DestroyNotify)
        watched.erase(e.xdestroywindow.window);
    }
    auto now = chrono::steady_clock::now();
    if (rescan || now >= tick) {
      scan();
      tick = now + chrono::seconds(4);
    }
    for (auto it : pending)
      if (watched.count(it.first))
        update(it.first);
    XFlush(display);
    struct pollfd fd{ConnectionNumber(display), POLLIN, 0};
    if (!XPending(display))
      poll(&fd, 1, 2000);
  }
}
