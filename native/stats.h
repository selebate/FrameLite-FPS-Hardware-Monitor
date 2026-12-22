#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "frame_options.h"

namespace fl {

struct GameReading {
    int count = 0, fps = 1, one = 1, tenth = 1;
    double meanMs = 1000.0;
};

struct Reading {
    GameReading game;
    FrameDetails details{};
    double average = 0, worstMs = 0, seconds = 0;
    double peaks[120]{};
    int count = 0;
    bool stale = true;
};

// Skip computations for hidden metrics while retaining every recorded interval.
struct ReadOptions {
    bool chart = true;
    bool worst = true;
    bool lows = true;
    unsigned lowSeconds = 1;
};

constexpr bool validLowSeconds(unsigned value){
    return value==1||value==10||value==30||value==60;
}

// One consumer thread owns a Stats instance. Durations and sums are in microseconds.
class Stats {
    using Clock = std::chrono::steady_clock;
    using Samples = std::vector<uint32_t>;
    static constexpr uint64_t second = 1000000;
    static constexpr uint64_t tick = 100000;
    static constexpr uint64_t staleAfter = 2 * second;

    // The recording and the recent second share one array. An interval ending
    // exactly one second ago still belongs to the recent sample.
    Samples data_, slow_;
    size_t start_ = 0, recentStart_ = 0;
    uint64_t window_, total_ = 0, recentTotal_ = 0, sinceTick_ = 0;
    Clock::time_point updated_{};
    // Keep the exact source-time range of the last 100 ms tick. A delayed
    // batch can cross many ticks; compute only the one the UI actually reads.
    struct FrameRange {size_t first=0,end=0;uint64_t sum=0;};
    FrameRange tickRange_;
    GameReading snapshot_;
    unsigned cachedLowSeconds_=0;
    double cachedPeaks_[120]{};
    bool chartReady_=false;
    size_t maxAt_=0,maxEnd_=0;

    static int rate(uint64_t sum, size_t n) {
        if(!sum)return 0;
        // floor(1,000,000 / mean_us + 0.5), including true zero on very long frames.
        return static_cast<int>((second * n + sum / 2) / sum);
    }

    // Keep an unsorted min-heap of the longest intervals. The second pass
    // may reuse the start of this buffer: no input beyond i is overwritten.
    static uint64_t tailSum(const uint32_t* data,size_t n,uint32_t* heap,size_t k){
        if(k==1)return *std::max_element(data,data+n);
        uint64_t sum=0;
        for(size_t i=0;i<k;++i){
            const uint32_t v=data[i];sum+=v;
            size_t pos=i;
            while(pos&&v<heap[(pos-1)/2]){
                heap[pos]=heap[(pos-1)/2];pos=(pos-1)/2;
            }
            heap[pos]=v;
        }
        for(size_t i=k;i<n;++i){
            const uint32_t v=data[i];
            if(v<=heap[0])continue;
            sum+=v-heap[0];
            size_t pos=0;
            while(pos<k/2){
                size_t child=2*pos+1;
                if(child+1<k&&heap[child+1]<heap[child])++child;
                if(heap[child]>=v)break;
                heap[pos]=heap[child];pos=child;
            }
            heap[pos]=v;
        }
        return sum;
    }

    GameReading gameReading(FrameRange range,unsigned lowSeconds, uint64_t idle=0){
        const size_t n=range.end-range.first;
        GameReading out;
        if(!n)return out;
        out.count=static_cast<int>(n);
        out.fps=rate(range.sum,n);
        out.meanMs=static_cast<double>(range.sum)/(1000.0*n);
        if(!lowSeconds){out.one=out.tenth=0;return out;}
        // Keep FPS and frame time on one second. Extend only the Low sample
        // toward older intervals, and only when a new snapshot is requested.
        if(lowSeconds>1){
            const auto limit=lowSeconds*second-idle;
            while(range.first&&range.sum<=limit)range.sum+=data_[--range.first];
        }
        const auto count=range.end-range.first;
        const size_t k1=(std::max)(size_t{1},count/100);
        const size_t k01=(std::max)(size_t{1},count/1000);
        if(k1==1){
            const auto worst=*std::max_element(data_.cbegin()+range.first,data_.cbegin()+range.end);
            out.one=out.tenth=rate(worst,1);
        }else if(k1==2){
            // 200..299 intervals: two maxima, retaining ties as separate frames.
            uint32_t a=0,b=0;
            for(size_t i=range.first;i<range.end;++i){
                const auto us=data_[i];
                b=(std::max)(b,(std::min)(a,us));a=(std::max)(a,us);
            }
            out.one=rate(uint64_t(a)+b,2);
            out.tenth=rate(a,1);
        }else{
            slow_.resize(k1);
            out.one=rate(tailSum(data_.data()+range.first,count,slow_.data(),k1),k1);
            out.tenth=rate(tailSum(slow_.data(),k1,slow_.data(),k01),k01);
        }
        return out;
    }

    GameReading recent(bool live,bool batched,unsigned lowSeconds,uint64_t idleUs){
        FrameRange range{recentStart_,data_.size(),recentTotal_};
        if(!live)return gameReading(range,lowSeconds);
        // ETW flushes can be more than a second apart. Hold the last
        // completed snapshot until the same deadline used by the UI.
        if(idleUs>(batched?staleAfter:tick)){
            // Never remove source samples when wall time advances between batches.
            if(idleUs>second)return {};
            while(range.sum-data_[range.first]>second-idleUs)
                range.sum-=data_[range.first++];
            return gameReading(range,lowSeconds,idleUs);
        }
        if(!lowSeconds)return gameReading(tickRange_,0);
        if(cachedLowSeconds_!=lowSeconds){
            snapshot_=gameReading(tickRange_,lowSeconds);
            cachedLowSeconds_=lowSeconds;
        }
        return snapshot_;
    }

    double longest(){
        // A winner that is still in the window needs only the new suffix.
        // Expiration and prefix compaction both invalidate its index.
        if(!maxEnd_||maxAt_<start_){maxAt_=start_;maxEnd_=start_;}
        for(size_t i=maxEnd_;i<data_.size();++i)if(data_[i]>=data_[maxAt_])maxAt_=i;
        maxEnd_=data_.size();
        return data_[maxAt_]/1000.;
    }

    void peaks(Reading& out){
        if(!chartReady_){
            std::fill_n(cachedPeaks_,120,0.);
            uint64_t age=0;
            for(size_t i=data_.size();i>start_&&age<12*second;){
                auto us=data_[--i];
                double& peak=cachedPeaks_[119-age/tick];
                peak=(std::max)(peak,us/1000.);
                age+=us;
            }
            chartReady_=true;
        }
        std::copy_n(cachedPeaks_,120,out.peaks);
    }

public:
    explicit Stats(int seconds = 120)
        : window_(second * static_cast<uint64_t>((std::max)(seconds, 1))) {
        data_.reserve(8192);
        slow_.reserve(128);
    }

    bool hasFrames()const{return total_!=0;}
    // A completed export only covers the intervals present in its snapshot.
    // Trimming the window removes rows, it cannot create unexported ones.
    uint64_t revision()const{return revision_;}
    bool dirty()const{return hasFrames()&&saved_!=revision_;}
    void markSaved(uint64_t revision){if(revision==revision_)saved_=revision;}
    void setWindow(int seconds){
        window_=second*static_cast<uint64_t>((std::max)(1,seconds));
        while(total_&&total_-data_[start_]>=window_)total_-=data_[start_++];
        chartReady_=false;cachedLowSeconds_=0;
    }

    void clear() {
        data_.clear();
        slow_.clear();
        start_ = recentStart_ = 0;
        total_ = recentTotal_ = sinceTick_ = 0;
        snapshot_ = {};
        chartReady_=false;cachedLowSeconds_=0;
        tickRange_={};
        maxAt_=maxEnd_=0;
    }

    void add(uint32_t us) {
        if (!us) return;
        ++revision_;
        if (data_.size() == data_.capacity()) {
            size_t gone = (std::min)(start_, tickRange_.first);
            // A 60 s Low snapshot can end up to one tick before the CSV end.
            // Keep its inclusive boundary across compaction, without adding
            // any extra rows to the export or scanning on every new frame.
            if(window_<=60*second){
                uint64_t retained=total_;
                for(size_t i=start_;i&&retained<=60*second+tick;){
                    retained+=data_[--i];
                    gone=(std::min)(gone,i);
                }
            }
            if (gone >= data_.size() / 4 && gone) {
                data_.erase(data_.begin(), data_.begin() + gone);
                start_ -= gone;
                recentStart_ -= gone;
                tickRange_.first-=gone;tickRange_.end-=gone;
                if(maxAt_<gone)maxAt_=maxEnd_=0;
                else{maxAt_-=gone;maxEnd_-=gone;}
            }
        }
        data_.push_back(us);
        total_ += us;
        recentTotal_ += us;
        while (total_ - data_[start_] >= window_) total_ -= data_[start_++];
        while (recentTotal_ - data_[recentStart_] > second) recentTotal_ -= data_[recentStart_++];
        // Intervals can arrive in batches. Advance the aggregate clock by source
        // durations rather than the wall-clock time taken to drain the batch.
        sinceTick_ += us;
        if (!tickRange_.end || sinceTick_ >= tick) {
            tickRange_={recentStart_,data_.size(),recentTotal_};
            cachedLowSeconds_=0;
            sinceTick_ = 0;
        }
        updated_ = Clock::now();
        chartReady_=false;
    }

    Reading read(bool live,bool full=true,bool batched=false){
        return read(live,ReadOptions{full,full,true},batched);
    }
    Reading read(bool live,ReadOptions options,bool batched=false){
        if (!total_) return {};
        const auto idleUs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - updated_).count());
        Reading out;
        if(options.chart)peaks(out);
        if(options.worst)out.worstMs=longest();
        out.stale = idleUs > staleAfter;
        out.count = static_cast<int>(data_.size() - start_);
        out.seconds = static_cast<double>(total_) / 1e6;
        out.average = out.count / out.seconds;
        // ETW delivers a batch, often only once per second. Do not shrink a
        // populated source window to the time left before the next OS flush.
        unsigned seconds=validLowSeconds(options.lowSeconds)?options.lowSeconds:1;
        out.game=recent(live,batched,options.lows?seconds:0,idleUs);
        return out;
    }

    std::vector<uint32_t> frames() const {
        return {data_.cbegin() + start_, data_.cend()};
    }
private:
    uint64_t revision_=0,saved_=0;
};

} // namespace fl
