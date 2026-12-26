// runfile.h - the run in progress on disk (save/run.dat), exactly as it is in memory.
// The game keeps a run in one flat block (no heap), whose pointers only lead to itself, to the save
// and to constant tables: with the same program at the same addresses they stay good. Another build
// refuses the file (its layout could differ).
#pragma once
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "core/game.h"

namespace ps {
class RunFile {
 public:
  struct Head { char magic[4]; uint32_t size; uint64_t build, at; int16_t dex; uint8_t shiny, mode; int32_t level; float time; uint32_t words, pad; uint64_t sum; };
  static_assert(std::is_trivially_copyable_v<Game> && sizeof(Game) % 8 == 0);

  void init(const std::string& dir, const char* exe, Game* g) { path_ = dir + "/run.dat"; g_ = g; build_ = hash_file(exe); thr_ = std::thread([this] { work(); }); check(); }
  bool has() const { return has_; }
  const Head& head() const { return head_; }

  // Copies the run now; the file is written by the other thread. wait: until it is on the card.
  void store(bool wait) {
    std::unique_lock<std::mutex> k(m_);
    if (busy_) { if (!wait) return; c_.wait(k, [&] { return !busy_; }); }
    raw_.resize(sizeof(Game) / 8);
    std::memcpy(raw_.data(), static_cast<const void*>(g_), sizeof(Game));
    const Player& p = g_->me();
    head_ = Head();
    std::memcpy(head_.magic, "PSR1", 4);
    head_.size = sizeof(Game); head_.build = build_; head_.at = uint64_t(uintptr_t(g_));
    head_.dex = int16_t(p.dex); head_.shiny = p.shiny; head_.mode = g_->cfg.weekly ? 2 : g_->cfg.mode; head_.level = p.level; head_.time = float(g_->time);
    has_ = busy_ = true;
    c_.notify_all();
    if (wait) c_.wait(k, [&] { return !busy_; });
  }
  void drop() {   // the run ended
    std::unique_lock<std::mutex> k(m_);
    c_.wait(k, [&] { return !busy_; });
    if (has_) { std::remove(path_.c_str()); has_ = false; }
  }
  // Puts the run back in *g. False (and *g untouched) if the file is damaged.
  bool load() {
    std::unique_lock<std::mutex> k(m_);
    c_.wait(k, [&] { return !busy_; });
    FILE* f = std::fopen(path_.c_str(), "rb");
    if (!f) { has_ = false; return false; }
    Head h;
    std::vector<uint64_t> in;
    bool ok = std::fread(&h, sizeof h, 1, f) == 1 && good(h) && h.words <= sizeof(Game) / 4;
    if (ok) { in.resize(h.words); ok = std::fread(in.data(), 8, h.words, f) == h.words && sum(in) == h.sum; }
    std::fclose(f);
    raw_.assign(sizeof(Game) / 8, 0);
    size_t at = 0;
    for (size_t i = 0; ok && i < in.size();) {
      const size_t zeros = uint32_t(in[i]), n = size_t(in[i] >> 32);
      ++i;
      if (at + zeros + n > raw_.size() || i + n > in.size()) { ok = false; break; }
      at += zeros;
      std::memcpy(&raw_[at], &in[i], n * 8);
      at += n; i += n;
    }
    if (!ok || at > raw_.size()) { std::printf("run.dat is damaged\n"); std::remove(path_.c_str()); has_ = false; return false; }
    std::memcpy(static_cast<void*>(g_), raw_.data(), sizeof(Game));
    return true;
  }
  void finish() {
    if (!thr_.joinable()) return;
    { std::lock_guard<std::mutex> k(m_); stop_ = true; }
    c_.notify_all();
    thr_.join();
  }
  size_t bytes() const { return bytes_; }

 private:
  static uint64_t fnv(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
  static uint64_t sum(const std::vector<uint64_t>& v) { uint64_t h = 14695981039346656037ull; for (uint64_t x : v) h = fnv(h, x); return h; }
  static uint64_t hash_file(const char* p) {
    uint64_t h = 14695981039346656037ull;
    FILE* f = std::fopen(p, "rb");
    if (!f) return 0;
    static uint64_t b[8192];
    for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) { if (n % 8) std::memset(reinterpret_cast<char*>(b) + n, 0, 8 - n % 8); for (size_t i = 0; i < (n + 7) / 8; ++i) h = fnv(h, b[i]); }
    std::fclose(f);
    return h;
  }
  bool good(const Head& h) const { return !std::memcmp(h.magic, "PSR1", 4) && h.size == sizeof(Game) && build_ && h.build == build_ && h.at == uint64_t(uintptr_t(g_)); }
  void check() {
    has_ = false;
    FILE* f = std::fopen(path_.c_str(), "rb");
    if (!f) return;
    Head h;
    if (std::fread(&h, sizeof h, 1, f) == 1 && good(h)) { head_ = h; has_ = true; }
    else std::printf("run.dat is from another version: ignored\n");
    std::fclose(f);
  }
  void work() {
    std::unique_lock<std::mutex> k(m_);
    for (;;) {
      c_.wait(k, [&] { return busy_ || stop_; });
      if (!busy_) return;
      k.unlock();
      out_.clear();   // most of the block is zeros: [zeros | count << 32] then that many words
      for (size_t i = 0; i < raw_.size();) {
        size_t z = i;
        while (z < raw_.size() && !raw_[z]) ++z;
        size_t e = z;
        while (e < raw_.size() && (raw_[e] || (e + 1 < raw_.size() && raw_[e + 1]))) ++e;
        out_.push_back(uint64_t(z - i) | uint64_t(e - z) << 32);
        out_.insert(out_.end(), raw_.begin() + long(z), raw_.begin() + long(e));
        i = e;
      }
      Head h = head_;
      h.words = uint32_t(out_.size()); h.sum = sum(out_);
      const std::string tmp = path_ + ".tmp";
      bool ok = false;
      if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
        ok = std::fwrite(&h, sizeof h, 1, f) == 1 && std::fwrite(out_.data(), 8, out_.size(), f) == out_.size();
        ok = !std::fclose(f) && ok;
      }
      if (ok) {
        plat_flush_disk();
#ifdef _WIN32
        std::remove(path_.c_str());
#endif
        ok = !std::rename(tmp.c_str(), path_.c_str());
        plat_flush_disk();
      }
      if (!ok) std::printf("run.dat could not be written\n");
      k.lock();
      bytes_ = out_.size() * 8;
      busy_ = false;
      c_.notify_all();
    }
  }
  std::string path_;
  Game* g_ = nullptr;
  uint64_t build_ = 0;
  Head head_{};
  bool has_ = false, busy_ = false, stop_ = false;
  size_t bytes_ = 0;
  std::vector<uint64_t> raw_, out_;
  std::mutex m_;
  std::condition_variable c_;
  std::thread thr_;
};
}  // namespace ps
