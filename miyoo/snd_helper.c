/* snd_helper.c - copies 48 kHz stereo 16-bit sound from stdin to /dev/dsp.
 * On the Miyoo /dev/dsp only exists through the system's libpadsp.so, which has
 * to be preloaded into a normal (dynamic) program: this one. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/soundcard.h>
#include <unistd.h>

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  /* libpadsp.so crashes if /dev/dsp is the first file opened: it only looks up the real open() for other files. */
  int first = open("/dev/null", O_WRONLY);
  if (first >= 0) close(first);
  int fd = open("/dev/dsp", O_WRONLY);
  if (fd < 0) { printf("snd: /dev/dsp: %s\n", strerror(errno)); return 1; }
  int frag = (4 << 16) | 11, fmt = AFMT_S16_LE, ch = 2, rate = 48000;
  int a = ioctl(fd, SNDCTL_DSP_SETFRAGMENT, &frag), b = ioctl(fd, SNDCTL_DSP_SETFMT, &fmt);
  int c = ioctl(fd, SNDCTL_DSP_CHANNELS, &ch), d = ioctl(fd, SNDCTL_DSP_SPEED, &rate);
  /* through libpadsp it is a pipe: keep it short so that effects are heard on time */
  int size = fcntl(fd, F_SETPIPE_SZ, 8192);
  printf("snd: open, ioctls %d %d %d %d, format %d, %d channels, %d Hz, pipe %d\n", a, b, c, d, fmt, ch, rate, size);
  setpriority(PRIO_PROCESS, 0, -10);
  static char buf[2048];
  for (;;) {
    ssize_t n = read(0, buf, sizeof buf);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    for (ssize_t at = 0; at < n;) {
      ssize_t w = write(fd, buf + at, (size_t)(n - at));
      if (w < 0 && errno == EINTR) continue;
      if (w < 0 && errno == EAGAIN) { usleep(2000); continue; }
      if (w <= 0) { printf("snd: write: %s\n", strerror(errno)); return 2; }
      at += w;
    }
  }
  close(fd);
  return 0;
}
