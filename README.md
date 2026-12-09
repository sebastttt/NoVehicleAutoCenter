# NoVehicleAutoCenter

Disables vehicle camera auto-centering in **GTA VI (Xbox Series build `1.0.2.1`)** so driving uses a free 360-degree mouse camera without console auto-alignment snapping the camera behind the car.

## Features

- Stops the vehicle camera auto-center spring/yaw reset whenever the player is inside a vehicle.
- Always active as soon as loaded (no toggle hotkey required).
- Automatically checks PE `TimeDateStamp` (`0x6AF783D4`), `SizeOfImage` (`0x0B06D000`), and exact hook-site bytes before patching.
- Restores the original call site cleanly on DLL unload.

## Requirements

- **Game:** GTA VI Xbox Series build `1.0.2.1` (`TimeDateStamp = 0x6AF783D4`, `SizeOfImage = 0x0B06D000`)
- **Loader:** [`larpcity/larp`](https://github.com/larpcity/larp) with `ViceHook.dll`
- **OS:** Windows 10 / 11 (x64)

## Installation

1. Download `NoVehicleAutoCenter.asi` from Releases or build it from source.
2. Copy `NoVehicleAutoCenter.asi` into `<GTA6_Launcher>\mods\`.
3. Launch the game through the launcher.

### Uninstall

Delete `NoVehicleAutoCenter.asi` (and optionally `NoVehicleAutoCenter.log`) from `<GTA6_Launcher>\mods\`.

## Building from Source

Requires LLVM/Clang for Windows x64 (for example MSYS2 UCRT64 `mingw-w64-ucrt-x86_64-clang`):

```powershell
# PowerShell build script (outputs dist\NoVehicleAutoCenter.asi)
./build.ps1
```

Or with `make` / `clang` directly:

```bash
make
# or:
clang -shared -O2 -Wall -Wextra -Werror -o dist/NoVehicleAutoCenter.asi src/NoVehicleAutoCenter.c -lpsapi -luser32
```

## Troubleshooting

- Check `<GTA6_Launcher>\mods\NoVehicleAutoCenter.log` after launching the game.
- Expected log entries:
  - `hook installed: vehicle camera auto-center OFF (free 360 camera always active)`
  - `first vehicle camera auto-center bypass applied` (once you enter a vehicle)
- If the log mentions a call-site mismatch or unexpected build stamp, verify your game build is `1.0.2.1` and no other mod hooks `RVA 0x007C5EE1`.

## Compatibility

- **Multiplayer:** Singleplayer / offline only.
- **Conflicts:** Hooks `RVA 0x007C5EE1` (`0x00B69900`). Compatible with `CameraViewCycle`, `CarControls`, `FlightControls`, and `NoVignette`.

## Credits & AI Disclosure

- **Credits:** Based on the build `1.0.2.1` auto-center call-site hook and ECS research from [`Darner / larpcity/larp`](https://github.com/larpcity/larp) (`GPL-3.0`) and `ViceHook.dll`.
- **AI Disclosure:** Developed with the assistance of Google Antigravity (AI coding assistant).

## License

Licensed under the [GNU General Public License v3.0](./LICENSE).
