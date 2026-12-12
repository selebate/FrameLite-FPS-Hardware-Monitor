#pragma once
#include "sensors.h"
#include <cwctype>

namespace fl {
struct EditorBox {
    int x,y,w,h;
    bool contains(int px,int py) const {return px>=x&&py>=y&&px<x+w&&py<y+h;}
};

#include "hud_controls.h"

// The catalogue and the preview have independent scroll positions. The first
// FrameCount keys belong to the frame list, the others to the hardware list.
struct SensorEditor {
    enum { CpuTab, RamTab, GpuTab, FramesTab, AllTab, SelectedTab,
        PrevPage,NextPage,Up,Down,Remove,Two,Three,Four,Defaults,Clear,Help,Cancel,Enable,
        Compact,Regular,Relaxed,Hardware,PrevList,NextList,Items,Appearance,ClearSearch,SingleRow,ControlCount,
        ScrollBar=ControlCount,Left=32,Right=64,HardwareRight=80,Rows=11,Top=218,Step=36,Limit=HardwareRight+32 };
    static constexpr EditorBox controls[ControlCount]={
        {180,184,50,30},{230,184,50,30},{130,184,50,30},{80,184,50,30},{30,184,50,30},{280,184,50,30},
        {787,144,38,27},{830,144,38,27},
        {625,420,64,32},{697,420,70,32},{777,420,91,32},
        {627,541,75,34},{707,541,75,34},{787,541,75,34},
        {615,78,114,34},{124,644,97,36},{24,644,94,36},{634,644,102,36},{747,644,129,36},
        {627,480,75,34},{707,480,75,34},{787,480,75,34},{743,78,133,34},{248,147,35,31},{290,147,35,31},
        HudControls::box(HudControls::Items),HudControls::box(HudControls::Appearance),{208,148,28,29},
        {533,541,90,34}
    };
    static_assert(_countof(controls)==ControlCount);
    bool open=false,frame=true,styling=false;
    HudControls appearance;
    SensorPrefs draft;
    DeviceRows layout;
    int group=AllTab,active=0,first=0,offset=0,hover=-1,focus=-1,scrollGrip=0;
    int keys[static_cast<int>(FrameCount)+static_cast<int>(SensorCount)]{},matched=0;
    std::wstring query;
    bool isFrame()const{return frame;}
    int count()const{return frame?int(draft.frames.size()):int(draft.order.size());}
    int available()const{return std::min(int(Rows),matched-offset);}
    int key(int row)const{return keys[offset+row];}
    SensorId id(int row)const{return SensorId(key(row)-FrameCount);}
    static std::wstring normalize(const std::wstring& str){
        std::wstring s;
        for(auto c:str)if(!std::iswspace(c))s+=wchar_t(std::towlower(c));
        return s;
    }
    // Build once, on the first search. Both languages remain searchable
    // across a live switch, including the stable configuration keys.
    static bool matches(int k,int cat,const std::wstring& query){
        if(query==L"ram"||query==L"内存")return cat==RamTab;
        if(query.compare(0,3,L"ram")==0&&cat!=RamTab)return false; // RAM and VRAM are distinct groups.
        if(query==L"cpu"||query==L"处理器")return cat==CpuTab;
        if(query==L"gpu"||query==L"显卡")return cat==GpuTab;
        if(query==L"fps"||query==L"帧率")return cat==FramesTab;
        if(query==L"1%"||query==L"1%low"||query==L"1%fps")return k==Fps1;
        static const auto index=[]{
            std::array<std::wstring,int(FrameCount)+int(SensorCount)> result;
            auto collect=[](const auto& d,const wchar_t* name,const wchar_t* label){
                std::wstring terms=name;
                for(auto text:{label,d.aliases}){terms+=L'|';terms+=text;}
                terms+=L'|';
                for(auto key=d.key;*key;++key)terms+=wchar_t(*key);
                return terms;
            };
            for(int i=0;i<FrameCount;++i){
                const auto& f=frameDefs[i];
                result[i]=normalize(collect(f,f.title,f.label)+L"|"+f.titleEn+L"|"+f.labelEn);
            }
            for(int i=0;i<SensorCount;++i){
                const auto& s=definitions[i];
                auto terms=collect(s,s.name,s.shortName)+L"|"+s.nameEn+L"|"+s.shortEn;
                if(i>=CoreFirst&&i<=EffectiveLast){
                    terms+=L"|CPU ";terms+=s.nameEn;
                    terms+=L"|Core "+std::to_wstring(1+(i-CoreFirst)%16);
                    terms+=i>=EffectiveFirst?L" effective frequency":L" frequency";
                }
                result[FrameCount+i]=normalize(terms);
            }
            return result;
        }();
        return index[k].find(query)!=std::wstring::npos;
    }
    bool checked(int k)const{return k<FrameCount?draft.frameVisible(FrameId(k)):draft.index(SensorId(k-FrameCount))>=0;}
    void rebuild(){
        matched=0;
        if(group==SelectedTab){
            // The "selected" view mirrors the HUD, including user sorting.
            for(auto f:draft.frames)keys[matched++]=int(f);
            for(int i=0;i<layout.count();++i)keys[matched++]=FrameCount+int(layout.items[i]);
            offset=std::clamp(offset,0,std::max(0,matched-Rows));
            return;
        }
        const auto find=normalize(query);
        auto append=[&](int k,int cat){
            if(group!=cat&&group!=AllTab)return;
            if(!find.empty()&&!matches(k,cat,find))return;
            keys[matched++]=k;
        };
        for(int i=0;i<FrameCount;++i)append(i,FramesTab);
        auto addRange=[&](int start,int end,int groupId){
            for(int i=start;i<end;++i)append(FrameCount+i,groupId);
        };
        addRange(GpuLoad,SensorCount,GpuTab);addRange(CpuLoad,RamUsed,CpuTab);addRange(RamUsed,GpuLoad,RamTab);
        offset=std::clamp(offset,0,std::max(0,matched-Rows));
    }
    void filter(std::wstring q){query=std::move(q);group=AllTab;offset=0;focus=hover=-1;rebuild();}
    void scrollList(int delta){offset=std::clamp(offset+delta,0,std::max(0,matched-Rows));hover=focus=-1;}
    // The thumb shares geometry with hit testing. A larger hit target makes
    // it easy to grab without accidentally toggling the adjacent sensor.
    static constexpr EditorBox track{320,Top,13,Rows*Step};
    EditorBox thumb()const{
        if(matched<=Rows)return {};
        int height=MulDiv(track.h,Rows,matched);
        return {325,track.y+MulDiv(offset,track.h-height,matched-Rows),5,height};
    }
    bool dragScrollBar(int y){
        if(matched<=Rows)return false;
        const int travel=track.h-thumb().h;
        const int top=std::clamp(y-track.y-scrollGrip,0,travel);
        const int next=MulDiv(top,matched-Rows,travel);
        if(next==offset)return false;
        offset=next;
        return true;
    }
    bool beginScrollBar(int y){
        const auto b=thumb();
        scrollGrip=(y>=b.y&&y<b.y+b.h)?y-b.y:b.h/2;
        return dragScrollBar(y);
    }
    Mask preview()const{
        if(!open||styling)return 0;
        Mask result=draft.hasHardware()?draft.mask():0;
        for(int j=0;j<available();++j)if(key(j)>=FrameCount)result|=bit(id(j));
        return result;
    }
    void begin(const SensorPrefs& p){*this=SensorEditor{};draft=p;layout=DeviceRows(p.order,p.columns);open=true;frame=!p.frames.empty()||p.order.empty();rebuild();}
    bool changed(const SensorPrefs& p)const{
        return draft.frames!=p.frames||draft.order!=p.order||draft.enabled!=p.enabled||
            draft.spacing!=p.spacing||draft.columns!=p.columns||draft.style!=p.style||draft.singleRow!=p.singleRow;
    }
    int hwTop() const{return draft.frames.empty()?191:182+draft.frameRows()*37+8;}
    int rowStep()const{return 27+draft.spacing*4;}
    int activeKey()const{
        if(!count())return -1;
        return frame?int(draft.frames[active]):FrameCount+int(layout.items[active]);
    }
    int keyAt(int i)const{
        if(i>=HardwareRight&&i<HardwareRight+shown())return FrameCount+int(layout.items[pos(i)]);
        if(i>=Right&&i<Right+int(draft.frames.size()))return int(draft.frames[i-Right]);
        if(i>=Left&&i<Left+available())return key(i-Left);
        return -1;
    }
    // Enter editing from an overview readout without forcing the user to
    // find that sensor again, even on the last page of per-core readings.
    void locate(int k){
        int pos=-1;
        if(k<0)return;
        if(k<FrameCount){
            auto it=std::find(draft.frames.begin(),draft.frames.end(),FrameId(k));
            if(it==draft.frames.end())return;
            pos=int(it-draft.frames.begin());group=FramesTab;
        }else{
            auto sensor=SensorId(k-FrameCount);
            pos=layout.find(sensor);if(pos<0)return;
            group=deviceOf(sensor);
        }
        frame=k<FrameCount;active=pos;query.clear();offset=0;rebuild();align();
        for(int j=0;j<matched;++j)if(keys[j]==k){offset=std::clamp(j-Rows/2,0,std::max(0,matched-Rows));break;}
    }
    int cols()const{return std::max(1,layout.columns);}
    int hwRows()const{return (395-hwTop())/rowStep();}
    int firstRow()const{return first<layout.count()?layout.rowOf[first]:0;}
    int lastRow()const{return std::max(0,layout.rows-hwRows());}
    int shownRows()const{return draft.hasHardware()?std::min(hwRows(),layout.rows-firstRow()):0;}
    int shown()const{return draft.hasHardware()?layout.begin[firstRow()+shownRows()]-first:0;}
    void align(){
        active=std::clamp(active,0,std::max(0,count()-1));
        int row=firstRow();
        if(!frame&&count()){
            int target=layout.rowOf[active];
            if(target<row)row=target;
            if(target>=row+hwRows())row=target-hwRows()+1;
        }
        first=layout.begin[std::clamp(row,0,lastRow())];
    }
    // Only an explicit edit of the hardware order canonicalizes old mixed
    // preferences. Opening the editor or applying a color change leaves them intact.
    void writeOrder(){
        draft.order.assign(layout.items.begin(),layout.items.begin()+layout.count());
    }
    void moveTo(int pos){
        if(!count())return;
        pos=std::clamp(pos,0,count()-1);
        if(active==pos)return;
        if(frame){
            auto f=draft.frames[active];
            draft.frames.erase(draft.frames.begin()+active);draft.frames.insert(draft.frames.begin()+pos,f);
            active=pos;
        }else{
            auto selected=layout.items[active];
            writeOrder();
            auto it=draft.order.begin();
            if(deviceOf(selected)==deviceOf(layout.items[pos])){
                draft.move(active,pos);
            }else if(pos<active){
                std::rotate(it+layout.groupBegin(pos),it+layout.groupBegin(active),it+layout.groupEnd(active));
            }else{
                std::rotate(it+layout.groupBegin(active),it+layout.groupEnd(active),it+layout.groupEnd(pos));
            }
            layout=DeviceRows(draft.order,draft.columns);
            active=layout.find(selected);
        }
        align();if(group==SelectedTab)rebuild();
    }
    void scroll(int rows){
        if(!draft.hasHardware())return;
        first=layout.begin[std::clamp(firstRow()+rows,0,lastRow())];
        if(!frame)active=std::clamp(active,first,first+shown()-1);
        hover=focus=-1;
    }
    int slot()const{return !count()?-1:frame?Right+active:draft.enabled?HardwareRight+active-first:-1;}
    int pos(int i)const{return i>=HardwareRight?first+i-HardwareRight:i-Right;}
    bool enabled(int i) const {
        if(i>=HardwareRight)return i<HardwareRight+shown();
        if(i>=Right)return i<Right+int(draft.frames.size());
        if(i>=Left)return i<Left+available();
        switch(i){
        case PrevList:return offset>0;
        case NextList:return offset+available()<matched;
        case PrevPage:return draft.hasHardware()&&first>0;
        case NextPage:return draft.hasHardware()&&firstRow()<lastRow();
        case Up:return slot()>=0&&active>0;
        case Down:return slot()>=0&&active+1<count();
        case Remove:return slot()>=0;
        case Clear:return count()>0;
        case Hardware:return !draft.order.empty();
        case ClearSearch:return !query.empty();
        default:return i>=0&&i<ControlCount;
        }
    }
    static EditorBox field(){return {37,147,201,31};}
    EditorBox box(int i)const{
        if(i==ScrollBar)return track;
        if(i>=HardwareRight){
            int pos=first+i-HardwareRight;
            if(pos>=layout.count())return {};
            const int row=layout.rowOf[pos],col=pos-layout.begin[row];
            const int pitch=400/cols();
            return {455+col*pitch,hwTop()+(row-firstRow())*rowStep(),pitch-3,rowStep()-2};
        }
        if(i>=Right){
            const int n=std::max(1,draft.frameCols()),p=i-Right,pitch=440/n;
            return {415+p%n*pitch,182+p/n*37,pitch-3,35};
        }
        if(i>=Left)return {26,Top+(i-Left)*Step,matched>Rows?track.x-26:305,Step};
        return controls[i];
    }
    int hit(int x,int y) const {
        for(int i=0;i<ControlCount;++i)if(box(i).contains(x,y))return enabled(i)?i:-1;
        if(matched>Rows&&track.contains(x,y))return ScrollBar;
        if(y>=Top&&y<Top+Step*available()&&x>=26&&x<331)return Left+(y-Top)/Step;
        for(int i=0;i<int(draft.frames.size());++i)if(box(Right+i).contains(x,y))return Right+i;
        for(int i=0;i<shown();++i)if(box(HardwareRight+i).contains(x,y))return HardwareRight+i;
        return -1;
    }
    void toggle(int k){
        if(frame!=(k<FrameCount))active=0;
        frame=k<FrameCount;
        if(frame){
            auto& v=draft.frames;
            auto at=std::find(v.begin(),v.end(),FrameId(k));
            if(at==v.end()){active=count();v.push_back(FrameId(k));}
            else {active=int(at-v.begin());v.erase(at);}
        }else{
            auto sensor=SensorId(k-FrameCount);
            int idx=layout.find(sensor);
            writeOrder();
            if(idx<0){
                draft.order.push_back(sensor);draft.enabled=true;
                layout=DeviceRows(draft.order,draft.columns);
                active=layout.find(sensor);
                writeOrder();
            }else{
                draft.order.erase(draft.order.begin()+idx);active=idx;
                layout=DeviceRows(draft.order,draft.columns);
                if(draft.order.empty())draft.enabled=false;
            }
        }
        align();
    }
    void change(int i){
        if(!enabled(i))return;
        if(i>=Right){frame=i<HardwareRight;active=pos(i);}
        else if(i>=Left)toggle(key(i-Left));
        else if(i<=SelectedTab){
            group=i;offset=0;query.clear();
            if(i<=FramesTab){
                frame=i==FramesTab;active=0;first=0;
                if(!frame)for(int j=0;j<layout.count();++j)
                    if(deviceOf(layout.items[j])==i){active=j;break;}
            }
        }else if(i==PrevPage||i==NextPage)scroll(i==PrevPage?-hwRows():hwRows());
        else if(i==PrevList||i==NextList)scrollList(i==PrevList?-Rows:Rows);
        else if(i==Up||i==Down)moveTo(active+(i==Up?-1:1));
        else if(i==Remove)toggle(frame?int(draft.frames[active]):FrameCount+int(layout.items[active]));
        else if(i>=Compact&&i<=Relaxed)draft.spacing=i-Compact;
        else if(i==Hardware)draft.enabled=!draft.enabled;
        else if(i==SingleRow)draft.singleRow=true;
        else if(i>=Two&&i<=Four){draft.singleRow=false;draft.columns=2+i-Two;}
        else if(i==Defaults){
            draft.frames=SensorPrefs{}.frames;draft.spacing=1;draft.singleRow=false;
            draft.order=SensorPrefs{}.order;draft.columns=3;frame=true;first=active=0;
        }else if(i==Clear){
            if(frame)draft.frames.clear();else{draft.order.clear();draft.enabled=false;}
            first=active=0;
        }
        if((i>=Two&&i<=Four)||i==Clear||i==Defaults)
            layout=DeviceRows(draft.order,draft.columns);
        align();rebuild();
        if(focus>=0&&!enabled(focus))focus=-1;
    }
    void tab(bool back){
        do{focus=(focus+Limit+(back?-1:1))%Limit;}while(!enabled(focus));
    }
};
} // namespace fl
