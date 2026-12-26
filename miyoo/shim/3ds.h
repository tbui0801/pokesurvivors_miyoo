// 3ds.h - the few libctru calls the 3DS port's screens use, for other systems.
// (Written for this port: nothing here comes from libctru.)
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

// Files: "romfs:/x" is data/x next to the program.
FILE* ps_fopen(const char* path, const char* mode);
namespace std { using ::ps_fopen; }
#define fopen ps_fopen
bool asset_read(const char* path, uint8_t*& buf, uint32_t& len);   // sprites, from data/spr.pak
bool asset_open(const char* pak);

enum : u32 {
  KEY_A = 1u << 0, KEY_B = 1u << 1, KEY_SELECT = 1u << 2, KEY_START = 1u << 3, KEY_DRIGHT = 1u << 4, KEY_DLEFT = 1u << 5,
  KEY_DUP = 1u << 6, KEY_DDOWN = 1u << 7, KEY_R = 1u << 8, KEY_L = 1u << 9, KEY_X = 1u << 10, KEY_Y = 1u << 11,
  KEY_ZL = 1u << 14, KEY_ZR = 1u << 15, KEY_TOUCH = 1u << 20, KEY_CPAD_DOWN = 1u << 31
};

constexpr u64 SYSCLOCK_ARM11 = 268111856ull;
constexpr u64 U64_MAX = ~0ull;
constexpr u32 CUR_THREAD_HANDLE = 0xFFFF8000;
u64 osGetTime();          // ms since 1900
u64 svcGetSystemTick();
void os_clock_floor(int64_t unix_ms);   // consoles without a clock: never earlier than this
inline int svcGetThreadPriority(s32* p, u32) { *p = 0x30; return 0; }
inline int APT_CheckNew3DS(bool* n) { *n = true; return 0; }
inline int APT_SetAppCpuTimeLimit(u32) { return 0; }

struct ThreadImpl;
typedef ThreadImpl* Thread;
Thread threadCreate(void (*fn)(void*), void* arg, size_t stack, int prio, int core, bool detached);
int threadJoin(Thread t, u64 timeout);
void threadFree(Thread t);
struct LightLock { void* p = nullptr; };
void LightLock_Init(LightLock* l); void LightLock_Lock(LightLock* l); void LightLock_Unlock(LightLock* l);
enum { RESET_ONESHOT, RESET_STICKY };
struct LightEvent { void* p = nullptr; };
void LightEvent_Clear(LightEvent* e); int LightEvent_WaitTimeout(LightEvent* e, s64 ns);
void LightEvent_Init(LightEvent* e, int); void LightEvent_Signal(LightEvent* e); void LightEvent_Wait(LightEvent* e);

bool decompress(void* out, size_t size, void* cb, const void* in, size_t insize);   // LZ11
