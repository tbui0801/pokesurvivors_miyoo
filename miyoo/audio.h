// audio.h - music (Ogg Vorbis) and effects, mixed on their own thread.
#pragma once
#include "core/game.h"

bool audio_init(const char* dir, bool device = true);   // false: the game stays silent
void audio_quit();
void audio_volume(int music, int sfx);                  // 0..100
void audio_music(int track);                            // MU_*; changes with a fade
void audio_play(const char* name, float vol = 1, float pitch = 1);
void audio_game(const ps::SfxEvent& e);
void audio_mix(int16_t* out, int frames);               // (tests call it directly)
constexpr int kAudioRate = 48000;
