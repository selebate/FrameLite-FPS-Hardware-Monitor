#pragma once
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <string_view>

namespace fl::startup {
struct Options {
    bool standalone=false;
    bool noElevate=false;
    bool handoff=false;
};

// Parse only supported switches. A relaunch never forwards a user-provided
// command or executable, nor does a command-line switch grant access.
inline Options parse(int argc,const wchar_t* const* argv){
    Options options;
    for(int i=1;i<argc;++i){
        const std::wstring_view arg=argv[i];
        if(arg==L"--standalone")options.standalone=true;
        if(arg==L"--no-elevate")options.noElevate=true;
        if(arg==L"--handoff")options.handoff=true;
    }
    return options;
}
inline Options commandLine(){
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return {false,true}; // Never risk a relaunch loop on parse failure.
    const auto opts=parse(argc,argv);
    LocalFree(argv);
    return opts;
}
inline bool elevated(){
    HANDLE token=nullptr;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    TOKEN_ELEVATION elevation{};
    DWORD bytes=0;
    const bool yes=GetTokenInformation(token,TokenElevation,&elevation,sizeof(elevation),&bytes)
        && bytes==sizeof(elevation)&&elevation.TokenIsElevated!=0;
    CloseHandle(token);
    return yes;
}
inline const wchar_t* childArgs(bool standalone){
    return standalone?L"--no-elevate --handoff --standalone":L"--no-elevate --handoff";
}
// The original UI thread owns the mutex through driver and ETW shutdown.
// A runas child can wait for that owner, but must still acquire the same lock.
class Instance {
    HANDLE mutex_=nullptr;
public:
    Instance()=default;
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    ~Instance(){if(mutex_){ReleaseMutex(mutex_);CloseHandle(mutex_);}}
    DWORD acquire(bool handoff,const wchar_t* name=L"Local\\FrameLite.Application"){
        HANDLE h=CreateMutexExW(nullptr,name,0,SYNCHRONIZE|MUTEX_MODIFY_STATE);
        if(!h)return GetLastError();
        DWORD wait=WaitForSingleObject(h,handoff?30000:0);
        if(wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED){mutex_=h;return ERROR_SUCCESS;}
        DWORD rc=wait==WAIT_TIMEOUT?ERROR_ALREADY_EXISTS:GetLastError();
        CloseHandle(h);
        return rc;
    }
};
inline void activate(const wchar_t* cls){
    HWND h=FindWindowW(cls,nullptr);
    if(!h)return;
    if(IsIconic(h))ShowWindowAsync(h,SW_RESTORE);
    SetForegroundWindow(GetLastActivePopup(h));
}
enum class State { Full, Standard, HandedOff };
struct Result {
    State state;
    DWORD error=ERROR_SUCCESS;
};
template<class Request>
Result begin(Options options,bool isElevated,Request request){
    if(isElevated)return {State::Full};
    if(options.noElevate)return {State::Standard};
    const DWORD code=request(options.standalone);
    if(code==ERROR_SUCCESS)return {State::HandedOff};
    return {State::Standard,code};
}

#ifndef FRAMELITE_TEST
inline DWORD request(HWND owner,bool standalone){
    wchar_t path[32768]{};
    DWORD length=GetModuleFileNameW(nullptr,path,_countof(path));
    if(!length||length>=_countof(path))return ERROR_BAD_PATHNAME;
    // The child always checks its own token and cannot prompt recursively.
    const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW info{};
    info.cbSize=sizeof(info);info.hwnd=owner;info.lpVerb=L"runas";info.lpFile=path;
    info.lpParameters=childArgs(standalone);
    info.nShow=SW_SHOWNORMAL;
    info.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    const BOOL launched=ShellExecuteExW(&info);
    DWORD code=launched?ERROR_SUCCESS:GetLastError();
    if(!launched&&!code)code=ERROR_GEN_FAILURE;
    if(SUCCEEDED(com))CoUninitialize();
    return code;
}
#endif
} // namespace fl::startup
