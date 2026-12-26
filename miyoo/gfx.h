// gfx.h - software drawing into a 320x240 buffer, and the asset pack.
#pragma once
#include <cstdint>
#include <vector>

#include "platform.h"

struct Bitmap {
  int w = 0, h = 0;
  std::vector<uint32_t> px;   // 0xAARRGGBB, alpha 0 or 255
  void make(int w_, int h_) { w = w_; h = h_; px.assign(size_t(w_) * size_t(h_), 0); }
  void set(int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < w && y < h) px[size_t(y * w + x)] = 0xff000000u | c; }
  void rect(int x, int y, int rw, int rh, uint32_t c) { for (int j = 0; j < rh; ++j) for (int i = 0; i < rw; ++i) set(x + i, y + j, c); }
  void disc(float cx, float cy, float rx, float ry, uint32_t c);
  void line(int x0, int y0, int x1, int y1, uint32_t c, int thick = 1);
};

extern uint32_t g_px[SW * SH];

void fill(uint32_t c);
void rect(int x, int y, int w, int h, uint32_t c, float a = 1);
void frame(int x, int y, int w, int h, uint32_t c, float a = 1);
void ellipse(float cx, float cy, float rx, float ry, uint32_t c, float a = 1);
void ring(float cx, float cy, float rx, float ry, int size, uint32_t c, float a = 1, float a0 = 0, float a1 = 6.2832f);
// Rotated rectangle: [u0,u1] along `angle` and [v0,v1] across it, from (x, y).
void quad(float x, float y, float angle, float u0, float u1, float v0, float v1, uint32_t c, float a = 1);
void blit(const Bitmap& b, int x, int y, float a = 1, bool white = false);
void vgrad_dark();   // (dims the whole screen, for menus)

// --- asset pack: species are read from disk on a loader thread when first needed ---
bool pack_load(const char* path);
enum SpriteState { SPR_MISSING, SPR_LOADING, SPR_READY };
SpriteState sprite_state(int dex);        // (asks for it if it is not in memory)
bool sprite_has(int dex, int anim);       // (once ready)
void sprites_end_frame();                 // forgets the species unused for longest when over budget
void sprites_set_sync(bool on);           // tests: wait for each species
int sprites_loaded();
// Draws a frame with its (ax, ay) anchor on (x, y). flash: 0 none, 1 white, 2 half white.
bool sprite(int dex, int anim, int row, int frame, float ax, float ay, float x, float y, float scale, int flash, float alpha, bool shiny = false);

// --- text (font 0 small, 1 big); align 0 left, 1 centre, 2 right ---
int text_w(const char* s, int font = 0);
int text_h(int font = 0);
void text(const char* s, int x, int y, uint32_t c, int font = 0, int align = 0, float a = 1, bool shadow = true);
int text_wrap(const char* s, int x, int y, int w, uint32_t c, int max_lines = 3);
