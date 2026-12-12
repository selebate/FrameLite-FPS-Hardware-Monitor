#include "present.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <vector>
using namespace fl;

// Emulate a blocked ProcessTrace, including its final delivery during Stop.
struct TestCore {
    inline static std::atomic<int> sessions{0}, opens{0}, readers{0};
    inline static std::atomic<bool> refuse{false};
    HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::vector<Submission> delivered;
    ULONG open(DWORD id,const wchar_t*,bool){
        ++opens;
        if(refuse)return ERROR_ACCESS_DENIED;
        ++sessions;
        delivered.push_back({id,101,10000,false});
        return ERROR_SUCCESS;
    }
    void include(DWORD){}
    void exclude(DWORD){}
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
        for(auto s:delivered)cb(s.pid,s.chain,s.time,s.gap);
        delivered.clear();
    }
    ~TestCore(){CloseHandle(done);}
};

template<class F>void waitFor(F ready){
    for(int i=0;i!=500;++i){if(ready())return;Sleep(3);}
    std::puts("TIMEOUT");std::abort();
}

static void recoverOrphan(){
    TraceIdentity local(4),other(5);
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
    FrameTarget active,pending;
    active.begin(7,1000);pending.begin(8,1000);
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
    controller.shutdown();
    std::puts("Capture lifecycle passed: idle, foreground, backoff, two PIDs, reset, privilege refusal, 30 stops and tail cutoff.");
}
