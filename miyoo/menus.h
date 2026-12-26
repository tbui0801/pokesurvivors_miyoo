// menus.h - everything outside a run: save file, partner, upgrades, gacha...
#pragma once
#include <cstdint>

#include "core/game.h"
#include "core/save.h"
#include "core/settings.h"

extern ps::Save g_save;
extern ps::Settings g_set;

enum MenuAction { MA_NONE, MA_PLAY, MA_QUIT };

void menus_init(const char* dir);              // reads the save (or starts a new one)
void menus_home();                             // back to the main menu
MenuAction menus_tick(uint32_t held, uint32_t hit);
void menus_draw();
void menus_config(ps::RunConfig& cfg);         // the run the player set up
void save_now();
int64_t now_ms();
void notices_tick(float dt);
void notices_draw();
// Tests: opens one screen by number; false when there are no more.
bool menus_debug_open(int i);
