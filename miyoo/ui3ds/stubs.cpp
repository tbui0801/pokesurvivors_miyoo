// stubs.cpp - what the 3DS screens expect from its online parts, sound and system. No network here.
#include <3ds.h>

#include "audio.h"
#include "platform.h"
#include "platform/3ds/app.h"
#include "platform/3ds/audio3ds.h"
#include "platform/3ds/cloud3ds.h"
#include "platform/3ds/crash3ds.h"
#include "platform/3ds/prog3ds.h"

namespace crash3ds {
void init(const char*) {}
void guard(const char*) {}
void step(const char*) {}
void boot_done() {}
const char* last() { return ""; }
}  // namespace crash3ds

namespace ps {
namespace audio {
void set_volume(int m, int s) { audio_volume(m, s); }
void music(int t) { audio_music(t); }
void play(const char* n, float v, float p) { audio_play(n, v, p); }
void play_game(const SfxEvent& e) { audio_game(e); }
}  // namespace audio

namespace cloud3ds {
const Account& account() { static Account a; return a; }
JobState state() { return JOB_IDLE; }
void finish() {}
void queue_claim(const Json&) {}
bool start_pull(const Json&, int, int, bool) { return false; }
bool start_check() { return false; }
bool check_job() { return false; }
bool server_now_ms(int64_t&) { return false; }
}  // namespace cloud3ds

namespace prog3ds {
int state() { return ST_IDLE; }
int pct() { return 0; }
void start_check(bool) {}
bool take_gifts(std::string&) { return false; }
bool pending_back() { return false; }
const UpdateEntry& latest() { static UpdateEntry e; return e; }
}  // namespace prog3ds
const uint8_t kUpdateKey[32] = {};   // (only for gifts sent by the server: take_gifts never gives any)
namespace net3ds { void set_online(bool) {} }

RunConfig::Member App::my_member() const { return {}; }
void App::in_coop(const UiIn&) { go(SC_MENU); }
void App::in_roomset(const UiIn&) { go(SC_MENU); }
void App::in_lobby(const UiIn&, float) { go(SC_MENU); }
void App::in_account(const UiIn&) { go(SC_MENU); }
void App::in_cloudask(const UiIn&) { go(SC_MENU); }
void App::in_update(const UiIn&) { go(SC_MENU); }
void App::bottom_coop() {}
void App::bottom_roomset() {}
void App::bottom_lobby() {}
void App::bottom_account() {}
void App::bottom_cloudask() {}
void App::bottom_update() {}
void App::coop_overlay() {}
void App::coop_leave() {}
void App::cloud_tick() {}
void App::cloud_autostart() {}
void App::top_cloud_badge() {}
void App::advance(double& acc, float) {   // (the single-player half of app_coop.cpp)
  for (int n = 0; acc >= kStep60 && n < 3; ++n) {
    g_->step(&pending_input);
    for (const SfxEvent& e : g_->sfx_queue) audio::play_game(e);
    pending_input.select = -1; pending_input.cycle = 0; pending_input.cmd = CMD_NONE;
    acc -= kStep60;
  }
}
}  // namespace ps
