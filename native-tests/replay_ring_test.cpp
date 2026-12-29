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
    // The same bounded compressor also analyzes immutable frames, never
    // forcing membership into solver bytes or returning future results.
    ReplayRing analyzed(20u*1024u*1024u,8,true);info.params.count=256;info.h=.1f;info.time=0;
    particles.resize(256);for(auto& a:particles){a.vel={0,0,0,.02f};a.therm={.14f,.01f,1800,0};a.home.w=0;a.pos.w=.001f;}
    for(uint32_t i=0;i<256;i++){particles[i].pos.x=.03f*float(i%8);particles[i].pos.y=.03f*float(i/8%8);particles[i].pos.z=.03f*float(i/64);}
    assert(analyzed.record(info,particles)&&analyzed.waitIdle());auto a=analyzed.latestAnalysis(0);assert(a&&a->clumps.size()==1&&a->membership.size()==256);
    info.time=.21f;assert(analyzed.record(info,particles)&&analyzed.waitIdle());assert(analyzed.latestAnalysis(.1f)==a&&analyzed.latestAnalysis(.21f)->time==.21f);
    analyzed.truncateAfter(0);assert(analyzed.latestAnalysis(1.f)==a);analyzed.reset();assert(!analyzed.latestAnalysis(1.f));
    std::cout<<"PASS analysis is timestamped, bounded and cleared on branch/reset\n";
    // Keep observed encounter frames without exceeding frame/byte budget,
    // no duplicate for continuous contact, and no old-run/branch bookmarks.
    ReplayRing events(2u*1024u*1024u,3);info.params.count=256;info.h=.1f;
    auto record=[&](float time,uint32_t count,float event){
        info.time=time;info.encounterCount=count;info.encounterTime=event;info.lastContactTime=count?time:0;
        assert(events.record(info,particles)&&events.waitIdle());
    };
    record(0,0,0);record(.1f,1,.09f);record(.2f,1,.09f);record(.3f,1,.09f);record(.4f,2,.38f);record(.5f,2,.38f);
    auto bookmarks=events.bookmarks();assert(bookmarks.size()==4&&bookmarks[0]==.09f&&bookmarks[1]==.1f&&bookmarks[2]==.38f&&bookmarks[3]==.4f);
    assert(events.range().count==3&&events.range().last==.5f&&events.range().bytes<=2u*1024u*1024u);
    assert(events.bracket(.1f).a==events.bracket(.1f).b);
    events.truncateAfter(.1f);assert(events.bookmarks().size()==2);
    record(.3f,2,.29f);assert(events.bookmarks().size()==4&&events.bookmarks()[2]==.29f);
    events.reset(2);record(.4f,2,.29f);assert(events.bookmarks().empty());
    record(.5f,3,.49f);record(.6f,4,.59f);record(.7f,5,.69f);
    record(.8f,5,.69f);record(.9f,5,.69f);
    auto newest=events.bracket(.85f);assert(newest.a->info.time==.8f&&newest.b->info.time==.9f);
    std::cout<<"PASS bounded retained encounter bookmarks, branch and restored history isolation\n";
    std::cout<<"PASS 250k exact compressed replay, interpolation brackets, ring bounds, corruption, truncation and reset isolation\n";
}
