// Included inside View. Both custom intervals are native, editable controls.
void drawRates(const Model& m){
    using R=RefreshPanel;
    const auto& r=m.rate;
    const bool recording=m.pid!=0;
    const bool modified=r.changed(m.prefs.refresh,m.source,m.period);
    constexpr COLORREF dim=RGB(135,150,166),warning=RGB(156,90,12);
    rect(0,60,W,H-60,canvas);
    text(tr(L"采集设置",L"Capture"),25,69,165,44,21,ink,1);
    auto noteExport=m.exportFailed?tr(L"写入失败，记录已保留。",L"Save failed. Your data is still available."):
        m.exporting?tr(L"正在保存帧记录…",L"Saving frame data…"):
        m.exportSaved?tr(L"CSV 和 JSON 已保存到 reports 文件夹。",L"CSV and JSON saved to the reports folder."):
        m.prefs.exportOnEnd?tr(L"监控结束时自动保存到 reports 文件夹。",L"Auto CSV is on. Captures are saved in reports."):
        tr(L"结束时不自动保存。可在此手动导出。",L"Auto CSV is off. You can export manually here.");
    text(noteExport,210,73,517,38,12,m.exportFailed?danger:m.exportSaved?accent:muted,0,DT_RIGHT);

    auto section=[&](int y,int height,int head,const wchar_t* title,const wchar_t* icon){
        sheet({25,y,850,height});
        roundBox(26,y+1,848,head-1,10,RGB(232,245,244));
        rect(26,y+head-10,848,10,RGB(232,245,244));
        text(icon,43,y,23,head,16,accent,3);
        text(title,69,y,200,head,13,ink,1);
    };
    auto row=[&](int cy,const wchar_t* name,const wchar_t* hint,int width){
        text(name,45,cy-22,width,23,14,ink,1);
        text(hint,45,cy+2,width,21,12,muted);
    };

    section(124,239,35,tr(L"帧率与记录",L"Frame rate and recording"),L"\uE7F4");
    rect(45,227,812,1,line);
    rect(45,295,812,1,line);
    row(193,tr(L"帧率来源",L"Frame source"),
        recording?tr(L"如需更换来源，请先停止监控。",L"Stop monitoring to change sources."):
        r.source==1?tr(L"使用内置 PresentMon 独立采集。",L"Capture frames with the built-in PresentMon collector."):
        r.source==2?tr(L"从正在运行的 RTSS 读取帧时间。",L"Read frame times from RTSS. Keep it running while you play."):
                    tr(L"优先使用内置采集，失败后尝试已运行的 RTSS。",L"Try PresentMon first, then RTSS if it is running."),472);
    row(261,m.limited?tr(L"采集权限 · 普通用户",L"Capture access · Standard user"):
                      tr(L"采集权限 · 管理员",L"Capture access · Administrator"),
        m.limited?(recording?tr(L"当前只显示可用读数。停止监控后可重新申请权限。",L"Only available readings are shown. Stop monitoring to request admin access."):
                             tr(L"当前只显示可用读数。管理员模式会恢复全部勾选项。",L"Only available readings are shown. Admin mode restores all selected metrics.")):
        m.needAccess?tr(L"已是管理员，但系统仍拒绝了帧率采集。可检查系统策略或改用 RTSS。",L"Windows blocked frame capture even with admin access. Check system policy or try RTSS."):
                     tr(L"已启用全部勾选项目，实际读数仍取决于驱动和硬件。",L"All selected metrics are enabled. Readings depend on your hardware and drivers."),645);
    row(329,tr(L"记录时长",L"Recording window"),
        tr(L"用于平均帧率、最长帧和 CSV 导出。",L"Applies to average FPS, longest frame and CSV exports."),496);

    section(381,236,44,tr(L"刷新间隔",L"Refresh intervals"),L"\uE823");
    rect(45,521,812,1,line);
    row(473,tr(L"帧率显示",L"FPS display"),tr(L"主面板和游戏内浮窗",L"Overview and overlay"),190);
    row(569,tr(L"硬件采样",L"Hardware sampling"),tr(L"仅轮询已选传感器",L"Selected sensors only"),190);
    for(int j=0;j<2;++j){
        auto b=R::field(j);
        rect(702,b.y+6,1,22,line);
        roundBox(b.x,b.y,b.w,b.h,6,bg,!r.value(j)?danger:line);
        text(L"ms",b.x+b.w+9,b.y,28,b.h,13,muted);
    }
    rect(25,636,850,1,line);
    const bool slow=r.value(0)>1000;
    const wchar_t* note=!r.value(0)?tr(L"帧率显示间隔请输入 100 至 60,000 之间的整数。",L"Enter a whole number from 100 to 60,000 ms for FPS display."):
        !r.value(1)?tr(L"硬件采样间隔请输入 250 至 60,000 之间的整数。",L"Enter a whole number from 250 to 60,000 ms for hardware sampling."):
        slow?tr(L"显示间隔超过 1 秒，可能错过短暂卡顿。仍会保留逐帧记录。",L"Updates over a second apart may hide brief stutters. Every frame is still recorded."):
        modified?tr(L"更改尚未应用。取消会放弃本页修改。",L"Unsaved changes. Cancel discards changes on this page."):
        tr(L"可直接输入毫秒数。调整刷新间隔不影响逐帧记录。",L"Enter a custom interval in milliseconds. Refresh settings do not affect frame capture.");
    text(note,26,650,604,34,12,!r.valid()?danger:slow?warning:muted);

    for(int i=0;i<R::RateControls;++i){
        if(i==R::Stop&&!recording)continue;
        auto b=R::box(i);
        RECT rc=bounds({b.x,b.y,b.w,b.h});
        if(!RectVisible(dc_,&rc))continue;
        const bool enabled=m.rateEnabled(i);
        const bool hot=enabled&&(r.hover==i||r.focus==i);
        auto fill=[&](COLORREF color,COLORREF border=CLR_INVALID){
            roundBox(b.x,b.y,b.w,b.h,6,color,border);
        };
        auto caption=[&](const Text& label,COLORREF color,int font=0,int size=13){
            text(label,b.x,b.y,b.w,b.h,size,color,font,DT_CENTER);
        };
        if(i<R::PresetCount||(i>=R::Period60&&i<=R::Period300)){
            bool interval=i<R::PresetCount;
            bool selected=interval?r.value(i>=R::HardwareFirst?1:0)==R::rates[i]:r.period==i-R::Period60;
            fill(selected?pale:hot?panel:bg,selected||hot?accent:line);
            unsigned ms=interval?R::rates[i]:unsigned(periods[i-R::Period60])*1000;
            caption(ms<1000?fmt(L"%u ms",ms):fmt(tr(L"%u 秒",L"%u s"),ms/1000),selected||hot?accent:ink,selected?1:0);
        }else if(i==R::ExportNow){
            control({b.x,b.y,b.w,b.h},m.exportFailed?tr(L"重试导出",L"Retry export"):
                    m.exporting?tr(L"导出中…",L"Saving…"):tr(L"立即导出",L"Export now"),hot,enabled,false,accent);
        }else if(i==R::PickSource){
            fill(!enabled?panel:hot?pale:bg,hot?accent:line);
            text(sourceLabel(r.source),b.x+12,b.y,b.w-48,b.h,13,enabled?ink:dim);
            chevron(b.x+b.w-17,b.y+b.h/2,enabled?muted:dim);
        }else if(i==R::Stop){
            if(hot)fill(RGB(253,239,235));
            rect(b.x+12,b.y+12,10,10,danger);
            text(tr(L"停止监控",L"Stop"),b.x+31,b.y,68,b.h,13,danger);
        }else if(i==R::Access){
            fill(hot?pale:bg,hot?accent:line);
            caption(m.limited&&!recording?tr(L"重新授权",L"Elevate"):tr(L"查看详情",L"Details"),hot?accent:ink);
        }else if(i==R::ApplyRates){
            fill(!r.valid()?dim:hot?RGB(0,96,82):accent);
            caption(tr(L"应用更改",L"Apply"),bg,1);
        }else if(i==R::ResetRates){
            if(hot)fill(bg);
            text(L"\uE72C",b.x+9,b.y,22,b.h,13,accent,3,DT_CENTER);
            text(tr(L"重置为 1 秒",L"Reset to 1 s"),b.x+35,b.y,b.w-38,b.h,13,accent);
        }else{
            fill(hot?panel:bg,line);
            caption(tr(L"取消",L"Cancel"),ink);
        }
        if(r.focus==i&&enabled)DrawFocusRect(dc_,&rc);
    }
}
