// CT.ENGINE - drawing backends: DirectX 11 or OpenGL (OpenGL is the safe choice inside Winlator / GameHub)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "winutil.h"

enum class Backend { None, DX11, OpenGL };

// Creates the device for this window and starts the Dear ImGui renderer. On failure everything is released.
bool RenderInit(HWND hwnd, Backend b, std::string& err);
void RenderShutdown();
Backend RenderBackend();
const char* RenderName();
bool RenderSupportsLayered();  // whole-window transparency for the bubble

void RenderNewFrame();
void RenderDraw(int w, int h);   // clear + draw the current ImGui draw data
void RenderPresent(bool vsync);
void RenderResize(int w, int h);
unsigned long long RenderCreateTexture(const void* rgba, int w, int h);  // ImTextureID
bool RenderReadPixels(std::vector<uint8_t>& rgba, int& w, int& h);      // top-down RGBA of the last drawn frame
