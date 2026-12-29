#pragma once
#include "run_snapshot.h"
#include "clump_analysis.h"
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace impact {
struct ReplayFrame {
    SnapshotInfo info;
    std::vector<uint8_t> compressed;
    uint32_t checksum=0;bool bookmark=false;
    std::shared_ptr<const ClumpReport> analysis;
    size_t storedBytes() const {return compressed.capacity()+(analysis?analysis->bytes():0);}
};
struct ReplayBracket {
    std::shared_ptr<const ReplayFrame> a,b;
    float blend=0;
};
struct ReplayRange {float first=0,last=0;uint32_t count=0;size_t bytes=0;bool captureFailed=false;};

// One compressor, at most one pending full-frame copy. A slow compressor
// skips captures rather than delaying solver frames or growing a queue.
class ReplayRing {
public:
    explicit ReplayRing(size_t budget=96u*1024u*1024u,size_t maxFrames=512,bool clumpAnalysis=false);
    ~ReplayRing();
    ReplayRing(const ReplayRing&)=delete;
    ReplayRing& operator=(const ReplayRing&)=delete;
    bool record(const SnapshotInfo& info,std::span<const Particle> particles);
    void reset(uint32_t knownEncounterCount=0);
    void truncateAfter(float time);
    [[nodiscard]] ReplayRange range() const;
    [[nodiscard]] std::vector<float> bookmarks() const; // event time, recorded frame time pairs
    [[nodiscard]] ReplayBracket bracket(float time) const;
    [[nodiscard]] std::shared_ptr<const ClumpReport> latestAnalysis(float time) const;
    [[nodiscard]] bool waitIdle(); // explicit test/flush boundary, never in a render loop
    static SavedSnapshot unpack(const ReplayFrame& frame);
private:
    struct Work {uint64_t epoch;SnapshotInfo info;std::vector<Particle> particles;bool analyze=false;};
    size_t budget_,maxFrames_,bytes_=0;
    uint64_t epoch_=0;
    uint32_t seenEncounters_=0;
    bool analyze_=false;float lastAnalysisAttempt_=-1;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<const ReplayFrame>> frames_;
    std::unique_ptr<Work> pending_;
    bool busy_=false,stopping_=false,failed_=false;
    std::thread worker_;
    void compressLoop();
};
}
