# FrameLite · Game FPS & Hardware Monitor

[简体中文](README.md) · **English**

FrameLite is a native C++ game monitor for Windows x64. Compare native and displayed FPS and frame times, track 1% and 0.1% lows, and see Reflex latency and hardware readings in a click-through overlay. It detects games automatically and can export frame times to CSV.

**[Download for Windows x64 (about 441 KiB)](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-windows-x64.zip)** · [v0.1.0-preview.6 release notes](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.6) · [SHA-256 checksums](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/SHA256SUMS.txt) · [Source ZIP](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-source.zip)

![Sample HUD showing 60 native FPS, 120 displayed FPS and both Reflex latencies](docs/images/en/frame-strip.png)

**The Preview 6 Windows download is about 91% smaller.** It includes a bilingual quick start, sensor modules and license notices. You can browse the [illustrated guide](docs/USAGE.en.md) and screenshots in this repository or the source ZIP.

The HUD skips unchanged readings and reuses labels, units and the background when only the numbers change. Overview now labels the longest frame interval in the last 12 seconds. [See the first launch screen](docs/images/en/first-open.png)

- **Compare native and displayed frames.** Use **Overlay → Metrics → FPS** to select native and displayed FPS, their frame times, Reflex game latency and Reflex PC latency. These six readings require built-in capture and are off by default. [See how each reading works](docs/USAGE.en.md#frame-generation-and-reflex).

- **Choose the Low window.** Select [1, 10, 30 or 60 seconds](#why-the-two-lows-can-match) in **Capture** and click **Apply**. Your recording stays intact. Current FPS still uses the last second.
- **Detect running games.** Start FrameLite before or after the game. The built-in collector checks again if the game opens a window before it starts rendering. [How detection works](docs/USAGE.en.md#choosing-a-game).
- **Customize the HUD.** Group readings by device or [drag them along a single row](docs/images/en/single-order.png). Skins and HUD settings save automatically. Optional controls include [Keep HUD visible](docs/USAGE.en.md#keeping-the-hud-visible) and [OLED pixel shift](docs/USAGE.en.md#oled-pixel-shift).
- **Choose a layout and skin.** [The layout adapts](docs/USAGE.en.md#language-and-window-layout) as you resize the window. The app follows your Windows display language. Choose [Classic, Liquid Glass, Midnight or Terracotta](docs/USAGE.en.md#choosing-a-skin) separately for the window and HUD.
- **Record a run.** Turn on **Auto CSV** before the capture ends to [save frame times and session details](docs/USAGE.en.md#saving-recordings). It is off by default.

To upgrade, export any recordings you want to keep and exit the old version. Extract the new ZIP into a separate folder and copy your existing `FrameLite.ini` next to the executable. Earlier exports remain in the old `reports/` folder.

[Quick start](#quick-start) · [User guide](docs/USAGE.en.md) · [Hardware support](#hardware-support) · [Build from source](#build-from-source) · [Third-party notices](THIRD_PARTY_NOTICES.md)

## Quick start

Windows 11 x64 is recommended. Testing on Windows 10 22H2 x64 is limited. The executable is unsigned. Check the package source and verify the ZIP against its matching SHA-256 checksum before running it or granting administrator access.

1. Extract the entire ZIP to a writable local folder. Keep the `vendor` directory beside `FrameLite.exe`.
2. Run `FrameLite.exe`. If Windows requests administrator access, approve it to enable all selected metrics or cancel to show only available readings. Your selections and order are preserved. To skip the prompt, run `FrameLite.exe --no-elevate`.
3. Check that **Auto** and **Show HUD** are on, then start your game or switch back to it. Try borderless windowed mode first. If detection fails, use **Select game** and choose the process that renders the game.
4. To add CPU, GPU or RAM readings, open **Overlay → Metrics**, search in English or Chinese, select the readings you want and check that **Hardware** is on. Hardware monitoring is off by default.

The built-in [PresentMon](https://github.com/GameTechDev/PresentMon) collector reads Windows ETW events. You can monitor FPS without installing MSI Afterburner, RTSS or PawnIO. Some systems require administrator access for ETW. See [startup and permissions](docs/USAGE.en.md#startup-and-permissions).

## Reading the dashboard

![Overview with simulated native and displayed frame rates, both lows, frame times and latency readings](docs/images/en/overview.png)

In this example, native frames are **16.67 ms** apart and displayed frames are **8.33 ms** apart. Measuring game and PC latency requires additional timing markers. A faster display cadence alone cannot tell you the input latency.

- **Resize the window.** Drag an edge or corner. Wide windows show hardware readings beside the chart and place the two Capture panels side by side. Narrow windows split the Overlay editor into Metrics, Order, Position and Colors. [Midnight in a wide window](docs/images/en/midnight-home.png) · [Terracotta in a narrow window](docs/images/en/terracotta-home.png)
- **Spot a stutter.** The chart labels the largest spike in the last 12 seconds. Hover over any point to see the longest frame interval in that 100 ms slice.
- **Reorder readings.** Click a reading in Overview to edit it. Grouped mode supports two to four columns per device. Under **Metrics**, choose **Single row** and drag readings horizontally in the preview to reorder them. Use **Order** in a narrow window.
- **Move the overlay.** Drag the HUD in **Appearance** or **Position** in a narrow window. FrameLite saves the position when you release the mouse. Press Esc to return to Overview and keep your changes. [See the magnified preview](docs/images/en/single-detail.png)
- **Adjust capture settings.** In [Capture](docs/images/en/capture.png), change the frame source, Low window, recording window or refresh rates. Select **Apply** to save or **Cancel** to discard changes. **Sources** explains the frame, latency and hardware readings.
- **Save a run.** Turn on **Auto CSV** in **Overview**. Once the scene loads, select **Reset**. Select **Stop** to save the last 60, 120 or 300 seconds of recorded frames to `reports/`. For a one-time snapshot, use **Capture → Export now**.

FPS only

![Single-row FPS overlay with sample readings](docs/images/en/fps.png)

Single row

![Single row with sample FPS, GPU, CPU and RAM readings](docs/images/en/single-row.png)

Grouped by device

![Grouped overlay with sample values and standard spacing](docs/images/en/overlay.png)

### Why the two lows can match

Under **Capture → Low window**, select **1, 10, 30 or 60 seconds** and click **Apply**. Both lows share this rolling window. The default is one second. FrameLite uses available intervals from the first sample, even while the window fills. Live FPS and recent frame time always use the last second.

Let `N` be the number of valid intervals ending within the selected Low window. The lows keep using your original capture source when you toggle native, displayed or latency readings. Divide 1,000 by the mean duration in milliseconds of the intervals in the table and round to the nearest integer.

| Metric | Intervals used |
|---|---|
| Current FPS | All intervals in the last second |
| 1% Low | The longest `max(1, floor(N / 100))` intervals |
| 0.1% Low | The longest `max(1, floor(N / 1000))` intervals |

With fewer than 200 intervals, both lows use the single longest interval. With 240, 1% Low uses the two longest and 0.1% Low uses one. The recording length and display refresh rate are independent. Benchmark tools that use whole-run percentiles can produce different results.

These screenshots use the same simulated run. Both lows read 76 FPS over the last second. A 30-second window also includes earlier stutters, giving 80 FPS and 46 FPS.

| [1-second window](docs/images/en/low-window.png) | [30-second window](docs/images/en/overview.png) |
|---|---|
| ![Both lows read 76 FPS over one second](docs/images/en/low-window.png) | ![The 30-second lows read 80 and 46 FPS](docs/images/en/overview.png) |

## Hardware support

| Metric | Source and limits |
|---|---|
| FPS and frame times | Built-in ETW or an existing RTSS session. Capture depends on permissions and the game's rendering path. Windows can report generated frames, so FPS may exceed the game's render rate. Some paths omit generated frames. |
| Native, displayed and Reflex readings | Built-in capture only. Native FPS needs game markers, displayed FPS needs Windows display events and PC latency also needs tagged inputs. Additional tracking is off by default. |
| CPU load and RAM use | System-wide Windows readings. CPU load needs two samples. |
| CPU frequency and package power | Windows counters where available. A leading ≈ marks an estimated frequency. |
| NVIDIA GPU | Driver-provided NVML for utilization, temperature, power, memory use, clocks and fan speed. Availability varies by model. |
| GPU voltage and VRAM temperature | Direct NVAPI support targets the desktop RTX 5090 with PCI ID `10DE:2B85`. Other cards require a compatible fallback source. |
| AMD CPU and CCD temperatures, per-core clocks and DDR5 temperatures | Optional [PawnIO modules](vendor/PawnIO/README.md) for AMD Family 1Ah, Model 44h with compatible firmware, controllers and sensors. The driver and system library are separate. |

The development system used a Ryzen 9 9950X3D, an RTX 5090 and DDR5 on Windows 11 x64. On multi-GPU systems, NVML uses NVIDIA device 0, which may differ from the GPU rendering the game. HWiNFO and Afterburner can supply additional readings through shared memory. [Sensor details](docs/USAGE.en.md#hardware-readings)

FrameLite uses a separate transparent window and does not inject code into games. Exclusive fullscreen, game policies and anti-cheat software can limit compatibility. To check overhead on your PC, compare the same scene and settings with and without monitoring.

**To reduce overhead** when you only need basic FPS and lows, disable the native, displayed and latency readings. Turn off hardware monitoring and minimize the main window. Native FPS and game latency reuse the existing session. Displayed readings add display event tracking. Unchecking both lows skips the extra work of selecting slow frames.

## Build from source

Use a Windows x64 machine with PowerShell 5.1 or 7. Install Visual Studio 2022 Build Tools with **Desktop development with C++**, the x64 MSVC tools and a recent Windows 11 SDK. From the **x64 Native Tools Command Prompt for VS 2022**, start `powershell -NoProfile` and go to the source directory containing `build.ps1`.

```powershell
# Build the application and run local tests
.\build.ps1 -Test -StageOnly

# Start the staged build with your current permissions
.\build\FrameLite.exe --no-elevate
```

| Optional command | Purpose |
|---|---|
| `.\build.ps1 -Test -FetchGold -StageOnly` | Download and verify the pinned PresentMon fixtures to include offline ETL replay in the tests. Without cached fixtures, the ordinary test run skips replay. |
| `.\tests\ui.ps1` | Run hidden-window checks in a signed-in Windows desktop session with the .NET Framework 4.x C# compiler. |
| `.\package.ps1` | Run local tests and write the source ZIP, Windows x64 ZIP and `SHA256SUMS.txt` to `dist\`. |

The Windows ZIP contains the executable, a bilingual quick start, optional sensor modules, their source files and license notices. The illustrated guides and screenshots stay in the source ZIP and the repository.

The UI tests compare partial and full redraws pixel by pixel. After running them, launch `.\build\render-bench.exe` to measure drawing time with simulated data. This test uses neither ETW nor hardware sensors. It cannot predict the FPS impact in a game.

Local tests use synthetic events to check native and displayed FPS, Reflex marker pairing, late batches and missing events. They compare all four Low windows with a full sort. No live game or NVIDIA SDK is required. To render the bilingual examples from simulated data, run the following commands from the source root.

```powershell
.\native\compile.ps1 -Source tests\preview.cpp -Console -Output build\previews\preview.exe
.\build\previews\preview.exe
```

The app uses C++17 and the bundled PresentMon code uses C++20. This preview was built with clang-cl, lld-link, the MSVC runtime and the Windows SDK. The standalone MSVC build path still needs validation. See [build and toolchain details in Chinese](BUILDING.md).

## Settings, privacy and license

FrameLite stores settings in `FrameLite.ini` beside the executable. Exports go to `reports/`. The filenames and JSON metadata include game process details. Review those before sharing. FrameLite reads window and process information locally. With Auto on, it checks visible game windows once at startup and then follows foreground changes. It has no telemetry upload, auto-update or driver installation feature.

Original FrameLite code is available under the [MIT License](LICENSE), copyright © 2026 selebate. [Third-party components](THIRD_PARTY_NOTICES.md) retain their respective licenses and notices.
