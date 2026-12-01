# Xuan-Yuan Sword: Gates of Firmament VR

A native VR mod for **Xuan-Yuan Sword: Gates of Firmament** (Steam, `SWD6E.exe`). The game's 3D world is rendered
in true per-eye stereo with head tracking, the UI sits on its own panel, and there's an in-headset settings menu
styled after the game's title screen. Works with SteamVR or any other OpenXR runtime.

**Status: 1.0rc1 (release candidate).**

## Features
- Native stereo: the world camera is rendered once per eye with the headset's pose and projection (no alternate-eye or
  depth reprojection tricks), with head tracking.
- Resolution presets from 70 % to 180 % of the headset's recommended size, switchable live. The game's own image
  effects (SMAA, SSAO) run at the eye resolution instead of the 1080p window size.
- Shadows, fog and ambient occlusion cover the whole headset field of view.
- HUD and menus on a floating panel. Full-screen menus get a larger panel.
- Logos and pre-rendered movies show in the headset.
- Battles, the world map, treasure boxes and cutscene cameras are all rendered in stereo.
- In-headset settings menu in the game's style (the game's own LiShu font, night-blue and jade theme).
- LumaSharpen on the 3D view (0–2).
- A 30-second headset video recorder (H.264), under Debug in the settings menu.

## Requirements
- The Steam version of the game. It is a 32-bit Unity 5.0 game.
- A PC VR headset with SteamVR or another OpenXR runtime.
- Steam launch option **`-force-d3d11`**. The game starts in D3D9 by default, and the mod needs D3D11.

## Install
1. Download the release zip and copy `version.dll` and `XrBridgeHost.exe` next to `SWD6E.exe`
   (`...\steamapps\common\SWD6E\`).
2. In Steam: game Properties → Launch Options → `-force-d3d11`.
3. Start SteamVR (or your OpenXR runtime), then start the game.

On first run the mod writes a commented `config.txt` next to the exe and a log, `xuanswordvr.log`. The OpenXR side runs in
`XrBridgeHost.exe` (64-bit), which the mod starts by itself; its log is `xuanswordvr_xrhost.log`.

To uninstall, delete `version.dll`, `XrBridgeHost.exe` and `config.txt`.

## Controls
| | |
|---|---|
| Hold **L3 + R3** (both stick clicks) or press **Insert** | open / close the settings menu |
| **F9** | recenter |
| **F10** | HUD panel on / off |
| **F11** | dump the headset images to BMP (debug) |

Menu pages: **View**, **Display** (resolution preset, full-resolution effects, LumaSharpen), **HUD**, **Debug**
(record 30 seconds of video, saved to `xuanswordvr_recordings\` in the game folder). Changes apply live and are saved
to `config.txt` when the menu closes.

## Troubleshooting
- **Nothing in the headset**: check that the launch option `-force-d3d11` is set and `XrBridgeHost.exe` is next to
  the exe. Then look in `xuanswordvr.log` and `xuanswordvr_xrhost.log`.
- **`version.dll` disappears or can't be copied**: Windows Defender's machine-learning heuristic has flagged the DLL as
  `Trojan:Win32/Bearfoos.B!ml` at least once. That is a false positive, and the full source is in this repository.
  Restore the file from Protection history and add an exclusion for the game folder.
- **Some view is black with only the HUD**: the scene uses a camera the mod doesn't know yet. The log names every camera.
  Add the camera to `world_cameras` in `config.txt`, then report it.

## Repository layout
```
mod/        the game-side mod (version.dll proxy, 32-bit): Unity/Mono layer, stereo rendering, menu, theme
xrbridge/   XrBridgeHost.exe (64-bit OpenXR host) + the client library the mod links
docs/       FINDINGS.md (engine facts, every technical decision, test results), BUILDING.md
licenses/   third-party licenses (the project itself: LICENSE, GPL-3.0)
```

See [docs/BUILDING.md](docs/BUILDING.md) to build from source, and [docs/FINDINGS.md](docs/FINDINGS.md) for how it works.

## License
GPL-3.0, see [LICENSE](LICENSE). Bundled third-party code keeps its own license (below).

## Credits
- Third-party code: Dear ImGui (MIT), MinHook (BSD-2-Clause), the OpenXR SDK loader and headers (Apache-2.0).
  See [licenses/](licenses/) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Xuan-Yuan Sword: Gates of Firmament belongs to its developer and publisher. This is an unofficial fan mod and contains
  no game files. The menu font is loaded at runtime from the user's own game install.
