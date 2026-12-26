// plat_miyoo.cpp - Miyoo Mini / Mini Plus: writes straight to /dev/fb0 and reads
// /dev/input/event0. No SDL and no vendor libraries.
#include "platform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>

static int fb = -1, in_fd = -1;
static uint8_t* mem = nullptr;
static size_t mem_len = 0;
static fb_fix_screeninfo fix;
static fb_var_screeninfo var, var0;
static int pages = 1, page = 0;
static bool rotate = true;   // the panel is mounted upside down
static uint32_t held_ = 0;

// The kernel's 32-bit input_event (musl's own one may use 64-bit time).
struct KEvent { uint32_t sec, usec; uint16_t type, code; int32_t value; };
static_assert(sizeof(KEvent) == 16, "input_event must be 16 bytes");

bool plat_init() {
  if (const char* r = getenv("PS_ROTATE")) rotate = atoi(r) != 0;
  fb = open("/dev/fb0", O_RDWR);
  if (fb < 0) { perror("/dev/fb0"); return false; }
  if (ioctl(fb, FBIOGET_VSCREENINFO, &var) || ioctl(fb, FBIOGET_FSCREENINFO, &fix)) { perror("fb info"); return false; }
  var0 = var;
  printf("fb: %ux%u virtual %ux%u bpp %u stride %u len %u  R%u G%u B%u A%u/%u\n", var.xres, var.yres, var.xres_virtual,
         var.yres_virtual, var.bits_per_pixel, fix.line_length, fix.smem_len, var.red.offset, var.green.offset,
         var.blue.offset, var.transp.offset, var.transp.length);
  if (var.bits_per_pixel != 32) { printf("unsupported framebuffer depth\n"); return false; }
  mem_len = fix.smem_len;
  mem = static_cast<uint8_t*>(mmap(nullptr, mem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0));
  if (mem == MAP_FAILED) { perror("mmap fb"); mem = nullptr; return false; }
  const size_t one = size_t(fix.line_length) * var.yres;
  pages = var.yres_virtual >= var.yres * 2 && mem_len >= one * 2 ? 2 : 1;
  printf("pages: %d rotate: %d\n", pages, rotate);
  in_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
  if (in_fd < 0) perror("/dev/input/event0");
  fflush(stdout);
  return true;
}

void plat_quit() {
  if (mem) {
    for (int p = 0; p < pages; ++p) memset(mem + size_t(p) * fix.line_length * var.yres, 0, size_t(fix.line_length) * var.yres);
    munmap(mem, mem_len);
  }
  if (fb >= 0) { ioctl(fb, FBIOPAN_DISPLAY, &var0); close(fb); }
  if (in_fd >= 0) close(in_fd);
}

static uint32_t map_key(int c) {
  switch (c) {
    case 103: return B_UP;
    case 108: return B_DOWN;
    case 105: return B_LEFT;
    case 106: return B_RIGHT;
    case 57: return B_A;       // space
    case 29: return B_B;       // left ctrl
    case 42: return B_X;       // left shift
    case 56: return B_Y;       // left alt
    case 18: return B_L;       // L1
    case 20: return B_R;       // R1
    case 15: case 14: return B_VIEW;   // L2 / R2
    case 28: return B_START;   // enter
    case 97: return B_SELECT;  // right ctrl
    case 1: return B_MENU;     // esc
    default: return 0;
  }
}

static volatile sig_atomic_t asked_to_end = 0;   // (the console is switching off: save and leave)
bool plat_poll(uint32_t& held) {
  static bool set = false;
  if (!set) { set = true; for (int k : {SIGTERM, SIGINT, SIGHUP}) signal(k, [](int) { asked_to_end = 1; }); }
  if (asked_to_end) return false;
  KEvent e;
  while (in_fd >= 0 && read(in_fd, &e, sizeof e) == ssize_t(sizeof e)) {
    if (e.type != 1) continue;
    const uint32_t b = map_key(e.code);
    if (e.value) held_ |= b; else held_ &= ~b;
  }
  held = held_;
  return true;
}

static void flip(int back) {
  if (pages < 2) return;
  var.yoffset = uint32_t(back) * var.yres;
  if (ioctl(fb, FBIOPAN_DISPLAY, &var) == 0) page = back;
  else { perror("pan"); pages = 1; page = 0; }
}
void plat_present(const uint32_t* px) {
  const int w = int(var.xres), h = int(var.yres), stride = int(fix.line_length);
  const int back = pages > 1 ? 1 - page : 0;
  uint8_t* base = mem + size_t(back) * size_t(stride) * size_t(h);
  const int ox = (w - SW * 2) / 2, oy = (h - SH * 2) / 2;   // (bigger panels: centred)
  if (ox < 0 || oy < 0) return;
  static uint32_t line[SW * 2];
  for (int y = 0; y < SH; ++y) {
    const uint32_t* s = px + (rotate ? SH - 1 - y : y) * SW;
    if (rotate) for (int x = 0; x < SW; ++x) { const uint32_t c = s[SW - 1 - x] | 0xff000000u; line[x * 2] = c; line[x * 2 + 1] = c; }
    else for (int x = 0; x < SW; ++x) { const uint32_t c = s[x] | 0xff000000u; line[x * 2] = c; line[x * 2 + 1] = c; }
    uint8_t* d = base + (oy + y * 2) * stride + ox * 4;
    memcpy(d, line, sizeof line);
    memcpy(d + stride, line, sizeof line);
  }
  flip(back);
}
void plat_present_full(const uint32_t* px) {
  const int w = int(var.xres), h = int(var.yres), stride = int(fix.line_length);
  const int back = pages > 1 ? 1 - page : 0;
  uint8_t* base = mem + size_t(back) * size_t(stride) * size_t(h);
  const int W = SW * 2, H = SH * 2, ox = (w - W) / 2, oy = (h - H) / 2;
  if (ox < 0 || oy < 0) return;
  static uint32_t line[SW * 2];
  for (int y = 0; y < H; ++y) {
    const uint32_t* s = px + (rotate ? H - 1 - y : y) * W;
    for (int x = 0; x < W; ++x) line[x] = s[rotate ? W - 1 - x : x] | 0xff000000u;
    memcpy(base + (oy + y) * stride + ox * 4, line, sizeof line);
  }
  flip(back);
}

double plat_time() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return double(t.tv_sec) + double(t.tv_nsec) * 1e-9;
}
void plat_sleep(double s) { if (s > 0) usleep(useconds_t(s * 1e6)); }
void plat_mkdir(const char* path) { mkdir(path, 0777); }
void plat_flush_disk() { sync(); }

// Sound goes through ./snd_helper (see there why).
static int snd_fd = -1;
static pid_t snd_pid = -1;
bool plat_audio_open() {
  if (access("./snd_helper", F_OK)) return false;
  signal(SIGPIPE, SIG_IGN);
  int p[2];
  if (pipe(p)) return false;
  fcntl(p[1], F_SETFD, FD_CLOEXEC);
  fcntl(p[1], F_SETPIPE_SZ, 8192);
  fflush(stdout);
  snd_pid = fork();
  if (snd_pid < 0) { close(p[0]); close(p[1]); return false; }
  if (!snd_pid) {
    dup2(p[0], 0);
    if (p[0] != 0) close(p[0]);
    signal(SIGPIPE, SIG_DFL);
    unsetenv("LD_PRELOAD");
    for (const char* l : {"/mnt/SDCARD/miyoo/lib/libpadsp.so", "/customer/lib/libpadsp.so"})
      if (!access(l, R_OK)) { setenv("LD_PRELOAD", l, 1); break; }
    setenv("LD_LIBRARY_PATH", "/mnt/SDCARD/miyoo/lib:/config/lib:/customer/lib:/lib", 1);
    execl("./snd_helper", "snd_helper", (char*)nullptr);
    perror("snd_helper");
    _exit(127);
  }
  close(p[0]);
  snd_fd = p[1];
  return true;
}
bool plat_audio_write(const int16_t* s, int frames) {
  const char* b = reinterpret_cast<const char*>(s);
  size_t n = size_t(frames) * 4;
  while (n) {
    const ssize_t w = write(snd_fd, b, n);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return false;
    b += w; n -= size_t(w);
  }
  return true;
}
void plat_audio_close() {
  if (snd_fd < 0) return;
  close(snd_fd);
  snd_fd = -1;
  for (int i = 0; i < 100; ++i) {   // it ends by itself; never hang on the way out
    int st = 0;
    const pid_t w = waitpid(snd_pid, &st, WNOHANG);
    if (w == snd_pid) { if (WIFSIGNALED(st)) printf("snd_helper: killed by signal %d\n", WTERMSIG(st)); else printf("snd_helper: ended with code %d\n", WEXITSTATUS(st)); }
    if (w != 0) return;
    usleep(5000);
  }
  kill(snd_pid, SIGKILL);
  waitpid(snd_pid, nullptr, 0);
}
