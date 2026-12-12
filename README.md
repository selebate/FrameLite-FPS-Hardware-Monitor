# FrameLite · 游戏帧率与硬件监控

**简体中文** · [English](README.en.md)

在游戏内查看 FPS、1% Low、0.1% Low、帧时间和硬件读数。FrameLite 使用原生 C++，支持 Windows x64、前台游戏自动识别、可点穿的浮窗和逐帧 CSV 导出。

**[下载 Windows x64 双语版](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/FrameLite-windows-x64.zip)** · [v0.1.0-preview.3 发行说明](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/tag/v0.1.0-preview.3) · [SHA-256 校验值](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/SHA256SUMS.txt) · [源码包](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.3/FrameLite-source.zip)

**本版新增**　将 FPS、两项 Low 和硬件读数排成一行，或按设备分组显示。想保存跑分记录，可在监控结束前打开「结束时导出」。开关默认关闭，[查看保存方式](docs/USAGE.md#保存记录)。

![横向单行浮窗，帧率与 GPU、CPU、RAM 的模拟读数](docs/images/single-row.png)

完整解压运行包，双击 `FrameLite.exe`。窗口顶部可随时切换简体中文和英语。升级前先导出需要保留的记录并退出旧版。要沿用原设置，请将原来的 `FrameLite.ini` 复制到新版 EXE 旁。

**只看帧率时，无需安装 MSI Afterburner、RTSS 或 PawnIO。** 内置 [PresentMon](https://github.com/GameTechDev/PresentMon) 通过 Windows ETW 读取帧提交事件。部分电脑需要管理员权限才能开始采集。

[快速开始](#快速开始) · [硬件兼容性](#硬件兼容性) · [使用手册](docs/USAGE.md) · [构建与测试](BUILDING.md) · [第三方组件](THIRD_PARTY_NOTICES.md)

## 快速开始

> **预览版** · 建议使用 Windows 11 x64，Windows 10 22H2 x64 尚未充分验证。当前 EXE 未签名，请先确认来源并核对运行包的 SHA-256，再启动或授权。

1. 把运行包完整解压到当前用户可写的文件夹，保留 `vendor` 目录。
2. 双击 `FrameLite.exe`。若当前没有管理员权限，程序会向 [Windows 请求一次管理员授权](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shellexecutew#runas)。**确认**后按原配置启用完整采集。**取消或授权失败**时继续以普通权限运行，概览和浮窗只显示已勾选且能读到的数据，勾选和排序保持不变。
3. 首次启动按 Windows 显示语言选择界面。中文系统使用简体中文，其余使用英语。点顶部的 **English** 或 **简体中文** 即时切换，游戏内浮窗同步更新。程序会记住选择，切换不打断采集。
4. 保留「自动识别」和「游戏内显示」，进入游戏。建议先试无边框窗口。未识别时点「手动选择游戏」，选择真正渲染画面的进程。
5. 首次运行默认关闭硬件监控。需要时到「悬浮窗 → 显示项目」用中文或英文搜索并勾选传感器，再点「应用更改」。

普通权限下，如已有 [ETW 采集权限](https://learn.microsoft.com/en-us/windows/win32/api/evntrace/nf-evntrace-starttracew)或可用的 RTSS，仍可查看帧率。可用 `FrameLite.exe --no-elevate` 跳过本次授权请求，或停止监控后在「采集设置 → 采集权限」重试。[启动参数与权限说明](docs/USAGE.md#启动与权限)

## 运行效果

![监控概览，示例已打开「结束时导出」。帧率和硬件读数均为模拟数据](docs/images/overview.png)

- **看瞬时卡顿**。FPS、1% Low 和 0.1% Low 从第一个有效帧间隔开始显示。曲线保留近 12 秒的峰值，鼠标指向某一时刻即可查看耗时。
- **改显示内容**。点击概览中的数字即可编辑对应项目。默认按设备分组，每行可排 2、3、4 项。想让浮窗只占一行，选择「悬浮窗 → 外观与位置 → 横向单行 → 应用更改」。[查看悬停放大示例](docs/images/single-detail.png)
- **调浮窗外观**。在预览区拖动定位，或使用九宫格。字号、配色、背景透明度和读数间距独立可调。背景完全透明时文字依然可见。
- **保存测试记录**。开启「结束时导出」，载入场景后点「清零」，测完点「停止监控」。程序会把最近 60、120 或 300 秒内的有效帧记录写到 `reports/`。要临时保存一次，选择「采集设置 → 立即导出」。

只显示帧率

![三项帧率的单行浮窗，使用模拟数据](docs/images/fps.png)

按设备分组

![标准间距的分组浮窗，使用模拟数据](docs/images/overlay.png)

## 硬件兼容性

帧率采集与硬件传感器分开工作。管理员权限无法补齐缺失的硬件或驱动。某项显示「—」或普通权限下被隐藏时，可在「悬浮窗 → 显示项目」查看来源或缺失原因。

| 项目 | 数据来源与限制 |
|---|---|
| FPS、两项 Low、帧时间 | 内置 ETW 或已有 RTSS。内置路径不按 CPU 或显卡品牌筛选，能否采到取决于权限和游戏的渲染路径 |
| CPU 占用、物理内存用量 | Windows 系统读数，统计全机。占用率需两次采样 |
| CPU 频率、封装功耗 | 可用时读取 Windows 性能计数器和能源计量。带「≈」的频率是估算值。部分系统不提供相应计数器 |
| NVIDIA 显卡 | 通过显卡驱动的 NVML 读取占用、温度、功耗、显存用量、核心与显存频率、风扇。各卡支持的项目不同 |
| 显卡电压、显存温度 | 专用 NVAPI 读取路径仅匹配桌面 RTX 5090 的 `10DE:2B85`。其他型号仅在兼容的备用来源有值时显示 |
| AMD CPU、CCD、逐核频率、DDR5 温度 | 可选 [PawnIO](vendor/PawnIO/README.md) 路径仅适配 AMD Family 1Ah、Model 44h 及匹配的控制器、固件与传感器。驱动和系统库需另行提供 |
| 其他设备 | HWiNFO 或 Afterburner 已开放共享数据时可补充部分项目。Intel CPU、AMD / Intel 显卡不保证具备上表中的专用传感器数据 |

开发验证环境为 Ryzen 9 9950X3D、RTX 5090、DDR5 和 Windows 11 x64。专用传感器支持范围有限。多显卡系统中，NVML 默认读取第 0 张 NVIDIA 显卡，可能与实际渲染游戏的显卡不同。详见[设备与数据源说明](docs/USAGE.md#硬件读数)。

## 为什么两项 Low 有时相同

三项实时帧率使用**近 1 秒**内结束的有效帧间隔。设共有 `N` 个间隔，计时单位是毫秒。

| 指标 | 计算方法 |
|---|---|
| FPS | 1000 除以所有间隔的平均值 |
| 1% Low | 取耗时最长的 `max(1, floor(N / 100))` 个间隔，用 1000 除以它们的平均值 |
| 0.1% Low | 取耗时最长的 `max(1, floor(N / 1000))` 个间隔，用 1000 除以它们的平均值 |

结果四舍五入为整数。只有 144 个间隔时，两项都取最慢的一帧。有 240 个间隔时，两项分别取最慢的两帧和一帧。记录时长和数字刷新间隔不会改变这一秒的范围，不能直接把这两项与整段跑分的百分位结果比较。

## 常见问题

**浮窗没有出现。** 确认游戏位于前台、已开启「游戏内显示」、至少勾选了一项可见指标。先看概览里有没有帧率，再按[排查步骤](docs/USAGE.md#常见问题)区分采集和显示问题。独占全屏或游戏自身限制可能使浮窗不可见。

**开启帧生成后和别的工具读数不同。** 内置路径统计应用提交的帧间隔，不能保证包含 DLSS 等生成的所有显示帧。RTSS 的采样点也可能不同。

**是否会影响游戏。** 任何采集和绘制都有开销。只看帧率时可关闭硬件监控并最小化主窗口。建议用同一场景自行对比。更新间隔过长可能错过短暂卡顿。

**是否会注入游戏。** FrameLite 自身使用独立的透明窗口和 ETW，不向游戏进程注入代码。第三方工具有各自的工作方式。请遵守游戏的使用规则，不保证所有反作弊环境均兼容。

## 配置、隐私和许可

设置保存在程序目录的 `FrameLite.ini`，导出的逐帧 CSV 和同名 JSON 位于 `reports/`。导出文件名和元数据中包含进程信息。程序在本地读取前台窗口和进程信息，没有内置遥测上传、自动更新或驱动安装功能。关闭程序后可备份或移走 INI 来恢复默认设置。

FrameLite 原创代码采用 [MIT 许可证](LICENSE)，Copyright © 2026 selebate。[第三方组件](THIRD_PARTY_NOTICES.md)保留各自的许可证与版权声明。
