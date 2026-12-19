#include "sensor_editor.h"
#include "stats.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace fl;
static void standbyCadence(){
    using P=RefreshPrefs;
    assert(P::pumpPeriod(250,true,false,false)==500);
    assert(P::pumpPeriod(250,true,false,true)==360);
    assert(P::pumpPeriod(250,true,true,false)==250);
    assert(P::pumpPeriod(250,false,false,false)==250);
    assert(P::pumpPeriod(100,false,false,false)==100);
    for(unsigned requested:{250u,375u,1000u,4999u,5000u,5001u,60000u}){
        P r{375,requested};
        auto saved=r.encode();
        assert(r.hardwarePeriod(true)==(std::max)(requested,5000u));
        assert(r.hardwarePeriod(false)==requested);
        assert(r.display()==375&&r.encode()==saved);
    }
    std::puts("Standby: 5 s preview floor, 500 ms idle poll, 360 ms candidate and unchanged capture/export intervals passed.");
}
static void adaptiveCapturePage(){
    using R=RefreshPanel;
    auto overlap=[](RateBox a,RateBox b){
        return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;
    };
    for(int w:{600,667,869,870,900,1199,1200,1201,1557,2560}){
        for(int h:{600,700,833,921,922,927,928,1143,1440}){
            auto capture=R::card(0,w,h),refresh=R::card(1,w,h);
            assert(!overlap(capture,refresh));
            assert((capture.y==refresh.y)==(w>=1200));
            assert(refresh.y+refresh.h<h-64);
            auto help=R::box(R::Sources,w,h);
            assert(help.x>=capture.x+44+240&&help.x+help.w==capture.x+capture.w-11);
            assert(help.y>capture.y&&help.y+help.h<capture.y+R::heading(0,w,h));
            RateBox all[R::RateControls+2]{};
            for(int i=0;i<R::RateControls+2;++i){
                bool edit=i>=R::RateControls;
                auto b=all[i]=edit?R::field(i-R::RateControls,w,h):R::box(i,w,h);
                assert(b.x>=0&&b.y>=60&&b.w>=52&&b.h>=30&&b.x+b.w<=w&&b.y+b.h<=h);
                for(int j=0;j<i;++j)assert(!overlap(b,all[j]));
                int expected=edit?-1:i;
                assert(R::hit(b.x,b.y,w,h)==expected&&R::hit(b.x+b.w-1,b.y+b.h-1,w,h)==expected);
                if(i==R::CancelRates||i==R::ApplyRates||i==R::ExportNow)continue;
                auto card=edit||i<=R::ResetRates?refresh:capture;
                assert(card.contains(b.x,b.y)&&card.contains(b.x+b.w-1,b.y+b.h-1));
            }
            for(int row=0;row<2;++row)
                assert(R::field(row,w,h).y==R::box(row*6,w,h).y);
        }
    }
    std::puts("Capture page: card reflow, preset and native edit alignment, hit testing and control bounds passed.");
}
int main(){
    adaptiveCapturePage();
    standbyCadence();
    const std::string old="[Hardware]\r\nEnabled=1\r\nColumns=3\r\n"
        "Order=gpu.usage,gpu.temp,gpu.power,gpu.memory,cpu.usage,ram.used,cpu.clock,gpu.clock,gpu.fan,cpu.power\r\n"
        "\r\n[Frames]\r\nShowNote=1\r\nMetrics=fps,low1,low01\r\n";
    SensorPrefs initial=SensorPrefs::decode(old);
    assert(!initial.exportOnEnd&&!SensorPrefs::decode("ExportOnEnd=10\n").exportOnEnd);
    auto enabled=initial;enabled.exportOnEnd=true;
    auto loadedExport=SensorPrefs::decode(enabled.encode());
    assert(loadedExport.exportOnEnd&&loadedExport.encode()==enabled.encode());
    loadedExport.exportOnEnd=false;assert(loadedExport.encode()==initial.encode());
    assert(languageFor(0x0404)==Language::Chinese&&languageFor(0x0804)==Language::Chinese);
    assert(languageFor(0x0c04)==Language::Chinese&&languageFor(0x0409)==Language::English);
    assert(languageFor(0x1004)==Language::Chinese&&languageFor(0x1404)==Language::Chinese);
    assert(languageFor(0x0411)==Language::English&&languageFor(0x0407)==Language::English);
    assert(defaultLanguage()==languageFor(GetUserDefaultUILanguage()));
    assert(initial.encode().find("Language=")==std::string::npos);
    for(auto value:{"zh-CN","en","xx"})
        assert(SensorPrefs::decode(old+"[Interface]\r\nLanguage="+value+"\r\n").encode()==initial.encode());
    Notice message{L"显示 %lu ms · 采样 %lu ms",L"Display %lu ms · Sensors %lu ms",375,1750};
    setLanguage(Language::English);assert(message.text()==L"Display 375 ms · Sensors 1750 ms");
    setLanguage(Language::Chinese);assert(message.text()==L"显示 375 ms · 采样 1750 ms");
    assert(initial.order.size()==10&&initial.frames.size()==3&&initial.enabled);
    assert(initial.refresh.display()==1000&&initial.refresh.hardwareMs==1000);
    assert(initial.source==0&&initial.period==1&&initial.refresh.lowSeconds==1);
    for(auto invalid:{"0","4","10x","30.0","61","600","-1",""}){
        auto decoded=SensorPrefs::decode(std::string("LowSeconds=")+invalid+"\n");
        assert(decoded.refresh.lowSeconds==1);
    }
    for(int i=0;i<4;++i){
        RefreshPanel draft;
        draft.begin(initial.refresh);
        draft.choose(RefreshPanel::Low1+i);
        assert(draft.changed(initial.refresh,0,1)==(i!=0));
        draft.choose(RefreshPanel::ResetRates);
        auto stored=initial;stored.refresh=draft.result();
        auto result=SensorPrefs::decode(stored.encode());
        assert(result.refresh.lowSeconds==RefreshPrefs::lowOptions[i]);
        assert(result.refresh.hardwareMs==1000&&result.refresh.display()==1000&&result.period==1);
    }
    auto pick=initial;pick.source=2;pick.period=0;
    auto restored=SensorPrefs::decode(pick.encode());
    assert(restored.source==2&&restored.period==0);
    auto invalid=SensorPrefs::decode("Source=9\nPeriodIndex=22\n");
    assert(invalid.source==0&&invalid.period==1);
    auto legacy=SensorPrefs::decode(old+"[Capture]\nMode=3\nPeriodIndex=2\n[Refresh]\nDisplayMs=0\n");
    assert(legacy.period==2&&legacy.refresh.display()==1000);
    assert(legacy.encode().find("Mode=")==std::string::npos&&legacy.encode().find("ShowNote=")==std::string::npos);
    RefreshPanel editor;
    editor.begin(initial.refresh,initial.source,initial.period);
    assert(editor.valid());
    using R=RefreshPanel;
    assert(!editor.changed(initial.refresh,0,1));
    assert(R::enabled(R::Stop,true)&&!R::enabled(R::Stop,false));
    assert(!R::enabled(R::PickSource,true)&&R::enabled(R::PickSource,false));
    assert(R::enabled(R::Sources,true)&&R::enabled(R::Sources,false));
    assert(R::hit(804,141)==R::Sources);
    for(int i=0;i<R::RateControls;++i){
        auto b=R::box(i);
        assert(b.x>=0&&b.y>=60&&b.w>0&&b.h>0&&b.x+b.w<=900&&b.y+b.h<=700);
        // Every point in a control should resolve to it, including edges.
        for(int x=b.x;x<b.x+b.w;++x)for(int y=b.y;y<b.y+b.h;++y)
            assert(R::hit(x,y)==i&&!R::field(0).contains(x,y)&&!R::field(1).contains(x,y));
    }
    for(int id=0;id<R::PresetCount;++id){
        editor.begin(initial.refresh);
        editor.choose(id);
        int row=id>=R::HardwareFirst?1:0;
        assert(editor.value(row)==R::rates[id]&&editor.value(1-row)==1000);
    }
    editor.begin(initial.refresh);
    editor.choose(R::Period300);
    assert(editor.period==2&&editor.changed(initial.refresh,0,1));
    editor.begin(initial.refresh,2,0);
    assert(!editor.changed(initial.refresh,2,0)&&editor.frame==L"1000");
    editor.choose(R::ResetRates);
    assert(editor.source==2&&editor.period==0);
    editor.begin(initial.refresh);
    editor.choose(RefreshPanel::HardwareFirst+4);
    assert(editor.result().displayMs==0&&editor.result().hardwareMs==3000);
    editor.choose(0);assert(editor.result().displayMs==100&&editor.result().hardwareMs==3000);
    editor.choose(3);
    assert(editor.frame==L"1000"&&editor.hardware==L"3000");
    editor.choose(RefreshPanel::ResetRates);
    assert(editor.result().displayMs==0&&editor.result().hardwareMs==1000);
    editor.frame=L"375";editor.hardware=L"1750";
    assert(editor.valid());
    auto prefs=initial;prefs.refresh=editor.result();
    auto roundtrip=SensorPrefs::decode(prefs.encode());
    assert(roundtrip.refresh.display()==375&&roundtrip.refresh.hardwareMs==1750);
    assert(roundtrip.order==initial.order&&roundtrip.frames==initial.frames);
    assert(roundtrip.enabled&&roundtrip.columns==initial.columns);
    auto bad=SensorPrefs::decode(old+"[Refresh]\nDisplayMs=-100\nHardwareMs=999999999999999999999\n");
    assert(bad.refresh.displayMs==0&&bad.refresh.hardwareMs==1000);
    for(auto s: {L"99",L"60001",L"-100",L"",L"123ms",L"1.5",L" 100"}){
        editor.frame=s;assert(!editor.valid());
    }
    editor.frame=L"100";editor.hardware=L"249";assert(!editor.valid());
    editor.hardware=L"250";assert(editor.valid());
    editor.frame=L"60000";editor.hardware=L"60000";assert(editor.valid());
    // Simulate irregular UI wakeups independently from source timestamps.
    assert(nextRefresh(1000,6430,250)==6500);
    Stats reference;
    for(unsigned i=0;i<12000;++i)reference.add(i==3214?300000:8200+i%200);
    auto truth=reference.read(false);
    for(unsigned period: {100u,250u,375u,500u,1000u,2000u,60000u}){
        Stats test;
        uint64_t due=0,elapsed=0;
        unsigned paints=0;
        uint64_t skipped=0, first=0;
        for(auto us:reference.frames()){
            test.add(us);elapsed+=us;
            auto now=elapsed/1000;
            if(now>=due){
                if(!paints)first=now;
                else skipped+=(now-due)/period;
                test.read(true);++paints;due=nextRefresh(due,now,period);
                assert(due>now&&due-now<=period&&(due-first)%period==0);
            }
        }
        // The intentionally blocked 300 ms spike skips elapsed slots.
        assert(paints+skipped==1+(elapsed/1000-first)/period);
        auto result=test.read(false);
        assert(reference.frames()==test.frames()&&result.count==12000&&result.average==truth.average);
        assert(result.game.one==truth.game.one&&result.game.tenth==truth.game.tenth&&result.game.fps==truth.game.fps);
        assert(result.worstMs==300&&result.worstMs==truth.worstMs);
        auto compact=test.read(false,ReadOptions{false,false,true});
        assert(compact.game.one==truth.game.one&&compact.game.tenth==truth.game.tenth);
        assert(compact.worstMs==0&&compact.peaks[119]==0);
    }
    std::puts("Refresh migration, valid/invalid settings, timer phase and 7 readout periods on 12000 identical frames passed.");
}
