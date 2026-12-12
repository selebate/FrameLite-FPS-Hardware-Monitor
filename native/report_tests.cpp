#include "report.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
namespace fs=std::filesystem;
using namespace fl;
static std::string read(const fs::path& path){
    std::ifstream input(path,std::ios::binary);
    assert(input);
    return {std::istreambuf_iterator<char>(input),{}};
}
int main(){
    auto directory=fs::temp_directory_path()/(L"FrameLite-report-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(directory));
    Capture a(1,L"A:游戏\"/<>?.exe",81,60,false);
    SYSTEMTIME clock{2026,12,0,12,14,20,15,45};
    Report empty(a);
    assert(!a.dirty()&&empty.write(directory.native(),clock)==ERROR_NO_DATA);
    a.add(12345);a.add(6655);
    Report snap(a);
    assert(a.dirty()&&snap.stem(clock)==L"frames-A_游戏_____-20261212-142015-045-81");
    auto async=std::async(std::launch::async,[&]{snap.error=snap.write(directory.native(),clock);});
    a.add(1000);async.get();
    snap.acknowledge(&a);
    assert(!snap.error&&a.dirty());
    auto original=read(snap.path);
    assert(original=="\xEF\xBB\xBF" "Frame,ElapsedMs,FrameTimeMs\r\n1,12.345,12.345\r\n2,19.000,6.655\r\n");
    auto json=fs::path(snap.path).replace_extension(L".json");
    assert(read(json)==snap.metadata()&&snap.metadata().find("PresentMon ETW")!=std::string::npos);
    Report second(a);
    second.error=second.write(directory.native(),clock);
    assert(!second.error&&second.path!=snap.path&&read(snap.path)==original);
    Capture b(2,L"Next.exe",1234,300,true);
    b.add(1000);b.add(1000);b.add(1000);
    second.acknowledge(&a);second.acknowledge(&b);
    assert(!a.dirty()&&b.dirty());
    b.setWindow(120);
    for(int i=0;i<100000;++i)b.add(1100);
    Report third(b);
    assert(third.metadata().find("RTSS")!=std::string::npos&&third.seconds==120);
    third.error=third.write(snap.path,clock); // a file cannot be the containing directory
    third.acknowledge(&b);
    assert(third.error&&b.dirty()&&original==read(snap.path));
    third.error=third.write(directory.native(),clock);
    assert(!third.error&&read(third.path).find("100003,110003.000,1.100\r\n")!=std::string::npos);
    b.clear();b.add(20000);third.acknowledge(&b);
    assert(b.dirty());
    for(auto* job:{&snap,&second,&third}){
        assert(fs::remove(job->path));
        assert(fs::remove(fs::path(job->path).replace_extension(L".json")));
    }
    assert(fs::remove(directory));
    std::puts("Reports: UTF-8 CSV, escaped metadata, snapshots, collision, write failure and 100003 rows passed.");
}
