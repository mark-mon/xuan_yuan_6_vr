# Building

Two binaries ship together:

| Binary | Arch | Source | Build |
|---|---|---|---|
| `version.dll` | x86 (the game is 32-bit) | `mod/` | `mod/build_x86.sh` |
| `XrBridgeHost.exe` | x64 (OpenXR runtimes are 64-bit) | `xrbridge/` | `xrbridge/build.sh` (or `build_win_host.cmd` with MSVC) |

## Toolchain (Linux cross-build, what the releases use)
clang-cl + lld-link (zig 0.17's clang 22) against the MSVC libraries and the Windows SDK 10.0.28000.0.

`$TC` is a folder containing:
- `include/` with the MSVC headers, and `lib/x86` plus `lib/x64` with the MSVC libs;
- `Include/10.0.28000.0/{ucrt,um,shared}` and `Lib/10.0.28000.0/{ucrt,um}/{x86,x64}`;
- `build.sh`, the clang-cl wrapper.

`mod/tools/setup_toolchain.sh <archive.zip>` unpacks such an archive into `$TC`. It also adds the lowercase and
alternate-spelling aliases that the case-sensitive Linux filesystem needs, and writes the wrapper. MSVC and SDK files
aren't redistributable, so get them from your own Visual Studio Build Tools install (or a tool like `xwin`) and keep
the layout above.

```sh
export TC=/path/to/toolchain
mod/build_x86.sh          # -> mod/dist/x86/version.dll (+ .pdb)
xrbridge/build.sh         # -> xrbridge/dist/XrBridgeHost.exe (+ the D3D9 test client)
```

## Windows host build
`xrbridge\build_win_host.cmd` builds `XrBridgeHost.exe` with Visual Studio 2026 Build Tools. Adjust `VCVARS` at the
top for another version. There is no MSVC project for the mod yet; any MSVC x86 build needs the flags and source list
from `mod/build_x86.sh`, and `src/loader/version.def`.

## Notes
- The mod's x86 `version.dll` proxy exports are naked stubs (see FINDINGS.md). Don't replace them with a generic C
  forwarder.
- `mod/third_party/xrbridge` is the client half of `xrbridge/`. Keep `include/xrbridge/ipc.h` identical in both.
- The version string is `UNITYVR_VERSION` in `mod/src/game.h`. It shows in the log and the settings menu title.
