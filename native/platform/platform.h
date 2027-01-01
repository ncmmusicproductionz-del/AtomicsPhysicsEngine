// Thin platform layer: paths and files, clocks and sleep, thread priority, dynamic loading, and native handles.
// The Windows branch keeps the same Win32 calls the engine used before. The POSIX branch gives Linux and macOS
// builds standard C++/POSIX replacements. Keep this header free of engine types.
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#if defined(_M_X64) || defined(_M_IX86) || defined(__SSE__)
#include <xmmintrin.h>
#endif
#else
#ifndef VK_USE_PLATFORM_XLIB_KHR
#ifdef __linux__
#define VK_USE_PLATFORM_XLIB_KHR
#endif
#endif
#ifndef VK_USE_PLATFORM_METAL_EXT
#ifdef __APPLE__
#define VK_USE_PLATFORM_METAL_EXT
#endif
#endif
#include <cerrno>
#include <cstddef>
#include <cwchar>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE__)
#include <xmmintrin.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/sysctl.h>
#endif
#endif

namespace platform {

using Path = std::filesystem::path;

#ifdef _WIN32
using NativeInstance = HINSTANCE;
using NativeWindow = HWND;
using DeviceContext = HDC;
#else
using NativeInstance = void*;
struct NativeWindow {
  void* display = nullptr;  // Linux: Display*; macOS: CAMetalLayer*
  unsigned long window = 0;  // Linux: X11 Window id
};
using DeviceContext = void*;
#endif

inline std::wstring wideAscii(const char* s) {
  std::wstring w;
  if (!s) return w;
  while (*s) w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*s++)));
  return w;
}

inline std::string narrow(const std::wstring& w) {
#ifdef _WIN32
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
#else
  std::string s;
  s.reserve(w.size());
  for (wchar_t c : w) {
    const uint32_t v = static_cast<uint32_t>(c);
    if (v < 0x80) {
      s.push_back(static_cast<char>(v));
    } else if (v < 0x800) {
      s.push_back(static_cast<char>(0xC0 | (v >> 6)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    } else if (v < 0x10000) {
      s.push_back(static_cast<char>(0xE0 | (v >> 12)));
      s.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    } else {
      s.push_back(static_cast<char>(0xF0 | (v >> 18)));
      s.push_back(static_cast<char>(0x80 | ((v >> 12) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    }
  }
  return s;
#endif
}

inline std::wstring widen(const std::string& s) {
#ifdef _WIN32
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
#else
  std::wstring w;
  w.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i++]);
    uint32_t v = c;
    if (c >= 0xF0 && i + 2 < s.size()) {
      v = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i]) & 0x3Fu) << 12) |
          ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      i += 3;
    } else if (c >= 0xE0 && i + 1 < s.size()) {
      v = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i]) & 0x3Fu) << 6) |
          (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      i += 2;
    } else if (c >= 0xC0 && i < s.size()) {
      v = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i]) & 0x3Fu);
      i += 1;
    }
    w.push_back(static_cast<wchar_t>(v));
  }
  return w;
#endif
}

inline Path pathOf(const std::wstring& w) {
#ifdef _WIN32
  return Path(w);
#else
  std::string s = narrow(w);
  for (char& c : s)
    if (c == '\\') c = '/';
  return Path(s);
#endif
}

inline std::wstring toWide(const Path& p) {
#ifdef _WIN32
  return p.wstring();
#else
  return widen(p.generic_string());
#endif
}

inline Path withSuffix(const Path& p, const char* ascii) {
#ifdef _WIN32
  return Path(p.native() + wideAscii(ascii));
#else
  return Path(p.native() + std::string(ascii ? ascii : ""));
#endif
}

// ---- files and paths
inline FILE* fopen(const Path& p, const char* mode) {
#ifdef _WIN32
  const std::wstring wmode = wideAscii(mode);
  return _wfopen(p.c_str(), wmode.c_str());
#else
  return ::fopen(p.c_str(), mode);
#endif
}

inline bool exists(const Path& p) {
#ifdef _WIN32
  return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
#else
  std::error_code e;
  return std::filesystem::exists(p, e);
#endif
}

inline void createDirectory(const Path& p) {
#ifdef _WIN32
  CreateDirectoryW(p.c_str(), nullptr);
#else
  std::error_code e;
  std::filesystem::create_directory(p, e);
#endif
}

inline bool removeFile(const Path& p) {
#ifdef _WIN32
  return DeleteFileW(p.c_str()) != 0;
#else
  std::error_code e;
  return std::filesystem::remove(p, e);
#endif
}

inline bool replaceFile(const Path& from, const Path& to) {
#ifdef _WIN32
  return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
  std::error_code e;
  std::filesystem::rename(from, to, e);
  return !e;
#endif
}

inline int64_t fileSize(FILE* f) {
#ifdef _WIN32
  _fseeki64(f, 0, SEEK_END);
  const int64_t n = _ftelli64(f);
  fseek(f, 0, SEEK_SET);
  return n;
#else
  fseeko(f, 0, SEEK_END);
  const int64_t n = static_cast<int64_t>(ftello(f));
  fseek(f, 0, SEEK_SET);
  return n;
#endif
}

inline Path absolute(const Path& p) {
#ifdef _WIN32
  const DWORD n = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
  if (!n) return p;
  std::wstring out(n, L'\0');
  const DWORD got = GetFullPathNameW(p.c_str(), n, out.data(), nullptr);
  if (!got) return p;
  out.resize(got);
  return Path(out);
#else
  std::error_code e;
  const Path a = std::filesystem::absolute(p, e);
  return e ? p : a;
#endif
}

inline Path executablePath() {
#ifdef _WIN32
  std::wstring buf(MAX_PATH, L'\0');
  while (true) {
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (!n) return {};
    if (n < buf.size()) {
      buf.resize(n);
      return Path(buf);
    }
    buf.resize(buf.size() * 2);
  }
#elif defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buf(size, '\0');
  if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
  buf.resize(std::strlen(buf.c_str()));
  return ::platform::absolute(Path(buf));
#else
  std::error_code e;
  Path p = std::filesystem::read_symlink("/proc/self/exe", e);
  if (!e && !p.empty()) return p;
  return {};
#endif
}

inline Path executableDirectory() {
  const Path p = executablePath();
  return p.empty() ? Path{} : p.parent_path();
}

inline Path tempDirectory() {
#ifdef _WIN32
  std::wstring buf(MAX_PATH, L'\0');
  const DWORD n = GetTempPathW(static_cast<DWORD>(buf.size()), buf.data());
  if (!n || n >= buf.size()) return Path{};
  buf.resize(n);
  return Path(buf);
#else
  for (const char* name : { "TMPDIR", "TMP", "TEMP" }) {
    if (const char* v = std::getenv(name); v && *v) return Path(v);
  }
  return Path("/tmp");
#endif
}

inline Path environmentPath(const char* name) {
#ifdef _WIN32
  const std::wstring wname = wideAscii(name);
  std::wstring buf(MAX_PATH, L'\0');
  while (true) {
    const DWORD n = GetEnvironmentVariableW(wname.c_str(), buf.data(), static_cast<DWORD>(buf.size()));
    if (!n) return {};
    if (n < buf.size()) {
      buf.resize(n);
      return Path(buf);
    }
    buf.resize(n + 1);
  }
#else
  const char* v = std::getenv(name);
  return v && *v ? Path(v) : Path{};
#endif
}

inline void openExternal(const Path& p) {
#ifdef _WIN32
  ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
  std::string s = p.generic_string(), quoted;
  for (char c : s) {
    if (c == '\'') quoted += "'\\''";
    else quoted += c;
  }
#ifdef __APPLE__
  const std::string cmd = "open '" + quoted + "' >/dev/null 2>&1 &";
#else
  const std::string cmd = "xdg-open '" + quoted + "' >/dev/null 2>&1 &";
#endif
  (void)std::system(cmd.c_str());
#endif
}

inline bool canWriteDirectory(const Path& dir) {
#ifdef _WIN32
  const Path probe = dir / "can_write.tmp";
  const HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
    return true;
  }
  return false;
#else
  return ::access(dir.c_str(), W_OK) == 0;
#endif
}

#ifndef _WIN32
// POSIX wstring adapters: shared engine code still names paths with wchar_t strings. Backslashes are separators.
inline FILE* fopen(const std::wstring& p, const char* mode) { return fopen(pathOf(p), mode); }
inline FILE* fopen(const wchar_t* p, const char* mode) { return fopen(std::wstring(p), mode); }
inline bool exists(const std::wstring& p) { return ::platform::exists(platform::pathOf(p)); }
inline bool exists(const wchar_t* p) { return ::platform::exists(std::wstring(p)); }
inline void createDirectory(const std::wstring& p) { createDirectory(pathOf(p)); }
inline void createDirectory(const wchar_t* p) { createDirectory(std::wstring(p)); }
inline bool removeFile(const std::wstring& p) { return removeFile(pathOf(p)); }
inline bool removeFile(const wchar_t* p) { return removeFile(std::wstring(p)); }
inline bool replaceFile(const std::wstring& from, const std::wstring& to) { return replaceFile(pathOf(from), pathOf(to)); }
inline bool replaceFile(const wchar_t* from, const wchar_t* to) { return replaceFile(std::wstring(from), std::wstring(to)); }
inline Path absolute(const std::wstring& p) { return ::platform::absolute(platform::pathOf(p)); }
inline Path absolute(const wchar_t* p) { return ::platform::absolute(std::wstring(p)); }
inline void openExternal(const std::wstring& p) { openExternal(pathOf(p)); }
inline void openExternal(const wchar_t* p) { openExternal(std::wstring(p)); }
inline bool canWriteDirectory(const std::wstring& p) { return canWriteDirectory(pathOf(p)); }
inline bool canWriteDirectory(const wchar_t* p) { return canWriteDirectory(std::wstring(p)); }
#endif

inline FILE* popenW(const std::wstring& cmd, const char* mode) {
#ifdef _WIN32
  return _wpopen(cmd.c_str(), wideAscii(mode).c_str());
#else
  return ::popen(narrow(cmd).c_str(), mode);
#endif
}

inline int pcloseW(FILE* f) {
#ifdef _WIN32
  return _pclose(f);
#else
  return ::pclose(f);
#endif
}

// ---- embedded resources (Windows resource script; generated table on other systems)
struct Resource {
  const void* data = nullptr;
  size_t size = 0;
  explicit operator bool() const { return data && size > 0; }
};

#ifdef _WIN32
inline Resource resource(int id, const char* name = nullptr) {
  HRSRC r = nullptr;
  if (name) {
    const std::wstring w = widen(name);
    r = FindResourceW(nullptr, w.c_str(), MAKEINTRESOURCEW(10));
  } else {
    r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
  }
  if (!r) return {};
  const DWORD n = SizeofResource(nullptr, r);
  const void* p = LockResource(LoadResource(nullptr, r));
  return { p, static_cast<size_t>(n) };
}
#else
Resource resource(int id, const char* name = nullptr);
#endif

// ---- clocks, sleep and threads
inline uint64_t monotonicMilliseconds() {
#ifdef _WIN32
  return static_cast<uint64_t>(GetTickCount64());
#else
  using namespace std::chrono;
  return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}

inline uint64_t performanceCounter() {
#ifdef _WIN32
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return static_cast<uint64_t>(t.QuadPart);
#else
  using namespace std::chrono;
  return static_cast<uint64_t>(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}

inline uint64_t performanceCounterFrequency() {
#ifdef _WIN32
  LARGE_INTEGER hz;
  QueryPerformanceFrequency(&hz);
  return static_cast<uint64_t>(hz.QuadPart);
#else
  return 1000000000ull;
#endif
}

inline void sleepMilliseconds(unsigned ms) {
#ifdef _WIN32
  Sleep(ms);
#else
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#endif
}

inline void yieldProcessor() {
#ifdef _WIN32
  YieldProcessor();
#else
  std::this_thread::yield();
#endif
}

inline void exitProcess(int code) {
#ifdef _WIN32
  TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#else
  std::_Exit(code);
#endif
}

enum class ThreadPriority { Lowest, BelowNormal, TimeCritical };

inline void setCurrentThreadPriority(ThreadPriority p) {
#ifdef _WIN32
  const int which = p == ThreadPriority::Lowest        ? THREAD_PRIORITY_LOWEST
                    : p == ThreadPriority::BelowNormal ? THREAD_PRIORITY_BELOW_NORMAL
                                                       : THREAD_PRIORITY_TIME_CRITICAL;
  SetThreadPriority(GetCurrentThread(), which);
#else
  (void)p;
#endif
}

// The audio mixer wants denormals treated as zero. This is the same MXCSR change as before on x86.
inline void enableAudioDenormalFlush() {
#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86))
  _mm_setcsr(_mm_getcsr() | 0x8040);
#elif !defined(_WIN32) && (defined(__x86_64__) || defined(__i386__)) && defined(__SSE__)
  _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
}

inline uint64_t totalPhysicalMemoryBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX m{ sizeof m };
  return GlobalMemoryStatusEx(&m) ? static_cast<uint64_t>(m.ullTotalPhys) : 0;
#elif defined(__APPLE__)
  uint64_t v = 0;
  size_t s = sizeof v;
  return sysctlbyname("hw.memsize", &v, &s, nullptr, 0) == 0 ? v : 0;
#else
  const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGE_SIZE);
  return pages > 0 && page > 0 ? static_cast<uint64_t>(pages) * static_cast<uint64_t>(page) : 0;
#endif
}

inline uint64_t availablePhysicalMemoryBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX m{ sizeof m };
  return GlobalMemoryStatusEx(&m) ? static_cast<uint64_t>(m.ullAvailPhys) : 0;
#elif defined(__APPLE__)
  return totalPhysicalMemoryBytes() / 2;
#else
  const long pages = sysconf(_SC_AVPHYS_PAGES), page = sysconf(_SC_PAGE_SIZE);
  return pages > 0 && page > 0 ? static_cast<uint64_t>(pages) * static_cast<uint64_t>(page) : 0;
#endif
}

#ifdef _WIN32
inline double processAgeSeconds() {
  FILETIME made{}, created{}, kernel{}, user{}, now{};
  GetProcessTimes(GetCurrentProcess(), &created, &made, &kernel, &user);
  GetSystemTimeAsFileTime(&now);
  auto all = [](const FILETIME& f) { return ((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) * 1e-7; };
  return all(now) - all(made);
}

inline uint64_t processPrivateMemoryBytes() {
  PROCESS_MEMORY_COUNTERS_EX m{};
  m.cb = sizeof m;
  return K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&m, sizeof m) ? static_cast<uint64_t>(m.PrivateUsage)
                                                                                              : 0;
}
#else
inline double processAgeSeconds() {
  double up = 0;
  if (FILE* f = std::fopen("/proc/uptime", "r")) {
    if (std::fscanf(f, "%lf", &up) != 1) up = 0;
    std::fclose(f);
  }
  unsigned long long start = 0;
  if (FILE* f = std::fopen("/proc/self/stat", "r")) {
    char line[4096];
    if (std::fgets(line, sizeof line, f)) {
      if (const char* end = std::strrchr(line, ')')) {
        char* p = const_cast<char*>(end + 1);
        char* save = nullptr;
        int field = 2;
        for (char* tok = strtok_r(p, " ", &save); tok; tok = strtok_r(nullptr, " ", &save), field++) {
          if (field == 22) {
            start = std::strtoull(tok, nullptr, 10);
            break;
          }
        }
      }
    }
    std::fclose(f);
  }
  const double hz = static_cast<double>(sysconf(_SC_CLK_TCK));
  const double age = up - (hz > 0 ? static_cast<double>(start) / hz : 0);
  return age > 0 ? age : 0;
}

inline uint64_t processPrivateMemoryBytes() {
  if (FILE* f = std::fopen("/proc/self/status", "r")) {
    char line[256];
    uint64_t kb = 0;
    while (std::fgets(line, sizeof line, f)) {
      if (std::strncmp(line, "VmRSS:", 6) == 0) {
        kb = std::strtoull(line + 6, nullptr, 10);
        break;
      }
    }
    std::fclose(f);
    return kb * 1024ull;
  }
  return 0;
}
#endif

// ---- command line and native handles
#ifndef _WIN32
inline std::wstring& commandLineOverride() {
  static std::wstring s;
  return s;
}

inline void setCommandLine(int argc, char** argv) {
  std::wstring line;
  for (int i = 0; i < argc; i++) {
    if (i) line += L' ';
    line += widen(argv[i] ? argv[i] : "");
  }
  commandLineOverride() = line;
}
#endif

inline std::wstring commandLine() {
#ifdef _WIN32
  return GetCommandLineW();
#else
  if (!commandLineOverride().empty()) return commandLineOverride();
#ifdef __linux__
  FILE* f = std::fopen("/proc/self/cmdline", "rb");
  if (!f) return L"";
  std::string raw;
  char buf[512];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) raw.append(buf, n);
  std::fclose(f);
  for (char& c : raw)
    if (c == '\0') c = ' ';
  std::wstring out;
  out.reserve(raw.size());
  for (unsigned char c : raw) out.push_back(static_cast<wchar_t>(c));
  return out;
#else
  return L"";
#endif
#endif
}

inline const wchar_t* commandLineC() {
#ifdef _WIN32
  return GetCommandLineW();
#else
  static const std::wstring s = commandLine();
  return s.c_str();
#endif
}

inline NativeInstance currentInstance() {
#ifdef _WIN32
  return GetModuleHandleW(nullptr);
#else
  return nullptr;
#endif
}

// ---- display, window helpers and device contexts
inline float displayDpi() {
#ifdef _WIN32
  HDC dc = GetDC(nullptr);
  const float d = GetDeviceCaps(dc, LOGPIXELSX) / 96.f;
  ReleaseDC(nullptr, dc);
  return d;
#else
  return 1.f;
#endif
}

#ifndef _WIN32
inline int systemRefreshRate = 60;
#endif

inline int refreshRate() {
#ifdef _WIN32
  HDC dc = GetDC(nullptr);
  const int r = GetDeviceCaps(dc, VREFRESH);
  ReleaseDC(nullptr, dc);
  return r;
#else
  return systemRefreshRate;
#endif
}

inline DeviceContext windowDC(NativeWindow w) {
#ifdef _WIN32
  return GetDC(w);
#else
  (void)w;
  return nullptr;
#endif
}

inline void releaseDC(NativeWindow w, DeviceContext dc) {
#ifdef _WIN32
  ReleaseDC(w, dc);
#else
  (void)w;
  (void)dc;
#endif
}

#ifdef _WIN32
inline void setWindowTitle(NativeWindow w, const char* title) { SetWindowTextA(w, title); }
inline void setWindowTitleW(NativeWindow w, const std::wstring& title) { SetWindowTextW(w, title.c_str()); }
inline void windowClientSize(NativeWindow w, int& width, int& height) {
  RECT r{};
  GetClientRect(w, &r);
  width = r.right - r.left;
  height = r.bottom - r.top;
}
inline void windowFrameSize(NativeWindow w, int& width, int& height) {
  RECT r{};
  GetWindowRect(w, &r);
  width = r.right - r.left;
  height = r.bottom - r.top;
}
inline void setWindowClientSize(NativeWindow w, int width, int height) {
  SetWindowPos(w, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
inline void setWindowFrameSize(NativeWindow w, int width, int height) {
  SetWindowPos(w, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
inline bool windowMinimized(NativeWindow w) { return IsIconic(w) != 0; }
inline bool windowActive(NativeWindow w) { return GetForegroundWindow() == w; }
inline bool windowVisible(NativeWindow w) { return IsWindowVisible(w) != 0; }
inline void showWindow(NativeWindow w, bool show) { ShowWindow(w, show ? SW_SHOW : SW_HIDE); }
inline void focusWindow(NativeWindow w) { SetFocus(w); }
inline void captureMouse(NativeWindow w, bool on) {
  ShowCursor(!on);
  if (on) {
    RECT r{};
    GetClientRect(w, &r);
    MapWindowPoints(w, nullptr, (POINT*)&r, 2);
    ClipCursor(&r);
  } else {
    ClipCursor(nullptr);
  }
}
inline NativeWindow rootWindow(NativeWindow w) { return GetAncestor(w, GA_ROOT); }
inline void showEngineView(NativeWindow w, bool show) { ShowWindow(w, show ? SW_SHOW : SW_HIDE); }
inline void cursorInWindow(NativeWindow w, int& x, int& y) {
  POINT p{};
  GetCursorPos(&p);
  ScreenToClient(w, &p);
  x = p.x;
  y = p.y;
}
#else
void setWindowTitle(NativeWindow w, const char* title);
void setWindowTitleW(NativeWindow w, const std::wstring& title);
void windowClientSize(NativeWindow w, int& width, int& height);
void windowFrameSize(NativeWindow w, int& width, int& height);
void setWindowClientSize(NativeWindow w, int width, int height);
void setWindowFrameSize(NativeWindow w, int width, int height);
bool windowMinimized(NativeWindow w);
bool windowActive(NativeWindow w);
bool windowVisible(NativeWindow w);
void showWindow(NativeWindow w, bool show);
void focusWindow(NativeWindow w);
void captureMouse(NativeWindow w, bool on);
NativeWindow rootWindow(NativeWindow w);
void showEngineView(NativeWindow w, bool show);
void cursorInWindow(NativeWindow w, int& x, int& y);
#endif

// ---- virtual key codes shared by the shared UI code (Windows values)
#ifndef _WIN32
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_DELETE 0x2E
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_8 0xDF
#endif

// ---- dynamic loading
class Library {
 public:
  Library() = default;
  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

  bool open(const Path& file, bool alteredSearchPath = false) {
#ifdef _WIN32
    h_ = LoadLibraryExW(file.c_str(), nullptr, alteredSearchPath ? LOAD_WITH_ALTERED_SEARCH_PATH : 0);
    return h_ != nullptr;
#else
    (void)alteredSearchPath;
    h_ = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    return h_ != nullptr;
#endif
  }

  template <class T>
  T symbol(const char* name) const {
    if (!h_) return nullptr;
#ifdef _WIN32
    return reinterpret_cast<T>(GetProcAddress(h_, name));
#else
    return reinterpret_cast<T>(dlsym(h_, name));
#endif
  }

  bool valid() const { return h_ != nullptr; }

 private:
#ifdef _WIN32
  HMODULE h_ = nullptr;
#else
  void* h_ = nullptr;
#endif
};

inline std::string sharedLibraryName(const char* base) {
#ifdef _WIN32
  return std::string(base) + ".dll";
#elif defined(__APPLE__)
  return "lib" + std::string(base) + ".dylib";
#else
  return "lib" + std::string(base) + ".so";
#endif
}

// The game loads Vulkan itself before the delay-loaded imports are resolved.
inline bool loadVulkanRuntime() {
#ifdef _WIN32
  static HMODULE h = LoadLibraryW(L"vulkan-1.dll");
  return h != nullptr;
#elif defined(__APPLE__)
  static void* h = nullptr;
  if (!h) {
    const Path dir = executableDirectory();
    const Path lib = dir / "lib";
    const Path frameworks = dir / ".." / "Frameworks";
    for (const Path& p : { lib / "libvulkan.dylib", lib / "libvulkan.1.dylib", lib / "libMoltenVK.dylib",
                           dir / "libMoltenVK.dylib", frameworks / "libvulkan.dylib",
                           frameworks / "libvulkan.1.dylib", frameworks / "libMoltenVK.dylib" }) {
      if (h) break;
      const std::string s = p.lexically_normal().string();
      if (!s.empty()) h = dlopen(s.c_str(), RTLD_NOW | RTLD_LOCAL);
    }
  }
  if (!h) h = dlopen("libvulkan.dylib", RTLD_NOW | RTLD_LOCAL);
  if (!h) h = dlopen("libvulkan.1.dylib", RTLD_NOW | RTLD_LOCAL);
  if (!h) h = dlopen("libMoltenVK.dylib", RTLD_NOW | RTLD_LOCAL);
  // The program is linked to the Vulkan library, so the symbols can already be loaded.
  if (!h && dlsym(RTLD_DEFAULT, "vkCreateInstance")) return true;
  return h != nullptr;
#else
  static void* h = nullptr;
  if (!h) h = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!h) h = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
  return h != nullptr;
#endif
}

}  // namespace platform

#ifndef _WIN32
// No keyboard state query outside Windows; SDL events feed the input instead.
inline short GetKeyState(int) { return 0; }
#endif
