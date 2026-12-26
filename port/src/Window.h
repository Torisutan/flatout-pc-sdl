// What a window of the game is, for the files that work with SDL.
#ifndef PORT_WINDOW_H
#define PORT_WINDOW_H

#include <string>
#include <SDL3/SDL.h>
#include <windows.h>

struct HWND__ { WNDPROC m_procedure; std::string m_class; int m_width, m_height; SDL_Window *m_window; SDL_GLContext m_context; };

#endif
