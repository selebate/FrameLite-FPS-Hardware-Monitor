// FrameLite native Windows frontend. All frame sampling and UI state have one owner.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <cstdio>
#include <memory>
#include <utility>
#include <string>
#include <vector>
#include "startup_access.h"
#include "report.h"
#include "view.h"
#include "paint_buffer.h"
#include "rtss.h"
#include "sensor_worker.h"
#include "present.h"
#include "frame_channels.h"
#include "game_discovery.h"
#include "overlay_target.h"
#include "pixel_shift.h"
#ifdef FRAMELITE_TEST
#include "display_checks.h"
#endif

namespace fl {
constexpr wchar_t windowClass[] = L"FrameLiteNative";
constexpr wchar_t hudClass[] = L"FrameLiteOverlay";
constexpr UINT_PTR tickId=1,displayId=2,exportAnimationId=3,exportNoticeId=4;
constexpr UINT WM_SAMPLE_READY=WM_APP+4;
constexpr UINT WM_PRESENT_HUD=WM_APP+18;
constexpr UINT WM_REFRESH_DATA=WM_APP+3;
static DWORD owner(HWND h){ DWORD id=0; if(h) GetWindowThreadProcessId(h,&id); return id; }
static int uiMessage(HWND h,const wchar_t* text,const wchar_t* title,UINT flags){
    const LANGID id=english()?MAKELANGID(LANG_ENGLISH,SUBLANG_ENGLISH_US):
                              MAKELANGID(LANG_CHINESE,SUBLANG_CHINESE_SIMPLIFIED);
    return MessageBoxExW(h,text,title,flags,id);
}

static Text imageName(DWORD pid) {
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!p) return fmt(L"PID %lu",pid);
    wchar_t path[2048];
    DWORD n=_countof(path);
    bool ok=QueryFullProcessImageNameW(p,0,path,&n)!=FALSE;
    CloseHandle(p);
    if(!ok)return fmt(L"PID %lu",pid);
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

class App {
    Model m;
    View panelView,hudView;
    PaintBuffer panelBuffer;
    bool trackingMouse=false,wasMinimized=false;
    int displayDpi=96;
    HWND mainWin=nullptr,hud=nullptr;
    HANDLE process=nullptr;
    Rtss rtss;
    Present pm;
    BasicPresent<DisplayCore> displayTrace;
    FrameChannels channels;
    FrameOptions channelOptions{};
    std::vector<Submission> displays;
    DWORD displayPid=0;
    GameTarget detector;
    Discovery scan;
    LaunchHint launchHint;
    ForegroundWake foregroundWake;
    FrameTarget current,pending;
    std::vector<Submission> submissions;
    bool following=false,denied=false,forcedStandalone=false;
    bool finishing=false;
    ULONGLONG probeAt=0,manualAt=0,exitedAt=0,checkWindow=0;
    bool manualHasFrames=false;
    SensorsWorker sensors;
    UINT pumpRequest=250,pumpActual=0;
    DWORD lastIdlePid=0;
    std::unique_ptr<Capture> stats,previous;
    uint64_t nextCapture=0;
    ReportQueue saving;
    ULONGLONG animationStart=0;
    int animationFrom=0;
    enum class Exit { None, Drain, Saving };
    Exit closing=Exit::None;
    ULONGLONG nextDraw=0, nextCheck=0;
    uint64_t panelRevision=0;
    bool panelCurrent=false,panelDesktop=false,hiddenSamples=false;
    DWORD blocked=0,switchAfterStop=0;
    bool discontinuity=false,menuUp=false,ready=false;
    Notice warning;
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
    unsigned panelPaints=0,hudPaints=0,sourceHelpCalls=0;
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
        editorAction(E::FramesTab);
        const auto initial=m.prefs.frames;
        for(auto id:initial)editorAction(E::Left+id);
        editorAction(E::Left+FpsNow);editorAction(E::Left+Fps01);
        editorAction(E::Left+Fps1);editorAction(E::Up);
        editorAction(E::Left+FrameMs);
        saveTestView(L"fps-settings.bmp",panelView,m,false);
        editorAction(E::Back);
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
        else {
            auto r=panelView.bounds(m.box(index));InvalidateRect(mainWin,&r,FALSE);
            if(index==AutoExport&&m.tab()==Home){
                auto d=m.page.dashboard();
                dirty({d.x+20,m.limited&&!m.framesReady()?d.y+15:m.page.divider()+1,d.w-40,38});
            }
        }
    }
    void dirty(Box box){
        auto rc=panelView.bounds(box);
        InvalidateRect(mainWin,&rc,FALSE);
    }
    void dirtyPane(Box b){
        if(!b.w||!b.h)return;
        bool style=m.editor.styling;
        if(b.y>=120&&b.y<632&&!m.paneVisible(b.x>=(style?545:343)))return;
        auto mapped=m.page.editorBox(b,style);
        // Rounding an origin and a local offset separately can cost a pixel.
        dirty({mapped.x-1,mapped.y-1,mapped.w+2,mapped.h+2});
    }
    POINT editorPoint(int x,int y,int captured=-1)const{
        return m.page.editorPoint(panelView.logical(x),panelView.logical(y),m.editor.styling,m.secondPane,captured);
    }
    void dirtyRate(int i){
        if(i<0||i>=RefreshPanel::RateControls)return;
        auto b=RefreshPanel::box(i,m.page.w,m.page.h);
        dirty({b.x,b.y,b.w,b.h});
    }
    void dirtyEditor(int i){
        auto& e=m.editor;
        if(i<0)return;
        dirtyPane(e.box(i));
        // Repaint the corresponding catalogue row or preview tile as well.
        auto k=e.keyAt(i);
        if(k<0)return;
        if(i>=SensorEditor::Right){
            for(int n=0;n<e.available();++n)if(e.key(n)==k)dirtyPane(e.box(SensorEditor::Left+n));
        }else{
            for(int n=0;n<int(e.draft.frames.size());++n)
                if(e.keyAt(SensorEditor::Right+n)==k)dirtyPane(e.box(SensorEditor::Right+n));
            for(int n=0;n<e.shown();++n)
                if(e.keyAt(SensorEditor::HardwareRight+n)==k)dirtyPane(e.box(SensorEditor::HardwareRight+n));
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
    void dirtyOrder(){
        dirtyPane({352,136,524,327});dirtyPane({24,637,680,48});dirtyPane({24,218,310,400});
    }
    void fitPage(){
        // All three pages now share the same client rectangle.
        m.hover=m.focus=m.chart=-1;press=editorPress=-1;dragging=false;
        m.secondPane=false;m.sectionHot=m.sectionDown=-1;
    }
    void status(Notice s){m.status=s;redraw();}
    bool refreshLayout(bool reconfigure=false){
        if(!m.refreshOutput(reconfigure))return false;
        // An arriving sample may move the item underneath a pending click.
        if(press>=MetricStart)press=-1;
        return true;
    }
    bool coveredByGame(HWND fg)const{
        RECT game{},panel{};
        return GetWindowRect(fg,&game)&&GetWindowRect(mainWin,&panel)&&
               game.left<=panel.left&&game.right>=panel.right&&
               game.top<=panel.top&&game.bottom>=panel.bottom;
    }
    void sampleReady(){
        Samples next;
        if(!sensors.read(next))return;
        bool changed=m.editor.open;
        if(!changed)for(auto id:m.prefs.order){
            const auto& a=m.samples.data[id];
            const auto& b=next.data[id];
            if(a.source!=b.source||a.value!=b.value){changed=true;break;}
        }
        m.samples=next;
#ifdef FRAMELITE_TEST
        if(componentTest)testComponentRead();
#endif
        const bool layoutChanged=refreshLayout();
        if(!layoutChanged&&!changed)return;
        HWND fg=foreground();
        bool inGame=m.pid&&owner(fg)==m.pid;
        // Sensor changes repaint only their own region and reuse the most
        // recent frame snapshot, even if the FPS display is set to 60 seconds.
        if(inGame&&coveredByGame(fg))hiddenSamples=true;
        else if(!IsIconic(mainWin)&&!m.rate.open){
            if(m.editor.open){
                if(!m.editor.styling){dirtyPane({24,218,310,400});dirtyPane({352,137,524,325});}
            }else if(m.prefs.enabled){
                dirty(layoutChanged?m.page.hardware():m.page.devices());
                if(m.limited&&!m.framesReady())dirty(m.page.dashboard());
            }
        }
        if(layoutChanged){
            if(hudAllowed(inGame)&&m.output().hasOverlay()){
                hudTarget.observe(m.pid,fg,inGame,m.prefs.keepOverlay);
                drawHud();
            }
            else if(IsWindowVisible(hud))ShowWindow(hud,SW_HIDE);
        }else if(m.prefs.enabled&&IsWindowVisible(hud))queueHud();
    }
    void syncPump(bool candidate=false){
        const auto ms=RefreshPrefs::pumpPeriod(pumpRequest,m.idleHome(),m.exporting,candidate);
        // Resetting an unchanged Win32 timer postpones its next tick.
        if(ready&&pumpActual!=ms&&SetTimer(mainWin,tickId,ms,nullptr))pumpActual=ms;
    }
    void syncSensors(){
        syncPump();
#ifdef FRAMELITE_TEST
        if(refreshUiTest)return;
#endif
        // Preview only the current category and selected sensors. When idle and minimized
        // without a game there is no need to query sensors at all.
        bool visible=!IsIconic(mainWin);
        Mask mask=(m.editor.open&&visible)?(m.editor.preview()|(m.prefs.enabled?m.prefs.mask():0)):
            ((visible||m.pid)&&m.prefs.enabled ? m.prefs.mask() : 0);
        sensors.start(mask,m.hardwarePeriod(),mainWin);
        if(!mask){m.samples={};refreshLayout();}
    }
    bool savePrefs(const SensorPrefs& prefs){
#ifdef FRAMELITE_TEST
        bool saved=componentTest?SensorPrefs::decode(prefs.encode()).frames==prefs.frames:
            prefs.save(refreshUiTest?L"build\\refresh-test.ini":L"build\\test-prefs.ini");
#else
        bool saved=prefs.save();
#endif
        if(!saved){
            uiMessage(mainWin,tr(L"无法保存程序目录下的 FrameLite.ini。请检查文件夹写入权限。",L"Could not save FrameLite.ini. Check that you can write to the application folder."),tr(L"监控设置",L"Monitor settings"),MB_ICONWARNING);
            return false;
        }
        return true;
    }
    bool persist(const SensorPrefs& prefs){
        if(!savePrefs(prefs))return false;
        m.prefs=prefs;m.sensorPage=0;refreshLayout(true);
        return true;
    }
    // Only rebuild the font when the effective size changes. Native edits
    // retain their text, selection, and focus through a live resize.
    void editFont(int size,bool search){
        int pixels=panelView.s(size);
        LOGFONTW old{};
        if(rateFont&&GetObjectW(rateFont,sizeof(old),&old)&&old.lfHeight==-pixels)return;
        auto font=CreateFontW(-pixels,0,0,0,search?FW_NORMAL:FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,
            search&&!english()?L"Microsoft YaHei UI":L"Segoe UI");
        if(!font)return;
        for(auto input:rateInputs)if(input)SendMessageW(input,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        if(rateFont)DeleteObject(rateFont);
        rateFont=font;
    }
    void layoutSearch(){
        auto b=m.page.editorBox(SensorEditor::field(),false);
        editFont(13,true);
        MoveWindow(rateInputs[0],panelView.s(b.x+31),panelView.s(b.y+6),panelView.s(b.w-64),panelView.s(21),TRUE);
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
        bool lows=m.prefs.frameVisible(Fps1)||m.prefs.frameVisible(Fps01);
        const bool previousStale=m.r.stale;
        auto details=m.r.details;
        if(m.pid)details=channelOptions.any()?channels.read(qpcNow()):FrameDetails{};
        m.r=stats->read(m.pid!=0,ReadOptions{chart,worst,lows,m.prefs.refresh.lowSeconds},m.native());
        m.r.details=details;
        if(chart)m.axis.update(m.r.peaks,GetTickCount64(),m.started);
        if(m.limited&&(channelOptions.any()||m.framesShown!=m.framesReady()||previousStale!=m.r.stale||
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
        if(!rateInputs[0]){m.editor.open=false;status(Notice{L"无法创建搜索框。",L"Could not create the search box."});return;}
        SendMessageW(rateInputs[0],EM_SETLIMITTEXT,80,0);
        SendMessageW(rateInputs[0],EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(searchCue()));
        layoutSearch();
        if(style){appearancePage(true);return;}
        readStats(false);syncSensors();redraw();
    }
    void layoutRateInputs(){
        editFont(15,false);
        for(int j=0;j<2;++j){
            auto b=RefreshPanel::field(j,m.page.w,m.page.h);
            MoveWindow(rateInputs[j],panelView.s(b.x+5),panelView.s(b.y+7),panelView.s(b.w-10),panelView.s(b.h-12),TRUE);
        }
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
        m.rate.open=false;closeEdits();syncSensors();redraw();
    }
    void openRates(){
        m.rate.begin(m.prefs.refresh,m.source,m.period);
        m.hover=m.focus=press=-1;
        fitPage();
        for(int j=0;j<2;++j){
            rateInputs[j]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_NUMBER|ES_CENTER|ES_AUTOHSCROLL,
                0,0,1,1,mainWin,reinterpret_cast<HMENU>(INT_PTR(310+j)),GetModuleHandleW(nullptr),nullptr);
            if(!rateInputs[j]){
                closeRates();status(Notice{L"无法创建刷新间隔输入框。",L"Could not create the refresh interval fields."});return;
            }
            SendMessageW(rateInputs[j],EM_SETLIMITTEXT,10,0);
        }
        layoutRateInputs();
        setRateTexts();focusRate(0);syncSensors();redraw();
    }
    void rateAction(int id){
        using R=RefreshPanel;
        auto& r=m.rate;
        if(!m.rateEnabled(id))return;
        if(id==R::ExportNow){exportSelection();return;}
        if(id==R::Sources){sourceHelp();return;}
        if(id==R::CancelRates){closeRates();update(true);return;}
        if(id==R::Stop){if(!finishing)stopManual();redraw();return;}
        if(id==R::Access){accessInfo();return;}
        if(id==R::PickSource){
            auto b=R::box(id,m.page.w,m.page.h);
            const wchar_t* labels[]={sourceLabel(0),sourceLabel(1),sourceLabel(2)};
            int next=choose({b.x,b.y,b.w,b.h},labels,3,r.source);
            if(next>=0&&!m.pid){r.source=next;redraw();}
            return;
        }
        if(id==R::ApplyRates){
            if(!r.valid()){focusRate(!r.value(0)?0:1);redraw();return;}
            if(m.pid&&m.source!=r.source)return;
            if(stats&&m.r.count&&r.period<m.period&&m.r.seconds>periods[r.period]&&
                !ask(tr(L"缩短记录窗口会丢弃超出新范围的帧。如需保留，请先导出。继续更改吗？",L"A shorter window will discard older frames. Export them first if you want to keep them. Continue?")))return;
            auto prefs=m.prefs;prefs.refresh=r.result();
            prefs.source=r.source;prefs.period=r.period;
            if(!persist(prefs))return;
            if(m.source!=r.source){resetSource();m.source=r.source;forcedStandalone=false;}
            if(stats&&m.period!=r.period)stats->setWindow(periods[r.period]);
            m.period=r.period;
            if(!m.pid)readStats(true);
            closeRates();nextDraw=0;KillTimer(mainWin,displayId);
            if(!m.pid)status({L"已应用设置    ·    帧率显示 %lu ms    |    硬件采样 %lu ms",
                              L"Settings saved    ·    Frame display %lu ms    |    Hardware %lu ms",
                              m.prefs.refresh.display(),m.prefs.refresh.hardwareMs});
            update(true);return;
        }
        r.choose(id);setRateTexts();redraw();
    }
    bool rateKey(const MSG& key){
        if(m.skin.open)return false;
        if(m.editor.open&&key.message==WM_KEYDOWN&&key.hwnd==rateInputs[0]){
            if(key.wParam==VK_ESCAPE){
                editorAction(m.editor.query.empty()?SensorEditor::Back:SensorEditor::ClearSearch);return true;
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
        do{next=(next+total+delta)%total;}while(next>=2&&!m.rateEnabled(next-2));
        if(next<2)focusRate(next);
        else {SetFocus(mainWin);r.focus=next-2;}
        redraw();return true;
    }
    void sourceHelp(){
#ifdef FRAMELITE_TEST
        if(refreshUiTest){++sourceHelpCalls;return;} // Keep fixture dialogs off the desktop.
#endif
        uiMessage(mainWin,tr(
            L"实时 FPS 和帧时间统计近 1 秒的提交帧。两项 Low 使用选定时长内最慢的提交帧间隔，少于 200 个间隔时读数相同。\n\n"
            L"原生渲染使用游戏的 Reflex 提交标记。生成后帧率取 Windows 记录的显示时刻，可包含生成帧。勾选输出指标会增加图形事件采集。\n\n"
            L"Reflex 游戏延迟从模拟开始算到提交。PC 延迟还需要游戏提供输入标记并匹配显示事件。以上项目需要内置采集，缺少数据时显示横线。\n\n"
            L"普通权限下，概览和浮窗只显示当前能读到的项目，已选项和顺序仍会保留。\n\n"
            L"CPU 占用和物理内存使用 Windows 读数，GPU 数据主要使用 NVIDIA NVML。\n\n"
            L"9950X3D 上，PawnIO 提供 CPU 和 CCD 温度、当前及有效频率。CPU 封装功耗优先通过 Windows 能源计量读取。"
            L"Windows 回退频率带 ≈ 标记，表示活跃期间的平均估算值。\n\n"
            L"RTX 5090 核心电压、显存温度优先从 NVAPI 读取。DDR5 温度按 SPD Hub 顺序显示。部分项目依赖主板和固件支持。\n\n"
            L"需要其他来源时，打开 HWiNFO64 传感器模式，在设置中启用 Shared Memory Support（共享内存支持）。"
            L"免费版共享有 12 小时时限，超时后需手动重新启用。\n\n"
            L"内存条按可读的 DIMM 传感器编号排序，优先使用 SPD Hub 温度。横线代表当前无有效读数。"
            L"本工具不会安装驱动或改写传感器设置。",
            L"Live FPS uses one second of submissions. Both lows use the selected window. Below 200 intervals they use the same slowest frame.\n\n"
            L"Native FPS needs Reflex present markers. Displayed FPS uses extra Windows display events and may include generated frames.\n\n"
            L"Reflex game latency measures simulation start to present. PC latency also requires tagged input and matching display events. These metrics require built-in capture. A dash means no reading.\n\n"
            L"Standard mode hides unavailable readings but keeps your selection and order.\n\n"
            L"Windows supplies CPU usage and memory readings. GPU metrics mainly come from NVIDIA NVML. NVAPI is preferred for RTX 5090 core voltage and VRAM temperature.\n\n"
            L"On a Ryzen 9 9950X3D, PawnIO can provide CPU and CCD temperatures and current and effective clocks. Windows Energy Meter is preferred for CPU package power. ≈ marks an estimated active CPU clock.\n\n"
            L"DDR5 temperatures use the detected SPD hub order. Hardware and firmware support varies. A dash means no reading is available.\n\n"
            L"For additional sensors, enable Shared Memory Support in HWiNFO64 Sensors. A time-limited session may need to be enabled again. FrameLite does not install drivers or change sensor settings."),
            tr(L"数据源帮助",L"Metric sources"),MB_OK|MB_ICONINFORMATION);
    }
    // Metrics and appearance share one live selection. Only completed
    // gestures touch the INI. A failed write restores the committed selection.
    void commitOverlay(bool previewChanged=false){
        auto& e=m.editor;
        if(!e.open||!e.changed(m.prefs)){
            if(previewChanged)syncSensors();
            return;
        }
        bool sampling=previewChanged||e.draft.enabled!=m.prefs.enabled||e.draft.mask()!=m.prefs.mask();
        if(!persist(e.draft)){
            e.draft=m.prefs;
            e.layout=DeviceRows(e.draft.order,e.draft.columns);
            e.hover=e.focus=-1;
            e.align();e.rebuild();
            redraw();
        }
        if(sampling)syncSensors();
        if(m.pid&&m.native()&&current.pid==m.pid&&!finishing&&!(channelOptions==m.prefs.frameOptions()))
            configureChannels(true);
        update(true);
    }
    void editorAction(int id){
        using E=SensorEditor;
        auto& e=m.editor;
        if(!e.enabled(id))return;
        if(id==E::Appearance||id==E::Items){appearancePage(id==E::Appearance);return;}
        if(id==E::ClearSearch){
            SetWindowTextW(rateInputs[0],L"");SetFocus(rateInputs[0]);return;
        }
        if(id==E::Back){
            commitOverlay();
            e.open=e.styling=false;panelView.dropHud();closeEdits();
            if(!m.pid)readStats(true);
            syncSensors();update(true);redraw();return;
        }
        Mask previousMask=e.preview();
        e.change(id);
        if(id<=E::SelectedTab&&GetWindowTextLengthW(rateInputs[0])){
            writingRates=true;SetWindowTextW(rateInputs[0],L"");writingRates=false;
        }
        commitOverlay(previousMask!=e.preview());
        redraw();
    }
    void showEdits(){
        for(auto input:rateInputs)if(input){
            bool show=!m.skin.open&&(m.rate.open||(m.editor.open&&!m.editor.styling&&m.paneVisible(false)));
            if(!show&&GetFocus()==input)SetFocus(mainWin);
            if(show!=bool(GetWindowLongPtrW(input,GWL_STYLE)&WS_VISIBLE))
                ShowWindow(input,show?SW_SHOWNOACTIVATE:SW_HIDE);
            if(show)InvalidateRect(input,nullptr,TRUE);
        }
    }
    void appearancePage(bool on,bool second=false){
        auto& e=m.editor;
        e.styling=on;e.hover=e.focus=-1;
        e.appearance={};
        SetFocus(mainWin);
        m.secondPane=second;
        showEdits();
        if(!on){panelView.dropHud();e.align();readStats(false);}
        syncSensors();redraw();
    }
    void styleAction(int id){
        using C=HudControls;
        auto& e=m.editor;auto& s=e.draft.style;
        if(id==C::Items){appearancePage(false);return;}
        if(id==C::Back){editorAction(SensorEditor::Back);return;}
        if(id==C::Hardware){
            if(!e.draft.order.empty())e.draft.enabled=!e.draft.enabled;
            else{appearancePage(false);editorAction(SensorEditor::GpuTab);return;}
        }else if(id==C::KeepVisible){
            e.draft.keepOverlay=!e.draft.keepOverlay;
        }else if(id==C::OledShift){
            e.draft.oledShift=!e.draft.oledShift;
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
        }else if(id==C::Grouped||id==C::SingleRow){
            e.draft.singleRow=id==C::SingleRow;
        }else{
            C::choose(s,id);
            if(id==C::DefaultStyle){
                e.draft.spacing=1;e.draft.singleRow=false;e.align();
            }
        }
        commitOverlay();
        dirty({0,60,m.page.w,m.page.h-60});
    }
    void styleDrag(int x,int y){
        auto& e=m.editor;auto& a=e.appearance;
        if(!a.changeAt(e.draft,x,y))return;
        // Move the click-through HUD along with the pointer. No sensor
        // reconfiguration, frame statistics or disk writes on WM_MOUSEMOVE.
        if(m.pid&&IsWindowVisible(hud))drawHud();
        dirtyPane({22,120,516,321});
        if(a.pressed==HudControls::Size)dirtyPane({560,251,305,85});
        else if(a.pressed==HudControls::Transparency)dirtyPane({561,506,305,108});
        else dirtyPane({24,452,510,168});
        dirtyPane({215,656,410,42});
    }
    bool editorControlVisible(Box b)const{
        if(!m.page.compact())return true;
        if(b.y<120)return b.x>=443;
        return b.y>=632||m.paneVisible(b.x>=(m.editor.styling?545:343));
    }
    bool sectionMessage(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        if(!m.page.compact())return false;
        auto hit=[&]{return m.page.sectionAt(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));};
        auto selectSection=[&](int index){
            if(index!=m.section())appearancePage(index>=2,index%2!=0);
        };
        switch(msg){
        case WM_MOUSEMOVE:case WM_MOUSELEAVE:{
            int hot=msg==WM_MOUSELEAVE||dragging||editorPress>=0||m.editor.appearance.pressed>=0?-1:hit();
            if(hot!=m.sectionHot){
                if(m.sectionHot>=0)dirty(m.page.section(m.sectionHot));
                m.sectionHot=hot;
                if(hot>=0)dirty(m.page.section(hot));
            }
            break;
        }
        case WM_LBUTTONDOWN:
            m.sectionDown=hit();
            if(m.sectionDown>=0){SetFocus(h);SetCapture(h);return true;}
            break;
        case WM_LBUTTONUP:
            if(m.sectionDown>=0){
                int id=std::exchange(m.sectionDown,-1);
                if(GetCapture()==h)ReleaseCapture();
                if(hit()==id)selectSection(id);
                return true;
            }
            break;
        case WM_CAPTURECHANGED:m.sectionDown=-1;break;
        case WM_KEYDOWN:
            if(wp==VK_TAB&&GetKeyState(VK_CONTROL)<0){
                selectSection((m.section()+(GetKeyState(VK_SHIFT)<0?3:1))%4);
                return true;
            }
            break;
        }
        return false;
    }
    bool styleMessage(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        using C=HudControls;
        auto& e=m.editor;auto& a=e.appearance;
        int lock=a.pressed==C::Drag?0:C::slider(a.pressed)?int(a.pressed>=C::Size):-1;
        auto pt=editorPoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),lock);
        int x=pt.x,y=pt.y;
        auto mark=[&](int id){if(id>=0)dirtyPane(C::box(id));};
        auto setHot=[&](int i){
            if(i==C::Drag&&C::magnifiable(e.draft)){
                if(a.inspectX!=x){a.inspectX=x;mark(C::Drag);}
            }else a.inspectX=-1;
            if(a.hover==i)return;
            if(a.hover==C::OledShift||i==C::OledShift)dirtyPane({218,660,410,30});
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
            if(a.inspectX>=0){a.inspectX=-1;mark(C::Drag);}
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
            if(C::slider(id)||id==C::Drag)commitOverlay();
            else if(id>=0&&id==a.hit(e.draft,x,y))styleAction(id);
            return true;
        }
        case WM_CAPTURECHANGED:{
            auto id=std::exchange(a.pressed,-1);
            mark(id);
            if(C::slider(id)||id==C::Drag)commitOverlay();
            return true;
        }
        case WM_MOUSEWHEEL:case WM_KEYDOWN:{
            int id=a.focus,delta=0;
            if(msg==WM_MOUSEWHEEL){
                POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&pt);
                auto point=editorPoint(pt.x,pt.y);
                id=a.hit(e.draft,point.x,point.y);
                delta=GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;
            }else if(wp==VK_ESCAPE)styleAction(C::Back);
            else if(wp==VK_TAB){
                mark(a.focus);
                do{a.focus=(a.focus+C::Drag+(GetKeyState(VK_SHIFT)<0?-1:1))%C::Drag;}
                while(!editorControlVisible(C::box(a.focus)));
                mark(a.focus);
            }else if(wp==VK_RETURN||wp==VK_SPACE){if(id>=0&&!C::slider(id))styleAction(id);}
            else if(wp==VK_LEFT||wp==VK_DOWN)delta=-1;
            else if(wp==VK_RIGHT||wp==VK_UP)delta=1;
            if(delta&&C::slider(id)){
                auto& v=C::param(e.draft.style,id);
                v=std::clamp(v+delta*(msg==WM_MOUSEWHEEL&&C::high(id)==1000?10:1),C::low(id),C::high(id));
                commitOverlay();
                dirty({0,60,m.page.w,m.page.h-60});
            }
            return true;
        }
        }
        return false;
    }
    void pageSensors(int delta){
        int pages=m.hwPages();
        if(pages>1){m.sensorPage=(m.sensorPage+delta+pages)%pages;m.hover=-1;dirty(m.page.hardware());}
    }
    void select(DWORD pid){
        m.selected=pid;
        m.target=imageName(pid)+fmt(L"   ·   %lu",pid);
    }
    void timer(UINT ms){
        pumpRequest=ms;
        bool trial=!m.pid&&pending.pid!=0;
        if(m.probing!=trial){
            m.probing=trial;
            syncSensors();
            if(m.tab()==Home)dirty(m.page.hardware());
        }else syncPump();
    }
    void syncDisplayTrace(){
        // The ordinary trace can already provide screen timestamps in its
        // extended fallback mode. Never start two display correlations.
        DWORD desired=m.pid&&!m.trackingDisplay&&m.native()&&channelOptions.any()&&
            channels.wantsDisplay(qpcNow())?m.pid:0;
        if(displayPid==desired)return;
        displayPid=desired;
        if(desired)displayTrace.request(desired,0,true);
        else displayTrace.stop();
    }
    void configureChannels(bool editing=false){
        auto next=m.pid&&m.native()?m.prefs.frameOptions():FrameOptions{};
        if(editing&&channelOptions.any()&&next.any()){
            channels.select(next);
        }else{
            LARGE_INTEGER hz{};
            if(next.any())QueryPerformanceFrequency(&hz);
            channels.begin(m.pid,uint64_t(hz.QuadPart),qpcNow(),next);
            m.r.details={};
        }
        channelOptions=next;
        if(m.pid&&m.native())pm.request(m.pid,pending.pid,m.trackingDisplay,channelOptions.markerMode());
        syncDisplayTrace();
    }
    void readDisplayTrace(uint64_t hz){
        if(!channelOptions.any()||!m.pid)return;
        syncDisplayTrace();
        const bool confirmed=current.confirmed();
        if(confirmed)channels.bind(current.chain());
        if(confirmed&&displayPid){
            uint64_t freq=0,gen=0;
            if(!displayTrace.poll(displays,freq,gen)&&freq==hz)
                for(const auto& s:displays)channels.receive(s);
        }
        channels.settle(qpcNow());
    }
    void dropTrial(){
        pending.begin(0);probeAt=0;
        if(!m.pid)m.trackingDisplay=false;
        pm.request(m.native()?m.pid:0,0,m.trackingDisplay,channelOptions.markerMode());
        if(!m.pid)timer(250);
    }
    void resetSource(){
        detector.reset();scan={};launchHint={};pending.begin(0);current.begin(0);
        pm.stop();rtss.close();probeAt=manualAt=exitedAt=checkWindow=0;
        m.trackingDisplay=false;m.fallback=false;denied=false;m.needAccess=false;blocked=0;m.frameLost=false;
        if(!m.pid)timer(250);
    }
    void start(DWORD pid,bool autoStart){
        if(!pid||pid==GetCurrentProcessId()){status(Notice{L"请在左上角选择要监控的游戏进程。",L"Select the game process in the upper left to begin monitoring."});return;}
        HANDLE candidate=OpenProcess(SYNCHRONIZE,FALSE,pid);
        if(!candidate && GetLastError()==ERROR_INVALID_PARAMETER){
            m.selected=0;dropTrial();status(Notice{L"所选进程已退出，请重新选择。",L"The selected process has closed. Select another game."});return;
        }
        if(process)CloseHandle(process);
        process=candidate;
        launchHint={};
#ifdef FRAMELITE_TEST
        if(switches<6)trialLog[switches++]=pid;
#endif
        // Automatic hand-off reuses a live trace without calling end().
        if(m.pid){
            if(m.prefs.exportOnEnd&&m.rtssSource())readRtss();
            exportAtEnd();
        }
        if(stats&&stats->hasFrames()){previous=std::move(stats);m.previousName=m.name;}
        hudTarget={};hudShift={};
        m.started=GetTickCount64();m.duration=0;
        panelCurrent=false;
        following=autoStart;m.desktop=false;exitedAt=0;rtss.resetAuto();
        select(pid);m.pid=pid;m.name=imageName(pid);
        stats=std::make_unique<Capture>(++nextCapture,m.name,pid,periods[m.period],m.rtssSource());
        m.axis={};
        if(m.native()){
            if(autoStart&&pending.pid==pid){
                current=std::move(pending);
                for(uint32_t us:current.seed)stats->add(us);
                current.seed.clear();
            }else{
                current.begin(pid);m.trackingDisplay=false;
            }
            pending.begin(0);probeAt=manualAt=0;manualHasFrames=autoStart;
        }else if(m.rtssSource())rtss.begin(autoStart);
        configureChannels();
        blocked=0;nextDraw=nextCheck=0;discontinuity=false;warning={};
        m.r={};m.frameLost=false;refreshLayout();m.status=Notice{L"等待游戏提交新帧…",L"Waiting for the game to submit frames…"};
        syncSensors();
        timer(100);
        redraw();
        PostMessageW(mainWin,WM_REFRESH_DATA,0,0);
    }
    void end(Notice reason,bool manual=false){
        if(!m.pid)return;
        finishing=false;
        if(manual)blocked=m.pid;
        else m.selected=0;
        ShowWindow(hud,SW_HIDE);
        hudTarget={};hudShift={};
        KillTimer(mainWin,displayId);
        auto details=channelOptions.any()?channels.read(qpcNow()):FrameDetails{};
        m.pid=0;rtss.close();pm.stop();configureChannels();syncSensors();
        m.r.details=details;
        current.begin(0);pending.begin(0);probeAt=manualAt=exitedAt=0;m.trackingDisplay=false;
        following=false;scan={};launchHint={};detector.reset();
        if(process){CloseHandle(process);process=nullptr;}
        m.duration=unsigned((GetTickCount64()-m.started)/1000);
        readStats(true);
        timer(250);
        status(reason);
        exportAtEnd();
#ifdef FRAMELITE_TEST
        if(!refreshUiTest)benchEnd=GetTickCount64()+1800;
#endif
    }
    void interval(uint32_t us){
        if(discontinuity){
            stats->clear();stats->rtss=m.rtssSource();m.axis={};
            discontinuity=false;nextDraw=0;
        }
        stats->add(us);
    }
    void receiveFrame(const Submission& event,uint64_t freq,uint64_t generation){
        if(event.kind!=EventKind::Submit){
            if(channelOptions.any())channels.receive(event);
            return;
        }
        current.accept(event,freq,generation,[&](uint32_t us){
            interval(us);manualHasFrames=true;
        },[&]{
            discontinuity=true;
            if(channelOptions.any())channels.begin(m.pid,freq,event.time,channelOptions);
        });
    }
    void readRtss(){
        warning=rtss.poll(m.pid,[this](uint32_t us){interval(us);},[this]{discontinuity=true;});
    }
    static Notice gameClosed(){
        return {L"进程已退出，已保留最后一次统计。",L"The game has closed. The last capture is available to export."};
    }
    bool beginDrain(){
        if(!m.native()||!pm.finish(m.pid,qpcNow()))return false;
        finishing=true;
        ShowWindow(hud,SW_HIDE);
        status(Notice{L"正在接收停止前的最后一批帧…",L"Collecting the last frames before stopping…"});
        return true;
    }
    void stopManual(){
        if(beginDrain())return;
        if(m.rtssSource())readRtss();
        end(Notice{L"已停止，保留本次数据。点击「开始监控」可重新采集。",L"Capture stopped. Your data is available to export. Click Start to begin a new capture."},true);
    }
    // The compositor owns a premultiplied surface. Coalesce frame and
    // sensor notifications without adding a second polling timer.
    bool hudQueued=false;
    OverlayTarget hudTarget;
    PixelShift hudShift;
    bool hudAllowed(bool inGame)const{
        return OverlayTarget::allowed(m.prefs.hudVisible,inGame,m.prefs.keepOverlay,
                                      m.pid&&!finishing,m.prefs.hasOverlay());
    }
    bool submitHud(bool force=true){
        if(!hudView.presentHud(hud,m,hudPos,force))return false;
#ifdef FRAMELITE_TEST
        ++hudPaints;
#endif
        return true;
    }
    void queueHud(){
        if(!hudQueued)hudQueued=PostMessageW(hud,WM_PRESENT_HUD,0,0)!=FALSE;
    }
#ifdef FRAMELITE_TEST
    void drawHud(HWND testWindow){
        hudTarget.observe(owner(testWindow),testWindow,true,false);
        drawHud();
    }
#endif
    void drawHud(bool moveOnly=false){
        const auto& shown=m.hudOutput();
        if(!shown.hasOverlay())return;
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        auto monitor=hudTarget.display(mi);
        if(!monitor){ShowWindow(hud,SW_HIDE);return;}
        UINT dpi=GetDpiForWindow(hud);
        if(MonitorFromWindow(hud,MONITOR_DEFAULTTONEAREST)!=monitor&&hudTarget.game())
            dpi=GetDpiForWindow(hudTarget.game());
        if(!dpi)dpi=96;
        auto& st=shown.style;
        int designW=shown.hudWidth(),designH=shown.hudHeight();
        int inset=MulDiv(st.inset,int(dpi),96);
        hudView.dpi(shown.fitDpi(int(dpi),int(mi.rcMonitor.right-mi.rcMonitor.left-2*inset),
                                          int(mi.rcMonitor.bottom-mi.rcMonitor.top-2*inset)));
        int width=hudView.s(designW),height=hudView.s(designH);
        // Always start from the user's anchor. Moving the already composited
        // surface never updates the INI, layout editor or frame clock.
        auto pos=st.place(mi.rcMonitor,width,height,int(dpi));
        if(shown.oledShift)pos=hudShift.position(pos,mi.rcMonitor,{width,height},inset);
        if(moveOnly&&!hudTarget.changed&&hudSize.cx==width&&hudSize.cy==height){
            if(pos.x==hudPos.x&&pos.y==hudPos.y)return;
            if(SetWindowPos(hud,nullptr,pos.x,pos.y,0,0,
                            SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER))
                hudPos=pos;
            else hudTarget.changed=true;
            return;
        }
        if(hudTarget.changed||!IsWindowVisible(hud)||IsIconic(hud)||hudPos.x!=pos.x||hudPos.y!=pos.y||hudSize.cx!=width||hudSize.cy!=height){
            hudTarget.changed=false; // a DPI change during submission can set it again
            if(IsIconic(hud))ShowWindow(hud,SW_SHOWNOACTIVATE);
            hudPos=pos;hudSize={width,height};
            if(submitHud()){
                if(!SetWindowPos(hud,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOSIZE|SWP_NOMOVE))
                    hudTarget.changed=true;
            }else{
                ShowWindow(hud,SW_HIDE);status(Notice{L"无法显示游戏内浮窗。请检查系统桌面合成状态。",L"Could not show the overlay. Check desktop composition."});
            }
        }else queueHud();
    }
    void shiftHud(ULONGLONG now,bool visible){
        if(hudShift.advance(now,m.prefs.oledShift,visible)&&visible&&!hudTarget.changed)
            drawHud(true);
    }
    void update(bool force=false){
        if(!m.pid||finishing)return;
        HWND fg=foreground();
        bool inGame=owner(fg)==m.pid;
        m.desktop=!inGame;
        bool overlay=hudAllowed(inGame);
        if(overlay)hudTarget.observe(m.pid,fg,inGame,m.prefs.keepOverlay);
        else hudTarget.changed=true;
        bool wasVisible=IsWindowVisible(hud)!=FALSE;
        if(!overlay&&wasVisible)ShowWindow(hud,SW_HIDE);
        else if(wasVisible&&IsIconic(hud))wasVisible=false;
        ULONGLONG now=GetTickCount64();
        shiftHud(now,overlay&&wasVisible&&m.output().hasOverlay());
        bool visible=!IsIconic(mainWin);
        if(!visible && !overlay){panelCurrent=false;return;}
        if(!force&&now<nextDraw&&!(overlay&&(!wasVisible||hudTarget.changed)&&m.output().hasOverlay()))return;
        // A borderless game on the same screen often covers the entire dashboard.
        // Leave it live on a second screen, but skip its chart and table when covered.
        if(visible&&inGame&&!force&&coveredByGame(fg))visible=false;
        if(!visible||m.tab()!=Home)panelCurrent=false;
        if(!visible&&!overlay){nextDraw=now+500;return;}
        // The compact HUD needs only the current second when the panel is minimized.
        const unsigned oldDuration=m.duration;
        const auto details=m.r.details;
        const bool stale=m.r.stale;
        const int axis=m.axis.limit(0);
        m.duration=unsigned((now-m.started)/1000);
        bool hadVisibleFrames=!m.output().frames.empty();
        const bool previouslyShowing=m.framesShown,wasExportable=m.canExport();
        readStats(visible&&m.tab()==Home);
        unsigned interval=m.framesReady()?m.prefs.refresh.display():m.sensorsOnly()?1000u:250u;
        nextDraw=nextRefresh(force?0:nextDraw,now,interval);
        // Keep the 100 ms capture pump independent. Custom, non-integral
        // display periods can have a deadline between two capture ticks.
        if(m.prefs.refresh.displayMs && m.framesReady()){
            SetTimer(mainWin,displayId,static_cast<UINT>(nextDraw-now),nullptr);
        }else KillTimer(mainWin,displayId);
        Notice before;
        if(m.limited&&!m.framesReady())before=m.status;
        if(!m.framesReady())m.status=m.sensorsOnly()?Notice{L"此来源当前无法读取帧率。停止监控后可重新授权。",L"No frame rate from this source. Stop monitoring to request access again."}:
            warning.empty()?Notice{L"正在接收帧数据，稍后将显示读数。",L"Waiting for the first frame data…"}:warning;
        if(overlay&&m.output().hasOverlay()){
            // Hardware-only readings are already pushed by the sensor worker.
            // Do not redraw an unchanged overlay on every frame-source retry.
            if(force||!wasVisible||hudTarget.changed||hadVisibleFrames||!m.output().frames.empty())drawHud();
        }else if(wasVisible)ShowWindow(hud,SW_HIDE);
        if(visible&&!m.rate.open){
            if(hiddenSamples){hiddenSamples=false;redraw();}
            if(m.editor.open){if(!m.editor.styling){dirtyPane({24,218,310,399});dirtyPane(previewBox);}}
            else{
                auto d=m.page.dashboard();
                // A custom 100 ms display period may see the same ETW batch
                // many times. Keep the clock live, but don't redraw the graph.
                const auto& incoming=m.r.details;
                const auto revision=stats?stats->revision():0;
                const bool repaint=force||!panelCurrent||!m.native()||!m.framesReady()||stale!=m.r.stale;
                if(repaint||oldDuration!=m.duration||m.desktop!=panelDesktop)
                    dirty({0,60,m.page.w,d.y-60});
                if((repaint||panelRevision!=revision||axis!=m.axis.limit(0)||
                    details.nativeMs!=incoming.nativeMs||details.displayMs!=incoming.displayMs||
                    details.gameMs!=incoming.gameMs||details.pcMs!=incoming.pcMs)&&
                   (!m.limited||m.framesReady()||previouslyShowing||force||before!=m.status))dirty(d);
                panelRevision=revision;panelDesktop=m.desktop;panelCurrent=m.framesReady();
            }
        }
        if(m.rate.open&&visible&&wasExportable!=m.canExport())dirtyRate(RefreshPanel::ExportNow);
#ifdef FRAMELITE_TEST
        if(m.samples.any())sensorData=true;
        if(!firstCount && m.r.count && overlay){
            firstCount=m.r.count;firstOne=m.r.game.one;firstTenth=m.r.game.tenth;firstFps=m.r.game.fps;
        }
#endif
    }
    GameWindow autoCandidate(HWND h,ULONGLONG now){
        GameWindow fg{owner(h),h};
        if(scan.focus(fg.pid,h)&&pending.pid&&pending.pid==fg.pid){
            // A background game may have been paused until this transition.
            probeAt=0;
        }
        if(!canAutoSelect(fg))return {};
        // Keep RTSS's own rendering and exclusion checks for foreground apps.
        bool eligible=fg&&fg.pid!=blocked&&fg.pid!=m.pid&&fg.pid!=GetCurrentProcessId()&&
            ((m.rtssSource()&&!launchHint.game)||detector.eligible(fg.pid,h));
        // A foreground game wins even if a different engine was seen at launch.
        bool shell=launchHint.game&&!eligible&&LaunchHint::desktop(fg);
        return launchHint.select(fg,eligible,shell,m.pid,blocked,now,GameTarget::validStartup);
    }
    void probeWindow(ULONGLONG now){
        if(now<checkWindow)return;
        checkWindow=now+225;
        HWND fg=foreground();
        auto candidate=autoCandidate(fg,now);
        auto id=candidate.pid;
        auto h=candidate.hwnd;
        if(pending.pid && pending.pid!=id){
            dropTrial();
            if(!m.pid)status(Notice{L"等待前台游戏。",L"Waiting for a game in the foreground."});
        }
        if(!id){scan.ready(0,nullptr,now);if(!m.pid)syncPump();return;}
        // Bypass only the focus debounce for a known engine at idle. The
        // frame evidence required for promotion and live handoff is unchanged.
        bool fast=!m.pid&&(h!=fg||detector.engineWindow(id,h));
        if(!scan.ready(id,h,now,fast)||pending.pid||denied){
            if(!m.pid&&!pending.pid)syncPump(!denied&&!scan.cooling(id,h,now));
            return;
        }
        pending.begin(id);probeAt=0;
        pm.request(m.pid,id,m.trackingDisplay,channelOptions.markerMode());
        timer(100);
        if(!m.pid)status(h==fg?
            Notice{L"正在确认前台程序是否持续出帧…",L"Checking that the foreground app is rendering frames…"}:
            Notice{L"正在确认已运行游戏的帧数据…",L"Checking frames from an already running game…"});
    }
    void onTraceError(ULONG code){
#ifdef FRAMELITE_TEST
        lastTraceError=code;
        if(strictTest)benchEnd=GetTickCount64()+100;
#endif
        bool access=code==ERROR_ACCESS_DENIED||code==ERROR_PRIVILEGE_NOT_HELD;
        m.needAccess=access;
        m.frameLost=true;
        Notice reason=access?(m.limited?
            Notice{L"当前不能使用内置采集。可手动选游戏显示硬件，或以管理员身份重启。",L"Select a game to see sensors only, or restart as administrator for built-in capture."}:
            Notice{L"系统拒绝了内置采集，请检查系统策略或选择其他来源。",L"Windows denied built-in capture. Check system policies or choose another source."}):
            Notice{L"内置采集失败，Windows 错误 %lu。可在数据源菜单重新选择。",L"Built-in capture failed (Windows error %lu). Try a different frame source.",code};
        pm.stop();current.begin(0);pending.begin(0);probeAt=0;m.trackingDisplay=false;
        denied=true;scan={};
        displayTrace.stop();displayPid=0;channelOptions={};m.r.details={};
        if(!m.source){
            m.fallback=true;
            if(m.pid){
                discontinuity=true;rtss.begin(false);nextDraw=0;
            }else timer(250);
            status(access?Notice{L"正在尝试已运行的 RTSS。也可手动选择游戏，仅显示可用的硬件数据。",L"Trying RTSS if it is running. You can also select a game to see available sensors only."}:
                Notice{L"内置采集错误 %lu，已切至 RTSS 兼容模式。",L"Built-in capture failed (error %lu). Switched to RTSS.",code});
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
            if(m.pid && (event.pid==m.pid||event.kind==EventKind::LostMarkers)){
                receiveFrame(event,freq,gen);
            }else if(pending.pid && event.pid==pending.pid)pending.preview(event,freq,gen);
        }
        readDisplayTrace(freq);
        if(pending.pid && pending.confirmed()){
            auto target=autoCandidate(foreground(),now);
            if(target.pid==pending.pid)start(pending.pid,true);
            else dropTrial();
            return;
        }
        // DXGI/D3D9 need only Present events. Some other runtimes require
        // DxgKrnl/display correlation; pay that cost only on a silent trial.
        bool trialTimedOut=pending.timedOut(now,probeAt,!m.pid&&!m.trackingDisplay);
        bool manualSilent=m.pid && !following && !manualHasFrames && manualAt && now-manualAt>=3000;
        // Never restart a healthy game just because a different window is quiet.
        if(((trialTimedOut&&!m.pid)||manualSilent)&&!m.trackingDisplay){
            m.trackingDisplay=true;probeAt=manualAt=0;
            pm.request(m.pid,pending.pid,true,channelOptions.markerMode());
            syncDisplayTrace();
            if(!m.pid)status(Notice{L"正在尝试扩展图形事件采集…",L"Trying extended graphics event capture…"});
        }else if(trialTimedOut){
            scan.reject(pending.pid,now,!m.pid&&detector.engineWindow(pending.pid,scan.window));
            launchHint={};
            dropTrial();
            if(!m.pid)status(Notice{L"未确认游戏出帧，已暂停跟踪。可在左上角手动选择游戏进程。",L"No frames detected. Tracking paused. Select the game process in the upper left."});
        }
    }
    bool canAutoSelect(GameWindow fg){
        if(!m.automatic||(m.pid&&!following)||menuUp||m.skin.open||
           closing!=Exit::None||m.exporting||!IsWindowEnabled(mainWin))return false;
        if(!m.editor.open&&!m.rate.open)return true;
        // The player may leave the overlay editor open on a second screen.
        // Only start a foreground engine, never switch an existing recording
        // or invalidate an unapplied change of capture source.
        return !m.pid&&(!m.rate.open||m.rate.source==m.source)&&fg&&detector.engineWindow(fg.pid,fg.hwnd);
    }
    void tick() {
        if(m.exporting&&!menuUp&&(closing!=Exit::None||IsWindowEnabled(mainWin))&&saving.ready()){
            finishExport();return;
        }
        if(closing==Exit::Saving)return;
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
                if(pawnTest){m.editor.scrollList(10);syncSensors();redraw();}else editorAction(SensorEditor::Back);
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
                editorAction(SensorEditor::Back);
            }
        }
#endif
        if(finishing){
            uint64_t freq=0,gen=0;bool lost=false;
            if(pm.takeFinal(submissions,freq,gen,lost)){
                for(const auto& event:submissions)receiveFrame(event,freq,gen);
                const bool manual=!exitedAt;
                auto reason=manual?Notice{L"已停止，保留本次数据。",L"Capture stopped. Your data is available to export."}:gameClosed();
                if(lost)reason=Notice{L"已停止。跟踪期间系统报告丢失事件，结果仅供参考。",L"Capture stopped. Windows reported lost events, so results may be incomplete."};
                end(reason,manual);
                auto next=std::exchange(switchAfterStop,DWORD{});
                if(closing==Exit::Drain)finishClose();
                else if(next)start(next,false);
            }
            return;
        }
        if(m.native())pollEmbedded(now);
        if(!m.native()){
            if(now>=checkWindow){
                checkWindow=now+225;
                HWND fg=foreground();
                auto candidate=autoCandidate(fg,now);
                HWND h=candidate.hwnd;DWORD pid=candidate.pid;
                if(!m.pid){
                    syncPump(pid&&pid!=GetCurrentProcessId()&&pid!=blocked&&pid!=lastIdlePid);
                    lastIdlePid=pid;
                }
                if(!pid||pid==m.pid||pid==GetCurrentProcessId()||pid==blocked){
                    rtss.resetAuto();scan.ready(0,nullptr,now);
                }else if(m.rtssSource()&&rtss.isGame(pid,h)){
                    start(pid,true);
                }else if(h==fg&&m.limited&&m.needAccess&&m.prefs.hasHardware()&&detector.engineWindow(pid,h)){
                    // Without a frame source, hardware-only activation still
                    // needs a real foreground engine window.
                    if(scan.ready(pid,h,now))start(pid,true);
                }else scan.ready(0,nullptr,now);
            }
            if(m.pid&&m.rtssSource()){
                readRtss();
                bool lost=!warning.empty()||discontinuity;
                if(m.frameLost!=lost){m.frameLost=lost;nextDraw=0;}
                if(m.limited&&m.fallback&&!warning.empty())warning=Notice{L"暂未收到 RTSS 帧数据，当前仅显示可用的硬件读数。",L"No frames from RTSS yet. Showing available sensors only."};
            }
        }
        if(!m.pid)return;
        if(now>=nextCheck){
            nextCheck=now+1000;
            if(!process)process=OpenProcess(SYNCHRONIZE,FALSE,m.pid);
            if(process?WaitForSingleObject(process,0)==WAIT_OBJECT_0:GetLastError()==ERROR_INVALID_PARAMETER){
                // Keep the normal delivery grace period, then collect events
                // flushed by Stop before taking the automatic CSV snapshot.
                if(!m.native()||exitedAt){
                    if(!beginDrain())end(gameClosed());
                    return;
                }
                exitedAt=now;nextCheck=now+1250;
            }
        }
        update();
    }
    void elevated(){
        if(m.pid||!m.limited||m.exporting)return;
#ifndef FRAMELITE_TEST
        menuUp=true;
        DWORD error=startup::request(mainWin,forcedStandalone);
        menuUp=false;
        if(!error){DestroyWindow(mainWin);return;}
        m.accessError=error;
        status(error==ERROR_CANCELLED?Notice{L"已取消授权，继续以普通权限运行。",L"Elevation canceled. Continuing in standard mode."}:
               Notice{L"未能获得管理员权限（Windows 错误 %lu），保持普通权限。",L"Elevation failed (Windows error %lu). Continuing in standard mode.",error});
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
        auto result=uiMessage(mainWin,body,L"FrameLite",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
        menuUp=false;
        return result==IDYES;
    }
    void accessInfo(){
        if(!m.limited){
            uiMessage(mainWin,tr(L"当前已使用管理员权限。\n\n已启用全部勾选项，实际读数仍取决于硬件、驱动及系统策略。",L"FrameLite is running as administrator.\n\nAll selected metrics are enabled. Readings depend on hardware, drivers and system policies."),
                        tr(L"采集权限",L"Capture permissions"),MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(m.pid){
            uiMessage(mainWin,tr(L"当前使用普通权限。停止监控并保存所需的记录后，可以重新申请管理员权限。",L"FrameLite is running in standard mode. Stop monitoring and export any data you want to keep before requesting administrator access."),
                        tr(L"采集权限",L"Capture permissions"),MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(m.rate.open&&m.rate.changed(m.prefs.refresh,m.source,m.period)){
            uiMessage(mainWin,tr(L"请先应用或取消未保存的设置，再申请管理员权限。",L"Apply or cancel your changes before requesting administrator access."),tr(L"采集权限",L"Capture permissions"),MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(m.exporting){
            uiMessage(mainWin,tr(L"请等当前记录导出完成，再申请管理员权限。",L"Wait for the export to finish before requesting administrator access."),tr(L"采集权限",L"Capture permissions"),MB_OK|MB_ICONINFORMATION);
            return;
        }
        if((unsaved()||m.exportFailed||saving.pending())&&
           !ask(tr(L"重启会清除未导出的记录。是否继续申请管理员权限？",L"Restarting will discard unexported frames. Request administrator access anyway?")))return;
        elevated();
    }
    void menuTarget(){
        std::vector<Item> items;
        EnumWindows(listWindow,reinterpret_cast<LPARAM>(&items));
        std::sort(items.begin(),items.end(),[](const auto& a,const auto& b){return _wcsicmp(a.name.c_str(),b.name.c_str())<0;});
        std::vector<Text> labels{tr(L"自动识别前台游戏",L"Detect the foreground game automatically")};
        int active=m.automatic?0:-1;
        for(auto& t:items){
            labels.push_back(t.name+fmt(L"    ·    %lu",t.pid));
            if(!m.automatic&&t.pid==m.selected)active=int(labels.size())-1;
        }
        std::vector<const wchar_t*> names;for(auto& s:labels)names.push_back(s.c_str());
        int i=choose(m.box(Target),names.data(),int(names.size()),active);
        if(i<0)return;
        if(!i){
            if(!m.automatic)action(Auto);
            return;
        }
        auto pid=items[i-1].pid;
        if(m.pid&&pid!=m.pid){
            if(!ask(tr(L"切换游戏并开始新一段统计吗？上一段可在「采集设置」中导出，直到再次切换或退出。",L"Start a new capture for this game? The previous one remains available under Capture until you switch again or exit.")))return;
            if(m.pid){
                m.automatic=false;following=false;
                stopManual();
                if(finishing){switchAfterStop=pid;return;}
            }
        }
        m.automatic=false;following=false;
        select(pid);dropTrial();
        if(!m.pid)start(pid,false);
        redraw();
    }
    bool unsaved()const{
        return (stats&&stats->dirty())||(previous&&previous->dirty());
    }
    void redrawExport(){
        if(m.rate.open)dirty({0,60,m.page.w,62});
        else if(!m.editor.open)redraw(AutoExport);
    }
    void toggleEndExport(){
        auto prefs=m.prefs;
        prefs.exportOnEnd=!prefs.exportOnEnd;
        if(!savePrefs(prefs))return;
        animationFrom=m.exportSlide>=0?m.exportSlide:(m.prefs.exportOnEnd?100:0);
        m.prefs.exportOnEnd=m.available.exportOnEnd=prefs.exportOnEnd;
        m.exportSaved=false;
        KillTimer(mainWin,exportNoticeId);
        KillTimer(mainWin,exportAnimationId);
        m.exportSlide=-1;
        BOOL animate=FALSE;
        if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0)&&animate&&
           !IsIconic(mainWin)&&SetTimer(mainWin,exportAnimationId,16,nullptr)){
            animationStart=GetTickCount64();
            m.exportSlide=animationFrom;
        }
        redrawExport();
    }
    void advanceExportSwitch(){
        auto elapsed=GetTickCount64()-animationStart;
        if(elapsed>=160||m.tab()!=Home||IsIconic(mainWin)){
            m.exportSlide=-1;
            KillTimer(mainWin,exportAnimationId);
        }else{
            double t=elapsed/160.;
            double smooth=t*t*(3.-2.*t);
            m.exportSlide=animationFrom+int(std::lround(((m.prefs.exportOnEnd?100:0)-animationFrom)*smooth));
        }
        if(m.tab()==Home)dirty(m.box(AutoExport));
    }
    void exportError(DWORD code){
        m.exporting=false;m.exportFailed=true;m.exportSaved=false;
        syncPump();
        closing=Exit::None;
        EnableWindow(mainWin,TRUE);
        redraw();
        const auto message=fmt(tr(
            L"未能保存记录（Windows 错误 %lu）。请检查 reports 文件夹和磁盘空间，然后在「采集设置」重试导出。",
            L"Could not save the capture (Windows error %lu). Check the reports folder and free space, then retry under Capture."),code);
        uiMessage(mainWin,message.c_str(),tr(L"导出失败 · 保留在内存中",L"Export failed · Capture kept in memory"),MB_OK|MB_ICONWARNING);
    }
    void beginExport(Capture* selected,bool automatic){
        try{
            if(selected)saving.enqueue(*selected,automatic);
            else saving.resume(); // explicit retry of the retained snapshot
            m.exporting=saving.busy();
            syncPump();
            if(m.exporting){m.exportFailed=false;m.exportSaved=false;}
            redrawExport();
        }catch(...){exportError(ERROR_NOT_ENOUGH_MEMORY);}
    }
    void exportAtEnd(){
        if(m.prefs.exportOnEnd&&stats&&stats->dirty())beginExport(stats.get(),true);
    }
    void finishExport(){
        DWORD error=0;
        try{error=saving.complete(stats.get(),previous.get());}
        catch(...){error=ERROR_NOT_ENOUGH_MEMORY;}
        if(error){exportError(error);return;}
        m.exporting=saving.busy();
        if(m.exporting)return;
        if(closing==Exit::Saving){DestroyWindow(mainWin);return;}
        syncPump();
        // Successful background exports must not steal focus from a game.
        m.exportSaved=SetTimer(mainWin,exportNoticeId,2400,nullptr)!=0;
        redrawExport();
    }
    void finishClose(){
        if(closing!=Exit::Drain)return;
        if(m.exporting){closing=Exit::Saving;return;}
        DestroyWindow(mainWin);
    }
    void requestClose(){
        if(!ready||menuUp||closing!=Exit::None||!IsWindowEnabled(mainWin))return;
#ifdef FRAMELITE_TEST
        if(!refreshUiTest){DestroyWindow(mainWin);return;}
#endif
        if(m.editor.open)commitOverlay();
        if(m.rate.open&&m.rate.changed(m.prefs.refresh,m.source,m.period)){
            navigate(Home,true);
            if(m.editor.open||m.rate.open)return;
        }
        // Only a failed write needs a separate decision. The normal close
        // path follows the saved switch and never asks for export consent.
        if(m.exportFailed&&saving.pending()){
            menuUp=true;
            int result=uiMessage(mainWin,tr(
                L"上次导出失败，退出前要重试吗？\n\n选「否」会丢弃所有未保存的记录，包括当前采集。选「取消」可返回程序。",
                L"Retry the failed export before exiting?\n\nNo discards all unsaved data, including any active capture. Cancel returns to FrameLite."),
                L"FrameLite",MB_YESNOCANCEL|MB_DEFBUTTON3|MB_ICONWARNING);
            menuUp=false;
            if(result==IDNO){DestroyWindow(mainWin);return;}
            if(result!=IDYES)return;
            beginExport(nullptr,false);
            if(m.exportFailed)return;
        }else if(m.exportFailed&&
                 !ask(tr(L"未能导出记录。确定丢弃未保存的记录并退出吗？",L"Export failed. Discard unsaved data and exit?"))){
            return;
        }
        closing=Exit::Drain;
        EnableWindow(mainWin,FALSE);
        if(m.pid&&m.prefs.exportOnEnd){
            if(!finishing)stopManual();
            if(finishing)return; // consume the last ETW buffer before snapshotting
        }
        finishClose();
    }
    void exportSelection(){
        if(m.exporting||finishing)return;
        if(m.exportFailed&&saving.pending()){beginExport(nullptr,false);return;}
        auto* selected=stats.get();
        if(previous){
            Text a=tr(L"当前记录    ",L"Current capture    ")+m.name,b=tr(L"上一段    ",L"Previous capture    ")+m.previousName;
            const wchar_t* labels[]={a.c_str(),b.c_str()};
            auto box=RefreshPanel::box(RefreshPanel::ExportNow,m.page.w,m.page.h);
            int i=selected&&selected->hasFrames()?choose({box.x,box.y,box.w,box.h},labels,2):1;
            if(i<0)return;
            if(i==1)selected=previous.get();
        }
        if(selected&&selected->hasFrames())beginExport(selected,false);
    }
    void captionSkin(){
        // Keep the real system frame and caption buttons. Older Windows
        // versions without caption colors keep their native title bar.
        auto colors=WindowPalette::forSkin(m.prefs.windowSkin);
        BOOL darkTitle=colors.night;
        DwmSetWindowAttribute(mainWin,20,&darkTitle,sizeof(darkTitle));
#ifdef DWMWA_COLOR_DEFAULT
        COLORREF surface=colors.custom?colors.bg:DWMWA_COLOR_DEFAULT;
        COLORREF title=colors.custom?colors.ink:DWMWA_COLOR_DEFAULT;
        DwmSetWindowAttribute(mainWin,DWMWA_CAPTION_COLOR,&surface,sizeof(surface));
        DwmSetWindowAttribute(mainWin,DWMWA_TEXT_COLOR,&title,sizeof(title));
#endif
    }
    void openSkins(){
        m.skin.begin();
        showEdits();
        m.chart=m.focus=m.hover=-1;
        m.rate.hover=m.editor.hover=m.editor.appearance.hover=-1;
        m.editor.appearance.inspectX=-1;
        SetFocus(mainWin);
        redraw();
    }
    void closeSkins(){
        if(!m.skin.open)return;
        m.skin={};
        showEdits();
        if(GetCapture()==mainWin)ReleaseCapture();
        redraw();
    }
    bool skinMessage(UINT msg,WPARAM wp,LPARAM lp){
        using P=SkinPicker;
        auto& picker=m.skin;
        auto hit=[&]{return P::hit(panelView.logical(GET_X_LPARAM(lp))+W-m.page.w,panelView.logical(GET_Y_LPARAM(lp)));};
        auto mark=[&](int id){if(id>=0)dirty(m.page.skinBox(P::controls[id]));};
        auto chooseSkin=[&](int id){
            if(id==P::Close){closeSkins();return;}
            auto prefs=m.prefs;
            picker.choose(id,prefs);
            bool window=prefs.windowSkin!=m.prefs.windowSkin;
            bool overlay=prefs.style.skin!=m.prefs.style.skin;
            if(window||overlay){
                // A skin selection must never submit the Capture page's fields.
                if(!savePrefs(prefs))return;
                for(auto* p:{&m.prefs,&m.available,&m.editor.draft}){
                    p->windowSkin=prefs.windowSkin;
                    p->style.skin=prefs.style.skin;
                }
                if(window)captionSkin();
                if(overlay&&IsWindowVisible(hud))queueHud();
                redraw();
            }else dirty(m.page.skinBox(P::panelBox));
        };
        switch(msg){
        case WM_MOUSEMOVE:case WM_MOUSELEAVE:{
            int id=msg==WM_MOUSEMOVE?hit():-1;
            if(id!=picker.hover){mark(std::exchange(picker.hover,id));mark(id);}
            return true;
        }
        case WM_LBUTTONDOWN:{
            int x=panelView.logical(GET_X_LPARAM(lp)),y=panelView.logical(GET_Y_LPARAM(lp));
            if(!P::panelBox.contains(x+W-m.page.w,y)){closeSkins();return true;}
            mark(std::exchange(picker.focus,-1));
            picker.pressed=hit();
            if(picker.pressed>=0){SetCapture(mainWin);mark(picker.pressed);}
            return true;
        }
        case WM_LBUTTONUP:{
            int id=std::exchange(picker.pressed,-1);
            if(GetCapture()==mainWin)ReleaseCapture();
            mark(id);
            if(id>=0&&id==hit())chooseSkin(id);
            return true;
        }
        case WM_CAPTURECHANGED:mark(std::exchange(picker.pressed,-1));return true;
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE)closeSkins();
            else if(wp==VK_TAB){
                mark(picker.focus);
                bool back=GetKeyState(VK_SHIFT)<0;
                picker.focus=(picker.focus<0?(back?P::Count-1:0):
                              (picker.focus+P::Count+(back?-1:1))%P::Count);
                mark(picker.focus);
            }else if(wp==VK_LEFT||wp==VK_RIGHT||wp==VK_UP||wp==VK_DOWN){
                mark(picker.focus);
                int current=picker.target==P::Hud?int(m.prefs.style.skin):int(m.prefs.windowSkin);
                picker.focus=current^(wp==VK_LEFT||wp==VK_RIGHT?1:2);
                chooseSkin(picker.focus);
            }else if(wp==VK_RETURN||wp==VK_SPACE){
                chooseSkin(picker.focus<0?int(P::Close):picker.focus);
            }
            return true;
        case WM_MOUSEWHEEL:case WM_RBUTTONDOWN:return true;
        case WM_COMMAND:
            if(HIWORD(wp)==EN_SETFOCUS)closeSkins();
            break;
        case WM_ACTIVATE:
            if(LOWORD(wp)==WA_INACTIVE)closeSkins();
            break;
        case WM_CANCELMODE:case WM_CLOSE:closeSkins();break;
        }
        return false;
    }
    void action(int i){
        if(i<0||!m.enabled(i)||menuUp||finishing||closing!=Exit::None)return;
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
        case Skins:openSkins();return;
        case Configure:openEditor();return;
        case EditItems:openEditor(false,-1,!m.prefs.frames.empty()||!m.prefs.order.empty());return;
        case EditStyle:openEditor(false,-1,false,true);return;
        case Refresh:case Source:openRates();return;
        case Access:accessInfo();return;
        case PrevHw:case NextHw:pageSensors(i==PrevHw?-1:1);return;
        case Auto:
            m.automatic=!m.automatic;blocked=0;rtss.resetAuto();scan={};
            if(m.pid)following=m.automatic;
            if(!m.automatic){launchHint={};dropTrial();}
            if(!m.pid&&!m.needAccess)status(m.automatic?Notice{L"如需指定游戏，请点击「手动选择游戏」。",L"Choose Select game to monitor a specific process."}:Notice{L"请在左上角选择要监控的游戏进程。",L"Select the game process in the upper left to begin monitoring."});
            break;
        case Target:menuTarget();return;
        case Toggle:
            if(m.pid)stopManual();
            else if(!m.selected)menuTarget();
            else start(m.selected,m.automatic);
            return;
        case Reset:
            if(!ask(tr(L"清零当前帧率记录并继续采集吗？清零后无法导出本段数据。",L"Reset the current capture and keep monitoring? You will lose all frames in this capture."))||!m.pid)return;
            stats->clear();stats->rtss=m.rtssSource();m.axis={};discontinuity=false;m.started=GetTickCount64();m.duration=0;
            if(m.native()){current.begin(m.pid);configureChannels();}else if(m.rtssSource())rtss.begin(false);
            break;
        case Overlay:{
            auto prefs=m.prefs;prefs.hudVisible=!prefs.hudVisible;
            if(!savePrefs(prefs))return;
            m.prefs.hudVisible=m.available.hudVisible=m.editor.draft.hudVisible=prefs.hudVisible;
            break;
        }
        case Sensors:{
            if(m.prefs.order.empty()){openEditor(true);return;}
            auto prefs=m.prefs;prefs.enabled=!prefs.enabled;
            if(!persist(prefs))return;
            syncSensors();break;
        }
        case AutoExport:toggleEndExport();return;
        default:return;
        }
        update(true);redraw();
    }
    void navigate(int id,bool exiting=false){
        if(id==m.tab())return;
        if(id==Overlay||id==Skins){action(id);return;}
        if(m.editor.open)editorAction(SensorEditor::Back);
        if(m.rate.open){
            bool changed=m.rate.changed(m.prefs.refresh,m.source,m.period);
            int answer=changed?uiMessage(mainWin,exiting?
                tr(L"关闭前要应用设置吗？\n\n「是」保存修改，「否」放弃修改，「取消」继续编辑。",L"Apply settings before closing?\n\nYes saves changes. No discards them. Cancel returns to editing."):
                tr(L"切换页面前要应用修改吗？\n\n「是」保存修改，「否」放弃修改，「取消」继续编辑。",L"Apply changes before switching tabs?\n\nYes saves changes. No discards them. Cancel returns to editing."),
                L"FrameLite",MB_YESNOCANCEL|MB_ICONQUESTION|MB_DEFBUTTON3):IDNO;
            if(answer==IDCANCEL)return;
            rateAction(answer==IDYES?RefreshPanel::ApplyRates:RefreshPanel::CancelRates);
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
        if(m.box(Skins).contains(x,y))return Skins;
        for(int i=Home;i<=Overlay;++i)if(m.box(i).contains(x,y))return i;
        return -1;
    }
    int mainHit(LPARAM lp)const{return m.hit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)));}
    void chartHover(int j){
        if(m.chart==j)return;
        m.chart=j;auto b=m.page.chart();dirty({b.x-10,b.y-6,b.w+70,b.h+12});
    }
    HCURSOR cursorFor(POINT pt)const{
        int x=panelView.logical(pt.x),y=panelView.logical(pt.y);
        if(m.skin.open)return LoadCursorW(nullptr,SkinPicker::hit(x+W-m.page.w,y)>=0||m.box(Skins).contains(x,y)?IDC_HAND:IDC_ARROW);
        if(headHit(x,y)>=0)return LoadCursorW(nullptr,IDC_HAND);
        if(m.rate.open){
            if(m.rateEnabled(RefreshPanel::hit(x,y,m.page.w,m.page.h)))return LoadCursorW(nullptr,IDC_HAND);
        }else if(m.editor.open){
            if(m.page.sectionAt(x,y)>=0)return LoadCursorW(nullptr,IDC_HAND);
            auto local=editorPoint(pt.x,pt.y);
            x=local.x;y=local.y;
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
            if(wp==22)return sourceHelpCalls;
            if(wp==23){
                // Exercise the real layered window during one simulated capture.
                // A long refresh deadline must not delay an editor click.
                DWORD mask=0;
                if(m.pid||stats||m.tab()!=Home||IsWindowVisible(hud)||!m.prefs.hasHardware()||
                   m.prefs.singleRow||FAILED(DwmGetWindowAttribute(hud,DWMWA_CLOAKED,&mask,sizeof(mask)))||
                   !(mask&DWM_CLOAKED_APP))return 0;
                auto saved=m;auto oldProbe=probe;auto target=hudTarget;auto deadline=nextDraw;
                m.pid=GetCurrentProcessId();m.started=GetTickCount64();
                probe=h;hudTarget={};m.r.count=m.r.game.count=1;m.r.game.fps=150;m.r.stale=false;
                m.editor.begin(m.prefs);update(true);
                RECT grouped{},strip{},restored{};
                bool ok=IsWindowVisible(hud)&&GetWindowRect(hud,&grouped);
                nextDraw=GetTickCount64()+60000;
                editorAction(SensorEditor::SingleRow);
                ok=ok&&m.editor.open&&m.prefs.singleRow&&GetWindowRect(hud,&strip)&&
                   strip.bottom-strip.top<grouped.bottom-grouped.top&&strip.right-strip.left>grouped.right-grouped.left;
                editorAction(SensorEditor::Two+saved.prefs.columns-2);
                ok=ok&&m.editor.open&&m.prefs.encode()==saved.prefs.encode()&&
                   GetWindowRect(hud,&restored)&&EqualRect(&grouped,&restored);
                ShowWindow(hud,SW_HIDE);m=std::move(saved);probe=oldProbe;hudTarget=target;nextDraw=deadline;
                redraw();return ok;
            }
            if(wp==21){
                RECT frame{};
                if(!GetWindowRect(h,&frame))return 0;
                SendMessageW(h,WM_SIZING,WMSZ_RIGHT,reinterpret_cast<LPARAM>(&frame));
                return 1;
            }
            if(wp==20){
                if(!lp)return MAKELONG(m.hardwarePeriod(),pumpActual);
                Model simulated=m;
                simulated.pid=lp==1?1:0;simulated.probing=lp==2;
                return MAKELONG(simulated.hardwarePeriod(),RefreshPrefs::pumpPeriod(100,simulated.idleHome(),false,false));
            }
            if(wp==0){UpdateWindow(h);return panelPaints;}
            if(wp==1)return panelBuffer.copies;
            if(wp==2)return panelBuffer.full;
            if(wp==3)return panelBuffer.differences(panelView,m,rateInputs);
            if(wp==7){
                wchar_t cue[64]{};
                return rateInputs[0]&&SendMessageW(rateInputs[0],EM_GETCUEBANNER,
                    reinterpret_cast<WPARAM>(cue),_countof(cue))&&!wcscmp(cue,searchCue());
            }
            if(wp==8||wp==9||wp==11){
                // Simulate valid frame intervals, with no trace, game or driver.
                if(m.pid||m.tab()!=Home)return 0;
                if(wp==9){previous=std::move(stats);m.previousName=m.name;}
                m.pid=GetCurrentProcessId();m.started=GetTickCount64();
                m.name=wp==11?L"ManualTest.exe":!m.prefs.exportOnEnd?L"DisabledTest.exe":
                       wp==8?L"PreviousTest.exe":L"CurrentTest.exe";
                stats=std::make_unique<Capture>(++nextCapture,m.name,m.pid,wp==8?60:300,wp==8);
                if(wp==8)stats->add(7000);
                else {stats->add(4000);stats->add(5000);}
                if(wp==9){
                    SendMessageW(h,WM_CLOSE,0,0);
                    return 1;
                }
                end({},wp==11);
                return m.exporting==m.prefs.exportOnEnd;
            }
            if(wp==12)return m.exporting?2:m.exportFailed?-1:m.exportSaved?1:0;
            if(wp==13)return m.exportSlide;
            if(wp==15){
                // Step the real, cloaked layered HWND with a simulated clock.
                // Verify that the next text upload keeps the translated origin.
                DWORD cloak=0;
                if(m.pid||m.tab()!=Home||!m.prefs.oledShift||!hud||IsWindowVisible(hud)||
                   FAILED(DwmGetWindowAttribute(hud,DWMWA_CLOAKED,&cloak,sizeof(cloak)))||
                   !(cloak&DWM_CLOAKED_APP))return 0;
                auto saved=m;
                auto target=hudTarget;
                auto shift=hudShift;
                auto deadline=nextDraw;
                RECT mainBefore{},mainAfter{},base{},actual{};
                GetWindowRect(h,&mainBefore);
                hudShift={};hudTarget={};m.limited=false;m.prefs.hudVisible=true;
                m.prefs.frames={FpsNow,Fps1,Fps01};m.prefs.enabled=false;
                m.prefs.style.x=500;m.prefs.style.y=500;m.prefs.style.size=13;
                m.r.count=1;m.r.game={150,150,88,64,6.67};m.r.stale=false;
                drawHud(h);
                auto before=hudPaints;
                bool ok=IsWindowVisible(hud)&&GetWindowRect(hud,&base);
                const auto home=m.prefs.encode();
                constexpr auto step=PixelShift::interval;
                shiftHud(10,true);
                shiftHud(10+step-1,true);
                ok=ok&&GetWindowRect(hud,&actual)&&EqualRect(&base,&actual);
                for(unsigned n=1;n<=PixelShift::steps;++n){
                    shiftHud(10+step*n,true);
                    auto expected=base;
                    auto delta=hudShift.offset();
                    OffsetRect(&expected,delta.x,delta.y);
                    ok=ok&&GetWindowRect(hud,&actual)&&EqualRect(&actual,&expected);
                }
                ok=ok&&hudPaints==before&&nextDraw==deadline&&m.prefs.encode()==home;
                shiftHud(10+step*(PixelShift::steps+1),true);
                ok=ok&&submitHud()&&GetWindowRect(hud,&actual)&&actual.left==base.left+1&&
                   SendMessageW(hud,WM_NCHITTEST,0,0)==HTTRANSPARENT;
                m.prefs.oledShift=false;
                shiftHud(11+step*(PixelShift::steps+1),true);
                ok=ok&&GetWindowRect(hud,&actual)&&EqualRect(&base,&actual)&&
                   GetWindowRect(h,&mainAfter)&&EqualRect(&mainBefore,&mainAfter);
                ShowWindow(hud,SW_HIDE);
                m=std::move(saved);hudTarget=target;hudShift=shift;
                return ok;
            }
            if(wp==14){
                // Drive the production visibility transitions with the cloaked
                // test HWND as the game. No real focus or desktop changes.
                DWORD mask=0;
                if(m.pid||stats||m.tab()!=Home||!hud||IsWindowVisible(hud)||
                   FAILED(DwmGetWindowAttribute(hud,DWMWA_CLOAKED,&mask,sizeof(mask)))||
                   !(mask&DWM_CLOAKED_APP))return 0;
                auto saved=m;
                auto oldProbe=probe;
                auto oldDeadline=nextDraw;
                auto oldTarget=hudTarget;
                m.pid=GetCurrentProcessId();m.started=GetTickCount64();
                m.prefs.frames={FpsNow};m.prefs.enabled=false;m.prefs.refresh.displayMs=0;
                m.prefs.keepOverlay=false;m.prefs.hudVisible=true;m.limited=false;
                m.r.count=m.r.game.count=1;m.r.game.fps=150;m.r.stale=false;hudTarget={};
                auto show=[&](HWND fg){
                    probe=fg;nextDraw=GetTickCount64()+60000;
                    update();
                    return IsWindowVisible(hud)!=FALSE;
                };
                RECT a{},b{};
                bool ok=show(h)&&GetWindowRect(hud,&a)&&!show(nullptr)&&show(h);
                m.prefs.keepOverlay=true;
                ok=ok&&show(nullptr)&&m.desktop&&GetWindowRect(hud,&b)&&EqualRect(&a,&b);
                auto desktop=GetDesktopWindow();
                ok=ok&&show(desktop)&&hudTarget.game()==h&&GetWindowRect(hud,&b)&&EqualRect(&a,&b);
                unsigned before=hudPaints;
                m.r.game.fps=90;update(true);
                MSG repaint{};
                if(PeekMessageW(&repaint,hud,WM_PRESENT_HUD,WM_PRESENT_HUD,PM_REMOVE))DispatchMessageW(&repaint);
                ok=ok&&hudPaints>before&&IsWindowVisible(hud)&&
                   SendMessageW(hud,WM_NCHITTEST,0,0)==HTTRANSPARENT&&
                   SendMessageW(hud,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE;
                before=hudPaints;
                SendMessageW(h,WM_DISPLAYCHANGE,0,0);
                ok=ok&&show(desktop)&&hudPaints>before;
                ShowWindow(hud,SW_HIDE);
                ok=ok&&show(desktop); // external hide must recover before next refresh
                m.prefs.hudVisible=false;ok=ok&&!show(nullptr);
                hudTarget={}; // manual selection with the dashboard still in front
                m.prefs.hudVisible=true;ok=ok&&show(nullptr);
                m.prefs.frames.clear();ok=ok&&!show(nullptr);
                m.prefs.frames={FpsNow};m.prefs.keepOverlay=false;
                ok=ok&&!show(nullptr)&&show(h)&&!show(nullptr);
                ShowWindow(hud,SW_HIDE);
                m=std::move(saved);probe=oldProbe;nextDraw=oldDeadline;hudTarget=oldTarget;
                redraw();return ok;
            }
            if(wp==10){
                BOOL hidden=FALSE;
                if(!hud||m.pid||m.tab()!=Home||!m.prefs.singleRow||!m.prefs.hasHardware()||
                   FAILED(DwmGetWindowAttribute(hud,14,&hidden,sizeof(hidden)))||!(hidden&1))return 0;
                auto saved=m.prefs;
                m.prefs.frames={FpsNow,Fps1,Fps01,FpsAverage,FrameMs,LongestMs};
                m.prefs.order={GpuTemp,GpuLoad,GpuWatts,VramUsed,GpuFreq,GpuVolts,CpuTemp,CpuFreq,CpuWatts,CpuLoad,CpuVolts,RamUsed};
                auto& style=m.prefs.style;
                style.x=500;style.y=0;style.size=24;style.inset=10;
                drawHud(h);
                RECT r{};GetWindowRect(hud,&r);
                MONITORINFO mi{};mi.cbSize=sizeof(mi);
                GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi);
                int dpi=GetDpiForWindow(hud),pad=MulDiv(style.inset,dpi,96);
                int width=mi.rcMonitor.right-mi.rcMonitor.left-2*pad;
                int scale=m.prefs.fitDpi(dpi,width,mi.rcMonitor.bottom-mi.rcMonitor.top-2*pad);
                bool fits=IsWindowVisible(hud)&&r.left>=mi.rcMonitor.left+pad&&r.right<=mi.rcMonitor.right-pad&&
                    r.top==mi.rcMonitor.top+pad&&r.bottom-r.top==MulDiv(36,scale,96)&&
                    r.right-r.left==MulDiv(m.prefs.hudWidth(),scale,96)&&
                    SendMessageW(hud,WM_NCHITTEST,0,0)==HTTRANSPARENT;
                ShowWindow(hud,SW_HIDE);m.prefs=saved;
                return fits?MAKELONG(r.right-r.left,r.bottom-r.top):0;
            }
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
            if(IsWindowVisible(hud)){
                bool allowed=hudAllowed(owner(foreground())==m.pid);
#ifdef FRAMELITE_TEST
                if(refreshUiTest&&!m.pid)allowed=m.prefs.hudVisible;
#endif
                if(!allowed||!m.output().hasOverlay()||!submitHud(false))ShowWindow(hud,SW_HIDE);
            }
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
            if(msg==WM_DPICHANGED||msg==WM_DISPLAYCHANGE)hudTarget.changed=true;
            if(msg==WM_SHOWWINDOW&&!wp){
                hudShift.advance(GetTickCount64(),m.prefs.oledShift,false);
                hudView.dropHud();
            }
            return DefWindowProcW(h,msg,wp,lp);
        }
        // Handle the cursor before WM_MOUSEMOVE. Let child edits use their own
        // text cursor and Windows handle non-client areas such as the title bar.
        if(msg==WM_NCHITTEST&&!m.skin.open){
            auto result=DefWindowProcW(h,msg,wp,lp);
            if(result!=HTCLIENT)return result;
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(h,&pt);
            int x=panelView.logical(pt.x),y=panelView.logical(pt.y);
            return y<60&&headHit(x,y)<0?HTCAPTION:HTCLIENT;
        }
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
        if(m.skin.open&&skinMessage(msg,wp,lp))return 0;
        if(msg==WM_CTLCOLOREDIT){
            HDC dc=reinterpret_cast<HDC>(wp);
            auto colors=WindowPalette::forSkin(m.prefs.windowSkin);
            SetTextColor(dc,colors.ink);SetBkColor(dc,colors.bg);SetDCBrushColor(dc,colors.bg);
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
            auto hit=[&](){return RefreshPanel::hit(panelView.logical(GET_X_LPARAM(lp)),panelView.logical(GET_Y_LPARAM(lp)),m.page.w,m.page.h);};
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
                else for(int j=0;j<2;++j)if(RefreshPanel::field(j,m.page.w,m.page.h).contains(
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
            if(sectionMessage(h,msg,wp,lp))return 0;
            if(e.styling&&styleMessage(h,msg,wp,lp))return 0;
            auto pointer=editorPoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
            auto scrollBar=[&](bool begin){
                int y=editorPoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),0).y;
                if(begin?e.beginScrollBar(y):e.dragScrollBar(y)){
                    dirtyPane({24,136,310,486});dirtyPane(previewBox);
                }
            };
            auto hit=[&](){return e.hit(pointer.x,pointer.y);};
            switch(msg){
            case WM_COMMAND:
                if(LOWORD(wp)==312&&HIWORD(wp)==EN_CHANGE&&!writingRates){
                    wchar_t q[82]{};GetWindowTextW(rateInputs[0],q,_countof(q));
                    e.filter(q);syncSensors();redraw();
                }
                return 0;
            case WM_MOUSEMOVE:{
                if(editorPress==E::ScrollBar){scrollBar(false);return 0;}
                int i=hit();
                if(dragging&&!e.draft.singleRow&&e.isFrame()&&i>=E::Right&&i<E::HardwareRight&&e.pos(i)!=e.active){
                    e.moveTo(e.pos(i));dirtyOrder();
                }
                editorHover(i);return 0;
            }
            case WM_MOUSELEAVE:editorHover(-1);return 0;
            case WM_MOUSEWHEEL:{
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&p);
                int delta=GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1;
                auto local=editorPoint(p.x,p.y);
                if(m.page.compact()?!m.secondPane:local.x<345){e.scrollList(delta*3);syncSensors();}
                else e.scroll(delta*(e.draft.singleRow?1:2));
                redraw();return 0;
            }
            case WM_LBUTTONDOWN:
                editorPress=hit();dirtyEditor(std::exchange(e.focus,-1));
                if(editorPress>=0){SetFocus(h);SetCapture(h);}
                else if(E::field().contains(pointer.x,pointer.y))SetFocus(rateInputs[0]);
                if(editorPress==E::ScrollBar){editorHover(editorPress);scrollBar(true);return 0;}
                dragging=editorPress>=E::Right;
                if(dragging){
                    e.change(editorPress);dirtyOrder();
                }
                return 0;
            case WM_LBUTTONUP:{
                int pressed=editorPress;
                if(pressed==E::ScrollBar)scrollBar(false);
                editorPress=-1;dragging=false;
                if(GetCapture()==h)ReleaseCapture();
                if(pressed==E::ScrollBar){editorHover(hit());syncSensors();return 0;}
                // Variable-width fields and hardware groups can move the drop
                // target under the pointer. Reorder these only on release.
                int target=hit();
                bool frameDrop=e.draft.singleRow&&pressed>=E::Right&&pressed<E::HardwareRight&&
                               target>=E::Right&&target<E::HardwareRight;
                bool hardwareDrop=pressed>=E::HardwareRight&&target>=E::HardwareRight;
                if((frameDrop||hardwareDrop)&&e.pos(target)!=e.active){
                    e.moveTo(e.pos(target));e.hover=-1;dirtyOrder();
                }
                if(pressed>=E::Right)commitOverlay();
                else if(pressed>=0&&target==pressed)editorAction(pressed);
                return 0;
            }
            case WM_CAPTURECHANGED:
                if(editorPress==E::ScrollBar){editorHover(-1);syncSensors();}
                editorPress=-1;
                if(std::exchange(dragging,false))commitOverlay();
                return 0;
            case WM_KEYDOWN:
                if(wp==VK_ESCAPE)editorAction(E::Back);
                else if(wp==VK_TAB){do{e.tab(GetKeyState(VK_SHIFT)<0);}while(!editorControlVisible(e.box(e.focus)));redraw();}
                else if(wp==VK_RETURN||wp==VK_SPACE)editorAction(e.focus);
                else if(wp==VK_DELETE)editorAction(E::Remove);
                else if(wp==VK_UP||wp==VK_DOWN||(e.draft.singleRow&&(wp==VK_LEFT||wp==VK_RIGHT))){
                    int by=(wp==VK_UP||wp==VK_LEFT)?-1:1;
                    if(GetKeyState(VK_CONTROL)<0){e.moveTo(e.active+by);commitOverlay();}
                    else {e.active+=by;e.align();}
                    e.focus=-1;redraw();
                }
                return 0;
            }
        }
        switch(msg){
        case ForegroundWake::message:
            foregroundWake.received();
            if(ready&&closing==Exit::None){
                checkWindow=0;
                if(m.automatic||m.pid)tick();
            }
            return 0;
        case WM_ACTIVATE:
            if(ready&&LOWORD(wp)==WA_INACTIVE)foregroundWake.post();
            if(ready&&LOWORD(wp)!=WA_INACTIVE&&m.pid&&!IsIconic(h))update(true);
            break;
        case WM_DISPLAYCHANGE:case WM_DWMCOMPOSITIONCHANGED:
            // Recompute bounds and topmost placement on the next capture pump
            // even with a long display interval or a hardware-only overlay.
            hudTarget.changed=true;
            return 0;
        case WM_SAMPLE_READY:if(ready)sampleReady();return 0;
        case WM_TIMER:
            if(wp==exportAnimationId){advanceExportSwitch();return 0;}
            if(wp==exportNoticeId){
                KillTimer(h,exportNoticeId);m.exportSaved=false;redrawExport();return 0;
            }
            if(wp==displayId){
                KillTimer(mainWin,displayId);
                if(ready)update();
                return 0;
            }
            if(ready)tick();
            return 0;
        case WM_REFRESH_DATA:if(ready)tick();return 0;
        case WM_SIZING:panelView.resizing(true);break;
        case WM_EXITSIZEMOVE:panelView.resizing(false);redraw();break;
        case WM_GETMINMAXINFO:{
            int dpi=GetDpiForWindow(h);
            auto frame=outerSize(PageLayout::minWidth,PageLayout::minHeight,dpi);
            MONITORINFO mi{};mi.cbSize=sizeof(mi);
            if(GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi)){
                // Keep the last row of controls reachable on short displays.
                frame.cx=std::min(frame.cx,mi.rcWork.right-mi.rcWork.left);
                frame.cy=std::min(frame.cy,mi.rcWork.bottom-mi.rcWork.top);
            }
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={frame.cx,frame.cy};
            return 0;
        }
        case WM_SIZE:{
            bool minimized=wp==SIZE_MINIMIZED;
            if(minimized){panelBuffer.release();panelView.minimize();}
            else reflow();
            // Adjust polling only on minimize/restore, never for each pixel
            // of a border drag. Layout does not affect the game's HUD DPI.
            if(ready&&minimized!=wasMinimized){syncSensors();if(!minimized)update(true);}
            wasMinimized=minimized;
            return 0;
        }
        case WM_MOUSEMOVE:{
            int i=mainHit(lp);
            hover(i);
            int x=panelView.logical(GET_X_LPARAM(lp)),y=panelView.logical(GET_Y_LPARAM(lp));
            auto chart=m.page.chart();
            chartHover(m.framesReady()&&chart.contains(x,y)?std::clamp(MulDiv(x-49,119,chart.w-3),0,119):-1);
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
                do{m.focus=(m.focus+NumButtons+(GetKeyState(VK_SHIFT)<0?-1:1))%NumButtons;}while(!m.enabled(m.focus)||!m.box(m.focus).w||(m.focus==Access&&!m.accessButton())||((m.focus==NextHw||m.focus==PrevHw)&&m.hwPages()<2));
                redraw();return 0;
            }
            if(wp==VK_SPACE||wp==VK_RETURN){action(m.focus);return 0;}
            break;
        case WM_DPICHANGED:{
            hudTarget.changed=true;
            auto rc=reinterpret_cast<RECT*>(lp);
            panelBuffer.release();
            displayDpi=LOWORD(wp);
            SetWindowPos(h,nullptr,rc->left,rc->top,rc->right-rc->left,rc->bottom-rc->top,SWP_NOZORDER|SWP_NOACTIVATE);
            reflow();return 0;
        }
        case WM_CLOSE:requestClose();return 0;
        case WM_DESTROY:
            ready=false;foregroundWake.stop();
            if(rateFont){DeleteObject(rateFont);rateFont=nullptr;}
            KillTimer(h,tickId);KillTimer(h,displayId);
            KillTimer(h,exportAnimationId);KillTimer(h,exportNoticeId);
            if(process){CloseHandle(process);process=nullptr;}
            if(hud)DestroyWindow(hud);
            displayTrace.shutdown();pm.shutdown();rtss.close();sensors.stop();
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
    static constexpr DWORD windowStyle=WS_CLIPCHILDREN|WS_OVERLAPPEDWINDOW;
    static SIZE outerSize(int width,int height,int dpi){
        RECT r{0,0,MulDiv(width,dpi,96),MulDiv(height,dpi,96)};
        AdjustWindowRectExForDpi(&r,windowStyle,FALSE,0,dpi);
        return {r.right-r.left,r.bottom-r.top};
    }
    void reflow(){
        RECT r{};
        if(!GetClientRect(mainWin,&r)||!r.right||!r.bottom||IsIconic(mainWin))return;
        bool compact=m.page.compact();
        panelView.dpi(m.page.fit(r.right,r.bottom,displayDpi));
        if(compact!=m.page.compact()){
            m.editor.focus=m.editor.appearance.focus=-1;
            m.sectionDown=-1;
            if(GetFocus()==rateInputs[0]&&m.editor.open&&!m.editor.styling)m.secondPane=false;
        }
        m.hover=m.chart=m.sectionHot=m.rate.hover=m.editor.hover=-1;
        m.editor.appearance.hover=m.editor.appearance.inspectX=-1;
        if(m.rate.open&&rateInputs[0]&&rateInputs[1])layoutRateInputs();
        if(m.editor.open&&rateInputs[0])layoutSearch();
        showEdits();
        redraw();
    }
    void initialSize(){
        displayDpi=GetDpiForWindow(mainWin);
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(mainWin,MONITOR_DEFAULTTONEAREST),&mi);
        auto area=mi.rcWork;
        auto size=outerSize(W,H,displayDpi);
        size.cx=std::min(size.cx,area.right-area.left);
        size.cy=std::min(size.cy,area.bottom-area.top);
        SetWindowPos(mainWin,nullptr,(area.left+area.right-size.cx)/2,(area.top+area.bottom-size.cy)/2,
                     size.cx,size.cy,SWP_NOZORDER|SWP_NOACTIVATE);
        reflow();
    }
public:
    int run(HINSTANCE instance,int show,LPWSTR args) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        setLanguage(defaultLanguage());
#ifndef FRAMELITE_TEST
        (void)args;
        m.prefs=SensorPrefs::load();
        const auto options=startup::commandLine();
        startup::Instance ownerLock;
        const auto rc=ownerLock.acquire(options.handoff&&options.noElevate);
        if(rc){
            if(rc==ERROR_ALREADY_EXISTS||rc==ERROR_ACCESS_DENIED)startup::activate(windowClass);
            else uiMessage(nullptr,fmt(tr(L"无法检查已运行的实例（Windows 错误 %lu）。",L"Could not check whether FrameLite is running (Windows error %lu)."),rc).c_str(),L"FrameLite",MB_ICONERROR);
            return rc==ERROR_ALREADY_EXISTS?0:1;
        }
        // A running build from before the instance lock still owns its HUD.
        // Leave its capture intact when upgrading the executable in place.
        if(auto old=FindWindowW(windowClass,L"FrameLite   |   帧率监控")){
            DWORD cloaked=0;
            DwmGetWindowAttribute(old,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
            if(!cloaked){startup::activate(windowClass);return 0;}
        }
        const auto launch=startup::begin(options,startup::elevated(),[](bool standalone){
            return startup::request(nullptr,standalone);
        });
        if(launch.state==startup::State::HandedOff)return 0;
        m.limited=launch.state==startup::State::Standard;
        m.accessError=launch.error;
        forcedStandalone=options.standalone;
#else
        // Exercise both display languages in the cloaked test fixture on any host.
        bool zh=wcscmp(args,L"--refresh-test-zh")==0,en=wcscmp(args,L"--refresh-test-en")==0;
        refreshUiTest=zh||en||wcscmp(args,L"--refresh-test")==0;
        if(zh||en)setLanguage(languageFor(zh?0x0804:0x0409));
        if(refreshUiTest)m.prefs=SensorPrefs::load(L"build\\refresh-test.ini");
#endif
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&controls);
        WNDCLASSW wc{};
        wc.lpfnWndProc=proc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpszClassName=windowClass;
        if(!RegisterClassW(&wc))return 1;
        wc.lpszClassName=hudClass;
        if(!RegisterClassW(&wc))return 1;
        if(!CreateWindowExW(0,windowClass,windowTitle(),windowStyle,CW_USEDEFAULT,CW_USEDEFAULT,
                            640,480,nullptr,nullptr,instance,this))return 2;
        initialSize();
        captionSkin();
        hud=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED,
            hudClass,L"FrameLite HUD",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,this);
        if(!hud)return 3;
        // UpdateLayeredWindow provides the HUD alpha independently for every pixel.
#ifdef FRAMELITE_TEST
        BOOL yes=TRUE;
        probe=reinterpret_cast<HWND>(_wcstoui64(args,nullptr,10));
        if(!refreshUiTest)m.prefs.enabled=wcsstr(args,L"sensors")!=nullptr;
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
        if(refreshUiTest){
            m.automatic=false;probe=nullptr;editorTest=true;
            m.status=Notice{L"请在左上角选择要监控的游戏进程。",L"Select the game process in the upper left to begin monitoring."};
            m.period=m.prefs.period;m.source=m.prefs.source;
        }
        if((!refreshUiTest&&!IsWindow(probe)) || FAILED(DwmSetWindowAttribute(mainWin,13,&yes,sizeof(yes))) ||
            FAILED(DwmSetWindowAttribute(hud,13,&yes,sizeof(yes))))return 4;
        show=SW_SHOWNOACTIVATE;
#else
        m.period=m.prefs.period;m.source=m.prefs.source;
        if(forcedStandalone){
            m.source=1;m.status=Notice{L"内置 PresentMon · 等待前台游戏。无需启动 RTSS。",L"PresentMon is waiting for a game. RTSS is optional."};
        }
        if(m.source==2)m.status=Notice{L"等待 RTSS 共享帧数据，请保持 RTSS 运行。",L"Waiting for shared frame data. Keep RTSS running."};
        if(m.accessError==ERROR_CANCELLED)m.status=Notice{L"已取消管理员授权。可手动选择游戏，或在需要时重新授权。",L"Elevation canceled. Select a game manually or request access again."};
        else if(m.accessError)m.status=Notice{L"未能申请管理员权限（Windows 错误 %lu），已切换到普通权限。",L"Elevation failed (Windows error %lu). Continuing in standard mode.",m.accessError};
        refreshLayout(true);
        if(m.automatic)launchHint.begin(GameTarget::startupGame(),GetTickCount64());
#endif
        ready=true;
        ShowWindow(mainWin,show);
        syncSensors();
        UpdateWindow(mainWin);
        timer(250);
#ifndef FRAMELITE_TEST
        foregroundWake.begin(mainWin);
#else
        if(!refreshUiTest)PostMessageW(mainWin,WM_REFRESH_DATA,0,0);
#endif
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0){
            if(rateKey(msg))continue;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
#ifdef FRAMELITE_TEST
        if(refreshUiTest)return 0;
        // The probe always checks its injected stall, even when the user-facing
        // Longest frame metric is disabled. Query it once, after capture ends.
        if(stats)m.r.worstMs=stats->read(false,ReadOptions{false,true,false}).worstMs;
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
