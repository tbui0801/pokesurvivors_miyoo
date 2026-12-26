// citro2d.h - the subset of citro2d the 3DS port draws with, done in software (sw2d.cpp).
#pragma once
#include "3ds.h"

enum { GPU_RGBA8 = 0, GPU_RGB8 = 1, GPU_RGBA5551 = 2, GPU_RGB565 = 3, GPU_RGBA4 = 4 };
enum { GPU_NEAREST, GPU_LINEAR };
#define GPU_TEXCOLOR(f) (f)

// data: the console's layout (8x8 tiles), as the game writes it; lin: rows, for drawing.
struct C3D_Tex { void* data; void* lin; u32 size; u16 width, height; int fmt; };
bool C3D_TexInit(C3D_Tex* t, int w, int h, int fmt);
void C3D_TexFlush(C3D_Tex* t);
void C3D_TexDelete(C3D_Tex* t);
inline void C3D_TexSetFilter(C3D_Tex*, int, int) {}
void sw_upload565(C3D_Tex& t, const uint32_t* rgba, int w, int h);

struct Tex3DS_SubTexture { u16 width, height; float left, top, right, bottom; };
typedef void* Tex3DS_Texture;
Tex3DS_Texture Tex3DS_TextureImportStdio(FILE* f, C3D_Tex* t, void*, bool);
inline void Tex3DS_TextureFree(Tex3DS_Texture) {}

constexpr u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a) { return r | u32(g) << 8 | u32(b) << 16 | u32(a) << 24; }
inline u32 C2D_Color32f(float r, float g, float b, float a) { return C2D_Color32(u8(r * 255 + .5f), u8(g * 255 + .5f), u8(b * 255 + .5f), u8(a * 255 + .5f)); }

struct Surface { uint32_t* px; int w, h; float k = 1; };   // k: pixels per unit of the drawing calls
void sw_hold_text(bool on);   // on: letters are kept for sw_flush_text (drawn sharper, over a bigger surface)
void sw_flush_text();
void sw_target(const Surface& s);

struct C2D_Image { C3D_Tex* tex; const Tex3DS_SubTexture* subtex; };
struct C2D_Tint { u32 color; float blend; };
struct C2D_ImageTint { C2D_Tint corners[4]; };
inline void C2D_PlainImageTint(C2D_ImageTint* t, u32 c, float blend) { for (auto& k : t->corners) k = {c, blend}; }
inline void C2D_AlphaImageTint(C2D_ImageTint* t, float a) { C2D_PlainImageTint(t, C2D_Color32f(0, 0, 0, a < 0 ? 0 : a > 1 ? 1 : a), 0); }

bool C2D_DrawImageAt(C2D_Image i, float x, float y, float z, const C2D_ImageTint* tint = nullptr, float sx = 1, float sy = 1);
bool C2D_DrawImageAtRotated(C2D_Image i, float x, float y, float z, float angle, const C2D_ImageTint* tint = nullptr, float sx = 1, float sy = 1);
bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 c);
bool C2D_DrawRectangle(float x, float y, float z, float w, float h, u32 tl, u32 tr, u32 bl, u32 br);
bool C2D_DrawEllipseSolid(float x, float y, float z, float w, float h, u32 c);
inline bool C2D_DrawCircleSolid(float x, float y, float z, float r, u32 c) { return C2D_DrawEllipseSolid(x - r, y - r, z, r * 2, r * 2, c); }
bool C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2, float z);
bool C2D_DrawLine(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float thick, float z);

struct TGLP_s { u8 cellWidth, cellHeight, baselinePos, maxCharWidth; };
struct FINF_s { TGLP_s* tglp; u8 lineFeed; };
struct SwFont;
typedef SwFont* C2D_Font;
C2D_Font C2D_FontLoad(const char* path);
inline void C2D_FontSetFilter(C2D_Font, int, int) {}
FINF_s* C2D_FontGetInfo(C2D_Font f);
struct SwTextBuf;
typedef SwTextBuf* C2D_TextBuf;
struct C2D_Text { C2D_TextBuf buf; size_t begin, end; u32 lines, words; float width; C2D_Font font; };
C2D_TextBuf C2D_TextBufNew(size_t n);
void C2D_TextBufClear(C2D_TextBuf b);
const char* C2D_TextFontParse(C2D_Text* t, C2D_Font f, C2D_TextBuf b, const char* s);
inline void C2D_TextOptimize(const C2D_Text*) {}
void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h);
enum { C2D_WithColor = 1, C2D_WordWrap = 2, C2D_AlignCenter = 4 };
void C2D_DrawText(const C2D_Text* t, u32 flags, float x, float y, float z, float sx, float sy, u32 color, float wrap = 0);
