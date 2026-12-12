# 可选硬件传感器模块

仅看 FPS、Low、CPU 占用和物理内存时，无需安装 PawnIO。此目录提供 [PawnIO.Modules 0.2.12](https://github.com/namazso/PawnIO.Modules/releases/tag/0.2.12) 的三个原版签名模块、对应源文件和许可，未包含驱动或系统库。

## 适用范围

- 直读路径要求 AMD Family 1Ah、Model 44h，开发验证设备为 Ryzen 9 9950X3D。仅 CPU 名称相近不足以确认兼容。
- 系统需要自行安装的 [PawnIO](https://pawnio.eu/)，以及读取设备所需的权限。程序从 Windows 的 x64 Program Files 已知文件夹定位 `PawnIO\PawnIOLib.dll`，仅加载与下表哈希一致的系统库。其他版本或自定义安装目录会跳过此来源，保留可用的其他数据源。
- AMDFamily17 用于 CPU、CCD 温度及频率。RyzenSMU 只解析已匹配版本的电源管理遥测表。部分字段只经过模拟测试。SmbusPIIX4 用于指定 AMD 控制器和 DDR5 SPD5118 温度读取。FrameLite 不安装驱动，不提供写入 SPD 或调整频率、电压的选项。
- 模块缺失、哈希不一致、权限不足时，对应传感器可能不可用，帧率不依赖这些模块。不建议更改完整性检查、关闭系统保护或随意替换 DLL。

## 完整性与来源

| 文件 | SHA-256 |
|---|---|
| 上游发行包 release_0_2_12.zip | `09698897CE19B92F1043A2E322CFCF0B1FE823E0B576971B178A65244FB0AF9D` |
| AMDFamily17.bin | `DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91` |
| RyzenSMU.bin | `301D9CA397108E09F31BFBD5AC4C9BB4F352A5DE68532C32DB3BA7DDCDE93450` |
| SmbusPIIX4.bin | `91F9B4B1C39E3D399CE48477A89D8F6BD3E58A2241064A4DAEC3A1513DFF56E5` |
| 外部 PawnIOLib.dll 2.2.0 | `D71F62627D66983BB9F5B1C269F27BCD8C1B8A46E794377A6330F84C198F4443` |

## 模块源码

[上游源码](https://github.com/namazso/PawnIO.Modules/tree/0.2.12)中这三个模块的 `.p`、`sleepmode.inc`、所需 `include/` 头文件及 [COPYING](COPYING) 保持原样。三个模块适用 LGPL-2.1-or-later，头文件保留原有 0BSD 声明。作者和具体许可见各文件。

[上游编译流程副本](upstream-ci.yml.txt)包含原始编译参数。构建 FrameLite 不需要重编模块。如需研究模块源代码，在本目录中使用上游对应的 Pawn 编译器及其依赖，可按以下方式编译每个模块。例如在 PowerShell 中运行

```powershell
pawncc AMDFamily17.p '-iinclude' '-C64' '-;+' '-(+' '-p'
pawncc RyzenSMU.p '-iinclude' '-C64' '-;+' '-(+' '-p'
pawncc SmbusPIIX4.p '-iinclude' '-C64' '-;+' '-(+' '-p'
```

这一步只产生编译输出，不会产生官方签名。随包分发的签名模块使用上游原件。
