// main.cpp - PokeSurvivor for the Miyoo Mini: the 3DS port's own screens on one 640x480 display.
//   In a run: the world (top screen) with the HUD over it; choices, pause and results: the bottom screen.
//   In the menus: the bottom screen; L2/R2 turns to the top one (details), which opens by itself when it matters.
#include <citro2d.h>

#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio.h"
#include "core/i18n.h"
#include "core/progress.h"
#include "core/save_io.h"
#include "hud.h"
#include "platform.h"
#include "platform/3ds/app.h"
#include "platform/3ds/audio3ds.h"
#include "platform/3ds/hw3ds.h"
#include "platform/3ds/saver3ds.h"
#include "runfile.h"
#undef fopen

namespace ps {
// Sends finished pictures to the display from the second core, while the next one is being drawn.
struct Presenter {
  std::mutex m;
  std::condition_variable c;
  const uint32_t* px = nullptr;
  bool stop = false;
  std::thread t;
  void start() { t = std::thread([this] { run(); }); }
  void run() {
    std::unique_lock<std::mutex> k(m);
    for (;;) {
      c.wait(k, [&] { return px || stop; });
      if (!px) return;
      const uint32_t* p = px;
      k.unlock();
      plat_present_full(p);
      k.lock();
      px = nullptr;
      c.notify_all();
    }
  }
  void show(const uint32_t* p) {   // waits for the previous one: its buffer is free after this
    std::unique_lock<std::mutex> k(m);
    c.wait(k, [&] { return !px; });
    px = p;
    c.notify_all();
  }
  void finish() {
    if (!t.joinable()) return;
    { std::lock_guard<std::mutex> k(m); stop = true; }
    c.notify_all();
    t.join();
  }
};
struct MiyooUI {
  Renderer r;
  App app;
  static Game& the_game() { static Game x; return x; }   // (at a fixed address: see runfile.h)
  static Save& the_save() { static Save x; return x; }
  Game* const g = &the_game();
  Save* const save = &the_save();
  RunFile file;
  bool ask = false, ask_new = false;   // Play with a run saved: continue it?
  float auto_t = 0;                    // seconds played since the run was last written
  int was = ST_UI;
  Settings st;
  uint32_t small[SW * SH], panels[2][SW * 2 * SH * 2];
  int buf = 0;   // the pair being drawn; the other one may be on its way to the display
  uint32_t* panel = panels[0];
  Presenter out;
  bool top = false, map = false;      // menus and results: the top screen; run: the big map (the game waits)
  float guard = 0;                    // a choice has just appeared: ignore buttons for a moment
  int seen_scene = -1, seen_state = -1;
  bool seen_done = false;
  int rep_t[4] = {};

  bool playing() const { return app.scene == SC_RUN && g->state == ST_PLAYING; }
  bool en() const { return st.lang == 1; }

  bool init(const char* dir, const char* exe) {
    plat_mkdir(dir);
    if (!asset_open("data/spr.pak") || !r.init()) return false;
    r.sprites.async = true;
    const int loaded = save_read_file(dir, *save);
    os_clock_floor(save->updated);
    if (!loaded) new_save(*save, "Player", now());
    settings_read(dir, st);
    if (!st.lang_set) st.lang = 1;
    st.cloud_never = true;
    saver3ds::init(dir);
    app.init(&r, g, save, &st, dir);
    app.no_gifts = true;
    file.init(dir, exe, g);
    std::printf("save: %s, partner %d, runs %d\n", loaded ? "loaded" : "new", int(save->partner), int(save->stats.runs));
    return true;
  }
  static int64_t now() { return int64_t(osGetTime()) - 2208988800000LL; }

  // ---- the run on disk ----
  void new_run() { app.start_run(); }
  bool running() const { return app.scene == SC_RUN && !app.autotest && g->state != ST_OVER && g->state != ST_UI; }
  void suspend(bool wait) { if (running()) { file.store(wait); auto_t = 0; } }
  bool resume() {
    r.sprites.async = false;
    if (!file.load()) { r.sprites.async = true; return false; }
    g->save = save; g->now_ms = now();
    g->sfx_queue.clear();
    if (g->state == ST_PLAYING) g->state = ST_PAUSED;
    app.paused_ = g->state == ST_PAUSED;
    app.over_synced_ = app.weekly_run_ = false;
    app.over_tab_ = app.bond_first_ = -1;
    app.pending_input = Input();
    r.card_cursor = 0;
    r.chunks.clear(); r.world_seed = ~uint32_t(g->world.seed());
    r.preload_run(*g);
    r.sprites.async = true;
    app.scene = SC_RUN;
    seen_scene = SC_RUN; top = map = false;
    was = g->state; auto_t = 0; guard = 0.35f;
    return true;
  }
  void keep_run(int scene_before) {   // after each step
    if (app.autotest) return;
    if (app.scene == SC_RUN && scene_before != SC_RUN) { file.drop(); auto_t = 0; }   // (a new run)
    if (app.scene != SC_RUN) { was = ST_UI; return; }
    if (g->state == ST_OVER) { if (was != ST_OVER) file.drop(); }
    else if (g->state == ST_PAUSED && was != ST_PAUSED) suspend(false);
    else if (g->state == ST_PLAYING && (auto_t += kDt) > 60) suspend(false);
    was = g->state;
  }
  void tick_ask(const UiIn& in) {
    if (in.down & (KEY_DUP | KEY_DDOWN)) { ask_new = !ask_new; ps::audio::play("hover"); }
    if (in.down & KEY_B) { ask = false; ps::audio::play("back"); }
    if (!(in.down & KEY_A)) return;
    ps::audio::play("select");
    ask = false;
    if (ask_new || !resume()) { app.go(SC_MODE); app.cur_ = st.play_mode; }
  }
  void draw_ask() {
    const RunFile::Head& h = file.head();
    C2D_DrawRectSolid(0, 0, 0, SW, SH, C2D_Color32(4, 6, 14, 190));
    rrect(24, 40, 272, 160, rgb(0x182238));
    rframe(24, 40, 272, 160, rgbf(0xffcb3d, 0.6f));
    r.text(en() ? "Saved run" : "Partida guardada", 160, 47, 0.55f, rgb(0xffcb3d), 1);
    const Mon* m = mon_by_dex(h.dex);
    char b[128];
    std::snprintf(b, sizeof b, en() ? "%s · Lv %d · %d:%02d%s" : "%s · Nv %d · %d:%02d%s", m ? tr(m->name) : "?", int(h.level), int(h.time) / 60, int(h.time) % 60,
                  h.mode == 2 ? (en() ? " · weekly" : " · semanal") : "");
    r.text_fit(b, 160, 71, 250, 0.4f, rgb(0xeaf2ff), true, 1);
    app.button(44, 94, 232, 34, en() ? "Continue" : "Continuar", !ask_new);
    app.button(44, 134, 232, 34, en() ? "New run" : "Partida nueva", ask_new);
    r.text_fit(ask_new ? (en() ? "Starting a new run erases the saved one" : "Empezar otra borra la guardada") : (en() ? "A: choose · B: back" : "A: elegir · B: volver"), 160, 177, 250, 0.34f,
               ask_new ? rgb(0xff8a7a) : rgb(0x8fa0c0), true, 1);
  }

  // Which view a screen starts with.
  void follow() {
    const int state = app.scene == SC_RUN ? int(g->state) * 16 + g->me().choice : -1;
    if (app.scene != seen_scene) top = app.scene == SC_RESULT || app.scene == SC_PULL;
    else if (app.scene == SC_PULL && app.pull_done_ && !seen_done) top = false;
    if (app.scene != seen_scene || state != seen_state) {
      if (app.scene == SC_RUN) { map = false; top = false; if (g->state != ST_PLAYING && g->state != ST_PAUSED) guard = g->state == ST_OVER ? 0.8f : 0.35f; }
    }
    seen_scene = app.scene; seen_state = state; seen_done = app.pull_done_;
  }

  static uint32_t keys(uint32_t b) {
    static const uint32_t M[][2] = {{B_A, KEY_A}, {B_B, KEY_B}, {B_X, KEY_X}, {B_Y, KEY_Y}, {B_L, KEY_L}, {B_R, KEY_R}, {B_START, KEY_START},
                                    {B_SELECT, KEY_SELECT}, {B_UP, KEY_DUP}, {B_DOWN, KEY_DDOWN}, {B_LEFT, KEY_DLEFT}, {B_RIGHT, KEY_DRIGHT}};
    uint32_t k = 0;
    for (auto& m : M) if (b & m[0]) k |= m[1];
    return k;
  }

  void tick(uint32_t held, uint32_t hit) {   // 1/60 s
    UiIn in;
    in.held = keys(held); in.down = keys(hit); in.rep = in.down;
    static const u32 DIR[4] = {KEY_DUP, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT};
    for (int i = 0; i < 4; ++i) { if (!(in.held & DIR[i])) rep_t[i] = 0; else if (++rep_t[i] >= 18 && (rep_t[i] - 18) % 5 == 0) in.rep |= DIR[i]; }
    guard = std::max(0.0f, guard - kDt);
    if (app.scene == SC_RUN && !app.autotest) {
      if (hit & B_MENU) in.down |= playing() || g->state == ST_PAUSED ? KEY_START : 0;
      if (map) {   // the big map: the run waits
        if (in.down & KEY_A) r.legend_t = r.legend_t > 0 ? 0 : 3600;
        if (in.down & (KEY_SELECT | KEY_B | KEY_START)) { map = false; r.legend_t = 0; ps::audio::play("back"); }
        return;
      }
      if (playing() && (in.down & KEY_SELECT)) { map = true; r.legend_t = 0; ps::audio::play("select"); return; }
      if (guard > 0) in.down &= ~u32(KEY_A | KEY_B | KEY_X | KEY_Y | KEY_START | KEY_SELECT);
    }
    if (ask) { tick_ask(in); follow(); return; }
    if (app.scene == SC_MENU && !top && app.cur_ == 0 && (in.down & KEY_A) && file.has() && !app.autotest) { ask = true; ask_new = false; ps::audio::play("select"); return; }
    if (app.scene == SC_RUN && g->state == ST_PAUSED && (in.down & KEY_Y) && !app.autotest) {   // save and leave
      suspend(true);
      app.paused_ = false;
      app.go(SC_MENU);
      g_notices.push(en() ? "Run saved!" : "¡Partida guardada!", en() ? "Press Play to continue it" : "Pulsa Jugar para seguirla", -1);
      was = ST_UI;
      follow();
      return;
    }
    const int scene_before = app.scene;
    const bool two = app.scene != SC_RUN || g->state == ST_OVER;
    if ((hit & B_VIEW) && two) { top = !top; ps::audio::play("select"); in.down = in.rep = 0; }
    if (top && app.scene == SC_RESULT && (in.down & KEY_A)) { top = false; in.down = in.rep = 0; }   // (first who it is, then the question)
    app.update(in, kDt);
    if (app.scene == SC_RUN) { double acc = kStep60 + 1e-6; app.advance(acc, kDt); }
    keep_run(scene_before);
    follow();
  }

  void sound() {
    const int mt = app.scene == SC_RUN ? g->music : int(MU_VILLAGE);
    const bool hw = app.scene == SC_RUN ? bool(g->hw) : app.menu_hw_;
    ps::audio::music(mt >= 0 && hw ? ps::audio::kHwTrack + mt : mt);
    ps::audio::set_volume(st.music, st.sfx);
  }

  void toast(float cx, float y, float w) {
    if (!g_notices.n) return;
    const Notice& n = g_notices.q[0];
    const float h = n.sub[0] ? 36 : 22;
    C2D_DrawRectSolid(cx - w / 2, y, 0, w, h, C2D_Color32(20, 26, 44, 240));
    rframe(cx - w / 2, y, w, h, rgbf(0xffcb3d, 0.5f));
    C2D_DrawRectSolid(cx - w / 2, y, 0, 3, h, rgb(0xffcb3d));
    r.text_fit(n.title, cx, y + 3, w - 12, 0.42f, rgb(0xeaf2ff), false, 1);
    if (n.sub[0]) r.text_fit(n.sub, cx, y + 20, w - 12, 0.34f, rgb(0xffcb3d), false, 1);
  }

  void draw() {
    r.begin_frame(*g);
    const bool run = app.scene == SC_RUN;
    const bool full = top && (!run || g->state == ST_OVER);
    if (full) {   // the top screen (400x240) at 8/5 and a bar with the keys under it
      sw_target({panel, SW * 2, 384, 1.6f});
      if (run) { C2D_TextBufClear(r.tbuf); r.draw_over_summary(*g, g->local); }
      else app.draw_top(0);
      toast(200, 196, 320);
      sw_target({panel + 384 * SW * 2, SW * 2, 96, 2});
      C2D_DrawRectangle(0, 0, 0, SW, 48, rgb(0x182238), rgb(0x182238), rgb(0x0a0e18), rgb(0x0a0e18));
      C2D_DrawRectSolid(0, 0, 0, SW, 1, rgbf(0xffd23f, 0.35f));
      const char* h = app.scene == SC_RESULT ? (en() ? "A: continue" : "A: seguir")
                      : app.scene == SC_PULL ? (app.pull_done_ ? (en() ? "A: close · R2: results" : "A: cerrar · R2: resultados") : (en() ? "A: faster · R2: results" : "A: más rápido · R2: resultados"))
                      : run ? (en() ? "L2 / R2: back" : "L2 / R2: volver")
                                             : (en() ? "L2 / R2: back to the menu" : "L2 / R2: volver al menú");
      r.text(h, 160, 16, 0.42f, rgb(0xeaf2ff), 1);
      return;
    }
    if (run && g->state == ST_PLAYING && !map) {   // the world at 320x240 like on the console; letters and HUD at full resolution
      sw_target({small, SW, SH});
      sw_hold_text(true);
      app.draw_top(0);
      twice(small, SH, panel);
      sw_target({panel, SW * 2, SH * 2, 2});
      sw_flush_text();
      if (!judgment_cinematic(*g)) miyoo_hud(r, *g);
      toast(160, 143, 300);
      return;
    }
    sw_target({panel, SW * 2, SH * 2, 2});
    app.draw_bottom();
    if (ask) { draw_ask(); return; }
    if (run && g->state == ST_OVER) hint(160, 40, en() ? "L2 / R2: damage of each move" : "L2 / R2: daño de cada ataque");
    else if (!run && app.scene != SC_TEST && app.scene != SC_SETTINGS && app.scene != SC_CREDITS && app.scene != SC_GOALS && app.scene != SC_RESULT) {
      if (app.scene == SC_MENU) hint(182, 222, "R2: Pokémon");
      else if (app.scene != SC_STARTERS) hint(286, 224, en() ? "R2: details" : "R2: detalles");
    }
    toast(160, 26, 300);
  }
  void hint(float cx, float y, const char* s) {
    const float w = r.text_width(s, 0.32f) + 12;
    rrect(cx - w / 2, y, w, 14, C2D_Color32(28, 38, 62, 255));
    rframe(cx - w / 2, y, w, 14, C2D_Color32(58, 76, 112, 255));
    r.text(s, cx, y + 1, 0.32f, rgb(0x9ae6ff), 1, false);
  }

  static void twice(const uint32_t* s, int h, uint32_t* d) {
    for (int y = 0; y < h; ++y, d += SW * 4) {
      for (int x = 0; x < SW; ++x) d[x * 2] = d[x * 2 + 1] = s[y * SW + x];
      std::memcpy(d + SW * 2, d, SW * 8);
    }
  }
  void show() { out.show(panel); buf ^= 1; panel = panels[buf]; }
  void bmp(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    uint8_t h[54] = {'B', 'M'};
    auto put = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = uint8_t(v >> (8 * i)); };
    put(2, 54 + sizeof panels[0]); put(10, 54); put(14, 40); put(18, SW * 2); put(22, uint32_t(-SH * 2)); h[26] = 1; h[28] = 32;
    std::fwrite(h, 1, 54, f); std::fwrite(panel, 1, sizeof panels[0], f);
    std::fclose(f);
  }
};
}  // namespace ps
using namespace ps;

int main(int argc, char** argv) {
  std::string shots, demo, keys, dir = "save", wav;
  double bot = 0, every = 30;
  int dex = 25, from = 0, level = 0, power = -1;
  bool immortal = false, quick = false, bench = false, orbs = false;
  int runtest = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto v = [&] { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--shots") shots = v();            // headless: pictures of what the display would show
    else if (a == "--bot") bot = std::atof(v());      // the bot plays until this second
    else if (a == "--every") every = std::atof(v());
    else if (a == "--demo") demo = v();         // tour, shop, sheet, upgrades, mode, gacha
    else if (a == "--keys") keys = v();         // presses, 0.5 s apart: udlrabxyLRseV (e: SELECT), '.' waits, '!' takes a picture
    else if (a == "--dex") dex = std::atoi(v());
    else if (a == "--from") from = std::atoi(v());
    else if (a == "--level") level = std::atoi(v());
    else if (a == "--power") power = std::atoi(v());
    else if (a == "--save") dir = v();
    else if (a == "--wav") wav = v();
    else if (a == "--immortal") immortal = true;
    else if (a == "--quick") quick = true;
    else if (a == "--orbs") orbs = true;
    else if (a == "--bench") bench = true;
    else if (a == "--runtest") runtest = std::atoi(v());   // 1: plays, saves the run, plays on; 2: loads it and plays the same
  }
  const bool headless = !shots.empty();
  if (!headless) audio_init("data/snd"); else if (!wav.empty()) audio_init("data/snd", false);
  static MiyooUI ui;
  #ifdef _WIN32
  const char* exe = argv[0];
#else
  const char* exe = "/proc/self/exe";
#endif
  if (!ui.init(dir.c_str(), exe)) { std::printf("the data folder is missing or damaged\n"); audio_quit(); return 1; }
  App& app = ui.app;
  if (bot > 0) { app.auto_level = level; app.auto_mode = quick; app.auto_orbs = orbs; app.auto_power = power; app.auto_hold_over = true; app.set_autotest(dex, immortal, float(from)); }
  if (demo == "tour") app.start_tour();
  if (demo == "shop") app.start_shop_demo();
  if (demo == "sheet") app.start_ficha_demo();
  if (demo == "upgrades") app.start_upgrades_demo();
  if (demo == "mode") app.start_mode_demo(false);
  if (demo == "gacha") app.start_gacha_demo();
  ui.follow();

  if (runtest) {
    Game& g = *ui.g;
    auto play = [&](double until) {
      int n = 0;
      while (g.time < until && g.state != ST_OVER && n < 200000) {
        Input in;
        const int k = int(g.time * 60), leg = k / 97 % 8;
        in.ax = float(std::cos(leg * 0.785)); in.ay = float(std::sin(leg * 0.785));
        if (g.state == ST_LEVELUP) { in.cmd = CMD_CARD; in.arg = int8_t(n % 3); }
        else if (g.state == ST_CHOICE) { const int c = g.me().choice; in.cmd = c == CH_ITEM ? CMD_ITEM : c == CH_POWER ? CMD_POWER : c == CH_EVO ? CMD_EVO : CMD_BOND; in.arg = c == CH_ITEM ? 1 : c == CH_BOND ? 2 : 0; in.moves[1] = 1; }
        else if (g.state == ST_PAUSED) in.cmd = CMD_PAUSE;
        g.step(&in); g.sfx_queue.clear(); ++n;
      }
    };
    if (runtest == 1) {
      ui.save->partner = int16_t(dex);
      ui.new_run(); g.debug_immortal = true;
      play(level ? level : 400);
      const double t0 = plat_time();
      g.state = ST_PAUSED; ui.file.store(false);
      const double t1 = plat_time();
      ui.file.store(true);
      std::printf("saved at t=%.2f lv %d hash %08x, copy %.1f ms, written %.1f ms, %u KB\n", g.time, g.me().level, unsigned(g.state_hash()), (t1 - t0) * 1e3, (plat_time() - t1) * 1e3, unsigned(ui.file.bytes() / 1024));
    } else {
      if (!ui.file.has() || !ui.resume()) { std::printf("no run\n"); std::fflush(stdout); std::_Exit(2); }
      std::printf("loaded t=%.2f lv %d hash %08x\n", g.time, g.me().level, unsigned(g.state_hash()));
    }
    const double from_t = g.time;
    for (int i = 1; i <= 5; ++i) { play(from_t + i * 60); std::printf("  t=%.2f state %d lv %d ko %d enemies %d hash %08x\n", g.time, int(g.state), g.me().level, g.me().kills, g.enemies.n, unsigned(g.state_hash())); }
    std::fflush(stdout);
    std::_Exit(0);
  }
  if (headless) {
    ui.r.sprites.async = false;
    const double t0 = plat_time();
    double tsim = 0, tdraw = 0, wdraw = 0, wsim = 0, next = from;
    int n = 0, shot = 0, last = -1, seen[256] = {}, max_e = 0;
    std::vector<int16_t> rec;
    auto pic = [&](const std::string& name) { ui.bmp(shots + "/" + name + ".bmp"); };
    size_t key = 0;
    while (!app.quit && plat_time() - t0 < 55) {
      if (bot > 0 && (ui.g->time >= bot || ui.g->state == ST_OVER)) break;
      uint32_t hit = 0;
      bool snap = false;
      if (!keys.empty() && n % 30 == 29) {
        if (key >= keys.size()) break;
        static const char* const K = "udlrabxyLRseV";
        static const uint32_t B[] = {B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_L, B_R, B_START, B_SELECT, B_VIEW};
        const char c = keys[key++];
        if (c == '!') snap = true; else if (const char* p = std::strchr(K, c)) hit = B[p - K];
      }
      const double a = plat_time();
      ui.tick(hit, hit);
      if (!wav.empty()) { ui.sound(); const size_t at = rec.size(); rec.resize(at + 1600); audio_mix(&rec[at], 400); audio_mix(&rec[at + 800], 400); }
      const double b = plat_time();
      ui.draw();
      const double c = plat_time();
      ++n; tsim += b - a; tdraw += c - b; wsim = std::max(wsim, b - a); wdraw = std::max(wdraw, c - b); max_e = std::max(max_e, ui.g->enemies.n);
      const bool demo_shot = !demo.empty() && n % 180 == 150, new_choice = bot > 0 && ui.seen_state != last && ui.g->state != ST_PLAYING && seen[ui.seen_state & 255]++ < 2;
      last = ui.seen_state;
      const bool timed = bot > 0 && ui.g->time >= next && ui.g->state == ST_PLAYING;
      if (demo_shot || new_choice || timed || snap) {
        // Let the ground finish painting, then draw the same moment again.
        for (int k = 0; k < 400 && (k < 4 || ui.r.chunks.pending()); ++k) { ui.r.begin_frame(*ui.g); plat_sleep(0.001); }
        char f[64];
        if (timed) next += every;
        if (demo_shot) {
          for (int k = 0; k < 2; ++k) { ui.top = k; ui.draw(); std::snprintf(f, sizeof f, "d%03d_%d_%s", shot, int(app.scene), k ? "top" : "bottom"); pic(f); }
          ui.top = false;
        } else {
          ui.draw(); std::snprintf(f, sizeof f, "%s%03d_t%04d", new_choice ? "c" : "r", shot, int(ui.g->time)); pic(f);
          if (timed && shot % 4 == 0) { ui.map = true; ui.draw(); pic(std::string(f) + "_map"); ui.map = false; }
        }
        ++shot;
      }
    }
    ui.draw(); pic("end");
    if (bot > 0 && ui.g->state == ST_OVER) { ui.top = true; ui.draw(); pic("end_top"); }
    if (!wav.empty()) if (FILE* f = std::fopen(wav.c_str(), "wb")) { std::fwrite(rec.data(), 2, rec.size(), f); std::fclose(f); }
    std::printf("t=%.0f lv=%d ko=%d frames=%d maxEnemies=%d sprites=%d (%u KB) | tick avg %.2f max %.1f ms, draw avg %.2f max %.1f ms\n", ui.g->time, ui.g->me().level, ui.g->me().kills, n, max_e,
                ui.r.sprites.loaded(), unsigned(ui.r.sprites.bytes() / 1024), tsim / n * 1e3, wsim * 1e3, tdraw / n * 1e3, wdraw * 1e3);
    saver3ds::shutdown();
    std::fflush(stdout);
    std::_Exit(0);
  }

  if (!plat_init()) { audio_quit(); return 1; }
  ui.out.start();
  uint32_t prev = 0;
  double last = plat_time(), acc = 0, rep = last, tsim = 0, tdraw = 0, tshow = 0, worst = 0;
  int frames = 0, steps = 0;
  while (!app.quit && !(bench && ui.g->time >= bot)) {
    uint32_t held = 0;
    if (!plat_poll(held)) break;
    uint32_t hit = held & ~prev;
    prev = held;
    const double now = plat_time();
    acc += std::min(0.1, now - last);
    last = now;
    if (acc < kDt) { prev &= ~hit; plat_sleep(std::min(0.004, double(kDt) - acc)); continue; }   // (keep the press for the next step)
    const double t0 = plat_time();
    for (int k = 0; k < 4 && acc >= kDt && !app.quit; ++k) { ui.tick(held, hit); hit = 0; acc -= kDt; ++steps; }
    if (acc > kDt * 2) acc = 0;   // too slow: slow down instead of falling behind
    ui.sound();
    const double t1 = plat_time();
    ui.draw();
    const double t2 = plat_time();
    ui.show();
    const double t3 = plat_time();
    tsim += t1 - t0; tdraw += t2 - t1; tshow += t3 - t2; worst = std::max(worst, t3 - t0); ++frames;
    if (t3 - rep >= 1) ui.r.fps = int(std::lround(frames / (t3 - rep)));
    if (t3 - rep >= 5) {
      std::printf("scene %d t=%4.0f fps %.1f steps/s %.1f | ms: sim %.1f draw %.1f show %.1f worst %.1f | enemies %d proj %d sprites %d (%u KB) late %u\n", int(app.scene), ui.g->time, frames / (t3 - rep),
                  steps / (t3 - rep), tsim / frames * 1e3, tdraw / frames * 1e3, tshow / frames * 1e3, worst * 1e3, ui.g->enemies.n, ui.g->projectiles.n, ui.r.sprites.loaded(),
                  unsigned(ui.r.sprites.bytes() / 1024), unsigned(ui.r.sprites.late_loads));
      std::fflush(stdout);
      rep = t3; frames = steps = 0; tsim = tdraw = tshow = worst = 0;
    }
  }
  ui.suspend(true);   // (closing in the middle of a run keeps it)
  ui.file.finish();
  if (ui.g->dirty && !app.autotest) { ui.save->updated = MiyooUI::now(); saver3ds::save(*ui.save); }
  if (!app.autotest) settings_write(dir.c_str(), ui.st);
  saver3ds::shutdown();
  plat_flush_disk();
  audio_quit();
  ui.out.finish();
  plat_quit();
  std::fflush(stdout);
  std::_Exit(0);   // (the sprite and ground threads never end by themselves)
}
