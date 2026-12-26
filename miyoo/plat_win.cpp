// plat_win.cpp - Windows test build: a plain GDI window.
#include "platform.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <cstring>

static HWND wnd;
static bool open_ = true;
static uint32_t held_ = 0;

static uint32_t map_key(WPARAM k) {
  switch (k) {
    case VK_UP: case 'W': return B_UP;
    case VK_DOWN: case 'S': return B_DOWN;
    case VK_LEFT: case 'A': return B_LEFT;
    case VK_RIGHT: case 'D': return B_RIGHT;
    case VK_SPACE: case 'K': return B_A;
    case VK_BACK: case 'J': return B_B;
    case 'X': case 'I': return B_X;
    case 'Y': case 'U': return B_Y;
    case 'Q': return B_L;
    case 'E': return B_R;
    case 'V': return B_VIEW;
    case VK_RETURN: return B_START;
    case VK_TAB: return B_SELECT;
    case VK_ESCAPE: return B_MENU;
    default: return 0;
  }
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_KEYDOWN: held_ |= map_key(w); return 0;
    case WM_KEYUP: held_ &= ~map_key(w); return 0;
    case WM_KILLFOCUS: held_ = 0; return 0;
    case WM_CLOSE: open_ = false; return 0;
    default: return DefWindowProcA(h, m, w, l);
  }
}

bool plat_init() {
  WNDCLASSA c{};
  c.lpfnWndProc = proc;
  c.hInstance = GetModuleHandleA(nullptr);
  c.hCursor = LoadCursorA(nullptr, IDC_ARROW);
  c.lpszClassName = "ps_miyoo";
  RegisterClassA(&c);
  RECT r{0, 0, SW * 2, SH * 2};
  const DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  AdjustWindowRect(&r, st, FALSE);
  wnd = CreateWindowA("ps_miyoo", "PokeSurvivor Miyoo test", st, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                      r.bottom - r.top, nullptr, nullptr, c.hInstance, nullptr);
  if (!wnd) return false;
  ShowWindow(wnd, SW_SHOWNORMAL);
  return true;
}
void plat_quit() { if (wnd) DestroyWindow(wnd); }

bool plat_poll(uint32_t& held) {
  MSG m;
  while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
  held = held_;
  return open_;
}

static void blit(const uint32_t* px, int w, int h) {
  BITMAPINFO b{};
  b.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  b.bmiHeader.biWidth = w;
  b.bmiHeader.biHeight = -h;
  b.bmiHeader.biPlanes = 1;
  b.bmiHeader.biBitCount = 32;
  HDC d = GetDC(wnd);
  StretchDIBits(d, 0, 0, ::SW * 2, ::SH * 2, 0, 0, w, h, px, &b, DIB_RGB_COLORS, SRCCOPY);
  ReleaseDC(wnd, d);
}
void plat_present(const uint32_t* px) { blit(px, ::SW, ::SH); }
void plat_present_full(const uint32_t* px) { blit(px, ::SW * 2, ::SH * 2); }

double plat_time() {
  static LARGE_INTEGER f{};
  if (!f.QuadPart) QueryPerformanceFrequency(&f);
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return double(t.QuadPart) / double(f.QuadPart);
}
void plat_sleep(double s) { if (s > 0) Sleep(DWORD(s * 1000)); }
void plat_mkdir(const char* path) { CreateDirectoryA(path, nullptr); }
void plat_flush_disk() {}

static HWAVEOUT wave;
static HANDLE wave_ev;
static WAVEHDR wave_h[8];
static int16_t wave_b[8][512 * 2];
static int wave_i = 0;
bool plat_audio_open() {
  WAVEFORMATEX f{};
  f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = 48000; f.wBitsPerSample = 16; f.nBlockAlign = 4; f.nAvgBytesPerSec = 192000;
  wave_ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  if (waveOutOpen(&wave, WAVE_MAPPER, &f, DWORD_PTR(wave_ev), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { wave = nullptr; return false; }
  return true;
}
bool plat_audio_write(const int16_t* s, int frames) {
  WAVEHDR& h = wave_h[wave_i];
  while (h.dwFlags && !(h.dwFlags & WHDR_DONE)) if (WaitForSingleObject(wave_ev, 1000) != WAIT_OBJECT_0) return false;
  if (h.dwFlags) waveOutUnprepareHeader(wave, &h, sizeof h);
  if (frames > 512) frames = 512;
  memcpy(wave_b[wave_i], s, size_t(frames) * 4);
  h = WAVEHDR{};
  h.lpData = LPSTR(wave_b[wave_i]); h.dwBufferLength = DWORD(frames * 4);
  waveOutPrepareHeader(wave, &h, sizeof h);
  if (waveOutWrite(wave, &h, sizeof h) != MMSYSERR_NOERROR) return false;
  wave_i = (wave_i + 1) % 8;
  return true;
}
void plat_audio_close() { if (wave) { waveOutReset(wave); waveOutClose(wave); wave = nullptr; } }
