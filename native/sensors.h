#pragma once
#include "language.h"
#include "refresh.h"
#include "hud_style.h"
#include "frame_options.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace fl {
enum SensorId {
    CpuLoad, CpuFreq, CpuVolts, CpuWatts, CpuTemp, CpuEff, SocVolts, CpuPeak,
    Ccd1, Ccd2, CoreFirst, CoreLast=CoreFirst+15, EffectiveFirst, EffectiveLast=EffectiveFirst+15,
    RamUsed, RamLoad, RamFree, RamHot, Dimm1, Dimm2, Dimm3, Dimm4, RamFreq,
    GpuLoad, GpuTemp, GpuWatts, VramUsed, GpuFreq, GpuVolts, VramFreq, FanSpeed, VramTemp,
    SensorCount
};
enum class Origin { None, Windows, NVML, AB, HWiNFO, WindowsEstimate, Energy, Pawn, NvApi };
enum FrameId { FpsNow, Fps1, Fps01, FpsAverage, FrameMs, LongestMs,
    NativeFps,NativeMs,DisplayFps,DisplayMs,ReflexGame,ReflexPc,FrameCount };
inline constexpr bool milliseconds(int id){
    return id==FrameMs||id==LongestMs||id==NativeMs||id==DisplayMs||id==ReflexGame||id==ReflexPc;
}
struct FrameDef {
    const char* key;
    const wchar_t *title, *label, *titleEn, *labelEn, *aliases;
};
constexpr FrameDef frameDefs[]={
    {"fps",L"实时 FPS",L"FPS",L"Current FPS",L"FPS",L"Frame rate 实时帧率"},
    {"low1",L"1% Low",L"1% LOW",L"1% Low",L"1% Low",L"1% FPS"},
    {"low01",L"0.1% Low",L"0.1% LOW",L"0.1% Low",L"0.1% Low",L"0.1% FPS"},
    {"avg",L"记录平均 FPS",L"记录平均 FPS",L"Average FPS",L"Avg FPS",L"Average frame rate 平均帧率"},
    {"ms",L"近期平均帧时间",L"帧时间 (ms)",L"Recent frame time",L"Frame",L"Average frame time 帧耗时"},
    {"worst",L"窗口最长帧",L"最长帧 (ms)",L"Longest frame",L"Longest",L"Worst frame time frame time max 最大帧时间"},
    {"native.fps",L"原生渲染 FPS",L"原生 FPS",L"Native FPS",L"Native FPS",L"原生帧率 渲染帧率 render fps base fps PCL"},
    {"native.ms",L"原生渲染帧时间",L"原生帧时",L"Native frame time",L"Native",L"原生帧时间 渲染时间 render ms base PCL"},
    {"display.fps",L"生成后 FPS",L"输出 FPS",L"Displayed FPS",L"Output FPS",L"输出帧率 显示帧率 帧生成后帧率 插帧 DLSS FG display"},
    {"display.ms",L"生成后帧时间",L"输出帧时",L"Displayed frame time",L"Output",L"输出帧时间 显示时间 帧生成 插帧 DLSS FG display ms"},
    {"reflex.game",L"Reflex 游戏延迟",L"游戏延迟",L"Reflex game latency",L"Game lat.",L"Reflex latency 模拟 提交 FS2P CPU"},
    {"reflex.pc",L"Reflex PC 延迟",L"PC 延迟",L"Reflex PC latency",L"PC lat.",L"Reflex latency 输入到显示 PC latency PCL"}
};
static_assert(_countof(frameDefs)==FrameCount);
inline const wchar_t* frameName(FrameId id){const auto& f=frameDefs[id];return tr(f.title,f.titleEn);}
inline const wchar_t* frameLabel(FrameId id){const auto& f=frameDefs[id];return tr(f.label,f.labelEn);}

// Sensor keys, units and source selection stay independent of the UI language.
enum class Hint { Windows, Shared, HwInfo, Energy, Pawn, Nvidia, None };
struct SensorDef {
    const char* key;
    const wchar_t *name, *shortName, *nameEn, *shortEn, *format;
    Hint hint;
    const wchar_t* aliases=L"";
};
constexpr SensorDef definitions[] = {
    {"cpu.usage", L"CPU 占用", L"CPU", L"CPU usage", L"Load", L"%.1f%%", Hint::Windows, L"CPU load CPU utilization 处理器占用率"},
    {"cpu.clock", L"CPU 频率", L"CPU 频率", L"CPU clock", L"Clock", L"%.0f MHz", Hint::Shared, L"CPU frequency processor speed 处理器频率"},
    {"cpu.voltage", L"CPU 核心电压", L"CPU 电压", L"CPU core voltage", L"Volts", L"%.3f V", Hint::HwInfo, L"CPU voltage Vcore 核心电压"},
    {"cpu.power", L"CPU 封装功耗", L"CPU 功耗", L"CPU package power", L"Power", L"%.1f W", Hint::Energy, L"CPU power CPU watts package watts 处理器功耗"},
    {"cpu.temp", L"CPU 温度", L"CPU 温度", L"CPU temperature", L"Temp", L"%.1f °C", Hint::Shared, L"Processor temperature 处理器温度"},
    {"cpu.effective", L"CPU 平均有效频率", L"有效频率", L"Avg. effective clock", L"Eff.", L"%.0f MHz", Hint::HwInfo, L"CPU effective clock CPU effective frequency average effective clock"},
    {"cpu.soc", L"CPU SoC 电压", L"SoC 电压", L"CPU SoC voltage", L"SoC", L"%.3f V", Hint::HwInfo, L"SoC volts"},
    {"cpu.peak", L"最高核心频率", L"最高频率", L"Peak core clock", L"Peak", L"%.0f MHz", Hint::Shared, L"max clock CPU peak frequency CPU peak clock"},
    {"cpu.ccd1", L"CCD1 温度", L"CCD1 温度", L"CCD 1 temperature", L"CCD1", L"%.1f °C", Hint::Pawn, L"CCD1 温度"},
    {"cpu.ccd2", L"CCD2 温度", L"CCD2 温度", L"CCD 2 temperature", L"CCD2", L"%.1f °C", Hint::Pawn, L"CCD2 温度"},
    {"core1.clock", L"核心 1 频率", L"核1 频率", L"Core 1 clock", L"Core 1", L"%.0f MHz", Hint::Pawn},
    {"core2.clock", L"核心 2 频率", L"核2 频率", L"Core 2 clock", L"Core 2", L"%.0f MHz", Hint::Pawn},
    {"core3.clock", L"核心 3 频率", L"核3 频率", L"Core 3 clock", L"Core 3", L"%.0f MHz", Hint::Pawn},
    {"core4.clock", L"核心 4 频率", L"核4 频率", L"Core 4 clock", L"Core 4", L"%.0f MHz", Hint::Pawn},
    {"core5.clock", L"核心 5 频率", L"核5 频率", L"Core 5 clock", L"Core 5", L"%.0f MHz", Hint::Pawn},
    {"core6.clock", L"核心 6 频率", L"核6 频率", L"Core 6 clock", L"Core 6", L"%.0f MHz", Hint::Pawn},
    {"core7.clock", L"核心 7 频率", L"核7 频率", L"Core 7 clock", L"Core 7", L"%.0f MHz", Hint::Pawn},
    {"core8.clock", L"核心 8 频率", L"核8 频率", L"Core 8 clock", L"Core 8", L"%.0f MHz", Hint::Pawn},
    {"core9.clock", L"核心 9 频率", L"核9 频率", L"Core 9 clock", L"Core 9", L"%.0f MHz", Hint::Pawn},
    {"core10.clock", L"核心 10 频率", L"核10 频率", L"Core 10 clock", L"Core 10", L"%.0f MHz", Hint::Pawn},
    {"core11.clock", L"核心 11 频率", L"核11 频率", L"Core 11 clock", L"Core 11", L"%.0f MHz", Hint::Pawn},
    {"core12.clock", L"核心 12 频率", L"核12 频率", L"Core 12 clock", L"Core 12", L"%.0f MHz", Hint::Pawn},
    {"core13.clock", L"核心 13 频率", L"核13 频率", L"Core 13 clock", L"Core 13", L"%.0f MHz", Hint::Pawn},
    {"core14.clock", L"核心 14 频率", L"核14 频率", L"Core 14 clock", L"Core 14", L"%.0f MHz", Hint::Pawn},
    {"core15.clock", L"核心 15 频率", L"核15 频率", L"Core 15 clock", L"Core 15", L"%.0f MHz", Hint::Pawn},
    {"core16.clock", L"核心 16 频率", L"核16 频率", L"Core 16 clock", L"Core 16", L"%.0f MHz", Hint::Pawn},
    {"core1.eff", L"核心 1 有效频率", L"核1 有效", L"Core 1 effective clock", L"Eff. 1", L"%.0f MHz", Hint::Pawn},
    {"core2.eff", L"核心 2 有效频率", L"核2 有效", L"Core 2 effective clock", L"Eff. 2", L"%.0f MHz", Hint::Pawn},
    {"core3.eff", L"核心 3 有效频率", L"核3 有效", L"Core 3 effective clock", L"Eff. 3", L"%.0f MHz", Hint::Pawn},
    {"core4.eff", L"核心 4 有效频率", L"核4 有效", L"Core 4 effective clock", L"Eff. 4", L"%.0f MHz", Hint::Pawn},
    {"core5.eff", L"核心 5 有效频率", L"核5 有效", L"Core 5 effective clock", L"Eff. 5", L"%.0f MHz", Hint::Pawn},
    {"core6.eff", L"核心 6 有效频率", L"核6 有效", L"Core 6 effective clock", L"Eff. 6", L"%.0f MHz", Hint::Pawn},
    {"core7.eff", L"核心 7 有效频率", L"核7 有效", L"Core 7 effective clock", L"Eff. 7", L"%.0f MHz", Hint::Pawn},
    {"core8.eff", L"核心 8 有效频率", L"核8 有效", L"Core 8 effective clock", L"Eff. 8", L"%.0f MHz", Hint::Pawn},
    {"core9.eff", L"核心 9 有效频率", L"核9 有效", L"Core 9 effective clock", L"Eff. 9", L"%.0f MHz", Hint::Pawn},
    {"core10.eff", L"核心 10 有效频率", L"核10 有效", L"Core 10 effective clock", L"Eff. 10", L"%.0f MHz", Hint::Pawn},
    {"core11.eff", L"核心 11 有效频率", L"核11 有效", L"Core 11 effective clock", L"Eff. 11", L"%.0f MHz", Hint::Pawn},
    {"core12.eff", L"核心 12 有效频率", L"核12 有效", L"Core 12 effective clock", L"Eff. 12", L"%.0f MHz", Hint::Pawn},
    {"core13.eff", L"核心 13 有效频率", L"核13 有效", L"Core 13 effective clock", L"Eff. 13", L"%.0f MHz", Hint::Pawn},
    {"core14.eff", L"核心 14 有效频率", L"核14 有效", L"Core 14 effective clock", L"Eff. 14", L"%.0f MHz", Hint::Pawn},
    {"core15.eff", L"核心 15 有效频率", L"核15 有效", L"Core 15 effective clock", L"Eff. 15", L"%.0f MHz", Hint::Pawn},
    {"core16.eff", L"核心 16 有效频率", L"核16 有效", L"Core 16 effective clock", L"Eff. 16", L"%.0f MHz", Hint::Pawn},
    {"ram.used", L"已用物理内存", L"已用内存", L"RAM used", L"Used", L"%.1f GiB", Hint::Windows, L"memory used used RAM 内存已用"},
    {"ram.usage", L"物理内存占用", L"内存占用", L"RAM usage", L"Load", L"%.1f%%", Hint::Windows, L"memory usage RAM load RAM utilization 内存使用率"},
    {"ram.free", L"可用物理内存", L"可用内存", L"Available RAM", L"Free", L"%.1f GiB", Hint::Windows, L"free memory available memory RAM free 剩余内存"},
    {"ram.hottest", L"内存最高温度", L"内存最高", L"Hottest DIMM", L"Max", L"%.1f °C", Hint::HwInfo, L"RAM temperature memory temperature DIMM temperature RAM temp 最高内存温度 内存温度"},
    {"ram.dimm1", L"内存条 1 温度", L"DIMM 1", L"DIMM 1 temperature", L"DIMM 1", L"%.1f °C", Hint::HwInfo, L"RAM temperature memory temperature 内存温度"},
    {"ram.dimm2", L"内存条 2 温度", L"DIMM 2", L"DIMM 2 temperature", L"DIMM 2", L"%.1f °C", Hint::HwInfo, L"RAM temperature memory temperature 内存温度"},
    {"ram.dimm3", L"内存条 3 温度", L"DIMM 3", L"DIMM 3 temperature", L"DIMM 3", L"%.1f °C", Hint::HwInfo, L"RAM temperature memory temperature 内存温度"},
    {"ram.dimm4", L"内存条 4 温度", L"DIMM 4", L"DIMM 4 temperature", L"DIMM 4", L"%.1f °C", Hint::HwInfo, L"RAM temperature memory temperature 内存温度"},
    {"ram.clock", L"内存时钟", L"内存时钟", L"RAM clock", L"Clock", L"%.0f MHz", Hint::HwInfo, L"memory clock memory frequency RAM frequency 内存频率"},
    {"gpu.usage", L"GPU 占用", L"GPU", L"GPU usage", L"Load", L"%.0f%%", Hint::Nvidia, L"GPU utilization GPU load 显卡占用率"},
    {"gpu.temp", L"GPU 温度", L"GPU 温度", L"GPU temperature", L"Temp", L"%.0f °C", Hint::Nvidia, L"GPU core temperature 显卡温度"},
    {"gpu.power", L"GPU 功耗", L"GPU 功耗", L"GPU power", L"Power", L"%.1f W", Hint::Nvidia, L"GPU watts 显卡功耗"},
    {"gpu.memory", L"已用显存", L"显存", L"VRAM used", L"VRAM", L"%.1f GiB", Hint::Nvidia, L"GPU memory used GPU VRAM 显存占用"},
    {"gpu.clock", L"GPU 核心频率", L"GPU 频率", L"GPU core clock", L"Clock", L"%.0f MHz", Hint::Nvidia, L"GPU clock GPU frequency 显卡频率"},
    {"gpu.voltage", L"GPU 核心电压", L"GPU 电压", L"GPU core voltage", L"Volts", L"%.3f V", Hint::None, L"GPU voltage GPU volts 显卡电压"},
    {"gpu.memclock", L"显存时钟", L"显存时钟", L"VRAM clock", L"Mem clk", L"%.0f MHz", Hint::Nvidia, L"GPU memory clock VRAM frequency 显存频率"},
    {"gpu.fan", L"GPU 风扇转速", L"GPU 风扇", L"GPU fan speed", L"Fan", L"%.0f%%", Hint::Nvidia, L"GPU fan speed 显卡风扇转速"},
    {"gpu.memtemp", L"显存温度", L"显存温度", L"VRAM temperature", L"Mem temp", L"%.1f °C", Hint::None, L"GPU memory temperature GPU mem temp 显存结温"}
};
static_assert(SensorCount == _countof(definitions) && SensorCount < 64);
inline const wchar_t* sensorName(SensorId id){const auto& s=definitions[id];return tr(s.name,s.nameEn);}
inline const wchar_t* sensorShort(SensorId id){const auto& s=definitions[id];return tr(s.shortName,s.shortEn);}
using Mask = uint64_t;
constexpr Mask bit(SensorId id){ return Mask{1}<<static_cast<unsigned>(id); }
constexpr Mask allSensors=(Mask{1}<<SensorCount)-1;
constexpr Mask coreClocks=bit(EffectiveFirst)-bit(CoreFirst);
constexpr Mask effectiveClocks=bit(RamUsed)-bit(EffectiveFirst);
constexpr Mask dimmBits=bit(RamHot)|bit(Dimm1)|bit(Dimm2)|bit(Dimm3)|bit(Dimm4);
constexpr Mask zenTemperatureBits=bit(CpuTemp)|bit(Ccd1)|bit(Ccd2);
constexpr Mask coreBits=coreClocks|effectiveClocks|bit(CpuPeak)|bit(CpuEff)|bit(CpuFreq);
struct SensorValue {
    double value=0;
    Origin source=Origin::None;
    bool valid() const { return source!=Origin::None; }
    std::wstring display(SensorId id) const {
        if(!valid()) return L"—";
        wchar_t s[64]{};
        swprintf_s(s,definitions[id].format,value);
        return source==Origin::WindowsEstimate ? std::wstring(L"≈ ")+s : std::wstring(s);
    }
};
struct Samples {
    std::array<SensorValue,SensorCount> data{};
    bool hwinfo=false,ab=false,temperatureDenied=false;
    unsigned pmVersion=0;
    HRESULT busStatus=S_OK,tableStatus=S_OK;
    bool any() const {for(const auto& a:data) if(a.valid())return true;return false;}
    const wchar_t* provider(SensorId id) const {
        switch(data[id].source){
            case Origin::Windows:return L"Windows";
            case Origin::WindowsEstimate:return tr(L"Windows 估算",L"Windows est.");
            case Origin::Energy:return tr(L"Windows 能耗",L"Energy Meter");
            case Origin::Pawn:return L"PawnIO";
            case Origin::NvApi:return L"NVAPI";
            case Origin::AB:return L"Afterburner";
            case Origin::NVML:return L"NVIDIA";
            case Origin::HWiNFO:return L"HWiNFO";
            default:
                if(temperatureDenied&&((coreBits|zenTemperatureBits|dimmBits|bit(CpuVolts)|bit(SocVolts)|bit(RamFreq))&bit(id)))
                    return tr(L"需管理员权限",L"Admin needed");
                if(id>=Dimm1&&id<=Dimm4&&data[Dimm1].valid())return tr(L"未检测到",L"Not detected");
                const auto hint=definitions[id].hint;
                if(hwinfo&&(hint==Hint::Shared||hint==Hint::HwInfo))
                    return tr(L"未提供读数",L"No reading");
                switch(hint){
                    case Hint::Windows:return L"Windows";
                    case Hint::Shared:return tr(L"需 AB / HWiNFO",L"AB / HWiNFO");
                    case Hint::HwInfo:return tr(L"需 HWiNFO",L"Needs HWiNFO");
                    case Hint::Energy:return tr(L"等待能源计量",L"Waiting…");
                    case Hint::Pawn:return tr(L"需 PawnIO",L"Needs PawnIO");
                    case Hint::Nvidia:return tr(L"需 NVIDIA",L"Needs NVIDIA");
                    default:return tr(L"暂无读数",L"No reading");
                }
        }
    }
};

// Keep sensor keys in the INI independent of the presentation. Each device
// starts on a fresh row; its first occurrence determines the order of groups.
inline constexpr int deviceOf(SensorId id){return id>=GpuLoad?2:id>=RamUsed?1:0;}
inline const wchar_t* deviceLabel(SensorId id){
    constexpr const wchar_t* names[]={L"CPU",L"RAM",L"GPU"};
    return names[deviceOf(id)];
}
struct DeviceRows {
    std::array<SensorId,SensorCount> items{};
    std::array<int,SensorCount> rowOf{};
    std::array<int,SensorCount+1> begin{};
    int rows=0,columns=0,groups=0;

    DeviceRows()=default;
    DeviceRows(const std::vector<SensorId>& order,int limit){
        limit=std::clamp(limit,2,4);
        bool seen[3]{};
        int used=0;
        for(auto head:order){
            const int device=deviceOf(head);
            if(seen[device])continue;
            seen[device]=true;++groups;
            int col=0;
            for(auto id:order){
                if(deviceOf(id)!=device)continue;
                if(!col)begin[rows++]=used;
                items[used]=id;
                rowOf[used++]=rows-1;
                columns=std::max(columns,++col);
                if(col==limit)col=0;
            }
        }
        begin[rows]=used;
    }
    int count()const{return begin[rows];}
    int groupBegin(int i)const{
        while(i>0&&deviceOf(items[i-1])==deviceOf(items[i]))--i;
        return i;
    }
    int groupEnd(int i)const{
        while(i+1<count()&&deviceOf(items[i+1])==deviceOf(items[i]))++i;
        return i+1;
    }
    int find(SensorId id)const{
        auto pos=std::find(items.begin(),items.begin()+count(),id);
        return pos==items.begin()+count()?-1:int(pos-items.begin());
    }
};

// Margins are reserved in logical pixels before drawing. Varying a reading
// never shifts another column or changes the game window's footprint.
struct HudMetrics {
    int pad,device,cell,framePitch,frameStep,rowStep,gap,inset;
};
struct SensorPrefs {
    Skin windowSkin=Skin::Classic;
    RefreshPrefs refresh;
    HudStyle style;
    int source=0,period=1,spacing=1;
    bool exportOnEnd=false;
    const HudMetrics& geometry()const{
        static constexpr HudMetrics layouts[]={
            {4,36,108,94,22,19,5,6},
            {6,40,118,98,24,22,7,8},
            {8,44,132,108,26,25,9,10}
        };
        return layouts[std::clamp(spacing,0,2)];
    }
    bool enabled=false,singleRow=false,keepOverlay=false,oledShift=false,hudVisible=true;
    int columns=3;
    std::vector<SensorId> order={GpuLoad,GpuTemp,GpuWatts,VramUsed,CpuLoad,RamUsed};
    std::vector<FrameId> frames={FpsNow,Fps1,Fps01,FpsAverage};
    bool frameVisible(FrameId id) const {return std::find(frames.begin(),frames.end(),id)!=frames.end();}
    FrameOptions frameOptions()const{
        return {frameVisible(NativeFps)||frameVisible(NativeMs),frameVisible(DisplayFps)||frameVisible(DisplayMs),
                frameVisible(ReflexGame),frameVisible(ReflexPc)};
    }
    Mask mask() const {Mask result=0;for(auto id:order)result|=bit(id);return result;}
    int index(SensorId id) const {
        auto it=std::find(order.begin(),order.end(),id);
        return it==order.end() ? -1 : static_cast<int>(it-order.begin());
    }
    void move(int from,int to){
        if(from<0||to<0||from>=int(order.size())||to>=int(order.size())||from==to)return;
        auto id=order[from];order.erase(order.begin()+from);order.insert(order.begin()+to,id);
    }
    int rows() const {return DeviceRows(order,columns).rows;}
    int frameCols() const {return frames.size()>9?4:frames.size()>4?3:int(frames.size());}
    int frameRows()const{return frames.empty()?0:(int(frames.size())+frameCols()-1)/frameCols();}
    int frameHeight()const{
        auto& g=geometry();
        return frames.empty()?0:2*g.pad+frameRows()*g.frameStep;
    }
    bool hasHardware()const{return enabled&&!order.empty();}
    bool hasOverlay()const{return hasHardware()||!frames.empty();}
    // A strip reserves space per metric, not per current value. A 2-digit
    // temperature and a 5-digit clock need very different amounts of room.
    static int stripField(int slot){
        if(slot<FrameCount){
            constexpr int widths[]={50,70,79,84,85,96,85,99,89,99,101,94};
            static_assert(_countof(widths)==FrameCount);
            return widths[slot];
        }
        auto id=SensorId(slot-FrameCount);
        if(id>=CoreFirst&&id<=EffectiveLast)return 101;
        switch(id){
        case GpuLoad:case FanSpeed:return 58;
        case GpuTemp:return 63;
        case CpuLoad:case RamLoad:return 70;
        case CpuTemp:return 73;
        case CpuVolts:case SocVolts:case GpuVolts:return 75;
        case CpuWatts:case GpuWatts:return 82;
        case RamUsed:case RamFree:case VramUsed:return 80;
        case GpuFreq:case RamFreq:return 88;
        case CpuFreq:return 90;
        case CpuPeak:case CpuEff:return 106;
        case VramFreq:return 112;
        case RamHot:case VramTemp:return 97;
        default:return 89;
        }
    }
    int stripCellWidth(int slot)const{return stripField(slot)+2*(geometry().inset-1);}
    // The renderer and the geometry calculation walk the same ordered cells.
    // The first cell of each device owns the inline device caption before it.
    template<class Visit> int stripLayout(Visit visit)const{
        if(!hasOverlay())return 0;
        const auto& g=geometry();
        int x=g.pad;
        auto append=[&](int slot,bool device){
            if(device)x+=g.device+g.inset;
            int w=stripCellWidth(slot);
            visit(slot,x,w,device);
            x+=w;
        };
        for(auto f:frames)append(int(f),false);
        if(hasHardware()){
            DeviceRows devices(order,4);
            for(int i=0;i<devices.count();++i){
                auto id=devices.items[i];
                append(FrameCount+int(id),i==0||deviceOf(devices.items[i-1])!=deviceOf(id));
            }
        }
        return x+g.pad;
    }
    int hudWidth()const{
        if(!hasOverlay())return 0;
        if(singleRow)return stripLayout([](int,int,int,bool){});
        auto& g=geometry();
        int pitch=g.framePitch;
        if(frameOptions().any())pitch+=24;
        else if(frameVisible(FrameMs)||frameVisible(LongestMs))pitch+=12;
        int hw=hasHardware()?DeviceRows(order,columns).columns*g.cell+g.device:0;
        return 2*g.pad+std::max(frameCols()*pitch,hw);
    }
    int hudHeight()const{
        if(singleRow)return hasOverlay()?2*geometry().pad+geometry().frameStep:0;
        if(!hasHardware())return frameHeight();
        auto& g=geometry();
        DeviceRows layout(order,columns);
        return 2*g.pad+frameRows()*g.frameStep+layout.rows*g.rowStep+
               (layout.groups-(frames.empty()?1:0))*g.gap;
    }
    int fitDpi(int baseDpi,int availableW,int availableH)const{
        int desired=style.fontDpi(baseDpi);
        if(!hasOverlay())return desired;
        // HudLayer limits both dimensions to 8192 physical pixels.
        int fitW=std::clamp(availableW,1,8192)*96/hudWidth();
        int fitH=std::clamp(availableH,1,8192)*96/hudHeight();
        return std::max(1,std::min({desired,fitW,fitH}));
    }

    // Store stable keys, not enumeration indexes. Unknown and repeated keys are ignored.
    std::string encode() const {
        std::string out="[Hardware]\r\nEnabled=";
        out+=enabled && !order.empty() ? "1" : "0";
        out+="\r\nColumns="+std::to_string(columns)+"\r\nOrder=";
        for(size_t i=0;i<order.size();++i){if(i)out+=",";out+=definitions[order[i]].key;}
        out+="\r\n\r\n[Frames]\r\nMetrics=";
        for(size_t i=0;i<frames.size();++i){if(i)out+=",";out+=frameDefs[frames[i]].key;}
        return out+"\r\n"+refresh.encode()+"\r\n[Capture]\r\nSource="+std::to_string(source)+
            "\r\nPeriodIndex="+std::to_string(period)+"\r\nExportOnEnd="+(exportOnEnd?"1":"0")+"\r\n"+style.encode()+
            "HudSpacing="+std::to_string(spacing)+"\r\nHudSingleRow="+(singleRow?"1":"0")+
            "\r\nHudVisible="+(hudVisible?"1":"0")+
            "\r\nHudKeepVisible="+(keepOverlay?"1":"0")+
            "\r\nHudOledShift="+(oledShift?"1":"0")+
            "\r\n\r\n[Interface]\r\nWindowSkin="+std::to_string(int(windowSkin))+"\r\n";
    }
    static SensorPrefs decode(std::string_view text) {
        SensorPrefs p;
        while(!text.empty()){
            size_t lineEnd=text.find('\n');
            auto row=text.substr(0,lineEnd);
            text.remove_prefix(lineEnd==text.npos?text.size():lineEnd+1);
            if(!row.empty()&&row.back()=='\r')row.remove_suffix(1);
            if(p.refresh.decodeLine(row)||p.style.decodeLine(row))continue;
            if(row=="ExportOnEnd=1")p.exportOnEnd=true;
            if(row=="ExportOnEnd=0")p.exportOnEnd=false;
            if(row=="HudSingleRow=1")p.singleRow=true;
            if(row=="HudSingleRow=0")p.singleRow=false;
            if(row=="HudVisible=1")p.hudVisible=true;
            if(row=="HudVisible=0")p.hudVisible=false;
            if(row=="HudKeepVisible=1")p.keepOverlay=true;
            if(row=="HudKeepVisible=0")p.keepOverlay=false;
            if(row=="HudOledShift=1")p.oledShift=true;
            if(row=="HudOledShift=0")p.oledShift=false;
            if(row.substr(0,11)=="WindowSkin=")decodeSkin(row.substr(11),p.windowSkin);
            if(row.substr(0,12)=="WindowGlass=")decodeSkin(row.substr(12),p.windowSkin,true);
            auto option=[&](std::string_view key,int maximum,int& dest){
                if(row.size()==key.size()+1&&row.substr(0,key.size())==key&&
                   row.back()>='0'&&row.back()<='0'+maximum)dest=row.back()-'0';
            };
            option("HudSpacing=",2,p.spacing);option("PeriodIndex=",2,p.period);option("Source=",2,p.source);
            if(row=="Enabled=1")p.enabled=true;
            if(row=="Enabled=0")p.enabled=false;
            if(row.substr(0,8)=="Metrics="){
                p.frames.clear();row.remove_prefix(8);
                while(!row.empty()){
                    size_t comma=row.find(',');
                    auto name=row.substr(0,comma);
                    row.remove_prefix(comma==row.npos?row.size():comma+1);
                    for(int i=0;i<FrameCount;++i)if(name==frameDefs[i].key&&!p.frameVisible(FrameId(i)))
                        p.frames.push_back(FrameId(i));
                }
                continue;
            }
            if(row.size()==9 && row.substr(0,8)=="Columns=" && row[8]>='2' && row[8]<='4')p.columns=row[8]-'0';
            if(row.substr(0,6)!="Order=")continue;
            p.order.clear();row.remove_prefix(6);
            while(!row.empty()){
                size_t comma=row.find(',');
                auto token=row.substr(0,comma);
                row.remove_prefix(comma==row.npos?row.size():comma+1);
                for(int i=0;i<SensorCount;++i)if(token==definitions[i].key && p.index(SensorId(i))<0)
                    p.order.push_back(SensorId(i));
            }
        }
        if(p.order.empty())p.enabled=false;
        return p;
    }
    static std::wstring file(){
        wchar_t path[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
        if(!n||n>=_countof(path))return {};
        std::wstring s(path,n);
        s.resize(s.find_last_of(L'\\')+1);
        return s+L"FrameLite.ini";
    }
    static SensorPrefs load(const std::wstring& path=file()){
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(h==INVALID_HANDLE_VALUE)return {};
        char buffer[4096];DWORD n=0;
        bool ok=ReadFile(h,buffer,sizeof(buffer),&n,nullptr)!=FALSE;
        CloseHandle(h);
        return ok && n<sizeof(buffer)?decode({buffer,n}):SensorPrefs{};
    }
    bool save(const std::wstring& path=file()) const {
        if(path.empty())return false;
        std::wstring temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        HANDLE h=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        auto content=encode();DWORD n=0;
        bool ok=WriteFile(h,content.data(),DWORD(content.size()),&n,nullptr)&&n==content.size()&&FlushFileBuffers(h);
        CloseHandle(h);
        if(ok&&MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temporary.c_str());
        return false;
    }
};
} // namespace fl
