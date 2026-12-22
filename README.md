# FrameLite · 游戏帧率与硬件监控

**简体中文** · [English](README.en.md)

FrameLite 是一款用 C++ 编写的 Windows x64 游戏监控工具。可在浮窗里对比原生渲染和帧生成后的 FPS、帧时间，查看两项 Low、Reflex 延迟和硬件读数。支持游戏自动识别、鼠标点穿和逐帧 CSV 导出。

**[下载 Windows x64 双语版（约 441 KiB）](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-windows-x64.zip)** · [v0.1.0-preview.6 发行说明](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.6) · [SHA-256 校验值](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/SHA256SUMS.txt) · [源码包](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-source.zip)

![原生 60 FPS、输出 120 FPS 和两项 Reflex 延迟，使用模拟数据](docs/images/frame-strip.png)

**预览版 6 的运行包缩小了约 91%。** 解压后即可使用。运行包保留双语快速指南、传感器模块和许可文件，完整的[图文手册](docs/USAGE.md)和截图可在仓库与源码包中查看。

浮窗会跳过未变化的读数。只更新数字时会复用标签、单位和背景。新版概览会标出近 12 秒内最慢的帧间隔，方便定位短暂卡顿。[查看首次启动画面](docs/images/first-open.png)

- **对比原生与输出帧率**。在「悬浮窗 → 显示项目 → 帧率」中分别勾选原生和生成后的 FPS、帧时间、Reflex 游戏延迟与 PC 延迟。这六项默认关闭，需要内置采集。[查看数据要求](docs/USAGE.md#帧生成与-reflex)

- **选择 Low 统计时长**。在「采集设置」选择 [1、10、30 或 60 秒](#为什么两项-low-有时相同)，点「应用更改」。不会清空记录，实时 FPS 仍取近 1 秒。
- **自动识别游戏**。游戏和 FrameLite 谁先启动都可以。游戏窗口先出现、画面尚未开始渲染时，内置采集会再检查一次。[了解识别条件](docs/USAGE.md#开始和停止)
- **自定义浮窗**。按设备分组显示，或在[横向单行预览](docs/images/single-order.png)中拖动排序。皮肤和浮窗设置会自动保存。可选[切屏保留浮窗](docs/USAGE.md#切屏保留浮窗)和 [OLED 像素微移](docs/USAGE.md#oled-像素微移)。
- **调整界面**。[窗口布局](docs/USAGE.md#语言与窗口布局)随尺寸变化，界面跟随 Windows 显示语言。主窗口和浮窗可以分别选用[经典、液态玻璃、深海或暖陶](docs/USAGE.md#皮肤选择)。
- **保存测试记录**。监控结束前打开「结束时导出」，即可[自动保存逐帧 CSV 和本次监控信息](docs/USAGE.md#保存记录)。默认关闭。

升级前先导出需要保留的记录并退出旧版。将新版本解压到独立文件夹，再把原来的 `FrameLite.ini` 复制到新版 EXE 旁。旧报告仍在原目录的 `reports/` 中。

**只看帧率时，无需安装 MSI Afterburner、RTSS 或 PawnIO。** 内置 [PresentMon](https://github.com/GameTechDev/PresentMon) 通过 Windows ETW 读取帧提交事件。部分电脑需要管理员权限才能开始采集。

[快速开始](#快速开始) · [硬件兼容性](#硬件兼容性) · [使用手册](docs/USAGE.md) · [构建与测试](BUILDING.md) · [第三方组件](THIRD_PARTY_NOTICES.md)

## 快速开始

> **预览版** · 建议使用 Windows 11 x64，Windows 10 22H2 x64 尚未充分验证。当前 EXE 未签名，请先确认来源并核对运行包的 SHA-256，再启动或授权。

1. 把运行包完整解压到当前用户可写的文件夹，保留 `vendor` 目录。
2. 双击 `FrameLite.exe`。若当前没有管理员权限，程序会向 [Windows 请求一次管理员授权](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shellexecutew#runas)。**确认**后按原配置启用完整采集。**取消或授权失败**时继续以普通权限运行，概览和浮窗只显示已勾选且能读到的数据，勾选和排序保持不变。
3. 确认「自动识别」和「浮窗显示」已开启，启动游戏或切回已打开的游戏。建议先试无边框窗口。未识别时点「手动选择游戏」，选择真正渲染画面的进程。
4. 首次运行默认关闭硬件监控。需要时到「悬浮窗」用中文或英文搜索并勾选传感器，确认「硬件监控」已开启。

普通权限下，如已有 [ETW 采集权限](https://learn.microsoft.com/en-us/windows/win32/api/evntrace/nf-evntrace-starttracew)或可用的 RTSS，仍可查看帧率。可用 `FrameLite.exe --no-elevate` 跳过本次授权请求，或停止监控后在「采集设置 → 采集权限」重试。[启动参数与权限说明](docs/USAGE.md#启动与权限)

## 运行效果

![监控概览中的原生与输出帧率、两项 Low、帧时间及延迟，使用模拟数据](docs/images/overview.png)

图中原生帧间隔为 **16.67 ms**，输出帧间隔为 **8.33 ms**。这两项表示相邻帧之间的时间。游戏延迟和 PC 延迟需要另外匹配游戏标记和显示事件。

- **调整窗口**。拖动边框或四角改变大小。窗口较宽时，硬件读数移到概览右侧，采集设置并排显示。窗口较窄时，悬浮窗的指标、排序、位置和配色分开编辑。[深海 · 宽窗口](docs/images/midnight-home.png) · [暖陶 · 窄窗口](docs/images/terracotta-home.png)
- **看瞬时卡顿**。FPS、1% Low 和 0.1% Low 从第一个有效帧间隔开始显示。图上会标出近 12 秒的最高峰。把鼠标移到曲线上，可以查看每个 100 ms 时段内最长的帧间隔。
- **改显示内容**。点击概览中的数字即可编辑对应项目。默认按设备分组，每行可排 2、3、4 项。在「显示项目」选「横向单行」，就能在同一条预览中横向拖动读数来排序。窄窗口下打开「排序」。
- **调浮窗外观**。在「外观与位置」拖动浮窗预览来定位，松开鼠标时保存。窄窗口下打开「位置」。按 Esc 返回概览会保留修改。[查看悬停放大示例](docs/images/single-detail.png)
- **改采集参数**。在[采集设置](docs/images/capture.png)中调整帧率来源、Low 统计时长、记录时长和刷新间隔。点「应用更改」保存，或点「取消」放弃。「数据源帮助」会解释帧率、延迟和硬件读数的来源。
- **保存测试记录**。开启「结束时导出」，载入场景后点「清零」，测完点「停止监控」。程序会把最近 60、120 或 300 秒内的有效帧记录写到 `reports/`。要临时保存一次，选择「采集设置 → 立即导出」。

只显示帧率

![三项帧率的单行浮窗，使用模拟数据](docs/images/fps.png)

横向单行

![横向单行浮窗中的帧率与 GPU、CPU、RAM 模拟读数](docs/images/single-row.png)

按设备分组

![标准间距的分组浮窗，使用模拟数据](docs/images/overlay.png)

## 硬件兼容性

帧率采集与硬件传感器分开工作。管理员权限无法补齐缺失的硬件或驱动。某项显示「—」或普通权限下被隐藏时，可在「悬浮窗 → 显示项目」查看来源或缺失原因。窄窗口下打开「指标」即可。

| 项目 | 数据来源与限制 |
|---|---|
| FPS、两项 Low、帧时间 | 内置 ETW 或已有 RTSS。内置路径不按 CPU 或显卡品牌筛选，能否采到取决于权限和游戏的渲染路径 |
| 原生渲染、生成后、Reflex | 仅内置采集。原生帧率依赖游戏的 Reflex 标记，生成后帧率依赖 Windows 显示事件，PC 延迟还需要可匹配的输入标记。额外采集默认关闭 |
| CPU 占用、物理内存用量 | Windows 系统读数，统计全机。占用率需两次采样 |
| CPU 频率、封装功耗 | 可用时读取 Windows 性能计数器和能源计量。带「≈」的频率是估算值。部分系统不提供相应计数器 |
| NVIDIA 显卡 | 通过显卡驱动的 NVML 读取占用、温度、功耗、显存用量、核心与显存频率、风扇。各卡支持的项目不同 |
| 显卡电压、显存温度 | 专用 NVAPI 读取路径仅匹配桌面 RTX 5090 的 `10DE:2B85`。其他型号仅在兼容的备用来源有值时显示 |
| AMD CPU、CCD、逐核频率、DDR5 温度 | 可选 [PawnIO](vendor/PawnIO/README.md) 路径仅适配 AMD Family 1Ah、Model 44h 及匹配的控制器、固件与传感器。驱动和系统库需另行提供 |
| 其他设备 | HWiNFO 或 Afterburner 已开放共享数据时可补充部分项目。Intel CPU、AMD / Intel 显卡不保证具备上表中的专用传感器数据 |

开发验证环境为 Ryzen 9 9950X3D、RTX 5090、DDR5 和 Windows 11 x64。专用传感器支持范围有限。多显卡系统中，NVML 默认读取第 0 张 NVIDIA 显卡，可能与实际渲染游戏的显卡不同。详见[设备与数据源说明](docs/USAGE.md#硬件读数)。

## 为什么两项 Low 有时相同

打开「采集设置 → Low 统计时长」，选择 **1、10、30 或 60 秒**，点「应用更改」。两项 Low 共用一个滚动窗口，默认为 1 秒。刚开始监控时直接使用已有样本。实时 FPS 和近期平均帧时间始终取近 1 秒。

设 `N` 为选定 Low 窗口内结束的有效帧间隔数，计时单位为毫秒。两项 Low 沿用原始帧率来源，增减原生、输出或延迟读数不会改变统计样本。

| 指标 | 计算方法 |
|---|---|
| 实时 FPS | 1000 除以近 1 秒所有间隔的平均值 |
| 1% Low | 取耗时最长的 `max(1, floor(N / 100))` 个间隔，用 1000 除以它们的平均值 |
| 0.1% Low | 取耗时最长的 `max(1, floor(N / 1000))` 个间隔，用 1000 除以它们的平均值 |

结果四舍五入为整数。样本不足 200 个时，两项都取最慢的一帧。有 240 个间隔时，两项分别取最慢的两帧和一帧。记录时长和显示刷新间隔独立设置。整段跑分的百分位结果可能与这里不同。

下面两张截图使用同一段模拟帧记录。1 秒窗口内的两个 Low 都是 76 FPS。改为 30 秒后，较早的卡顿也会参与计算，两项分别为 80 和 46 FPS。

| [1 秒窗口](docs/images/low-window.png) | [30 秒窗口](docs/images/overview.png) |
|---|---|
| ![近 1 秒，两项 Low 均为 76 FPS](docs/images/low-window.png) | ![近 30 秒，两项 Low 分别为 80 和 46 FPS](docs/images/overview.png) |

## 常见问题

**浮窗没有出现。** 确认游戏位于前台、已开启「浮窗显示」、至少勾选了一项可见指标。先看概览里有没有帧率，再按[排查步骤](docs/USAGE.md#常见问题)区分采集和显示问题。独占全屏或游戏自身限制可能使浮窗不可见。

**开启帧生成后和别的工具读数不同。** 内置采集的「实时 FPS」统计提交事件，「原生渲染 FPS」统计游戏标记的真实帧，「生成后 FPS」统计 Windows 能追踪的显示帧。驱动和显示模式会影响可见事件，实际比例可能随场景变化。RTSS 的采样点也可能不同。

**怎样减少开销？** 只看基础 FPS 和 Low 时，可关闭硬件监控、取消勾选原生和输出读数及两项延迟，并最小化主窗口。原生帧率和游戏延迟复用已有会话，输出指标会额外跟踪显示事件。取消勾选两项 Low 后，程序会跳过慢帧筛选。

**是否会注入游戏？** FrameLite 自身使用独立的透明窗口和 ETW，不向游戏进程注入代码。第三方工具有各自的工作方式。请遵守游戏的使用规则，不保证所有反作弊环境均兼容。

## 配置、隐私和许可

设置保存在程序目录的 `FrameLite.ini`，导出的逐帧 CSV 和同名 JSON 位于 `reports/`。导出文件名和元数据中包含进程信息。程序在本地读取窗口和进程信息。自动识别开启时，启动阶段会检查一次可见游戏窗口，随后跟随前台窗口变化。程序没有内置遥测上传、自动更新或驱动安装功能。关闭程序后可备份或移走 INI 来恢复默认设置。

FrameLite 原创代码采用 [MIT 许可证](LICENSE)，Copyright © 2026 selebate。[第三方组件](THIRD_PARTY_NOTICES.md)保留各自的许可证与版权声明。
