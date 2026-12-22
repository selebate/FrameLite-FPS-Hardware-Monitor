#pragma once

// PresentData is linked into this process. No console app, subprocess, CSV
// serialization or disk trace in live mode. One consumer per session.
#include <windows.h>
#include <memory>
#include <vector>
#include <string>
#include <PresentMonTraceConsumer.hpp>
#include <PresentMonTraceSession.hpp>
#include "reflex_events.h"

namespace fl {
// ETW names are machine-wide. The lock and identity both scope recovery to
// this Windows session, including collectors running outside the desktop UI.
struct TraceIdentity {
    std::wstring name;
    GUID guid;
    explicit TraceIdentity(DWORD desktop,bool screen=false)
        : name((screen?L"FrameLite.DisplayData.Session.":L"FrameLite.PresentData.Session.")+std::to_wstring(desktop)),
          guid{0x817a4003,0xd2c7,0x4681,{0x85,0xda,0xb3,0x45,0,0,0,0}} {
        if(screen)++guid.Data1;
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
    const bool screen_;
    bool markers_=false;
    pcl::Queue markerQueue_;
public:
    explicit TraceCore(bool screen=false):screen_(screen){}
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
            TraceIdentity id(desktop,screen_);
            if(!screen_){
                session_.mAuxProvider=pcl::provider;
                session_.mAuxContext=&markerQueue_;
                session_.mAuxEvent=pcl::Queue::receive;
            }
            SetLastError(ERROR_SUCCESS);
            liveLock_=CreateMutexW(nullptr,FALSE,screen_?L"Local\\FrameLite.DisplayData.Owner":L"Local\\FrameLite.PresentData.Owner");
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
    // Called only by the controller thread. A provider error affects auxiliary
    // metrics alone and must never force a switch to RTSS.
    void markers(MarkerMode mode){
        if(screen_||!opened_||!liveLock_)return;
        markerQueue_.select(mode);
        const bool enable=mode!=MarkerMode::Off;
        if(markers_==enable)return;
        const auto command=enable?EVENT_CONTROL_CODE_ENABLE_PROVIDER:EVENT_CONTROL_CODE_DISABLE_PROVIDER;
        if(EnableTraceEx2(session_.mSessionHandle,&pcl::provider,command,TRACE_LEVEL_VERBOSE,0,0,0,nullptr)==ERROR_SUCCESS)
            markers_=enable;
    }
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
        // Keep the selected filter through the final ETW buffer flush.
        if(opened_){
            if(markers_)EnableTraceEx2(session_.mSessionHandle,&pcl::provider,
                EVENT_CONTROL_CODE_DISABLE_PROVIDER,0,0,0,0,nullptr);
            session_.Stop();opened_=false;markers_=false;
        }
        if(liveLock_){CloseHandle(liveLock_);liveLock_=nullptr;}
    }
    template<class F> void drainAll(F callback){
        processes_.clear();
        consumer_.DequeueProcessEvents(processes_);
        consumer_.DequeuePresentEvents(presents_);
        if(session_.mAuxEvent)markerQueue_.drain(callback);
        for(const auto& event:presents_){
            if(!event||!event->PresentStartTime)continue;
            if(screen_||(liveLock_&&consumer_.mTrackDisplay)){
                if(event->IsLost||event->PresentFailed){
                    callback(Submission{event->ProcessId,event->SwapChainAddress,event->PresentStartTime,
                                        true,EventKind::Shown,event->ThreadId,event->PresentStartTime});
                }else if(event->FinalState==PresentResult::Presented){
                    for(const auto& sample:event->Displayed){
                        if(sample.first!=FrameType::Repeated&&sample.second>=event->PresentStartTime)
                            callback(Submission{event->ProcessId,event->SwapChainAddress,sample.second,
                                                false,EventKind::Shown,event->ThreadId,event->PresentStartTime});
                    }
                }
                if(screen_)continue;
            }
            // PresentData marks all records queued at the first completion lost.
            // With display tracking off a successful, matched DXGI/D3D9 Start/Stop
            // still has a usable starting timestamp. Only allow it as time zero.
            const bool baseline=firstEvent_ && !consumer_.mTrackDisplay &&
                event->Runtime!=Runtime::Other && event->TimeInPresent>0 &&
                event->FinalState==PresentResult::Presented && !event->PresentFailed;
            firstEvent_=false;
            callback(Submission{event->ProcessId,event->SwapChainAddress,event->PresentStartTime,
                                event->PresentFailed||(event->IsLost&&!baseline)});
        }
        presents_.clear();
    }
    template<class F> void drain(F callback){
        drainAll([&](const Submission& s){
            if(s.pid==pid_&&s.kind==EventKind::Submit)callback(s.chain,s.time,s.gap);
        });
    }
    // Only query these after the consumer has stopped and joined.
    bool lost()const {
        return session_.mNumBuffersLost||session_.mNumEventsLost||consumer_.mNumOverflowedPresents;
    }
};
// Display correlation is optional. Starting/stopping it never interrupts
// the lightweight capture, its history, Low measurements or the CSV.
struct DisplayCore : TraceCore {
    DisplayCore():TraceCore(true){}
};
}
