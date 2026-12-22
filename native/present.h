#pragma once

#include "trace_core.h"
#include "present_frames.h"
#include <thread>
#include <mutex>
#include <utility>
#include <atomic>

namespace fl {
inline uint64_t qpcNow(){
    LARGE_INTEGER v{};
    QueryPerformanceCounter(&v);
    return static_cast<uint64_t>(v.QuadPart);
}

// A single trace can observe an active game and a pending foreground game.
// ProcessTrace blocks, so ownership and shutdown are handled off the UI thread.
template<class Core> class BasicPresent {
    struct Demand {
        DWORD main=0, next=0;
        bool display=false;
        MarkerMode markers=MarkerMode::Off;
        bool contains(DWORD pid) const {return pid && (pid==main||pid==next);}
        bool empty() const {return !main&&!next;}
    };
    HANDLE change_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    std::thread service_;
    std::mutex lock_;
    Demand wanted_;
    Core* active_=nullptr; // borrowed only under lock_
    bool quit_=false;
    ULONG error_=0;
    bool full_=false,drained_=false;
    uint64_t generation_=0;
    DWORD closingPid_=0;
    uint64_t until_=0,tailHz_=0,tailGeneration_=0;
    std::vector<Submission> tail_;
    bool lost_=false;
    void run(){
        for(;;){
            WaitForSingleObject(change_,INFINITE);
            Demand selected;
            {
                std::lock_guard<std::mutex> guard(lock_);
                if(quit_)return;
                if(wanted_.empty()||error_)continue;
                selected=wanted_;
            }
            Core trace;
            ULONG rc=trace.open(selected.main?selected.main:selected.next,nullptr,selected.display);
            if(rc!=ERROR_SUCCESS){
                std::lock_guard<std::mutex> guard(lock_);
                if(!wanted_.empty())error_=rc;
                continue;
            }
            if(selected.main&&selected.next)trace.include(selected.next);
            if(selected.markers!=MarkerMode::Off)trace.markers(selected.markers);
            std::thread pump;
            ULONG exitCode=ERROR_SUCCESS;
            try {pump=std::thread([&]{exitCode=trace.process();});}
            catch(...){
                trace.stop();
                std::lock_guard<std::mutex> guard(lock_);
                error_=ERROR_NOT_ENOUGH_MEMORY;
                continue;
            }
            {
                std::lock_guard<std::mutex> guard(lock_);
                active_=&trace;full_=selected.display;drained_=false;++generation_;
            }
            HANDLE wait[]={change_,pump.native_handle()};
            bool unexpected=false;
            // A game's HWND can predate the swap chain. If the first flush
            // arrived before rendering started, allow one more inside the
            // short automatic probe. Never poll a steady or manual capture.
            DWORD delay=!selected.main&&selected.next&&!selected.display?190:INFINITE;
            bool retried=false;
            for(;;){
                DWORD signal=WaitForMultipleObjects(2,wait,FALSE,delay);
                delay=INFINITE; // a changed demand cancels the original probe
                if(signal==WAIT_TIMEOUT){
                    bool flush;
                    {
                        std::lock_guard<std::mutex> guard(lock_);
                        flush=!drained_&&!wanted_.main&&wanted_.next==selected.next&&!wanted_.display;
                    }
                    // The service owns this session until stop() below.
                    // Never hold the UI's poll/request lock over ControlTrace.
                    if(flush){
                        trace.flushFirstBatch();
                        if(!retried){retried=true;delay=1200;}
                    }
                    continue;
                }
                std::unique_lock<std::mutex> guard(lock_);
                unexpected=signal!=WAIT_OBJECT_0;
                if(unexpected||quit_||wanted_.empty()||selected.display!=wanted_.display){
                    active_=nullptr;
                    break;
                }
                for(DWORD p:{wanted_.main,wanted_.next})if(p&&!selected.contains(p))trace.include(p);
                for(DWORD p:{selected.main,selected.next})if(p&&!wanted_.contains(p))trace.exclude(p);
                bool changeMarkers=selected.markers!=wanted_.markers;
                selected=wanted_;
                guard.unlock();
                if(changeMarkers)trace.markers(selected.markers);
            }
            trace.stop();
            pump.join();
            {
                std::lock_guard<std::mutex> guard(lock_);
                if(quit_)return;
                if(closingPid_){
                    trace.drainAll([&](const Submission& item){
                        if(item.pid==closingPid_&&item.time<=until_)tail_.push_back(item);
                    });
                    lost_=trace.lost();
                    closingPid_=0;
                }
                if(unexpected&&!wanted_.empty())error_=exitCode?exitCode:ERROR_OPERATION_ABORTED;
                if(!wanted_.empty()&&!error_)SetEvent(change_);
            }
        }
    }
public:
    ~BasicPresent(){shutdown();if(change_)CloseHandle(change_);}
    void shutdown(){
        if(!service_.joinable())return;
        {std::lock_guard<std::mutex> guard(lock_);quit_=true;wanted_={};}
        SetEvent(change_);service_.join();
    }
    void request(DWORD main,DWORD next,bool display,MarkerMode markers=MarkerMode::Off){
        std::lock_guard<std::mutex> guard(lock_);
        if(quit_)return;
        if(main==next)next=0;
        if(wanted_.main==main&&wanted_.next==next&&wanted_.display==display&&wanted_.markers==markers)return;
        wanted_={main,next,display,markers};
        if(wanted_.empty())error_=0;
        if(!change_){error_=ERROR_NOT_ENOUGH_MEMORY;return;}
        if(!service_.joinable()&&!wanted_.empty()){
            try{service_=std::thread(&BasicPresent::run,this);}
            catch(...){error_=ERROR_NOT_ENOUGH_MEMORY;return;}
        }
        SetEvent(change_);
    }
    void stop(){request(0,0,false);}
    // Stop flushes the last ETW buffers asynchronously. Accept only frames
    // already submitted at the instant of the stop command.
    bool finish(DWORD pid,uint64_t until){
        std::lock_guard<std::mutex> guard(lock_);
        if(!active_||!wanted_.contains(pid)||closingPid_)return false;
        closingPid_=pid;until_=until;tail_.clear();lost_=false;
        tailHz_=active_->frequency();tailGeneration_=generation_;
        wanted_={};error_=0;
        SetEvent(change_);
        return true;
    }
    bool takeFinal(std::vector<Submission>& out,uint64_t& freq,uint64_t& gen,bool& lost){
        std::lock_guard<std::mutex> guard(lock_);
        if(closingPid_)return false;
        freq=tailHz_;gen=tailGeneration_;lost=lost_;out.clear();out.swap(tail_);
        return true;
    }
    // The lock guards only pointer lifetime and queue draining. Sorting and
    // rendering never hold this lock. All batches are timestamped by ETW.
    ULONG poll(std::vector<Submission>& out,uint64_t& frequency,uint64_t& generation){
        out.clear();frequency=0;
        std::lock_guard<std::mutex> guard(lock_);
        if(error_)return error_;
        if(active_&&full_==wanted_.display&&!wanted_.empty()){
            frequency=active_->frequency();
            generation=generation_;
            active_->drainAll([&](const Submission& item){
                if(wanted_.contains(item.pid)||(item.kind==EventKind::LostMarkers&&wanted_.markers!=MarkerMode::Off))
                    out.push_back(item);
            });
            if(!drained_)for(const auto& item:out)if(item.kind==EventKind::Submit&&!item.gap){drained_=true;break;}
        }
        return ERROR_SUCCESS;
    }
};
using Present = BasicPresent<TraceCore>;

// Unconfirmed candidates keep their own intervals until promoted. This keeps a
// foreground switch from contaminating the old game's Low or erasing its data.
class FrameTarget {
    uint64_t cutoff_=0, generation_=0;
    PresentFrames frames_{0};
    bool breakPending_=false;
public:
    DWORD pid=0;
    std::vector<uint32_t> seed;
    void begin(DWORD process,uint64_t cutoff=qpcNow()){
        pid=process;cutoff_=cutoff;generation_=0;frames_.clear();seed.clear();breakPending_=false;
    }
    bool confirmed()const{return frames_.confirmed()&&!breakPending_;}
    // A few valid intervals at the deadline are a late first batch, not
    // silence. Let the next buffer confirm them without restarting ETW.
    bool timedOut(uint64_t now,uint64_t since,bool allowLate)const{
        return pid&&since&&now>=since&&now-since>=(allowLate&&!breakPending_&&!seed.empty()?4500u:3000u);
    }
    uint64_t chain()const{return frames_.primaryChain();}
    template<class F,class R>
    void accept(const Submission& s,uint64_t freq,uint64_t generation,F frame,R reset){
        if(s.kind!=EventKind::Submit||!pid||s.pid!=pid||s.time<cutoff_||!freq)return;
        if(generation_!=generation){
            if(generation_)breakPending_=true;
            frames_=PresentFrames(freq);generation_=generation;
        }
        if(s.gap){if(frames_.invalidate(s.chain))breakPending_=true;return;}
        if(breakPending_){frames_.clear();reset();breakPending_=false;}
        frames_.add(s.chain,s.time,frame,reset);
    }
    void preview(const Submission& s,uint64_t freq,uint64_t generation){
        accept(s,freq,generation,[&](uint32_t us){if(seed.size()<8192)seed.push_back(us);},[&]{seed.clear();});
    }
};

// Foreground debounce, negative cache and a bounded trial period. A new PID
// never inherits a previous game's samples. Time values here are monotonic ms.
struct Discovery {
    DWORD seen=0,quiet=0,focusedPid=0;
    uint64_t since=0,retry=0;
    HWND window=nullptr,quietWindow=nullptr,focusedWindow=nullptr;
    // Track actual foreground transitions independently from the candidate.
    // While the dashboard is in front these may be different processes.
    bool focus(DWORD pid,HWND hwnd){
        if(focusedPid==pid&&focusedWindow==hwnd)return false;
        focusedPid=pid;focusedWindow=hwnd;
        if(pid&&pid==quiet){quiet=0;quietWindow=nullptr;retry=0;}
        return true;
    }
    bool cooling(DWORD pid,HWND hwnd,uint64_t now)const{
        return pid&&pid==quiet&&hwnd==quietWindow&&now<retry;
    }
    bool ready(DWORD pid,HWND hwnd,uint64_t now,bool fast=false){
        if(pid!=seen||hwnd!=window){seen=pid;window=hwnd;since=now;}
        return pid&&!cooling(pid,hwnd,now)&&(fast||now-since>=350);
    }
    void reject(DWORD pid,uint64_t now,bool engine=false){
        bool repeated=quiet==pid&&quietWindow==window;
        quiet=pid;quietWindow=window;
        retry=now+(engine?(repeated?5000:1500):20000);
    }
};
} // namespace fl
