# FrameLite user guide

[简体中文](USAGE.md) · **English** · [Project overview](../README.en.md) · [Build from source](../README.en.md#build-from-source)

This guide covers [FrameLite v0.1.0-preview.6](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.6). Learn about [frame generation and Reflex](#frame-generation-and-reflex), [the Low window](#capture-and-refresh-rates), [detecting running games](#choosing-a-game), [reordering a single row](#reordering-a-single-row), [skins](#choosing-a-skin), [Keep HUD visible](#keeping-the-hud-visible) and [OLED pixel shift](#oled-pixel-shift).

## Language and window layout

At every launch, FrameLite reads your Windows display language. The window and game overlay use Simplified Chinese for any Chinese display language and English for all others. Both interfaces accept searches in either language. Try `VRAM` or `显存温度` to find GPU memory temperature.

Drag an edge or corner of the main window to resize it, or maximize the window. The layout adapts to the available space.

| Window | Layout |
|---|---|
| [Narrow · Terracotta](images/en/terracotta-home.png) | Overlay has four tabs. Choose readings under **Metrics**, arrange them under **Order**, then customize **Position** and **Colors**. |
| [Standard · Classic](images/en/overview.png) | **Metrics** combines selection and ordering. **Appearance** combines position and color controls. |
| [Wide · Midnight](images/en/midnight-home.png) | Overview shows hardware readings to the right of the chart. Capture shows recording and refresh settings side by side. |

## Startup and permissions

Extract `FrameLite-windows-x64.zip` into a writable local folder. Keep `vendor` beside `FrameLite.exe`. The Windows ZIP includes a bilingual `QuickStart.txt`. For offline instructions with screenshots, extract `FrameLite-source.zip` and open `docs/USAGE.en.md` in a Markdown viewer.

The executable is unsigned. Verify the source and SHA-256 checksum of the matching package before you run it or approve administrator access.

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

On the first launch, dashes mean FrameLite is waiting for a valid frame interval. Hardware monitoring starts off. This example shows the idle Overview screen after granting administrator access.

![First launch with Auto and Show HUD enabled and hardware monitoring off](images/en/first-open.png)

**If the game is already running**, **Auto** gives a foreground game priority. At launch only, when Overview or the desktop is in front, FrameLite also checks for visible, non-minimized windows from recognized game engines. If the qualifying windows belong to one process, FrameLite verifies continued frame submissions or an advancing RTSS frame count before monitoring it. If several processes qualify, bring the intended game to the foreground.

A window can appear before a game starts rendering. During automatic detection, the built-in collector requests pending frame events again. If the first batch has too few valid intervals, it allows up to 1.5 extra seconds for the next batch to confirm the game. This retry runs only during detection.

Returning to the game triggers a fresh check immediately, even if the last check timed out waiting for frames. Restore or resume a minimized or paused game so it can render again. If detection fails or picks the wrong window, use **Select game** to lock onto the rendering process. Re-enable **Auto** to resume automatic switching.

Check **Overview** for capture status. With **Show HUD** on, the HUD appears only over the foreground game by default. To see it on the desktop too, enable [Keep HUD visible](#keeping-the-hud-visible).

| Action | Effect |
|---|---|
| Switch to the desktop or another display | The HUD hides by default. With **Keep HUD visible** on, it stays on the game's display. Capture continues in both modes. |
| Disable **Show HUD** in the top bar | The overlay hides. Frame recording and enabled hardware polling continue. The switch stays off across launches until you turn it back on. |
| Disable **Hardware** | Regular sensor polling pauses. Your chosen metrics and order are preserved. Opening the editor can still sample readings for the preview. |
| Select **Reset** | After confirmation, the current recording is cleared and a new measurement begins. |
| Select **Stop** | The current results stay available. Automatic detection avoids immediately picking the same process again. |
| Switch games | FrameLite ends the current capture and starts a separate one. The previous recording remains available under **Capture → Export now**. |
| Close the main window | FrameLite follows the **Auto CSV** setting without a routine export prompt. It still prompts you about unapplied Capture settings or failed exports. |

### Keeping the HUD visible

Open **Overlay** and turn on **Keep HUD visible**. The change takes effect immediately and saves automatically. Turn it off to show the HUD only when the game is in front.

![Keep HUD visible enabled on the Appearance tab, with sample readings](images/en/glass-style.png)

When you press Alt+Tab or use another screen, the HUD stays on the game's display and passes clicks through. A background game may pause rendering or cap its frame rate. The HUD hides if you stop monitoring, exit the game, disable **Show HUD** in the top bar or have no available readings.

## Saving recordings

**Auto CSV is off by default.** Turn it on in **Overview** before the capture ends. FrameLite remembers your choice. Switching it on does not export an earlier run. If you have already stopped, use **Capture → Export now**.

![Auto CSV turned on in the upper right of Overview, with sample readings](images/en/overview.png)

- **On.** FrameLite saves the capture when you stop monitoring, the game process exits, you switch games or you close FrameLite during capture. Only valid frame intervals within the recording window are included. If there are no frames or no new frames since the last export, FrameLite skips the automatic export.
- **Off.** The capture ends without writing a file. Use **Capture → Export now** before closing FrameLite to keep your data. Unsaved frames are lost on exit.
- **Manual export** works with either setting. If both the current and previous recordings have data, you can choose one. A single recording exports directly. **Export now** is disabled while writing or when no frame intervals are available. Hardware-only monitoring produces no frame CSV.

A manual export saves a snapshot in the background while recording continues. With built-in capture, stopping manually or exiting the game normally lets FrameLite receive the last batch of events Windows delivers when the trace closes. FrameLite processes these events before creating the final recording. If you see “Collecting the last frames before stopping”, let it finish.

FrameLite keeps the current and previous recordings in memory, each limited to its recording window. A failed export leaves the data available for retry. Retry before subsequent runs replace the recording. A crash, forced termination or power loss can discard data held in memory.

Look in `reports/` beside the executable. Each CSV filename includes the process name, export time and process ID. The matching JSON contains the process name and ID, actual capture source, recording window in seconds and number of frame intervals. Check these details before sharing either file.

| CSV field | Meaning |
|---|---|
| `Frame` | Interval number in this export, starting at 1 |
| `ElapsedMs` | Cumulative duration through this interval, in milliseconds |
| `FrameTimeMs` | Duration of this interval, in milliseconds |

## Choosing metrics

**Overlay settings take effect immediately and save automatically.** This includes selected readings, layout, appearance and switches. When you drag a reading, the HUD preview or a slider, FrameLite saves the result when you release the mouse. Press Esc or select **Overview** to leave the editor and keep your changes. To undo a change, select the previous setting again.

![Metric editor with sample readings](images/en/metrics.png)

1. Open **Overlay → Metrics** or click a reading in **Overview** to jump directly to its category. **Edit metrics** opens your selection.
2. Search in English or Chinese, choose a category, or scroll the list using the wheel or scrollbar. Select a row to toggle it. When the list and preview appear together, hover over an item to highlight its place in the preview.
3. Drag within a device group to reorder its metrics. In a narrow window, open **Order** first. Drag a CPU metric onto a GPU metric to move the entire CPU group. Frame metrics come first.
4. Uncheck FPS, 1% Low or 0.1% Low individually to hide them. With a hardware metric selected, **Clear sensors** removes all hardware readings. To pause polling and keep your selection, turn off **Hardware**.

VRAM use, clock and temperature belong to GPU. Memory module temperatures belong to RAM. Empty groups take no space. The HUD hides if there are no visible metrics.

### Frame generation and Reflex

Go to **Overlay → Metrics → FPS** to select and reorder each reading separately. The screenshot uses simulated data.

![Native, displayed and Reflex readings](images/en/frame-channels.png)

| To measure | Select | How it works |
|---|---|---|
| Game rendering rate | Native FPS, Native frame time | Counts one Reflex Present start per game frame ID. Frame time is the mean interval between those markers. |
| Output including generated frames | Displayed FPS, Displayed frame time | Uses Windows display timestamps for the primary swap chain. Counts observable generated frames and excludes discarded frames. Works with frame generation off, too. |
| CPU game processing | Reflex game latency | Mean duration from simulation start to Present start for the same frame, also called FS2P. |
| PC latency | Reflex PC latency | Estimates [NVIDIA PC latency](https://developer.nvidia.com/blog/understanding-and-measuring-pc-latency/) using input events, tagged frame IDs and matched display events. Excludes peripheral and display panel latency. |

![Single-row HUD showing the six optional readings with sample data](images/en/frame-strip.png)

In this example, native frames arrive about 16.67 ms apart and displayed frames arrive about 8.33 ms apart, giving 60 and 120 FPS respectively. FrameLite counts each stream independently without assuming a DLSS multiplier. These intervals describe frame cadence. Measuring how long it takes for an input to affect a displayed frame requires additional input and display events.

If **Game lat.** has a value while **PC lat.** shows a dash, check the hints in **Overlay → Metrics → FPS**. The first reading only needs simulation and Present markers from the same frame. The second also needs a sampled input tagged with a frame ID and a matching display event. Administrator access cannot supply missing game markers. Standard mode hides unavailable readings.

All six readings require built-in capture and are off by default. Native and game latency readings reuse the existing session. Displayed readings enable additional display tracking. If PC latency is the only extra metric, display tracking waits for a tagged input. Leave all six unchecked to minimize overhead. Basic readings remain available with RTSS.

Current FPS, both lows, the chart and CSV keep using the original frame stream. Built-in capture counts application submissions, which can include generated frames. Toggling these metrics preserves the recording and keeps auxiliary events out of the CSV.

### Reordering a single row

Choose **Single row** under **Metrics → HUD layout** or **Order → HUD layout** in a narrow window. The preview shows a horizontal strip in HUD order. Drag a reading left or right and release it to save the new order. If the strip extends beyond the preview, use the left and right arrows or scroll the mouse wheel over the strip to move one metric at a time. Scrolling affects only the preview. The in-game HUD still shows the full row.

![Single-row ordering preview with horizontal dragging and scrolling](images/en/single-order.png)

## Appearance and placement

![Appearance settings with sample data](images/en/appearance.png)

The in-game overlay passes mouse clicks through to the game. To move it, open **Overlay → Appearance** and drag the overlay inside the preview. You can also choose a position on the nine-point grid and fine-tune the horizontal position, vertical position and edge margin. In a narrow window, use **Position** to move the HUD and **Colors** to set its colors.

Select **Single row** to show all readings from left to right. Wide rows scale down to fit your screen. For larger text, choose Compact spacing or select fewer metrics.

![Single row with sample FPS and hardware readings](images/en/single-row.png)

Hover over the scaled preview to magnify the readings under the pointer. Drag the row to reposition it.

![Single row preview with the highlighted section enlarged below](images/en/single-detail.png)

To [reorder the readings](#reordering-a-single-row), drag them in the **Metrics** preview. Choosing two, three or four columns under **HUD layout** switches to grouped mode with that column count. To restore the previous count, choose **Appearance → Grouped**.

| Setting | Options |
|---|---|
| Position | Relative to the game's monitor. Defaults to the top right with a 10-pixel margin. The margin range is 0–48 logical pixels. |
| Font size | 10–24 logical pixels, scaled with the display. Default 13. |
| Colors | Silver, Mint, Amber or Ice. You can set separate colors for values, labels and units, and the background. |
| Background transparency | 0% is opaque. 100% hides the background and keeps the text visible. Default 26%. |
| Spacing | [Compact](images/en/compact.png), [Standard](images/en/overlay.png) or [Roomy](images/en/spacious.png). Standard is the default. |
| HUD layout | Grouped by default, with up to 2, 3 or 4 metrics per row per device. Default 3. Single row ignores the column count. |

The appearance preview uses sample values and may scale the overlay to fit. The in-game overlay also scales down if needed to stay on screen.

### OLED pixel shift

Open **Overlay → Appearance** or **Overlay → Position** in a narrow window. Turn on **OLED pixel shift**. It is off by default. Only the game HUD moves. The main window, preview and saved anchor stay in place.

While visible, the HUD moves one physical pixel horizontally or vertically every two minutes. It stays within two pixels of the saved position on each axis. At screen edges the movement folds inward or is limited by available space. Hiding the HUD pauses the countdown. With **Keep HUD visible** on, the HUD continues to shift as long as it remains visible. Turn pixel shift off to return to the saved position.

Pixel shift reduces the time static text stays at one position. It cannot guarantee protection against burn-in.

### Choosing a skin

Select **Skins** in the top right. First choose **Both**, **Window** or **Overlay**, then select a skin card. **Each card takes effect immediately and saves automatically.** The picker stays open so you can keep adjusting. To mix two skins, try **Window → Midnight** followed by **Overlay → Liquid Glass**.

Click ×, press Esc or click outside the picker to close it. Your choices stay in effect. To restore the previous skin, choose the same target and select its original card.

![Skin picker with a sample overlay](images/en/skins.png)

| Skin | Window and overlay |
|---|---|
| [Classic](images/en/overview.png) | A light window and your chosen HUD background color. |
| [Liquid Glass](images/en/glass-home.png) | Curved highlights and refraction over the app's own background. The [HUD](images/en/glass-hud.png) uses cached reflections without capturing game frames. |
| [Midnight](images/en/midnight-home.png) | A navy window with cyan accents and a cool blue gradient on the [HUD](images/en/midnight-hud.png). |
| [Terracotta](images/en/terracotta-home.png) | A parchment background with terracotta and amber accents. The warm [HUD](images/en/terracotta-hud.png) has a thin gold rim. |

Skins preserve text colors, background color settings, transparency, placement and spacing. Midnight and Terracotta tint your chosen background color. At 100% background transparency, only the text is visible. Changing skins leaves pending Capture settings untouched. **Reset style** preserves the skin. Existing Liquid Glass choices carry over when you upgrade.

![Single-row glass overlay with sample values](images/en/glass-strip.png)

## Capture and refresh rates

![Capture settings and editable refresh intervals](images/en/capture.png)

**Capture settings require confirmation.** After changing the frame source, Low window, recording window or refresh rates, select **Apply** to save or **Cancel** to discard edits on this page. For details on frame, latency and hardware requirements, select **Sources** beside **Frame rate and recording**.

Stop capture before changing **Capture → Frame source**. **Auto · PresentMon first** tries the built-in collector and falls back to an existing RTSS session if needed. **PresentMon only** disables fallback. **RTSS** requires RTSS to be running and tracking the game. FrameLite does not launch RTSS.

| Setting | Range | What it controls |
|---|---|---|
| Low window | 1, 10, 30 or 60 seconds, default 1 | Both lows use the available samples in this rolling window, starting with the first interval. You can apply a change during capture. |
| Recording window | 60, 120 or 300 seconds, default 120 | Average FPS, longest frame and CSV history. Shortening the window can remove older samples. |
| FPS display | 100–60,000 ms, default 1,000 | Refresh rate of frame readings in the main window and HUD. |
| Hardware sampling | 250–60,000 ms, default 1,000 | How often FrameLite polls selected sensors. Some devices have their own limits. |

Select a preset or enter whole milliseconds and choose **Apply**. For example, FPS display at 500 ms updates twice per second while hardware sampling at 2,000 ms polls every two seconds. Neither interval changes frame collection.

When **Overview** is idle, the regular hardware preview interval is at least five seconds. A longer interval remains unchanged. The dashboard shows the effective interval. Opening settings, probing a game or starting a capture restores your configured interval. A game being monitored in the background keeps its regular cadence.

- Live FPS and recent mean frame time use the most recent second regardless of the Low window. [Why the two lows can match](../README.en.md#why-the-two-lows-can-match)
- ETW can deliver events in batches, so rapid refreshes can show repeated values. FrameLite aggregates live readings roughly every 100 ms of frame time. Display intervals over a second may hide brief stutters.
- The chart shows peaks in 100 ms bins across the last 12 seconds. Its vertical scale expands in steps and waits about two seconds before shrinking. Depending on the scale, blue guides mark 8.3, 16.7 and 33.3 ms, which correspond to about 120, 60 and 30 FPS.
- Built-in capture holds the last measured values between ETW batches. After two seconds without new frames, live FPS, both lows and recent frame time show a dash. The recording average and longest frame remain available. Loading, pausing and shader compilation can all produce long intervals. Very long frames can round to 0 FPS.
- With a long polling interval, Windows CPU load, package power and estimated frequency may receive one extra reading about 225 ms after the initial sample. If the main window is minimized with no game active, sampling pauses and sensor resources are released after 30 seconds of inactivity.

For the same simulated recording, the [one-second window](images/en/low-window.png) gives 76 FPS for both lows, while the [30-second window](images/en/overview.png) gives 80 and 46 FPS. The 24.30 ms label marks the largest spike in the last 12 seconds. The chart always covers those 12 seconds, whatever Low window you choose.

### Reducing overhead

If you only need FPS and both lows, turn off **Hardware** and minimize the main window. For hardware monitoring, select only the readings you use. The HUD reuses labels and backgrounds and skips redraws when the displayed values stay the same. Frame collection continues between display updates.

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

Built-in capture uses Windows' [independent ETW session mode](https://learn.microsoft.com/en-us/windows/win32/etw/logging-mode-constants) to reduce the impact of event write failures in other monitoring tools. After an update, exit the old FrameLite instance and open the new one. The game can keep running.

**FPS differs from another tool.** Built-in capture measures frame submissions. Depending on the rendering path, that stream may include generated frames or omit some of them. RTSS can also sample at a different point in the rendering pipeline.

**Current FPS works but the new readings are blank.** Check **Capture → Frame source**. RTSS mode and RTSS fallback provide only basic frame data. With built-in capture, let the game render for a few seconds. Native readings require game markers and displayed readings need Windows display events. [See what each metric needs](#frame-generation-and-reflex).

**The dashboard works but the game overlay is missing.** Check **Show HUD**, enable at least one available metric and turn on **Hardware** for hardware-only layouts. Try borderless windowed mode with the game in the foreground. To reset placement and colors, choose **Overlay → Appearance → Reset style**.

**A metric shows a dash or disappears.** Allow two polling cycles, then check the source or availability hint in **Overlay → Metrics**. Standard access hides unavailable readings. Administrator access still depends on compatible hardware, drivers and data sources.

**Settings or exports cannot be saved.** Extract the entire package to a writable local folder. If an export fails, check write access to `reports/` and free disk space, then choose **Capture → Retry export**. If any failed exports remain, FrameLite asks whether to retry or discard them before exiting. To restore defaults, close FrameLite and rename `FrameLite.ini` as a backup before restarting.

**Reporting an issue.** Include your Windows version, CPU, GPU, driver, game, display mode, frame generation setting, capture source and steps to reproduce. Describe the expected and actual results. Hide account details, private paths and unrelated windows in screenshots.
