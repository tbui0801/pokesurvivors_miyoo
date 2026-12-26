// platform.h - the only things the game needs from the machine it runs on.
#pragma once
#include <cstdint>

constexpr int SW = 320, SH = 240;   // internal resolution (shown at 2x)

enum Btn : uint32_t {
  B_UP = 1, B_DOWN = 2, B_LEFT = 4, B_RIGHT = 8, B_A = 16, B_B = 32, B_X = 64, B_Y = 128,
  B_L = 256, B_R = 512, B_START = 1024, B_SELECT = 2048, B_MENU = 4096,
  B_VIEW = 8192   // L2 / R2
};

bool plat_init();
void plat_quit();
bool plat_poll(uint32_t& held);           // false = the system wants us to close
void plat_present(const uint32_t* px);    // SW x SH, 0x00RRGGBB
void plat_present_full(const uint32_t* px);   // twice as wide and tall
double plat_time();                       // seconds, monotonic
void plat_sleep(double s);
void plat_mkdir(const char* path);
void plat_flush_disk();                   // (the card may be pulled or the power cut at any time)
// Sound: 48 kHz, stereo, 16 bits. Writing blocks until there is room; false = it is gone.
bool plat_audio_open();
bool plat_audio_write(const int16_t* s, int frames);
void plat_audio_close();

constexpr double kStep60 = 1000.0 / 60;   // ms per step
