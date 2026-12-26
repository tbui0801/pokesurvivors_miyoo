// audio.cpp - see audio.h. Names, minimum gaps and pitches follow audio3ds.cpp.
#include "audio.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

using namespace ps;

namespace {
struct Clip { char name[24]; uint32_t off, len; };
struct Voice { int clip = -1; float pos = 0, step = 1, vol = 1; };
constexpr int kVoices = 16, kBlock = 512;

bool ready = false, offline = false;
double mixed = 0;                    // seconds mixed: the clock when there is no device
double clock_now() { return offline ? mixed : plat_time(); }
std::atomic<bool> stop{false};
std::thread worker;
std::mutex mx;                       // guards the voices
std::vector<Clip> clips;
std::vector<int16_t> pcm;
std::vector<double> last_play;
int sfx_rate = 22050;
Voice voices[kVoices];
std::atomic<int> want{MU_NONE};
std::atomic<float> music_vol{0.63f}, sfx_vol{0.8f};

// Music: only the mixing thread touches it once running.
std::vector<uint8_t> ogg[MU_COUNT * 2];   // (second half: the Halloween versions)
stb_vorbis* vf = nullptr;
int track = MU_NONE;
float fade = 0;
float mstep = 1, mpos = 0;
int16_t mbuf[1024 * 2];
int mlen = 0;
int16_t ml0 = 0, mr0 = 0, ml1 = 0, mr1 = 0;

bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  FILE* f = std::fopen(p.c_str(), "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  const long n = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  out.resize(n > 0 ? size_t(n) : 0);
  const bool ok = n > 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

int mat = 0;
void next_music_frame() {
  ml0 = ml1; mr0 = mr1;
  if (mat >= mlen) {
    mat = 0;
    mlen = stb_vorbis_get_samples_short_interleaved(vf, 2, mbuf, 2048);
    if (mlen <= 0) { stb_vorbis_seek_start(vf); mlen = stb_vorbis_get_samples_short_interleaved(vf, 2, mbuf, 2048); }   // loop
    if (mlen <= 0) { mlen = 0; ml1 = mr1 = 0; return; }
  }
  ml1 = mbuf[mat * 2]; mr1 = mbuf[mat * 2 + 1]; ++mat;
}
void open_track(int t) {
  if (vf) { stb_vorbis_close(vf); vf = nullptr; }
  track = t;
  mlen = mat = 0; mpos = 0; ml0 = ml1 = mr0 = mr1 = 0;
  if (t < 0 || t >= MU_COUNT * 2 || ogg[t].empty()) return;
  int err = 0;
  vf = stb_vorbis_open_memory(ogg[t].data(), int(ogg[t].size()), &err, nullptr);
  if (vf) mstep = float(stb_vorbis_get_info(vf).sample_rate) / float(kAudioRate);
}
inline int16_t squash(float v) {   // straight up to 3/4, then bends instead of clipping
  const float a = std::fabs(v);
  if (a > 24000) { const float k = (a - 24000) / 8700; v = std::copysign(24000 + 8700 * k / (1 + k), v); }
  return int16_t(v);
}
void run() {
  std::vector<int16_t> buf(kBlock * 2);
  const double t0 = plat_time();
  double sent = 0;
  while (!stop) {
    audio_mix(buf.data(), kBlock);
    if (!plat_audio_write(buf.data(), kBlock)) { std::printf("audio: the device closed, going silent\n"); return; }
    sent += double(kBlock) / kAudioRate;
    // The device sets the pace by blocking; this only matters if it ever does not.
    const double ahead = sent - (plat_time() - t0);
    if (ahead > 1) plat_sleep(ahead - 1);
  }
}
}  // namespace

void audio_mix(int16_t* out, int frames) {
  static float acc[kBlock * 2];
  frames = std::min(frames, kBlock);
  std::memset(acc, 0, sizeof acc);
  const int w = want;
  const float gain = music_vol, dt = 1.0f / kAudioRate;
  if (w != track && (track == MU_NONE || fade <= 0)) { open_track(w); fade = 0; }
  if (vf) {
    const float dir = w != track ? -dt / 0.7f : dt / 0.8f;
    for (int i = 0; i < frames; ++i) {
      mpos += mstep;
      while (mpos >= 1) { mpos -= 1; next_music_frame(); }
      fade = clamp(fade + dir, 0.0f, 1.0f);
      const float g = gain * fade;
      acc[i * 2] = (ml0 + (ml1 - ml0) * mpos) * g;
      acc[i * 2 + 1] = (mr0 + (mr1 - mr0) * mpos) * g;
    }
  } else fade = 0;
  {
    std::lock_guard<std::mutex> lk(mx);
    const float sv = sfx_vol;
    for (Voice& v : voices) {
      if (v.clip < 0) continue;
      const Clip& c = clips[size_t(v.clip)];
      const int16_t* s = &pcm[c.off];
      const float g = v.vol * sv;
      for (int i = 0; i < frames; ++i) {
        const uint32_t p = uint32_t(v.pos);
        if (p + 1 >= c.len) { v.clip = -1; break; }
        const float x = (s[p] + (s[p + 1] - s[p]) * (v.pos - float(p))) * g;
        acc[i * 2] += x; acc[i * 2 + 1] += x;
        v.pos += v.step;
      }
    }
  }
  for (int i = 0; i < frames * 2; ++i) out[i] = squash(acc[i]);
  mixed += double(frames) * dt;
}

bool audio_init(const char* dir, bool device) {
  static const char* const NAME[MU_COUNT] = {"forest", "cave", "volcano", "boss", "rift", "judgment", "village"};
  // First the device: on the Miyoo it starts a helper, best done before anything else is in memory.
  if (device && !plat_audio_open()) { std::printf("audio: no device\n"); return false; }
  int songs = 0;
  for (int i = 0; i < MU_COUNT * 2; ++i) songs += read_file(std::string(dir) + "/music_" + NAME[i % MU_COUNT] + (i < MU_COUNT ? ".ogg" : "_hw.ogg"), ogg[i]);
  std::vector<uint8_t> b;
  if (read_file(std::string(dir) + "/sfx.bin", b) && b.size() > 8 && !std::memcmp(b.data(), "PSX1", 4)) {
    uint16_t n, r;
    std::memcpy(&n, &b[4], 2); std::memcpy(&r, &b[6], 2);
    const size_t head = 8 + size_t(n) * sizeof(Clip);
    if (b.size() > head) {
      sfx_rate = r;
      clips.resize(n);
      std::memcpy(clips.data(), &b[8], n * sizeof(Clip));
      pcm.resize((b.size() - head) / 2);
      std::memcpy(pcm.data(), &b[head], pcm.size() * 2);
      for (Clip& c : clips) if (size_t(c.off) + c.len > pcm.size()) c.off = c.len = 0;
      last_play.assign(n, -1);
    }
  }
  std::printf("audio: %d songs, %d effects\n", songs, int(clips.size()));
  ready = true;
  offline = !device;
  if (device) worker = std::thread(run);
  return true;
}
void audio_quit() {
  if (!ready) return;
  ready = false;
  stop = true;
  if (worker.joinable()) worker.join();
  plat_audio_close();
}
void audio_volume(int m, int s) { music_vol = float(m) / 100 * 0.9f; sfx_vol = float(s) / 100; }
void audio_music(int t) {   // 100 + MU_*: its Halloween version, if there is one
  if (t >= 100) { t -= 100; if (t < MU_COUNT && !ogg[t + MU_COUNT].empty()) t += MU_COUNT; }
  want = t;
}

void audio_play(const char* name, float vol, float pitch) {
  if (!ready || sfx_vol <= 0) return;
  int id = -1;
  for (size_t i = 0; i < clips.size() && id < 0; ++i) if (!std::strncmp(clips[i].name, name, sizeof clips[i].name)) id = int(i);
  if (id < 0 || clips[size_t(id)].len < 2) return;
  static const struct { const char* n; float s; } GAP[] = {{"hit", .045f}, {"faint", .06f}, {"xp", .035f}, {"coin", .05f}, {"grass", .07f}, {"hover", .04f}, {"break", .06f}, {"judge", .08f}};
  float gap = !std::strncmp(name, "shot_", 5) ? 0.07f : 0;
  for (const auto& g : GAP) if (!std::strcmp(g.n, name)) gap = g.s;
  const double now = clock_now();
  if (now - last_play[size_t(id)] < gap) return;
  last_play[size_t(id)] = now;
  std::lock_guard<std::mutex> lk(mx);
  Voice* v = nullptr;
  float most = -1;
  for (Voice& q : voices) {
    if (q.clip < 0) { v = &q; break; }
    const float done = q.pos / float(clips[size_t(q.clip)].len);   // all busy: replace the one nearest its end
    if (done > most) { most = done; v = &q; }
  }
  v->clip = id; v->pos = 0; v->vol = vol; v->step = float(sfx_rate) / float(kAudioRate) * pitch;
}

void audio_game(const SfxEvent& e) {
  static const char* const NAME[SFX_COUNT] = {
      nullptr, nullptr, "hit", "hurt", "faint", "bossDown", "xp", "coin", "heal", "break", "confirm", "shiny", "legend",
      "levelup", "select", "pause", "back", "gameover", "biome", "surge", "boss", "shinyGet", "grass", "chest", "rift",
      "judge", "quake", "toll", "descend", "land"};
  if (e.id == SFX_SHOT) {
    static const char* const K[K_COUNT] = {"pr", "me", "be", "or", "no", "au", "pr", "be", "no", "no", "bu", "me", "au", "pr",
                                           "pr", "pr", "pr", "pr", "pr", "pr", "pr", "pr", "bu"};
    char b[24];
    std::snprintf(b, sizeof b, "shot_%s_%s", K[e.kind >= 0 && e.kind < K_COUNT ? e.kind : 0], kTypeId[e.type >= 0 && e.type < T_COUNT ? e.type : 0]);
    audio_play(b);
  } else if (e.id == SFX_XP) {   // each orb in a row goes up a semitone
    static double at = -1;
    static int combo = 0;
    const double now = clock_now();
    combo = now - at < 0.45 ? std::min(combo + 1, 24) : 0;
    at = now;
    audio_play("xp", 1, std::pow(2.0f, float(combo) / 12));
  } else if (e.id > 0 && e.id < SFX_COUNT && NAME[e.id]) audio_play(NAME[e.id]);
}
