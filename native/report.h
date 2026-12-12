#pragma once
#include "stats.h"
#include <windows.h>
#include <cstdio>
#include <future>
#include <string>
#include <utility>

namespace fl {
struct Capture : Stats {
    const uint64_t id;
    std::wstring name;
    DWORD pid;
    int seconds;
    bool rtss;
    Capture(uint64_t serial,std::wstring game,DWORD target,int window,bool useRtss)
        :Stats(window),id(serial),name(std::move(game)),pid(target),seconds(window),rtss(useRtss){}
    void setWindow(int window){Stats::setWindow(window);seconds=window;}
};

// The worker owns only immutable copies. A late completion can neither mark a
// replacement capture as saved nor cover frames arriving after the snapshot.
struct Report {
    uint64_t id,revision;
    std::wstring name;
    DWORD pid;
    int seconds;
    bool rtss;
    std::vector<uint32_t> rows;
    std::wstring path;
    DWORD error=ERROR_SUCCESS;
    explicit Report(const Capture& c):id(c.id),revision(c.revision()),name(c.name),pid(c.pid),
        seconds(c.seconds),rtss(c.rtss),rows(c.frames()){}
    void acknowledge(Capture* c)const{
        if(!error&&c&&c->id==id)c->markSaved(revision);
    }
    std::wstring stem(SYSTEMTIME t)const{
        auto game=name;
        if(game.size()>=4&&!_wcsicmp(game.c_str()+game.size()-4,L".exe"))game.resize(game.size()-4);
        if(game.size()>48)game.resize(48);
        if(!game.empty()&&IS_HIGH_SURROGATE(game.back()))game.pop_back();
        for(auto& c:game)if(c<32||wcschr(L"<>:\"/\\|?*",c))c=L'_';
        wchar_t suffix[96]{};
        swprintf_s(suffix,L"-%04u%02u%02u-%02u%02u%02u-%03u-%lu",t.wYear,t.wMonth,t.wDay,
                   t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,pid);
        return L"frames-"+game+suffix;
    }
    std::string metadata()const{
        std::string game;
        for(wchar_t c:name){
            if(c>=32&&c<127&&c!=L'"'&&c!=L'\\')game+=char(c);
            else{
                char escape[7];sprintf_s(escape,"\\u%04x",unsigned(c));game+=escape;
            }
        }
        return "{\r\n  \"process\": \""+game+"\",\r\n  \"pid\": "+std::to_string(pid)+
            ",\r\n  \"source\": \""+(rtss?"RTSS":"PresentMon ETW")+"\",\r\n  \"windowSeconds\": "+
            std::to_string(seconds)+",\r\n  \"intervals\": "+std::to_string(rows.size())+"\r\n}\r\n";
    }

    // Only discard handles we created. Never overwrite an older CSV, even if
    // the clock repeats or a previous metadata file has the same name.
    struct Output {
        HANDLE file=INVALID_HANDLE_VALUE;
        bool keep=false;
        Output()=default;
        Output(const Output&)=delete;
        ~Output(){
            if(file==INVALID_HANDLE_VALUE)return;
            if(!keep){
                FILE_DISPOSITION_INFO discard{TRUE};
                SetFileInformationByHandle(file,FileDispositionInfo,&discard,sizeof(discard));
            }
            CloseHandle(file);
        }
        DWORD create(const std::wstring& path){
            file=CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            return file==INVALID_HANDLE_VALUE?GetLastError():ERROR_SUCCESS;
        }
        DWORD write(const std::string& bytes){
            DWORD done=0;
            if(!WriteFile(file,bytes.data(),DWORD(bytes.size()),&done,nullptr))return GetLastError();
            return done==bytes.size()?ERROR_SUCCESS:ERROR_WRITE_FAULT;
        }
    };
    DWORD write(const std::wstring& dir,SYSTEMTIME t){
        if(rows.empty())return ERROR_NO_DATA;
        if(!CreateDirectoryW(dir.c_str(),nullptr)){
            DWORD rc=GetLastError();
            if(rc!=ERROR_ALREADY_EXISTS)return rc;
        }
        auto base=dir+L"\\"+stem(t);
        for(int n=0;n<100;++n){
            auto file=base+(n?L"-"+std::to_wstring(n):L"");
            path=file+L".csv";
            Output csv,json;
            DWORD rc=csv.create(path);
            if(!rc)rc=json.create(file+L".json");
            if(rc==ERROR_FILE_EXISTS||rc==ERROR_ALREADY_EXISTS)continue;
            if(rc)return rc;
            std::string buffer="\xEF\xBB\xBF" "Frame,ElapsedMs,FrameTimeMs\r\n";
            buffer.reserve(66000);
            uint64_t sum=0;
            size_t i=0;
            for(uint32_t us:rows){
                char entry[96];
                sum+=us;
                int bytes=sprintf_s(entry,"%zu,%llu.%03llu,%u.%03u\r\n",++i,sum/1000,sum%1000,us/1000,us%1000);
                if(bytes<=0)return ERROR_INVALID_DATA;
                buffer.append(entry,size_t(bytes));
                if(buffer.size()>=65536){
                    if((rc=csv.write(buffer))!=0)return rc;
                    buffer.clear();
                }
            }
            if(!buffer.empty()&&(rc=csv.write(buffer))!=0)return rc;
            if((rc=json.write(metadata()))!=0)return rc;
            if(!FlushFileBuffers(csv.file)||!FlushFileBuffers(json.file))return GetLastError();
            csv.keep=json.keep=true;
            return ERROR_SUCCESS;
        }
        return ERROR_FILE_EXISTS;
    }
};
using Reports=std::vector<Report>;
inline Reports saveReports(Reports jobs){
    wchar_t path[32768]{};
    DWORD len=GetModuleFileNameW(nullptr,path,_countof(path));
    std::wstring dir(path);
    dir.resize(dir.find_last_of(L'\\')+1);
    dir+=L"reports";
    for(auto& job:jobs){
        SYSTEMTIME t{};GetLocalTime(&t);
        job.error=(!len||len>=_countof(path))?ERROR_BAD_PATHNAME:job.write(dir,t);
    }
    return jobs;
}
} // namespace fl
