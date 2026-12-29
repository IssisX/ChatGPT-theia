#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <span>
namespace impact {
struct TimingStat {
    double last=0,sum=0,worst=0;
    uint64_t count=0;
    void add(double ms){if(!std::isfinite(ms)||ms<0)return;last=ms;sum+=ms;worst=std::max(worst,ms);++count;}
    double average()const{return count?sum/double(count):0;}
};
struct GpuTiming {
    static constexpr uint32_t stages=33,draw=33,capacity=128;
    // Queries are written in execution order: one at the start, then one
    // after every dispatch and the picture. Accumulate repeated stages.
    std::array<TimingStat,stages+1> group{};
    TimingStat solver,frame;
    static uint64_t delta(uint64_t before,uint64_t after,uint32_t bits){
        return bits>=64?after-before:(after-before)&((uint64_t(1)<<bits)-1);
    }
    bool collect(std::span<const uint64_t> times,std::span<const uint32_t> labels,uint32_t bits,double ns,bool solving){
        if(!bits||bits>64||times.size()!=labels.size()+1||!std::isfinite(ns)||ns<=0)return false;
        std::array<double,stages+1> sums{};std::array<bool,stages+1> present{};
        for(size_t k=0;k<labels.size();k++){
            auto label=labels[k];if(label>draw)return false;
            sums[label]+=double(delta(times[k],times[k+1],bits))*ns*1e-6;present[label]=true;
        }
        double total=0,work=0;
        for(uint32_t k=0;k<=draw;k++){
            total+=sums[k];if(k<draw)work+=sums[k];
            if(present[k]&&(solving||k==draw))group[k].add(sums[k]);
        }
        if(solving)solver.add(work);
        frame.add(total);return true;
    }
};
}
