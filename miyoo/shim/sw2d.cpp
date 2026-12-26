// sw2d.cpp - software version of the calls in 3ds.h and citro2d.h.
#include <citro2d.h>

#include <time.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <unordered_map>
#include <string>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#undef fopen

// ---------------- system ----------------
FILE* ps_fopen(const char* path, const char* mode) {
  if (!std::strncmp(path, "romfs:/", 7)) return std::fopen((std::string("data/") + (path + 7)).c_str(), mode);
  return std::fopen(path, mode);
}
namespace {
struct Entry { char name[16]; uint32_t off, len; };
FILE* pak = nullptr;
std::mutex pak_mx;
std::map<std::string, Entry> pak_index;
int64_t clock_offset = 0;
int64_t wall_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
}  // namespace
bool asset_open(const char* path) {
  pak = std::fopen(path, "rb");
  uint32_t head[2];
  if (!pak || std::fread(head, 4, 2, pak) != 2 || std::memcmp(head, "PKA1", 4)) { std::printf("cannot read %s\n", path); return false; }
  std::vector<Entry> v(head[1]);
  if (std::fread(v.data(), sizeof(Entry), v.size(), pak) != v.size()) return false;
  for (const Entry& e : v) pak_index[std::string(e.name, strnlen(e.name, sizeof e.name))] = e;
  std::printf("sprites: %u files\n", head[1]);
  return true;
}
bool asset_read(const char* path, uint8_t*& buf, uint32_t& len) {
  const char* n = std::strrchr(path, '/');
  const auto it = pak_index.find(n ? n + 1 : path);
  if (it == pak_index.end()) return false;
  buf = static_cast<uint8_t*>(std::malloc(it->second.len));
  std::lock_guard<std::mutex> lk(pak_mx);
  if (!buf || std::fseek(pak, long(it->second.off), SEEK_SET) || std::fread(buf, 1, it->second.len, pak) != it->second.len) { std::free(buf); buf = nullptr; return false; }
  len = it->second.len;
  return true;
}
u64 osGetTime() { return u64(wall_ms() + clock_offset + 2208988800000LL); }
void os_clock_floor(int64_t t) { if (wall_ms() + clock_offset < t) clock_offset = t - wall_ms() + 1000; }
u64 svcGetSystemTick() {
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  return u64(double(ns) * (double(SYSCLOCK_ARM11) / 1e9));
}

struct ThreadImpl { std::thread t; };
Thread threadCreate(void (*fn)(void*), void* arg, size_t, int, int, bool detached) {
  auto* t = new ThreadImpl{std::thread(fn, arg)};
  if (detached) t->t.detach();
  return t;
}
int threadJoin(Thread t, u64) { if (t->t.joinable()) t->t.join(); return 0; }
void threadFree(Thread t) { delete t; }
void LightLock_Init(LightLock* l) { l->p = new std::mutex; }
void LightLock_Lock(LightLock* l) { static_cast<std::mutex*>(l->p)->lock(); }
void LightLock_Unlock(LightLock* l) { static_cast<std::mutex*>(l->p)->unlock(); }
struct Ev { std::mutex m; std::condition_variable c; bool on = false, sticky = false; };
void LightEvent_Init(LightEvent* e, int kind) { Ev* v = new Ev; v->sticky = kind == RESET_STICKY; e->p = v; }
void LightEvent_Signal(LightEvent* e) { Ev* v = static_cast<Ev*>(e->p); { std::lock_guard<std::mutex> k(v->m); v->on = true; } v->c.notify_all(); }
void LightEvent_Clear(LightEvent* e) { Ev* v = static_cast<Ev*>(e->p); std::lock_guard<std::mutex> k(v->m); v->on = false; }
int LightEvent_WaitTimeout(LightEvent* e, s64 ns) {
  Ev* v = static_cast<Ev*>(e->p);
  std::unique_lock<std::mutex> k(v->m);
  const bool ok = v->c.wait_for(k, std::chrono::nanoseconds(ns), [&] { return v->on; });
  if (ok && !v->sticky) v->on = false;
  return ok ? 0 : 1;
}
void LightEvent_Wait(LightEvent* e) { Ev* v = static_cast<Ev*>(e->p); std::unique_lock<std::mutex> k(v->m); v->c.wait(k, [&] { return v->on; }); if (!v->sticky) v->on = false; }

bool decompress(void* out, size_t size, void*, const void* in, size_t insize) {
  const uint8_t *s = static_cast<const uint8_t*>(in), *e = s + insize;
  uint8_t *d0 = static_cast<uint8_t*>(out), *d = d0, *de = d + size;
  if (insize < 4 || s[0] != 0x11) return false;
  size_t n = s[1] | s[2] << 8 | size_t(s[3]) << 16;
  s += 4;
  if (!n) { if (insize < 8) return false; n = s[0] | s[1] << 8 | s[2] << 16 | size_t(s[3]) << 24; s += 4; }
  if (n < size) de = d + n;
  while (d < de) {
    if (s >= e) return false;
    const int flags = *s++;
    for (int b = 7; b >= 0 && d < de; --b) {
      if (!(flags >> b & 1)) { if (s >= e) return false; *d++ = *s++; continue; }
      if (s + 1 >= e) return false;
      size_t len;
      int c = *s++;
      if (c >> 4 == 0) { len = size_t((c & 15) << 4 | *s >> 4) + 0x11; c = *s++; }
      else if (c >> 4 == 1) { if (s + 2 >= e) return false; len = size_t((c & 15) << 12 | s[0] << 4 | s[1] >> 4) + 0x111; c = s[1]; s += 2; }
      else len = size_t(c >> 4) + 1;
      if (s >= e) return false;
      const size_t back = size_t((c & 15) << 8 | *s++) + 1;
      if (back > size_t(d - d0)) return false;
      for (; len && d < de; --len, ++d) *d = *(d - back);
    }
  }
  return true;
}

// ---------------- textures ----------------
namespace {
const uint8_t MT[8] = {0, 1, 4, 5, 16, 17, 20, 21};
int bytes_per(int fmt) { return fmt == GPU_RGBA8 ? 4 : 2; }
template <class T, class F> void untile(const T* src, T* dst, int w, int h, F conv) {
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) dst[y * w + x] = conv(src[((y >> 3) * (w >> 3) + (x >> 3)) * 64 + (MT[x & 7] | MT[y & 7] << 1)]);
}
}  // namespace
bool C3D_TexInit(C3D_Tex* t, int w, int h, int fmt) {
  t->width = u16(w); t->height = u16(h); t->fmt = fmt; t->lin = nullptr;
  t->size = u32(w * h * bytes_per(fmt));
  t->data = std::calloc(1, t->size);
  return t->data != nullptr;
}
void C3D_TexFlush(C3D_Tex* t) {
  if (!t->data) return;
  if (!t->lin) t->lin = std::malloc(t->size);
  if (!t->lin) return;
  if (t->fmt == GPU_RGBA8) untile(static_cast<uint32_t*>(t->data), static_cast<uint32_t*>(t->lin), t->width, t->height, [](uint32_t v) { return v >> 8 | v << 24; });   // -> ARGB
  else untile(static_cast<uint16_t*>(t->data), static_cast<uint16_t*>(t->lin), t->width, t->height, [](uint16_t v) { return v; });
  if (t->fmt != GPU_RGB565) { std::free(t->data); t->data = nullptr; }   // (written once)
}
void C3D_TexDelete(C3D_Tex* t) { std::free(t->data); std::free(t->lin); t->data = t->lin = nullptr; }
void sw_upload565(C3D_Tex& t, const uint32_t* rgba, int w, int h) {
  if (!t.lin) t.lin = std::malloc(t.size);
  uint16_t* d = static_cast<uint16_t*>(t.lin);
  for (int i = 0; i < w * h; ++i) { const uint32_t c = rgba[i]; d[i] = uint16_t((c & 0xF8) << 8 | (c >> 5 & 0x7E0) | (c >> 19 & 0x1F)); }
}
Tex3DS_Texture Tex3DS_TextureImportStdio(FILE* f, C3D_Tex* t, void*, bool) {
  std::fseek(f, 0, SEEK_END);
  std::vector<uint8_t> b(size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  if (b.size() < 5 || std::fread(b.data(), 1, b.size(), f) != b.size()) return nullptr;
  const size_t off = 5 + size_t(b[0] | b[1] << 8) * 12;
  if (off >= b.size() || !C3D_TexInit(t, 8 << (b[2] & 7), 8 << (b[2] >> 3 & 7), b[3])) return nullptr;
  if (!decompress(t->data, t->size, nullptr, &b[off], b.size() - off)) { C3D_TexDelete(t); return nullptr; }
  C3D_TexFlush(t);
  return t;
}

// ---------------- drawing ----------------
namespace {
Surface S{nullptr, 0, 0};
struct Col { uint32_t rgb; int a; };   // a: 0..256
inline Col col(u32 c) { const int a = int(c >> 24); return {(c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255), a + (a >> 7)}; }
inline uint32_t mixpx(uint32_t d, uint32_t s, int a) {
  const uint32_t rb = d & 0xFF00FF, g = d & 0x00FF00;
  return ((rb + (((s & 0xFF00FF) - rb) * uint32_t(a) >> 8)) & 0xFF00FF) | ((g + (((s & 0x00FF00) - g) * uint32_t(a) >> 8)) & 0x00FF00);
}
inline int px0(float v) { return int(std::ceil(v - 0.5f)); }   // first pixel whose centre is at or after v
inline void span(int y, int x0, int x1, Col c) {
  if (y < 0 || y >= S.h) return;
  x0 = std::max(x0, 0); x1 = std::min(x1, S.w);
  uint32_t* p = S.px + y * S.w;
  const uint32_t rgb = c.rgb;
  const int a = c.a;
  if (a >= 256) for (int x = x0; x < x1; ++x) p[x] = rgb;
  else for (int x = x0; x < x1; ++x) p[x] = mixpx(p[x], rgb, a);
}
bool sane(float v) { return v > -20000 && v < 20000; }

struct Tint { bool on = false; uint32_t rgb = 0; int blend = 0, a = 256; };
Tint tint_of(const C2D_ImageTint* t) {
  Tint r;
  if (!t) return r;
  const Col c = col(t->corners[0].color);
  r.on = true; r.rgb = c.rgb; r.a = c.a; r.blend = int(std::min(1.0f, std::max(0.0f, t->corners[0].blend)) * 256);
  return r;
}
inline uint32_t t5551(uint16_t v) { const uint32_t r = v >> 11, g = v >> 6 & 31, b = v >> 1 & 31; return (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) | (v & 1 ? 0xFF000000u : 0); }
inline uint32_t t4444(uint16_t v) { return uint32_t(v >> 12) * 17 << 16 | uint32_t(v >> 8 & 15) * 17 << 8 | uint32_t(v >> 4 & 15) * 17 | uint32_t(v & 15) * 17 << 24; }
inline uint32_t t565(uint16_t v) { const uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31; return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
inline void put(uint32_t& d, uint32_t s, const Tint& t) {
  int a = int(s >> 24);
  if (!a) return;
  a += a >> 7;
  if (t.on) { if (t.blend) s = mixpx(s & 0xFFFFFF, t.rgb, t.blend); a = a * t.a >> 8; }
  d = a >= 256 ? s & 0xFFFFFF : mixpx(d, s & 0xFFFFFF, a);
}
template <class P, class F> void image_rows(const P* tex, int W, int x0, int x1, int y0, int y1, int32_t u0, int32_t du, int32_t v0, int32_t dv, int H, const Tint& t, F get, bool solid = false) {
  const bool plain = !t.on || (t.a >= 256 && !t.blend);
  // Columns that fall outside the sheet, once for all the rows.
  while (x0 < x1 && unsigned(u0 >> 16) >= unsigned(W)) { ++x0; u0 += du; }
  while (x1 > x0 && unsigned((u0 + (x1 - 1 - x0) * du) >> 16) >= unsigned(W)) --x1;
  if (solid && plain && du == 65536) {   // the ground: straight copy
    const int n = x1 - x0;
    for (int y = y0; y < y1; ++y, v0 += dv) {
      const P* __restrict a = tex + std::min(std::max(v0 >> 16, 0), H - 1) * W + (u0 >> 16);
      uint32_t* __restrict d = S.px + y * S.w + x0;
      for (int k = 0; k < n; ++k) d[k] = get(a[k]) & 0xFFFFFF;
    }
    return;
  }
  for (int y = y0; y < y1; ++y, v0 += dv) {
    const int ty = std::min(std::max(v0 >> 16, 0), H - 1);
    const P* row = tex + ty * W;
    uint32_t* d = S.px + y * S.w;
    int32_t u = u0;
    for (int x = x0; x < x1; ++x, u += du) {
      const uint32_t s = get(row[u >> 16]);
      if (plain && s >> 24 == 255) d[x] = s & 0xFFFFFF;
      else put(d[x], s, t);
    }
  }
}
}  // namespace
void sw_target(const Surface& s) { S = s; }

bool C2D_DrawImageAt(C2D_Image i, float x, float y, float, const C2D_ImageTint* tint, float sx, float sy) {
  x *= S.k; y *= S.k; sx *= S.k; sy *= S.k;
  const Tex3DS_SubTexture& q = *i.subtex;
  const float w = q.width * sx, h = q.height * sy;
  if (!i.tex->lin || w <= 0 || h <= 0 || !sane(x) || !sane(y)) return false;
  const int x0 = std::max(px0(x), 0), x1 = std::min(px0(x + w), S.w), y0 = std::max(px0(y), 0), y1 = std::min(px0(y + h), S.h);
  if (x0 >= x1 || y0 >= y1) return true;
  const int W = i.tex->width, H = i.tex->height;
  // (v = 1 is the first row, as on the console)
  const double ul = double(q.left) * W, ur = double(q.right) * W, vt = (1.0 - q.top) * H, vb = (1.0 - q.bottom) * H;
  const double du = (ur - ul) / w, dv = (vb - vt) / h;
  const int32_t U0 = int32_t((ul + (x0 + 0.5 - x) * du) * 65536), V0 = int32_t((vt + (y0 + 0.5 - y) * dv) * 65536), DU = int32_t(std::lround(du * 65536)), DV = int32_t(std::lround(dv * 65536));
  const Tint t = tint_of(tint);
  if (t.on && t.a <= 0) return true;
  switch (i.tex->fmt) {
    case GPU_RGBA8: image_rows(static_cast<const uint32_t*>(i.tex->lin), W, x0, x1, y0, y1, U0, DU, V0, DV, H, t, [](uint32_t v) { return v; }); break;
    case GPU_RGBA5551: image_rows(static_cast<const uint16_t*>(i.tex->lin), W, x0, x1, y0, y1, U0, DU, V0, DV, H, t, t5551); break;
    case GPU_RGBA4: image_rows(static_cast<const uint16_t*>(i.tex->lin), W, x0, x1, y0, y1, U0, DU, V0, DV, H, t, t4444); break;
    default: image_rows(static_cast<const uint16_t*>(i.tex->lin), W, x0, x1, y0, y1, U0, DU, V0, DV, H, t, t565, true); break;
  }
  return true;
}
bool C2D_DrawImageAtRotated(C2D_Image i, float x, float y, float, float angle, const C2D_ImageTint* tint, float sx, float sy) {
  x *= S.k; y *= S.k; sx *= S.k; sy *= S.k;
  const Tex3DS_SubTexture& q = *i.subtex;
  if (!i.tex->lin || sx == 0 || sy == 0 || !sane(x) || !sane(y)) return false;
  const float ca = std::cos(angle), sa = std::sin(angle), hw = q.width * std::fabs(sx) / 2, hh = q.height * std::fabs(sy) / 2;
  const float ex = std::fabs(ca) * hw + std::fabs(sa) * hh, ey = std::fabs(sa) * hw + std::fabs(ca) * hh;
  const int x0 = std::max(px0(x - ex), 0), x1 = std::min(px0(x + ex) + 1, S.w), y0 = std::max(px0(y - ey), 0), y1 = std::min(px0(y + ey) + 1, S.h);
  const int W = i.tex->width, H = i.tex->height;
  const float ul = q.left * W, uw = (q.right - q.left) * W, vt = (1 - q.top) * H, vh = (q.top - q.bottom) * H;
  const Tint t = tint_of(tint);
  const float kx = 1 / (q.width * sx), ky = 1 / (q.height * sy);
  const int32_t DA = int32_t(ca * kx * 1048576), DB = int32_t(-sa * ky * 1048576);   // (20 bits: 0..1 over the picture)
  const int32_t UL = int32_t(ul * 4096), UW = int32_t(uw + 0.5f), VT = int32_t(vt * 4096), VH = int32_t(vh + (vh > 0 ? 0.5f : -0.5f));
  for (int py = y0; py < y1; ++py) {
    const float dy = py + 0.5f - y, dx = x0 + 0.5f - x;
    int32_t A = int32_t(((dx * ca + dy * sa) * kx + 0.5f) * 1048576), B = int32_t(((dy * ca - dx * sa) * ky + 0.5f) * 1048576);
    for (int px = x0; px < x1; ++px, A += DA, B += DB) {
      if (unsigned(A) >= 1048576u || unsigned(B) >= 1048576u) continue;
      const int tx = (UL + ((A >> 8) * UW)) >> 12, ty = (VT + ((B >> 8) * VH)) >> 12;
      if (unsigned(tx) >= unsigned(W) || unsigned(ty) >= unsigned(H)) continue;
      const size_t k = size_t(ty) * size_t(W) + size_t(tx);
      const uint32_t s = i.tex->fmt == GPU_RGBA8 ? static_cast<const uint32_t*>(i.tex->lin)[k] : i.tex->fmt == GPU_RGBA5551 ? t5551(static_cast<const uint16_t*>(i.tex->lin)[k])
                         : i.tex->fmt == GPU_RGBA4 ? t4444(static_cast<const uint16_t*>(i.tex->lin)[k]) : t565(static_cast<const uint16_t*>(i.tex->lin)[k]);
      put(S.px[py * S.w + px], s, t);
    }
  }
  return true;
}
bool C2D_DrawRectSolid(float x, float y, float, float w, float h, u32 c) {
  x *= S.k; y *= S.k; w *= S.k; h *= S.k;
  const Col k = col(c);
  if (k.a <= 0 || !sane(x) || !sane(y) || !(w > 0) || !(h > 0)) return true;
  const int x0 = px0(x), x1 = px0(std::min(x + w, 20000.0f)), y0 = std::max(px0(y), 0), y1 = std::min(px0(std::min(y + h, 20000.0f)), S.h);
  for (int q = y0; q < y1; ++q) span(q, x0, x1, k);
  return true;
}
static u32 lerp32(u32 a, u32 b, int t) {   // t: 0..256
  u32 r = 0;
  for (int s = 0; s < 32; s += 8) { const int x = int(a >> s & 255), y = int(b >> s & 255); r |= u32(x + ((y - x) * t >> 8)) << s; }
  return r;
}
bool C2D_DrawRectangle(float x, float y, float, float w, float h, u32 tl, u32 tr, u32 bl, u32 br) {
  x *= S.k; y *= S.k; w *= S.k; h *= S.k;
  if (!sane(x) || !sane(y) || !(w > 0) || !(h > 0)) return true;
  const int x0 = std::max(px0(x), 0), x1 = std::min(px0(x + w), S.w), y0 = std::max(px0(y), 0), y1 = std::min(px0(y + h), S.h);
  for (int q = y0; q < y1; ++q) {
    const int v = int((q + 0.5f - y) / h * 256);
    const u32 l = lerp32(tl, bl, v), r = lerp32(tr, br, v);
    if (l == r) { span(q, x0, x1, col(l)); continue; }
    const float t0 = (x0 + 0.5f - x) / w;
    int32_t c[4], k[4];
    for (int i = 0; i < 4; ++i) { const float a = float(l >> (8 * i) & 255), b = float(r >> (8 * i) & 255) - a; c[i] = int32_t((a + b * t0) * 65536); k[i] = int32_t(b / w * 65536); }
    uint32_t* d = S.px + q * S.w;
    const bool same = !((l ^ r) & 0xFFFFFF);   // (only the opacity changes: shadows at the edges)
    const uint32_t rgb = col(l).rgb;
    if (same) for (int p = x0; p < x1; ++p, c[3] += k[3]) { const int a = c[3] >> 16; d[p] = mixpx(d[p], rgb, a + (a >> 7)); }
    else for (int p = x0; p < x1; ++p) {
      const int a = c[3] >> 16;
      d[p] = mixpx(d[p], uint32_t(c[0] >> 16) << 16 | uint32_t(c[1] >> 16) << 8 | uint32_t(c[2] >> 16), a + (a >> 7));
      for (int i = 0; i < 4; ++i) c[i] += k[i];
    }
  }
  return true;
}
bool C2D_DrawEllipseSolid(float x, float y, float, float w, float h, u32 c) {
  x *= S.k; y *= S.k; w *= S.k; h *= S.k;
  const Col k = col(c);
  if (k.a <= 0 || !(w > 0) || !(h > 0) || !sane(x) || !sane(y)) return true;
  const float rx = w / 2, ry = h / 2, cx = x + rx, cy = y + ry;
  const int y0 = std::max(px0(y), 0), y1 = std::min(px0(y + h), S.h);
  for (int q = y0; q < y1; ++q) {
    const float d = (q + 0.5f - cy) / ry, m = 1 - d * d;
    if (m <= 0) continue;
    const float hw = rx * std::sqrt(m);
    span(q, px0(cx - hw), px0(cx + hw), k);
  }
  return true;
}
bool C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2, float) {
  x0 *= S.k; y0 *= S.k; x1 *= S.k; y1 *= S.k; x2 *= S.k; y2 *= S.k;
  if (!sane(x0) || !sane(y0) || !sane(x1) || !sane(y1) || !sane(x2) || !sane(y2)) return true;
  const bool flat = c0 == c1 && c1 == c2;
  const Col k = col(c0);
  if (flat && k.a <= 0) return true;
  const float X[3] = {x0, x1, x2}, Y[3] = {y0, y1, y2};
  const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
  if (area == 0) return true;
  const int ya = std::max(px0(std::min({y0, y1, y2})), 0), yb = std::min(px0(std::max({y0, y1, y2})), S.h);
  for (int q = ya; q < yb; ++q) {
    const float cy = q + 0.5f;
    float l = 1e9f, r = -1e9f;
    for (int e = 0; e < 3; ++e) {
      const int f = (e + 1) % 3;
      if ((Y[e] <= cy) == (Y[f] <= cy)) continue;
      const float x = X[e] + (cy - Y[e]) / (Y[f] - Y[e]) * (X[f] - X[e]);
      l = std::min(l, x); r = std::max(r, x);
    }
    if (l > r) continue;
    const int a = px0(l), b = px0(r);
    if (flat) { span(q, a, b, k); continue; }
    const int pa = std::max(a, 0), pb = std::min(b, S.w);
    if (pa >= pb) continue;
    int32_t ch[4], st[4];
    {
      const float px = pa + 0.5f, w1 = ((px - x0) * (y2 - y0) - (x2 - x0) * (cy - y0)) / area, w2 = ((x1 - x0) * (cy - y0) - (px - x0) * (y1 - y0)) / area, w0 = 1 - w1 - w2;
      const float d1 = (y2 - y0) / area, d2 = -(y1 - y0) / area;
      for (int i = 0; i < 4; ++i) {
        const float a0 = float(c0 >> (8 * i) & 255), a1 = float(c1 >> (8 * i) & 255), a2 = float(c2 >> (8 * i) & 255);
        ch[i] = int32_t((w0 * a0 + w1 * a1 + w2 * a2) * 65536); st[i] = int32_t(((a1 - a0) * d1 + (a2 - a0) * d2) * 65536);
      }
    }
    uint32_t* d = S.px + q * S.w;
    for (int p = pa; p < pb; ++p) {
      u32 c = 0;
      for (int i = 0; i < 4; ++i) { c |= u32(std::min(255, std::max(0, ch[i] >> 16))) << (8 * i); ch[i] += st[i]; }
      const Col m = col(c);
      d[p] = mixpx(d[p], m.rgb, m.a);
    }
  }
  return true;
}
bool C2D_DrawLine(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float th, float) {
  const float dx = x1 - x0, dy = y1 - y0, l = std::hypot(dx, dy);
  if (l <= 0) return true;
  const float nx = -dy / l * th / 2, ny = dx / l * th / 2;
  C2D_DrawTriangle(x0 + nx, y0 + ny, c0, x1 + nx, y1 + ny, c1, x1 - nx, y1 - ny, c1, 0);
  C2D_DrawTriangle(x0 + nx, y0 + ny, c0, x1 - nx, y1 - ny, c1, x0 - nx, y0 - ny, c0, 0);
  return true;
}

// ---------------- text (bcfnt) ----------------
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
struct SwFont {
  // Outlines (font.ttf next to font.bcfnt): same places and sizes as the console's letters, at any resolution.
  std::vector<uint8_t> ttf;
  stbtt_fontinfo info{};
  float em = 0, base = 0;      // cell units per font unit; baseline from the top of the cell
  std::vector<int> outline;    // font.ttf's glyph for each bcfnt glyph (0: use the bitmap)
  struct Ink { int x, y, w, h; std::vector<uint8_t> a; };
  std::unordered_map<uint64_t, Ink> inks;
  TGLP_s tglp{};
  FINF_s finf{};
  int cols = 0, lines = 0, sw = 0, sh = 0, alter = 0;
  std::vector<std::vector<uint8_t>> sheets;   // one byte per pixel, 0..15
  struct W { float left, glyph, chr; };
  std::vector<W> widths;
  std::map<uint32_t, int> cmap;
};
struct SwGlyph { int g; float x; int line, word; };
struct SwTextBuf { std::vector<SwGlyph> v; };

// Fits the outlines to the bitmaps: same capitals (height and baseline) and lines no wider than before.
static void outlines(SwFont& f) {
  const auto h = f.cmap.find('H');
  if (h == f.cmap.end()) return;
  const int per = f.cols * f.lines, g = h->second, in = g % per, gy = in / f.cols * (f.tglp.cellHeight + 1) + 1, gx = in % f.cols * (f.tglp.cellWidth + 1) + 1;
  const uint8_t* p = f.sheets[size_t(g / per)].data();
  int top = -1, bottom = 0;
  for (int y = 0; y < f.tglp.cellHeight; ++y) for (int x = 0; x < int(f.widths[size_t(g)].glyph); ++x) if (p[(gy + y) * f.sw + gx + x] > 7) { if (top < 0) top = y; bottom = y + 1; }
  int x0, y0, x1, y1;
  if (top < 0 || !stbtt_GetCodepointBox(&f.info, 'H', &x0, &y0, &x1, &y1) || y1 <= 0) return;
  f.base = float(bottom);
  f.em = float(bottom - top) / float(y1);
  float was = 0, now = 0;
  for (const char* q = "Choose your partner: the damage of each attack restores a little HP, Lv 25 (3 passive) 1234567890"; *q; ++q) {
    int a, l;
    stbtt_GetCodepointHMetrics(&f.info, *q, &a, &l);
    now += float(a) * f.em; was += f.widths[size_t(f.cmap[uint32_t(*q)])].chr;
  }
  const float fit = std::min(1.12f, was / now);   // (a little bigger if there is room, smaller if there is not)
  f.em *= fit;
  f.outline.assign(f.widths.size(), 0);
  for (const auto& m : f.cmap) {
    const int o = stbtt_FindGlyphIndex(&f.info, int(m.first));
    if (!o || size_t(m.second) >= f.widths.size()) continue;
    int a, l;
    stbtt_GetGlyphHMetrics(&f.info, o, &a, &l);
    f.outline[size_t(m.second)] = o;
    f.widths[size_t(m.second)] = {0, float(a) * f.em, float(a) * f.em};
  }
}
C2D_Font C2D_FontLoad(const char* path) {
  FILE* f = ps_fopen(path, "rb");
  if (!f) return nullptr;
  std::fseek(f, 0, SEEK_END);
  std::vector<uint8_t> b(size_t(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  const bool ok = std::fread(b.data(), 1, b.size(), f) == b.size();
  std::fclose(f);
  if (!ok || b.size() < 0x40 || std::memcmp(b.data(), "CFNT", 4)) return nullptr;
  auto u16at = [&](size_t o) { return o + 2 <= b.size() ? int(b[o] | b[o + 1] << 8) : 0; };
  auto u32at = [&](size_t o) { return uint32_t(u16at(o)) | uint32_t(u16at(o + 2)) << 16; };
  auto* F = new SwFont;
  const size_t fi = size_t(u16at(6)) + 8;   // (offsets point at each block's contents, after its 8-byte header)
  F->finf.lineFeed = b[fi + 1];
  F->alter = u16at(fi + 2);
  const size_t tg = u32at(fi + 8);
  size_t cw = u32at(fi + 12), cm = u32at(fi + 16);
  F->tglp = {b[tg], b[tg + 1], b[tg + 2], b[tg + 3]};
  F->finf.tglp = &F->tglp;
  const uint32_t ssize = u32at(tg + 4);
  const int ns = u16at(tg + 8), fmt = u16at(tg + 10);
  F->cols = u16at(tg + 12); F->lines = u16at(tg + 14); F->sw = u16at(tg + 16); F->sh = u16at(tg + 18);
  const size_t sd = u32at(tg + 20);
  if (fmt != 0xB && fmt != 0xD) { std::printf("font %s: format %d\n", path, fmt); }
  for (int s = 0; s < ns; ++s) {
    std::vector<uint8_t> p(size_t(F->sw * F->sh));
    const size_t base = sd + size_t(s) * ssize;
    for (int y = 0; y < F->sh; ++y)
      for (int x = 0; x < F->sw; ++x) {
        const size_t k = size_t((y >> 3) * (F->sw >> 3) + (x >> 3)) * 64 + size_t(MT[x & 7] | MT[y & 7] << 1);
        const size_t o = base + k / 2;
        if (o < b.size()) p[size_t(y * F->sw + x)] = k & 1 ? b[o] >> 4 : b[o] & 15;
      }
    F->sheets.push_back(std::move(p));
  }
  while (cw) {
    const int a = u16at(cw), z = u16at(cw + 2);
    if (int(F->widths.size()) <= z) F->widths.resize(size_t(z) + 1);
    for (int g = a; g <= z; ++g) { const size_t o = cw + 8 + size_t(g - a) * 3; if (o + 3 <= b.size()) F->widths[size_t(g)] = {float(int8_t(b[o])), float(b[o + 1]), float(b[o + 2])}; }
    cw = u32at(cw + 4);
  }
  while (cm) {
    const int a = u16at(cm), z = u16at(cm + 2), type = u16at(cm + 4);
    if (type == 0) for (int c = a; c <= z; ++c) F->cmap[uint32_t(c)] = u16at(cm + 12) + c - a;
    else if (type == 1) for (int c = a; c <= z; ++c) { const int g = u16at(cm + 12 + size_t(c - a) * 2); if (g != 0xFFFF) F->cmap[uint32_t(c)] = g; }
    else { const int n = u16at(cm + 12); for (int i = 0; i < n; ++i) F->cmap[uint32_t(u16at(cm + 14 + size_t(i) * 4))] = u16at(cm + 16 + size_t(i) * 4); }
    cm = u32at(cm + 8);
  }
  std::string tp = path;
  tp.replace(tp.rfind('.'), std::string::npos, ".ttf");
  if (FILE* t = ps_fopen(tp.c_str(), "rb")) {
    std::fseek(t, 0, SEEK_END);
    F->ttf.resize(size_t(std::ftell(t)));
    std::fseek(t, 0, SEEK_SET);
    const bool got = std::fread(F->ttf.data(), 1, F->ttf.size(), t) == F->ttf.size();
    std::fclose(t);
    if (got && stbtt_InitFont(&F->info, F->ttf.data(), 0)) outlines(*F);
  }
  return F;
}
FINF_s* C2D_FontGetInfo(C2D_Font f) { return &f->finf; }
C2D_TextBuf C2D_TextBufNew(size_t n) { auto* b = new SwTextBuf; b->v.reserve(n); return b; }
void C2D_TextBufClear(C2D_TextBuf b) { b->v.clear(); }
const char* C2D_TextFontParse(C2D_Text* t, C2D_Font f, C2D_TextBuf b, const char* s) {
  if (b->v.size() > 30000) b->v.clear();
  *t = {b, b->v.size(), b->v.size(), 1, 0, 0, f};
  float x = 0;
  int line = 0, word = 0;
  bool in_word = false;
  while (*s) {
    uint32_t c = uint8_t(*s++);
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3Fu >> more;
    for (; more && (uint8_t(*s) & 0xC0) == 0x80; --more) c = c << 6 | (uint8_t(*s++) & 0x3F);
    if (c == '\n') { t->width = std::max(t->width, x); x = 0; ++line; ++word; in_word = false; continue; }
    const auto it = f->cmap.find(c);
    const int g = it != f->cmap.end() ? it->second : f->alter;
    if (c == ' ') { if (in_word) { ++word; in_word = false; } }
    else { in_word = true; b->v.push_back({g, x, line, word}); }
    if (size_t(g) < f->widths.size()) x += f->widths[size_t(g)].chr;
  }
  t->width = std::max(t->width, x);
  t->lines = u32(line + 1);
  t->words = u32(word + 1);
  t->end = b->v.size();
  return s;
}
static float text_scale(const C2D_Text* t) { return 30.0f / t->font->tglp.cellHeight; }
void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h) {
  const float k = text_scale(t);
  if (w) *w = t->width * sx * k;
  if (h) *h = std::ceil(sy * k * t->font->finf.lineFeed) * t->lines;
}
static void ink(SwFont& f, int o, float x, float y, float s, Col c) {   // s: pixels per cell unit
  y = std::floor(y + f.base * s + 0.5f);
  const float fx = std::floor(x);
  const int sub = int((x - fx) * 4);
  const uint64_t key = uint64_t(o) << 32 | uint64_t(uint32_t(s * 256 + 0.5f)) << 2 | uint64_t(sub);
  auto it = f.inks.find(key);
  if (it == f.inks.end()) {
    if (f.inks.size() > 3000) f.inks.clear();
    SwFont::Ink k{};
    int x1 = 0, y1 = 0;
    const float e = f.em * s;
    stbtt_GetGlyphBitmapBoxSubpixel(&f.info, o, e, e, float(sub) / 4, 0, &k.x, &k.y, &x1, &y1);
    k.w = x1 - k.x; k.h = y1 - k.y;
    if (k.w > 0 && k.h > 0) { k.a.resize(size_t(k.w * k.h)); stbtt_MakeGlyphBitmapSubpixel(&f.info, k.a.data(), k.w, k.h, k.w, e, e, float(sub) / 4, 0, o); }
    it = f.inks.emplace(key, std::move(k)).first;
  }
  const SwFont::Ink& k = it->second;
  if (k.a.empty()) return;
  const int X = int(fx) + k.x, Y = int(y) + k.y, x0 = std::max(X, 0), x1 = std::min(X + k.w, S.w), y0 = std::max(Y, 0), y1 = std::min(Y + k.h, S.h);
  for (int q = y0; q < y1; ++q) {
    const uint8_t* a = k.a.data() + (q - Y) * k.w - X;
    uint32_t* d = S.px + q * S.w;
    for (int r = x0; r < x1; ++r) if (a[r]) d[r] = mixpx(d[r], c.rgb, (a[r] + (a[r] >> 7)) * c.a >> 8);
  }
}
static void glyph(SwFont& f, int g, float x, float y, float sx, float sy, Col c) {
  if (size_t(g) >= f.widths.size()) return;
  if (size_t(g) < f.outline.size() && f.outline[size_t(g)]) { if (sane(x) && sane(y)) ink(f, f.outline[size_t(g)], x, y, sy, c); return; }
  const SwFont::W& w = f.widths[size_t(g)];
  const int per = f.cols * f.lines, sh = g / std::max(1, per), in = g % std::max(1, per);
  if (sh >= int(f.sheets.size()) || !w.glyph) return;
  const int gx = (in % f.cols) * (f.tglp.cellWidth + 1) + 1, gy = (in / f.cols) * (f.tglp.cellHeight + 1) + 1;
  x += w.left * sx;
  const int x0 = std::max(px0(x), 0), x1 = std::min(px0(x + w.glyph * sx), S.w), y0 = std::max(px0(y), 0), y1 = std::min(px0(y + f.tglp.cellHeight * sy), S.h);
  if (x0 >= x1 || y0 >= y1) return;
  const uint8_t* p = f.sheets[size_t(sh)].data();
  const float ix = 1 / sx, iy = 1 / sy;
  const int32_t du = int32_t(ix * 65536), u0 = int32_t((x0 + 0.5f - x) * ix * 65536) + (gx << 16);
  int A[16];
  for (int i = 0; i < 16; ++i) A[i] = c.a * i / 15;
  for (int q = y0; q < y1; ++q) {
    const int ty = gy + int((q + 0.5f - y) * iy);
    if (ty >= f.sh) break;
    const uint8_t* row = p + ty * f.sw;
    uint32_t* d = S.px + q * S.w;
    int32_t u = u0;
    for (int r = x0; r < x1; ++r, u += du) {
      const int tx = u >> 16;
      if (tx >= f.sw) break;
      const int a = row[tx];
      if (a) d[r] = mixpx(d[r], c.rgb, A[a]);
    }
  }
}
struct Held { C2D_Text t; u32 flags; float x, y, sx, sy; u32 color; float wrap; };
static std::vector<Held> held;
static bool holding = false;
void sw_hold_text(bool on) { holding = on; if (on) held.clear(); }
void sw_flush_text() {
  holding = false;
  for (const Held& q : held) C2D_DrawText(&q.t, q.flags, q.x, q.y, 0, q.sx, q.sy, q.color, q.wrap);
  held.clear();
}
void C2D_DrawText(const C2D_Text* t, u32 flags, float x, float y, float, float sx, float sy, u32 color, float wrap) {
  if (holding) { held.push_back({*t, flags, x, y, sx, sy, color, wrap}); return; }
  SwFont& f = *t->font;
  const float k0 = text_scale(t), lf = std::ceil(sy * k0 * f.finf.lineFeed) * S.k, k = k0 * S.k, kx = sx * k, ky = sy * k;
  x *= S.k; y *= S.k; wrap *= S.k;
  const Col c = col(color);
  const SwGlyph* v = t->buf->v.data();
  if (!(flags & C2D_WordWrap)) {
    for (size_t i = t->begin; i < t->end; ++i) glyph(f, v[i].g, x + v[i].x * kx, y + float(v[i].line) * lf, kx, ky, c);
    return;
  }
  // Lines: as many whole words as fit.
  auto right = [&](size_t i) { const auto& w = f.widths[size_t(v[i].g)]; return v[i].x + w.left + w.glyph; };
  int out = 0;
  for (size_t i = t->begin; i < t->end;) {
    const float from = v[i].x;
    size_t end = i;
    while (end < t->end && v[end].line == v[i].line) {
      size_t e = end;
      while (e < t->end && v[e].word == v[end].word && v[e].line == v[end].line) ++e;
      if (end > i && (right(e - 1) - from) * kx > wrap) break;
      end = e;
    }
    const float ox = flags & C2D_AlignCenter ? std::floor(x - (right(end - 1) - from) * kx / 2) + 0.25f : x;
    for (size_t j = i; j < end; ++j) glyph(f, v[j].g, ox + (v[j].x - from) * kx, y + float(out) * lf, kx, ky, c);
    ++out;
    i = end;
  }
}
