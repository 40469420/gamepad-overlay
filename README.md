# Gamepad Overlay

[GPL-3.0-only](LICENSE) · [Copyright and attribution](#license-and-attribution)

Show stick movement, trigger pulls and button presses directly in OBS Studio. Pick an Xbox or PlayStation layout, then style it in the Controller Customizer while you watch the preview.

**[Download for Windows x64](https://github.com/40469420/gamepad-overlay/releases/download/v2.0.1/gamepad-overlay-v2.0.1-setup.exe)** · [Manual ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v2.0.1/gamepad-overlay-v2.0.1-windows-x64.zip) · [Gaming PC sender](https://github.com/40469420/gamepad-overlay/releases/download/v2.0.1/gamepad-overlay-v2.0.1-sender.zip) · [Release notes](https://github.com/40469420/gamepad-overlay/releases/tag/v2.0.1)

![Gamepad Overlay 2.0 trailer showing 3D Studio, interactive controller environments, Twitch reactions and layered LCD displays](docs/gamepad-overlay-2.0.gif)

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

With the Customizer canvas focused, press **Ctrl+F** to search. Try **studio angle** to find camera angles under 3D Studio. Words can appear in any order. Search covers visible setting names, sections and setting keys. **Esc** clears a search before closing the window.

Open **3D Studio** and drag the controller to rotate it. Hold **Shift** while dragging to snap yaw and pitch to 5° increments. Left, Front and Right highlight when the camera matches their angles.

- **Rendering** — Choose Classic, GPU Studio or 3D Studio in **Controller Customizer → 3D Studio → Studio rendering**. You can see the selected renderer in the Customizer. Click **Apply** to update the OBS canvas.
- **Twitch** — Show chat, alerts and channel stats on the LCD while GIFs and Spotify continue playing underneath.
- **Stick wells** — Set each stick independently. Use **Stick wells → Stick line thickness (%)** to scale Trail, Stick tension and Elastic tether on both sticks. The default is 100%. Try Koi Pond, Liquid Mercury or Aurora, then layer trails, radar blips and rim impacts.
- **Shell and buttons** — Change materials, lighting, button colors, icons and press depth. Add your own animated shell skin.
- **LCD** — Play a GIF, show Spotify desktop playback, combine both, or arrange custom layers. The circular logo display can play its own GIF.
- **Presets** — Save a personal JSON backup before experimenting. A shareable JSON omits local media paths and private text. Choose **Export portable folder** to include selected PNG or GIF files. Each file is optional and retains its embedded metadata. Review the files before sharing.
- **Moving a design** — Copy the entire **.gpopack** folder to its permanent location. Choose **Browse JSON** and open **preset.json** inside it. Check the preview for missing media before choosing **Load preset**, then **Apply**. Keep the folder in place while the design is in use.

## OBS hotkeys and diagnostics

In **OBS → Settings → Hotkeys**, find the Gamepad Overlay source. All five actions start unbound. Assign **Hide / restore entire overlay** for privacy. It hides the entire source in OBS, including incoming Studio frames. It does not hide an independent desktop window or stop media services. Privacy and pause toggles reset when the source is recreated.

With the plugin rendering locally, **Next LCD card** advances the rotation. **Increment local counter** and **Reset local counter** change the manual or controller counter, leaving Twitch totals intact. Reset returns to the configured starting value. **Pause / resume Twitch effects** suppresses shell reactions while keeping chat and statistics active.

Open the source properties and click **Refresh diagnostics** for a snapshot of the last active renderer, controller connection, lighting mix, Spotify metadata source and toggle states. Studio frames replace the plugin's local renderer, so local input and media details are omitted while receiving. The report excludes account names, song titles, chat and local paths.

## Twitch reactions and LCD widgets

Under **Twitch → Reaction queue**, set each event type to Low, Normal or High. All start at Normal. The current event finishes first, then the highest priority waiting effect plays. Ties play in arrival order. Up to eight events wait for up to 15 seconds. When full, a higher priority event replaces the newest one at the lowest priority. Multiple pending Bits events share one effect while the counter still tracks the total.

Double-click **Gamepad Overlay** under **Sources**, then choose **Open Controller Customizer**.

**Controller reactions.** In **Twitch → Controller reactions**, pick Off, Pulse, Rainbow, Ice or Custom glow separately for new subscriptions, incoming raids, Bits and channel point redemptions. Set minimum raid size and Bits per event. For redemptions, enable **Channel point reactions** and enter the exact reward title. Existing reward glows keep their color and cooldown. New subscription, raid and Bits effects start off. These effects color the controller shell, so use a layout with a visible shell.

**Try it offline.** Choose **Preview 30s without signing in** on the Twitch page. The preview cycles through a sample follow, subscription, raid, Bits and redemption, then chat or cards. The sample events stay in the Customizer. Enable the main LCD to see the labels. For live use, connect the broadcaster account, enable Twitch and click **Apply**. If you connected an earlier build, reconnect to grant the new read-only Bits permission. The [Twitch EventSub channel reference](https://dev.twitch.tv/docs/eventsub/reference/channel) describes the events. The plugin uses incoming raids, new subscriptions including gift recipients, and Bits use including cheers and power-ups. Automatic subscription renewals and extension purchases are outside those events.

**LCD displays → Widgets and rotation.** Enable the main LCD and choose a custom message, local 12- or 24-hour clock, or labeled counter. Adjust each card's size and position, then set **Seconds per card**. Cards take over the LCD while active. Follow and subscription alerts have priority, then visible chat. Disable all cards to return to your underlying layers when chat is idle.

- Manual counters display the starting value. Button counters add each new A / Cross press or each face button press, counting simultaneous buttons separately. Button counts belong to this source and reset on source recreation, disabling the counter or changing its input.
- Subscriptions, incoming raids, Bits and redemptions count events observed during the current Twitch session. Bits use the amount spent. Totals are shared across sources and include events below the lighting thresholds. The viewer, uptime, follower and subscriber cards remain under **Twitch → LCD rotation**.
- Shareable exports omit the custom message, counter label and starting value.

**Color takeover.** Choose **Color takeover (#RRGGBB)** as the channel point reward effect. Enable viewer text input on the matching Twitch reward. A viewer can enter a six-digit hex color such as `#23D9BC`. Missing or invalid colors use the configured fallback. The original finish returns when the timer expires.

**Subscriber engraving.** Enable **Engrave subscriber name on left grip** to reveal the latest subscriber's display name for the alert duration. This works independently of the LCD alert. The regular engraving returns afterward. The reactions mute hotkey suppresses the temporary name.

## Living environments

Open **Controller Customizer → Presets** and preview **Koi Aquarium**, **Blue Tide**, **Rainfall**, **Snowfall** or **Aurora Pulse**. Select **Load preset**, then **Apply**. Save your existing design first if you want to keep it.

To add effects to your current design, open **Appearance → Living environments**. This section is available when the controller shell is visible. The new effects start off in existing scenes.

| Control | Try it |
| --- | --- |
| Inside the shell → Koi aquarium | Move either stick toward a fish or tap a nearby button to scatter the school. Choose the water color and opacity. |
| Inside the shell → Liquid | Set a fill level, then flick a stick or press a button. The waterline tilts, ripples and settles. Choose **Clear** under **Shell material** to reveal the electronics. |
| Weather | Add rain or snow to any finish. Adjust density or enable stick tilt under **Motion & idle** to change the wind as you move. |
| Weather accumulation | With Rain or Snow selected, increase accumulation to collect beads or snow on the shell. Press a nearby button to shake it loose. Set accumulation to zero to keep only falling rain or snow. |
| Light from stick wells | Pick an animated style under **Stick wells**, then increase the light level. Software wells use colors from their last painted frame. GPU wells use the animation phase, motion and palette without reading back GPU textures. |
| Light trails between buttons | Tap two controls within two seconds. A pulse travels from the first to the second. Choose the trail color independently. |

The effects work in Classic, GPU Studio and 3D Studio. The shell animation updates at up to 15 fps in Studio's **Performance** profile and 30 fps otherwise. Button presses can trigger an immediate redraw. Input and tilt retain the overlay's existing timing. For a lighter setup, use a single effect. **Factory** resets the look, including these effects.

**LCD displays → Custom layers → Interactive aquarium** adds a movable, reorderable aquarium. Move either stick to steer the fish away. At the default size, position and full opacity, koi also swim between the stick wells and display on a full controller. Lower the opacity or resize or move this layer to contain the fish inside the LCD.

## Audio-reactive lighting

**Lighting → Shell equalizer** maps 16 frequency bands from the selected OBS track across the shell. Route Spotify to a dedicated OBS audio track and select that track for a music-only response. The plugin reads the mixed audio for that track, so other sounds routed there also affect the lighting. The equalizer works with the LCD off. Its colors follow the left and right lighting colors, or the album palette when matching artwork is active.

**Motion & idle → Input heatmap** can now accumulate presses for the current session. Each new press adds heat. Holding a button counts once. Turn off accumulation to use the original timed fade. Changing input device or turning off the heatmap clears the counts.

In **Controller Customizer → Lighting**, enable **Audio-reactive lighting**. Choose an OBS track or follow the LCD audio track (track 1 by default). Lighting works with the LCD off. To keep voice and game sounds out of the effect, pick a track that carries only music.

Choose **Bass** for a kick-driven pulse, **Full mix** for the whole song, or **Split across controller** for bass on the left, mids in the center and treble on the right. Adjust sensitivity and fade time, then pick the two end colors. The effect can light the perimeter, the stick wells or both. Floating layouts use the visible stick wells.

## Studio, LCD and stick wells

Pick Porcelain, Obsidian, Aquarium, Titanium, Aurora or Crystal in Presets to try a complete look. Loading a 3D look switches to the fixed controller layout. Preview first and use Undo to recover your draft. Static previews omit live audio and Spotify listeners.

Select **3D Studio** under **Renderer** to see the following controls.

- **Input rocking** adds a small impulse on a new button press or trigger squeeze. Hold a button and the body settles. For continuous stick tilt, enable Gyroscopic movement under Motion & idle.
- **Component finishes** lets you choose the shell, grip area and face buttons independently. Original keeps the underlying artwork. Glass and chrome use simulated highlights. Set the shell material under Appearance for transparent interiors.
- **LCD and wells** offers OLED, Retro LCD and Dot matrix treatments, adjustable screen depth and optional glass over the open wells. Liquid gravity uses the camera and stick tilt in GPU liquid styles such as Liquid Mercury. Custom well tuning can switch the effect to CPU rendering.
- **Preview render** reports smoothed milliseconds for preview drawing and readback. This excludes time waiting for input and does not measure game or OBS frame rates.

**Gameplay reflections.** Select GPU Studio or 3D Studio in **3D Studio**. Under **Environment and finish**, choose **Reflect visible source (OBS canvas)**, adjust **Gameplay reflection** and click **Apply**. If you choose Game Capture, place it below the overlay. The plugin samples the layers OBS has already drawn behind the controller, including any other graphics below it. This avoids a second Game Capture draw. Other video inputs are sampled directly. Hidden inputs, scenes and Gamepad Overlay sources are excluded. The Customizer shows the configured environment. Shared presets omit the local source selection.

**Performance profile.** Live reflections and Koi Pond backgrounds update at up to 15 fps in this profile and 30 fps in the other profiles. Stick movement and tilt follow your animation limit. Button transitions can still redraw immediately. To isolate the cost of reflections, set **Reflect visible source (OBS canvas)** to **Off** and click **Apply**.

**Adaptive well backgrounds** defaults to Off. Under Performance, choose a 4, 8 or 12 ms target for the overlay worker. After eight consecutive slow draws, animated CPU backgrounds such as Koi Pond step down to 15 fps, then 10 fps if needed. Each 60 consecutive draws below 65% of the target restores one step. Input polling, button redraws and GPU effects keep their usual timing. This setting measures overlay drawing time only and cannot detect game or OBS frame drops.

**Surface and lighting.** Use **Surface detail** to add fingerprints, fine scratches, metallic flakes or textured rubber grips. Under **Light and shadows**, increase **RGB light spill** to light the shell and well walls from the perimeter, album palette or audio. **Button travel** adds adjustable rebound and smooths trigger movement. The pressure indicator still uses the actual trigger reading.

**LCD displays.** Enable **Curved LCD glass** for a refracted image with adjustable curvature, backlight bleed and pixel density. Enable **Spotify** or **Album art** for cover fades and optional album colors on the perimeter and wells. The LCD prefers Spotify’s Windows media session. If track details are missing, it checks the Spotify desktop window for the artist and title and uses the playback slider when available. Album art requires a media session with artwork. Desktop fallback works while Spotify shows a track title.

**Input history.** A plus sign joins overlapping inputs pressed within about 45 ms. Hold labels update in tenths of a second. Shorter presses show as taps. Use **Directional arrows** to include either stick or both. L and R identify the stick. The direction activates above 60% deflection and releases below 42% to avoid flickering near the threshold.

**Stick wells.** Koi steer around the cursor and each other. Quick movements into the rim create splashes in liquid wells, and moving through Embers pushes particles away. Choose **Ink in Water** and enable **Mix two pigments** to choose two colors. Direction controls their ratio and speed controls how much pigment enters the fluid. **Spread onto shell** extends the glow and impact waves beyond the well. Floating layouts have no shell.

## Canvas and layers

Open **Controller Customizer → Canvas & layers** and enable **Floating layout**. The shell disappears and the 12 floating components become editable. Turn floating layout off to return to the shell. Your arrangement stays saved.

- Drag a component to move it. Drag a corner to resize it proportionally, or drag the top dot to rotate it. Use the arrow keys to nudge by one pixel and Shift with an arrow for ten.
- Snap matches edges and centers to the canvas and visible layers. Pink guides mark the match. Hold Alt to move freely or Shift to rotate in 15° steps.
- Drag a layer row to change the drawing order. The top row draws in front. The eye controls visibility and the padlock protects a layer from editing.
- Ctrl-click multiple components, then choose **Group** to transform them together. Select a group and choose **Ungroup** to separate it. Alignment buttons align a single object to the canvas or multiple objects to their shared bounds.
- **Undo** and **Redo** work on the draft. Click **Apply** to update OBS. Use **Presets → Save JSON** to keep a copy of the layout.

For recent button presses, open **LCD displays**, enable the LCD, choose **Custom layers** and enable **Input history**. The newest input has a brighter outline. Eight to ten inputs use two rows, read left to right from the top row.

## 3D Studio

With the **3D Studio** renderer selected, adjust these controls in the Customizer.

- **Exploded view** lifts the face buttons, stock D-pad and triggers while they continue to respond to input. **Extra button height** raises the face caps independently.
- **Surface engraving** adds recessed lettering to the left grip. **Engraved logo** uses the silhouette of a transparent PNG. Personal text stays out of shareable presets.
- **Studio environment** offers Sunset, Arcade, Moonlight and Photo studio. Choose Custom to use your own environment color.
- **Stick directional lighting** moves the key light and shadows with either stick. Leave gyroscopic movement off to keep the camera still.

Use the full controller shell with Direct3D 11. Floating components use Classic.

Open **3D Studio** and drag the controller to rotate it. **Left**, **Front** and **Right** keep your camera zoom and perspective. **Reset** restores all five camera controls. Each drag counts as one undo step. When the 3D Studio renderer is active on this page, the wheel changes camera zoom on the draft. Apply to update OBS. On other pages the wheel changes preview magnification only.

The Customizer renders Studio previews in a separate Direct3D context. A static preview redraws when something changes, and minimizing the editor pauses the preview. If graphics initialization fails, the editor falls back to Classic.

- Start with **Balanced**, a horizontal angle of **−20°**, a vertical angle of **−12°** and zoom at **100%**. The camera fits the controller before zooming. Values above 100% can crop it. Set perspective to zero for an orthographic view.
- Enable **Physical button depression** for face buttons, D-pad, stick clicks and triggers. **Gyroscopic movement (sticks)** adds tilt from the sticks. Leave it off for a stationary camera.
- Performance draws at 800 × 520, Balanced at 1200 × 780, and Quality and Custom at 1600 × 1040. The source always outputs 800 × 520. Custom also exposes the liquid grid size.

## Build from source

To build the installer, use the [complete source ZIP](https://github.com/40469420/gamepad-overlay/releases/download/v2.0.1/gamepad-overlay-v2.0.1-source.zip). If building from a Git checkout, copy `bad-apple.gif` from the manual ZIP to `data/obs-plugins/gamepad-overlay/` before staging.

Use Visual Studio 2022 with C++ build tools, the Windows SDK, CMake 3.24 or newer and matching x64 [OBS development files](https://github.com/obsproject/obs-studio/tree/31.1.2).

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-dev"
cmake --build build --config Release
cmake --install build --config Release --prefix stage
```

CMake downloads SDL 3.2.28 on the first build. The standalone sender builds alongside the plugin. To package the staged files, run `./installer/build-installer.ps1 -Stage ./stage -Output ./gamepad-overlay-v2.0.1-setup.exe` in PowerShell.

The OBS package should export `OBS::libobs`. For separate headers and libraries, replace the prefix argument with `-DOBS_INCLUDE_DIR="C:/path/to/include" -DOBS_IMPORT_LIBRARY="C:/path/to/obs.lib"`. Include the generated OBS configuration header.

For compatibility with OBS 31 through 33, use the OBS 31.1.2 headers and import library. A plugin built against newer headers can fail to register on earlier OBS versions.

### Renderer checks

The optional `layout-check` target tests LCD button order, grouping, locking, canvas transforms, snapping, undo, layer ordering and JSON round trips. Run it from the staged folder with the OBS runtime DLLs available. It writes close-ups, both controller layouts and the editor preview as PNGs.

Build the optional `studio-check` target in Release and run it from the staged folder with the OBS runtime DLLs available to the executable. It checks the editor preview, camera controls, trigger cache, idle fades and simulated controller input, then saves the editor and both controller layouts as PNGs. The CPU measurement covers advancing state, painting and taking a snapshot. GPU timestamps cover the Studio draw and resolve. Both exclude readback. These timings describe the test scene on the current machine.

The optional `audio-check` target injects generated tones at the OBS callback boundary to test track selection, frequency response, fading and interaction with the LCD. It uses no audio device.

Run `detail-check` from the staged directory to exercise the springs, koi, ink, input history, synthetic media timeline, artwork transitions and Studio shaders. Use `--movie` to write a 960 × 640 BGRA sequence at 30 fps. Run `reflection-check` from an isolated OBS runtime with its `data/libobs` directory and the staged plugin root as arguments. It switches a synthetic source from red to blue, checks the rendered video, hides the input and verifies that sampling stops.

Run `studio-check --showcase` from a staged folder to exercise the new controls and save diagnostic BGRA frames on both layouts. The test uses simulated controller input and subscriber events.

Pass `--movie` to write an eight-second, 60 fps premultiplied BGRA file named `studio.raw` at 800 × 520.

Run the optional `stream-check` target from a staged folder to test sample EventSub payloads, thresholds, cooldowns, counters and LCD rendering without signing in. It writes `stream-preview.png`. Run `audio-runtime-check` from a separate libobs runtime with the same arguments as `reflection-check`. It generates a 100 Hz tone and verifies the rendered lighting during silence, track changes and disable. No microphone or capture source is required.

## License and attribution

**Copyright © 2026 Machixo**

The Gamepad Overlay plugin, standalone sender and installer are licensed under the [GNU General Public License, version 3 only](LICENSE) (`GPL-3.0-only`). You can use, modify and redistribute the software, including commercially, without asking first if you follow the GPL.

- Keep the applicable copyright, license and warranty notices intact and include a copy of the GPL.
- When distributing modified versions, clearly mark your changes and their dates. License the covered work under GPLv3.
- When sharing binaries, make the corresponding source code available to recipients as required by [section 6 of the GPL](LICENSE#L245). For downloads, you can offer the matching source alongside the binaries at no additional charge.

The license grants no permission to impersonate Machixo or imply official endorsement. Please label unofficial builds clearly and link back to the [original project](https://github.com/40469420/gamepad-overlay).

Third-party materials and trademarks remain subject to their respective terms. See the [LCD artwork credits](data/obs-plugins/gamepad-overlay/LCD-ART.txt) and [shell artwork notes](data/obs-plugins/gamepad-overlay/INTERIORS.txt). The software license does not cover separate promotional materials such as the release trailer and thumbnail.

[Report an issue](https://github.com/40469420/gamepad-overlay/issues) · [Machixo on X](https://x.com/Machixo) · [Stick Abuse](https://stick.adderall.pro)
