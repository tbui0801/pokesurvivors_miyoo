#include "menus.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "core/diff.h"
#include "core/gacha.h"
#include "core/i18n.h"
#include "core/mastery.h"
#include "core/mega.h"
#include "core/mons.h"
#include "core/moves.h"
#include "core/progress.h"
#include "core/save_io.h"
#include "core/upgrades.h"
#include "audio.h"
#include "gfx.h"
#include "platform.h"
#include "render.h"

using namespace ps;

Save g_save;
Settings g_set;

namespace {
std::string dir;
enum Scr { SC_STARTER, SC_HOME, SC_PLAY, SC_BOX, SC_UPG, SC_GACHA, SC_RESULTS, SC_MISSIONS, SC_ACH, SC_SHOP, SC_OPTIONS, SC_PICK };
struct Frame { Scr s; int cur; };
std::vector<Frame> stack;
float ui_t = 0;

struct Row { std::string title, sub, right; uint32_t col = 0x8890a8; float bar = -1; bool dim = false; };
struct Pick { std::string title; std::vector<Row> rows; std::function<void(int)> done; bool stay = false; } pick;

int banner = 1;
PullResult pulls[100];
int npulls = 0, shown_pulls = 0;
Rng ui_rng;
std::string toast;
float toast_t = 0;

Frame& top() { return stack.back(); }
void open(Scr s) { stack.push_back({s, 0}); ui_t = 0; audio_play("click"); }
void back() { if (stack.size() > 1) stack.pop_back(); ui_t = 0; }
void say(const std::string& s, const char* sound = "error") { toast = s; toast_t = 2.5f; audio_play(sound); }
std::string num(int64_t v) { return std::to_string(v); }
const Mon& mon(int dex) { const Mon* m = mon_by_dex(dex); return m ? *m : kDex[0]; }

void draw_mon(int dex, bool shiny, float x, float y, float scale, bool walk = false, bool known = true) {
  Animator a;
  a.init(dex, 1, shiny);
  a.base = a.cur = int8_t(walk ? anim_name(dex, A_WALK) : A_IDLE);
  const AnimMeta* m = anim_meta(dex, a.cur, false);
  if (m) {
    int total = 0;
    for (int i = 0; i < m->n; ++i) total += kAnimDur[m->dur + i];
    int t = total ? int(ui_t * 60) % total : 0;
    for (int i = 0; i < m->n && t >= kAnimDur[m->dur + i]; ++i) { t -= kAnimDur[m->dur + i]; a.frame = int16_t((i + 1) % m->n); }
  }
  if (known) draw_anim(a, x, y, 0, 1, 0, scale);
  else { text("?", int(x), int(y) - 22, 0x4a5278, 1, 1); }
}

void background() {
  for (int y = 0; y < SH; ++y) rect(0, y, SW, 1, uint32_t(22 + y / 10) << 16 | uint32_t(26 + y / 5) << 8 | uint32_t(56 + y / 4));
}
void header(const char* title) {
  rect(0, 0, SW, 24, 0x101428);
  text(title, 8, 2, 0xffe680, text_w(title, 1) < 190 ? 1 : 0);
  const std::string c = "$ " + num(g_save.coins), t = "T " + num(g_save.t1) + "  x10 " + num(g_save.t10);
  text(c.c_str(), SW - 6, 1, 0xffd23f, 0, 2);
  text(t.c_str(), SW - 6, 12, 0xd9a6ff, 0, 2);
}
void footer(const char* s) { rect(0, SH - 14, SW, 14, 0x101428); text(s, SW / 2, SH - 13, 0xb8c0dc, 0, 1); }

void draw_list(const std::vector<Row>& rows, int cur) {
  bool subs = false;
  for (const Row& r : rows) subs = subs || !r.sub.empty() || r.bar >= 0;
  const int h = subs ? 32 : 19, gap = 2, vis = (SH - 14 - 28) / (h + gap);
  const int first = clamp(cur - vis / 2, 0, std::max(0, int(rows.size()) - vis));
  int y = 28;
  for (int i = first; i < std::min(int(rows.size()), first + vis); ++i, y += h + gap) {
    const Row& r = rows[size_t(i)];
    const bool on = i == cur;
    rect(6, y, SW - 14, h, on ? 0x343c66 : 0x1c2038);
    rect(6, y, 4, h, r.col);
    if (on) frame(6, y, SW - 14, h, 0xffffff);
    text(r.title.c_str(), 16, y + 4, r.dim ? 0x8088a0 : 0xffffff);
    if (!r.right.empty()) text(r.right.c_str(), SW - 14, y + 4, r.dim ? 0x8088a0 : 0xffe680, 0, 2);
    if (subs && r.bar < 0) text_wrap(r.sub.c_str(), 16, y + 18, SW - 34, 0xa8b0cc, 1);
    if (r.bar >= 0) {
      text_wrap(r.sub.c_str(), 16, y + 16, SW - 34, 0xa8b0cc, 1);
      rect(16, y + h - 4, SW - 34, 2, 0x101428);
      rect(16, y + h - 4, int(float(SW - 34) * clamp(r.bar, 0.0f, 1.0f)), 2, 0x5fe08a);
    }
  }
  if (int(rows.size()) > vis) {
    const int H = SH - 14 - 28, bh = std::max(10, H * vis / int(rows.size()));
    rect(SW - 5, 28 + (H - bh) * first / std::max(1, int(rows.size()) - vis), 3, bh, 0x8890a8);
  }
}
bool list_keys(int n, uint32_t rep) {
  int& c = top().cur;
  if (n <= 0) { c = 0; return false; }
  if (rep & B_UP) c = (c + n - 1) % n;
  if (rep & B_DOWN) c = (c + 1) % n;
  c = clamp(c, 0, n - 1);
  return true;
}

// ---------------- upgrades ----------------
constexpr int kUpRows = UP_COUNT + 2;   // + Mega Stone and the four cards
int up_max(int i) { return i < UP_COUNT ? kUpgrades[i].max : i == UP_COUNT ? kMegaUpMax : 1; }
int up_lvl(int dex, int i) { return i < UP_COUNT ? g_save.pupg[dex][i] : i == UP_COUNT ? g_save.pmega[dex] : g_save.pfour[dex]; }
int up_cost(int i, int l) { return i < UP_COUNT ? upgrade_cost(i, l) : i == UP_COUNT ? mega_up_cost(l) : kFourUpCost; }

std::vector<Row> upgrade_rows() {
  std::vector<Row> v;
  const int d = g_save.partner;
  for (int i = 0; i < kUpRows; ++i) {
    const int l = up_lvl(d, i), m = up_max(i);
    Row r;
    r.title = i < UP_COUNT ? tr(kUpgrades[i].name) : i == UP_COUNT ? "Mega Stone" : "Fourth card";
    r.sub = i < UP_COUNT ? tr(kUpgrades[i].unit) : i == UP_COUNT ? (has_mega(d) ? "Better odds of finding its Mega Stone" : "This Pokemon has no Mega Evolution") : "4 cards per level later in a run";
    r.right = l >= m ? "MAX" : "Lv " + num(l) + "/" + num(m) + "   $" + num(up_cost(i, l));
    r.dim = l < m && g_save.coins < up_cost(i, l);
    r.col = l >= m ? 0x5fe08a : 0xffcb3d;
    if (l > 0 && i == UP_START) {
      const int cur = move_start_for(d, g_save.pstart[d], true, tm_taught_bits(g_save, d));
      r.sub = std::string("Starts with ") + tr(kMoves[cur].name) + "  (A: change)";
    }
    if (l > 0 && i == UP_BAN) r.sub += "  (Y: choose moves)";
    v.push_back(r);
  }
  return v;
}
void pick_start_move() {
  static int16_t opts[256];
  const int d = g_save.partner, n = move_start_choices(d, opts, 256, tm_taught_bits(g_save, d));
  pick = Pick();
  pick.title = "Starting move";
  for (int i = 0; i < n; ++i) pick.rows.push_back({tr(kMoves[opts[i]].name), tr(kMoves[opts[i]].desc), "", kTypeColor[kMoves[opts[i]].type]});
  pick.done = [d](int i) { g_save.pstart[d] = opts[i]; save_now(); };
  open(SC_PICK);
}
void pick_bans() {
  static int16_t opts[256];
  const int d = g_save.partner, n = move_pool_for_dex(d, mon(d).types, opts, 256, tm_taught_bits(g_save, d));
  pick = Pick();
  pick.title = "Banned moves";
  pick.stay = true;
  auto fill_rows = [d, n] {
    pick.rows.clear();
    for (int i = 0; i < n; ++i) {
      bool b = false;
      for (int k = 0; k < 3; ++k) b = b || g_save.pban[d][k] == opts[i];
      pick.rows.push_back({tr(kMoves[opts[i]].name), tr(kMoves[opts[i]].desc), b ? "BANNED" : "", kTypeColor[kMoves[opts[i]].type]});
    }
  };
  fill_rows();
  pick.done = [d, fill_rows](int i) {
    for (int k = 0; k < 3; ++k) if (g_save.pban[d][k] == opts[i]) { g_save.pban[d][k] = -1; fill_rows(); save_now(); return; }
    for (int k = 0; k < std::min<int>(3, g_save.pupg[d][UP_BAN]); ++k) if (g_save.pban[d][k] < 0) { g_save.pban[d][k] = opts[i]; fill_rows(); save_now(); return; }
    say("No free bans: remove one first");
  };
  open(SC_PICK);
}

// ---------------- shop ----------------
struct ShopRow { int item = -1, tm = -1; };
std::vector<ShopRow> shop_list() {
  std::vector<ShopRow> v;
  for (int i = 0; i < BAG_COUNT; ++i) v.push_back({i, -1});
  char day[9];
  shop_day(now_ms(), day);
  int daily[kShopDaily];
  const int n = shop_daily(g_save, day, daily);
  for (int i = 0; i < n; ++i) v.push_back({-1, daily[i]});
  for (int i = 0; i < kTmCount; ++i) if (g_save.tms[i] > 0) {
    bool have = false;
    for (int k = 0; k < n; ++k) have = have || daily[k] == i;
    if (!have) v.push_back({-1, i});
  }
  return v;
}
std::vector<Row> shop_rows() {
  std::vector<Row> v;
  for (const ShopRow& q : shop_list()) {
    Row r;
    if (q.item >= 0) {
      const ShopItemDef& d = kShopItems[q.item];
      r = {tr(d.name), tr(d.desc), "x" + num(g_save.bag[q.item]) + "   $" + num(d.price), 0x5fc8ff};
      r.dim = g_save.coins < d.price;
    } else {
      const MoveDef& m = kMoves[kTms[q.tm].move];
      const bool ok = tm_can_learn(g_save, g_save.partner, q.tm), known = tm_natural(g_save.partner, q.tm) || tm_taught(g_save, g_save.partner, q.tm);
      r = {std::string("TM ") + tr(m.name), std::string(mon(g_save.partner).name) + (known ? " already knows it" : ok ? " can learn it" : " cannot learn it"),
           "x" + num(g_save.tms[q.tm]) + "   $" + num(tm_price(q.tm)), kTypeColor[m.type]};
      r.dim = g_save.coins < tm_price(q.tm);
    }
    v.push_back(r);
  }
  return v;
}
void shop_use(const ShopRow& q) {
  const int d = g_save.partner;
  if (q.tm >= 0) {
    if (tm_teach(g_save, d, q.tm)) { say(std::string(mon(d).name) + " learned " + tr(kMoves[kTms[q.tm].move].name) + "!", "legend"); save_now(); }
    else say(g_save.tms[q.tm] > 0 ? "It cannot learn that move" : "You do not have that TM");
    return;
  }
  if (g_save.bag[q.item] <= 0) { say("You do not have any"); return; }
  pick = Pick();
  if (q.item == BAG_MINT) {
    static const char* const ST[NS_COUNT] = {"Attack", "Sp. Atk", "Defense", "Sp. Def", "Speed"};
    pick.title = "Choose a nature";
    for (int i = 0; i < kNatureCount; ++i) {
      const NatureDef& n = kNatures[i];
      pick.rows.push_back({nature_name(i), n.up >= 0 && n.up != n.down ? std::string("+10% ") + ST[n.up] + "   -10% " + ST[n.down] : "No changes", i == nature_of(g_save, d) ? "NOW" : "", 0x5fe08a});
    }
    pick.done = [d](int i) { if (i != nature_of(g_save, d) && bag_take(g_save, BAG_MINT)) { nature_set(g_save, d, i, now_ms()); save_now(); } };
  } else {
    static int slots[3];
    const int item = q.item, n = abil_choices(g_save, d, item == BAG_CAPH, slots);
    if (!n) { say("There is no other ability to pick"); return; }
    pick.title = "Choose an ability";
    for (int i = 0; i < n; ++i) pick.rows.push_back({abil_name(abil_slots(d)[slots[i]]), slots[i] == 2 ? "Hidden ability" : "", "", 0xc47bff});
    pick.done = [d, item](int i) { if (bag_take(g_save, item)) { abil_set(g_save, d, slots[i], now_ms()); save_now(); } };
  }
  open(SC_PICK);
}

// ---------------- partner box ----------------
std::vector<int16_t> box;
void fill_box() {
  box.clear();
  for (int i = 0; i < kDexCount; ++i) if (g_save.owns(kDex[i].dex)) box.push_back(kDex[i].dex);
}

std::vector<Row> rows_of(Scr s) {
  std::vector<Row> v;
  switch (s) {
    case SC_HOME: {
      const int pend = progress_pending(g_save, now_ms());
      v = {{"Play", "", "", 0x5fe08a}, {"Partner", "", num(g_save.owned_count()) + "/" + num(kDexCount), 0x5fc8ff}, {"Upgrades", "", "", 0xffcb3d},
           {"Gacha", "", "", 0xc47bff}, {"Missions", "", pend ? num(pend) + " ready!" : "", 0xff8ad8}, {"Achievements", "", "", 0xffe14d},
           {"Shop", "", "", 0x7fe0ff}, {"Options", "", "", 0x8890a8}, {"Exit", "", "", 0xff5f6d}};
      break;
    }
    case SC_PLAY: {
      const int d = g_save.mode_unlocked(g_set.diff) ? g_set.diff : 0;
      v = {{"Start!", mon(g_save.partner).name, "", 0x5fe08a},
           {"Length", g_set.play_mode ? "Eternatus at 13 min, Arceus at 20: it can be beaten" : "Eternatus at 20 min, Arceus at 30: survive", g_set.play_mode ? "< Quick >" : "< Normal >", 0x5fc8ff},
           {"Difficulty", d == 0 ? "Beat Eternatus to unlock the next one" : "Tougher foes, better rewards", std::string("< ") + tr(kDiffName[d]) + " >", kDiffColor[d]}};
      break;
    }
    case SC_UPG: v = upgrade_rows(); break;
    case SC_SHOP: v = shop_rows(); break;
    case SC_PICK: v = pick.rows; break;
    case SC_MISSIONS: {
      progress_ensure(g_save, now_ms());
      for (int i = 0; i < 5; ++i) {
        const Mission& m = i < 3 ? g_save.daily[i] : g_save.weekly[i - 3];
        if (m.def < 0) continue;
        char t[200];
        mission_text(m, t, sizeof t);
        const Reward& w = kMissions[m.def].reward;
        std::string rw = "$" + num(w.coins) + (w.t1 ? "  T " + num(w.t1) : "") + (w.t10 ? "  x10 " + num(w.t10) : "");
        v.push_back({tr(t), std::string(i < 3 ? "Daily   " : "Weekly   ") + num(std::min(m.prog, m.goal)) + "/" + num(m.goal) + "   " + rw,
                     m.claimed ? "DONE" : mission_done(m) ? "A: CLAIM" : "", mission_done(m) ? 0x5fe08au : 0xff8ad8u, float(m.prog) / float(std::max(1, m.goal)), m.claimed});
      }
      break;
    }
    case SC_ACH:
      for (int i = 0; i < kAchCount; ++i) {
        const int val = ach_value(g_save, i), goal = std::max(1, int(kAch[i].goal));
        const bool got = i < 256 && g_save.ach[i] != 0;
        v.push_back({tr(kAch[i].name), tr(kAch[i].desc), got ? "DONE" : num(std::min(val, goal)) + "/" + num(goal), got ? 0xffd23fu : 0x4a5278u, float(val) / float(goal), !got});
      }
      break;
    case SC_OPTIONS:
      v = {{"Damage numbers", "", g_set.dmg_numbers ? "< On >" : "< Off >"}, {"Less screen shake", "", g_set.calm ? "< On >" : "< Off >"},
           {"Music", "", "< " + num(g_set.music) + "% >"}, {"Sounds", "", "< " + num(g_set.sfx) + "% >"},
           {"Show FPS", "", g_set.fps ? "< On >" : "< Off >"}, {"Effects", "", g_set.quality == 0 ? "< Low >" : g_set.quality == 2 ? "< High >" : "< Medium >"}};
      break;
    default: break;
  }
  return v;
}

void new_partner(int dex) {
  g_save.starter = g_save.partner = int16_t(dex);
  save_grant_dex(g_save, dex, FROM_STARTER, now_ms());
  if (!g_save.created) g_save.created = now_ms();
  progress_check_ach(g_save, now_ms());
  save_now();
}
constexpr int kExtraStarter = 25;
int starter_count() { return kStarterCount + 1; }
int starter_dex(int i) { return i < kStarterCount ? kStarters[i].dex : kExtraStarter; }

void draw_grid(int n, int cur, int cols, int cw, int ch, int y0, int vis_rows, const std::function<void(int, int, int, bool)>& cell) {
  const int rows = (n + cols - 1) / cols, first = clamp(cur / cols - vis_rows / 2, 0, std::max(0, rows - vis_rows));
  const int x0 = (SW - cols * cw) / 2;
  for (int i = first * cols; i < std::min(n, (first + vis_rows) * cols); ++i) {
    const int x = x0 + (i % cols) * cw, y = y0 + (i / cols - first) * ch;
    rect(x + 1, y + 1, cw - 2, ch - 2, i == cur ? 0x343c66 : 0x1c2038);
    if (i == cur) frame(x + 1, y + 1, cw - 2, ch - 2, 0xffffff);
    cell(i, x + cw / 2, y + ch, i == cur);
  }
}
void grid_keys(int n, int cols, uint32_t rep) {
  int& c = top().cur;
  if (rep & B_LEFT) c--;
  if (rep & B_RIGHT) c++;
  if (rep & B_UP) c -= cols;
  if (rep & B_DOWN) c += cols;
  if (rep & B_L) c -= cols * 4;
  if (rep & B_R) c += cols * 4;
  c = clamp(c, 0, std::max(0, n - 1));
}
}  // namespace

int64_t now_ms() {
  // The original Mini has no clock: never go back before the last save.
  const int64_t t = int64_t(std::time(nullptr)) * 1000;
  return std::max<int64_t>(t, g_save.updated + 1);
}

void save_now() {
  g_save.updated = now_ms();
  if (!save_write_file(dir.c_str(), g_save)) { std::printf("could not write the save in %s\n", dir.c_str()); say("Could not save!"); }
  settings_write(dir.c_str(), g_set);
  plat_flush_disk();
}

void menus_init(const char* d) {
  dir = d;
  plat_mkdir(d);
  settings_read(d, g_set);
  if (g_set.quality < 0) g_set.quality = 1;
  const int r = save_read_file(d, g_save);
  std::printf("save: %s\n", r == 0 ? "new" : r == 1 ? "loaded" : "loaded from the backup");
  ui_rng.reseed(uint32_t(std::time(nullptr)) ^ uint32_t(plat_time() * 1e6));
  if (r == 0) new_save(g_save, "Player", now_ms());
  progress_ensure(g_save, now_ms());
  menus_home();
}

void menus_home() {
  stack.clear();
  open(g_save.partner && g_save.owns(g_save.partner) ? SC_HOME : SC_STARTER);
}

void menus_config(RunConfig& c) {
  const int d = g_save.partner;
  c.dex = d;
  c.shiny = g_save.partner_shiny && g_save.owns_shiny(d);
  c.mode = uint8_t(g_set.play_mode);
  c.diff = uint8_t(g_save.mode_unlocked(g_set.diff) ? g_set.diff : 0);
  for (int k = 0; k < UP_COUNT; ++k) c.upgrades[k] = g_save.pupg[d][k];
  c.mega_up = g_save.pmega[d];
  c.four_up = g_save.pfour[d] > 0;
  for (int k = 0; k < 4; ++k) c.pbind[k] = g_save.pbind[d][k];
  for (int k = 0; k < 3; ++k) c.pban[k] = g_save.pban[d][k];
  c.pstart = g_save.pstart[d];
  c.pmove2 = g_save.pmove2[d];
  c.aura = mastery_has(g_save.mastery[d], MT_AURA);
  c.nature = int8_t(nature_of(g_save, d));
  c.abil = int16_t(abil_of(g_save, d).id);
  c.taught = tm_taught_bits(g_save, d);
  c.judged = g_save.stats.judged;
  for (int k = 0; k <= kMaxDex; ++k) if (g_save.legends[k]) c.legends_beaten[k >> 3] |= uint8_t(1 << (k & 7));
}

MenuAction menus_tick(uint32_t held, uint32_t hit) {
  static uint32_t prev = 0;
  static float hold = 0;
  uint32_t rep = hit;
  const uint32_t dirs = held & (B_UP | B_DOWN | B_LEFT | B_RIGHT | B_L | B_R);
  if (dirs && dirs == prev) { hold += kDt; if (hold > 0.35f) { rep |= dirs; hold -= 0.07f; } } else hold = 0;
  prev = dirs;
  ui_t += kDt;
  if (toast_t > 0) toast_t -= kDt;
  const Scr s = top().s;
  int& cur = top().cur;
  if ((hit & (B_B | B_MENU)) && stack.size() > 1) { back(); audio_play("back"); return MA_NONE; }
  if (s == SC_STARTER) {
    grid_keys(starter_count(), 7, rep);
    if (hit & B_A) { new_partner(starter_dex(cur)); menus_home(); say(std::string(mon(g_save.partner).name) + " joins you!", "confirm"); }
    if (hit & B_MENU) return MA_QUIT;
    return MA_NONE;
  }
  if (s == SC_BOX) {
    grid_keys(int(box.size()), 7, rep);
    if (box.empty()) return MA_NONE;
    const int d = box[size_t(cur)];
    if (hit & B_A) { g_save.partner = int16_t(d); g_save.partner_shiny = g_save.partner_shiny && g_save.owns_shiny(d); save_now(); back(); say(std::string(mon(d).name) + " is your partner", "confirm"); }
    else if ((hit & B_X) && g_save.owns_shiny(d)) g_save.partner_shiny = !g_save.partner_shiny;
    return MA_NONE;
  }
  if (s == SC_GACHA) {
    if (rep & (B_LEFT | B_L)) banner = gacha_prev(banner);
    if (rep & (B_RIGHT | B_R)) banner = gacha_next(banner);
    int n = 0; bool t10 = false;
    if (hit & B_A) { n = 10; t10 = g_save.t10 > 0; }
    if (hit & B_X) n = 1;
    if (n) {
      npulls = gacha_pull(g_save, n, banner, t10, ui_rng, now_ms(), pulls);
      if (!npulls) say("Not enough tickets");
      else { g_save.stats.pulls = std::max(g_save.stats.pulls, 0); progress_check_ach(g_save, now_ms()); save_now(); open(SC_RESULTS); shown_pulls = 0; audio_play("ball"); }
    }
    return MA_NONE;
  }
  if (s == SC_RESULTS) {
    if (shown_pulls < npulls && shown_pulls < int(ui_t * 8) + 1) {
      const PullResult& r = pulls[shown_pulls++];
      if (r.shiny || r.rarity >= 5) audio_play(r.shiny ? "shiny" : "legend");
      else { char b[16]; std::snprintf(b, sizeof b, "burst_%d", int(r.rarity)); audio_play(b, 0.6f); }
    }
    if (hit & B_A) back();
    return MA_NONE;
  }

  const std::vector<Row> rows = rows_of(s);
  if (!list_keys(int(rows.size()), rep)) return MA_NONE;
  const bool a = hit & B_A, lr = rep & (B_LEFT | B_RIGHT);
  switch (s) {
    case SC_HOME:
      if (hit & B_START) return MA_PLAY;
      if (a) switch (cur) {
        case 0: open(SC_PLAY); break;
        case 1: fill_box(); open(SC_BOX); for (size_t i = 0; i < box.size(); ++i) if (box[i] == g_save.partner) top().cur = int(i); break;
        case 2: open(SC_UPG); break;
        case 3: open(SC_GACHA); break;
        case 4: open(SC_MISSIONS); break;
        case 5: open(SC_ACH); break;
        case 6: open(SC_SHOP); break;
        case 7: open(SC_OPTIONS); break;
        default: return MA_QUIT;
      }
      break;
    case SC_PLAY:
      if ((a && cur == 0) || (hit & B_START)) return MA_PLAY;
      if ((a || lr) && cur == 1) g_set.play_mode ^= 1;
      if ((a || lr) && cur == 2) {
        const int step = rep & B_LEFT ? 2 : 1;
        for (int i = 0; i < 3; ++i) { g_set.diff = (g_set.diff + step) % 3; if (g_save.mode_unlocked(g_set.diff)) break; }
      }
      break;
    case SC_UPG: {
      const int d = g_save.partner, l = up_lvl(d, cur);
      if (cur == UP_BAN && l > 0 && (hit & B_Y)) { pick_bans(); break; }
      if (!a) break;
      if (l >= up_max(cur)) { if (cur == UP_START) pick_start_move(); break; }
      if (cur == UP_COUNT && !has_mega(d)) { say("It has no Mega Evolution"); break; }
      if (g_save.coins < up_cost(cur, l)) { say("Not enough coins"); break; }
      g_save.coins -= up_cost(cur, l);
      audio_play("buy");
      if (cur < UP_COUNT) g_save.pupg[d][cur]++; else if (cur == UP_COUNT) g_save.pmega[d]++; else g_save.pfour[d] = 1;
      progress_check_ach(g_save, now_ms());
      save_now();
      break;
    }
    case SC_MISSIONS: {
      const bool weekly = cur >= 3;
      const int i = weekly ? cur - 3 : cur;
      if (a && progress_claim(g_save, i, weekly, now_ms())) { say("Reward claimed!", "coin"); save_now(); }
      else if ((hit & B_X) && !weekly) { if (progress_reroll(g_save, i, now_ms())) save_now(); else say("Only one change per day"); }
      break;
    }
    case SC_SHOP: {
      const std::vector<ShopRow> list = shop_list();
      const ShopRow q = list[size_t(cur)];
      if (a) {
        char day[9];
        shop_day(now_ms(), day);
        const ShopBuy r = q.item >= 0 ? shop_buy_item(g_save, q.item) : shop_buy_tm(g_save, q.tm, day);
        say(r == BUY_OK ? "Bought! X: use it on your partner" : r == BUY_NO_COINS ? "Not enough coins" : r == BUY_FULL ? "You cannot carry more" : "Not for sale today", r == BUY_OK ? "buy" : "error");
        if (r == BUY_OK) save_now();
      } else if (hit & B_X) shop_use(q);
      break;
    }
    case SC_PICK:
      if (a) { const int i = cur; const bool stay = pick.stay; auto fn = pick.done; if (!stay) back(); fn(i); }
      break;
    case SC_OPTIONS:
      if (a || lr) {
        if (cur == 0) g_set.dmg_numbers = !g_set.dmg_numbers;
        if (cur == 1) g_set.calm = !g_set.calm;
        if (cur == 2 || cur == 3) {
          int& v = cur == 2 ? g_set.music : g_set.sfx;
          v = rep & B_LEFT ? std::max(0, v - 10) : v >= 100 ? (a ? 0 : 100) : std::min(100, v + 10);
          audio_volume(g_set.music, g_set.sfx);
          audio_play("select");
        }
        if (cur == 4) g_set.fps = !g_set.fps;
        if (cur == 5) g_set.quality = (g_set.quality + (rep & B_LEFT ? 2 : 1)) % 3;
        settings_write(dir.c_str(), g_set);
      }
      break;
    default: break;
  }
  return MA_NONE;
}

void menus_draw() {
  background();
  const Scr s = top().s;
  const int cur = top().cur;
  char b[200];
  switch (s) {
    case SC_STARTER:
      text("Choose your first partner", SW / 2, 5, 0xffe14d, 0, 1);
      draw_grid(starter_count(), cur, 7, 44, 46, 20, 4, [&](int i, int x, int y, bool on) { draw_mon(starter_dex(i), false, float(x), float(y - 10), 1, on); });
      std::snprintf(b, sizeof b, "%s   -   A: choose", mon(starter_dex(cur)).name);
      footer(b);
      break;
    case SC_BOX: {
      header("Partner");
      draw_grid(int(box.size()), cur, 7, 44, 42, 26, 3, [&](int i, int x, int y, bool on) {
        const int d = box[size_t(i)];
        draw_mon(d, on ? g_save.partner_shiny && g_save.owns_shiny(d) : false, float(x), float(y - 8), 1, on);
        if (g_save.owns_shiny(d)) text("*", x + 13, y - 41, 0x9ae6ff);
        if (d == g_save.partner) rect(x - 20, y - 4, 40, 2, 0x5fe08a);
      });
      if (!box.empty()) {
        const int d = box[size_t(cur)];
        const Mon& m = mon(d);
        rect(4, 156, SW - 8, 66, 0x1c2038); rect(4, 156, SW - 8, 2, kTypeColor[m.types[0]]);
        std::snprintf(b, sizeof b, "#%d %s", m.num, m.name); text(b, 10, 161, 0xffffff);
        text(tr(kTypeName[m.types[0]]), 170, 161, kTypeColor[m.types[0]]);
        if (m.types[1] >= 0) text(tr(kTypeName[m.types[1]]), 240, 161, kTypeColor[m.types[1]]);
        std::snprintf(b, sizeof b, "HP %d  Atk %d%%  SpA %d%%  Def %d  SpD %d  Spd %d", int(m.hp), int(m.pa * 100 + 0.5f), int(m.sa * 100 + 0.5f), int(m.df), int(m.sd), int(m.spd)); text(b, 10, 176, 0xb8c0dc);
        std::snprintf(b, sizeof b, "%s   %s", nature_name(nature_of(g_save, d)), abil_name(abil_of(g_save, d).id)); text(b, 10, 191, 0xffe680);
        std::snprintf(b, sizeof b, "Mastery %d   Runs %d   %s", int(g_save.mastery[d]), int(g_save.pused[d]), tr(kRarityName[m.rarity])); text(b, 10, 206, kRarityColor[m.rarity]);
        footer(g_save.owns_shiny(d) ? "A: choose   X: shiny on/off   B: back" : "A: choose   L/R: jump   B: back");
      }
      break;
    }
    case SC_GACHA: {
      header("Gacha");
      const BannerDef& bn = gacha_banner(banner);
      for (int y = 28; y < 176; ++y) { const int k = (y - 28) * 2 / 148; rect(10, y, SW - 20, 1, bn.color[std::min(2, k)], 0.8f); }
      std::snprintf(b, sizeof b, "< %s >", tr(bn.name)); text(b, SW / 2, 34, 0xffffff, 1, 1);
      int16_t f[3];
      const int n = gacha_featured(banner, f);
      for (int i = 0; i < n; ++i) { ellipse(float(80 + i * 80), 136, 26, 9, 0, 0.35f); draw_mon(f[i], false, float(80 + i * 80), 138, 1, true); }
      int have, total;
      gacha_dex_of(g_save, banner, have, total);
      std::snprintf(b, sizeof b, "Collected %d/%d     5-star guaranteed in %d", have, total, std::max(1, int(kPity5 - g_save.pity[banner]))); text(b, SW / 2, 158, 0xffffff, 0, 1);
      text(g_save.t10 > 0 ? "A: pull 10  (one x10 ticket)" : "A: pull 10  (10 tickets)", SW / 2, 184, g_save.t10 > 0 || g_save.t1 >= 10 ? 0xffe680 : 0x8088a0, 0, 1);
      text("X: pull 1  (1 ticket)", SW / 2, 200, g_save.t1 > 0 ? 0xffe680 : 0x8088a0, 0, 1);
      footer("Tickets come from chests, bosses and missions");
      break;
    }
    case SC_RESULTS: {
      header("You got...");
      const int shown = std::min(npulls, int(ui_t * 8) + 1), cols = npulls > 1 ? 5 : 1;
      for (int i = 0; i < shown; ++i) {
        const PullResult& r = pulls[i];
        const int cw = 62, x = SW / 2 - cols * cw / 2 + (i % cols) * cw, y = (npulls > 1 ? 30 : 80) + (i / 5) * 96;
        rect(x + 1, y, cw - 2, 92, 0x1c2038); frame(x + 1, y, cw - 2, 92, kRarityColor[r.rarity]);
        draw_mon(r.dex, r.shiny, float(x + cw / 2), float(y + 56), 1, true);
        std::snprintf(b, sizeof b, "%s", mon(r.dex).name);
        while (b[0] && text_w(b) > cw - 4) b[std::strlen(b) - 1] = 0;
        text(b, x + cw / 2, y + 62, kRarityColor[r.rarity], 0, 1);
        if (r.shiny) text("SHINY!", x + cw / 2, y + 76, 0x9ae6ff, 0, 1);
        else if (r.is_new) text("NEW", x + cw / 2, y + 76, 0x5fe08a, 0, 1);
        else { std::snprintf(b, sizeof b, "+$%d", r.refund); text(b, x + cw / 2, y + 76, 0xffd23f, 0, 1); }
      }
      footer("A: continue");
      break;
    }
    case SC_HOME: {
      header("PokeSurvivor");
      const std::vector<Row> rows = rows_of(s);
      int y = 30;
      for (int i = 0; i < int(rows.size()); ++i, y += 21) {
        const Row& r = rows[size_t(i)];
        rect(8, y, 170, 19, i == cur ? 0x343c66 : 0x1c2038); rect(8, y, 4, 19, r.col);
        if (i == cur) frame(8, y, 170, 19, 0xffffff);
        text(r.title.c_str(), 20, y + 4, 0xffffff);
        text(r.right.c_str(), 172, y + 4, 0xffe680, 0, 2);
      }
      const Mon& m = mon(g_save.partner);
      ellipse(248, 140, 36, 12, 0, 0.35f);
      const float bh = body_height(g_save.partner);
      draw_mon(g_save.partner, g_save.partner_shiny, 248, 144, bh > 90 ? 1.0f : 2.0f, true);
      text(m.name, 248, 158, 0xffffff, 0, 1);
      char t[16];
      mmss(float(g_save.stats.best_time), t, sizeof t);
      std::snprintf(b, sizeof b, "Best %s", t); text(b, 248, 176, 0xb8c0dc, 0, 1);
      std::snprintf(b, sizeof b, "Runs %d", int(g_save.stats.runs)); text(b, 248, 190, 0xb8c0dc, 0, 1);
      footer("A: select   START: play now");
      break;
    }
    default: {
      static const char* const T[] = {"", "", "Play", "", "Upgrades", "", "", "Missions", "Achievements", "Kecleon Shop", "Options", ""};
      std::string t = s == SC_PICK ? pick.title : s == SC_UPG ? std::string("Upgrades: ") + mon(g_save.partner).name : T[s];
      header(t.c_str());
      draw_list(rows_of(s), cur);
      footer(s == SC_MISSIONS ? "A: claim   X: swap a daily   B: back" : s == SC_SHOP ? "A: buy   X: use on partner   B: back" : s == SC_UPG ? "A: buy   B: back" : s == SC_ACH ? "B: back" : "A: select   B: back");
      break;
    }
  }
  if (toast_t > 0) {
    const int w = std::min(SW - 8, text_w(toast.c_str()) + 20);
    rect(SW / 2 - w / 2, 104, w, 22, 0x101428); frame(SW / 2 - w / 2, 104, w, 22, 0xffe680);
    text(toast.c_str(), SW / 2, 109, 0xffffff, 0, 1);
  }
}

// ---------------- notices: missions and achievements ----------------
static float notice_t = 0;
void notices_tick(float dt) {
  if (!g_notices.n) { notice_t = 0; return; }
  notice_t += dt;
  if (notice_t > 2.8f) { g_notices.pop(); notice_t = 0; }
}
void notices_draw() {
  if (!g_notices.n) return;
  const Notice& n = g_notices.q[0];
  const int y = int(-34 + 38 * std::min(1.0f, std::min(notice_t * 5, (2.8f - notice_t) * 5)));
  rect(50, y, SW - 100, 32, 0x101428, 0.94f); frame(50, y, SW - 100, 32, 0xffd23f);
  std::string t = tr(n.title), u = tr(n.sub);
  while (text_w(t.c_str()) > SW - 112) t.pop_back();
  while (text_w(u.c_str()) > SW - 112) u.pop_back();
  text(t.c_str(), SW / 2, y + 4, 0xffe680, 0, 1);
  text(u.c_str(), SW / 2, y + 17, 0xffffff, 0, 1);
}

bool menus_debug_open(int i) {
  static const Scr L[] = {SC_STARTER, SC_HOME, SC_PLAY, SC_BOX, SC_UPG, SC_GACHA, SC_RESULTS, SC_MISSIONS, SC_ACH, SC_SHOP, SC_OPTIONS, SC_PICK};
  if (i >= int(sizeof L / sizeof *L)) return false;
  if (!g_save.partner) { new_partner(4); g_save.t1 = 40; g_save.coins = 5000; }
  stack.clear();
  open(SC_HOME);
  if (L[i] == SC_BOX || L[i] == SC_RESULTS) { npulls = gacha_pull(g_save, 10, 1, false, ui_rng, now_ms(), pulls); fill_box(); }
  if (L[i] == SC_PICK) pick_start_move();
  else if (L[i] != SC_HOME) open(L[i]);
  ui_t = 3; toast_t = 0;
  return true;
}
