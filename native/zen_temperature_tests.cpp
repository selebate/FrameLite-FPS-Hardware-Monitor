#include "zen_temperature.h"
#include <cassert>
#include <cstdio>
int main(int argc,char**){
    double t=-1;
    using Z=fl::ZenTemperature;
    const auto lib=fl::pawn_detail::libraryPath();
    const std::wstring suffix=L"\\PawnIO\\PawnIOLib.dll";
    assert(lib.size()>suffix.size()&&lib.compare(lib.size()-suffix.size(),suffix.size(),suffix)==0);
    assert(lib[1]==L':'&&lib[2]==L'\\');
    using fl::pawn_detail::tableDue;
    assert(tableDue(100,0,250)&&!tableDue(1050,1000,250));
    assert(tableDue(1240,1000,250)&&!tableDue(1240,1000,500));
    assert(tableDue(1490,1000,500)&&!tableDue(1490,1000,1000));
    assert(tableDue(1990,1000,1000)&&tableDue(11000,1000,10000));
    assert(!Z::decode(0,t)&&!Z::decode(0xffffffff,t));
    assert(Z::decode(320ull<<21,t)&&t==40.0);
    assert(Z::decode((712ull<<21)|0x80000,t)&&t==40.0);
    assert(Z::decode((716ull<<21)|0x30000,t)&&t==40.5);
    assert(!Z::decodeCcd(0xffffffff,t)&&!Z::decodeCcd(720,t));
    assert(Z::decodeCcd(0x800|720,t)&&t==41.0);
    double soc=0,mclk=0,vdd=0;
    float pm[278]{};
    pm[2]=200;pm[10]=95;pm[11]=45;pm[54]=1.25f;pm[79]=4200;pm[275]=1.125f;pm[277]=40;
    assert(Z::decodeTable(0x00620205,pm,soc,mclk,vdd));
    assert(soc==1.25&&mclk==4200&&vdd==1.125);
    assert(!Z::decodeTable(0x00621202,pm,soc,mclk,vdd));
    pm[1]=45;
    assert(Z::decodeTable(0x00621202,pm,soc,mclk,vdd)&&vdd==0);
    assert(!Z::decodeTable(0x00620206,pm,soc,mclk,vdd)&&!soc&&!mclk&&!vdd);
    pm[275]=4.5f;
    assert(Z::decodeTable(0x00620205,pm,soc,mclk,vdd)&&vdd==0);
    pm[10]=0;
    assert(!Z::decodeTable(0x00620205,pm,soc,mclk,vdd));
    std::puts("Granite Ridge package-temperature conversion and invalid samples passed.");
    if(argc>1){
        Z temperature;
        for(int n=0;n<4;n++){
            if(n)Sleep(1050);
            if(!temperature.sample(t)){std::printf("Not available at %s (0x%08lx)\n",temperature.stage(),temperature.status());return 2;}
            std::printf("Tctl/Tdie %.3f C\n",t);
        }
    }
}
