#include "gfx.h"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

uint32_t g_px[SW * SH];

static inline uint32_t mix256(uint32_t d, uint32_t s, uint32_t a) {   // a: 0..256
  const uint32_t rb = ((d & 0xff00ff) * (256 - a) + (s & 0xff00ff) * a) >> 8;
  const uint32_t g = ((d & 0x00ff00) * (256 - a) + (s & 0x00ff00) * a) >> 8;
  return (rb & 0xff00ff) | (g & 0x00ff00);
}
static inline int alpha256(float a) { return a >= 1 ? 256 : a <= 0 ? 0 : int(a * 256); }
static inline int ifl(float v) { return int(std::floor(v)); }

static inline void span(int x0, int x1, int y, uint32_t c, int a) {   // [x0, x1)
  if (y < 0 || y >= SH) return;
  if (x0 < 0) x0 = 0;
  if (x1 > SW) x1 = SW;
  uint32_t* p = g_px + y * SW;
  if (a >= 256) for (int x = x0; x < x1; ++x) p[x] = c;
  else for (int x = x0; x < x1; ++x) p[x] = mix256(p[x], c, uint32_t(a));
}

void Bitmap::disc(float cx, float cy, float rx, float ry, uint32_t c) {
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float dx = (float(x) + 0.5f - cx) / rx, dy = (float(y) + 0.5f - cy) / ry;
      if (dx * dx + dy * dy <= 1) set(x, y, c);
    }
}
void Bitmap::line(int x0, int y0, int x1, int y1, uint32_t c, int thick) {
  const int n = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
  for (int i = 0; i <= n; ++i) rect(x0 + (n ? (x1 - x0) * i / n : 0), y0 + (n ? (y1 - y0) * i / n : 0), thick, 1, c);
}

void fill(uint32_t c) { for (uint32_t& p : g_px) p = c; }
void rect(int x, int y, int w, int h, uint32_t c, float a) {
  const int k = alpha256(a);
  if (k <= 0) return;
  for (int j = std::max(0, y); j < std::min(SH, y + h); ++j) span(x, x + w, j, c, k);
}
void frame(int x, int y, int w, int h, uint32_t c, float a) {
  rect(x, y, w, 1, c, a); rect(x, y + h - 1, w, 1, c, a);
  rect(x, y + 1, 1, h - 2, c, a); rect(x + w - 1, y + 1, 1, h - 2, c, a);
}
void ellipse(float cx, float cy, float rx, float ry, uint32_t c, float a) {
  const int k = alpha256(a);
  if (k <= 0 || rx <= 0.3f || ry <= 0.3f) return;
  const int y0 = std::max(0, ifl(cy - ry)), y1 = std::min(SH - 1, ifl(cy + ry));
  for (int y = y0; y <= y1; ++y) {
    const float d = (float(y) + 0.5f - cy) / ry, q = 1 - d * d;
    if (q <= 0) continue;
    const float hw = rx * std::sqrt(q);
    span(ifl(cx - hw + 0.5f), ifl(cx + hw + 0.5f), y, c, k);
  }
}
void ring(float cx, float cy, float rx, float ry, int size, uint32_t c, float a, float a0, float a1) {
  const int k = alpha256(a);
  if (k <= 0 || rx < 1) return;
  const int n = std::min(400, std::max(8, int((a1 - a0) * std::max(rx, ry) / float(size + 1))));
  for (int i = 0; i < n; ++i) {
    const float t = a0 + (a1 - a0) * float(i) / float(n);
    const int x = ifl(cx + std::cos(t) * rx), y = ifl(cy + std::sin(t) * ry);
    for (int j = 0; j < size; ++j) span(x, x + size, y + j, c, k);
  }
}
void quad(float x, float y, float angle, float u0, float u1, float v0, float v1, uint32_t c, float a) {
  const int k = alpha256(a);
  if (k <= 0) return;
  const float cs = std::cos(angle), sn = std::sin(angle);
  float lo = 1e9f, hi = -1e9f;
  for (float u : {u0, u1}) for (float v : {v0, v1}) { const float yy = u * sn + v * cs; lo = std::min(lo, yy); hi = std::max(hi, yy); }
  const int y0 = std::max(0, ifl(y + lo)), y1 = std::min(SH - 1, ifl(y + hi));
  for (int j = y0; j <= y1; ++j) {
    // u = dx*cs + dy*sn in [u0,u1]; v = -dx*sn + dy*cs in [v0,v1]: solve both for dx.
    const float dy = float(j) + 0.5f - y;
    float l = -1e6f, r = 1e6f;
    auto clip = [&](float m, float b, float p0, float p1) {   // p0 <= m*dx + b <= p1
      if (std::fabs(m) < 1e-4f) { if (b < p0 || b > p1) { l = 1; r = 0; } return; }
      float q0 = (p0 - b) / m, q1 = (p1 - b) / m;
      if (q0 > q1) std::swap(q0, q1);
      l = std::max(l, q0); r = std::min(r, q1);
    };
    clip(cs, dy * sn, u0, u1);
    if (l <= r) clip(-sn, dy * cs, v0, v1);
    if (l > r) continue;
    l = std::max(l, -x - 2); r = std::min(r, float(SW) - x + 2);
    span(ifl(x + l + 0.5f), std::max(ifl(x + r + 0.5f), ifl(x + l + 0.5f) + 1), j, c, k);
  }
}
void blit(const Bitmap& b, int x, int y, float a, bool white) {
  const int k = alpha256(a);
  if (k <= 0) return;
  const int x0 = std::max(0, -x), x1 = std::min(b.w, SW - x);
  for (int j = std::max(0, -y); j < std::min(b.h, SH - y); ++j) {
    const uint32_t* s = &b.px[size_t(j * b.w)];
    uint32_t* d = g_px + (y + j) * SW + x;
    for (int i = x0; i < x1; ++i) {
      if (!(s[i] >> 24)) continue;
      const uint32_t c = white ? 0xffffffu : s[i] & 0xffffff;
      d[i] = k >= 256 ? c : mix256(d[i], c, uint32_t(k));
    }
  }
}
void vgrad_dark() { for (uint32_t& p : g_px) p = (p >> 2) & 0x3f3f3f; }

// ---------------- asset pack ----------------
namespace {
struct Sheet { int rows = 0, frames = 0; const uint32_t* pal = nullptr; const uint32_t* alt = nullptr; const uint32_t* off = nullptr; const uint8_t* base = nullptr; };
struct Species {
  uint32_t off = 0, len = 0, stamp = 0;
  int sheets = 0;
  std::atomic<int> state{0};   // 0 on disk, 1 asked for, 2 in memory, 3 missing or unreadable
  std::vector<uint32_t> data;
  Sheet sheet[8];
};
constexpr int kMaxSpecies = 4000;
constexpr size_t kBudget = 30u << 20;
Species* species[kMaxSpecies];
FILE* pack_file = nullptr;
std::mutex load_mx;
std::condition_variable load_cv, done_cv;
std::deque<int> load_queue;
std::vector<int> resident;
std::vector<uint32_t> font_data[2];
const uint8_t* fonts[2];
uint32_t frame_no = 1;
bool sync_load = false;

bool read_species(Species& s) {
  s.data.resize((s.len + 3) / 4);
  if (std::fseek(pack_file, long(s.off), SEEK_SET) || std::fread(s.data.data(), 1, s.len, pack_file) != s.len) return false;
  const uint8_t* b = reinterpret_cast<const uint8_t*>(s.data.data());
  for (Sheet& q : s.sheet) q = Sheet();
  for (int i = 0; i < s.sheets; ++i) {
    const uint8_t* r = b + i * 8;
    uint32_t off;
    std::memcpy(&off, r + 4, 4);
    if (r[0] >= 8 || off >= s.len) return false;
    Sheet& q = s.sheet[r[0]];
    const uint32_t* w = &s.data[off / 4];
    const uint32_t n = *w++;
    q.rows = r[1]; q.frames = r[2]; q.base = b + off;
    q.pal = w; w += n;
    q.alt = r[3] ? w : q.pal;
    if (r[3]) w += n;
    q.off = w;
  }
  return true;
}
void loader() {
  std::unique_lock<std::mutex> lk(load_mx);
  for (;;) {
    load_cv.wait(lk, [] { return !load_queue.empty(); });
    Species* s = species[load_queue.front()];
    load_queue.pop_front();
    lk.unlock();
    const bool ok = read_species(*s);
    lk.lock();
    s->state = ok ? 2 : 3;
    done_cv.notify_all();
  }
}
Species* find_species(int dex) { return dex > 0 && dex < kMaxSpecies ? species[dex] : nullptr; }
}  // namespace

bool pack_load(const char* path) {
  pack_file = std::fopen(path, "rb");
  uint32_t head[3];
  if (!pack_file || std::fread(head, 4, 3, pack_file) != 3 || std::memcmp(head, "PKS2", 4)) { std::printf("cannot read %s\n", path); return false; }
  for (uint32_t i = 0; i < head[1]; ++i) {
    struct { int16_t dex; uint16_t sheets; uint32_t off, len; } r;
    static_assert(sizeof r == 12, "species record");
    if (std::fread(&r, 12, 1, pack_file) != 1) return false;
    if (r.dex <= 0 || r.dex >= kMaxSpecies) continue;
    Species* s = species[r.dex] = new Species;
    s->off = r.off; s->len = r.len; s->sheets = r.sheets;
  }
  uint32_t f[2][2];
  if (head[2] < 2 || std::fread(f, 4, 4, pack_file) != 4) return false;
  for (int i = 0; i < 2; ++i) {
    font_data[i].resize((f[i][1] + 3) / 4);
    if (std::fseek(pack_file, long(f[i][0]), SEEK_SET) || std::fread(font_data[i].data(), 1, f[i][1], pack_file) != f[i][1]) return false;
    fonts[i] = reinterpret_cast<const uint8_t*>(font_data[i].data());
  }
  std::printf("pack: %u species\n", head[1]);
  std::thread(loader).detach();
  return true;
}

void sprites_set_sync(bool on) { sync_load = on; }
int sprites_loaded() { return int(resident.size()); }

SpriteState sprite_state(int dex) {
  Species* s = find_species(dex);
  if (!s) return SPR_MISSING;
  s->stamp = frame_no;
  int st = s->state;
  if (st == 0) {
    std::unique_lock<std::mutex> lk(load_mx);
    s->state = 1;
    load_queue.push_back(dex);
    resident.push_back(dex);
    load_cv.notify_one();
    st = 1;
  }
  if (st == 1 && sync_load) {
    std::unique_lock<std::mutex> lk(load_mx);
    done_cv.wait(lk, [&] { return s->state >= 2; });
    st = s->state;
  }
  return st == 2 ? SPR_READY : st == 3 ? SPR_MISSING : SPR_LOADING;
}
bool sprite_has(int dex, int anim) {
  const Species* s = find_species(dex);
  return s && s->state == 2 && anim >= 0 && anim < 8 && s->sheet[anim].rows > 0;
}
void sprites_end_frame() {
  size_t total = 0;
  for (int d : resident) total += species[d]->len;
  while (total > kBudget) {
    int best = -1;
    for (size_t i = 0; i < resident.size(); ++i) {
      const Species& s = *species[resident[i]];
      if (s.state != 2 || s.stamp + 60 > frame_no) continue;
      if (best < 0 || s.stamp < species[resident[size_t(best)]]->stamp) best = int(i);
    }
    if (best < 0) break;
    Species& s = *species[resident[size_t(best)]];
    total -= s.len;
    for (Sheet& q : s.sheet) q = Sheet();
    std::vector<uint32_t>().swap(s.data);
    s.state = 0;
    resident.erase(resident.begin() + best);
  }
  ++frame_no;
}

bool sprite(int dex, int anim, int row, int fr, float ax, float ay, float x, float y, float scale, int flash, float alpha, bool shiny) {
  if (!sprite_has(dex, anim)) return false;
  const Sheet& s = species[dex]->sheet[anim];
  const uint32_t* pal = shiny ? s.alt : s.pal;
  row = std::min(std::max(row, 0), s.rows - 1);
  fr = std::min(std::max(fr, 0), s.frames - 1);
  const int k = alpha256(alpha);
  if (k <= 0) return true;
  const uint8_t* p = s.base + s.off[row * s.frames + fr];
  const int fy = *p++, nr = *p++;
  const float bx = std::floor(x - ax * scale + 0.5f), by = std::floor(y - ay * scale + 0.5f);
  auto colour = [&](uint32_t c) -> uint32_t { return flash == 1 ? 0xffffffu : flash == 2 ? mix256(c, 0xffffff, 140) : c; };
  const bool unit = std::fabs(scale - 1) < 0.01f;
  for (int j = 0; j < nr; ++j) {
    const int ns = *p++;
    const int y0 = unit ? int(by) + fy + j : ifl(by + float(fy + j) * scale);
    const int y1 = unit ? y0 + 1 : ifl(by + float(fy + j + 1) * scale);
    for (int q = 0; q < ns; ++q) {
      const int sx = p[0], n = p[1];
      p += 2;
      for (int yy = std::max(0, y0); yy < std::min(SH, y1); ++yy) {
        uint32_t* d = g_px + yy * SW;
        if (unit) {
          const int X = int(bx) + sx;
          for (int i = std::max(0, -X); i < n && X + i < SW; ++i) {
            const uint32_t c = colour(pal[p[i]]);
            d[X + i] = k >= 256 ? c : mix256(d[X + i], c, uint32_t(k));
          }
        } else {
          int xa = ifl(bx + float(sx) * scale);
          for (int i = 0; i < n; ++i) {
            const int xb = ifl(bx + float(sx + i + 1) * scale);
            const uint32_t c = colour(pal[p[i]]);
            for (int xx = std::max(0, xa); xx < std::min(SW, xb); ++xx) d[xx] = k >= 256 ? c : mix256(d[xx], c, uint32_t(k));
            xa = xb;
          }
        }
      }
      p += n;
    }
  }
  return true;
}

// ---------------- text ----------------
static int next_char(const char*& s) {   // UTF-8 -> Latin-1 (what is outside becomes something close)
  const uint8_t c = uint8_t(*s++);
  if (c < 0x80) return c;
  int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1, v = c & (0x3f >> n);
  while (n-- && (uint8_t(*s) & 0xc0) == 0x80) v = v << 6 | (uint8_t(*s++) & 0x3f);
  if (v < 256) return v;
  if (v == 0x2019 || v == 0x2018) return '\'';
  if (v == 0x201c || v == 0x201d) return '"';
  if (v == 0x2013 || v == 0x2014 || v == 0x2212) return '-';
  if (v == 0x2192) return '>';
  if (v == 0x2026) return '.';
  return ' ';
}
static const uint8_t* glyph(int font, int c) { return fonts[font] + 4 + (c < 32 ? 0 : c - 32) * 8; }

int text_h(int font) { return fonts[font][0]; }
int text_w(const char* s, int font) {
  int w = 0;
  while (*s) w += glyph(font, next_char(s))[0];
  return w;
}
static void run(const char* s, int x, int y, uint32_t c, int font, int k) {
  const uint8_t* masks = fonts[font] + 4 + 224 * 8;
  while (*s) {
    const uint8_t* g = glyph(font, next_char(s));
    uint16_t off;
    std::memcpy(&off, g + 6, 2);
    const uint8_t* m = masks + off;
    const int gx = x + int8_t(g[3]), gy = y + int8_t(g[4]);
    for (int j = 0; j < g[2]; ++j)
      for (int i = 0; i < g[1]; ++i)
        if (m[j * g[1] + i]) span(gx + i, gx + i + 1, gy + j, c, k);
    x += g[0];
  }
}
void text(const char* s, int x, int y, uint32_t c, int font, int align, float a, bool shadow) {
  const int k = alpha256(a);
  if (k <= 0 || !s) return;
  if (align) x -= align == 1 ? text_w(s, font) / 2 : text_w(s, font);
  if (shadow) { run(s, x + 1, y + 1, 0x101018, font, k); }
  run(s, x, y, c, font, k);
}
int text_wrap(const char* s, int x, int y, int w, uint32_t c, int max_lines) {
  char line[256] = "";
  int lines = 0;
  while (*s && lines < max_lines) {
    char word[96]; int n = 0;
    while (*s && *s != ' ' && *s != '\n' && n < 95) word[n++] = *s++;
    word[n] = 0;
    char trial[360];
    std::snprintf(trial, sizeof trial, "%s%s%s", line, line[0] ? " " : "", word);
    if (line[0] && (text_w(trial) > w || std::strlen(trial) > 250)) {
      text(line, x, y, c); y += text_h(); ++lines;
      std::snprintf(line, sizeof line, "%s", word);
    } else std::snprintf(line, sizeof line, "%.255s", trial);
    while (*s == ' ' || *s == '\n') ++s;
  }
  if (line[0] && lines < max_lines) { text(line, x, y, c); ++lines; }
  return lines;
}
