// main.cpp - PokeSurvivor for the Miyoo Mini: main loop, run menus and HUD.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/bot.h"
#include "core/game.h"
#include "core/i18n.h"
#include "core/mega.h"
#include "core/orbs.h"
#include "core/power.h"
#include "core/diff.h"
#include "core/evo.h"
#include "audio.h"
#include "gfx.h"
#include "menus.h"
#include "platform.h"
#include "render.h"

using namespace ps;

enum Screen { S_MENU, S_RUN, S_OVER };
static Screen screen = S_MENU;
static std::unique_ptr<Game> G;
static int orb_sel = 0, cursor = 0, bond_first = -1, last_menu = -1;
static float menu_t = 0;        // how long the open menu has been up (ignores stray presses)
static double ui_time = 0;
static bool want_quit = false, testing = false;
static double fps_shown = 0;
static uint32_t run_seed = 0;

// The town theme in the menus; in a run, the one the game asks for.
static void update_audio() {
  audio_volume(g_set.music, g_set.sfx);
  audio_music(screen == S_RUN ? int(G->music) : int(MU_VILLAGE));
}
static RunConfig test_cfg;
static void start_run() {
  RunConfig cfg;
  if (testing) cfg = test_cfg; else menus_config(cfg);
  cfg.seed = run_seed ? run_seed : uint32_t(now_ms() / 7) ^ uint32_t(plat_time() * 1e6);
  G->camera.w = SW * 2; G->camera.h = SH * 2; G->camera.calm = g_set.calm;
  G->now_ms = now_ms();
  G->start_run(cfg, testing ? nullptr : &g_save);
  G->camera.w = SW * 2; G->camera.h = SH * 2;
  G->fx.quality = g_set.quality;
  G->fx.dmg_numbers = g_set.dmg_numbers;
  // Ask for this run's Pokemon now, so that they are in memory when they appear.
  for (int t = 0; t < std::min(2, G->ncast); ++t) for (int i = 0; i < G->cast[t].n; ++i) sprite_state(G->cast[t].list[i].dex);
  cursor = 0; last_menu = -1; bond_first = -1; orb_sel = 0;
  screen = S_RUN;
}

// ---------------- menus inside a run ----------------
struct Option { std::string title, sub, tag; uint32_t col = 0x8890a8; };

static const char* item_title(int id) { return id < 0 ? "Nothing" : tr(item_name(id, G->me().dex)); }
static const char* item_text(int id) { return id < 0 ? "Leave it on the ground" : tr(item_desc(id, G->me().dex)); }

static int build_menu(Option* o, const char*& title) {
  Player& p = G->me();
  char b[64];
  if (G->state == ST_PAUSED) {
    title = "Paused";
    o[0] = {"Resume", "", "", 0x5fe08a}; o[1] = {"Give up this run", "", "", 0xff5f6d};
    return 2;
  }
  if (G->state == ST_LEVELUP) {
    title = "Level up!";
    for (int i = 0; i < p.ncards; ++i) {
      const Card& c = p.cards[i];
      Option& q = o[i];
      q = Option();
      if (c.type == CT_NEW) {
        const MoveDef& d = kMoves[c.move];
        q = {tr(d.name), tr(d.desc), "NEW", kTypeColor[d.type]};
      } else if (c.type == CT_UP) {
        const MoveInst& m = p.moves[c.move];
        const char* up = move_next_up_text(m);
        std::snprintf(b, sizeof b, "Lv %d", m.lvl + 1);
        q = {tr(m.name()), up ? tr(up) : "", b, kTypeColor[m.type()]};
      } else if (c.type == CT_EVO) {
        const MoveInst& m = p.moves[c.move];
        EvoInfo e;
        if (move_evo_info(m, p.stats_taken, e)) q = {tr(e.name), tr(e.text), "EVOLVE", 0xffd23f};
        else q = {tr(m.name()), "", "EVOLVE", 0xffd23f};
      } else q = {tr(kLevelStats[c.stat].title), tr(kLevelStats[c.stat].desc), "PASSIVE", 0xb0b8c8};
    }
    return p.ncards;
  }
  if (G->state == ST_CHOICE && p.choice == CH_ITEM) {
    title = "Held item";
    o[0] = {item_title(p.item_next), item_text(p.item_next), "NEW", 0xffe14d};
    o[1] = {item_title(p.item_cur), item_text(p.item_cur), "KEEP", 0x8890a8};
    return 2;
  }
  if (G->state == ST_CHOICE && p.choice == CH_EVO) {
    title = "What? It wants to evolve!";
    for (int i = 0; i < p.evo_nopts; ++i) { const Mon* m = mon_by_dex(p.evo_opts[i]); o[i] = {m ? m->name : "?", "Evolve into this Pokemon", "EVOLVE", 0xffd23f}; }
    o[p.evo_nopts] = {"Not now", "Stay as you are", "", 0x8890a8};
    return p.evo_nopts + 1;
  }
  if (G->state == ST_CHOICE && p.choice == CH_BOND) {
    int8_t loose[4]; int nl, grow;
    const int mode = player_bond_options(p, loose, nl, grow);
    title = mode == 2 && bond_first >= 0 ? "Bond: pick the second move" : "Bond: moves that fire together";
    int n = 0;
    for (int i = 0; i < nl; ++i) if (loose[i] != bond_first) { const MoveInst& m = p.moves[loose[i]]; o[n++] = {tr(m.name()), "", "", kTypeColor[m.type()]}; }
    return n;
  }
  if (G->state == ST_CHOICE && p.choice == CH_POWER) {
    title = "Choose a power";
    for (int i = 0; i < p.npower_opts; ++i) { const PowerInfo& w = kPowerInfo[p.power_opts[i]]; o[i] = {tr(w.name), tr(w.desc), "", w.color}; }
    return p.npower_opts;
  }
  return 0;
}

static void menu_input(Input& in, uint32_t hit) {
  Player& p = G->me();
  Option o[8]; const char* t = "";
  const int n = build_menu(o, t);
  if (!n) return;
  if (hit & B_UP) cursor = (cursor + n - 1) % n;
  if (hit & B_DOWN) cursor = (cursor + 1) % n;
  cursor = std::min(cursor, n - 1);
  if (G->state == ST_PAUSED && (hit & (B_START | B_B))) { in.cmd = CMD_PAUSE; return; }
  if (menu_t < 0.35f && G->state != ST_PAUSED) return;
  if (G->state == ST_LEVELUP && (hit & B_X)) { in.cmd = CMD_REROLL; menu_t = 0; return; }
  if (!(hit & B_A)) return;
  in.arg = int8_t(cursor);
  if (G->state == ST_PAUSED) { in.cmd = cursor == 0 ? CMD_PAUSE : CMD_QUIT; return; }
  if (G->state == ST_LEVELUP) { in.cmd = CMD_CARD; menu_t = 0; return; }
  if (p.choice == CH_ITEM) { in.cmd = CMD_ITEM; in.arg = cursor == 0; }
  if (p.choice == CH_EVO) in.cmd = CMD_EVO;
  if (p.choice == CH_POWER) in.cmd = CMD_POWER;
  if (p.choice == CH_BOND) {
    int8_t loose[4]; int nl, grow, pick = -1, k = 0;
    const int mode = player_bond_options(p, loose, nl, grow);
    for (int i = 0; i < nl; ++i) if (loose[i] != bond_first && k++ == cursor) pick = loose[i];
    if (mode == 2 && bond_first < 0) { bond_first = pick; cursor = 0; return; }
    in.cmd = CMD_BOND;
    if (mode == 2) { in.moves[0] = int8_t(bond_first); in.moves[1] = int8_t(pick); in.arg = 2; }
    else { in.moves[0] = int8_t(pick); in.arg = 1; }
    bond_first = -1;
  }
  menu_t = 0;
}

static void draw_menu() {
  Option o[8]; const char* title = "";
  const int n = build_menu(o, title);
  if (!n) return;
  vgrad_dark();
  const int h = G->state == ST_PAUSED || !o[0].sub[0] ? 24 : 42, gap = 4;
  int y = std::max(34, (SH - n * (h + gap)) / 2 + 8);
  text(title, SW / 2, y - 27, 0xffe680, text_w(title, 1) < SW - 10 ? 1 : 0, 1);
  for (int i = 0; i < n; ++i, y += h + gap) {
    const bool on = i == cursor;
    rect(12, y, SW - 24, h, on ? 0x343c66 : 0x1c2038);
    rect(12, y, 5, h, o[i].col);
    frame(12, y, SW - 24, h, on ? 0xffffff : 0x4a5278);
    text(o[i].title.c_str(), 24, y + 5, 0xffffff);
    if (!o[i].tag.empty()) text(o[i].tag.c_str(), SW - 20, y + 5, o[i].col, 0, 2);
    if (h > 30) text_wrap(o[i].sub.c_str(), 24, y + 17, SW - 50, 0xb8c0dc, 2);
  }
  if (G->state == ST_LEVELUP) {
    const Player& p = G->me();
    const bool can = p.rerolls < 1 + p.reroll_bonus;
    text(can ? "A: choose   X: reroll" : "A: choose", SW / 2, SH - 13, 0xb8c0dc, 0, 1);
  }
}

// ---------------- HUD ----------------
static uint32_t shade_for_slot(int type) { const uint32_t c = kTypeColor[type]; return (c >> 1) & 0x7f7f7f; }
static void centre(const char* s, int y, uint32_t c) {
  if (text_w(s) < SW - 90) text(s, SW / 2, y, c, 0, 1);
  else text_wrap(s, 45, y, SW - 90, c, 2);
}
// What is going on: rift, Eternatus, Arceus, hordes.
static void draw_status() {
  char b[160], t[16];
  int y = 46;
  if (G->rift.arena) {
    mmss(rift_time_left(*G), t, sizeof t);
    std::snprintf(b, sizeof b, "RIFT   %s", t); centre(b, y, 0xd9c2ff); y += 12;
    if (G->rboss.on && G->rboss.state == 4) { centre("Hide behind a pillar, tree or rock!", y, 0xffe14d); y += 12; }
    else if (G->rboss.on && G->rboss.cast_name[0]) { centre(tr(G->rboss.cast_name), y, kTypeColor[G->rboss.type]); y += 12; }
  }
  if (eterna_on(*G) && G->eterna.st == 2) {
    const auto& e = G->eterna;
    const Enemy* q = G->enemy_by_id(e.boss_id);
    std::snprintf(b, sizeof b, "Phase %d%s", int(e.phase), e.ult == 1 ? ": break the Eternal Core!" : e.stun_t > 0 ? ": stunned, hit it!" : q && q->immune ? ": break the cores!" : "");
    centre(b, y, 0xffd6e0); y += 12;
    if (const char* c = eterna_cast_name(*G)) { centre(tr(c), y, 0xff8a9a); y += 12; }
  }
  if (G->events.cur == EVN_HORDE || G->events.cur == EVN_GOLD) {
    const int left = std::max(0, int(std::ceil(G->events.cur_dur - G->events.cur_t)));
    if (G->events.cur == EVN_GOLD) std::snprintf(b, sizeof b, "GOLDEN HOUR  %d s", left);
    else std::snprintf(b, sizeof b, "%s HORDE  %d s", tr(kTypeName[G->events.horde_type]), left);
    if (G->banner_t <= 0) centre(b, y, G->events.cur == EVN_GOLD ? 0xffd23f : kTypeColor[G->events.horde_type]);
  }
  const auto& j = G->judg;
  if (j.phase == 1) {
    if (j.ct < 5.2f) rect(0, 0, SW, SH, 0x0a0602, clamp(j.ct / 1.1f, 0.0f, 1.0f) * 0.85f);
    if (j.ct > 1.3f && j.ct < 4.8f) {
      text("THE JUDGMENT", SW / 2, 92, 0xffd25e, 1, 1); text("OF ARCEUS", SW / 2, 116, 0xffd25e, 1, 1);
      if (j.ct > 2.9f) text("Your time is up...", SW / 2, 144, 0xf3e2b0, 0, 1);
    }
    if (j.can_skip && j.ct < 9.1f) text("A: skip", SW - 6, SH - 34, 0xf3e2b0, 0, 2);
  } else if (j.phase == 2) {
    mmss(j.arena_t, t, sizeof t);
    if (j.open && j.ahp_max > 0) {
      text(j.won ? "ARCEUS DEFEATED!" : "ARCEUS", SW / 2, 26, 0xfff3c8, 0, 1);
      rect(59, 38, 202, 5, 0x101428); rect(60, 39, int(200 * clamp(j.ahp / j.ahp_max, 0.0f, 1.0f)), 3, kTypeColor[j.plate]);
    } else if (j.can_win) { std::snprintf(b, sizeof b, "JUDGMENT %s   Legends %d/%d", t, j.downs, kQuickLegends); centre(b, y, 0xffd25e); }
    else { std::snprintf(b, sizeof b, "JUDGMENT %s   Bosses %d", t, j.downs); centre(b, y, 0xffd25e); }
  }
}

static void draw_hud() {
  const Player& p = G->me();
  char b[96];
  rect(0, 0, SW, 4, 0x101428);
  rect(0, 0, int(float(SW) * clamp(p.xp / std::max(1.0f, p.xp_next), 0.0f, 1.0f)), 3, 0x5fc8ff);
  // Health.
  rect(4, 7, 92, 11, 0x101428);
  const float k = clamp(p.hp / p.max_hp, 0.0f, 1.0f);
  rect(5, 8, int(90 * k), 9, k > 0.5f ? 0x3fb860 : k > 0.25f ? 0xe0a020 : 0xe04040);
  std::snprintf(b, sizeof b, "%d/%d", int(std::ceil(p.hp)), int(p.max_hp));
  text(b, 50, 7, 0xffffff, 0, 1);
  std::snprintf(b, sizeof b, "Lv %d", p.level);
  text(b, 4, 20, 0xffe680);
  mmss(float(G->time), b, sizeof b);
  text(b, SW / 2, 5, 0xffffff, 1, 1);
  std::snprintf(b, sizeof b, "KO %d", p.kills);
  text(b, SW - 4, 7, 0xffffff, 0, 2);
  std::snprintf(b, sizeof b, "$ %d", p.coins);
  text(b, SW - 4, 18, 0xffd23f, 0, 2);
  if (g_set.fps) { std::snprintf(b, sizeof b, "%.0f fps", fps_shown); text(b, SW - 4, 30, 0x9fffb0, 0, 2); }
  // Boss.
  for (const Enemy& e : G->enemies) if (e.boss && !e.dead && !e.arceus) {
    const Mon* m = mon_by_dex(e.dex);
    text(e.eterna ? "ETERNATUS ETERNAMAX" : m ? m->name : "Boss", SW / 2, 26, 0xffcb3d, 0, 1);
    rect(79, 38, 162, 5, 0x101428);
    rect(80, 39, int(160 * clamp(e.hp / e.max_hp, 0.0f, 1.0f)), 3, 0xff5f3d);
    break;
  }
  draw_status();
  if (G->banner_t > 0 && G->banner[0]) {
    const float a = std::fmin(1.0f, G->banner_t * 2);
    rect(0, 50, SW, 28, 0, 0.45f * a);
    char s[256];
    std::snprintf(s, sizeof s, "%s", tr(G->banner));
    if (text_w(s) < SW - 16) text(s, SW / 2, 58, 0xffffff, 0, 1, a);
    else text_wrap(s, 8, 52, SW - 16, 0xffffff, 2);
  }
  // Moves (L/R to switch) and orbs (A to use).
  const int sw = 62;
  for (int s = 0; s < p.nslots; ++s) {
    const int x = 4 + s * (sw + 2), y = SH - 19;
    const MoveInst& m = p.moves[p.slots[s][0]];
    const bool on = s == p.active_slot;
    rect(x, y, sw, 15, on ? shade_for_slot(m.type()) : 0x1c2038, on ? 1 : 0.8f);
    rect(x, y, 3, 15, kTypeColor[m.type()]);
    const float cd = m.get(MS_CD) > 0 ? clamp(m.t / m.get(MS_CD), 0.0f, 1.0f) : 0;
    if (on) rect(x + 3, y + 13, int(float(sw - 3) * (1 - cd)), 2, 0xffffff, 0.8f);
    if (on) frame(x, y, sw, 15, 0xffffff);
    std::snprintf(b, sizeof b, "%s", tr(m.name()));
    while (b[0] && text_w(b) > sw - 7) b[std::strlen(b) - 1] = 0;
    text(b, x + 5, y + 2, 0xffffff);
    if (p.slot_n[s] > 1) { std::snprintf(b, sizeof b, "+%d", p.slot_n[s] - 1); text(b, x + sw - 2, y - 9, 0xff8ad8, 0, 2); }
  }
  int ox = SW - 12;
  for (int i = 3; i >= 0; --i) if (p.orb_id[i] >= 0) {
    ellipse(float(ox), float(SH - 32), 7, 7, i == orb_sel ? 0xffffff : 0x101428); ellipse(float(ox), float(SH - 32), 5.5f, 5.5f, kOrbs[p.orb_id[i]].col);
    std::snprintf(b, sizeof b, "%d", p.orb_n[i]); text(b, ox + 2, SH - 34, 0xffffff);
    ox -= 17;
  }
  if (power_ready(p)) text("Y: POWER", SW - 4, SH - 52, 0xffd23f, 0, 2);
  else if (mega_ready(p)) text("Y: MEGA", SW - 4, SH - 52, 0xc47bff, 0, 2);
}

// ---------------- end of a run ----------------
static void draw_over() {
  vgrad_dark();
  const RunSummary& s = G->summary;
  char b[120], t[16];
  text(s.victory ? "Arceus defeated!" : "Run over", SW / 2, 22, s.victory ? 0x5fe08a : 0xff8a96, 1, 1);
  mmss(s.time, t, sizeof t);
  int y = 54;
  auto line = [&](uint32_t c) { text(b, SW / 2, y, c, 0, 1); y += 15; };
  std::snprintf(b, sizeof b, "Time %s%s     Level %d", t, s.record ? " (record!)" : "", s.level); line(0xffffff);
  std::snprintf(b, sizeof b, "Defeated %d     Bosses %d", s.kills, s.bosses); line(0xffffff);
  std::snprintf(b, sizeof b, "Coins +%d", s.coins); line(0xffd23f);
  if (s.t1 || s.t10) { std::snprintf(b, sizeof b, "Tickets +%d     x10 tickets +%d", s.t1, s.t10 + s.win_t10); line(0xd9a6ff); }
  if (s.m_gained > 0) { std::snprintf(b, sizeof b, "Mastery +%d", int(s.m_gained)); line(0x9ae6ff); }
  if (s.unlocked > 0) { std::snprintf(b, sizeof b, "%s difficulty unlocked!", tr(kDiffName[s.unlocked])); line(0x5fe08a); }
  for (int i = 0; i < std::min(3, s.ncaught); ++i) {
    const Mon* m = mon_by_dex(s.caught_dex[i]);
    std::snprintf(b, sizeof b, "%s%s", m ? m->name : "?", s.caught_new[i] ? " joined you!" : " caught again"); line(0xffe680);
  }
  text("A: play again    B: menu", SW / 2, 208, 0xffe680, 0, 1);
}

// ---------------- one logic step ----------------
static void tick(uint32_t held, uint32_t hit, Bot* bot) {
  ui_time += kDt; menu_t += kDt;
  notices_tick(kDt);
  if (!bot && (screen == S_MENU || (screen == S_RUN && G->state != ST_PLAYING)) && (hit & (B_UP | B_DOWN | B_LEFT | B_RIGHT))) audio_play("hover");
  if (screen == S_MENU) {
    const MenuAction a = menus_tick(held, hit);
    if (a == MA_PLAY) start_run();
    if (a == MA_QUIT) want_quit = true;
    return;
  }
  if (screen == S_OVER) {
    if (menu_t < 0.6f) return;
    if (hit & (B_A | B_START)) start_run();
    else if (hit & (B_B | B_MENU)) { menus_home(); screen = S_MENU; }
    return;
  }
  if (hit & B_SELECT) g_set.fps = !g_set.fps;
  Input in;
  const int menu = G->state == ST_LEVELUP ? 1 : G->state == ST_PAUSED ? 2 : G->state == ST_CHOICE ? 10 + G->me().choice : 0;
  if (menu != last_menu) { last_menu = menu; menu_t = 0; cursor = 0; bond_first = -1; }
  if (bot) bot->decide(*G, in);
  else if (menu) menu_input(in, hit);
  else {
    float x = float(!!(held & B_RIGHT)) - float(!!(held & B_LEFT)), y = float(!!(held & B_DOWN)) - float(!!(held & B_UP));
    if (x != 0 && y != 0) { x *= 0.7071f; y *= 0.7071f; }
    in.ax = x; in.ay = y;
    if (hit & B_L) in.cycle = -1;
    if (hit & B_R) in.cycle = 1;
    auto next_orb = [&] { for (int k = 1; k <= 4; ++k) if (G->me().orb_id[(orb_sel + k) & 3] >= 0) { orb_sel = (orb_sel + k) & 3; break; } };
    if (G->me().orb_id[orb_sel] < 0) next_orb();
    if (hit & B_B) next_orb();
    if (hit & (B_START | B_MENU)) in.cmd = CMD_PAUSE;
    else if ((hit & B_A) && G->judg.phase == 1) in.cmd = CMD_SKIP;
    else if (hit & B_Y) in.cmd = CMD_MEGA;
    else if ((hit & B_A) && G->me().orb_id[orb_sel] >= 0) { in.cmd = CMD_ORB; in.arg = int8_t(orb_sel); }
  }
  static int clock_t = 0;
  if (++clock_t % 60 == 0) G->now_ms = now_ms();
  G->step(&in);
  for (const SfxEvent& e : G->sfx_queue) audio_game(e);
  if (testing) { if (G->state == ST_OVER || G->state == ST_UI) { screen = S_OVER; menu_t = 0; } return; }
  // Save at the end, and tickets or new Pokemon as soon as a menu stops the action.
  if (G->state == ST_OVER || G->state == ST_UI) { screen = S_OVER; menu_t = 0; G->dirty = false; save_now(); }
  else if (G->dirty && G->state != ST_PLAYING) { G->dirty = false; save_now(); }
}

static void draw() {
  if (screen == S_MENU) { menus_draw(); notices_draw(); sprites_end_frame(); return; }
  render_world(*G);
  if (screen == S_OVER) draw_over();
  else {
    draw_hud();
    if (G->state != ST_PLAYING) draw_menu();
  }
  notices_draw();
  sprites_end_frame();
}

static void write_bmp(const char* path) {
  FILE* f = std::fopen(path, "wb");
  if (!f) return;
  uint8_t h[54] = {'B', 'M'};
  auto put = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = uint8_t(v >> (8 * i)); };
  put(2, 54 + SW * SH * 4); put(10, 54); put(14, 40); put(18, SW); put(22, uint32_t(-SH)); h[26] = 1; h[28] = 32;
  std::fwrite(h, 1, 54, f);
  std::fwrite(g_px, 4, SW * SH, f);
  std::fclose(f);
}

int main(int argc, char** argv) {
  const char* shots = nullptr;
  double bot_secs = 0, every = 30;
  const char* save_dir = "save";
  const char* wav = nullptr;
  bool immortal = false, bench = false, menus_only = false, real = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const char* v = i + 1 < argc ? argv[i + 1] : "";
    if (a == "--shots") { shots = v; ++i; }
    else if (a == "--bot") { bot_secs = std::atof(v); ++i; }
    else if (a == "--every") { every = std::atof(v); ++i; }
    else if (a == "--dex") { test_cfg.dex = std::atoi(v); ++i; }
    else if (a == "--from") { test_cfg.demo_time = uint16_t(std::atoi(v)); ++i; }
    else if (a == "--level") { test_cfg.demo_level = uint8_t(std::atoi(v)); ++i; }
    else if (a == "--quick") test_cfg.mode = 1;
    else if (a == "--save") { save_dir = v; ++i; }
    else if (a == "--wav") { wav = v; ++i; }   // (with --shots: also records the sound)
    else if (a == "--menus") menus_only = true;
    else if (a == "--real") real = true;   // (bot run through the real save)
    else if (a == "--seed") { run_seed = uint32_t(std::atoi(v)); ++i; }
    else if (a == "--immortal") immortal = true;
    else if (a == "--bench") bench = true;   // the bot plays on the real screen
  }
  if (!shots) audio_init("snd");
  else if (wav) audio_init("snd", false);
  if (!pack_load("assets.pak")) return 1;
  i18n_set(LANG_EN);
  render_init();
  G = std::make_unique<Game>();
  menus_init(save_dir);
  test_cfg.judged = 1;
  testing = (shots || bench) && !real;
  if (real && !g_save.partner) menus_debug_open(1);
  if (real) std::printf("before: coins %d tickets %d owned %d runs %d partner %d\n", int(g_save.coins), int(g_save.t1), g_save.owned_count(), int(g_save.stats.runs), int(g_save.partner));
  G->debug_immortal = immortal;
  Bot bot;
  bot.init(run_seed ? run_seed : 1);

  if (shots) {   // headless: the bot plays and we save pictures and timings
    sprites_set_sync(true);
    if (menus_only) {
      for (int i = 0; menus_debug_open(i); ++i) { menus_draw(); write_bmp((std::string(shots) + "/screen" + char('a' + i) + ".bmp").c_str()); }
      return 0;
    }
    start_run();
    const double t_begin = plat_time();
    std::vector<int16_t> rec;
    double next = 0, tsim = 0, tdraw = 0, wsim = 0, wdraw = 0;
    int n = 0, max_e = 0, max_p = 0, last = 0, seen[20] = {};
    const double guard = bot_secs * 60 * 4;
    while (screen == S_RUN && G->time < bot_secs && n < guard && plat_time() - t_begin < 55) {
      const double t0 = plat_time();
      tick(0, 0, &bot);
      if (wav) {   // one frame of sound per step
        update_audio();
        const size_t at = rec.size();
        rec.resize(at + 800 * 2);
        audio_mix(&rec[at], 400); audio_mix(&rec[at + 800], 400);
      }
      const double t1 = plat_time();
      draw();
      const double t2 = plat_time();
      tsim += t1 - t0; tdraw += t2 - t1; wsim = std::max(wsim, t1 - t0); wdraw = std::max(wdraw, t2 - t1); ++n;
      max_e = std::max(max_e, G->enemies.n); max_p = std::max(max_p, G->projectiles.n);
      const int m = G->state == ST_LEVELUP ? 1 : G->state == ST_CHOICE ? 10 + G->me().choice : 0;
      char f[300];
      if (m && m != last && seen[m]++ < 2) { std::snprintf(f, sizeof f, "%s/menu%d_%d.bmp", shots, m, seen[m]); write_bmp(f); }
      last = m;
      if (G->time >= next && !m) { std::snprintf(f, sizeof f, "%s/t%04d.bmp", shots, int(G->time)); write_bmp(f); next += every; }
    }
    draw(); write_bmp((std::string(shots) + "/end.bmp").c_str());
    if (wav) if (FILE* f = std::fopen(wav, "wb")) { std::fwrite(rec.data(), 2, rec.size(), f); std::fclose(f); }
    std::printf("t=%.0f sprites=%d lv=%d ko=%d bosses=%d frames=%d maxEnemies=%d maxProj=%d late=%d\nsim avg %.3f max %.2f ms, draw avg %.3f max %.2f ms\n", G->time, sprites_loaded(),
                G->me().level, G->me().kills, G->me().bosses, n, max_e, max_p, g_rs.late_chunks, tsim / n * 1e3, wsim * 1e3, tdraw / n * 1e3, wdraw * 1e3);
    return 0;
  }

  if (!plat_init()) { audio_quit(); return 1; }
  if (bench) start_run();
  uint32_t prev = 0;
  double last = plat_time(), acc = 0, rep = last;
  double tsim = 0, tdraw = 0, tshow = 0, worst = 0;
  int frames = 0, steps = 0;
  while (!want_quit) {
    uint32_t held = 0;
    if (!plat_poll(held)) break;
    uint32_t hit = held & ~prev;
    prev = held;
    const double now = plat_time();
    acc += std::min(0.1, now - last);
    last = now;
    if (acc < kDt) { prev &= ~hit; plat_sleep(std::min(0.004, double(kDt) - acc)); continue; }   // (keep the press for the next step)
    const double t0 = plat_time();
    for (int k = 0; k < 4 && acc >= kDt; ++k) { tick(held, hit, bench ? &bot : nullptr); hit = 0; acc -= kDt; ++steps; }
    if (acc > kDt * 2) acc = 0;   // too slow: slow down instead of falling behind
    update_audio();
    const double t1 = plat_time();
    draw();
    const double t2 = plat_time();
    plat_present(g_px);
    const double t3 = plat_time();
    tsim += t1 - t0; tdraw += t2 - t1; tshow += t3 - t2; worst = std::max(worst, t3 - t0); ++frames;
    if (t3 - rep >= 5) {
      fps_shown = frames / (t3 - rep);
      std::printf("t=%4.0f fps %.1f steps/s %.1f | ms: sim %.1f draw %.1f show %.1f worst %.1f | enemies %d proj %d fx %d late %d\n", G->time, fps_shown,
                  steps / (t3 - rep), tsim / frames * 1e3, tdraw / frames * 1e3, tshow / frames * 1e3, worst * 1e3, G->enemies.n, G->projectiles.n,
                  G->fx.count(), g_rs.late_chunks);
      std::fflush(stdout);
      rep = t3; frames = steps = 0; tsim = tdraw = tshow = worst = 0;
    }
  }
  plat_quit();
  audio_quit();
  return 0;
}
