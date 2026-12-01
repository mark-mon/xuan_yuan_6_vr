# Xuan-Yuan Sword: Gates of Firmament VR (SWD6E) — findings

## The game
| | |
|---|---|
| Steam | app 427030, `D:\SteamLibrary\steamapps\common\SWD6E\SWD6E.exe` |
| Engine | **Unity 5.0.2f1**, monolithic player exe (no UnityPlayer.dll), **x86 (32-bit)**, legacy Mono (`SWD6E_Data\Mono\mono.dll`) |
| Graphics | **D3D9 by default**. `-force-d3d11` works (D3D11 feature level 11.0). In D3D11 the Unity log reports 3 unsupported shaders: `Marmoset/Transparent/Cutout/{Specular IBL, Diffuse IBL, Bumped Diffuse IBL}` ("All passes removed") -> cut-out objects using them may be invisible in D3D11 (not seen yet; compare with D3D9 if something is missing) |
| Colour space | Linear (eye RTs = R8G8B8A8_TYPELESS written as sRGB) |
| Loader | the exe imports VERSION.dll -> `version.dll` proxy (x86 naked-jump stubs) |
| UI | NGUI-style orthographic cameras, no uGUI canvases |

## Cameras (probe, 2026-11-30)
| Camera | What | Notes |
|---|---|---|
| `Main Camera` | world, gameplay | fov 45 in the field (fov 60 at the title), mask 0xfffcf7ff / 0xfffeffff; re-created on scene loads |
| `Camera_1`, `Camera_2` … `Camera_4-2`, `Camera_pig1` … | cutscene cameras (one per shot, most disabled) | config `Camera_*` (wildcard added in 0.1.8; never matches an ortho camera) |
| `Camera` | UI (ortho, layer 16, depth 2, clear depth) | HUD camera |
| `Camera__Depth 1` | UI (ortho, layer 4, depth 1) | HUD camera (intro text / overlays) |
| `BigMap Camera` | 3D world map (mask layer 11, fov 60, far 5000) | world camera since 0.1.13 |
| `boxCamera_1` | treasure box close-up (clear depth, fov 50) | world camera (`boxCamera_*`) since 0.1.13 |
| `FightCamera` | battle 3D view (fov 50, mask 0x00043800); Main Camera disabled during battle | world camera since 0.1.13 |
| `FightEffectCamera` | battle effects overlay (ortho, layer 13, depth 3, at y=5022) | HUD camera since 0.1.13 |

Profile defaults (src/game.h, 0.1.13): `world_cameras = Main Camera,FightCamera,Camera_*,BigMap Camera,boxCamera_*`,
`hud_cameras = Camera,Camera__Depth 1,FightEffectCamera`. Older default lists in a user's config.txt are upgraded at load
(stereo.cpp `upgrade`, logged "was an old default"); edited lists are kept.

## What had to change for a 32-bit Unity 5.0 game (shared Unity VR 0.1.8, x86 build)
1. **x86 build** (`build_x86.sh`): toolchain = libs from `toolchain32bit.zip` + headers from `toolchain64bit.zip`
   (the 32-bit zip has no headers). Extract both into one folder, add `lib/x86 -> Lib/x86`,
   then run the case-alias/wrapper part of `tools/setup_toolchain.sh` (its pip step fails on a yanked wheel; ziglang 0.17
   was already installed).
2. **version.dll proxy on x86**: the x64 generic 8-argument stdcall forwarder would unbalance the stack (callee pops).
   x86 exports are naked stubs `push idx; call ResolveProxy; add esp,4; jmp eax`.
3. **OpenXR through XrBridge** (`src/vr/xrout_bridge.cpp`, same `xrout.h` interface as the in-process output):
   4 keyed-mutex shared atlases on Unity's own D3D11 device (render thread), layout `[L | R]` over `[HUD]`, legacy shared
   handles. Host = `XrBridgeHost.exe` (x64) next to the game exe, launched by the mod, log `xuanswordvr_xrhost.log`.
   The in-headset vrkit menu is not available in this build yet (it lived on the in-process XR thread).
4. **Vertical flip in the host**: Unity D3D RTs are upside down. XrBridge got `IpcShared::flipFlags`
   (`FLIP_EYES_Y | FLIP_HUD_Y`, was `reserved[0]`, so protocol v6 stays compatible: old mods write 0) and the host blit
   shader flips (`flipH` constant); any flip forces the blit path. Client: `ClientSetFlip()`. Patched sources:
   `mod/third_party/xrbridge` (client) and `xrbridge/` (host).
5. **No `GL.IssuePluginEvent(IntPtr,int)` before Unity 5.2** (only the `(int)` overload, which calls registered native
   plugins). `src/unity/legacy_events.cpp` emulates it: 16 tiny marker RenderTextures; the main thread activates marker k
   and `GL.Clear`s it; a MinHook on `ID3D11DeviceContext::ClearRenderTargetView` (vtable 50) sees the marker on Unity's
   render thread, in command order, and runs the callback (and skips the clear). Verified: every submitted frame arrives.
6. No `Application.InvokeOnBeforeRender` (< 2017.1): per-frame work from `Canvas.SendWillRenderCanvases` (existing fallback).
7. Legacy mono.dll lacks `mono_string_chars/length`, `mono_array_length`, `mono_domain_get_friendly_name` (optional, handled).
   `m_CachedPtr` at +12 on x86.

## Results
- 004 (2026-11-30): gameplay in Youxiong Village, **native per-eye stereo verified** from the host's swapchain dumps
  (upright, correct colours, parallax on near objects, far scenery identical), 2748x2880 per eye (null HMD), 59-60 game
  fps paced by the host (null driver runs the host at 60 Hz), submitted = game frames, no-slot 0.
- 005: **HUD layer verified** (minimap, location + time, skill panel, treasure icon; upright) with the NGUI cameras in
  `hud_cameras`; the desktop window then shows the world without UI. Cutscene -> world camera `Camera_1`, back to
  `Main Camera` after. Unity re-creates the HUD RT on scene loads (handled: "released by Unity; re-created").


## 0.1.9: resolution fix, presets, themed menu (2026-11-30, tests 006-007)
- **Blur cause**: the Main Camera's image effects size buffers from `Screen.width/height` in `OnRenderImage`
  (IL scan of Assembly-CSharp: `SMAA.OnRenderImage`, firstpass `ScreenSpaceAmbientObscurance`, `NoiseAndScratches`).
  Each eye was processed at window size (1680x1050 here) and stretched to the eye RT -> stair-stepped, soft image.
  **Fix**: hook the native icalls `UnityEngine.Screen::get_width/get_height` (Mono: `mono_lookup_internal_call` on the
  MethodInfo; IL2CPP: `il2cpp_resolve_icall`; new `il2cpp::IcallAddress`) and return the eye size while
  `stereo::g_inOwnRender` (option `eye_screen_size`, live). Edge-sharpness metric of the eye dump 4.3 -> 6.9; visually clean.
  The HUD cameras still see the window size (NGUI layout unchanged).
- **Presets** extended: Extreme 160%, Max 180% (per axis). Max = 4946x5184 per eye, atlases 9892x6234, stable,
  process 713 MB (exe is large-address-aware), but 32.6 ms GPU / 27 fps on the 5070 vs 10.6 ms / 60 fps at 100%.
- **Settings menu on x86**: vrkit runs on Unity's render thread inside `xrout_bridge::SubmitRenderThread` with Unity's
  device (vrkit uses its own ID3D11DeviceContextState, so Unity's bindings are untouched; its ClearRenderTargetView
  passes through the legacy-events hook). The menu texture is copied into a 4th atlas region next to the HUD
  (`TextureSet::settingsRect`), `SLOT_SETTINGS` makes the host show it on a world-locked quad (host, `xrbridge/src/host/main.cpp`). vrkit core = sharedtools\menu_theme_kit version (loadFonts / drawFrame / Inject).
- **Theme** (`src/vr/xs_theme.cpp`): font = the game's DFPLiShuW5 (DynaFont LiShu W5), the Font asset in
  `Assetbundles\GUI_EN\Font.unity3d` (UnityRaw = uncompressed; m_FontData TTF = int32 length + sfnt, found by scanning;
  9.18 MB, Latin + CJK). Colours from the title screen: night-blue panel with stars, jade frame (72,150,128), off-white
  text with a cyan glow (80,220,255) and a glowing swirl emblem on the selection, ink-brush bands, pale-gold values
  (214,194,136). Option `menu_game_style`.

## 0.1.10: headset recorder in the host, full-view shadows (2026-11-30, test 008; user log on his 5090)
- **User's headset run (0.1.9, RTX 5090, SteamVR lighthouse, 3980x3424 per eye, 90 Hz)**: steady 90 game fps at Native;
  presets switch live (1.2 -> 4776x4108, up to 1.8 -> 7164x6164); no errors.
- **Dim window following the head** (user): the eye renders set only the projection MATRIX; the camera's
  `fieldOfView` stayed 45 (aspect from the RT). Unity's shadow cascades / the game's GlobalFog / SSAO size themselves
  from fieldOfView + aspect -> shadows only inside the game's 45-degree frustum, the rest unshadowed (brighter).
  Fix (`match_camera_fov`, default on, menu View "Shadows/fog cover full view"): per eye, before set_projectionMatrix,
  `Camera.set_fieldOfView(2*atan(max(tanUp,tanDown)))` and `set_aspect(max(tanL,tanR)/max(tanU,tanD))`; after the
  eyes: fieldOfView restored, `ResetAspect()`. Test 008 same spot on/off: top-right of the view (tree, house) -13.6 mean
  (shadows present), centre unchanged.
- **Recorder** = sharedtools\vrkit `vrkit_record` built into XrBridgeHost (D3D11 front-end); IPC recordRequest /
  recordState / recordSec / recordClipSec (from reserved); game menu Debug "Record 30 seconds video" ->
  `xrout::RequestRecord(30)` (closes the menu), status "REC m:ss" in the menu status line. Host keeps private copies of
  eye / HUD / settings images per fetched frame (only while recording) and submits every headset frame with the layer
  poses; HUD and settings quads as overlays; game menu mode = panel over black. Files `<game>\xuanswordvr_recordings\`.
  Test 008: 30 s clip, 1789 frames, H.264 3040x1600 via NVENC (5070), 6 dropped (queue full), stereo halves + HUD
  overlay verified in a decoded frame. Trigger files record.clip / record.start / record.stop in the game folder.
- Host build needs /EHsc /std:c++20 -DNOMINMAX (vrkit_record uses std::min/max) + MF libs (xrbridge/build.sh).

## 0.1.11: movies in the headset, options forced (2026-12-01, tests 009-011)
- User: match_camera_fov "worked perfectly" -> forced on, removed from the menu (config key ignored); same for
  menu_game_style.
- **Movies / logos black in the headset** (sound only): the game plays them with AVPro Windows Media
  (Plugins\AVProWindowsMedia.dll; e.g. `assetbundles/Mart/TrgC_54.unt`, 1920x1080 YUY2 @ 30) and shows them with
  `AVProWindowsMediaGUIDisplay.OnGUI` -> `GUI.DrawTexture`; logos `Logo.OnGUI`, fades `M_ScreenWipes.OnGUI` (IL scan).
  OnGUI goes to the back buffer after all cameras -> never in the eye / HUD RTs. During them the world camera is a
  `Main Camera` at (0,1,-10) looking at nothing.
- **Fix** `src/unity/gui_capture.cpp` (generic, kit material): MinHook on the JIT code of managed
  `GUI.DrawTexture(Rect, Texture, ScaleMode, bool, float)` (Mono x86: Rect by value on the stack, cdecl, trailing
  MethodInfo). For `Event.current.type == Repaint` it records texture (GC handle), rect after
  GUI.CalculateScaledTextureRects logic (StretchToFill / ScaleAndCrop / ScaleToFit), and GUI.color. stereo::OnFrame
  (start of the next frame) swaps the list, and just before the render-thread submit replays it into the HUD RT:
  RenderTexture.active = HUD, GL.PushMatrix, `GL.LoadPixelMatrix(0, W, 0, H)` (bottom 0 / top H: GL drawing into an RT is
  not stored upside down like camera output, and the host flips the HUD), `Graphics.DrawTexture(Rect, Texture, Rect src,
  0,0,0,0, Color*0.5, null)`. A draw covering > 50 % of the screen -> that frame is a menu frame (big panel, eyes skipped).
  - Pitfall (test 009 crash, 0xC0000005 at SWD6E.exe+0x2269a4 from Graphics.DrawTexture): Unity 5.0 has two 8-argument
    Graphics.DrawTexture overloads; FindMethod by count got (..., int, Material) and the Color was read as a Material.
    Use the unique 9-argument (..., Color, Material).
  - Graphics.DrawTexture's neutral colour is 0.5 (GUI colour * 0.5).
- Tests 010/011: logo and intro movie (credits readable, letterboxed 16:9 in the 16:10 HUD) on the menu panel,
  "gui capture: full-screen GUI draw started/ended" per clip, no errors.

## 0.1.12: LumaSharpen (2026-12-01, test 012)
- User: movies "work perfectly". Asked for vrkit LumaSharpen under Display.
- Done in XrBridgeHost's blit shader (sharedtools\vrkit\lumasharpen.md algorithm): the host samples with Load, so the 4
  diagonal half-texel bilinear taps are written as the equivalent 3x3 [1 2 1]/16 kernel, clamped to the eye region;
  applied to the gamma-encoded colour before the sRGB linearize, eyes only (HUD / menu / settings untouched).
  cbuffer 16 -> 32 bytes (sharpen, region size). IPC `IpcShared::sharpenEyes` (from reserved, live), client
  `ClientSetSharpen`, game `xrout::SetSharpen`; menu Display "LumaSharpen" 0..2 step 0.05, config `luma_sharpen` (0).
  Note: only on the host's blit path (always taken here because of the flip; a game without flip/format conversion
  would need the blit forced when sharpen > 0).
- Test 012 (1.0, same spot as 008): edge gradient 6.0 -> 8.5, mean brightness unchanged (107.1), no halos visible.

## 0.1.13: battles / world map / treasure box cameras (2026-12-01, user recording + test 013)
- User (0.1.12 on his 5090): entering battle -> headset shows only the HUD on black, the desktop shows the battle.
  His log: battle = `FightCamera` (perspective) + `FightEffectCamera` (ortho overlay), Main Camera disabled ->
  no listed world camera rendered -> menu mode (stats "stereo 0 menu-only 900"). Recording rec_20261201_055724
  (3712x1600, 2681 frames, his headset 3980x3424 x 1.10) confirmed: party HUD + damage numbers on black.
  Same pattern earlier in his log for `BigMap Camera` (world map, 3x) and `boxCamera_1` (treasure box).
- Fix: profile lists above + config upgrade of the old defaults. Test 013: upgrade logged, gameplay / cutscene camera
  switching unchanged, no errors. Battle / map / box not reproducible on the test PC (village start save; M is not the
  map key) -> user check.
- **Confirmed by the user in the headset (2026-12-01): "works great"**. Released as 1.0rc1.
