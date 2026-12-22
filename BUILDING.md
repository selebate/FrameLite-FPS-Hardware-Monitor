# 从源码构建 FrameLite

[项目说明](README.md) · [使用手册](docs/USAGE.md) · [Build instructions in English](README.en.md#build-from-source)

如果你下载的是 [Windows x64 运行包](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-windows-x64.zip)，完整解压后可以直接运行 `FrameLite.exe`，无需编译。以下步骤适用于[双语版源码包](https://github.com/selebate/FrameLite-FPS-Hardware-Monitor/releases/download/v0.1.0-preview.6/FrameLite-source.zip)或完整源码目录。简体中文和英语内置于同一个 EXE 中，无需下载语言包。

FrameLite 每次启动都读取当前用户的 Windows 显示语言。中文环境显示简体中文，其他环境显示英语。[窗口布局](docs/USAGE.md#语言与窗口布局)随尺寸变化，[皮肤](docs/USAGE.md#皮肤选择)与悬浮窗设置即时生效并自动保存，支持[单行拖动排序](docs/images/single-order.png)。[采集设置](docs/USAGE.md#采集与刷新)保留「应用更改」和「取消」。

## 编译环境

- Windows x64，Windows PowerShell 5.1 或 PowerShell 7。
- 推荐安装 Visual Studio 2022 Build Tools 的「使用 C++ 的桌面开发」工作负载，选择 MSVC x64 工具、较新的 Windows 11 SDK 和 C++ 标准库。主程序使用 C++17，内置 PresentData 使用 C++20。
- 从开始菜单打开 **x64 Native Tools Command Prompt for VS 2022**，输入 `powershell -NoProfile` 进入继承了编译环境的 PowerShell。也可直接使用已初始化 x64 工具链的开发者 PowerShell。用 `Get-Command cl.exe, link.exe` 确认工具可见。[微软命令行编译说明](https://learn.microsoft.com/en-us/cpp/build/building-on-the-command-line)
- 本预览版已在 Windows x64 下通过 clang-cl、lld-link、MSVC 运行库和 Windows SDK 构建。标准 MSVC 路径尚未在另一台装有 Visual Studio 的电脑上验证。

## 常用命令

在含有 `build.ps1` 的源码根目录执行。

```powershell
# 只编译，生成 build\FrameLite.exe
.\build.ps1 -StageOnly

# 编译并运行本地测试，成功后更新根目录的 FrameLite.exe
.\build.ps1 -Test

# 可选，获取并核验 PresentMon 的公开回放样本后运行完整测试
.\build.ps1 -Test -FetchGold -StageOnly

# 可选，在已登录的 Windows 图形桌面上验证隐藏测试窗口
.\tests\ui.ps1

# 生成两个本地 ZIP 和 SHA256SUMS.txt
.\package.ps1
```

1. 只运行 `.\build.ps1` 也能编译并将程序复制到根目录。若旧版正在运行，先退出，或使用 `-StageOnly`。生成的 EXE 旁边需要保留 `vendor\PawnIO` 才能使用对应的可选模块。
2. 普通编译和 `-Test` 不联网。无本地上游跟踪样本时，测试会明确提示跳过 ETL 回放，仍运行其余测试。选择 `-FetchGold` 后可下载固定提交的 4 个文件到 `build\upstream\Tests\Gold`，逐个检查 SHA-256，供后续离线复用。源码和运行包均不包含原始 ETL。
3. `tests\ui.ps1` 需要 .NET Framework 4.x 的 C# 编译器。它会启动单独的隐藏测试窗口，使用测试配置，不要求启动真实游戏或管理员提权。测试先核对当前 Windows 显示语言与标题，再分别验证中英文界面和指标搜索，无需修改系统语言。部分测试会检查 Windows 桌面合成状态。
4. `package.ps1` 先编译并运行本地测试，再通过文件清单生成 `dist\FrameLite-source.zip`、`dist\FrameLite-windows-x64.zip` 和 `dist\SHA256SUMS.txt`。可加 `-FetchGold`。它不会提交、推送或上传，也不会打包个人 INI、报告、备份或本地构建缓存。
5. 在 `dist` 目录执行以下命令，输出的两行 SHA-256 应与 `SHA256SUMS.txt` 一致。

```powershell
Get-FileHash -Algorithm SHA256 .\FrameLite-source.zip, .\FrameLite-windows-x64.zip
```

运行包只包含程序、双语快速指南、可选硬件模块及其配套源码和许可文件。完整图文手册和截图保留在源码包和仓库内。若运行清单误含图片或其他 `docs` 内容，脚本会在写包前报错。升级时请保留自己的 `FrameLite.ini` 和 `reports` 目录。

## 帧率与延迟测试

普通测试包含 `native/frame_channels_tests.cpp`，用合成事件检查原生和输出帧率、Reflex 标记匹配、事件积压和断流。统计测试会把 1、10、30、60 秒的两项 Low 与完整排序的结果比对。测试无需游戏或 NVIDIA SDK。真实读数取决于游戏和驱动上报的事件。

在源码根目录执行以下命令，可用当前程序的绘制代码生成中英文示例图。输出在 `build\previews`，使用模拟数据，不读取桌面或个人配置。采集设置页的可编辑字段由 `tests\ui.ps1` 的隐藏窗口测试生成。

```powershell
.\native\compile.ps1 -Source tests\preview.cpp -Console -Output build\previews\preview.exe
.\build\previews\preview.exe
```

`tests\ui.ps1` 同时验证不同尺寸和皮肤下分块绘制与完整重绘的像素一致性。运行完毕后，单独执行 `.\build\render-bench.exe` 可用模拟数据测量浮窗和主窗口的绘制耗时。它不启动 ETW，也不读取硬件。这些数字不能直接换算为游戏帧率变化。

## 目录与可选工具链

| 路径 | 内容 |
|---|---|
| `native/` | 当前 Windows C++ 主程序、帧时间统计、传感器、Win32 界面与测试 |
| `vendor/PresentMon/` | 帧采集源码、许可证及本地变更说明 |
| `vendor/PawnIO/` | 固定版本的签名模块、对应源文件、头文件、构建记录及许可。编译时核对三个签名模块的哈希 |
| `tests/` | 自动化测试和模拟窗口。`low_bench.cpp` 用于版本间基准，需要另备旧版 `stats.h` |
| `tests/reference/` | C# 参照实现，供性能对比与 D3D11 测试程序编译使用。运行包不含这些文件 |

如已有自备的 clang-cl 工具链，可将 `FRAMELITE_TOOLCHAIN` 设置为包含下列结构的**工具链根目录**。仅安装 LLVM 而没有 MSVC 头文件、库和 Windows SDK 无法完成链接。无需设置机器级环境变量。

```text
<root>/
  llvm-bin/{clang-cl.exe,lld-link.exe}
  msvc-sdk/crt/{include,lib/x86_64}
  msvc-sdk/sdk/include/{ucrt,shared,um,winrt}
  msvc-sdk/sdk/lib/{ucrt,um}/x86_64
```

切换编译器或 SDK 时建议从干净的源码目录重新构建。`native/compile.ps1` 可读取本地 `build/toolchain.path` 中的一行工具链位置作为备用，此文件不会进入发布包。

## 已知限制

构建不安装任何驱动，也不为 EXE 做数字签名。不要把个人配置、全量 ETL、真实游戏记录或自己的签名凭据提交到仓库。所有可选系统组件都应通过原始供应商提供的渠道获得。
