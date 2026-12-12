# FrameLite · Game FPS & Hardware Monitor

[简体中文](README.md) · **English**

See live FPS, 1% Low, 0.1% Low, frame times and hardware readings while you play. FrameLite is a native C++ app for Windows x64. It detects the foreground game, draws a click-through overlay and exports frame times to CSV.

**[Download for Windows x64](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/FrameLite-windows-x64.zip)** · [v0.1.0-preview.3 release notes](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.3) · [SHA-256 checksums](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/SHA256SUMS.txt) · [Source ZIP](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/FrameLite-source.zip)

**New in this preview** · Keep FPS, both lows and hardware readings on one line, or group them by device. To save a run automatically, turn on **Auto CSV** before the capture ends. It is off by default. [How saving works](docs/USAGE.en.md#saving-recordings)

![Single row with sample FPS, GPU, CPU and RAM readings](docs/images/en/single-row.png)

Extract the full package and open `FrameLite.exe`. Choose **English** or **简体中文** at the top of the window to switch the app and overlay while capture continues. To upgrade, export any recordings you want to keep and exit the old version. Copy your existing `FrameLite.ini` next to the new executable to keep your settings.

[Quick start](#quick-start) · [User guide](docs/USAGE.en.md) · [Hardware support](#hardware-support) · [Build from source](#build-from-source) · [Third-party notices](THIRD_PARTY_NOTICES.md)

## Quick start

Windows 11 x64 is recommended. Testing on Windows 10 22H2 x64 is limited. The executable is unsigned. Check the package source and verify the ZIP against its matching SHA-256 checksum before running it or granting administrator access.

1. Extract the entire ZIP to a writable local folder. Keep the `vendor` directory beside `FrameLite.exe`.
2. Run `FrameLite.exe`. If Windows requests administrator access, approve it to enable all selected metrics or cancel to show only available readings. Your selections and order are preserved. To skip the prompt, run `FrameLite.exe --no-elevate`.
3. Leave **Auto** and **In-game HUD** on, then start your game. Try borderless windowed mode first. If detection fails, use **Select game** and choose the process that renders the game.
4. To add CPU, GPU or RAM readings, open **Overlay → Metrics**, search in English or Chinese, select the metrics you want and choose **Apply**. Hardware monitoring is off by default.

The built-in [PresentMon](https://github.com/GameTechDev/PresentMon) collector reads Windows ETW events. You can monitor FPS without installing MSI Afterburner, RTSS or PawnIO. Some systems require administrator access for ETW. See [startup and permissions](docs/USAGE.en.md#startup-and-permissions).

## Reading the dashboard

![Overview with Auto CSV enabled, frame-time peaks and simulated readings](docs/images/en/overview.png)

- **Spot a stutter.** Hover over the chart to inspect peaks from the last 12 seconds. Each point shows the longest frame interval in a 100 ms slice.
- **Customize the overlay.** Click a reading to edit it. Under **Overlay → Appearance**, choose **Grouped** for two to four columns per device or **Single row** for all readings on one line. Select **Apply** to save. [See the magnified preview](docs/images/en/single-detail.png)
- **Save a run.** Turn on **Auto CSV** in **Overview**. Once the scene loads, select **Reset**. Select **Stop** to save the last 60, 120 or 300 seconds of recorded frames to `reports/`. For a one-time snapshot, use **Capture → Export now**.

FPS only

![Single-row FPS overlay with sample readings](docs/images/en/fps.png)

Grouped by device

![Grouped overlay with sample values and standard spacing](docs/images/en/overlay.png)

### Why the two lows can match

FrameLite starts showing live FPS and both lows after the first valid frame interval. All three use intervals ending in the **most recent second**. Let `N` be the number of valid intervals in that second. For each metric, divide 1,000 by the mean duration in milliseconds of the intervals in the table, then round to the nearest integer.

| Metric | Intervals used |
|---|---|
| FPS | All `N` intervals |
| 1% Low | The longest `max(1, floor(N / 100))` intervals |
| 0.1% Low | The longest `max(1, floor(N / 1000))` intervals |

With 144 intervals, both lows use the single longest interval. With 240, 1% Low uses the two longest and 0.1% Low uses one. The display refresh interval and recording length leave this one-second calculation unchanged. Benchmark tools that use whole-run percentiles can produce different results.

## Hardware support

| Metric | Source and limits |
|---|---|
| FPS and frame times | Built-in ETW or an existing RTSS session. Support depends on permissions and the game's rendering path. Generated frames may be missing from the application's submission stream. |
| CPU load and RAM use | System-wide Windows readings. CPU load needs two samples. |
| CPU frequency and package power | Windows counters where available. A leading ≈ marks an estimated frequency. |
| NVIDIA GPU | Driver-provided NVML for utilization, temperature, power, memory use, clocks and fan speed. Availability varies by model. |
| GPU voltage and VRAM temperature | Direct NVAPI support targets the desktop RTX 5090 with PCI ID `10DE:2B85`. Other cards require a compatible fallback source. |
| AMD CPU and CCD temperatures, per-core clocks and DDR5 temperatures | Optional [PawnIO modules](vendor/PawnIO/README.md) for AMD Family 1Ah, Model 44h with compatible firmware, controllers and sensors. The driver and system library are separate. |

The development system used a Ryzen 9 9950X3D, an RTX 5090 and DDR5 on Windows 11 x64. On multi-GPU systems, NVML uses NVIDIA device 0, which may differ from the GPU rendering the game. HWiNFO and Afterburner can supply additional readings through shared memory. [Sensor details](docs/USAGE.en.md#hardware-readings)

FrameLite uses a separate transparent window and does not inject code into games. Exclusive fullscreen, game policies and anti-cheat software can limit compatibility. To check overhead on your PC, compare the same scene and settings with and without monitoring. For FPS alone, disable hardware polling and minimize the main window.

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

The app uses C++17 and the bundled PresentMon code uses C++20. This preview was built with clang-cl, lld-link, the MSVC runtime and the Windows SDK. The standalone MSVC build path still needs validation. See [build and toolchain details in Chinese](BUILDING.md).

## Settings, privacy and license

FrameLite stores settings in `FrameLite.ini` beside the executable. Exports go to `reports/`. The filenames and JSON metadata include game process details. Review those before sharing. FrameLite reads foreground window and process information locally. It has no telemetry upload, auto-update or driver installation feature.

Original FrameLite code is available under the [MIT License](LICENSE), copyright © 2026 selebate. [Third-party components](THIRD_PARTY_NOTICES.md) retain their respective licenses and notices.
