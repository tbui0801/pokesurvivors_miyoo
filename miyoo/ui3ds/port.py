# port.py - copies the 3DS port's screens to build/ui3ds and adjusts them to one 640x480 screen.
# Every replacement must match exactly once (or the stated number of times), or it stops.
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC, OUT = os.path.join(ROOT, 'upstream/src/platform/3ds'), os.path.join(ROOT, 'build/ui3ds/platform/3ds')
os.makedirs(OUT, exist_ok=True)
F = {}
def load(n): F[n] = open(os.path.join(SRC, n), encoding='utf-8').read()
def sub(n, a, b, times=1):
    c = F[n].count(a)
    if c != times: sys.exit(f'{n}: expected {times} x {a!r}, found {c}')
    F[n] = F[n].replace(a, b)
for n in ('app.cpp app.h app_ui.h app_shop.cpp app_ficha.cpp app_gift.cpp app_news.cpp render.cpp render.h minimap.cpp minimap.h '
          'gfx.cpp gfx.h hw3ds.cpp hw3ds.h saver3ds.cpp saver3ds.h audio3ds.h cloud3ds.h crash3ds.h datos3ds.h net3ds.h prog3ds.h').split(): load(n)

# --- sprites from one file; ground painted straight into rows; flags safe between ARM cores
i, j = F['gfx.cpp'].index('  FILE* f = std::fopen(path, "rb");\n  if (!f) return false;\n  std::fseek'), F['gfx.cpp'].index('}  // namespace\n\n// Lee de la SD')
F['gfx.cpp'] = F['gfx.cpp'][:i] + '  return asset_read(path, buf, len);\n}\n' + F['gfx.cpp'][j:]
i, j = F['gfx.cpp'].index('  u16* dst = static_cast<u16*>(tex.data);'), F['gfx.cpp'].index('static void marks(')
F['gfx.cpp'] = F['gfx.cpp'][:i] + '  sw_upload565(tex, rgba, w, h);\n}\n\n' + F['gfx.cpp'][j:]
sub('gfx.h', '#include <cstdint>\n', '#include <atomic>\n#include <cstdint>\n')
sub('gfx.h', 'volatile int job_ = -1;', 'std::atomic<int> job_{-1};')
sub('gfx.h', 'volatile bool job_done_ = false, quit_ = false;', 'std::atomic<bool> job_done_{false}, quit_{false};')
sub('gfx.h', 'static constexpr int kSlots = 96;', 'static constexpr int kSlots = 72;')
sub('saver3ds.cpp', '  save_write_text(g_dir.c_str(), text);', '  save_write_text(g_dir.c_str(), text);\n  ::plat_flush_disk();')
sub('saver3ds.cpp', '#include <string>\n', '#include <string>\nvoid plat_flush_disk();\n')

# --- the world: 320 wide, notices below the HUD
R = 'render.cpp'
sub(R, 'constexpr float TOP_W = 400,', 'constexpr float TOP_W = 320,')
sub(R, 'C2D_DrawRectSolid(0, 0, 0, TOP_W, TOP_H, C2D_Color32(8, 12, 24, 215));', 'C2D_DrawRectSolid(0, 0, 0, 400, TOP_H, C2D_Color32(8, 12, 24, 255));')
i, j = F[R].index('  // --- avisos en pantalla ---'), F[R].index('// ---------------- pantalla de abajo')
t = F[R][i:j]
def ts(a, b, times=1):
    global t
    c = t.count(a)
    if c != times: sys.exit(f'render notices: expected {times} x {a!r}, found {c}')
    t = t.replace(a, b)
ts('bar(60, 5, 280, 9', 'bar(20, 31, 280, 9'); ts('bar(80, 6, 240, 7', 'bar(40, 32, 240, 7')
ts(', 200, 4, 0.36f', ', 160, 30, 0.36f', 4)
ts('C2D_DrawRectSolid(48, 3,', 'C2D_DrawRectSolid(8, 29,'); ts('C2D_DrawRectSolid(50, 5,', 'C2D_DrawRectSolid(10, 31,', 2)
ts('boss ? 16 :', 'boss ? 42 :'); ts('? 19 : 6;', '? 45 : 32;')
ts('C2D_DrawRectSolid(30, 40, 0, 340, 34,', 'C2D_DrawRectSolid(4, 40, 0, 312, 34,')
ts('const float W = 376;', 'const float W = 300;')
ts('C2D_DrawRectSolid(200 - (lines', 'C2D_DrawRectSolid(160 - (lines')
ts(', 392, 224, 0.36f', ', 314, 224, 0.36f')
t, n = re.subn(r'(?<=[ (])200(?=, )', '160', t); print('centres moved:', n)
t = re.sub(r'(?<=, )3[89]0(?=, 0\.)', '308', t)
if re.search(r'\b(200|380|390|400)\b', t): sys.exit('render notices: some 400-wide position is left')
F[R] = F[R][:i] + t + F[R][j:]
sub(R, 'if (g.time < 8 && legend_t <= 0) text("Toca el mapa: qué es cada cosa",', 'if (legend_t <= 0) text(i18n_lang() == LANG_ES ? "A: qué es cada cosa · SELECT: volver" : "A: map key · SELECT: back",')

# --- the menus
A = 'app.cpp'
sub('app.h', 'class App {\n public:', 'class App {\n  friend struct MiyooUI;\n public:')
sub('app.h', 'bool news_checked_ = false;', 'bool news_checked_ = true;')
sub('app.h', 'bool cloud_asked_ = false;', 'bool cloud_asked_ = true;')
sub(A, '  g_->start_run(cfg, autotest && !auto_real ? nullptr : s_);', '  g_->camera.w = 640; g_->camera.h = 480;\n  g_->start_run(cfg, autotest && !auto_real ? nullptr : s_);\n  g_->camera.w = 640; g_->camera.h = 480;')
sub(A, '    C2D_DrawRectSolid(0, 22, 0, BW * q_ / kTestCount, 3, C_GOLD);', '    C2D_DrawRectSolid(0, 22, 0, BW * q_ / kTestCount, 3, C_GOLD);\n    r_->text_wrap(kTest[q_].q, 160, 27, 0.42f, C_GOLD, 308, 1);   // (on the 3DS it is on the other screen)')
sub(A, '  header("Elige tu compañero");\n', '  header("Elige tu compañero");\n  r_->text(mon_by_dex(kStarters[cur_].dex)->name, 262, 4, 0.42f, C_TEXT, 2);\n')
# (their notices are drawn by miyoo_ui.cpp, on whichever view is showing)
i, j = F[A].index('  // Avisos de misiones y logros (arriba, encima de todo).'), F[A].index('void App::draw_bottom() {')
F[A] = F[A][:i] + '}\n\n' + F[A][j:]
# (no online play, account or updates here: that button opens the shop, and three settings go)
sub(A, '    case 1: cur_ = 0; coop_msg_[0] = 0; coop_fails_ = 0; coop_err_init_ = false; coop_retry_ = 0; go(SC_COOP); break;', '    case 1: open_shop(); break;')
sub(A, '  if (in.down & KEY_X) { account_back_ = SC_MENU; go(SC_ACCOUNT); return; }\n', '')
sub(A, '  if ((in.down & KEY_START) || (update_bar() && in_rect(&in, 6, 40, 308, 20))) { audio::play("select"); update_back_ = SC_MENU; go(SC_UPDATE); return; }\n', '')
sub(A, '{"Jugar", "En grupo", "Pokémon",', '{"Jugar", "Tienda", "Pokémon",')
sub(A, '{"ball", "friends", "ball2",', '{"ball", "shop", "ball2",')
sub(A, 'void App::in_settings(const UiIn& in) {\n  const int n = 10;', 'void App::in_settings(const UiIn& in) {\n  const int n = 7;')
sub(A, '  for (int i = 0; i < 10; ++i) {\n    const float y = kSetY', '  for (int i = 0; i < 7; ++i) {\n    const float y = kSetY')
sub(A, 'n3ds ? "New 3DS" : "3DS"', 'n3ds ? "Miyoo" : "3DS"')

sub(A, "Toca uno para ver qué hace · L/R", "R2: qué hace · L/R")
F[A] = F[A].replace('"R2: qué hace · L/R: pestaña · B: volver"', 'st_->lang == 1 ? "R2: what it does · L/R: tab · B: back" : "R2: qué hace · L/R: pestaña · B: volver"')
sub(A, '"Elige con arriba/abajo (o toca) · B: volver"', '(st_->lang == 1 ? "Choose with up/down · B: back" : "Elige con arriba/abajo · B: volver")')
sub(A, 'r_->text_fit(L[i], cx, y + 28,', 'r_->text_fit(i == 8 && st_->lang == 1 ? "Exit" : L[i], cx, y + 28,')
sub(R, '"%sNv%d", m0.evolved', 'i18n_lang() == LANG_ES ? "%sNv%d" : "%sLv%d", m0.evolved')
# (edge arrows stay clear of the moves and the minimap)
sub(R, 'ey = clamp(sy, M + 20, TOP_H - M - 10);', 'ey = clamp(sy, M + 20, ex < 180 ? 164.0f : ex > 192 ? 142.0f : TOP_H - M - 10);')

sub(R, '"Arriba, el daño de cada ataque"', '""')

# Names inside a longer line are not found by the translation table: translate them first.
sub(R, '"%s%s Nv.%d", m.name(),', '"%s%s Nv.%d", tr(m.name()),')
sub(R, '"%s  Nv.%d", m.name(),', '"%s  Nv.%d", tr(m.name()),')
sub(R, '"%s Nv.%d", m.name(),', '"%s Nv.%d", tr(m.name()),')
sub(R, '"Velocidad %d · Reducción %d %% · Regeneración %.1f/s"', 'i18n_lang() == LANG_ES ? "Velocidad %d · Reducción %d %% · Regeneración %.1f/s" : "Speed %d · Reduction %d %% · Regeneration %.1f/s"')

sub(R, 'text("START: seguir · SELECT: abandonar la partida", 160, 224,', 'text(i18n_lang() == LANG_ES ? "START: seguir · Y: guardar y salir · SELECT: abandonar" : "START: resume · Y: save & exit · SELECT: quit the run", 160, 224,')

for n, s in F.items():
    p = os.path.join(OUT, n)
    if not os.path.exists(p) or open(p, encoding='utf-8').read() != s: open(p, 'w', encoding='utf-8', newline='\n').write(s)
