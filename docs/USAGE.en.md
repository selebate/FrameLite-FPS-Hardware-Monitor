# FrameLite user guide

[简体中文](USAGE.md) · **English** · [Project overview](../README.en.md) · [Build from source](../README.en.md#build-from-source)

## Change the language

On first launch, FrameLite checks the Windows display language. Chinese systems start in Simplified Chinese. All other systems start in English.

Select **English** or **简体中文** at the top of the window to switch the app and in-game overlay immediately. Changing languages keeps the current recording, selected metrics and display order. FrameLite saves your choice in `FrameLite.ini` beside the executable.

Search in either language. For instance, enter `VRAM` or `显存温度` to find GPU memory temperature. If **Auto CSV** or **Single row** is missing, check that you have [v0.1.0-preview.3](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.3) or later.

## Startup and permissions

Extract the full package into a writable local folder and keep the `vendor` folder beside `FrameLite.exe`. The executable is unsigned. Verify the source and SHA-256 checksum of the matching package before you run it or approve administrator access.

Only one instance runs per Windows session. Launching again tries to bring the existing window forward. Exit the running copy before changing command-line options or upgrading. Export recordings you want to keep before leaving the old version.

If FrameLite starts without administrator access, it requests elevation once through [Windows](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shellexecutew#runas).

| Startup outcome | What you see |
|---|---|
| Already elevated or request approved | The dashboard and HUD show your full selection. A dash means a reading is unavailable. |
| Request canceled or denied | The app stays open with standard permissions. Only selected metrics with valid readings appear. The editor keeps all your choices. |

Standard permissions may be enough for frame capture if your account already has [ETW access](https://learn.microsoft.com/en-us/windows/win32/api/evntrace/nf-evntrace-starttracew) or an existing RTSS session can supply frame times. If FPS is unavailable, turn on **Hardware** to view available readings. Some game engines can still be detected automatically. You can also use **Select game** to show just the hardware readings in a game.

![Sample of hardware readings available with standard permissions](images/en/standard-access.png)

To request administrator access again, stop capture and export anything you want to keep. Select **Run as admin** on the overview or **Capture → Capture access → Elevate**. Restarting clears any unsaved recordings.

| Command | Effect for this launch |
|---|---|
| `FrameLite.exe --no-elevate` | Keep current permissions and skip the elevation prompt. |
| `FrameLite.exe --standalone` | Use the built-in collector only, with the usual elevation request. |
| `FrameLite.exe --standalone --no-elevate` | Use only the built-in collector with current permissions. |

## Choosing a game

Leave **Auto** enabled and bring the game to the foreground. FrameLite checks the window and looks for sustained frame submissions. Detection may take a few seconds. Other continuously rendered windows can occasionally be selected. Use **Select game** to lock onto the game's rendering process. Re-enable **Auto** to resume automatic switching.

| Action | Effect |
|---|---|
| Switch to the desktop | The HUD hides. Capture continues while the game runs. |
| Disable **In-game HUD** | The game overlay hides. Frame recording and enabled hardware polling continue. |
| Disable **Hardware** | Regular sensor polling pauses. Your chosen metrics and order are preserved. Opening the editor can still sample readings for the preview. |
| Select **Reset** | After confirmation, the current recording is cleared and a new measurement begins. |
| Select **Stop** | The current results stay available. Automatic detection avoids immediately picking the same process again. |
| Switch games | FrameLite ends the current capture and starts a separate one. The previous recording remains available under **Capture → Export now**. |
| Close the main window | FrameLite follows the **Auto CSV** setting without a routine export prompt. It still prompts you about unapplied settings or failed exports. |

## Saving recordings

**Auto CSV is off by default.** Turn it on in **Overview** before the capture ends. FrameLite remembers your choice. Switching it on does not export an earlier run. If you have already stopped, use **Capture → Export now**.

![Auto CSV turned on in the upper right of Overview, with sample readings](images/en/overview.png)

- **On.** FrameLite saves the capture when you stop monitoring, the game process exits, you switch games or you close FrameLite during capture. Only valid frame intervals within the recording window are included. If there are no frames or no new frames since the last export, FrameLite skips the automatic export.
- **Off.** The capture ends without writing a file. Use **Capture → Export now** before closing FrameLite to keep your data. Unsaved frames are lost on exit.
- **Manual export** works with either setting. If both the current and previous recordings have data, you can choose one. A single recording exports directly. **Export now** is disabled while writing or when no frame intervals are available. Hardware-only monitoring produces no frame CSV.

During capture, a manual export saves a snapshot in the background while recording continues. To include the final frames, stop monitoring first.

FrameLite keeps the current and previous recordings in memory, each limited to its recording window. A failed export leaves the data available for retry. Retry before subsequent runs replace the recording. A crash, forced termination or power loss can discard data held in memory.

Look in `reports/` beside the executable. Each CSV filename includes the process name, export time and process ID. The matching JSON contains the process name and ID, actual capture source, recording window in seconds and number of frame intervals. Check these details before sharing either file.

| CSV field | Meaning |
|---|---|
| `Frame` | Interval number in this export, starting at 1 |
| `ElapsedMs` | Cumulative duration through this interval, in milliseconds |
| `FrameTimeMs` | Duration of this interval, in milliseconds |

## Choosing metrics

![Metric editor with sample readings](images/en/metrics.png)

1. Open **Overlay → Metrics** or click a reading in **Overview** to jump directly to its category. **Edit metrics** opens your selection.
2. Search in English or Chinese, choose a category, or scroll the list using the wheel or scrollbar. Select a row to toggle it. Hover over an item to highlight its place in the preview.
3. Drag within a device group to reorder its metrics. Drag a CPU metric onto a GPU metric to move the entire CPU group. Frame metrics come first.
4. Check that **Hardware** is enabled if you want sensor readings. Select **Apply** to save the layout or **Cancel** to discard the edits.

VRAM use, clock and temperature belong to GPU. Memory module temperatures belong to RAM. Empty groups take no space. The HUD hides if there are no visible metrics.

## Appearance and placement

![Appearance settings with sample data](images/en/appearance.png)

The in-game overlay passes mouse clicks through to the game. To move it, open **Overlay → Appearance** and drag the overlay inside the preview. You can also choose a position on the nine-point grid and fine-tune the horizontal position, vertical position and edge margin.

Select **Single row → Apply** to show all readings from left to right. Wide rows scale down to fit your screen. For larger text, choose Compact spacing or select fewer metrics.

![Single row with sample FPS and hardware readings](images/en/single-row.png)

Hover over the scaled preview to magnify the readings under the pointer. Drag the row to reposition it.

![Single row preview with the highlighted section enlarged below](images/en/single-detail.png)

You can also choose **Single row** under **Metrics → HUD layout**. The grid above it is for reordering. Choosing two, three or four columns switches to grouped mode with that column count. To restore the previous count, choose **Appearance → Grouped**.

| Setting | Options |
|---|---|
| Position | Relative to the game's monitor. Defaults to the top right with a 10-pixel margin. The margin range is 0–48 logical pixels. |
| Font size | 10–24 logical pixels, scaled with the display. Default 13. |
| Colors | Silver, Mint, Amber or Ice. You can set separate colors for values, labels and units, and the background. |
| Background transparency | 0% is opaque. 100% hides the background and keeps the text visible. Default 26%. |
| Spacing | [Compact](images/en/compact.png), [Standard](images/en/overlay.png) or [Roomy](images/en/spacious.png). Standard is the default. |
| HUD layout | Grouped by default, with up to 2, 3 or 4 metrics per row per device. Default 3. Single row ignores the column count. |

The appearance preview uses sample values and may scale the overlay to fit. The in-game overlay also scales down if needed to stay on screen.

## Capture and refresh rates

![Capture settings and editable refresh intervals](images/en/capture.png)

Stop capture before changing **Capture → Frame source**. **Auto · PresentMon first** tries the built-in collector and falls back to an existing RTSS session if needed. **PresentMon only** disables fallback. **RTSS** requires RTSS to be running and tracking the game. FrameLite does not launch RTSS.

| Setting | Range | What it controls |
|---|---|---|
| Recording window | 60, 120 or 300 seconds, default 120 | Average FPS, longest frame and CSV history. Shortening the window can remove older samples. |
| FPS display | 100–60,000 ms, default 1,000 | Refresh rate of frame readings in the main window and HUD. |
| Hardware sampling | 250–60,000 ms, default 1,000 | How often FrameLite polls selected sensors. Some devices have their own limits. |

Select a preset or enter whole milliseconds and choose **Apply**. For example, FPS display at 500 ms updates twice per second while hardware sampling at 2,000 ms polls every two seconds. Neither interval changes frame collection.

- Live FPS, both lows and recent mean frame time use the most recent second. [Why the two lows can match](../README.en.md#why-the-two-lows-can-match)
- ETW can deliver events in batches, so rapid refreshes can show repeated values. FrameLite aggregates live readings roughly every 100 ms of frame time. Display intervals over a second may hide brief stutters.
- The chart shows peaks in 100 ms bins across the last 12 seconds. Its vertical scale expands in steps and waits about two seconds before shrinking. Depending on the scale, blue guides mark 8.3, 16.7 and 33.3 ms, which correspond to about 120, 60 and 30 FPS.
- Once a capture has started, a second with no new frames can show 1 FPS. Very long frames can round to 0 FPS. Loading, pausing and shader compilation can all produce long intervals.
- With a long polling interval, Windows CPU load, package power and estimated frequency may receive one extra reading about 225 ms after the initial sample. If the main window is minimized with no game active, sampling pauses and sensor resources are released after 30 seconds of inactivity.

## Hardware readings

The portable package includes three signed PawnIO modules, their source code and licenses. The PawnIO driver and system library, NVIDIA drivers, Afterburner, HWiNFO and RTSS are separate. The built-in FPS collector works independently of these components.

| Metric | Requirements and limitations |
|---|---|
| CPU load and physical RAM | System-wide Windows counters. Memory values are in GiB. |
| CPU package power | Prefers the first processor package reported by Windows Energy Meter. Requires two samples. Shared readings may be available if the counter is missing. |
| CPU frequency | Current, peak and effective clocks measure different things. Effective clocks account for sleep time. A leading ≈ marks a Windows estimate. |
| CPU and CCD temperatures, per-core clocks | The [PawnIO modules](../vendor/PawnIO/README.md) target compatible AMD Family 1Ah, Model 44h systems. Per-core clocks cover up to 16 physical cores in one processor group. Effective frequency needs two samples. |
| CPU voltage, SoC voltage and RAM clock | Direct access requires a matching telemetry table. Some fields have only been tested with simulated data. Do not base voltage or overclock adjustments on them. RAM clock in MHz differs from transfer rate in MT/s. |
| DDR5 temperatures | Uses shared HWiNFO readings when available. Direct readings require a supported AMD controller and SPD5118 sensors with temperature enabled. Up to four modules update roughly every three seconds. Their numbers may differ from motherboard slot labels. |
| NVIDIA GPU readings | Requires the driver to provide NVML. Supported readings vary by device. Check which GPU is being monitored on hybrid or multi-GPU systems. |
| GPU core voltage and VRAM temperature | The dedicated NVAPI path targets desktop RTX 5090 devices with PCI ID `10DE:2B85`. Driver changes can affect support. Other readings may come from Windows, NVML or shared data. Core voltage and power connector input voltage are different measurements. |

If you already use Afterburner or HWiNFO, you can enable shared memory to supply additional readings. In HWiNFO, look for **Shared Memory Support**. Coverage depends on the exact sensors and names the external tool exposes.

## Troubleshooting

**No FPS appears.** Bring the game to the foreground and select the rendering process manually. Check the active source in **Overview**. If FrameLite falls back to RTSS and RTSS is unavailable, stop capture and check **Capture → Capture access**. If the game uses an unsupported event path, an existing RTSS setup may help.

**FPS differs from another tool.** Built-in capture measures application frame submissions. Some generated frames, including those produced by DLSS frame generation, may be absent. RTSS can also sample at a different point in the rendering pipeline.

**The dashboard works but the game overlay is missing.** Check **In-game HUD**, enable at least one available metric and turn on **Hardware** for hardware-only layouts. Try borderless windowed mode with the game in the foreground. To reset placement and colors, choose **Overlay → Appearance → Reset style → Apply**.

**A metric shows a dash or disappears.** Allow two polling cycles, then check the source or availability hint in **Overlay → Metrics**. Standard access hides unavailable readings. Administrator access still depends on compatible hardware, drivers and data sources.

**Settings or exports cannot be saved.** Extract the entire package to a writable local folder. If an export fails, check write access to `reports/` and free disk space, then choose **Capture → Retry export**. If any failed exports remain, FrameLite asks whether to retry or discard them before exiting. To restore defaults, close FrameLite and rename `FrameLite.ini` as a backup before restarting.

**Reporting an issue.** Include your Windows version, CPU, GPU, driver, game, display mode, frame generation setting, capture source and steps to reproduce. Describe the expected and actual results. Hide account details, private paths and unrelated windows in screenshots.
