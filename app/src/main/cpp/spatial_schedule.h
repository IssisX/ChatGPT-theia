#pragma once
#include <cstdint>

namespace impact {
inline constexpr uint32_t spatialCells=262144,spatialNodes=299593,spatialBindingCount=11;
inline constexpr uint32_t blocks(uint32_t n){return (n+63u)/64u;}
struct SpatialPush {
    uint32_t n,groups,stage,shift,level;
    float theta,soft,h;
};
static_assert(sizeof(SpatialPush)==32);
struct SpatialState {
    uint32_t low[4],high[4];
    float domain[4];
    uint32_t status[4];
    float stepData[4]; // time, dt, smoothing length, max attempted occupancy in both halves
    uint32_t control[4]; // refusal flags, max neighbors, occupancy accepted, persisted numerical refusal bits
    float baseline[4], diagnostics[4], diagnosticMeta[4]; // E,Lx,Ly,Lz; baseline scales, baseline valid, current valid
    float radiation[4]; // cumulative escaped energy, last escaped, last limited count, compensated-sum correction
    uint32_t encounter[4]; // candidate close contact, last contact time bits, latest encounter time bits, episode count
};
static_assert(sizeof(SpatialState)==176);

// A single command sequence is used by Android and the headless test.
// The caller inserts a compute write -> compute read/write dependency after
// every dispatch and establishes host visibility only after completion.
template<class Dispatch>
void spatialTree(uint32_t n,Dispatch&& stage){
    const uint32_t groups=blocks(n);
    stage(0,1,0,0);stage(1,groups,0,0);stage(2,1,0,0);stage(3,groups,0,0);
    for(uint32_t shift=0;shift<20;shift+=4){stage(4,groups,shift,0);stage(5,1,shift,0);stage(6,groups,shift,0);}
    stage(7,spatialCells/64,0,0);stage(8,groups,0,0);stage(9,spatialCells/64,0,0);
    for(int level=5;level>=0;level--)stage(10,blocks(1u<<(3*level)),0,level);
    stage(11,groups,0,0);
}
template<class Dispatch>
void spatialStep(uint32_t n,Dispatch&& stage,bool surfaceCooling=false){
    const uint32_t groups=blocks(n);
    auto fluid=[&](uint32_t half){
        spatialTree(n,stage);
        for(int retry=0;retry<3;retry++){stage(12,groups,0,1);stage(13,1,0,0);}
        stage(12,groups,0,1);stage(14,1,0,0);stage(15,groups,0,0);stage(25,1,0,0);stage(31,groups,0,0);stage(32,groups,0,0);stage(25,1,0,0);stage(16,groups,0,0);stage(17,1,0,half);
    };
    stage(20,1,0,0);stage(21,groups,0,0);
    fluid(0);stage(26,groups,0,0);stage(27,1,0,0);stage(18,groups,0,0);stage(22,1,0,0);
    fluid(1);stage(19,groups,0,0);
    if(surfaceCooling){
        stage(25,1,0,0);stage(28,spatialCells/64,0,0);
        for(uint32_t axis=0;axis<3;axis++)stage(29,64,0,axis);
        stage(30,groups,0,0);
    }
    stage(23,1,0,0);stage(26,groups,0,1);stage(27,1,0,1);stage(24,groups,0,0);
}
}
