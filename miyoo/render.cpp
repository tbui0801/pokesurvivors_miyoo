// render.cpp - draws the world. Follows the layout of the 3DS port's
// render.cpp (juanluismm521, PolyForm Noncommercial) with a software rasteriser
// and scenery/effects painted by code.
#include "render.h"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "core/game.h"
#include "core/i18n.h"
#include "core/mega.h"
#include "core/orbs.h"
#include "core/power.h"
#include "core/tiles_paint.h"
#include "gfx.h"

using namespace ps;

RenderStats g_rs;

static uint32_t shade(uint32_t c, float k) {
  auto f = [&](int s) { return uint32_t(std::min(255.0f, float((c >> s) & 255) * k)) << s; };
  return f(16) | f(8) | f(0);
}

// ---------------- ground: painted chunks ----------------
namespace {
struct GroundChunk {
  bool used = false;
  int32_t cx = 0, cy = 0;
  int biome = 0;
  std::atomic<bool> ready{false};
  uint32_t stamp = 0;
  ChunkPainter painter;
  std::vector<uint32_t> px;
};
constexpr int kGround = 18;   // 256 KB each
GroundChunk ground[kGround];
uint32_t ground_stamp = 0, ground_tgen = 0;
int32_t ground_seed = 0;

GroundChunk* ground_find(int32_t cx, int32_t cy, int biome) {
  for (GroundChunk& g : ground) if (g.used && g.cx == cx && g.cy == cy && g.biome == biome) return &g;
  return nullptr;
}
// Chunks are painted on a second core, one at a time. The worker only touches the
// chunk it was given (begin() copies the terrain; painting uses stateless noise).
std::mutex paint_mx;
std::condition_variable paint_cv;
GroundChunk* paint_job = nullptr;

void paint_now(GroundChunk& g) {
  g.painter.paint_rows(0, 16, g.px.data());
  for (uint32_t& c : g.px) c = (c & 0xff) << 16 | (c & 0xff00) | ((c >> 16) & 0xff);   // RGBA bytes -> 0x00RRGGBB
}
void paint_worker() {
  std::unique_lock<std::mutex> lk(paint_mx);
  for (;;) {
    paint_cv.wait(lk, [] { return paint_job != nullptr; });
    GroundChunk* g = paint_job;
    lk.unlock();
    paint_now(*g);
    lk.lock();
    g->ready = true;
    paint_job = nullptr;
    paint_cv.notify_all();
  }
}
void paint_wait() { std::unique_lock<std::mutex> lk(paint_mx); paint_cv.wait(lk, [] { return paint_job == nullptr; }); }
bool paint_idle() { std::lock_guard<std::mutex> lk(paint_mx); return paint_job == nullptr; }

// Starts painting a chunk that is not cached yet (the worker must be idle).
void ground_start(World& w, int32_t cx, int32_t cy, int biome) {
  GroundChunk* g = &ground[0];
  for (GroundChunk& q : ground) { if (!q.used) { g = &q; break; } if (q.stamp < g->stamp) g = &q; }
  if (g->px.empty()) g->px.resize(size_t(kChunkPx) * kChunkPx);
  g->used = true; g->ready = false; g->cx = cx; g->cy = cy; g->biome = biome; g->stamp = ++ground_stamp;
  g->painter.begin(w, cx, cy, biome);
  { std::lock_guard<std::mutex> lk(paint_mx); paint_job = g; }
  paint_cv.notify_all();
}
void ground_blit(const GroundChunk& g, int x, int y) {
  const int x0 = std::max(0, -x), x1 = std::min(kChunkPx, SW - x);
  if (x1 <= x0) return;
  for (int j = std::max(0, -y); j < std::min(kChunkPx, SH - y); ++j)
    std::memcpy(g_px + (y + j) * SW + x + x0, &g.px[size_t(j * kChunkPx + x0)], size_t(x1 - x0) * 4);
}

void draw_ground(World& w, float l, float t) {
  if (ground_tgen != w.terrain_gen() || ground_seed != w.seed()) {
    paint_wait();
    for (GroundChunk& g : ground) { g.used = false; g.ready = false; g.stamp = 0; }
    ground_tgen = w.terrain_gen(); ground_seed = w.seed();
  }
  const int bi = w.biome();
  const int32_t c0x = ifloor(l / kCW), c1x = ifloor((l + SW * 2) / kCW), c0y = ifloor(t / kCW), c1y = ifloor((t + SH * 2) / kCW);
  for (int32_t cy = c0y; cy <= c1y; ++cy)
    for (int32_t cx = c0x; cx <= c1x; ++cx) {
      const int x = int(std::floor((float(cx) * kCW - l) * 0.5f + 0.5f)), y = int(std::floor((float(cy) * kCW - t) * 0.5f + 0.5f));
      GroundChunk* g = ground_find(cx, cy, bi);
      if (!g || !g->ready) {
        GroundChunk* old = w.fade_from() != bi ? ground_find(cx, cy, w.fade_from()) : nullptr;
        if (old && old->ready) {   // new biome: keep showing the old ground while it is painted
          old->stamp = ++ground_stamp;
          if (!g && paint_idle()) ground_start(w, cx, cy, bi);
          ground_blit(*old, x, y);
          continue;
        }
        if (!g) { paint_wait(); ground_start(w, cx, cy, bi); g = ground_find(cx, cy, bi); }
        paint_wait();
        g_rs.late_chunks++;
      }
      g->stamp = ++ground_stamp;
      ground_blit(*g, x, y);
    }
  // Paint the nearest missing neighbour ahead of time.
  if (!paint_idle()) return;
  const float mx = l + SW, my = t + SH;
  float bd = 1e30f;
  int32_t bx = 0, by = 0;
  for (int32_t cy = ifloor((my - 700) / kCW); cy <= ifloor((my + 700) / kCW); ++cy)
    for (int32_t cx = ifloor((mx - 700) / kCW); cx <= ifloor((mx + 700) / kCW); ++cx) {
      if (GroundChunk* g = ground_find(cx, cy, bi)) { g->stamp = ++ground_stamp; continue; }
      const float d = dist2((float(cx) + 0.5f) * kCW, (float(cy) + 0.5f) * kCW, mx, my);
      if (d < bd) { bd = d; bx = cx; by = cy; }
    }
  if (bd < 1e29f) ground_start(w, bx, by, bi);
}
}  // namespace

// ---------------- scenery ----------------
namespace {
Bitmap props[32][PR_COUNT][8];   // biome, type, variant
bool props_done[32];

uint32_t lum(uint32_t c) { return ((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255); }

void make_props(int bi) {
  if (bi < 0 || bi >= 32 || bi >= kBiomeCount || props_done[bi]) return;
  props_done[bi] = true;
  const Biome& B = kBiomes[bi];
  uint32_t leaf[4];
  std::memcpy(leaf, B.leaf, sizeof leaf);
  std::sort(leaf, leaf + 4, [](uint32_t a, uint32_t b) { return lum(a) < lum(b); });
  const uint32_t ink = shade(leaf[0], 0.45f);
  {   // tree / crystal / dead tree
    Bitmap& b = props[bi][PR_TREE][0];
    b.make(32, 38);
    if (B.prop == PA_CRYSTAL) {
      auto shard = [&](int cx, int base, int hw, int h, bool lean) {
        for (int y = 0; y < h; ++y) {
          const float k = y < h / 3 ? float(y) / float(h / 3) : 1.0f;
          const int w = std::max(1, int(float(hw) * k)), X = cx + (lean ? (h - y) / 5 : 0);
          for (int x = -w; x <= w; ++x)
            b.set(X + x, base - h + y, x == -w || x == w || y == h - 1 ? ink : x < -w / 3 ? leaf[3] : x < w / 3 ? leaf[2] : x < w * 2 / 3 ? leaf[1] : leaf[0]);
        }
      };
      shard(8, 37, 4, 18, false); shard(22, 37, 4, 21, true); shard(15, 38, 6, 33, false);
    } else if (B.prop == PA_DEAD) {
      const uint32_t d = B.trunk[0], m = B.trunk[1], o = shade(d, 0.5f);
      b.rect(13, 12, 7, 26, o); b.rect(14, 12, 5, 26, d); b.rect(14, 12, 2, 26, m);
      b.line(15, 20, 4, 9, o, 4); b.line(16, 20, 5, 9, d, 2);
      b.line(17, 16, 27, 4, o, 4); b.line(17, 16, 27, 5, d, 2);
      b.line(15, 12, 12, 1, o, 4); b.line(16, 12, 13, 2, m, 2);
    } else {
      b.rect(12, 26, 8, 12, shade(B.trunk[0], 0.5f)); b.rect(13, 26, 6, 11, B.trunk[0]); b.rect(14, 26, 2, 11, B.trunk[1]);
      b.disc(16, 15, 15.5f, 15, ink);
      b.disc(16, 15, 14.5f, 14, leaf[0]); b.disc(15, 13, 12.5f, 11.5f, leaf[1]);
      b.disc(13, 10, 9, 8, leaf[2]); b.disc(11, 7.5f, 5, 4, leaf[3]);
      for (int i = 0; i < 26; ++i) {
        const int x = 4 + int(hash(i, bi, 1) * 24), y = 4 + int(hash(i, bi, 2) * 22);
        const float dx = (float(x) - 16) / 13, dy = (float(y) - 15) / 12;
        if (dx * dx + dy * dy < 1) { b.set(x, y, leaf[i % 3]); b.set(x + 1, y, leaf[i % 3]); }
      }
    }
  }
  for (int v = 0; v < 2; ++v) {   // rock (whole / cracked)
    Bitmap& b = props[bi][PR_ROCK][v];
    b.make(20, 16);
    b.disc(10, 9, 9.8f, 7, shade(B.rock[0], 0.5f)); b.disc(10, 9, 8.8f, 6, B.rock[0]);
    b.disc(9, 7.5f, 7, 4.5f, B.rock[1]); b.disc(7.5f, 6, 3.5f, 2, B.rock[2]);
    if (v) { b.line(10, 3, 8, 8, shade(B.rock[0], 0.4f)); b.line(8, 8, 12, 14, shade(B.rock[0], 0.4f)); }
  }
  auto chest = [&](Bitmap& b, int w, int h, uint32_t wood, uint32_t trim) {
    b.make(w, h);
    b.rect(0, 1, w, h - 1, 0x2a1a10); b.rect(1, 0, w - 2, h, 0x2a1a10);
    b.rect(1, 1, w - 2, h - 2, wood); b.rect(1, 1, w - 2, 2, shade(wood, 1.4f));
    b.rect(1, h / 2 - 1, w - 2, 1, 0x2a1a10);
    b.rect(3, 1, 2, h - 2, trim); b.rect(w - 5, 1, 2, h - 2, trim);
    b.rect(w / 2 - 1, h / 2 - 2, 3, 4, 0xfff0a0);
  };
  chest(props[bi][PR_CHEST][0], 16, 13, 0x9a5a2a, 0xd8a040);
  chest(props[bi][PR_BIGCHEST][0], 24, 19, 0x7a3fa0, 0xffd23f);
  for (int v = 0; v < 2; ++v) {   // tall grass
    Bitmap& b = props[bi][PR_GRASS][v];
    b.make(16, 11);
    for (int i = 0; i < 7; ++i) {
      const int x = 1 + i * 2, h = 6 + (i * 5) % 5, lean = (i % 3 - 1) + (v ? 1 : 0);
      b.line(x, 10, x + lean, 10 - h, B.grass[0], 2); b.line(x, 10, x + lean, 11 - h, B.grass[1 + i % 2], 1);
    }
  }
  static const uint32_t AC[4] = {0xff5f6d, 0x5fd4ff, 0xff8ad8, 0xffd23f};
  for (int v = 0; v < 8; ++v) {   // altar: kind * 2 + used
    Bitmap& b = props[bi][PR_ALTAR][v];
    b.make(18, 26);
    b.rect(1, 21, 16, 5, 0x30303c); b.rect(2, 21, 14, 4, 0x9a9aa8);
    b.rect(4, 12, 10, 10, 0x30303c); b.rect(5, 12, 8, 9, 0x7c7c8c); b.rect(5, 12, 3, 9, 0xb4b4c4);
    b.disc(9, 7, 5.5f, 5.5f, 0x30303c); b.disc(9, 7, 4.5f, 4.5f, v & 1 ? 0x55555f : AC[v / 2]);
    if (!(v & 1)) b.disc(7.5f, 5.5f, 1.6f, 1.6f, 0xffffff);
  }
  for (int v = 0; v < 2; ++v) {   // healing spring
    Bitmap& b = props[bi][PR_SPRING][v];
    b.make(30, 20);
    b.disc(15, 12, 15, 8, 0x3c4450); b.disc(15, 11.5f, 14, 7, 0xa8b4c0); b.disc(15, 11, 11, 5, v ? 0x566470 : 0x4fc8ff);
    if (!v) { b.disc(12, 10, 5, 1.8f, 0xc8f4ff); b.set(20, 12, 0xffffff); b.set(17, 9, 0xffffff); }
  }
  for (int v = 0; v < 4; ++v) {   // trap plate
    Bitmap& b = props[bi][PR_TRAP][v];
    static const uint32_t TC[4] = {0xe05050, 0x50a0e0, 0xb060d0, 0xe0c040};
    b.make(16, 11);
    b.disc(8, 5.5f, 8, 5.5f, 0x303038); b.disc(8, 5.5f, 7, 4.5f, 0x8c8c98); b.disc(8, 5.5f, 4, 2.4f, TC[v]);
  }
}

void draw_prop(const Prop& p, World& w, float x, float y, float now) {
  int bi = w.biome() < 32 ? w.biome() : 0;
  if (p.type == PR_PUMPKIN) return;
  make_props(bi);
  int v = 0;
  switch (p.type) {
    case PR_GRASS: v = std::sin(now * 2.4f + p.wiggle) > 0.55f; break;
    case PR_ROCK: v = p.hp < p.max_hp * 0.5f; break;
    case PR_ALTAR: v = (p.kind & 3) * 2 + (p.used ? 1 : 0); break;
    case PR_SPRING: v = p.charge < 0.15f; break;
    case PR_TRAP: v = p.kind & 3; break;
    default: break;
  }
  const Bitmap& b = props[bi][p.type][v];
  const int X = int(std::floor(x)) - b.w / 2;
  if (p.flat) { blit(b, X, int(std::floor(y)) - 4 - b.h / 2); return; }
  if (p.type != PR_GRASS) ellipse(x, y, p.r * 0.55f, p.r * 0.19f, 0, 0.3f);
  if (p.type == PR_BIGCHEST && p.open > 0) ring(x, y - float(b.h) / 2, 15, 15, 2, 0xffd23f, 1, -kPi / 2, -kPi / 2 + kTau * std::fmin(1.0f, p.open / 3.5f));
  const int Y = int(std::floor(y)) - b.h + (p.type == PR_GRASS ? 2 : 1);
  blit(b, X, Y);
  if (p.flash > 0) blit(b, X, Y, 0.6f, true);
}
}  // namespace

// ---------------- attack shapes: small level maps, coloured by type ----------------
namespace {
struct ShapeMap { int w = 0, h = 0, n = 0; uint8_t lv[3][31 * 31]; };
ShapeMap shapes[SH_COUNT];

int level_of(int s, float u, float v, int f) {   // 0 = empty, 1 outline .. 5 highlight; +u is forward
  const float r = std::hypot(u, v), th = std::atan2(v, u);
  const float wob = f ? 0.12f * float(f) : 0;
  float d;
  switch (s) {
    case SH_FIRE: case SH_DROP: case SH_COMET: case SH_ARROW: case SH_FIST: {
      const float head = 0.3f;   // round head and a pointed tail
      if (u > head) d = 1 - std::hypot((u - head) / (1 - head), v);
      else d = 1 - std::fabs(v + (s == SH_FIRE ? wob * std::sin(u * 7) : 0)) / std::max(0.01f, (u + 1) / (1 + head));
      break;
    }
    case SH_LEAF: case SH_FEATHER: case SH_SEED: case SH_NEEDLE: case SH_SHARD: case SH_STREAK: case SH_PRISM:
      d = 1 - std::fabs(v) / std::max(0.01f, 1 - (s == SH_SHARD || s == SH_PRISM ? std::fabs(u) : u * u));
      if (s == SH_LEAF && std::fabs(v) < 0.12f) return 2;
      break;
    case SH_BOLT: {
      const float t = std::fabs(std::fmod(u * 1.5f + 3 + (f ? 0.5f : 0), 1.0f) - 0.5f) * 2;
      d = 1 - std::fabs(v - (t * 1.3f - 0.65f)) / 0.45f;
      break;
    }
    case SH_BUBBLE: case SH_RING: case SH_WEB: case SH_PSIWAVE:
      if (s == SH_WEB && std::fabs(std::sin(th * 4)) < 0.25f && r < 0.9f) return 4;
      if (s == SH_BUBBLE && std::hypot(u + 0.35f, v + 0.35f) < 0.22f) return 5;
      d = 1 - std::fabs(r - 0.75f) / 0.27f;
      break;
    case SH_STAR: case SH_SNOWFLAKE: case SH_IMPACT: case SH_ZROLL:
      d = 1 - r / (0.45f + 0.55f * std::pow(std::fabs(std::cos(th * (s == SH_STAR ? 2.5f : s == SH_SNOWFLAKE ? 3.0f : 4.0f))), 2.0f));
      break;
    case SH_CRESCENT: case SH_WIND: case SH_CLAW: {
      const float in = std::hypot(u + 0.55f, v) - 0.85f;
      d = std::min(1 - r, in * 1.6f);
      break;
    }
    case SH_JAWS: d = r > 1 ? -1 : (std::fabs(v) - 0.3f - 0.2f * std::fabs(std::sin(u * 9))) * 2; break;
    case SH_SPIRAL: d = r > 1 ? -1 : 0.35f + 0.6f * std::sin(th + r * 8 + float(f) * 2); break;
    case SH_ROCK: case SH_BOULDER: d = 1 - r / (0.86f + 0.12f * std::sin(th * 5 + float(f) * 2)); break;
    case SH_HEART: { const float y = -v + 0.15f, q = u * u + y * y - 0.45f; d = -(q * q * q - u * u * y * y * y) * 9; break; }
    default: d = 1 - r / (0.94f + wob * 0.3f); break;
  }
  if (d <= 0) return 0;
  return d < 0.2f ? 1 : d < 0.42f ? 2 : d < 0.66f ? 3 : d < 0.86f ? 4 : 5;
}

void draw_shape(int s, int pal, int f, float x, float y, float angle, float scale, float alpha) {
  if (s < 0 || s >= SH_COUNT || alpha <= 0) return;
  const ShapeMap& m = shapes[s];
  const uint32_t* P = pal_colors(pal);
  f = ((f % m.n) + m.n) % m.n;
  const float c = std::cos(angle) / scale, sn = std::sin(angle) / scale;
  const bool turned = std::fabs(angle) > 0.01f;
  const float hw = float(m.w) * 0.5f, hh = float(m.h) * 0.5f;
  const int R = int((turned ? std::hypot(hw, hh) : std::max(hw, hh)) * scale) + 1;
  const int X = int(std::floor(x)), Y = int(std::floor(y));
  for (int j = std::max(-R, -Y); j <= R && Y + j < SH; ++j)
    for (int i = std::max(-R, -X); i <= R && X + i < SW; ++i) {
      const int u = int(std::floor(float(i) * c + float(j) * sn + hw)), v = int(std::floor(float(j) * c - float(i) * sn + hh));
      if (u < 0 || v < 0 || u >= m.w || v >= m.h) continue;
      const int l = m.lv[f][v * m.w + u];
      if (!l) continue;
      if (alpha >= 1) g_px[(Y + j) * SW + X + i] = P[l - 1];
      else rect(X + i, Y + j, 1, 1, P[l - 1], alpha);
    }
}
float fade_step(float k) { return k > 0.66f ? 1 : k > 0.33f ? 0.66f : 0.33f; }

void bar(float x, float y, int w, int h, float k, uint32_t c) {
  const int X = int(x), Y = int(y);
  rect(X - 1, Y - 1, w + 2, h + 2, 0, 0.6f);
  rect(X, Y, int(float(w) * clamp(k, 0.0f, 1.0f) + 0.5f), h, c);
}
}  // namespace

void render_init() {
  std::thread(paint_worker).detach();
  for (int s = 0; s < SH_COUNT; ++s) {
    ShapeMap& m = shapes[s];
    m.w = std::min<int>(31, kShapeInfo[s].w); m.h = std::min<int>(31, kShapeInfo[s].h);
    m.n = std::max(1, std::min<int>(3, kShapeInfo[s].frames));
    for (int f = 0; f < m.n; ++f)
      for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x)
          m.lv[f][y * m.w + x] = uint8_t(level_of(s, (float(x) + 0.5f) / float(m.w) * 2 - 1, (float(y) + 0.5f) / float(m.h) * 2 - 1, f));
  }
}

void draw_anim(const Animator& a, float x, float y, int flash, float alpha, int fallback, float scale) {
  int dex = a.dex, cur = a.cur;
  SpriteState st = sprite_state(dex);
  if (st == SPR_MISSING && fallback && fallback != dex) { dex = fallback; st = sprite_state(dex); }
  if (st == SPR_LOADING) return;   // (a few frames at most)
  if (st == SPR_READY) {
    if (!sprite_has(dex, cur) && (cur == A_SHOOT || cur == A_CHARGE)) cur = A_ATTACK;
    if (!sprite_has(dex, cur)) cur = A_IDLE;
    if (!sprite_has(dex, cur)) cur = A_WALK;
    const AnimMeta* m = anim_meta(dex, cur, false);
    if (m && sprite(dex, cur, a.dir, a.frame, m->ax, m->ay, x, y, a.scale * scale, flash, alpha, a.shiny)) return;
  }
  ellipse(x, y - 8, 7, 7, 0x6b7a94, alpha);
}

// ---------------- the frame ----------------
namespace {
enum DKind : int8_t { D_PROP, D_ENEMY, D_PLAYER, D_LOST, D_RIFT, D_ARCEUS };
struct DItem { float y; int8_t kind; int16_t i; const void* p; };
DItem items[1500];
}  // namespace

void render_world(Game& g) {
  const Camera& cam = g.camera;
  // Whole pixels, so that ground and sprites never slide against each other.
  const float L = std::floor((cam.left() - cam.sx) * 0.5f) * 2, T = std::floor((cam.top() - cam.sy) * 0.5f) * 2;
  auto sx = [&](float x) { return (x - L) * 0.5f; };
  auto sy = [&](float y) { return (y - T) * 0.5f; };
  const float now = float(g.time);
  World& w = g.world;
  draw_ground(w, L, T);

  const bool blink = std::sin(now * 1000 / 60) > 0;
  for (const Hazard& h : g.hazards) {
    if (h.hit) continue;
    if (h.safe) {   // everything hurts except these circles
      for (int i = 0; i < h.nspots; ++i) {
        const float r = h.sr[i] * 0.5f;
        ellipse(sx(h.sx[i]), sy(h.sy[i]), r, r * 0.75f, 0xfff0f4, 0.35f);
        ring(sx(h.sx[i]), sy(h.sy[i]), r, r * 0.75f, 2, 0xffffff, blink ? 1 : 0.7f);
      }
      continue;
    }
    const float k = std::fmin(1.0f, h.t / h.delay), x = sx(h.x), y = sy(h.y);
    if (!h.beam) {
      const float r = h.r * 0.5f;
      if (x < -r || x > SW + r || y < -r || y > SH + r) continue;
      ellipse(x, y, r, r * 0.75f, h.color, 0.18f);
      ellipse(x, y, r * k, r * 0.75f * k, h.color, 0.34f);
      ring(x, y, r, r * 0.75f, 1, h.color, k > 0.75f && blink ? 1 : 0.7f);
    } else {
      const float len = h.len * 0.5f, hw = h.w * 0.25f;
      quad(x, y, h.angle, 0, len, -hw, hw, h.color, 0.16f);
      quad(x, y, h.angle, 0, len, -hw * k, hw * k, h.color, 0.36f);
      const float a = k > 0.75f && blink ? 1 : 0.6f;
      quad(x, y, h.angle, 0, len, -hw - 1, -hw, h.color, a);
      quad(x, y, h.angle, 0, len, hw, hw + 1, h.color, a);
    }
  }

  if (g.treasure.on && cam.sees(g.treasure.x, g.treasure.y)) {
    const float x = sx(g.treasure.x), y = sy(g.treasure.y);
    ellipse(x, y, 16, 7, 0xffe680, 0.5f);
    make_props(0);
    blit(props[0][PR_BIGCHEST][0], int(x) - 12, int(y) - 18);
  }

  if (eterna_on(g)) {
    const auto& es = g.eterna;
    for (int i = 0; i < es.npools; ++i) {
      const auto& q = es.pools[i];
      if (q.t < q.wait) continue;
      const float a = std::fmin(1.0f, (q.t - q.wait) / 0.25f) * clamp((q.wait + 7 - q.t) / 0.8f, 0.0f, 1.0f);
      ellipse(sx(q.x), sy(q.y), 25, 19, 0x9a3fd0, 0.55f * a); ellipse(sx(q.x), sy(q.y), 17, 12, 0x6a1f9a, 0.6f * a);
    }
    const float cr = eterna_cloud_r(g) * 0.5f;
    if (cr > 0) { ring(sx(es.cx), sy(es.cy), cr, cr, 3, 0xff2a4a, 0.7f); ring(sx(es.cx), sy(es.cy), cr + 4, cr + 4, 2, 0xb0153a, 0.5f); }
    const int on = eterna_barrier(g);
    if (es.phase == 2 && on != 0)
      for (int k = 0; k < 4; ++k) {
        const Enemy *c0 = g.enemy_by_id(es.core_ids[k]), *c1 = g.enemy_by_id(es.core_ids[(k + 1) & 3]);
        if (!c0 || c0->dead || !c1 || c1->dead) continue;
        const float x0 = sx(c0->x), y0 = sy(c0->y - 26), dx = sx(c1->x) - x0, dy = sy(c1->y - 26) - y0, len = std::hypot(dx, dy), an = std::atan2(dy, dx);
        if (on == 1) { quad(x0, y0, an, 0, len, -2.5f, 2.5f, 0xff2a4a, 0.5f); quad(x0, y0, an, 0, len, -1, 1, 0xffd6e0); }
        else if (blink) quad(x0, y0, an, 0, len, -0.6f, 0.6f, 0xff2a4a, 0.5f);
      }
  }
  if (g.rboss.on) {
    const auto& rb = g.rboss;
    const uint32_t tc = kTypeColor[rb.type];
    for (int i = 0; i < rb.nth; ++i) {
      const auto& t = rb.th[i];
      if (t.kind == 1) {   // ring with gaps
        const float step = std::fmax(0.05f, 10 / std::fmax(t.R, 1.0f));
        for (float a = 0; a < kTau; a += step) {
          bool gap = false;
          for (int q = 0; q < t.ngaps; ++q) gap = gap || std::fabs(std::remainder(a - t.gaps[q], kTau)) < 0.34f;
          if (gap) continue;
          const int X = int(sx(t.x + std::cos(a) * t.R)), Y = int(sy(t.y + std::sin(a) * t.R));
          rect(X - 2, Y - 2, 4, 4, tc); rect(X - 1, Y - 1, 2, 2, 0xffffff, 0.7f);
        }
      } else {
        const float r = t.r * 0.5f, x = sx(t.x), y = sy(t.y);
        ellipse(x, y, r, r * 0.7f, tc, t.kind == 8 ? 0.6f : 0.35f); ring(x, y, r, r * 0.7f, 1, 0xffffff, 0.7f, now * 6, now * 6 + 4);
      }
    }
    if (rb.state == 4 && !rb.ult_done) {
      const float k = clamp(rb.ult_t / 4.6f, 0.0f, 1.0f);
      ring(sx(g.rift.ax), sy(g.rift.ay), 30 + k * 220, (30 + k * 220) * 0.7f, 2, tc, 0.4f + 0.4f * k);
      rect(0, 0, SW, SH, tc, 0.05f + 0.12f * k);
    }
  }
  if (g.judg.phase == 2) {
    for (int l = 0; l < 2; ++l) {
      float xs[12], ys[12], al = 0;
      const int m = judgment_spokes(g, l, xs, ys, &al);
      for (int i = 0; i < m; ++i) {
        if (!cam.sees(xs[i], ys[i], 60)) continue;
        const float x = sx(xs[i]), y = sy(ys[i] - 26);
        ellipse(x, sy(ys[i]), 12, 5, 0, 0.3f * al); ellipse(x, y, 12, 12, 0xaa7824, al); ellipse(x, y, 10, 10, 0xe8b84a, al);
        for (int k = 0; k < 3; ++k) quad(x, y, now * (l ? -9 : 9) + float(k) * kPi / 3, -10, 10, -1, 1, 0xfff0b0, al);
      }
    }
    if (g.judg.grav_t > 0) rect(0, 0, SW, SH, 0x4a1f8a, 0.14f);
  }

  // Fields on the ground.
  for (const Field& f : g.fields) {
    if (!cam.sees(f.x, f.y, 120)) continue;
    const float x = sx(f.x), y = sy(f.y), r = f.r * 0.5f;
    const float a = std::fmin(1.0f, std::fmin((f.life - f.t) * 2, f.t * 6));
    switch (f.kind) {
      case FK_VORTEX:
        ellipse(x, y, r, r * 0.6f, f.col, 0.25f * a);
        for (int k = 0; k < 3; ++k) {
          const float rr = r * (0.35f + float(k) * 0.28f), a0 = now * (3 - float(k) * 0.6f) + float(k) * 2;
          ring(x, y, rr, rr * 0.6f, 1, f.col, 0.7f * a, a0, a0 + 3.4f);
        }
        break;
      case FK_STUNZONE: {
        const float k = clamp(f.t / f.delay, 0.0f, 1.0f);
        ellipse(x, y, r * k, r * k * 0.6f, f.col, 0.15f + 0.25f * k); ring(x, y, r, r * 0.6f, 1, f.col, 0.8f);
        break;
      }
      case FK_PATCH: ellipse(x, y, r, r * 0.62f, f.col, 0.36f * a); ring(x, y, r * 0.8f, r * 0.5f, 1, f.col, 0.5f * a); break;
      case FK_MINE:
        ellipse(x, y, r * 0.45f, r * 0.28f, f.col, 0.2f);
        draw_shape(f.vis_proj, f.vis_pal, 0, x, y - 2, 0, 1, f.t >= f.arm && std::sin(now * 8 + f.x) > 0.3f ? 1 : 0.75f);
        break;
      case FK_METEOR: {
        const float k = 0.3f + 0.7f * clamp(f.t / f.fall, 0.0f, 1.0f);
        ellipse(x, y, r * k, r * 0.6f * k, 0, 0.2f + k * 0.2f); ring(x, y, r, r * 0.6f, 1, f.col, 0.6f);
        break;
      }
      case FK_TURRET: ellipse(x, y, 5.5f, 2.3f, 0, 0.3f); break;
      case FK_TREMOR: {
        const float k = std::fmin(1.0f, f.t / f.life);
        ring(x, y, r * k, r * k * 0.6f, 2, f.col, (1 - k * 0.6f) * 0.7f); ring(x, y, r * k * 0.8f, r * k * 0.48f, 1, f.col, (1 - k) * 0.4f);
        break;
      }
      case FK_LEAP: { const float k = clamp(f.t / f.at, 0.0f, 1.0f); ring(x, y, r * k, r * 0.6f * k, 1, f.col, 0.6f); break; }
      case FK_CROSS: if (f.t < f.delay) {
        const float k = clamp(f.t / f.delay, 0.0f, 1.0f), ww = f.w * 0.5f;
        rect(int(x - r * k), int(y - ww * 0.3f), int(r * 2 * k), int(ww * 0.6f), f.col, 0.2f + k * 0.3f);
        rect(int(x - ww / 2), int(y - r * 0.6f * k), int(ww), int(r * 1.2f * k), f.col, 0.2f + k * 0.3f);
        break;
      } break;
      case FK_BOLT: if (f.t >= 0 && f.t < f.delay) { const float k = 1.4f - clamp(f.t / f.delay, 0.0f, 1.0f) * 0.4f; ring(x, y, r * k, r * 0.6f * k, 1, f.col, 0.7f); } break;
      case FK_WAVE: {
        const float wx = f.x + f.ca * f.d, wy = f.y + f.sa * f.d;
        quad(sx(wx), sy(wy), std::atan2(f.sa, f.ca), -14, 0, -f.w * 0.25f, f.w * 0.25f, f.col, 0.5f);
        quad(sx(wx), sy(wy), std::atan2(f.sa, f.ca), 0, 3, -f.w * 0.25f, f.w * 0.25f, 0xe8fbff, 0.85f);
        break;
      }
      case FK_DECOY: draw_anim(g.players[f.owner].anim, x, y, 0, 0.55f, g.players[f.owner].dex); break;
      default: break;
    }
  }

  // Pickups.
  for (const Pickup& p : g.pickups) {
    if (!cam.sees(p.x, p.y, 30)) continue;
    const float x = sx(p.x), gy = sy(p.y), y = gy - 3 - std::fabs(std::sin(p.t * 0.8f)) * 1.5f;
    ellipse(x, gy, 2.5f, 1.2f, 0, 0.3f);
    const int X = int(x), Y = int(y);
    if (p.kind == PK_XP || p.kind == PK_XPBIG) {
      const int r = p.kind == PK_XPBIG ? 4 : 2;
      const uint32_t c = p.kind == PK_XPBIG ? 0xffd95e : 0x7fe0ff, o = p.kind == PK_XPBIG ? 0x9a6a00 : 0x1f6fb0;
      for (int j = -r - 1; j <= r + 1; ++j) { const int hw = r + 1 - std::abs(j); rect(X - hw, Y + j, hw * 2 + 1, 1, o); }
      for (int j = -r; j <= r; ++j) { const int hw = r - std::abs(j); rect(X - hw, Y + j, hw * 2 + 1, 1, c); }
      rect(X - 1, Y - 1, 1, 1, 0xffffff);
    } else if (p.kind == PK_COIN) {
      const float k = std::fmax(0.3f, std::fabs(std::cos(p.t * 0.9f)));
      ellipse(x, y, 4 * k, 4, 0x8a5c00); ellipse(x, y, 3 * k, 3, 0xffd23f);
    } else if (p.kind == PK_HEAL) {          // berry
      ellipse(x, y, 4.5f, 4.5f, 0x203a60); ellipse(x, y, 3.5f, 3.5f, 0x5f8fff); rect(X - 1, Y - 6, 3, 2, 0x5fe08a);
    } else if (p.kind == PK_MAGNET) {
      rect(X - 4, Y - 4, 9, 4, 0xe04050); rect(X - 4, Y, 3, 4, 0xe04050); rect(X + 2, Y, 3, 4, 0xe04050);
      rect(X - 4, Y + 3, 3, 2, 0xffffff); rect(X + 2, Y + 3, 3, 2, 0xffffff);
    } else if (p.kind == PK_BOMB) {
      ellipse(x, y, 4.5f, 4.5f, 0x20202a); rect(X - 2, Y - 2, 1, 2, 0x9090a0); rect(X + 2, Y - 6, 2, 2, blink ? 0xffe14d : 0xff7b3d);
    } else if (p.kind == PK_TICKET || p.kind == PK_TICKET10) {
      rect(X - 5, Y - 3, 11, 7, 0x3a2a10); rect(X - 4, Y - 2, 9, 5, p.kind == PK_TICKET ? 0xffd23f : 0xc47bff); rect(X, Y - 2, 1, 5, 0xffffff);
    } else {                                 // item or orb
      const uint32_t c = p.kind == PK_SPHERE && int(p.value) >= 0 && int(p.value) < ORB_COUNT ? kOrbs[int(p.value)].col : 0xffe14d;
      ellipse(x, y, 9, 9, c, 0.3f); ellipse(x, y, 5.5f, 5.5f, 0x20202a); ellipse(x, y, 4.5f, 4.5f, c); rect(X - 2, Y - 3, 2, 2, 0xffffff);
    }
  }

  // Everything with feet, sorted by Y.
  int n = 0;
  auto add = [&](float y, int kind, const void* p) { if (n < 1500) { items[n] = {y, int8_t(kind), int16_t(n), p}; ++n; } };
  w.for_props_in_rect(L - 40, T - 40, L + SW * 2 + 40, T + SH * 2 + 90, [&](Prop& p) {
    if (cam.sees(p.x, p.y, 70)) add(p.flat ? p.y - 4000 : p.y, D_PROP, &p);
  });
  for (const Enemy& e : g.corpses) if (cam.sees(e.x, e.y, 80)) add(e.y, D_ENEMY, &e);
  for (const Enemy& e : g.enemies) if (!e.arceus && cam.sees(e.x, e.y, 80)) add(e.y, D_ENEMY, &e);
  add(g.me().y, D_PLAYER, &g.me());
  if (g.lost.on) add(g.lost.y, D_LOST, nullptr);
  if (g.rift.open) add(g.rift.y, D_RIFT, nullptr);
  if (g.judg.a_on && g.judg.ported) add(g.judg.ay, D_ARCEUS, nullptr);
  std::sort(items, items + n, [](const DItem& a, const DItem& b) { return a.y < b.y || (a.y == b.y && a.i < b.i); });
  g_rs.items = n;

  auto shadow = [&](int dex, float x, float y, float scale, float a) {
    const int s = shadow_size(dex);
    const float r = (s == 0 ? 5.0f : s == 1 ? 8.0f : 12.0f) * scale;
    ellipse(x, y, r, r * 0.42f, 0, 0.34f * a);
  };
  for (int i = 0; i < n; ++i) {
    const DItem& it = items[i];
    if (it.kind == D_PROP) {
      const Prop& p = *static_cast<const Prop*>(it.p);
      draw_prop(p, w, sx(p.x), sy(p.y), now);
    } else if (it.kind == D_ENEMY) {
      const Enemy& e = *static_cast<const Enemy*>(it.p);
      const float a = e.dead ? clamp(e.fade / 0.5f, 0.0f, 1.0f) : 1;
      if (a <= 0) continue;
      const float x = sx(e.x), y = sy(e.y), r = e.r * 0.5f;
      const bool gold = e.golden || e.behavior == BH_THIEF;
      if ((e.boss || e.shiny || gold) && !e.dead)
        ellipse(x, y, r * 1.6f, r * 0.6f, e.ai.fury ? 0xff4a4a : e.shiny ? 0x9ae6ff : 0xffd95e, 0.35f);
      if (e.ecore) {   // one of Eternatus' cores
        const float yy = sy(e.y - 26) + std::sin(e.bob) * 1.5f, q = e.ult ? 13.0f : 10.0f;
        ellipse(x, y, 17, 6, 0xff2a4a, 0.35f * a);
        for (float j = -q; j <= q; j += 1) {
          const int hw = int((q - std::fabs(j)) * 0.8f);
          rect(int(x) - hw, int(yy + j), hw * 2 + 1, 1, 0x2a0010, a);
          if (hw > 1) rect(int(x) - hw + 2, int(yy + j), hw * 2 - 3, 1, e.flash > 0 ? 0xffffff : 0xe8243f, a);
        }
        rect(int(x) - 2, int(yy) - 2, 4, 4, 0xffe14d, a);
        if (!e.dead && e.hp < e.max_hp) bar(x - 9, yy + q + 3, 18, 2, e.hp / e.max_hp, 0xe04aff);
        continue;
      }
      if (e.eterna && !e.dead) ellipse(x, y, r * 1.8f, r * 0.7f, e.vuln_t > 0 ? 0xffffff : e.immune ? 0xe04aff : 0xff2a4a, 0.3f);
      shadow(e.dex, x, y, e.scale, a);
      const float lift = ((e.flying && !e.boss) ? 1 + std::sin(e.bob) * 1.5f : 0) + e.jump_lift;
      draw_anim(e.anim, x, sy(e.y - lift), e.flash > 0 ? 1 : 0, a, e.dex);
      if (e.dead) continue;
      const float top = sy(e.y - lift - e.body_h - 6);
      if (e.sleep_t > 0) text("z", int(x) + 5, int(top) - int(std::fmod(now * 8, 8.0f)), 0xd9ccff);
      if (e.stun_t > 0) for (int q = 0; q < 3; ++q) { const float t = now * 5 + float(q) * 2.094f; draw_shape(SH_STAR, T_ELECTRIC, 0, x + std::cos(t) * 5, top + std::sin(t) * 2, 0, 0.6f, 1); }
      if (e.shield > 0) ring(x, y - e.body_h * 0.225f, r * 1.5f, e.body_h * 0.33f, 1, 0x9fd8ff, 0.7f);
      if (e.burn > 0 || e.poison > 0) ellipse(x, y, r * 1.2f, r * 0.5f, e.burn > 0 ? 0xff8a3d : 0xc86bdc, 0.45f);
      if (e.behavior == BH_HEALER) { rect(int(x) - 2, int(top) - 5, 5, 1, 0x5fe08a); rect(int(x), int(top) - 7, 1, 5, 0x5fe08a); }
      if (!e.boss && e.hp < e.max_hp) { const int bw = std::max(11, int(r * 2)); bar(x - float(bw) / 2, sy(e.y - e.body_h - 10), bw, 2, e.hp / e.max_hp, 0xff5f6d); }
    } else if (it.kind == D_PLAYER) {
      const Player& p = *static_cast<const Player*>(it.p);
      const float x = sx(p.x), y = sy(p.y), r = p.r * 0.5f;
      if (p.slot_n[p.active_slot] && !p.dead) ring(x, y, r * 1.6f, r * 0.7f, 1, kTypeColor[p.moves[p.slots[p.active_slot][0]].type()], 0.8f);
      shadow(p.dex, x, y, p.scale, 1);
      if (p.mega >= 0) ellipse(x, y, r * 2.6f, r, int(now * 4) % 2 ? 0xc47bff : 0x5fc8ff, 0.4f);
      if (p.power.def >= 0 && !p.dead) ring(x, y, r * 2.1f, r * 0.85f, 2, kPowers[p.power.def].color, 0.6f);
      const float a = p.invuln > 0 && !p.dead && int(p.invuln * 18) % 2 ? 0.45f : 1;
      draw_anim(p.anim, x, y, p.flash > 0 ? 2 : 0, a, p.dex);
      if (p.power_on && !p.dead) {
        const float bh = p.body_h * 0.5f, pu = 0.5f + 0.5f * std::sin(now * 5);
        if (p.epower == PWK_DYNA) {
          ring(x, y, r * (3.2f + pu * 0.4f), r * (1.2f + pu * 0.2f), 2, 0xff6a80, 0.8f);
          for (int q = 0; q < 6; ++q) { const float t = now * 1.6f + float(q) * kTau / 6; ellipse(x + std::cos(t) * r * 2, y - bh - 6 + std::sin(t) * 5, 5, 4, q & 1 ? 0xff5a70 : 0xb01030, 0.85f); }
        } else if (p.epower == PWK_Z) ring(x, y, r * 2.6f, r, 2, 0xffe680, 0.9f, now * 3, now * 3 + 5);
        else if (p.epower == PWK_TERA) {
          const uint32_t tc = p.mon && p.mon->types[0] >= 0 ? kTypeColor[p.mon->types[0]] : 0x7fe8ff;
          ellipse(x, y - bh * 0.5f, r * 2, bh * 0.6f, tc, 0.2f);
          for (int q = -2; q <= 2; ++q) quad(x + float(q) * 5, y - bh - 3, -kPi / 2, 0, float(12 - std::abs(q) * 3), -1.5f, 1.5f, q & 1 ? tc : 0xffffff);
        }
      }
      if (p.guard_t > 0) ring(x, y - p.body_h * 0.25f, 16, 16, 1, 0x7fffd0, 0.9f);
    } else if (it.kind == D_RIFT) {
      const auto& R = g.rift;
      const float a = std::fmin(1.0f, R.t * 2) * clamp(R.ttl / 1.5f, 0.0f, 1.0f), x = sx(R.x), y = sy(R.y);
      ellipse(x, y, 17, 6, 0x7b3cff, 0.35f * a);
      ellipse(x, y - 21, 13, 21, 0x2a0f5a, a); ellipse(x, y - 21, 11, 19, 0x7b3cff, a); ellipse(x, y - 21, 8, 15, 0x2a0f5a, a);
      for (int q = 0; q < 3; ++q) { const float k = std::fmod(R.t * 0.7f + float(q) / 3, 1.0f); ring(x, y - 21, 11 * k, 19 * k, 1, 0xd9c2ff, a * (1 - k)); }
    } else if (it.kind == D_ARCEUS) {
      const auto& J = g.judg;
      const float near = clamp(1 - J.lift / 900, 0.0f, 1.0f), x = sx(J.ax), y = sy(J.ay);
      ellipse(x, y, 22 * (0.4f + near * 0.6f), 8 * (0.4f + near * 0.6f), 0, 0.15f + near * 0.3f);
      if (J.lift < 40) ellipse(x, y, J.ar * 1.1f, J.ar * 0.4f, J.phase == 2 && J.plate >= 0 ? kTypeColor[J.plate] : 0xffd25e, 0.3f);
      ring(x, sy(J.ay - J.lift - J.abody_h * 0.55f), J.abody_h * 0.31f, J.abody_h * 0.31f, 2, 0xffd25e, 0.7f);
      bool hurt = false;
      for (const Enemy& e : g.enemies) if (e.arceus) { hurt = e.flash > 0; break; }
      draw_anim(J.aanim, x, sy(J.ay - J.lift), hurt ? 1 : 0, 1, 0);
    } else {
      const Lost& q = g.lost;
      const float x = sx(q.x), y = sy(q.y);
      ellipse(x, y, q.r * 0.75f, q.r * 0.3f, 0x7dffb0, 0.4f);
      draw_anim(q.anim, x, y, q.flash > 0 ? 1 : 0, 1, q.dex);
      if (!q.follow) text("!", int(x), int(y) - 38, 0x7dffb0, 1, 1);
      if (cam.sees(q.tx, q.ty, 60)) { ellipse(sx(q.tx), sy(q.ty), 28, 20, 0x5fe08a, 0.25f); ring(sx(q.tx), sy(q.ty), 28, 20, 1, 0x7dffb0); }
    }
  }

  // Projectiles.
  for (const Projectile& p : g.projectiles) {
    if (!cam.sees(p.x, p.y, 20)) continue;
    const float x = sx(p.x), y = sy(p.y);
    if (p.friendly) ellipse(x, y, p.r * 0.45f, p.r * 0.2f, 0, 0.25f);
    else ellipse(x, y, p.r * 0.75f, p.r * 0.35f, 0xff3c50, 0.45f);
    const int s = p.has_vis ? int(p.vis_proj) : int(kTypeShape[T_NORMAL]), pal = p.has_vis ? int(p.vis_pal) : int(T_NORMAL);
    float ang = 0;
    if (s >= 0 && s < SH_COUNT) ang = kShapeInfo[s].dir ? (p.orb ? p.oa + kPi / 2 : std::atan2(p.vy, p.vx)) : kShapeInfo[s].spin ? p.t * 9 : 0;
    draw_shape(s, pal, int(p.t * 12), x, sy(p.y - kLift), ang, p.r >= 8 ? 1.5f : 1, p.orb ? 1 : std::fmin(1.0f, (p.life - p.t) * 4));
  }
  for (const Field& f : g.fields) {
    if (!cam.sees(f.x, f.y, 200)) continue;
    if (f.kind == FK_METEOR && f.t > 0) {
      const float k = clamp(f.t / f.fall, 0.0f, 1.0f);
      draw_shape(f.vis_proj, f.vis_pal, int(now * 12), sx(f.x + (1 - k) * 40), sy(f.y - (1 - k) * 170 - 6), std::atan2(170.0f, -40.0f), 1.5f, 1);
    } else if (f.kind == FK_TURRET)
      draw_shape(f.vis_proj, f.vis_pal, int(now * 8), sx(f.x), sy(f.y - 16 + std::sin(now * 4 + f.x) * 2), 0, 1.5f, std::fmin(1.0f, std::fmin((f.life - f.t) * 2, f.t * 5)));
  }

  // Effects.
  const Fx& fx = g.fx;
  for (const FxBeam& b : fx.beams) {
    const float k = 1 - b.t / b.life, x = sx(b.x), y = sy(b.y), len = b.len * 0.5f, al = fade_step(k);
    const uint32_t* P = pal_colors(b.pal);
    if (b.shape == SH_LIGHTNING) {
      float py = 0;
      for (float d = 0; d < len; d += 4) {
        const float ny = d + 4 >= len ? 0 : float((hash(int(d), int(now * 30), int(b.seed)) - 0.5) * b.width * 0.5);
        const float lo = std::fmin(py, ny), hi = std::fmax(py, ny);
        quad(x, y, b.angle, d, d + 4, lo - 2, hi + 2, P[3], al * 0.6f);
        quad(x, y, b.angle, d, d + 4, lo - 0.6f, hi + 0.6f, P[4], al);
        py = ny;
      }
    } else {
      const float hw = std::fmax(1.0f, b.width * 0.25f * (0.6f + 0.4f * k));
      quad(x, y, b.angle, 0, len, -hw - 1, hw + 1, P[1], al);
      quad(x, y, b.angle, 0, len, -hw, hw, P[2], al);
      quad(x, y, b.angle, 0, len, -hw * 0.55f, hw * 0.55f, P[3], al);
      quad(x, y, b.angle, 0, len, -1, 1, P[4], al);
    }
  }
  for (const FxSlash& s : fx.slashes) {
    const float k = 1 - s.t / s.life, half = std::fmin(s.arc, kTau) / 2, r = s.radius * 0.5f * (1 - 0.28f * k), al = fade_step(k);
    const uint32_t* P = pal_colors(s.pal);
    const int m = clamp(int(r * half * 2), 8, 90);
    const float cx = sx(s.x), cy = sy(s.y);
    for (int i = 0; i <= m; ++i) {
      const float u = float(i) / float(m), a = s.angle - half + u * half * 2, c = std::cos(a), sn = std::sin(a);
      const int th = 1 + int(std::sin(kPi * u) * 4 * k);
      for (int j = 0; j <= th; ++j) rect(int(cx + c * (r - float(j))), int(cy + sn * (r - float(j))), 1, 1, P[j == 0 ? 2 : j == th ? 4 : 3], al);
    }
  }
  for (const FxRing& r : fx.rings) {
    const float k = r.t / r.life, rad = lerp(r.r0, r.r1, k) * 0.5f;
    if (rad < 260) ring(sx(r.x), sy(r.y), rad, rad * 0.9f, r.width >= 4 ? 2 : 1, r.color, fade_step(1 - k));
  }
  for (const Particle& p : fx.parts) {
    const int s = std::max(1, int(p.s * 0.5f));
    rect(int(sx(p.x)), int(sy(p.y)), s, s, p.color, fade_step(1 - p.t / p.life));
  }
  for (const FxSprite& s : fx.sprites) {
    if (s.twinkle) { const int X = int(sx(s.x)), Y = int(sy(s.y)); rect(X - 1, Y, 3, 1, 0xfff3a8); rect(X, Y - 1, 1, 3, 0xfff3a8); continue; }
    draw_shape(s.shape, s.pal, int(s.t * s.fr), sx(s.x), sy(s.y), s.angle, s.scale, s.fade ? fade_step(1 - s.t / s.life) : 1);
  }
  for (const FxText& t : fx.texts)
    text(tr(t.s), int(sx(t.x)), int(sy(t.y)) - 8, t.color, 0, 1, std::fmin(1.0f, (1 - t.t / t.life) * 2.2f));

  // Weather.
  if (g.weather.kind >= 0) {
    const WeatherDef& d = kWeather[g.weather.kind];
    const float k = weather_level(g);
    if (k > 0) {
      rect(0, 0, SW, SH, uint32_t(d.tint[0]) << 16 | uint32_t(d.tint[1]) << 8 | d.tint[2], d.tint_a * k);
      for (int i = 0; i < int(18 * k); ++i) {
        const float tt = now + float(hash(i, 1, 99)) * 20, hx = float(hash(i, 2, 99)), hy = float(hash(i, 3, 99));
        if (g.weather.kind == WX_RAIN) { const float X = hx * 420 - std::fmod(tt * 60, 100.0f), Y = std::fmod(tt * 360, 260.0f) - 10; for (int j = 0; j < 3; ++j) rect(int(X) - j, int(Y) + j * 3, 1, 3, 0xcfe2ff, 0.5f); }
        else if (g.weather.kind == WX_SNOW) rect(int(std::fmod(hx * SW + std::sin(tt) * 10 + SW, float(SW))), int(std::fmod(tt * 30, 250.0f)), 2, 2, 0xffffff, 0.8f);
        else if (g.weather.kind == WX_SAND) rect(SW - int(std::fmod(tt * 220, float(SW))), int(hy * SH), 4, 1, 0xe8cf8f, 0.5f);
        else if (g.weather.kind == WX_SUN) rect(int(hx * SW), SH - int(std::fmod(tt * 11, 250.0f)), 1, 1, 0xfff1b0, 0.6f);
      }
    }
  }
  if (g.judg.a_on && g.judg.ported && g.judg.phase == 1) {   // Arceus comes down in a pillar of light
    const auto& J = g.judg;
    const float a = clamp((J.ct - 5.1f) / 0.6f, 0.0f, 1.0f) * clamp((8.5f - J.ct) / 0.6f, 0.0f, 1.0f);
    const int x = int(sx(J.ax)), bot = int(sy(J.ay + 6));
    for (int q = 1; q <= 4; ++q) rect(x - q * 8, 0, q * 16, bot, 0xfff8dc, 0.22f * a);
  }
  if (eterna_on(g)) rect(0, 0, SW, SH, 0x7a1030, 0.16f + 0.04f * std::sin(now * 1.7f));
  if (g.flash_t > 0) rect(0, 0, SW, SH, g.flash_col, 0.5f * clamp(g.flash_t / g.flash_dur, 0.0f, 1.0f));

  // Arrow towards the lost Pokemon (or its goal) and the treasure when off screen.
  auto arrow = [&](float wx, float wy, uint32_t c) {
    if (cam.sees(wx, wy, -20)) return;
    const float a = std::atan2(wy - g.me().y, wx - g.me().x), x = SW / 2 + std::cos(a) * 80, y = SH / 2 + std::sin(a) * 75;
    for (int q = 0; q < 8; ++q) quad(x, y, a, float(q), float(q) + 1, -float(8 - q) * 0.6f, float(8 - q) * 0.6f, c);
  };
  if (g.lost.on) arrow(g.lost.follow ? g.lost.tx : g.lost.x, g.lost.follow ? g.lost.ty : g.lost.y, 0x7dffb0);
  if (g.treasure.on) arrow(g.treasure.x, g.treasure.y, 0xffd23f);
  if (g.rift.open) arrow(g.rift.x, g.rift.y, 0xb48aff);
  if (g.judg.phase == 2) arrow(g.judg.ax, g.judg.ay, 0xffd25e);
  for (const Enemy& e : g.enemies) if (!e.dead && !e.arceus) {
    if (e.ecore || e.eterna) arrow(e.x, e.y, 0xff2a4a);
    else if (e.boss) arrow(e.x, e.y, 0xffcb3d);
    else if (e.shiny) arrow(e.x, e.y, 0x9ae6ff);
  }
}
