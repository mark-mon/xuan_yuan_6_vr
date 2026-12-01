#!/bin/bash
# x86 build of Unity VR for 32-bit Unity games (Xuan-Yuan Sword: Gates of Firmament = SWD6E.exe, Unity 5.0.2f1, Mono).
# OpenXR runs in the 64-bit XrBridgeHost.exe (xrbridge/ in this repository);
# this DLL talks to it through src/vr/xrout_bridge.cpp (OpenXR itself runs in xrbridge/).
#   dist/x86/version.dll  -> next to the game exe, together with XrBridgeHost.exe. Start the game with -force-d3d11.
# Toolchain: $TC = clang-cl/lld-link wrapper over MSVC x86 libs + Windows SDK, see docs/BUILDING.md.
set -e
cd "$(dirname "$0")"
B=${TC:?set TC to the toolchain folder, see docs/BUILDING.md}/build.sh
mkdir -p build/x86 dist/x86
CFLAGS="/O2 /Zi /W3 /arch:SSE2 /Isrc /Ivrkit /Ivrkit/third_party/imgui /Ithird_party/minhook/include /Ithird_party/xrbridge/include \
 -D_CRT_SECURE_NO_WARNINGS -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUXR_BRIDGE \
 -Wno-unused-function -Wno-missing-field-initializers -Wno-unknown-pragmas -Wno-sign-compare -Wno-unused-variable \
 -Wno-unused-command-line-argument"
SRC="src/main.cpp src/loader/version_proxy.cpp src/common/log.cpp src/common/config.cpp src/common/watchdog.cpp \
 src/unity/il2cpp.cpp src/unity/mono.cpp src/unity/unity.cpp src/unity/probe.cpp src/unity/legacy_events.cpp src/unity/gui_capture.cpp \
 src/vr/stereo.cpp src/vr/overlay.cpp src/vr/xrout_bridge.cpp src/vr/perf.cpp \
 third_party/xrbridge/src/client/client.cpp \
 vrkit/vrkit_options.cpp vrkit/vrkit_input.cpp vrkit/vrkit_menu.cpp vrkit/vrkit_menu_core.cpp src/vr/xs_theme.cpp \
 vrkit/third_party/imgui/imgui.cpp vrkit/third_party/imgui/imgui_draw.cpp vrkit/third_party/imgui/imgui_tables.cpp \
 vrkit/third_party/imgui/imgui_widgets.cpp vrkit/third_party/imgui/imgui_impl_dx11.cpp \
 third_party/minhook/src/buffer.c third_party/minhook/src/hook.c third_party/minhook/src/trampoline.c \
 third_party/minhook/src/hde/hde32.c"
$B x86 dist/x86/version.dll $CFLAGS /LD /Fobuild/x86/ /Fdbuild/x86/version.pdb $SRC \
   /link /DEF:src/loader/version.def /DEBUG /PDB:dist/x86/version.pdb \
   user32.lib advapi32.lib d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib shlwapi.lib pathcch.lib ole32.lib shell32.lib
rm -f dist/x86/version.lib dist/x86/version.exp
ls -la dist/x86
