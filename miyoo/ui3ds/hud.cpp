// hud.cpp - the 3DS's bottom screen during a run, folded over the world: same pieces and colours, smaller.
#include "hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/i18n.h"
#include "core/mega.h"
#include "core/orbs.h"
#include "core/power.h"
#include "core/util.h"

using namespace ps;

void miyoo_hud(Renderer& r, Game& g) {
  const Player& p = g.me();
  const float now = float(g.time);
  char b[128];
  const uint32_t tcol = p.mon && p.mon->types[0] >= 0 ? kTypeColor[p.mon->types[0]] : 0x4fd1ff;
  // Experience, level and health.
  const float xk = clamp(p.xp / std::fmax(1.0f, p.xp_next), 0.0f, 1.0f);
  C2D_DrawRectSolid(0, 0, 0, 320, 4, C2D_Color32(4, 8, 16, 220));
  if (xk > 0) { C2D_DrawRectangle(0, 0, 0, 320 * xk, 4, rgb(0x2a7fd4), rgb(0x4fd1ff), rgb(0x2a7fd4), rgb(0x4fd1ff)); C2D_DrawRectSolid(0, 0, 0, 320 * xk, 1, rgbf(0xffffff, 0.35f)); }
  C2D_DrawCircleSolid(17, 20, 0, 13, C2D_Color32(0, 0, 0, 120));
  C2D_DrawCircleSolid(17, 19, 0, 13, rgb(mix(tcol, 0xffffff, 0.15f)));
  C2D_DrawCircleSolid(17, 19, 0, 11, rgb(mix(0x101828, tcol, 0.28f)));
  std::snprintf(b, sizeof b, "%d", p.level);
  r.text(b, 17, 11, 0.45f, rgb(0xffcb3d), 1);
  const float HX = 34, HY = 8, HW = 108, HH = 11, hk = clamp(p.hp / std::fmax(1.0f, p.max_hp), 0.0f, 1.0f);
  const uint32_t hc = hk > 0.5f ? 0x4fe08a : hk > 0.25f ? 0xffcb3d : 0xff5f6d;
  rrect(HX - 1, HY - 1, HW + 2, HH + 2, C2D_Color32(0, 0, 0, 170));
  rrect(HX, HY, HW, HH, C2D_Color32(30, 38, 58, 255));
  if (hk > 0) {
    rgrad(HX, HY, std::fmax(2.0f, HW * hk), HH, rgb(mix(hc, 0xffffff, 0.25f)), rgb(mix(hc, 0x000000, 0.25f)));
    C2D_DrawRectSolid(HX + 1, HY + 1, 0, std::fmax(0.0f, HW * hk - 2), 2, rgbf(0xffffff, 0.28f));
    if (hk < 0.25f) rframe(HX - 1, HY - 1, HW + 2, HH + 2, rgbf(0xff5f6d, 0.5f + 0.5f * std::sin(now * 8)));
  }
  std::snprintf(b, sizeof b, "%d / %d", int(std::ceil(p.hp)), int(jsround(p.max_hp)));
  r.text(b, HX + HW / 2, HY, 0.34f, C2D_Color32(255, 255, 255, 250), 1);
  {
    static const char* const LBL[BS_COUNT] = {"ATK", "ATK", "AT.E", "VEL", "DEF", "REG"};
    static const uint32_t COL[BS_COUNT] = {0xff6b4d, 0xff6b4d, 0xc47bff, 0x7fe0ff, 0xb0b8c8, 0x5fe08a};
    float bx = HX;
    for (int k = 0; k < BS_COUNT; ++k) {
      if (p.buffs[k].n <= 0) continue;
      std::snprintf(b, sizeof b, "%s×%d", LBL[k], p.buffs[k].n);
      const float w = r.text_width(b, 0.3f) + 6;
      if (bx + w > 150) break;
      rrect(bx, 21, w, 10, rgb(mix(0x0a0e18, COL[k], 0.3f), 210));
      r.text(b, bx + 3, 20, 0.3f, rgb(COL[k]), 0, false);
      bx += w + 2;
    }
  }
  // Clock, knocked out and coins.
  char t[16];
  mmss(now, t, sizeof t);
  const float cw = std::fmax(46.0f, r.text_width(t, 0.5f) + 10);
  rgrad(316 - cw, 7, cw, 18, C2D_Color32(36, 46, 72, 235), C2D_Color32(18, 24, 40, 235));
  rframe(316 - cw, 7, cw, 18, rgbf(0xffffff, 0.12f));
  r.text(t, 312, 8, 0.5f, C2D_Color32(255, 255, 255, 245), 2);
  std::snprintf(b, sizeof b, "%d", p.coins);
  float x = 311 - cw - r.text_width(b, 0.36f);
  r.text(b, x, 10, 0.36f, rgb(0xffd23f));
  if (r.ui_icon[1] >= 0) { x -= 13; C2D_DrawImageAt(r.icons.image(r.ui_icon[1]), std::floor(x), 9, 0); }
  std::snprintf(b, sizeof b, "KO %d", p.kills);
  r.text(b, x - 6, 10, 0.36f, rgb(0xeaf2ff), 2);

  // Minimap.
  const float MW = 100, MH = 68, MX = 320 - MW - 5, MY = 240 - MH - 5;
  rframe(MX - 2, MY - 2, MW + 4, MH + 4, C2D_Color32(58, 76, 112, 255));
  r.minimap.draw(g, r, MX, MY, MW, MH, now);
  corners(MX - 2, MY - 2, MW + 4, MH + 4, rgbf(0xffd23f, 0.85f));

  // Moves.
  const float S = 32, GAP = 4, X0 = 6, Y0 = 203;
  for (int i = 0; i < p.nslots; ++i) {
    const float sx = X0 + i * (S + GAP), y = Y0;
    const bool act = i == p.active_slot, bond = p.slot_n[i] > 1;
    const MoveInst& m0 = p.moves[p.slots[i][0]];
    const uint32_t tc = kTypeColor[m0.type()], edge = bond ? 0xff8ad8 : act ? 0xffcb3d : mix(tc, 0x1c2438, 0.45f);
    if (act) rrect(sx - 2, y - 2, S + 4, S + 4, rgbf(edge, 0.22f + 0.12f * std::sin(now * 4)));
    rgrad(sx, y, S, S, rgb(mix(0x1c2438, tc, act ? 0.42f : 0.2f), act ? 255 : 215), rgb(mix(0x0e1424, tc, act ? 0.14f : 0.06f), act ? 255 : 215));
    rframe(sx, y, S, S, rgb(edge));
    for (int j = 0; j < p.slot_n[i]; ++j) {
      const MoveInst& m = p.moves[p.slots[i][j]];
      const int ic = r.move_icon[m.def];
      const float k = bond ? 0.75f : 1.25f, ix = bond ? sx + 3 + (j % 2) * 14 : sx + 6, iy = bond ? y + 1 + (j / 2) * 10 : y + 2;
      if (ic >= 0) C2D_DrawImageAt(r.icons.image(ic), ix, iy, 0, nullptr, k, k);
      if (m.kind() != K_ORBIT && act) {
        const float cd = clamp(m.t / std::fmax(0.05f, m.get(MS_CD) * p.cd_mul), 0.0f, 1.0f);
        if (cd > 0) C2D_DrawRectSolid(ix, iy, 0, 16 * k, 16 * k * cd, C2D_Color32(0, 0, 0, 120));
      }
    }
    std::snprintf(b, sizeof b, i18n_lang() == LANG_ES ? "%sNv%d" : "%sLv%d", m0.evolved ? "★" : "", m0.lvl);
    r.text(b, sx + S / 2, y + S - 11, 0.3f, rgb(m0.evolved ? 0xffd23f : 0xeaf2ff), 1);
  }
  float ly = Y0 - 16;
  if (p.nslots) {
    const MoveInst& m = p.moves[p.slots[p.active_slot][0]];
    const uint32_t mc = kTypeColor[m.type()];
    const float nw = std::fmin(150.0f, r.text_width(m.name(), 0.36f) + 10);
    rrect(X0, ly, nw, 12, rgb(mix(0x0e1424, mc, 0.22f), 225));
    rframe(X0, ly, nw, 12, rgbf(mc, 0.6f));
    r.text_fit(m.name(), X0 + 5, ly, nw - 8, 0.36f, rgb(mix(mc, 0xffffff, 0.35f)), true);
    ly -= 14;
  }
  // Orbs: A uses the chosen one, B goes to the next.
  if (orb_count(p) > 0) {
    const float cdk = clamp(p.orb_cd / kOrbCd, 0.0f, 1.0f), O = 18;
    for (int i = 0; i < kOrbSlots; ++i) {
      const int id = p.orb_id[i];
      if (id < 0) continue;
      const float ox = 154 + (i & 1) * 23, oy = 199 + (i >> 1) * 21;
      const bool sel = i == r.orb_sel;
      rgrad(ox, oy, O, O, rgb(mix(0x1a2240, kOrbs[id].col, 0.18f)), C2D_Color32(10, 14, 26, 235));
      rframe(ox - 1, oy - 1, O + 2, O + 2, sel ? rgb(0xffd23f) : rgbf(kOrbs[id].col, 0.6f));
      r.draw_orb(id, ox + O / 2, oy + O / 2, O * 0.32f);
      if (cdk > 0) C2D_DrawRectSolid(ox, oy, 0, O, O * cdk, C2D_Color32(0, 0, 0, 120));
      if (p.orb_n[i] > 1) { std::snprintf(b, sizeof b, "×%d", p.orb_n[i]); r.text(b, ox + O + 1, oy + O - 9, 0.3f, rgb(0xeaf2ff), 2); }
      if (sel) r.text("A", ox + 1, oy - 1, 0.3f, rgb(0xffd23f), 0);
    }
  }
  // Tags, upwards: Mega Evolution, power, held item, altar, orbs in use, weather.
  auto tag = [&](const char* s, uint32_t col, float k, float a) {   // k: how full its bar is (-1: none)
    const float w = std::fmin(170.0f, r.text_width(s, 0.32f) + 8);
    C2D_DrawRectSolid(X0, ly, 0, w, 11, C2D_Color32(8, 12, 22, 190));
    if (k >= 0) C2D_DrawRectSolid(X0 + 1, ly + 1, 0, (w - 2) * k, 9, rgbf(col, 0.4f));
    r.text_fit(s, X0 + 4, ly, w - 6, 0.32f, rgbf(k >= 0 ? 0xffffff : col, a));
    ly -= 12;
  };
  const float pulse = 0.65f + 0.35f * std::sin(now * 6);
  if (p.item >= 0 && is_mega_stone(p.item)) {
    if (p.mega >= 0) { std::snprintf(b, sizeof b, p.mega_plus_on ? "%s + · %d s" : "%s · %d s", kMegas[p.mega].mon.name, int(std::ceil(p.mega_t))); tag(b, 0xc47bff, clamp(p.mega_t / mega_boost(p.mega).time, 0.0f, 1.0f), 1); }
    else if (p.mega_cd > 0) { std::snprintf(b, sizeof b, "Megaevolución: recarga %d s", int(std::ceil(p.mega_cd))); tag(b, 0x6e50aa, 1 - clamp(p.mega_cd / kMegaCooldown, 0.0f, 1.0f), 1); }
    else tag("Y: ¡Megaevolucionar!", 0xffd23f, -1, pulse);
  }
  if (p.epower >= 0) {
    const PowerInfo& pi = kPowerInfo[p.epower];
    const float left = p.epower == PWK_MEGA ? p.mega_t : p.power_t;
    if (p.power_on) { std::snprintf(b, sizeof b, "%s · %d s", tr(pi.name), int(std::ceil(left))); tag(b, pi.color, clamp(left / pi.dur, 0.0f, 1.0f), 1); }
    else if (p.power_cd > 0) { std::snprintf(b, sizeof b, tr("%s: recarga %d s"), tr(pi.name), int(std::ceil(p.power_cd))); tag(b, pi.color, 1 - clamp(p.power_cd / (pi.cd * p.power_cd_k), 0.0f, 1.0f), 1); }
    else { std::snprintf(b, sizeof b, tr("Y: ¡%s!"), tr(pi.name)); tag(b, pi.color, -1, pulse); }
  }
  if (p.item >= 0) {
    C2D_DrawRectSolid(X0, ly, 0, 14, 12, C2D_Color32(8, 12, 22, 190));
    r.draw_item_icon(p.item, X0 + 1, ly, 12, p.dex);
    ly -= 13;
  }
  if (p.power.def >= 0) { std::snprintf(b, sizeof b, "%s %ds", kPowers[p.power.def].name, int(std::ceil(p.power.t))); tag(b, kPowers[p.power.def].color, -1, 1); }
  for (int id = 0; id < ORB_COUNT; ++id)
    if (p.orb_buff[id] > 0) { std::snprintf(b, sizeof b, "%s · %ds", orb_effect(id), int(std::ceil(p.orb_buff[id]))); tag(b, kOrbs[id].col, -1, 1); }
  if (g.weather.kind >= 0 && weather_level(g) > 0) { std::snprintf(b, sizeof b, "%s · %ds", kWeather[g.weather.kind].name, int(std::ceil(g.weather.dur - g.weather.t))); tag(b, kWeather[g.weather.kind].color, -1, 1); }
  if (now < 12) {
    r.text(i18n_lang() == LANG_ES ? "SELECT: mapa grande" : "SELECT: big map", MX + MW, MY - 14, 0.32f, rgb(0x9ae6ff), 2);
  }
  if (r.show_fps) { std::snprintf(b, sizeof b, "%d FPS", r.fps); r.text(b, 314, 27, 0.32f, r.fps >= 50 ? rgb(0x5fe08a) : rgb(0xffd23f), 2, false); }
}
