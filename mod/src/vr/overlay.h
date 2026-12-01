// Screen Space Overlay canvases -> our own HUD camera (see overlay.cpp). Main thread only.
#pragma once
#include "../unity/il2cpp.h"

namespace uxr::overlay {
// Converts any new root Overlay canvas; creates the HUD camera on first use. Returns the number converted this call.
int Convert(il2cpp::Object* hudRT, bool enabled);
il2cpp::Object* Camera();   // our HUD camera (nullptr until created)
} // namespace uxr::overlay
