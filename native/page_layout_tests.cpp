#include "view.h"
#include <cassert>
#include <cstdio>

using namespace fl;

static bool inside(Box a,Box b){
    return b.w>0&&b.h>0&&a.contains(b.x,b.y)&&a.contains(b.x+b.w-1,b.y+b.h-1);
}
static bool intersects(Box a,Box b){
    return a.x<b.x+b.w&&a.x+a.w>b.x&&a.y<b.y+b.h&&a.y+a.h>b.y;
}
static void overview(Model& m){
    auto& p=m.page;
    Box page{0,0,p.w,p.h};
    auto dash=p.dashboard(),hw=p.hardware();
    assert(inside(page,dash)&&inside(page,hw)&&!intersects(dash,hw));
    assert(inside(dash,p.chart())&&inside(hw,p.devices()));
    assert(p.chart().h>=120&&p.chart().w>=440);
    for(int i=0;i<NumButtons;++i){
        auto b=m.box(i);
        assert(inside(page,b));
        if(i==Access||i==Reset)m.pid=i==Reset;
        if(i==Access)m.needAccess=true;
        assert(m.hit(b.x+b.w/2,b.y+b.h/2)==i);
        for(int j=0;j<i;++j)assert(!intersects(b,m.box(j)));
    }
    m.pid=1;
    for(int i=0;i<SkinPicker::Count;++i)
        assert(inside(page,p.skinBox(SkinPicker::controls[i])));
    m.prefs.frames.clear();
    for(int i=0;i<FrameCount;++i){
        m.prefs.frames.push_back(FrameId(i));
        for(int j=0;j<=i;++j){
            auto b=m.metricBox(j);
            assert(inside(dash,b)&&b.y+b.h<=p.divider()&&b.w>=120);
            assert(m.hit(b.x+b.w/2,b.y+b.h/2)==MetricStart+j);
        }
    }
    for(int k=0;k<m.hwPages();++k){
        m.sensorPage=k;
        Model::DeviceRow rows[5]{};
        int n=std::min(5,m.deviceRows(rows)-k*5);
        std::vector<Box> occupied;
        for(int r=0;r<n;++r)for(int j=0;j<rows[r].count;++j){
            int id=SensorStart+4*r+j;
            auto b=m.box(id);
            assert(inside(p.devices(),b)&&b.h>=32);
            for(auto other:occupied)assert(!intersects(b,other));
            occupied.push_back(b);
            assert(m.hit(b.x+b.w/2,b.y+b.h/2)==id);
        }
    }
    m.sensorPage=0;
}

static void editor(const PageLayout& p){
    using E=SensorEditor;
    using C=HudControls;
    for(bool style:{false,true}){
        auto verify=[&](Box source){
            if(p.compact()&&source.y<120&&source.x<443)return;
            auto b=p.editorBox(source,style);
            assert(inside({0,60,p.w,p.h-60},b));
            bool right=source.x>=(style?545:343);
            auto pt=p.editorPoint(b.x+b.w/2,b.y+b.h/2,style,right);
            assert(source.contains(pt.x,pt.y));
        };
        if(style){
            for(int i=0;i<C::Count;++i)verify(C::box(i));
        }else{
            for(auto b:E::controls)verify(b);
            verify(E::field());verify(E::track);
        }
    }
    if(p.compact())for(int i=0;i<4;++i){
        auto b=p.section(i);
        assert(p.sectionAt(b.x+b.w/2,b.y+b.h/2)==i);
        assert(p.editorPoint(b.x+b.w/2,b.y+b.h/2,false,false).x<0);
    }
}
int main(){
    Model m;
    m.prefs.enabled=true;m.prefs.order.clear();
    for(int i=0;i<SensorCount;++i)m.prefs.order.push_back(SensorId(i));
    int count=0;
    for(int dpi:{96,108,120,144,168,192,240})
        for(int w:{530,550,599,600,625,680,780,803,804,820,899,900,901,1040,1199,1200,1201,1312,1700,2560})
            for(int h:{580,656,699,700,701,726,752,820,1024,1380}){
                int width=MulDiv(w,dpi,96),height=MulDiv(h,dpi,96);
                int scale=m.page.fit(width,height,dpi);
                assert(m.page.w>=600&&m.page.h>=700);
                assert(std::abs(MulDiv(m.page.w,scale,96)-width)<=3);
                assert(std::abs(MulDiv(m.page.h,scale,96)-height)<=3);
                if(w==W&&h==H)assert(m.page.w==W&&m.page.h==H&&scale==dpi);
                overview(m);
                editor(m.page);
                ++count;
            }
    std::printf("Responsive layout: %d sizes and DPI combinations, graph, navigation, sensor pages, editor, picker and hit targets passed.\n",count);
}
