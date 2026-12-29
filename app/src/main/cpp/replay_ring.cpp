#include "replay_ring.h"
#include <zlib.h>
#include <stdexcept>
#include <algorithm>

namespace impact {
ReplayRing::ReplayRing(size_t budget,size_t maxFrames,bool clumpAnalysis):budget_(budget),maxFrames_(maxFrames),analyze_(clumpAnalysis){
    if(!budget_||!maxFrames_)throw std::invalid_argument("Replay budget must be positive");
    worker_=std::thread(&ReplayRing::compressLoop,this);
}
ReplayRing::~ReplayRing(){
    {std::lock_guard lock(mutex_);stopping_=true;pending_.reset();}
    cv_.notify_all();worker_.join();
}
bool ReplayRing::record(const SnapshotInfo& info,std::span<const Particle> particles){
    if(particles.size()!=info.params.count||particles.size()<256||particles.size()>250000||
       !std::isfinite(info.time)||info.time<0)return false;
    std::lock_guard lock(mutex_);
    if(stopping_||failed_||busy_||pending_||(!frames_.empty()&&info.time<=frames_.back()->info.time))return false;
    bool analyzeNow=analyze_&&(lastAnalysisAttempt_<0||info.time-lastAnalysisAttempt_>=.20f);
    try{pending_=std::make_unique<Work>(Work{epoch_,info,{particles.begin(),particles.end()},analyzeNow});if(analyzeNow)lastAnalysisAttempt_=info.time;}
    catch(const std::bad_alloc&){failed_=true;return false;}
    cv_.notify_all();return true;
}
void ReplayRing::compressLoop(){
    for(;;){
        std::unique_ptr<Work> work;
        {std::unique_lock lock(mutex_);cv_.wait(lock,[&]{return stopping_||pending_;});
            if(stopping_)return;
            work=std::move(pending_);busy_=true;}
        std::shared_ptr<ReplayFrame> frame;
        try{
            frame=std::make_shared<ReplayFrame>();frame->info=work->info;
            const auto* raw=reinterpret_cast<const Bytef*>(work->particles.data());
            const uLong size=uLong(work->particles.size()*sizeof(Particle));
            frame->checksum=uint32_t(crc32(0,raw,uInt(size)));
            uLongf packed=compressBound(size);frame->compressed.resize(packed);
            if(compress2(frame->compressed.data(),&packed,raw,size,Z_BEST_SPEED)!=Z_OK)throw std::runtime_error("Replay compression failed");
            frame->compressed.resize(packed);frame->compressed.shrink_to_fit();
            // Reuse the exact compressor input; never read or write live GPU
            // state from this worker. An analysis failure cannot lose a frame.
            if(work->analyze)try{frame->analysis=std::make_shared<ClumpReport>(analyzeClumps(work->particles,work->info.time,.20f*work->info.h));}catch(const std::exception&){}
            if(frame->storedBytes()>budget_)frame->analysis.reset();
        }catch(...){frame.reset();}
        {
            std::lock_guard lock(mutex_);
            if(!stopping_&&work->epoch==epoch_){
                if(!frame||frame->compressed.capacity()>budget_)failed_=true;
                else if(frames_.empty()||frame->info.time>frames_.back()->info.time){
                    frame->bookmark=frame->info.encounterCount>seenEncounters_;
                    seenEncounters_=std::max(seenEncounters_,frame->info.encounterCount);
                    bytes_+=frame->storedBytes();
                    frames_.push_back(std::move(frame));
                    while(bytes_>budget_||frames_.size()>maxFrames_){
                        // Keep recorded encounters and at least the newest two
                        // frames when the hard budget allows. If all older
                        // frames are bookmarks, forget the oldest encounter.
                        auto end=frames_.size()>2?std::prev(frames_.end(),2):std::prev(frames_.end());
                        auto victim=std::find_if(frames_.begin(),end,[](const auto& f){return !f->bookmark;});
                        if(victim==end)victim=frames_.begin();
                        bytes_-=(*victim)->storedBytes();frames_.erase(victim);
                    }
                }
            }
            busy_=false;
        }
        cv_.notify_all();
    }
}
void ReplayRing::reset(uint32_t knownEncounterCount){
    std::lock_guard lock(mutex_);++epoch_;pending_.reset();frames_.clear();bytes_=0;failed_=false;seenEncounters_=knownEncounterCount;lastAnalysisAttempt_=-1;cv_.notify_all();
}
void ReplayRing::truncateAfter(float time){
    std::lock_guard lock(mutex_);++epoch_;pending_.reset();
    while(!frames_.empty()&&frames_.back()->info.time>time){bytes_-=frames_.back()->storedBytes();frames_.pop_back();}
    seenEncounters_=frames_.empty()?0:frames_.back()->info.encounterCount;
    lastAnalysisAttempt_=-1;for(auto it=frames_.rbegin();it!=frames_.rend();++it)if((*it)->analysis){lastAnalysisAttempt_=(*it)->info.time;break;}
    cv_.notify_all();
}
ReplayRange ReplayRing::range() const {
    std::lock_guard lock(mutex_);
    if(frames_.empty())return {0,0,0,0,failed_};
    return {frames_.front()->info.time,frames_.back()->info.time,uint32_t(frames_.size()),bytes_,failed_};
}
std::vector<float> ReplayRing::bookmarks() const {
    std::lock_guard lock(mutex_);std::vector<float> out;
    for(const auto& frame:frames_)if(frame->bookmark){out.push_back(frame->info.encounterTime);out.push_back(frame->info.time);}
    return out;
}
ReplayBracket ReplayRing::bracket(float time) const{
    std::lock_guard lock(mutex_);
    if(frames_.empty()||!std::isfinite(time))return {};
    auto hi=std::lower_bound(frames_.begin(),frames_.end(),time,[](const auto& a,float t){return a->info.time<t;});
    if(hi==frames_.begin())return {*hi,*hi,0};
    if(hi==frames_.end())return {frames_.back(),frames_.back(),0};
    if((*hi)->info.time==time)return {*hi,*hi,0};
    auto lo=std::prev(hi);return {*lo,*hi,std::clamp((time-(*lo)->info.time)/((*hi)->info.time-(*lo)->info.time),0.f,1.f)};
}
std::shared_ptr<const ClumpReport> ReplayRing::latestAnalysis(float time) const {
    std::lock_guard lock(mutex_);if(!std::isfinite(time))return {};
    for(auto it=frames_.rbegin();it!=frames_.rend();++it)if((*it)->info.time<=time&&(*it)->analysis)return (*it)->analysis;
    return {};
}
bool ReplayRing::waitIdle(){
    std::unique_lock lock(mutex_);cv_.wait(lock,[&]{return !busy_&&!pending_;});return !failed_;
}
SavedSnapshot ReplayRing::unpack(const ReplayFrame& frame){
    if(frame.info.params.count<256||frame.info.params.count>250000||frame.compressed.empty())
        throw std::runtime_error("Invalid replay frame");
    SavedSnapshot out;out.info=frame.info;out.particles.resize(out.info.params.count);
    auto* raw=reinterpret_cast<Bytef*>(out.particles.data());uLongf bytes=out.particles.size()*sizeof(Particle),expected=bytes;
    if(uncompress(raw,&bytes,frame.compressed.data(),frame.compressed.size())!=Z_OK||bytes!=expected||
       uint32_t(crc32(0,raw,uInt(bytes)))!=frame.checksum)throw std::runtime_error("Damaged replay frame");
    return out;
}
}
