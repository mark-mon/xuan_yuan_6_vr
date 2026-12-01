#pragma once
#include <cstdint>
// Unity < 5.2: emulated GL.IssuePluginEvent(IntPtr callback, int id) (see legacy_events.cpp).
namespace uxr::unity::legacy {
void Install();   // sets I.GL_IssuePluginEvent; call from unity::Init when only the legacy (int) overload exists
void Stats(uint32_t* issued, uint32_t* ran, uint32_t* lost);   // since the last call
}
