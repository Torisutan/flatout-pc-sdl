// What a window of the game is, for the files that work with SDL.
#ifndef PORT_WINDOW_H
#define PORT_WINDOW_H

#include <string>
#include <SDL3/SDL.h>
#include <windows.h>

struct HWND__ { WNDPROC m_procedure; std::string m_class; int m_width, m_height; SDL_Window *m_window; SDL_GLContext m_context; bool m_vulkan, m_followsRays; };

// GpuRenderer.cpp. A window for Vulkan must not be one for OpenGL. False: there is no Vulkan
bool OpenGpuWindow(SDL_Window *window);
bool SetGpuVsync(bool wanted);	// whether it waits for the screen
void CloseGpuWindow();
// PathRenderer.cpp. False: there is no card for it
bool OpenPathWindow(SDL_Window *window);
void ClosePathWindow();

#endif
