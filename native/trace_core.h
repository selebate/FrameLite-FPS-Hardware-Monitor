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
class TraceCore {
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
        auto name=L"FrameLite.PresentData."+std::to_wstring(GetCurrentProcessId());
        ULONG rc=session_.Start(etlPath,name.c_str());
        if(rc!=ERROR_SUCCESS)return rc;
        opened_=true;
        handle_=session_.mTraceHandle;
        consumer_.mDeferralTimeLimit=frequency()*2;
        return ERROR_SUCCESS;
    }
    uint64_t frequency() const { return static_cast<uint64_t>(session_.mTimestampFrequency.QuadPart); }
    void include(DWORD pid){ consumer_.AddTrackedProcessForFiltering(pid); }
    void exclude(DWORD pid){ consumer_.RemoveTrackedProcessForFiltering(pid); }
    ULONG process(){
        // Use a local copy. The control thread closes its session handle to wake us.
        TRACEHANDLE handle=handle_;
        if(handle==INVALID_PROCESSTRACE_HANDLE)return ERROR_INVALID_HANDLE;
        return ProcessTrace(&handle,1,nullptr,nullptr);
    }
    void stop(){
        if(opened_){session_.Stop();opened_=false;}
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
