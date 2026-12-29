#include "gpu_timing.h"
#include <cassert>
#include <iostream>
using impact::GpuTiming;
int main(){
    GpuTiming t;
    const uint64_t ticks[]={250,252,2,4,5};const uint32_t stages[]={5,5,11,impact::GpuTiming::draw};
    assert(t.collect(ticks,stages,8,1000000,true));
    assert(t.group[5].last==8&&t.group[11].last==2&&t.group[impact::GpuTiming::draw].last==1&&t.solver.last==10&&t.frame.last==11);
    const uint64_t raw[]={2,5};const uint32_t draw[]={impact::GpuTiming::draw};
    assert(t.collect(raw,draw,64,1000000,false));
    assert(t.solver.count==1&&t.group[5].count==1&&t.group[impact::GpuTiming::draw].worst==3&&t.group[impact::GpuTiming::draw].average()==2);
    assert(!t.collect(raw,draw,0,1,false));
    assert(GpuTiming::delta(UINT64_MAX-1,2,64)==4);
    std::cout<<"PASS timestamp wrapping, repeated stage aggregation, worst and draw-only samples\n";
}
