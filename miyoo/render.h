#pragma once
#include "core/game.h"

struct RenderStats { int items = 0, late_chunks = 0; };
extern RenderStats g_rs;

void render_init();
void render_world(ps::Game& g);
void draw_anim(const ps::Animator& a, float x, float y, int flash, float alpha, int fallback = 0, float scale = 1);
