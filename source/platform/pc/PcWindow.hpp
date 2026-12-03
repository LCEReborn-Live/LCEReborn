#ifndef PLATFORM_PC_PCWINDOW_HPP
#define PLATFORM_PC_PCWINDOW_HPP

struct SDL_Window;

typedef void (*PcDropHandler)(const char* path, void* context);

bool PcWindowCreate(int width, int height);
void PcWindowDestroy();
void PcWindowShow();
void PcWindowSwap();
bool PcWindowIsMinimized();
void PcWindowGetDrawableSize(int* width, int* height);
void* PcWindowGetProcAddress(const char* name);
void PcPumpEvents();
#if !LCE_PLATFORM_SWITCH
bool PcWindowIsFullscreen();
void PcWindowSetFullscreen(bool fullscreen);
#endif
bool PcWindowIsVSync();
void PcWindowSetVSync(bool enabled);
SDL_Window* PcWindowHandle();
void PcWindowSetDropHandler(PcDropHandler handler, void* context);

#endif
