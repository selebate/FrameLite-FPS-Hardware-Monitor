#pragma once

// PresentData is linked into this process. No console app, subprocess, CSV
// serialization or disk trace in live mode. One consumer per session.
#include <windows.h>
#include <memory>
#include <vector>
#include <string>
#include <PresentMonTraceConsumer.hpp>
#include <PresentMonTraceSession.hpp>

namespace fl {
// ETW names are machine-wide. The lock and identity both scope recovery to
// this Windows session, including collectors running outside the desktop UI.
struct TraceIdentity {
    std::wstring name;
    GUID guid;
    explicit TraceIdentity(DWORD desktop)
        : name(L"FrameLite.PresentData.Session."+std::to_wstring(desktop)),
          guid{0x817a4003,0xd2c7,0x4681,{0x85,0xda,0xb3,0x45,0,0,0,0}} {
        for(int i=0;i<4;++i)guid.Data4[4+i]=BYTE(desktop>>(8*i));
    }
    struct Properties {
        EVENT_TRACE_PROPERTIES value{};
        wchar_t logger[1025]{},file[1025]{};
        Properties(){
            value.Wnode.BufferSize=sizeof(Properties);
            value.LoggerNameOffset=offsetof(Properties,logger);
            value.LogFileNameOffset=offsetof(Properties,file);
        }
    };
    template<class Control>
    static void flush(const PMTraceSession& session,const GUID& guid,Control control){
        // Only StartTrace's controller handle can request early delivery.
        // Never address a session by name, or pass the consumer's trace handle.
        if(!session.mIsRealtimeSession||!session.mSessionHandle)return;
        Properties props;
        props.value.Wnode.Guid=guid;
        control(session.mSessionHandle,nullptr,&props.value,EVENT_TRACE_CONTROL_FLUSH);
    }
    template<class Start,class Control>
    ULONG open(Start start,Control control)const{
        ULONG rc=start();
        if(rc!=ERROR_ALREADY_EXISTS)return rc;
        Properties props;
        auto& p=props.value;
        rc=control(&p,EVENT_TRACE_CONTROL_QUERY);
        if(rc==ERROR_WMI_INSTANCE_NOT_FOUND)return start();
        if(rc)return rc;
        if(!IsEqualGUID(p.Wnode.Guid,guid)||!(p.LogFileMode&EVENT_TRACE_REAL_TIME_MODE))
            return ERROR_ALREADY_EXISTS;
        rc=control(&p,EVENT_TRACE_CONTROL_STOP);
        return !rc||rc==ERROR_WMI_INSTANCE_NOT_FOUND?start():rc;
    }
};
class TraceCore {
    HANDLE liveLock_=nullptr;
    GUID liveGuid_{};
    DWORD pid_=0;
    PMTraceConsumer consumer_{2048};
    PMTraceSession session_{};
    TRACEHANDLE handle_=INVALID_PROCESSTRACE_HANDLE;
    std::vector<ProcessEvent> processes_;
    std::vector<std::shared_ptr<PresentEvent>> presents_;
    bool opened_=false, firstEvent_=true;
public:
    TraceCore()=default;
    TraceCore(const TraceCore&)=delete;
    TraceCore& operator=(const TraceCore&)=delete;
    ~TraceCore(){stop();}
    ULONG open(DWORD pid,const wchar_t* etlPath=nullptr,bool display=false){
        if(!pid||opened_)return ERROR_INVALID_PARAMETER;
        pid_=pid;
        consumer_.mTrackDisplay=display;
        consumer_.mTrackGPU=false;
        consumer_.mTrackInput=false;
        consumer_.mFilteredProcessIds=true;
        consumer_.AddTrackedProcessForFiltering(pid);
        // Bounded offline tests can drain synchronously after ProcessTrace.
        consumer_.mDisableOfflineBackpressure=etlPath!=nullptr;
        session_.mPMConsumer=&consumer_;
        ULONG rc;
        if(etlPath)rc=session_.Start(etlPath,L"FrameLite.Offline");
        else{
            DWORD desktop=0;
            if(!ProcessIdToSessionId(GetCurrentProcessId(),&desktop))return GetLastError();
            TraceIdentity id(desktop);
            SetLastError(ERROR_SUCCESS);
            liveLock_=CreateMutexW(nullptr,FALSE,L"Local\\FrameLite.PresentData.Owner");
            if(!liveLock_)return GetLastError();
            if(GetLastError()==ERROR_ALREADY_EXISTS){stop();return ERROR_BUSY;}
            rc=id.open([&]{return session_.Start(nullptr,id.name.c_str(),&id.guid);},
                [&](EVENT_TRACE_PROPERTIES* props,ULONG code){
                    return ControlTraceW(0,id.name.c_str(),props,code);
                });
            if(rc==ERROR_SUCCESS)liveGuid_=id.guid;
        }
        if(rc!=ERROR_SUCCESS){stop();return rc;}
        opened_=true;
        handle_=session_.mTraceHandle;
        consumer_.mDeferralTimeLimit=frequency()*2;
        return ERROR_SUCCESS;
    }
    uint64_t frequency() const { return static_cast<uint64_t>(session_.mTimestampFrequency.QuadPart); }
    void include(DWORD pid){ consumer_.AddTrackedProcessForFiltering(pid); }
    void exclude(DWORD pid){ consumer_.RemoveTrackedProcessForFiltering(pid); }
    void flushFirstBatch(){
        // Best effort only. A failed flush leaves normal ETW delivery intact.
        if(opened_&&liveLock_)TraceIdentity::flush(session_,liveGuid_,ControlTraceW);
    }
    ULONG process(){
        // Use a local copy. The control thread closes its session handle to wake us.
        TRACEHANDLE handle=handle_;
        if(handle==INVALID_PROCESSTRACE_HANDLE)return ERROR_INVALID_HANDLE;
        return ProcessTrace(&handle,1,nullptr,nullptr);
    }
    void stop(){
        if(opened_){session_.Stop();opened_=false;}
        if(liveLock_){CloseHandle(liveLock_);liveLock_=nullptr;}
    }
    template<class F> void drainAll(F callback){
        processes_.clear();
        consumer_.DequeueProcessEvents(processes_);
        consumer_.DequeuePresentEvents(presents_);
        for(const auto& event:presents_){
            if(!event||!event->PresentStartTime)continue;
            // PresentData marks all records queued at the first completion lost.
            // With display tracking off a successful, matched DXGI/D3D9 Start/Stop
            // still has a usable starting timestamp. Only allow it as time zero.
            const bool baseline=firstEvent_ && !consumer_.mTrackDisplay &&
                event->Runtime!=Runtime::Other && event->TimeInPresent>0 &&
                event->FinalState==PresentResult::Presented && !event->PresentFailed;
            firstEvent_=false;
            callback(event->ProcessId,event->SwapChainAddress,event->PresentStartTime,
                     event->PresentFailed||(event->IsLost&&!baseline));
        }
        presents_.clear();
    }
    template<class F> void drain(F callback){
        drainAll([&](DWORD pid,uint64_t chain,uint64_t at,bool gap){
            if(pid==pid_)callback(chain,at,gap);
        });
    }
    // Only query these after the consumer has stopped and joined.
    bool lost()const {
        return session_.mNumBuffersLost||session_.mNumEventsLost||consumer_.mNumOverflowedPresents;
    }
};
}
