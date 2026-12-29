#include "replay_ring.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>
using namespace impact;
int main(){
    SnapshotInfo info;info.params.count=250000;info.time=0;
    std::vector<Particle> particles(info.params.count);
    std::mt19937 rng(17);std::uniform_real_distribution<float> f(-1,1);
    for(auto& p:particles){p.pos={f(rng),f(rng),f(rng),.00001f};p.vel={0,0,0,.02f};p.therm={.2f,.01f,1800.f,0};}
    ReplayRing ring(20u*1024u*1024u,3);
    for(int k=0;k<5;k++){
        info.time=float(k)*.02f;
        for(auto& p:particles)p.pos.x+=.001f;
        assert(ring.record(info,particles));assert(ring.waitIdle());
    }
    auto range=ring.range();assert(range.count==3&&range.first==.04f&&range.last==.08f&&range.bytes<=20u*1024u*1024u);
    auto end=ring.bracket(.08f);assert(end.a==end.b);
    auto decoded=ReplayRing::unpack(*end.a);assert(decoded.particles.size()==particles.size()&&std::memcmp(decoded.particles.data(),particles.data(),particles.size()*sizeof(Particle))==0);
    auto mid=ring.bracket(.07f);assert(mid.a->info.time<.07f&&mid.b->info.time>.07f&&std::abs(mid.blend-.5)<1e-5);
    auto corrupted=*end.a;corrupted.compressed[corrupted.compressed.size()/2]^=0x40;bool bad=false;
    try{(void)ReplayRing::unpack(corrupted);}catch(const std::exception&){bad=true;}assert(bad);
    ring.truncateAfter(mid.a->info.time);assert(ring.range().last==mid.a->info.time);
    assert(ring.record(info,particles));ring.reset();assert(ring.waitIdle()&&ring.range().count==0);
    // A new run cannot receive a late compression result from the old run.
    info.time=0;assert(ring.record(info,particles));assert(ring.waitIdle()&&ring.range().count==1&&ring.range().last==0);
    std::cout<<"PASS 250k exact compressed replay, interpolation brackets, ring bounds, corruption, truncation and reset isolation\n";
}
