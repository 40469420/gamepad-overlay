# Gamepad Overlay

Show stick movement, trigger pulls and button presses directly in OBS Studio. Pick an Xbox or PlayStation layout, then style it in the Controller Customizer while you watch the preview.

**[Download for Windows x64](https://github.com/40469420/gamepad-overlay/releases/download/v1.0.0/gamepad-overlay-v1.0.0-setup.exe)** · [Manual ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v1.0.0/gamepad-overlay-v1.0.0-windows-x64.zip) · [Release notes](https://github.com/40469420/gamepad-overlay/releases/tag/v1.0.0)

| Xbox · Satin White | PlayStation · Sakura |
|:---:|:---:|
| ![Satin White Xbox with Ink in Water stick wells and Bad Apple on the LCD](docs/satin.gif) | ![Pink PlayStation shell with moving koi and illuminated buttons](docs/sakura.gif) |

Both previews use the plugin renderer with simulated input. The Xbox LCD plays Bad Apple, and the PlayStation LCD shows scrolling text.

## Get started

1. Close OBS Studio. Run the installer and confirm the detected OBS folder. For portable OBS, extract the manual ZIP into the folder containing `bin`, `data` and `obs-plugins`. Merge the two folders when prompted.
2. Open OBS. Under **Sources**, select **+ → Gamepad Overlay**.
3. Open **Properties → Open Controller Customizer**. Select your controller slot and layout, then move a stick to check the preview.
4. Open **Presets**, choose a look, select **Load preset**, then **Apply**.

Built for Windows x64 and OBS Studio 33.0.3. Both layouts read XInput. If your PlayStation controller doesn't respond, check that Windows exposes it as an XInput device and try another slot.

## Make it yours

- **Stick wells** — Set each stick independently. Try Koi Pond, Liquid Mercury or Aurora, then layer trails, radar blips and rim impacts.
- **Shell and buttons** — Change materials, lighting, button colors, icons and press depth. Add your own animated shell skin.
- **LCD** — Play a GIF, show Spotify desktop playback, combine both, or arrange custom layers. The circular logo display can play its own GIF.
- **Presets** — Save your setup as JSON before experimenting. Keep your media files in place when moving a preset between PCs, or select them again on the destination PC.

## Build from source

To build the installer, use the [complete source ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v1.0.0/gamepad-overlay-v1.0.0-source.zip). If building from a Git checkout, copy `bad-apple.gif` from the manual ZIP to `data/obs-plugins/gamepad-overlay/` before staging.

Use Visual Studio 2022 with C++ build tools, the Windows SDK, CMake 3.24 or newer and matching x64 [OBS development files](https://github.com/obsproject/obs-studio/tree/33.0.3).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-dev"
cmake --build build --config Release
cmake --install build --config Release --prefix stage
```

The OBS package should export `OBS::libobs`. For separate headers and libraries, replace the prefix argument with `-DOBS_INCLUDE_DIR="C:/path/to/include" -DOBS_IMPORT_LIBRARY="C:/path/to/obs.lib"`. Include the generated OBS configuration header.

[Report an issue](https://github.com/40469420/gamepad-overlay/issues) · [Machixo on X](https://x.com/Machixo) · [Stick Abuse](https://stick.adderall.pro)
