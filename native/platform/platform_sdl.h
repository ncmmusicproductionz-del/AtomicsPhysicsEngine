// SDL2 window, input and OpenGL helpers for Linux and macOS. Include after platform.h.
// Only non-Windows builds include this header.
#pragma once
#ifndef _WIN32
#include "platform.h"
#include <SDL.h>
#include <SDL_syswm.h>
#include <algorithm>
#include <functional>

// Xlib, pulled in by SDL_syswm.h on Linux, defines these names as macros. They collide with engine enums and members.
#ifdef None
#undef None
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef Status
#undef Status
#endif
#ifdef True
#undef True
#endif
#ifdef False
#undef False
#endif
#ifdef Success
#undef Success
#endif
#ifdef Always
#undef Always
#endif
#ifdef Complex
#undef Complex
#endif
#ifdef Extern
#undef Extern
#endif
#ifdef Register
#undef Register
#endif

#ifdef __APPLE__
extern "C" {
void* atomicsMetalViewForWindow(SDL_Window* window);
void atomicsMetalViewShow(void* layer, bool show);
}
#endif

namespace platform {
namespace sdl {

inline SDL_Window* window = nullptr;
inline SDL_GLContext gl = nullptr;
inline std::function<void(const SDL_Event&)> engineEvent;

inline NativeWindow nativeWindow() {
  NativeWindow w;
  if (!window) return w;
#ifdef __APPLE__
  // A CAMetalLayer-backed subview sits above the OpenGL menu view.
  w.display = atomicsMetalViewForWindow(window);
  w.window = 0;
#else
  SDL_SysWMinfo info;
  SDL_VERSION(&info.version);
  if (!SDL_GetWindowWMInfo(window, &info)) return w;
#if defined(__linux__)
  if (info.subsystem == SDL_SYSWM_X11) {
    w.display = info.info.x11.display;
    w.window = static_cast<unsigned long>(info.info.x11.window);
  }
#endif
#endif
  return w;
}

// Windows virtual-key codes for the shared menu and engine input.
inline int vkKey(SDL_Keycode k) {
  switch (k) {
    case SDLK_BACKSPACE: return VK_BACK;
    case SDLK_TAB: return VK_TAB;
    case SDLK_RETURN: return VK_RETURN;
    case SDLK_KP_ENTER: return VK_RETURN;
    case SDLK_ESCAPE: return VK_ESCAPE;
    case SDLK_SPACE: return VK_SPACE;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return VK_SHIFT;
    case SDLK_LCTRL: case SDLK_RCTRL: return VK_CONTROL;
    case SDLK_LALT: case SDLK_RALT: return VK_MENU;
    case SDLK_LEFT: return VK_LEFT;
    case SDLK_UP: return VK_UP;
    case SDLK_RIGHT: return VK_RIGHT;
    case SDLK_DOWN: return VK_DOWN;
    case SDLK_PAGEUP: return VK_PRIOR;
    case SDLK_PAGEDOWN: return VK_NEXT;
    case SDLK_DELETE: return VK_DELETE;
    case SDLK_F1: return VK_F1;
    case SDLK_F2: return VK_F2;
    case SDLK_F3: return VK_F3;
    case SDLK_F4: return VK_F4;
    case SDLK_F5: return VK_F5;
    case SDLK_F6: return VK_F6;
    case SDLK_F7: return VK_F7;
    case SDLK_F8: return VK_F8;
    case SDLK_F9: return VK_F9;
    case SDLK_F10: return VK_F10;
    case SDLK_F11: return VK_F11;
    case SDLK_F12: return VK_F12;
    default: break;
  }
  if (k >= 32 && k < 127) return k >= 'a' && k <= 'z' ? static_cast<int>(k - 'a' + 'A') : static_cast<int>(k);
  return -1;
}

}  // namespace sdl

inline void setWindowTitle(NativeWindow w, const char* title) {
  (void)w;
  if (sdl::window) SDL_SetWindowTitle(sdl::window, title ? title : "");
}

inline void setWindowTitleW(NativeWindow w, const std::wstring& title) {
  setWindowTitle(w, narrow(title).c_str());
}

inline void windowClientSize(NativeWindow w, int& width, int& height) {
  (void)w;
  width = height = 1;
  if (sdl::window) SDL_GetWindowSize(sdl::window, &width, &height);
}

inline void windowFrameSize(NativeWindow w, int& width, int& height) { windowClientSize(w, width, height); }

inline void setWindowClientSize(NativeWindow w, int width, int height) {
  (void)w;
  if (sdl::window) SDL_SetWindowSize(sdl::window, std::max(1, width), std::max(1, height));
}

inline void setWindowFrameSize(NativeWindow w, int width, int height) { setWindowClientSize(w, width, height); }

inline bool windowMinimized(NativeWindow w) {
  (void)w;
  return sdl::window && (SDL_GetWindowFlags(sdl::window) & SDL_WINDOW_MINIMIZED) != 0;
}

inline bool windowActive(NativeWindow w) {
  (void)w;
  return sdl::window && (SDL_GetWindowFlags(sdl::window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

inline bool windowVisible(NativeWindow w) {
  (void)w;
  return sdl::window && (SDL_GetWindowFlags(sdl::window) & SDL_WINDOW_SHOWN) != 0 &&
         !(SDL_GetWindowFlags(sdl::window) & SDL_WINDOW_HIDDEN);
}

inline void showWindow(NativeWindow w, bool show) {
  (void)w;
  if (!sdl::window) return;
  if (show) SDL_ShowWindow(sdl::window);
  else SDL_HideWindow(sdl::window);
}

inline void focusWindow(NativeWindow w) {
  (void)w;
  if (sdl::window) SDL_RaiseWindow(sdl::window);
}

inline void captureMouse(NativeWindow w, bool on) {
  (void)w;
  if (on) {
    SDL_SetRelativeMouseMode(SDL_TRUE);
    SDL_ShowCursor(SDL_DISABLE);
  } else {
    SDL_SetRelativeMouseMode(SDL_FALSE);
    SDL_ShowCursor(SDL_ENABLE);
  }
}

inline NativeWindow rootWindow(NativeWindow w) { return w; }

inline void showEngineView(NativeWindow w, bool show) {
#ifdef __APPLE__
  atomicsMetalViewShow(w.display, show);
#else
  (void)w;
  (void)show;
#endif
}

inline void cursorInWindow(NativeWindow w, int& x, int& y) {
  (void)w;
  x = y = 0;
  if (sdl::window) {
    SDL_GetGlobalMouseState(&x, &y);
    int wx = 0, wy = 0;
    SDL_GetWindowPosition(sdl::window, &wx, &wy);
    x -= wx;
    y -= wy;
  }
}

}  // namespace platform
#endif
