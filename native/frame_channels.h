#pragma once
#include "frame_options.h"
#include "reflex_events.h"
#include <array>
#include <deque>
#include <memory>
#include <vector>

namespace fl {

// Durations use the source QPC clock. A late batch from Windows is one set of
// sample times, never a set of near-zero intervals measured on the UI thread.
class FrameChannels {
    struct Mean {
        struct Sample {uint64_t time,duration;};
        std::vector<Sample> data;
        size_t first=0;
        uint64_t sum=0,previous=0,delivered=0;
        void clear(){data.clear();first=0;sum=previous=delivered=0;}
        void add(uint64_t at,uint64_t duration,uint64_t hz){
            if(!duration||(!data.empty()&&at<=data.back().time))return;
            while(first<data.size()&&(at-data[first].time>hz||data.size()-first>=4096))
                sum-=data[first++].duration;
            if(first>=128&&first>=data.size()/2){
                data.erase(data.begin(),data.begin()+first);first=0;
            }
            data.push_back({at,duration});sum+=duration;delivered=0;
        }
        void frame(uint64_t at,uint64_t hz){
            if(at<=previous)return;
            if(previous&&at-previous>hz*2)clear();
            if(previous)add(at,at-previous,hz);
            previous=at;
        }
        void settle(uint64_t now){
            // A new batch may itself be over two seconds old. Use its arrival
            // only for expiry. Empty polls never extend a stalled stream.
            if(!delivered&&!data.empty())delivered=now;
        }
        double ms(uint64_t now,uint64_t hz)const{
            if(first==data.size()||!hz)return 0;
            const uint64_t fresh=delivered?delivered:data.back().time;
            if(now<fresh||now-fresh>2*hz)return 0;
            return double(sum)*1000./double(hz)/double(data.size()-first);
        }
    };
    struct Mark {
        uint64_t id=0,sim=0,present=0,input=0,end=0;
        DWORD thread=0;
    };
    // The two consumers deliver in different sized batches. Join completed
    // calls by frame ID, target PID, thread and QPC, never by arrival order.
    struct Pc {
        std::deque<uint64_t> pending;
        std::deque<Submission> displays;
        Mean input,processing;
        uint64_t lastInput=0,lastTag=0,carry=0;
    };
    static constexpr size_t capacity=1024;
    using Marks=std::array<Mark,capacity>;
    std::unique_ptr<Marks> marks_;
    std::unique_ptr<Pc> pc_;
    Mean native_,display_,game_;
    FrameOptions options_{};
    uint64_t hz_=0,cutoff_=0,lastNative_=0,chain_=0;
    DWORD pid_=0;
    bool bound_=false;

    void clearMarkers(){
        native_.clear();game_.clear();lastNative_=0;
        if(marks_)marks_->fill({});
        if(pc_)*pc_={};
    }
    void match(){
        auto& pc=*pc_;
        while(!pc.pending.empty()&&!pc.displays.empty()){
            auto id=pc.pending.front();
            const auto& m=(*marks_)[id%capacity];
            if(m.id!=id||!m.present){pc.pending.pop_front();continue;}
            auto& d=pc.displays.front();
            if(d.submit<m.present){pc.displays.pop_front();continue;}
            // A frame submitted without being shown has no display latency.
            // Carry its sampled input to the following displayed frame.
            if(pc.pending.size()>1){
                auto next=pc.pending[1];
                const auto& later=(*marks_)[next%capacity];
                if(later.id==next&&later.present&&later.present<=d.submit){
                    if(m.input)pc.carry=m.input;
                    pc.pending.pop_front();continue;
                }
            }
            if(!m.end&&pc.pending.size()==1)break;
            if(!m.end||d.submit>m.end){
                pc.pending.pop_front();pc.carry=0;continue;
            }
            if(m.thread!=d.thread||!m.thread){pc.displays.pop_front();continue;}
            // The simulation and Present marker must belong to the same
            // application frame. The first matching display is used once.
            const uint64_t input=m.input?m.input:pc.carry;
            if(m.sim&&d.time>=m.present&&d.time-m.sim<hz_){
                if(input&&input<=m.sim&&m.sim-input<=hz_/2)
                    pc.input.add(d.time,m.sim-input,hz_);
                pc.processing.add(d.time,d.time-m.sim,hz_);
            }
            pc.carry=0;
            pc.pending.pop_front();pc.displays.pop_front();
        }
    }
public:
    // Reordering or adding a second metric must not blank an already live
    // channel or force a restart of the underlying Present stream.
    void select(FrameOptions options){
        if(!options.nativeRate)native_.clear();
        if(!options.displayRate)display_.clear();
        if(!options.gameLatency)game_.clear();
        if(!options.markers())lastNative_=0;
        if(!options.markers())marks_.reset();
        else if(!marks_)marks_=std::make_unique<Marks>();
        if(!options.pcLatency)pc_.reset();
        else if(!pc_)pc_=std::make_unique<Pc>();
        options_=options;
    }
    void begin(DWORD pid,uint64_t freq,uint64_t now,FrameOptions options){
        pid_=pid;hz_=freq;cutoff_=now;
        display_.clear();bound_=false;
        select(options);
        clearMarkers();
    }
    void bind(uint64_t primary){
        if(bound_&&primary!=chain_){clearMarkers();display_.clear();}
        chain_=primary;bound_=true;
    }
    bool wantsDisplay(uint64_t now)const{
        return options_.displayRate||(pc_&&pc_->lastTag&&now>=pc_->lastTag&&now-pc_->lastTag<=5*hz_);
    }
    void receive(const Submission& s){
        if(s.kind==EventKind::LostMarkers){clearMarkers();return;}
        if(!hz_||!pid_||s.pid!=pid_||s.time<cutoff_||!s.time||s.kind==EventKind::Submit)return;
        if(s.kind==EventKind::Shown){
            if(!bound_||s.chain!=chain_||s.submit<cutoff_)return;
            if(s.gap){
                display_.clear();
                if(pc_){
                    pc_->displays.clear();pc_->pending.clear();pc_->carry=0;
                    pc_->input.clear();pc_->processing.clear();
                }
                return;
            }
            if(s.time<s.submit)return;
            if(options_.displayRate)display_.frame(s.time,hz_);
            if(pc_&&pc_->lastTag){
                if(pc_->displays.size()>=capacity)pc_->displays.pop_front();
                pc_->displays.push_back(s);
            }
            return;
        }
        if(!marks_)return;
        if(s.kind==EventKind::Input){
            if(pc_)pc_->lastInput=s.time;
            return;
        }
        auto& m=(*marks_)[s.chain%capacity];
        if(m.id!=s.chain)m={s.chain};
        if(s.kind==EventKind::Simulation){
            if(!m.sim)m.sim=s.time;
        }else if(s.kind==EventKind::Ping){
            if(pc_&&pc_->lastInput&&s.time>=pc_->lastInput&&s.time-pc_->lastInput<=hz_/2){
                m.input=pc_->lastInput;
                pc_->lastTag=s.time;pc_->lastInput=0;
            }
        }else if(s.kind==EventKind::PresentEnd){
            if(pc_&&m.present&&m.thread==s.thread&&s.time>=m.present)m.end=s.time;
        }else if(s.kind==EventKind::Native){
            if(m.present||s.time<=lastNative_)return;
            m.present=lastNative_=s.time;m.thread=s.thread;
            if(options_.nativeRate)native_.frame(s.time,hz_);
            if(!m.sim||s.time<=m.sim||s.time-m.sim>hz_)return;
            if(options_.gameLatency)game_.add(s.time,s.time-m.sim,hz_);
            if(pc_&&pc_->lastTag){
                if(pc_->pending.size()>=capacity)pc_->pending.pop_front();
                pc_->pending.push_back(m.id);
            }
        }
    }
    // Join after each ETW batch even when the UI refresh is set to 10 seconds.
    void settle(uint64_t arrival){
        native_.settle(arrival);display_.settle(arrival);game_.settle(arrival);
        if(pc_){match();pc_->input.settle(arrival);pc_->processing.settle(arrival);}
    }
    FrameDetails read(uint64_t now){
        FrameDetails out{};
        if(options_.nativeRate)out.nativeMs=native_.ms(now,hz_);
        if(options_.displayRate)out.displayMs=display_.ms(now,hz_);
        if(options_.gameLatency)out.gameMs=game_.ms(now,hz_);
        if(pc_){
            match();
            const auto input=pc_->input.ms(now,hz_),processing=pc_->processing.ms(now,hz_);
            if(input>0&&processing>0)out.pcMs=input+processing;
        }
        return out;
    }
};
} // namespace fl
