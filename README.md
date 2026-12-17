# Gamepad Overlay

[GPL-3.0-only](LICENSE) · [Copyright and attribution](#license-and-attribution)

Show stick movement, trigger pulls and button presses directly in OBS Studio. Pick an Xbox or PlayStation layout, then style it in the Controller Customizer while you watch the preview.

**[Download for Windows x64](https://github.com/40469420/gamepad-overlay/releases/download/v1.5.1/gamepad-overlay-v1.5.1-setup.exe)** · [Manual ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v1.5.1/gamepad-overlay-v1.5.1-windows-x64.zip) · [Gaming PC sender](https://github.com/40469420/gamepad-overlay/releases/download/v1.5.1/gamepad-overlay-v1.5.1-sender.zip) · [Release notes](https://github.com/40469420/gamepad-overlay/releases/tag/v1.5.1)

| Xbox · Satin White | PlayStation · Sakura |
|:---:|:---:|
| ![Satin White Xbox with Ink in Water stick wells and Bad Apple on the LCD](docs/satin.gif) | ![Pink PlayStation shell with moving koi and illuminated buttons](docs/sakura.gif) |

## Get started

1. Close OBS Studio. Run the installer and confirm the detected OBS folder. For portable OBS, extract the manual ZIP into the folder containing `bin`, `data` and `obs-plugins`. Merge the two folders when prompted.
2. Open OBS. Under **Sources**, select **+ → Gamepad Overlay**.
3. Open **Properties → Open Controller Customizer**. In **Appearance**, choose your input device and layout, then move a stick to check the preview.
4. Open **Presets**, choose a look, select **Load preset**, then **Apply**.

The Windows x64 plugin supports SDL3 and XInput. The release build passed load tests in OBS Studio 31.1.2, 32.0.4 and 33.0.3.

## Stream from a second PC

Install the plugin on the streaming PC. In **Appearance → Input device**, select **Gaming PC over LAN**, create a pairing code and click **Apply**. Keep the code off stream. On the gaming PC, extract the sender ZIP, run `gamepad-sender.exe`, enter the code and click **Start sending**. Both PCs should be on the same private network.

See the [dual-PC guide](docs/dual-pc.txt) for manual addressing, reconnects and pairing.

## Make it yours

- **Rendering** — Choose Classic, GPU Studio or 3D Studio (experimental) in **Controller Customizer → Motion & idle → Studio rendering**. The Customizer preview stays in Classic. Click **Apply** and check the OBS canvas for lighting, shadows and reflections.
- **Twitch** — Show chat, alerts and channel stats on the LCD while GIFs and Spotify continue playing underneath.
- **Stick wells** — Set each stick independently. Try Koi Pond, Liquid Mercury or Aurora, then layer trails, radar blips and rim impacts.
- **Shell and buttons** — Change materials, lighting, button colors, icons and press depth. Add your own animated shell skin.
- **LCD** — Play a GIF, show Spotify desktop playback, combine both, or arrange custom layers. The circular logo display can play its own GIF.
- **Presets** — Save your setup as JSON before experimenting. Keep your media files in place when moving a preset between PCs, or select them again on the destination PC.

## Canvas and layers

Open **Controller Customizer → Canvas & layers** and enable **Floating layout**. The shell disappears and the 12 floating components become editable. Turn floating layout off to return to the shell. Your arrangement stays saved.

- Drag a component to move it. Drag a corner to resize it proportionally, or drag the top dot to rotate it. Use the arrow keys to nudge by one pixel and Shift with an arrow for ten.
- Snap matches edges and centers to the canvas and visible layers. Pink guides mark the match. Hold Alt to move freely or Shift to rotate in 15° steps.
- Drag a layer row to change the drawing order. The top row draws in front. The eye controls visibility and the padlock protects a layer from editing.
- Ctrl-click multiple components, then choose **Group** to transform them together. Select a group and choose **Ungroup** to separate it. Alignment buttons align a single object to the canvas or multiple objects to their shared bounds.
- **Undo** and **Redo** work on the draft. Click **Apply** to update OBS. Use **Presets → Save JSON** to keep a copy of the layout.

For recent button presses, open **LCD displays**, enable the LCD, choose **Custom layers** and enable **Input history**. The newest input has a brighter outline. Eight to ten inputs use two rows, read left to right from the top row.

## 3D Studio (experimental)

Use the full controller shell with Direct3D 11. Floating components use Classic.

- Start with **Balanced**, a horizontal angle of **−20°**, a vertical angle of **−12°** and zoom at **100%**. The camera fits the controller before zooming. Values above 100% can crop it. Set perspective to zero for an orthographic view.
- Enable **Physical button depression** for face buttons, D-pad, stick clicks and triggers. **Gyroscopic movement (sticks)** adds tilt from the sticks. Leave it off for a stationary camera.
- Performance draws at 800 × 520, Balanced at 1200 × 780, and Quality and Custom at 1600 × 1040. The source always outputs 800 × 520. Custom also exposes the liquid grid size.

## Build from source

To build the installer, use the [complete source ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v1.5.1/gamepad-overlay-v1.5.1-source.zip). If building from a Git checkout, copy `bad-apple.gif` from the manual ZIP to `data/obs-plugins/gamepad-overlay/` before staging.

Use Visual Studio 2022 with C++ build tools, the Windows SDK, CMake 3.24 or newer and matching x64 [OBS development files](https://github.com/obsproject/obs-studio/tree/31.1.2).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-dev"
cmake --build build --config Release
cmake --install build --config Release --prefix stage
```

CMake downloads SDL 3.2.28 on the first build. The standalone sender builds alongside the plugin. To package the staged files, run `./installer/build-installer.ps1 -Stage ./stage -Output ./gamepad-overlay-v1.5.1-setup.exe` in PowerShell.

The OBS package should export `OBS::libobs`. For separate headers and libraries, replace the prefix argument with `-DOBS_INCLUDE_DIR="C:/path/to/include" -DOBS_IMPORT_LIBRARY="C:/path/to/obs.lib"`. Include the generated OBS configuration header.

For compatibility with OBS 31 through 33, use the OBS 31.1.2 headers and import library. A plugin built against newer headers can fail to register on earlier OBS versions.

### Renderer checks

The optional `layout-check` target tests LCD button order, grouping, locking, canvas transforms, snapping, undo, layer ordering and JSON round trips. Run it from the staged folder with the OBS runtime DLLs available. It writes close-ups, both controller layouts and the editor preview as PNGs.

Build the optional `studio-check` target in Release and run it from the staged folder with the OBS runtime DLLs available to the executable. It checks camera bounds, control visibility and simulated button presses and stick movement, then saves two PNGs. The CPU measurement covers advancing state, painting and taking a snapshot. GPU timestamps cover the Studio draw and resolve. Both exclude readback. These timings describe the test scene on the current machine.

Pass `--movie` to write an eight-second, 60 fps premultiplied BGRA file named `studio.raw` at 800 × 520.

## License and attribution

**Copyright © 2026 Machixo**

The Gamepad Overlay plugin, standalone sender and installer are licensed under the [GNU General Public License, version 3 only](LICENSE) (`GPL-3.0-only`). You can use, modify and redistribute the software, including commercially, without asking first if you follow the GPL.

- Keep the applicable copyright, license and warranty notices intact and include a copy of the GPL.
- When distributing modified versions, clearly mark your changes and their dates. License the covered work under GPLv3.
- When sharing binaries, make the corresponding source code available to recipients as required by [section 6 of the GPL](LICENSE#L245). For downloads, you can offer the matching source alongside the binaries at no additional charge.

The license grants no permission to impersonate Machixo or imply official endorsement. Please label unofficial builds clearly and link back to the [original project](https://github.com/40469420/gamepad-overlay).

Third-party materials and trademarks remain subject to their respective terms. See the [LCD artwork credits](data/obs-plugins/gamepad-overlay/LCD-ART.txt) and [shell artwork notes](data/obs-plugins/gamepad-overlay/INTERIORS.txt). The software license does not cover separate promotional materials such as the release trailer and thumbnail.

[Report an issue](https://github.com/40469420/gamepad-overlay/issues) · [Machixo on X](https://x.com/Machixo) · [Stick Abuse](https://stick.adderall.pro)
