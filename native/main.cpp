// FrameLite native Windows frontend. All frame sampling and UI state have one owner.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <cstdio>
#include <memory>
#include <utility>
#include <string>
#include <vector>
#include "startup_access.h"
#include "view.h"
#include "paint_buffer.h"
#include "rtss.h"
#include "sensor_worker.h"
#include "present.h"
#include "game_target.h"
#ifdef FRAMELITE_TEST
#include "display_checks.h"
#endif

namespace fl {
constexpr wchar_t windowClass[] = L"FrameLiteNative";
constexpr wchar_t hudClass[] = L"FrameLiteOverlay";
constexpr UINT_PTR tickId=1,displayId=2;
constexpr UINT WM_SAMPLE_READY=WM_APP+4;
constexpr UINT WM_PRESENT_HUD=WM_APP+18;
constexpr UINT WM_REFRESH_DATA=WM_APP+3;
static DWORD owner(HWND h){ DWORD id=0; if(h) GetWindowThreadProcessId(h,&id); return id; }

static Text imageName(DWORD pid) {
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!p) return L"进程";
    wchar_t path[2048];
    DWORD n=_countof(path);
    bool ok=QueryFullProcessImageNameW(p,0,path,&n)!=FALSE;
    CloseHandle(p);
    if(!ok)return L"进程";
    const auto* slash=wcsrchr(path,L'\\');
    return slash?slash+1:path;
}

struct Item { DWORD pid; Text name; };
static BOOL CALLBACK listWindow(HWND hwnd,LPARAM context) {
    DWORD pid=owner(hwnd);
    if(!pid || pid==GetCurrentProcessId() || !IsWindowVisible(hwnd) || !GetWindowTextLengthW(hwnd)) return TRUE;
    auto& items=*reinterpret_cast<std::vector<Item>*>(context);
    for(const auto& a:items) if(a.pid==pid) return TRUE;
    items.push_back({pid,imageName(pid)});
    return TRUE;
}

// A write is made only on explicit CSV export. CREATE_NEW protects previous captures.
static Text exportCsv(const std::vector<uint32_t>& rows) {
    if(rows.empty()) return L"暂无可导出的数据";
    wchar_t path[32768];
    auto len=GetModuleFileNameW(nullptr,path,_countof(path));
    if(!len || len>=_countof(path)) return L"无法定位程序路径";
    Text dir(path,len);
    dir.resize(dir.find_last_of(L'\\')+1);
    dir+=L"reports";
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return L"无法创建 reports 目录";
    SYSTEMTIME t{}; GetLocalTime(&t);
    Text file=dir+fmt(L"\\frames-%04d%02d%02d-%02d%02d%02d-%03d.csv",t.wYear,t.wMonth,t.wDay,
                       t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    auto output=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(output==INVALID_HANDLE_VALUE) return L"无法创建 CSV 文件";
    std::string buffer="\xEF\xBB\xBF" "Frame,ElapsedMs,FrameTimeMs\r\n";
    buffer.reserve(66000);
    auto flush=[&](){
        DWORD done=0;
        bool ok=WriteFile(output,buffer.data(),static_cast<DWORD>(buffer.size()),&done,nullptr) && done==buffer.size();
        buffer.clear();
        return ok;
    };
    bool ok=true;
    uint64_t sum=0;
    size_t i=0;
    for(uint32_t us:rows){
        char entry[96];
        sum+=us;
        int bytes=sprintf_s(entry,"%zu,%llu.%03llu,%u.%03u\r\n",++i,sum/1000,sum%1000,us/1000,us%1000);
        buffer.append(entry,static_cast<size_t>(bytes));
        if(buffer.size()>=65536 && !flush()){ok=false;break;}
    }
    ok=ok && flush();
    CloseHandle(output);
    return (ok?fmt(L"已导出 %zu 个帧间隔\n",rows.size()):Text(L"文件未完整写入\n"))+file;
}

class App {
    Model m;
    View panelView,hudView;
    PaintBuffer panelBuffer;
    bool trackingMouse=false;
    HWND mainWin=nullptr,hud=nullptr;
    HANDLE process=nullptr;
    Rtss rtss;
    Present pm;
    GameTarget detector;
    Discovery scan;
    FrameTarget current,pending;
    std::vector<Submission> submissions;
    bool following=false,denied=false,forcedStandalone=false;
    bool finishing=false;
    ULONGLONG probeAt=0,manualAt=0,exitedAt=0,checkWindow=0;
    bool manualHasFrames=false;
    SensorsWorker sensors;
    std::unique_ptr<Stats> stats,previous;
    ULONGLONG nextDraw=0, nextCheck=0;
    DWORD blocked=0;
    bool discontinuity=false,menuUp=false,ready=false;
    Text warning;
    int press=-1;
    int editorPress=-1;
    bool dragging=false;
    HWND rateInputs[2]{};
    HFONT rateFont=nullptr;
    bool writingRates=false;
    POINT hudPos{};
    SIZE hudSize{};

#ifdef FRAMELITE_TEST
    HWND probe=nullptr;
    ULONGLONG benchStart=0,benchEnd=0;
    int firstCount=0, firstOne=0, firstTenth=0, firstFps=0;
    unsigned panelPaints=0,hudPaints=0;
    bool sensorData=false;
    bool editorTest=false,strictTest=false,refreshUiTest=false;
    bool componentTest=false,checkedFrames=false;
    int tempReads=0,wattsReads=0;
    bool pawnTest=false;
    unsigned measured[SensorCount]{},pmVersionSeen=0;
    double lowest[SensorCount]{},highest[SensorCount]{};
    Origin sourcesSeen[SensorCount]{};
    HRESULT lastBus=S_OK,lastTable=S_OK;
    double minTemp=999,maxTemp=-999,minPower=9999,maxPower=0;
    void testComponentRead(){
        if(pawnTest){
            if(m.samples.pmVersion)pmVersionSeen=m.samples.pmVersion;
            lastBus=m.samples.busStatus;lastTable=m.samples.tableStatus;
            for(int j=0;j<SensorCount;++j){
                auto v=m.samples.data[j];
                if(!v.valid())continue;
                if(!measured[j]||lowest[j]>v.value)lowest[j]=v.value;
                if(!measured[j]||highest[j]<v.value)highest[j]=v.value;
                ++measured[j];sourcesSeen[j]=v.source;
            }
        }
        auto t=m.samples.data[CpuTemp],w=m.samples.data[CpuWatts];
        if(t.source==Origin::Pawn){
            ++tempReads;minTemp=std::min(minTemp,t.value);maxTemp=std::max(maxTemp,t.value);
        }
        if(w.source==Origin::Energy){
            ++wattsReads;minPower=std::min(minPower,w.value);maxPower=std::max(maxPower,w.value);
        }
    }
    void testFrameSelection(){
        using E=SensorEditor;
        action(Configure);
        editorAction(E::Clear);
        editorAction(E::Left+FpsNow);editorAction(E::Left+Fps01);
        editorAction(E::Left+Fps1);editorAction(E::Up);
        editorAction(E::Left+FrameMs);
        saveTestView(L"fps-settings.bmp",panelView,m,false);
        editorAction(E::Enable);
        checkedFrames=m.prefs.frames==std::vector<FrameId>{FpsNow,Fps1,Fps01,FrameMs}&&
                      m.prefs.enabled;
        saveTestView(L"fps-hud.bmp",hudView,m,true);
        saveTestView(L"fps-main.bmp",panelView,m,false);
    }
    int testStage=0;
    HWND secondProbe=nullptr;
    int switches=0;
    DWORD trialLog[6]{};
    ULONG lastTraceError=0;
    bool usedEtw=false;
    void report() {
        FILE* f=nullptr;
        wchar_t path[32768]{};
        DWORD chars=GetModuleFileNameW(nullptr,path,_countof(path));
        if(!chars||chars>=_countof(path))return;
        Text file(path,chars);
        file.resize(file.find_last_of(L'\\')+1);
        file+=strictTest?L"independent-result.txt":L"native-result.txt";
        if(!_wfopen_s(&f,file.c_str(),L"w") && f) {
            fprintf(f,"first=%d game=%d/%d/%d count=%d average=%.3f worst=%.3f latest=%d/%d/%d panel=%u hud=%u sensors=%d sensorData=%d\n",
                firstCount,firstFps,firstOne,firstTenth,m.r.count,m.r.average,m.r.worstMs,
                m.r.game.fps,m.r.game.one,m.r.game.tenth,panelPaints,hudPaints,int(m.prefs.enabled),int(sensorData));
            fprintf(f,"ETW=%d traceError=%lu targets=%d pidSequence=%lu,%lu,%lu fallback=%d\n",
                int(usedEtw),lastTraceError,switches,trialLog[0],trialLog[1],trialLog[2],int(m.fallback));
            if(componentTest)fprintf(f,"selectedOrderOK=%d PawnIO_n=%d minC=%.3f maxC=%.3f WindowsEnergy_n=%d minW=%.3f maxW=%.3f\n",
                int(checkedFrames),tempReads,minTemp,maxTemp,wattsReads,minPower,maxPower);
            if(pawnTest){
                fprintf(f,"PM version=0x%08x bus=0x%08lx table=0x%08lx\n",pmVersionSeen,lastBus,lastTable);
                for(int j=0;j<SensorCount;++j)
                    fprintf(f,"%s n=%u min=%.3f max=%.3f source=%d\n",definitions[j].key,measured[j],lowest[j],highest[j],int(sourcesSeen[j]));
            }
            fclose(f);
        }
    }
    HWND foreground() const {
        ULONGLONG elapsed=GetTickCount64()-benchStart;
        return secondProbe && elapsed>=5500 && elapsed<11200 ? secondProbe : probe;
    }
#else
    HWND foreground() const {return GetForegroundWindow();}
#endif
    void redraw(int index=-1) {
        if (index<0) InvalidateRect(mainWin,nullptr,FALSE);
        else {auto r=panelView.bounds(m.box(index));InvalidateRect(mainWin,&r,FALSE);}
    }
    void dirty(Box box){
        auto rc=panelView.bounds(box);
        InvalidateRect(mainWin,&rc,FALSE);
    }
    void dirtyRate(int i){
        if(i<0||i>=RefreshPanel::RateControls)return;
        auto b=RefreshPanel::box(i);
        dirty({b.x,b.y,b.w,b.h});
    }
    void dirtyEditor(int i){
        auto& e=m.editor;
        if(i<0)return;
        dirty(e.box(i));
        // Repaint the corresponding catalogue row or preview tile as well.
        auto k=e.keyAt(i);
        if(k<0)return;
        if(i>=SensorEditor::Right){
            for(int n=0;n<e.available();++n)if(e.key(n)==k)dirty(e.box(SensorEditor::Left+n));
        }else{
            for(int n=0;n<int(e.draft.frames.size());++n)
                if(e.keyAt(SensorEditor::Right+n)==k)dirty(e.box(SensorEditor::Right+n));
            for(int n=0;n<e.shown();++n)
                if(e.keyAt(SensorEditor::HardwareRight+n)==k)dirty(e.box(SensorEditor::HardwareRight+n));
        }
    }
    void editorHover(int i){
        auto& hover=m.editor.hover;
        if(i==hover)return;
        dirtyEditor(std::exchange(hover,i));
        dirtyEditor(i);
    }
    void rateHover(int i){
        auto& hover=m.rate.hover;
        if(i==hover)return;
        dirtyRate(std::exchange(hover,i));
        dirtyRate(i);
    }
    void dirtyOrder(int){
        dirty({352,136,524,327});dirty({223,637,401,48});dirty({24,218,310,400});
    }
    void fitPage(){
        // All three pages now share the same client rectangle.
        m.hover=m.focus=m.chart=-1;press=editorPress=-1;dragging=false;
    }
    void status(const Text& s){m.status=s;redraw();}
    bool refreshLayout(bool reconfigure=false){
        if(!m.refreshOutput(reconfigure))return false;
        // An arriving sample may move the item underneath a pending click.
        if(press>=MetricStart)press=-1;
        return true;
    }
    void sampleReady(){
        if(!sensors.read(m.samples))return;
#ifdef FRAMELITE_TEST
        if(componentTest)testComponentRead();
#endif
        const bool layoutChanged=refreshLayout();
        // Sensor changes repaint only their own region and reuse the most
        // recent frame snapshot, even if the FPS display is set to 60 seconds.
        if(!IsIconic(mainWin)&&!m.rate.open){
            if(m.editor.open){
                if(!m.editor.styling){dirty({24,218,310,400});dirty({352,137,524,325});}
            }else if(m.prefs.enabled){
                auto area=panelView.bounds(layoutChanged?Box{0,465,W,H-465}:Box{0,517,W,167});
                InvalidateRect(mainWin,&area,FALSE);
                if(m.limited&&!m.framesReady())dirty({24,138,852,322});
            }
        }
        if(layoutChanged){
            HWND fg=foreground();
            if(!finishing&&m.pid&&m.overlay&&m.output().hasOverlay()&&owner(fg)==m.pid)drawHud(fg);
            else if(IsWindowVisible(hud))ShowWindow(hud,SW_HIDE);
        }else if(m.prefs.enabled&&IsWindowVisible(hud))queueHud();
    }
    void syncSensors(){
#ifdef FRAMELITE_TEST
        if(refreshUiTest)return;
#endif
        // Preview only the current category and selected sensors. When idle and minimized
        // without a game there is no need to query sensors at all.
        bool visible=!IsIconic(mainWin);
        Mask mask=(m.editor.open&&visible)?(m.editor.preview()|(m.prefs.enabled?m.prefs.mask():0)):
            ((visible||m.pid)&&m.prefs.enabled ? m.prefs.mask() : 0);
        sensors.start(mask,m.prefs.refresh.hardwareMs,mainWin);
        if(!mask){m.samples={};refreshLayout();}
    }
    bool persist(const SensorPrefs& prefs){
#ifdef FRAMELITE_TEST
        bool saved=componentTest?SensorPrefs::decode(prefs.encode()).frames==prefs.frames:
            prefs.save(refreshUiTest?L"build\\refresh-test.ini":L"build\\test-prefs.ini");
#else
        bool saved=prefs.save();
#endif
        if(!saved){
            MessageBoxW(mainWin,L"无法保存程序目录下的 FrameLite.ini。请检查文件夹写入权限。",L"监控设置",MB_ICONWARNING);
            return false;
        }
        m.prefs=prefs;m.sensorPage=0;refreshLayout(true);
        return true;
    }
    void layoutSearch(){
        auto b=SensorEditor::field();
        auto font=CreateFontW(-panelView.s(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        SendMessageW(rateInputs[0],WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        MoveWindow(rateInputs[0],panelView.s(b.x+31),panelView.s(b.y+6),panelView.s(b.w-64),panelView.s(21),TRUE);
        if(rateFont)DeleteObject(rateFont);rateFont=font;
    }
    void closeEdits(){
        writingRates=true;
        for(auto& h:rateInputs){if(h)DestroyWindow(h);h=nullptr;}
        if(rateFont)DeleteObject(rateFont);
        rateFont=nullptr;writingRates=false;
        fitPage();SetFocus(mainWin);
    }
    // The chart is only visible on the overview. The item editor can
    // preview unselected metrics, but the styling page has its own sample.
    void readStats(bool chart){
        if(!stats)return;
        bool preview=m.editor.open&&!m.editor.styling;
        bool worst=preview||m.prefs.frameVisible(LongestMs);
        bool lows=preview||m.prefs.frameVisible(Fps1)||m.prefs.frameVisible(Fps01);
        const bool previousStale=m.r.stale;
        m.r=stats->read(m.pid!=0,ReadOptions{chart,worst,lows},m.native());
        if(m.limited&&(m.framesShown!=m.framesReady()||previousStale!=m.r.stale||
                      (!m.pid&&m.hideRecentMs)))refreshLayout();
    }
    void openEditor(bool hardware=false,int key=-1,bool selected=false,bool style=false){
        m.editor.begin(m.prefs);
        if(key>=0)m.editor.locate(key);
        else if(selected)m.editor.change(SensorEditor::SelectedTab);
        else if(hardware)m.editor.change(SensorEditor::CpuTab);
        fitPage();
        rateInputs[0]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,1,1,mainWin,reinterpret_cast<HMENU>(INT_PTR(312)),GetModuleHandleW(nullptr),nullptr);
        if(!rateInputs[0]){m.editor.open=false;status(L"无法创建搜索框。");return;}
        SendMessageW(rateInputs[0],EM_SETLIMITTEXT,80,0);
        SendMessageW(rateInputs[0],0x1501,TRUE,reinterpret_cast<LPARAM>(L"搜索指标"));
        layoutSearch();
        if(style){appearancePage(true);return;}
        readStats(false);syncSensors();redraw();
    }
    void layoutRateInputs(){
        auto font=CreateFontW(-panelView.s(15),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        for(int j=0;j<2;++j){
            auto b=RefreshPanel::field(j);
            auto h=rateInputs[j];
            SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
            MoveWindow(h,panelView.s(b.x+5),panelView.s(b.y+7),panelView.s(b.w-10),panelView.s(b.h-12),TRUE);
        }
        if(rateFont)DeleteObject(rateFont);
        rateFont=font;
    }
    void setRateTexts(){
        writingRates=true;
        SetWindowTextW(rateInputs[0],m.rate.frame.c_str());
        SetWindowTextW(rateInputs[1],m.rate.hardware.c_str());
        writingRates=false;
    }
    void focusRate(int row){
        m.rate.focus=-1;
        SetFocus(rateInputs[row]);
        SendMessageW(rateInputs[row],EM_SETSEL,0,-1);
    }
    void closeRates(){
        m.rate.open=false;closeEdits();redraw();
    }
    void openRates(){
        m.rate.begin(m.prefs.refresh,m.source,m.period);
        m.hover=m.focus=press=-1;
        fitPage();
        for(int j=0;j<2;++j){
            rateInputs[j]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_NUMBER|ES_CENTER|ES_AUTOHSCROLL,
                0,0,1,1,mainWin,reinterpret_cast<HMENU>(INT_PTR(310+j)),GetModuleHandleW(nullptr),nullptr);
            if(!rateInputs[j]){
                closeRates();status(L"无法创建刷新间隔输入框。");return;
            }
            SendMessageW(rateInputs[j],EM_SETLIMITTEXT,10,0);
        }
        layoutRateInputs();
        setRateTexts();focusRate(0);redraw();
    }
    void rateAction(int id){
        using R=RefreshPanel;
        auto& r=m.rate;
        if(!R::enabled(id,m.pid!=0))return;
        if(id==R::CancelRates){closeRates();update(true);return;}
        if(id==R::Stop){if(!finishing)stopManual();redraw();return;}
        if(id==R::Access){accessInfo();return;}
        if(id==R::PickSource){
            auto b=R::box(id);
            int next=choose({b.x,b.y,b.w,b.h},sources,3,r.source);
            if(next>=0&&!m.pid){r.source=next;redraw();}
            return;
        }
        if(id==R::ApplyRates){
            if(!r.valid()){focusRate(!r.value(0)?0:1);redraw();return;}
            if(m.pid&&m.source!=r.source)return;
            if(stats&&m.r.count&&r.period<m.period&&m.r.seconds>periods[r.period]&&
                !ask(L"缩短记录窗口会丢弃超出新范围的帧。如需保留，请先导出。继续更改吗？"))return;
            auto prefs=m.prefs;prefs.refresh=r.result();
            prefs.source=r.source;prefs.period=r.period;
            if(!persist(prefs))return;
            if(m.source!=r.source){resetSource();m.source=r.source;forcedStandalone=false;}
            if(stats&&m.period!=r.period)stats->setWindow(periods[r.period]);
            m.period=r.period;
            if(!m.pid)readStats(true);
            closeRates();nextDraw=0;KillTimer(mainWin,displayId);
            syncSensors();
            if(!m.pid)status(fmt(L"已应用设置    ·    帧率显示 %u ms    |    硬件采样 %u ms",
                                  m.prefs.refresh.display(),m.prefs.refresh.hardwareMs));
            update(true);return;
        }
        r.choose(id);setRateTexts();redraw();
    }
    bool rateKey(const MSG& key){
        if(m.editor.open&&key.message==WM_KEYDOWN&&key.hwnd==rateInputs[0]){
            if(key.wParam==VK_ESCAPE){
                editorAction(m.editor.query.empty()?SensorEditor::Cancel:SensorEditor::ClearSearch);return true;
            }
            if(key.wParam=='A'&&GetKeyState(VK_CONTROL)<0){SendMessageW(rateInputs[0],EM_SETSEL,0,-1);return true;}
            if(key.wParam==VK_TAB||key.wParam==VK_RETURN){
                SetFocus(mainWin);m.editor.focus=m.editor.available()?SensorEditor::Left:SensorEditor::AllTab;
                if(key.wParam==VK_RETURN&&m.editor.available())editorAction(m.editor.focus);
                redraw();return true;
            }
        }
        if(!m.rate.open||key.message!=WM_KEYDOWN||
           (key.hwnd!=mainWin&&key.hwnd!=rateInputs[0]&&key.hwnd!=rateInputs[1]))return false;
        using R=RefreshPanel;
        auto& r=m.rate;
        if(key.wParam==VK_ESCAPE){rateAction(R::CancelRates);return true;}
        if(key.wParam==VK_RETURN){rateAction(r.focus<0?int(R::ApplyRates):r.focus);return true;}
        if(key.wParam==VK_SPACE&&r.focus>=0){rateAction(r.focus);return true;}
        if(key.wParam=='A'&&GetKeyState(VK_CONTROL)<0&&key.hwnd!=mainWin){
            SendMessageW(key.hwnd,EM_SETSEL,0,-1);return true;
        }
        if(key.wParam!=VK_TAB)return false;
        constexpr int total=R::RateControls+2;
        int current=key.hwnd==rateInputs[0]?0:key.hwnd==rateInputs[1]?1:r.focus+2;
        int delta=GetKeyState(VK_SHIFT)<0?-1:1;
        int next=current;
        do{next=(next+total+delta)%total;}while(next>=2&&!R::enabled(next-2,m.pid!=0));
        if(next<2)focusRate(next);
        else {SetFocus(mainWin);r.focus=next-2;}
        redraw();return true;
    }
    void editorAction(int id){
        using E=SensorEditor;
        auto& e=m.editor;
        if(!e.enabled(id))return;
        if(id==E::Appearance||id==E::Items){appearancePage(id==E::Appearance);return;}
        if(id==E::ClearSearch){
            SetWindowTextW(rateInputs[0],L"");SetFocus(rateInputs[0]);return;
        }
        if(id==E::Help){
            MessageBoxW(mainWin,
                L"CPU 占用和物理内存使用 Windows 读数，GPU 数据主要使用 NVIDIA NVML。\n\n"
                L"9950X3D 上，PawnIO 提供 CPU 和 CCD 温度、当前及有效频率。CPU 封装功耗优先通过 Windows 能源计量读取。"
                L"Windows 回退频率带 ≈ 标记，表示活跃期间的平均估算值。\n\n"
                L"RTX 5090 核心电压、显存温度优先从 NVAPI 读取。DDR5 温度按 SPD Hub 顺序显示。部分项目依赖主板和固件支持。\n\n"
                L"需要其他来源时，打开 HWiNFO64 传感器模式，在设置中启用 Shared Memory Support（共享内存支持）。"
                L"免费版共享有 12 小时时限，超时后需手动重新启用。\n\n"
                L"内存条按可读的 DIMM 传感器编号排序，优先使用 SPD Hub 温度。横线代表当前无有效读数。"
                L"本工具不会安装驱动或改写传感器设置。",L"数据源帮助",MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(id==E::Enable||id==E::Cancel){
            if(id==E::Enable){
                if(e.draft.order.empty())e.draft.enabled=false;
                if(!persist(e.draft))return;
            }
            e.open=e.styling=false;panelView.dropHud();closeEdits();
            if(!m.pid)readStats(true);
            if(!m.pid&&id==E::Enable&&!m.needAccess)m.status=!m.prefs.hasOverlay()?L"未选择显示项目，悬浮窗已隐藏。":
                L"已保存显示选项。进入游戏后将按所选顺序显示。";
            syncSensors();update(true);redraw();return;
        }
        Mask previousMask=e.preview();
        e.change(id);
        if(id<=E::SelectedTab&&GetWindowTextLengthW(rateInputs[0])){
            writingRates=true;SetWindowTextW(rateInputs[0],L"");writingRates=false;
        }
        if(previousMask!=e.preview())syncSensors();
        redraw();
    }
    void appearancePage(bool on){
        auto& e=m.editor;
        e.styling=on;e.hover=e.focus=-1;
        e.appearance={};
        SetFocus(mainWin);
        ShowWindow(rateInputs[0],on?SW_HIDE:SW_SHOWNOACTIVATE);
        if(!on){panelView.dropHud();e.align();readStats(false);}
        syncSensors();redraw();
    }
    void styleAction(int id){
        using C=HudControls;
        auto& e=m.editor;auto& s=e.draft.style;
        if(id==C::Items){appearancePage(false);return;}
        if(id==C::Cancel||id==C::Apply){
            editorAction(id==C::Apply?SensorEditor::Enable:SensorEditor::Cancel);return;
        }
        if(id==C::Hardware){
            if(!e.draft.order.empty())e.draft.enabled=!e.draft.enabled;
            else{appearancePage(false);editorAction(SensorEditor::GpuTab);return;}
        }else if(id>=C::Digits&&id<=C::Plate){
            COLORREF& field=id==C::Digits?s.value:id==C::Labels?s.label:s.background;
            static COLORREF custom[16]={RGB(245,249,252),RGB(178,201,214),RGB(13,23,34),
                RGB(135,245,216),RGB(255,212,147),RGB(158,211,255),RGB(255,255,255)};
            CHOOSECOLORW cc{};cc.lStructSize=sizeof(cc);cc.hwndOwner=mainWin;
            cc.rgbResult=field;cc.lpCustColors=custom;
            cc.Flags=CC_FULLOPEN|CC_RGBINIT|CC_SOLIDCOLOR;
            if(ChooseColorW(&cc))field=cc.rgbResult;
        }else if(id>=C::Compact&&id<=C::Relaxed){
            e.draft.spacing=id-C::Compact;e.align();
        }else{
            C::choose(s,id);
            if(id==C::DefaultStyle){e.draft.spacing=1;e.align();}
        }
        dirty({0,60,W,H-60});
    }
    void styleDrag(int x,int y){
        auto& e=m.editor;auto& a=e.appearance;
        if(!a.changeAt(e.draft,x,y))return;
        dirty({22,120,516,321});
        if(a.pressed==HudControls::Size)dirty({560,251,305,85});
        else if(a.pressed==HudControls::Transparency)dirty({561,506,305,108});
        else dirty({24,452,510,168});
        dirty({24,642,595,42});
    }
    bool styleMessage(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        using C=HudControls;
        auto& e=m.editor;auto& a=e.appearance;
        int x=panelView.logical(GET_X_LPARAM(lp)),y=panelView.logical(GET_Y_LPARAM(lp));
        auto mark=[&](int id){if(id>=0)dirty(C::box(id));};
        auto setHot=[&](int i){
            if(a.hover==i)return;
            mark(std::exchange(a.hover,i));mark(i);
        };
        switch(msg){
        case WM_MOUSELEAVE:setHot(-1);return true;
        case WM_MOUSEMOVE:
            if(a.pressed==C::Drag||C::slider(a.pressed))styleDrag(x,y);
            else setHot(a.hit(e.draft,x,y));
            return true;
        case WM_LBUTTONDOWN:
            mark(std::exchange(a.focus,-1));a.pressed=a.hit(e.draft,x,y);
            if(a.pressed>=0){
                SetFocus(h);SetCapture(h);mark(a.pressed);
                if(a.pressed==C::Drag)a.beginDrag(e.draft,x,y);
                else if(C::slider(a.pressed))styleDrag(x,y);
            }
            return true;
        case WM_LBUTTONUP:{
            int id=a.pressed;
            if(C::slider(id)||id==C::Drag)styleDrag(x,y);
            a.pressed=-1;mark(id);
            if(GetCapture()==h)ReleaseCapture();
            if(id>=0&&!C::slider(id)&&id!=C::Drag&&id==a.hit(e.draft,x,y))styleAction(id);
            return true;
        }
        case WM_CAPTURECHANGED:mark(std::exchange(a.pressed,-1));return true;
        case WM_MOUSEWHEEL:case WM_KEYDOWN:{
            int id=a.focus,delta=0;
            if(msg==WM_MOUSEWHEEL){
                POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&pt);
                id=a.hit(e.draft,panelView.logical(pt.x),panelView.logical(pt.y));
                delta=GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;
            }else if(wp==VK_ESCAPE)styleAction(C::Cancel);
            else if(wp==VK_TAB){
                mark(a.focus);a.focus=(a.focus+C::Drag+(GetKeyState(VK_SHIFT)<0?-1:1))%C::Drag;mark(a.focus);
            }else if(wp==VK_RETURN||wp==VK_SPACE){if(id>=0&&!C::slider(id))styleAction(id);}
            else if(wp==VK_LEFT||wp==VK_DOWN)delta=-1;
            else if(wp==VK_RIGHT||wp==VK_UP)delta=1;
            if(delta&&C::slider(id)){
                auto& v=C::param(e.draft.style,id);
                v=std::clamp(v+delta*(msg==WM_MOUSEWHEEL&&C::high(id)==1000?10:1),C::low(id),C::high(id));
                dirty({0,60,W,H-60});
            }
            return true;
        }
        }
        return false;
    }
    void pageSensors(int delta){
        int pages=m.hwPages();
        if(pages>1){m.sensorPage=(m.sensorPage+delta+pages)%pages;m.hover=-1;dirty({0,465,W,235});}
    }
    void select(DWORD pid){
        m.selected=pid;
        m.target=imageName(pid)+fmt(L"   ·   %lu",pid);
    }
    void timer(UINT ms) { SetTimer(mainWin,tickId,ms,nullptr); }
    void dropTrial(){
        pending.begin(0);probeAt=0;
        if(!m.pid)m.trackingDisplay=false;
        pm.request(m.native()?m.pid:0,0,m.trackingDisplay);
        if(!m.pid)timer(250);
    }
    void resetSource(){
        detector.reset();scan={};pending.begin(0);current.begin(0);
        pm.stop();rtss.close();probeAt=manualAt=exitedAt=checkWindow=0;
        m.trackingDisplay=false;m.fallback=false;denied=false;m.needAccess=false;blocked=0;m.frameLost=false;
        if(!m.pid)timer(250);
    }
    void start(DWORD pid,bool autoStart){
        if(!pid||pid==GetCurrentProcessId()){status(L"请在左上角选择要监控的游戏进程。");return;}
        HANDLE candidate=OpenProcess(SYNCHRONIZE,FALSE,pid);
        if(!candidate && GetLastError()==ERROR_INVALID_PARAMETER){
            m.selected=0;dropTrial();status(L"所选进程已退出，请重新选择。");return;
        }
        if(process)CloseHandle(process);
        process=candidate;
#ifdef FRAMELITE_TEST
        if(switches<6)trialLog[switches++]=pid;
#endif
        if(stats&&stats->hasFrames()){previous=std::move(stats);m.previousName=m.name;}
        m.started=GetTickCount64();m.duration=0;
        following=autoStart;m.desktop=false;exitedAt=0;rtss.resetAuto();
        stats=std::make_unique<Stats>(periods[m.period]);
        if(m.native()){
            if(autoStart&&pending.pid==pid){
                current=std::move(pending);
                for(uint32_t us:current.seed)stats->add(us);
                current.seed.clear();
            }else{
                current.begin(pid);m.trackingDisplay=false;
            }
            pending.begin(0);probeAt=manualAt=0;manualHasFrames=autoStart;
            pm.request(pid,0,m.trackingDisplay);
        }else if(m.rtssSource())rtss.begin(autoStart);
        blocked=0;nextDraw=nextCheck=0;discontinuity=false;warning.clear();
        select(pid);m.pid=pid;m.name=imageName(pid);
        m.r={};m.frameLost=false;refreshLayout();m.status=L"等待游戏提交新帧…";
        syncSensors();
        timer(100);
        redraw();
        PostMessageW(mainWin,WM_REFRESH_DATA,0,0);
    }
    void end(const Text& reason,bool manual=false){
        if(!m.pid)return;
        finishing=false;
        if(manual)blocked=m.pid;
        else m.selected=0;
        ShowWindow(hud,SW_HIDE);
        KillTimer(mainWin,displayId);
        m.pid=0;rtss.close();pm.stop();syncSensors();
        current.begin(0);pending.begin(0);probeAt=manualAt=exitedAt=0;m.trackingDisplay=false;
        following=false;scan={};detector.reset();
        if(process){CloseHandle(process);process=nullptr;}
        m.duration=unsigned((GetTickCount64()-m.started)/1000);
        readStats(true);
        timer(250);
        status(reason);
#ifdef FRAMELITE_TEST
        benchEnd=GetTickCount64()+1800;
#endif
    }
    void receiveFrame(const Submission& event,uint64_t freq,uint64_t generation){
        current.accept(event,freq,generation,[&](uint32_t us){
            if(discontinuity){stats->clear();discontinuity=false;nextDraw=0;}
            stats->add(us);manualHasFrames=true;
        },[&]{discontinuity=true;});
    }
    void stopManual(){
        if(m.native()&&pm.finish(m.pid,qpcNow())){
            finishing=true;
            ShowWindow(hud,SW_HIDE);
            status(L"正在接收停止前的最后一批帧…");
            return;
        }
        end(L"已停止，保留本次数据。点击「开始监控」可重新采集。",true);
    }
    // The compositor owns a premultiplied surface. Coalesce frame and
    // sensor notifications without adding a second polling timer.
    bool hudQueued=false;
    bool submitHud(){
        if(!hudView.presentHud(hud,m,hudPos))return false;
#ifdef FRAMELITE_TEST
        ++hudPaints;
#endif
        return true;
    }
    void queueHud(){
        if(!hudQueued)hudQueued=PostMessageW(hud,WM_PRESENT_HUD,0,0)!=FALSE;
    }
    void drawHud(HWND game){
        const auto& shown=m.output();
        if(!IsWindow(game)||!shown.hasOverlay())return;
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        auto monitor=MonitorFromWindow(game,MONITOR_DEFAULTTONEAREST);
        if(!GetMonitorInfoW(monitor,&mi))return;
        UINT dpi=GetDpiForWindow(hud);
        if(MonitorFromWindow(hud,MONITOR_DEFAULTTONEAREST)!=monitor)dpi=GetDpiForWindow(game);
        if(!dpi)dpi=96;
        auto& st=shown.style;
        int designW=shown.hudWidth(),designH=shown.hudHeight();
        int inset=MulDiv(st.inset,int(dpi),96);
        int maxDpi=std::min(int(mi.rcMonitor.right-mi.rcMonitor.left-2*inset)*96/designW,
                            int(mi.rcMonitor.bottom-mi.rcMonitor.top-2*inset)*96/designH);
        hudView.dpi(std::max(1,std::min(st.fontDpi(int(dpi)),maxDpi)));
        int width=hudView.s(designW),height=hudView.s(designH);
        auto pos=st.place(mi.rcMonitor,width,height,int(dpi));
        if(!IsWindowVisible(hud)||hudPos.x!=pos.x||hudPos.y!=pos.y||hudSize.cx!=width||hudSize.cy!=height){
            hudPos=pos;hudSize={width,height};
            if(submitHud()){
                SetWindowPos(hud,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOSIZE|SWP_NOMOVE);
            }else{
                ShowWindow(hud,SW_HIDE);status(L"无法显示游戏内浮窗。请检查系统桌面合成状态。");
            }
        }else queueHud();
    }
    void update(bool force=false){
        if(!m.pid||finishing)return;
        HWND fg=foreground();
        bool inGame=owner(fg)==m.pid;
        m.desktop=!inGame;
        bool overlay=m.overlay && inGame && m.prefs.hasOverlay();
        bool wasVisible=IsWindowVisible(hud)!=FALSE;
        if(!overlay && wasVisible)ShowWindow(hud,SW_HIDE);
        bool visible=!IsIconic(mainWin);
        if(!visible && !overlay)return;
        ULONGLONG now=GetTickCount64();
        if(!force&&now<nextDraw&&!(overlay&&!wasVisible&&m.output().hasOverlay()))return;
        // A borderless game on the same screen often covers the entire dashboard.
        // Leave it live on a second screen, but skip its chart and table when covered.
        if(visible && inGame && !force) {
            RECT gameRect{},panelRect{};
            if(GetWindowRect(fg,&gameRect) && GetWindowRect(mainWin,&panelRect) &&
               gameRect.left<=panelRect.left && gameRect.right>=panelRect.right &&
               gameRect.top<=panelRect.top && gameRect.bottom>=panelRect.bottom)
                visible=false;
            if(!visible && !overlay){nextDraw=now+500;return;}
        }
        // The compact HUD needs only the current second when the panel is minimized.
        m.duration=unsigned((now-m.started)/1000);
        bool hadVisibleFrames=!m.output().frames.empty();
        const bool previouslyShowing=m.framesShown;
        readStats(visible&&m.tab()==Home);
        unsigned interval=m.framesReady()?m.prefs.refresh.display():m.sensorsOnly()?1000u:250u;
        nextDraw=nextRefresh(force?0:nextDraw,now,interval);
        // Keep the 100 ms capture pump independent. Custom, non-integral
        // display periods can have a deadline between two capture ticks.
        if(m.prefs.refresh.displayMs && m.framesReady()){
            SetTimer(mainWin,displayId,static_cast<UINT>(nextDraw-now),nullptr);
        }else KillTimer(mainWin,displayId);
        Text before;
        if(m.limited&&!m.framesReady())before=m.status;
        if(!m.framesReady())m.status=m.sensorsOnly()?L"此来源当前无法读取帧率。停止监控后可重新授权。":
            warning.empty()?L"正在接收帧数据，稍后将显示读数。":warning;
        if(overlay&&m.output().hasOverlay()){
            // Hardware-only readings are already pushed by the sensor worker.
            // Do not redraw an unchanged overlay on every frame-source retry.
            if(force||!wasVisible||hadVisibleFrames||!m.output().frames.empty())drawHud(fg);
        }else if(wasVisible)ShowWindow(hud,SW_HIDE);
        if(visible&&!m.rate.open){
            if(m.editor.open){if(!m.editor.styling){dirty({24,218,310,399});dirty(previewBox);}}
            else if(!m.limited||m.framesReady()||previouslyShowing||force||before!=m.status)dirty({0,60,W,401});
            else dirty({0,60,W,78});
        }
#ifdef FRAMELITE_TEST
        if(m.samples.any())sensorData=true;
        if(!firstCount && m.r.count && overlay){
            firstCount=m.r.count;firstOne=m.r.game.one;firstTenth=m.r.game.tenth;firstFps=m.r.game.fps;
        }
#endif
    }
    void probeWindow(ULONGLONG now){
        if(now<checkWindow)return;
        checkWindow=now+225;
        HWND h=foreground();
        DWORD id=owner(h);
        bool eligible=m.automatic && (!m.pid||following) && !menuUp && !m.editor.open && !m.rate.open &&
            id && id!=m.pid && id!=blocked && detector.eligible(id,h);
        if(!eligible)id=0;
        if(pending.pid && pending.pid!=id){
            dropTrial();
            if(!m.pid)status(L"等待前台游戏。");
        }
        if(!id){scan.ready(0,nullptr,now);return;}
        if(!scan.ready(id,h,now)||pending.pid||denied)return;
        pending.begin(id);probeAt=0;
        pm.request(m.pid,id,m.trackingDisplay);
        timer(100);
        if(!m.pid)status(L"正在确认前台程序是否持续出帧…");
    }
    void onTraceError(ULONG code){
#ifdef FRAMELITE_TEST
        lastTraceError=code;
        if(strictTest)benchEnd=GetTickCount64()+100;
#endif
        bool access=code==ERROR_ACCESS_DENIED||code==ERROR_PRIVILEGE_NOT_HELD;
        m.needAccess=access;
        m.frameLost=true;
        Text reason=access?(m.limited?L"当前不能使用内置采集。可手动选游戏显示硬件，或以管理员身份重启。":
                                      L"系统拒绝了内置采集，请检查系统策略或选择其他来源。"):
            fmt(L"内置采集失败，Windows 错误 %lu。可在数据源菜单重新选择。",code);
        pm.stop();current.begin(0);pending.begin(0);probeAt=0;m.trackingDisplay=false;
        denied=true;scan={};
        if(!m.source){
            m.fallback=true;
            if(m.pid){
                discontinuity=true;rtss.begin(false);nextDraw=0;
            }else timer(250);
            status(access?L"正在尝试已运行的 RTSS。也可手动选择游戏，仅显示可用的硬件数据。":
                fmt(L"内置采集错误 %lu，已切至 RTSS 兼容模式。",code));
        }else if(m.sensorsOnly()){
            nextDraw=0;timer(250);status(reason);
        }else if(m.pid)end(reason);
        else {timer(250);status(reason);}
    }
    void pollEmbedded(ULONGLONG now){
        probeWindow(now);
        if(!m.pid&&!pending.pid)return;
        uint64_t freq=0,gen=0;
        if(ULONG code=pm.poll(submissions,freq,gen)){onTraceError(code);return;}
        if(!freq)return;
#ifdef FRAMELITE_TEST
        if(!submissions.empty())usedEtw=true;
#endif
        if(pending.pid&&!probeAt)probeAt=now;
        if(m.pid&&!manualAt)manualAt=now;
        for(const auto& event:submissions){
            if(m.pid && event.pid==m.pid){
                receiveFrame(event,freq,gen);
            }else if(pending.pid && event.pid==pending.pid)pending.preview(event,freq,gen);
        }
        if(pending.pid && pending.confirmed()){
            HWND fg=foreground();
            if(m.automatic && !m.editor.open && !m.rate.open && !menuUp && owner(fg)==pending.pid &&
               detector.eligible(pending.pid,fg))start(pending.pid,true);
            else dropTrial();
            return;
        }
        // DXGI/D3D9 need only Present events. Some other runtimes require
        // DxgKrnl/display correlation; pay that cost only on a silent trial.
        bool trialTimedOut=pending.pid && probeAt && now-probeAt>=3000;
        bool manualSilent=m.pid && !following && !manualHasFrames && manualAt && now-manualAt>=3000;
        // Never restart a healthy game just because a different window is quiet.
        if(((trialTimedOut&&!m.pid)||manualSilent)&&!m.trackingDisplay){
            m.trackingDisplay=true;probeAt=manualAt=0;
            pm.request(m.pid,pending.pid,true);
            if(!m.pid)status(L"正在尝试扩展图形事件采集…");
        }else if(trialTimedOut){
            scan.reject(pending.pid,now);
            dropTrial();
            if(!m.pid)status(L"未确认游戏出帧，已暂停跟踪。可在左上角手动选择游戏进程。");
        }
    }
    void tick() {
        ULONGLONG now=GetTickCount64();
#ifdef FRAMELITE_TEST
        if((benchEnd && now>=benchEnd)||now-benchStart>35000){PostMessageW(mainWin,WM_CLOSE,0,0);return;}
        if(!editorTest&&now-benchStart>2400 && !IsIconic(mainWin))ShowWindow(mainWin,SW_SHOWMINNOACTIVE);
#endif
#ifdef FRAMELITE_TEST
        if(componentTest&&m.pid&&m.r.count>0){
            if(!testStage&&now-benchStart>=7000){
                testStage=1;testFrameSelection();openEditor(true);
            }else if(testStage==1&&now-benchStart>=11800){
                testStage=2;saveTestView(L"fps-cpu.bmp",panelView,m,false);
                if(pawnTest){m.editor.scrollList(10);syncSensors();redraw();}else editorAction(SensorEditor::Cancel);
            }else if(pawnTest&&testStage==2&&now-benchStart>=14400){
                testStage=3;saveTestView(L"pawn-clocks.bmp",panelView,m,false);
                m.editor.scrollList(21);syncSensors();redraw();
            }else if(pawnTest&&testStage==3&&now-benchStart>=17100){
                testStage=4;saveTestView(L"pawn-effective.bmp",panelView,m,false);
                editorAction(SensorEditor::RamTab);
            }else if(pawnTest&&testStage==4&&now-benchStart>=21300){
                testStage=5;saveTestView(L"pawn-ram.bmp",panelView,m,false);
                editorAction(SensorEditor::GpuTab);
            }else if(pawnTest&&testStage==5&&now-benchStart>=24900){
                testStage=6;saveTestView(L"pawn-gpu.bmp",panelView,m,false);
                editorAction(SensorEditor::Cancel);
            }
        }
#endif
        if(finishing){
            uint64_t freq=0,gen=0;bool lost=false;
            if(pm.takeFinal(submissions,freq,gen,lost)){
                for(const auto& event:submissions)receiveFrame(event,freq,gen);
                end(lost?L"已停止。跟踪期间系统报告丢失事件，结果仅供参考。":L"已停止，保留本次数据。",true);
            }
            return;
        }
        if(m.native())pollEmbedded(now);
        if(!m.native()){
            if(m.automatic && (!m.pid||following) && !menuUp && !m.editor.open && !m.rate.open && now>=checkWindow){
                checkWindow=now+225;
                HWND h=foreground();DWORD pid=owner(h);
                if(!pid||pid==m.pid||pid==GetCurrentProcessId()||pid==blocked){
                    rtss.resetAuto();scan.ready(0,nullptr,now);
                }else if(m.rtssSource()&&rtss.isGame(pid,h)){
                    start(pid,true);
                }else if(m.limited&&m.needAccess&&m.prefs.hasHardware()&&detector.engineWindow(pid,h)){
                    if(scan.ready(pid,h,now))start(pid,true);
                }else scan.ready(0,nullptr,now);
            }
            if(m.pid&&m.rtssSource()){
                warning=rtss.poll(m.pid,[this](uint32_t us){
                    if(discontinuity){stats->clear();discontinuity=false;nextDraw=0;}
                    stats->add(us);
                },[this]{discontinuity=true;});
                bool lost=!warning.empty()||discontinuity;
                if(m.frameLost!=lost){m.frameLost=lost;nextDraw=0;}
                if(m.limited&&m.fallback&&!warning.empty())warning=L"暂未收到 RTSS 帧数据，当前仅显示可用的硬件读数。";
            }
        }
        if(!m.pid)return;
        if(now>=nextCheck){
            nextCheck=now+1000;
            if(!process)process=OpenProcess(SYNCHRONIZE,FALSE,m.pid);
            if(process?WaitForSingleObject(process,0)==WAIT_OBJECT_0:GetLastError()==ERROR_INVALID_PARAMETER){
                // Let the last ETW buffer arrive before freezing the final result.
                if(!m.native()||exitedAt){end(L"进程已退出，已保留最后一次统计。");return;}
                exitedAt=now;nextCheck=now+1250;
            }
        }
        update();
    }
    void elevated(){
        if(m.pid||!m.limited)return;
#ifndef FRAMELITE_TEST
        DWORD error=startup::request(mainWin,forcedStandalone);
        if(!error){PostMessageW(mainWin,WM_CLOSE,0,0);return;}
        m.accessError=error;
        status(error==ERROR_CANCELLED?L"已取消授权，继续以普通权限运行。":
               fmt(L"未能获得管理员权限（Windows 错误 %lu），保持普通权限。",error));
#endif
    }
    int choose(Box b,const wchar_t* const* options,int count,int active=-1){
        HMENU popup=CreatePopupMenu();if(!popup)return -1;
        for(int i=0;i<count;++i)
            AppendMenuW(popup,MF_STRING|(i==active?MF_CHECKED:0),UINT_PTR(i+1),options[i]);
        auto a=panelView.bounds(b);
        POINT pt{a.left,a.bottom};ClientToScreen(mainWin,&pt);
        menuUp=true;
        int index=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,mainWin,nullptr)-1;
        menuUp=false;DestroyMenu(popup);
        return index;
    }
    bool ask(const wchar_t* body){
        menuUp=true;
        auto result=MessageBoxW(mainWin,body,L"FrameLite",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
        menuUp=false;
        return result==IDYES;
    }
    void accessInfo(){
        if(!m.limited){
            MessageBoxW(mainWin,L"当前已使用管理员权限。\n\n已启用全部勾选项，实际读数仍取决于硬件、驱动及系统策略。",
                        L"采集权限",MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(m.pid){
            MessageBoxW(mainWin,L"当前使用普通权限。停止监控并保存所需的记录后，可以重新申请管理员权限。",
                        L"采集权限",MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(m.rate.open&&m.rate.changed(m.prefs.refresh,m.source,m.period)){
            MessageBoxW(mainWin,L"请先应用或取消未保存的设置，再申请管理员权限。",L"采集权限",MB_OK|MB_ICONINFORMATION);
            return;
        }
        if((m.r.count||previous)&&!ask(L"重启会清除未导出的记录。是否继续申请管理员权限？"))return;
        elevated();
    }
    void menuTarget(){
        std::vector<Item> items;
        EnumWindows(listWindow,reinterpret_cast<LPARAM>(&items));
        std::sort(items.begin(),items.end(),[](const auto& a,const auto& b){return _wcsicmp(a.name.c_str(),b.name.c_str())<0;});
        std::vector<Text> labels{L"自动识别前台游戏"};
        int active=m.automatic?0:-1;
        for(auto& t:items){
            labels.push_back(t.name+fmt(L"    ·    %lu",t.pid));
            if(!m.automatic&&t.pid==m.selected)active=int(labels.size())-1;
        }
        std::vector<const wchar_t*> names;for(auto& s:labels)names.push_back(s.c_str());
        int i=choose(buttons[Target],names.data(),int(names.size()),active);
        if(i<0)return;
        if(!i){
            if(!m.automatic)action(Auto);
            return;
        }
        auto pid=items[i-1].pid;
        if(m.pid&&pid!=m.pid){
            if(!ask(L"切换游戏并开始新一段统计吗？上一段将保留在「导出 CSV」中，直到再次切换或退出。"))return;
            if(m.pid)end(L"已结束上一段记录。",true);
        }
        m.automatic=false;following=false;
        select(pid);dropTrial();
        if(!m.pid)start(pid,false);
        redraw();
    }
    void exportSelection(){
        bool last=false;
        if(previous){
            Text a=L"当前记录    "+m.name,b=L"上一段    "+m.previousName;
            const wchar_t* labels[]={a.c_str(),b.c_str()};
            int i=m.r.count?choose(buttons[Export],labels,2):1;
            if(i<0)return;
            last=i==1;
        }
        auto* selected=last?previous.get():stats.get();
        if(!selected)return;
        auto msg=exportCsv(selected->frames());
        MessageBoxW(mainWin,msg.c_str(),L"FrameLite  ·  导出 CSV",MB_OK);
    }
    void action(int i){
        if(i<0||!m.enabled(i)||menuUp||finishing)return;
        if(i>=SensorStart){
            int idx=i-SensorStart;
            Model::DeviceRow rows[5]{};m.deviceRows(rows);
            if(idx>=20||idx%4>=rows[idx/4].count)return;
            auto id=rows[idx/4].ids[idx%4];
            openEditor(false,FrameCount+int(id));return;
        }
        if(i>=MetricStart){
            if(i-MetricStart<int(m.output().frames.size()))openEditor(false,int(m.output().frames[i-MetricStart]));
            return;
        }
        switch(i){
        case Home:return;
        case Configure:openEditor();return;
        case EditItems:openEditor(false,-1,!m.prefs.frames.empty()||!m.prefs.order.empty());return;
        case EditStyle:openEditor(false,-1,false,true);return;
        case Refresh:case Source:openRates();return;
        case Access:accessInfo();return;
        case PrevHw:case NextHw:pageSensors(i==PrevHw?-1:1);return;
        case Auto:
            m.automatic=!m.automatic;blocked=0;rtss.resetAuto();scan={};
            if(m.pid)following=m.automatic;
            if(!m.automatic)dropTrial();
            if(!m.pid&&!m.needAccess)status(m.automatic?L"如需指定游戏，请点击「手动选择游戏」。":L"请在左上角选择要监控的游戏进程。");
            break;
        case Target:menuTarget();return;
        case Toggle:
            if(m.pid)stopManual();
            else if(!m.selected)menuTarget();
            else start(m.selected,m.automatic);
            return;
        case Reset:
            if(!ask(L"清零当前帧率记录并继续采集吗？清零后无法导出本段数据。")||!m.pid)return;
            stats->clear();discontinuity=false;m.started=GetTickCount64();m.duration=0;
            if(m.native())current.begin(m.pid);else if(m.rtssSource())rtss.begin(false);
            break;
        case Overlay:m.overlay=!m.overlay;break;
        case Sensors:{
            if(m.prefs.order.empty()){openEditor(true);return;}
            auto prefs=m.prefs;prefs.enabled=!prefs.enabled;
            if(!persist(prefs))return;
            syncSensors();break;
        }
        case Export:exportSelection();return;
        default:return;
        }
        update(true);redraw();
    }
    void navigate(int id){
        if(id==m.tab())return;
        if(id==Overlay){action(Overlay);return;}
        bool edit=m.editor.open;
        if(edit||m.rate.open){
            bool changed=edit?m.editor.changed(m.prefs):m.rate.changed(m.prefs.refresh,m.source,m.period);
            int answer=changed?MessageBoxW(mainWin,L"切换页面前要应用修改吗？\n\n是：应用并切换\n否：放弃修改\n取消：继续编辑",
                L"FrameLite",MB_YESNOCANCEL|MB_ICONQUESTION):IDNO;
            if(answer==IDCANCEL)return;
            if(edit)editorAction(answer==IDYES?SensorEditor::Enable:SensorEditor::Cancel);
            else rateAction(answer==IDYES?RefreshPanel::ApplyRates:RefreshPanel::CancelRates);
            if(m.editor.open||m.rate.open)return;
        }
        if(id!=Home)action(id);
    }
    void hover(int i){
        if(m.hover==i)return;
        int old=m.hover;m.hover=i;
        if(old>=0)redraw(old);
        if(i>=0)redraw(i);
    }
    int headHit(int x,int y)const{
        for(int i=Home;i<=Overlay;++i)if(buttons[i].contains(x,y))return i;
        return -1;
    }
    int mainHit(LPARAM lp)const{return m.hit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));}
    void chartHover(int j){
        if(m.chart==j)return;
        m.chart=j;dirty({45,300,812,146});
    }
    HCURSOR cursorFor(POINT pt)const{
        int x=panelView.logical(pt.x),y=panelView.logical(pt.y);
        if(headHit(x,y)>=0)return LoadCursorW(nullptr,IDC_HAND);
        if(m.rate.open){
            if(RefreshPanel::enabled(RefreshPanel::hit(x,y),m.pid!=0))return LoadCursorW(nullptr,IDC_HAND);
        }else if(m.editor.open){
            if(m.editor.styling){
                auto& a=m.editor.appearance;
                int item=a.hit(m.editor.draft,x,y);
                if(item==HudControls::Drag||a.pressed==HudControls::Drag)return LoadCursorW(nullptr,IDC_SIZEALL);
                return LoadCursorW(nullptr,item>=0?IDC_HAND:IDC_ARROW);
            }
            int id=m.editor.hit(x,y);
            if(dragging||id>=SensorEditor::Right)return LoadCursorW(nullptr,IDC_SIZEALL);
            if(id>=0)return LoadCursorW(nullptr,IDC_HAND);
        }else if(m.hit(x,y)>=0)return LoadCursorW(nullptr,IDC_HAND);
        return LoadCursorW(nullptr,IDC_ARROW);
    }
    LRESULT handle(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        const bool isHud=h!=mainWin;
#ifdef FRAMELITE_TEST
        if(refreshUiTest&&!isHud&&msg==WM_APP+17){
            if(wp==0){UpdateWindow(h);return panelPaints;}
            if(wp==1)return panelBuffer.copies;
            if(wp==2)return panelBuffer.full;
            if(wp==3)return panelBuffer.differences(panelView,m,rateInputs);
            if(wp==6){
                // Use the same cloaked HUD, but move it to the opposite corner
                // and force another alpha upload without moving the real cursor.
                BOOL hidden=FALSE;
                if(!hud||!IsWindowVisible(hud)||FAILED(DwmGetWindowAttribute(hud,14,&hidden,sizeof(hidden)))||!(hidden&1))return 0;
                auto saved=m.prefs.style;
                auto& s=m.prefs.style;
                s.x=0;s.y=1000;s.inset=12;s.size=17;s.transparency=100;
                unsigned before=hudPaints;
                drawHud(h);
                MONITORINFO mi{};mi.cbSize=sizeof(mi);
                GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi);
                RECT rect{};GetWindowRect(hud,&rect);
                int dpi=GetDpiForWindow(hud),pad=MulDiv(s.inset,dpi,96);
                bool placed=rect.left==mi.rcMonitor.left+pad&&rect.bottom==mi.rcMonitor.bottom-pad&&
                    rect.right-rect.left==MulDiv(m.prefs.hudWidth(),s.fontDpi(dpi),96)&&
                    rect.bottom-rect.top==MulDiv(m.prefs.hudHeight(),s.fontDpi(dpi),96);
                s.transparency=0;
                drawHud(h);
                MSG repaint{};
                if(PeekMessageW(&repaint,hud,WM_PRESENT_HUD,WM_PRESENT_HUD,PM_REMOVE))DispatchMessageW(&repaint);
                m.prefs.style=saved;
                ShowWindow(hud,SW_HIDE);
                return placed&&hudPaints==before+2&&hudQueued==false;
            }
            if(wp==4||wp==5){
                // Only the fully cloaked, non-sampling test pair can request this scene.
                if(!hud||m.pid||m.tab()!=Home)return 0;
                BOOL hidden=FALSE;
                if(FAILED(DwmGetWindowAttribute(hud,14,&hidden,sizeof(hidden)))||!(hidden&1))return 0;
                Stats sample;
                for(int j=0;j<2900;++j)sample.add(j==2200?28900:4000+(j%16)*25);
                m.r=sample.read(false);
                m.prefs.frames={FpsNow,Fps1,Fps01};m.prefs.enabled=wp==4;m.prefs.spacing=1;
                m.prefs.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts};
                m.prefs.columns=3;
                drawHud(h);UpdateWindow(hud);
                redraw();UpdateWindow(h);
                auto style=GetWindowLongPtrW(hud,GWL_EXSTYLE);
                constexpr auto required=WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_LAYERED;
                if((style&required)!=required||SendMessageW(hud,WM_NCHITTEST,0,0)!=HTTRANSPARENT||
                    SendMessageW(hud,WM_MOUSEACTIVATE,0,0)!=MA_NOACTIVATE||!hudPaints)return 0;
                RECT client{};GetClientRect(hud,&client);
                return MAKELONG(client.right,client.bottom);
            }
        }
#endif
        if(isHud&&msg==WM_PRESENT_HUD){
            hudQueued=false;
            if(IsWindowVisible(hud)&&(!m.overlay||!m.output().hasOverlay()||!submitHud()))ShowWindow(hud,SW_HIDE);
            return 0;
        }
        if(isHud&&msg==WM_PAINT){ValidateRect(h,nullptr);return 0;}
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_PAINT||msg==WM_PRINTCLIENT||msg==WM_PRINT){
            PAINTSTRUCT ps{};
            HDC dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(wp);
            if(dc){
                auto& view=isHud?hudView:panelView;
                if(msg==WM_PAINT)
                    panelBuffer.present(h,dc,ps.rcPaint,view,m,false);
                else view.paint(dc,m,isHud);
            }
            if(dc&&!isHud&&msg!=WM_PAINT&&(m.rate.open||m.editor.open)){
                for(auto input:rateInputs)if(input&&IsWindowVisible(input)){
                    RECT r{};GetClientRect(input,&r);
                    POINT origin{};MapWindowPoints(input,mainWin,&origin,1);
                    int saved=SaveDC(dc);
                    OffsetViewportOrgEx(dc,origin.x,origin.y,nullptr);
                    IntersectClipRect(dc,0,0,r.right,r.bottom);
                    SendMessageW(input,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
                    RestoreDC(dc,saved);
                }
            }
            if(msg==WM_PAINT)EndPaint(h,&ps);
#ifdef FRAMELITE_TEST
            if(msg==WM_PAINT&&!IsRectEmpty(&ps.rcPaint)){
                ++panelPaints;
            }
#endif
            return 0;
        }
        if(isHud){
            if(msg==WM_NCHITTEST)return HTTRANSPARENT;
            if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
            if(msg==WM_SHOWWINDOW&&!wp)hudView.dropHud();
            return DefWindowProcW(h,msg,wp,lp);
        }
        // Handle the cursor before WM_MOUSEMOVE. Let child edits use their own
        // text cursor and Windows handle non-client areas such as the title bar.
        if(msg==WM_SETCURSOR&&reinterpret_cast<HWND>(wp)==h&&LOWORD(lp)==HTCLIENT){
            POINT pt{};
            if(GetCursorPos(&pt)&&ScreenToClient(h,&pt)){
                SetCursor(cursorFor(pt));
                return TRUE;
            }
        }
        // A DWM-cloaked test window never contains the physical cursor.
        // Its harness delivers both MOVE and LEAVE, so avoid a spurious
        // OS-generated leave in between those two synthetic messages.
        if(msg==WM_MOUSEMOVE&&!trackingMouse
#ifdef FRAMELITE_TEST
            &&!refreshUiTest
#endif
        ){
            TRACKMOUSEEVENT ev{sizeof(ev),TME_LEAVE,h,0};
            trackingMouse=TrackMouseEvent(&ev)!=FALSE;
        }
        if(msg==WM_MOUSELEAVE)trackingMouse=false;
        if(msg==WM_CTLCOLOREDIT){
            HDC dc=reinterpret_cast<HDC>(wp);
            SetTextColor(dc,ink);SetBkColor(dc,bg);SetDCBrushColor(dc,bg);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        if(m.tab()!=Home){
            auto headerHit=[&](){return headHit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));};
            if(msg==WM_MOUSEMOVE&&!dragging){hover(headerHit());}
            if(msg==WM_MOUSELEAVE)hover(-1);
            if(msg==WM_LBUTTONDOWN&&headerHit()>=0){
                press=headerHit();SetCapture(h);return 0;
            }
            if(msg==WM_LBUTTONUP&&press>=0){
                int n=std::exchange(press,-1);
                if(GetCapture()==h)ReleaseCapture();
                if(headerHit()==n)navigate(n);
                return 0;
            }
            if(msg==WM_CAPTURECHANGED)press=-1;
        }
        if(m.rate.open){
            auto& r=m.rate;
            auto hit=[&](){return RefreshPanel::hit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));};
            switch(msg){
            case WM_COMMAND:
                if((LOWORD(wp)==310||LOWORD(wp)==311)&&!writingRates){
                    int row=LOWORD(wp)-310;
                    if(HIWORD(wp)==EN_CHANGE){
                        wchar_t value[16]{};
                        GetWindowTextW(rateInputs[row],value,_countof(value));
                        if(row==0)r.frame=value;else r.hardware=value;
                        redraw();
                    }else if(HIWORD(wp)==EN_SETFOCUS){r.focus=-1;redraw();}
                }
                return 0;
            case WM_MOUSEMOVE:rateHover(hit());return 0;
            case WM_MOUSELEAVE:rateHover(-1);return 0;
            case WM_LBUTTONDOWN:
                dirtyRate(std::exchange(r.focus,-1));r.pressed=hit();
                if(r.pressed>=0){SetFocus(h);SetCapture(h);}
                else for(int j=0;j<2;++j)if(RefreshPanel::field(j).contains(
                    panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp))))focusRate(j);
                return 0;
            case WM_LBUTTONUP:{
                int pressed=std::exchange(r.pressed,-1);
                if(GetCapture()==h)ReleaseCapture();
                if(pressed>=0&&hit()==pressed)rateAction(pressed);
                return 0;
            }
            case WM_CAPTURECHANGED:r.pressed=-1;return 0;
            case WM_MOUSEWHEEL:case WM_KEYDOWN:return 0;
            }
        }
        if(m.editor.open){
            using E=SensorEditor;
            auto& e=m.editor;
            if(e.styling&&styleMessage(h,msg,wp,lp))return 0;
            auto hit=[&](){return e.hit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));};
            switch(msg){
            case WM_COMMAND:
                if(LOWORD(wp)==312&&HIWORD(wp)==EN_CHANGE&&!writingRates){
                    wchar_t q[82]{};GetWindowTextW(rateInputs[0],q,_countof(q));
                    e.filter(q);syncSensors();redraw();
                }
                return 0;
            case WM_MOUSEMOVE:{
                int i=hit();
                if(dragging&&e.isFrame()&&i>=E::Right&&i<E::HardwareRight&&e.pos(i)!=e.active){
                    int old=e.active;e.moveTo(e.pos(i));dirtyOrder(old);
                }
                editorHover(i);return 0;
            }
            case WM_MOUSELEAVE:editorHover(-1);return 0;
            case WM_MOUSEWHEEL:{
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&p);
                int delta=GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1;
                if(panelView.logical(p.x)<345){e.scrollList(delta*3);syncSensors();}
                else e.scroll(delta*2);
                redraw();return 0;
            }
            case WM_LBUTTONDOWN:
                editorPress=hit();dirtyEditor(std::exchange(e.focus,-1));
                if(editorPress>=0){SetFocus(h);SetCapture(h);}
                else if(E::field().contains(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp))))SetFocus(rateInputs[0]);
                dragging=editorPress>=E::Right;
                if(dragging){
                    int old=e.active;
                    e.change(editorPress);dirtyOrder(old);dirtyEditor(E::Clear);
                }
                return 0;
            case WM_LBUTTONUP:{
                int pressed=editorPress;
                editorPress=-1;dragging=false;
                if(GetCapture()==h)ReleaseCapture();
                // A group can change height and reorder several other rows.
                // Commit only once on drop so a stationary pointer cannot
                // accidentally move it back as the grid reflows.
                int target=hit();
                if(pressed>=E::HardwareRight&&target>=E::HardwareRight&&e.pos(target)!=e.active){
                    int old=e.active;
                    e.moveTo(e.pos(target));e.hover=-1;dirtyOrder(old);
                }else if(pressed>=0&&pressed<E::Right&&target==pressed)editorAction(pressed);
                return 0;
            }
            case WM_CAPTURECHANGED:editorPress=-1;dragging=false;return 0;
            case WM_KEYDOWN:
                if(wp==VK_ESCAPE)editorAction(E::Cancel);
                else if(wp==VK_TAB){e.tab(GetKeyState(VK_SHIFT)<0);redraw();}
                else if(wp==VK_RETURN||wp==VK_SPACE)editorAction(e.focus);
                else if(wp==VK_DELETE)editorAction(E::Remove);
                else if(wp==VK_UP||wp==VK_DOWN){
                    int by=wp==VK_UP?-1:1;
                    if(GetKeyState(VK_CONTROL)<0)e.moveTo(e.active+by);
                    else {e.active+=by;e.align();}
                    e.focus=-1;redraw();
                }
                return 0;
            }
        }
        switch(msg){
        case WM_ACTIVATE:
            if(ready&&LOWORD(wp)!=WA_INACTIVE&&m.pid&&!IsIconic(h))update(true);
            break;
        case WM_SAMPLE_READY:if(ready)sampleReady();return 0;
        case WM_TIMER:
            if(wp==displayId){
                KillTimer(mainWin,displayId);
                if(ready)update();
                return 0;
            }
            if(ready)tick();
            return 0;
        case WM_REFRESH_DATA:if(ready)tick();return 0;
        case WM_SIZE:
            if(wp==SIZE_MINIMIZED)panelBuffer.release();
            else InvalidateRect(h,nullptr,FALSE);
            if(ready){syncSensors();if(wp!=SIZE_MINIMIZED)update(true);}
            break;
        case WM_MOUSEMOVE:{
            int i=mainHit(lp);
            hover(i);
            int x=panelView.logical(GET_X_LPARAM(lp)),y=panelView.logical(GET_Y_LPARAM(lp));
            chartHover(m.framesReady()&&chartBox.contains(x,y)?std::clamp(MulDiv(x-49,119,745),0,119):-1);
            return 0;
        }
        case WM_MOUSELEAVE:hover(-1);chartHover(-1);return 0;
        case WM_MOUSEWHEEL:pageSensors(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1);return 0;
        case WM_LBUTTONDOWN:
            if(m.focus>=0){int old=m.focus;m.focus=-1;redraw(old);}
            press=mainHit(lp);
            if(press>=0)SetCapture(h);
            return 0;
        case WM_LBUTTONUP:{
            int i=std::exchange(press,-1);
            if(GetCapture()==h)ReleaseCapture();
            if(i>=0&&mainHit(lp)==i)action(i);
            return 0;
        }
        case WM_CAPTURECHANGED:press=-1;return 0;
        case WM_KEYDOWN:
            if(wp==VK_TAB){
                do{m.focus=(m.focus+NumButtons+(GetKeyState(VK_SHIFT)<0?-1:1))%NumButtons;}while(!m.enabled(m.focus)||!buttons[m.focus].w||(m.focus==Access&&!m.accessButton())||((m.focus==NextHw||m.focus==PrevHw)&&m.hwPages()<2));
                redraw();return 0;
            }
            if(wp==VK_SPACE||wp==VK_RETURN){action(m.focus);return 0;}
            break;
        case WM_DPICHANGED:{
            auto rc=reinterpret_cast<RECT*>(lp);
            panelBuffer.release();
            resize(LOWORD(wp),rc->left,rc->top);
            redraw();return 0;
        }
        case WM_DESTROY:
            ready=false;
            if(rateFont){DeleteObject(rateFont);rateFont=nullptr;}
            KillTimer(h,tickId);KillTimer(h,displayId);
            if(process){CloseHandle(process);process=nullptr;}
            pm.shutdown();rtss.close();sensors.stop();
            if(hud)DestroyWindow(hud);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        auto* app=reinterpret_cast<App*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
            if(!app->mainWin)app->mainWin=h;
        }
        return app?app->handle(h,msg,wp,lp):DefWindowProcW(h,msg,wp,lp);
    }
    void resize(UINT dpi,int x,int y){
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(mainWin,MONITOR_DEFAULTTONEAREST),&mi);
        auto area=mi.rcWork;
        panelView.dpi(std::max(64,std::min({static_cast<int>(dpi),MulDiv(area.bottom-area.top-72,96,H),MulDiv(area.right-area.left-28,96,W)})));
        RECT rc=panelView.bounds({0,0,W,m.pageHeight()});
        AdjustWindowRectExForDpi(&rc,static_cast<DWORD>(GetWindowLongPtrW(mainWin,GWL_STYLE)),FALSE,0,dpi);
        int w=rc.right-rc.left,h=rc.bottom-rc.top;
        if(x==CW_USEDEFAULT){x=(area.left+area.right-w)/2;y=(area.top+area.bottom-h)/2;}
        SetWindowPos(mainWin,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
        if(m.rate.open&&rateInputs[0]&&rateInputs[1])layoutRateInputs();
        if(m.editor.open&&rateInputs[0])layoutSearch();
    }
public:
    int run(HINSTANCE instance,int show,LPWSTR args) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#ifndef FRAMELITE_TEST
        (void)args;
        const auto options=startup::commandLine();
        const auto launch=startup::begin(options,startup::elevated(),[](bool standalone){
            return startup::request(nullptr,standalone);
        });
        if(launch.state==startup::State::HandedOff)return 0;
        m.limited=launch.state==startup::State::Standard;
        m.accessError=launch.error;
        forcedStandalone=options.standalone;
#endif
        WNDCLASSW wc{};
        wc.lpfnWndProc=proc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpszClassName=windowClass;
        if(!RegisterClassW(&wc))return 1;
        wc.lpszClassName=hudClass;
        if(!RegisterClassW(&wc))return 1;
        DWORD style=WS_CLIPCHILDREN|WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
        if(!CreateWindowExW(0,windowClass,L"FrameLite   |   帧率监控",style,CW_USEDEFAULT,CW_USEDEFAULT,
                            640,480,nullptr,nullptr,instance,this))return 2;
        resize(GetDpiForWindow(mainWin),CW_USEDEFAULT,0);
        BOOL no=FALSE;DwmSetWindowAttribute(mainWin,20,&no,sizeof(no));
        hud=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED,
            hudClass,L"FrameLite HUD",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,this);
        if(!hud)return 3;
        // UpdateLayeredWindow provides the HUD alpha independently for every pixel.
#ifdef FRAMELITE_TEST
        BOOL yes=TRUE;
        probe=reinterpret_cast<HWND>(_wcstoui64(args,nullptr,10));
        m.prefs.enabled=wcsstr(args,L"sensors")!=nullptr;
        editorTest=wcsstr(args,L"editor")!=nullptr;
        pawnTest=wcsstr(args,L"pawn-check")!=nullptr;
        componentTest=pawnTest||wcsstr(args,L"components")!=nullptr;
        if(componentTest){
            editorTest=true;
            m.prefs.enabled=true;
            m.prefs.order={CpuLoad,CpuFreq,CpuWatts,CpuTemp,RamUsed,RamLoad,GpuLoad,GpuTemp,GpuWatts};
            if(pawnTest)m.prefs.order={GpuLoad,GpuTemp,GpuVolts,VramUsed,VramTemp,GpuWatts,
                CpuTemp,Ccd1,Ccd2,CpuFreq,CpuPeak,CpuEff,CpuWatts,SocVolts,RamFreq,RamUsed,Dimm1,Dimm2};
        }
        strictTest=wcsstr(args,L"independent")!=nullptr;
        if(auto second=wcsstr(args,L"switch="))secondProbe=reinterpret_cast<HWND>(_wcstoui64(second+7,nullptr,10));
        m.source=strictTest?1:0;
        benchStart=GetTickCount64();
        refreshUiTest=wcscmp(args,L"--refresh-test")==0;
        if(refreshUiTest){
            m.prefs=SensorPrefs::load(L"build\\refresh-test.ini");
            m.automatic=false;probe=nullptr;editorTest=true;
            m.status=L"请在左上角选择要监控的游戏进程。";
            m.period=m.prefs.period;m.source=m.prefs.source;
        }
        if((!refreshUiTest&&!IsWindow(probe)) || FAILED(DwmSetWindowAttribute(mainWin,13,&yes,sizeof(yes))) ||
            FAILED(DwmSetWindowAttribute(hud,13,&yes,sizeof(yes))))return 4;
        show=SW_SHOWNOACTIVATE;
#else
        m.prefs=SensorPrefs::load();
        m.period=m.prefs.period;m.source=m.prefs.source;
        if(forcedStandalone){
            m.source=1;m.status=L"内置 PresentMon · 等待前台游戏。无需启动 RTSS。";
        }
        if(m.source==2)m.status=L"等待 RTSS 共享帧数据，请保持 RTSS 运行。";
        if(m.accessError==ERROR_CANCELLED)m.status=L"已取消管理员授权。可手动选择游戏，或在需要时重新授权。";
        else if(m.accessError)m.status=fmt(L"未能申请管理员权限（Windows 错误 %lu），已切换到普通权限。",m.accessError);
        refreshLayout(true);
#endif
        ready=true;
        ShowWindow(mainWin,show);
        syncSensors();
        UpdateWindow(mainWin);
        timer(250);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0){
            if(rateKey(msg))continue;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
#ifdef FRAMELITE_TEST
        if(refreshUiTest)return 0;
        report();
        if(strictTest && (lastTraceError || !usedEtw))return 6;
        if(componentTest && !checkedFrames)return 8;
        if(secondProbe&&(switches!=3||trialLog[0]==trialLog[1]||trialLog[0]!=trialLog[2]))return 7;
        if(!firstCount || !firstOne || !firstTenth || m.r.count<1000 || m.r.worstMs<280 ||
           !benchEnd || hudPaints<6 || (m.prefs.enabled && !sensorData))return 5;
#endif
        return 0;
    }
};
} // namespace fl

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int show){
    fl::App app;
    return app.run(instance,show,args);
}
