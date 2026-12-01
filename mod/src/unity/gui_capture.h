#pragma once
#include <cstddef>
#include "il2cpp.h"
// OnGUI GUI.DrawTexture capture (logos, AVPro movies, fades) -> replayed into the HUD texture. See gui_capture.cpp.
namespace uxr::unity::gui {
bool Install();                             // hook GUI.DrawTexture (main thread, after unity::Init)
void BeginFrame(int screenW, int screenH);  // start of a frame: last frame's draws become the replay list
float LastCover();                          // screen fraction covered by last frame's biggest draw
size_t LastCount();
void Replay(il2cpp::Object* rt);            // draw last frame's GUI textures into rt (main thread)
}
