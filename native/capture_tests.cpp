#include "present.h"
#include "report.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <vector>
using namespace fl;

// A stalled logger consuming DXGI elsewhere must not block our session.
static_assert(PMTraceSession::LiveMode & EVENT_TRACE_REAL_TIME_MODE);
static_assert(PMTraceSession::LiveMode & EVENT_TRACE_INDEPENDENT_SESSION_MODE);
static_assert(PMTraceSession::LiveMode & EVENT_TRACE_STOP_ON_HYBRID_SHUTDOWN);
static_assert(!(PMTraceSession::LiveMode & (EVENT_TRACE_PRIVATE_LOGGER_MODE |
                                          EVENT_TRACE_PERSIST_ON_HYBRID_SHUTDOWN)));

// Emulate a blocked ProcessTrace, including its final delivery during Stop.
struct TestCore {
    inline static std::atomic<int> sessions{0}, opens{0}, readers{0};
    inline static std::atomic<bool> refuse{false},silent{false};
    inline static std::atomic<int> flushes{0};
    inline static HANDLE flushGate=nullptr;
    ULONGLONG started=0;
    HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::vector<Submission> delivered;
    ULONG open(DWORD id,const wchar_t*,bool){
        ++opens;
        if(refuse)return ERROR_ACCESS_DENIED;
        ++sessions;
        started=GetTickCount64();
        if(!silent)delivered.push_back({id,101,10000,false});
        return ERROR_SUCCESS;
    }
    void include(DWORD){}
    void exclude(DWORD){}
    inline static std::atomic<MarkerMode> marked{MarkerMode::Off};
    void markers(MarkerMode enabled){marked=enabled;}
    void flushFirstBatch(){
        assert(GetTickCount64()-started>=160);
        ++flushes;
        if(flushGate)assert(WaitForSingleObject(flushGate,1500)==WAIT_OBJECT_0);
    }
    uint64_t frequency()const{return 1000000;}
    ULONG process(){
        ++readers;
        WaitForSingleObject(done,INFINITE);
        delivered.push_back({7,101,20000,false});
        delivered.push_back({7,101,30000,false});
        delivered.push_back({8,101,15000,false});
        --readers;
        return 0;
    }
    void stop(){--sessions;SetEvent(done);}
    bool lost(){return false;}
    template<class F>void drainAll(F cb){
        for(auto s:delivered)cb(s);
        delivered.clear();
    }
    ~TestCore(){CloseHandle(done);}
};

template<class F>void waitFor(F ready){
    for(int i=0;i!=500;++i){if(ready())return;Sleep(3);}
    std::puts("TIMEOUT");std::abort();
}

static void earlyDelivery(){
    // Exercise control argument selection without creating a live ETW session.
    TraceIdentity local(3);
    PMTraceSession mock{};
    mock.mTraceHandle=23;
    int calls=0;
    auto control=[&](TRACEHANDLE handle,const wchar_t* name,EVENT_TRACE_PROPERTIES* p,ULONG code){
        ++calls;
        assert(handle==17&&!name&&code==EVENT_TRACE_CONTROL_FLUSH);
        assert(IsEqualGUID(p->Wnode.Guid,local.guid)&&p->LoggerNameOffset>=sizeof(*p)&&
            p->LogFileNameOffset>p->LoggerNameOffset&&p->Wnode.BufferSize>p->LogFileNameOffset);
        return ERROR_ACCESS_DENIED; // optional optimization must not terminate a trace
    };
    mock.mSessionHandle=17;
    TraceIdentity::flush(mock,local.guid,control);
    mock.mIsRealtimeSession=true;mock.mSessionHandle=0;
    TraceIdentity::flush(mock,local.guid,control);
    assert(!calls); // offline and consumer-only
    mock.mSessionHandle=17;
    TraceIdentity::flush(mock,local.guid,control);
    assert(calls==1);

    std::vector<Submission> batch;
    uint64_t freq=0,gen=0;
    TestCore::flushes=0;
    {
        BasicPresent<TestCore> fast;
        fast.request(0,7,false);
        waitFor([&]{return !fast.poll(batch,freq,gen)&&!batch.empty();});
        Sleep(270);
        assert(!TestCore::flushes); // first PID data already drained
    }
    TestCore::silent=true;
    TestCore::flushGate=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(TestCore::flushGate);
    {
        BasicPresent<TestCore> probe;
        probe.request(0,7,false);
        waitFor([&]{return TestCore::flushes==1;});
        // Poll must not wait behind the slow mock ControlTraceW.
        assert(!probe.poll(batch,freq,gen)&&freq&&batch.empty());
        SetEvent(TestCore::flushGate);
        Sleep(270);
        assert(TestCore::flushes==1);
        probe.request(7,8,false); // ongoing capture plus a second candidate
        Sleep(270);
        assert(TestCore::flushes==1);
    }
    CloseHandle(TestCore::flushGate);TestCore::flushGate=nullptr;
    {
        // No swap chain yet at 190 ms. Allow one late flush and check
        // that a silent foreground window cannot turn it into a timer.
        BasicPresent<TestCore> late;
        late.request(0,7,false);
        waitFor([&]{return TestCore::flushes==3;});
        Sleep(1350);
        assert(TestCore::flushes==3);
    }
    {
        BasicPresent<TestCore> manual,extended,promoted;
        manual.request(7,0,false);
        extended.request(0,7,true);
        promoted.request(0,8,false);
        waitFor([&]{return TestCore::readers==3;});
        promoted.request(8,0,false); // manual selection during a pending trial
        Sleep(270);
        assert(TestCore::flushes==3);
    }
    TestCore::silent=false;
    assert(!TestCore::sessions&&!TestCore::readers);
    std::puts("Early delivery: bounded startup retry, non-blocking poll, no active, fast or offline flush.");
}

static void recoverOrphan(){
    TraceIdentity local(4),other(5);
    TraceIdentity screen(4,true);
    assert(local.name!=screen.name&&!IsEqualGUID(local.guid,screen.guid));
    assert(local.name!=other.name&&!IsEqualGUID(local.guid,other.guid));
    for(ULONG rc:{ERROR_SUCCESS,ERROR_ACCESS_DENIED,ERROR_ALREADY_EXISTS}){
        for(bool ours:{false,true}){
            int opens=0,queries=0,stops=0;
            auto result=local.open([&]()->ULONG{return ++opens==1?rc:ERROR_SUCCESS;},
                [&](EVENT_TRACE_PROPERTIES* p,ULONG code)->ULONG{
                    if(code==EVENT_TRACE_CONTROL_QUERY){
                        ++queries;p->Wnode.Guid=ours?local.guid:other.guid;p->LogFileMode=EVENT_TRACE_REAL_TIME_MODE;
                    }else{assert(code==EVENT_TRACE_CONTROL_STOP);++stops;}
                    return ERROR_SUCCESS;
                });
            bool retry=rc==ERROR_ALREADY_EXISTS&&ours;
            assert(queries==int(rc==ERROR_ALREADY_EXISTS)&&stops==int(retry));
            assert(opens==1+int(retry)&&result==(retry?0:rc));
        }
    }
}
int main(){
    recoverOrphan();
    Discovery d;
    assert(!d.ready(2,nullptr,10)&&!d.ready(2,nullptr,230)&&d.ready(2,nullptr,360));
    d.reject(2,400);
    assert(!d.ready(2,nullptr,8000)&&d.ready(2,nullptr,20400));
    assert(!d.ready(0,nullptr,21000));
    auto game=reinterpret_cast<HWND>(17),other=reinterpret_cast<HWND>(19);
    assert(d.focus(7,game)&&d.ready(7,game,21010,true));
    d.reject(7,21020,true);
    assert(!d.focus(7,game)&&!d.ready(7,game,22519,true));
    assert(d.ready(7,game,22520,true));
    d.reject(7,22520,true);
    assert(d.retry==27520&&d.focus(8,other));
    // A focus change never fabricates intervals. It merely permits a fresh trial.
    assert(d.cooling(7,game,22600)&&d.focus(7,game)&&d.ready(7,game,22601,true));
    d.reject(7,22602);
    assert(!d.ready(7,game,22700,true)&&!d.ready(7,other,22701));
    assert(d.ready(7,other,23051)&&!d.ready(0,nullptr,23052,true));
    std::puts("Late start: immediate engine checks, quiet-window retry and focus return passed.");
    FrameTarget active,pending;
    {
        FrameTarget late;late.begin(6,1000);
        assert(!late.timedOut(9999,0,true)&&late.timedOut(3100,100,true));
        for(unsigned i=0;i<3;++i)late.preview({6,2,1000+i*8200u,false},1000000,1);
        assert(!late.confirmed()&&late.seed.size()==2);
        assert(!late.timedOut(3100,100,true)&&late.timedOut(3100,100,false));
        assert(!late.timedOut(4599,100,true)&&late.timedOut(4600,100,true));
        for(unsigned i=3;i<6;++i)late.preview({6,2,1000+i*8200u,false},1000000,1);
        assert(late.confirmed()&&late.seed==std::vector<uint32_t>(5,8200));
        late.begin(7,1000);
        assert(late.timedOut(3100,100,true));
    }
    active.begin(7,1000);pending.begin(8,1000);
    for(unsigned i=0;i<12;++i){
        active.preview({7,3,1000+i*8000u,false,EventKind::Native},1000000,1);
        active.preview({7,3,1000+i*8000u,false,EventKind::Shown},1000000,1);
    }
    assert(!active.confirmed()&&active.seed.empty());
    {
        BasicPresent<TestCore> selected;
        int old=TestCore::opens;
        for(auto mode:{MarkerMode::Native,MarkerMode::Game,MarkerMode::Pc,MarkerMode::Off}){
            selected.request(7,0,false,mode);
            waitFor([&]{return TestCore::marked.load()==mode;});
        }
        assert(TestCore::opens==old+1);
    }
    TestCore::opens=0;
    for(unsigned i=0;i<8;++i){
        for(DWORD pid:{7u,8u}){
            Submission event{pid,3,1000+i*(pid==7?8000u:16000u),false};
            active.preview(event,1000000,1);
            pending.preview(event,1000000,1);
        }
    }
    assert(active.confirmed()&&pending.confirmed());
    assert(active.seed==std::vector<uint32_t>(7,8000)&&pending.seed==std::vector<uint32_t>(7,16000));
    active.preview({7,55,60000,false},1000000,1);
    active.preview({7,55,62000,true},1000000,1);
    active.preview({7,3,65000,false},1000000,1);
    assert(active.confirmed()&&active.seed.size()==8);
    active.begin(7,90000);
    active.preview({7,3,85000,false},1000000,1);
    active.preview({7,3,92000,false},1000000,1);
    assert(active.seed.empty());
    active.preview({7,3,100000,false},1000000,1);
    assert(active.seed==std::vector<uint32_t>{8000});

    BasicPresent<TestCore> controller;
    std::vector<Submission> batch;
    uint64_t freq=0,gen=0;
    bool lost=false;
    assert(!TestCore::opens);
    TestCore::refuse=true;
    controller.request(7,0,false);
    waitFor([&]{return controller.poll(batch,freq,gen)==ERROR_ACCESS_DENIED;});
    for(int i=0;i<100;++i)controller.request(7,0,false);
    assert(TestCore::opens==1);
    controller.stop();TestCore::refuse=false;
    for(int i=0;i<30;++i){
        controller.request(0,7,false);
        waitFor([&]{return !controller.poll(batch,freq,gen)&&!batch.empty();});
        assert(batch.size()==1&&batch[0].pid==7&&batch[0].time==10000);
        controller.request(7,8,false);
        assert(controller.finish(7,20000));
        waitFor([&]{return controller.takeFinal(batch,freq,gen,lost);});
        assert(!lost&&freq==1000000&&batch.size()==1&&batch.front().time==20000);
        assert(!TestCore::sessions&&!TestCore::readers);
    }
    // A process may exit between normal batches. Stop delivers two more
    // intervals from this target plus a record for a different PID.
    controller.request(7,0,false);
    waitFor([&]{return !controller.poll(batch,freq,gen)&&!batch.empty();});
    FrameTarget exited;exited.begin(7,1);
    Capture capture(1,L"exit.exe",7,60,false);
    const auto feed=[&]{
        for(auto& event:batch)exited.accept(event,freq,gen,
            [&](uint32_t us){capture.add(us);},[]{assert(false);});
    };
    feed();
    assert(!capture.hasFrames()&&controller.finish(7,31000));
    waitFor([&]{return controller.takeFinal(batch,freq,gen,lost);});
    assert(!lost&&batch.size()==2);
    feed();
    assert(Report(capture).rows==std::vector<uint32_t>(2,10000));
    std::puts("Process exit: final ETW batch included once in export, unrelated PID excluded.");
    controller.shutdown();
    earlyDelivery();
    std::puts("Capture lifecycle passed: idle, foreground, backoff, two PIDs, reset, privilege refusal, 30 stops and tail cutoff.");
}
