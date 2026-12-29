#include "orbit_preview.h"
#include "planet_profile.h"
#include <iostream>
#include <fstream>
#include <cassert>
#include <cstring>
#include <chrono>
using namespace impact;
int main(int argc,char** argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);
    auto bytes=f.tellg();std::vector<uint32_t> words(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(words.data()),bytes);assert(f);EosTable eos(words);
    Params p;p.count=4096;
    for(float ratio:{.02f,.12f,.5f}){
        p.massRatio=ratio;auto earth=hydrostaticPlanet(eos,1.,p.core),theia=hydrostaticPlanet(eos,ratio,p.core);
        for(float angle:{0.f,45.f,85.f})for(float speed:{.8f,1.1f,2.f}){
            p.angle=angle;p.speed=speed;auto scene=profileScene(p,eos,earth,theia);
            auto forecast=predictApproach(scene.particles,scene.earthRadius,scene.theiaRadius);
            std::cout<<ratio<<" "<<angle<<" "<<speed<<": "<<forecast.hits<<" "<<forecast.angleDeg<<" "<<forecast.speed/scene.contactSpeed<<" "<<forecast.time<<" "<<forecast.segments.size()<<std::endl;
            // At near-grazing contact the radial speed is tiny; allow
            // finite staging precision, but never a plausible-looking false hit.
            assert(forecast.hits&&forecast.time>=0&&forecast.time<60);
            assert(std::abs(forecast.speed/scene.contactSpeed-1)<.0003);
            assert(std::abs(forecast.angleDeg-angle)<.12);
            assert(std::abs(forecast.parameter-(scene.earthRadius+scene.theiaRadius)*std::sin(angle*3.141592653589793/180.))<.003);
            assert(forecast.segments.size()<200);
        }
    }
    // Moving a pristine cached body must produce the same physical state
    // and forecast as regenerating its entire hydrostatic particle lattice.
    for(uint32_t count:{2048u,250000u}){
        Params base;p=base;p.count=count;p.seed=17;p.massRatio=.12f;
        auto earth=hydrostaticPlanet(eos,1.,p.core),theia=hydrostaticPlanet(eos,p.massRatio,p.core);
        auto old=profileScene(p,eos,earth,theia);auto next=p;next.angle=72;next.speed=.82f;next.spin=.35f;
        assert(canRestagePristine(true,0,false,p,next));
        assert(!canRestagePristine(false,0,false,p,next)&&!canRestagePristine(true,.002f,false,p,next)&&!canRestagePristine(true,0,true,p,next));
        auto different=next;different.seed++;assert(!canRestagePristine(true,0,false,p,different));
        different=next;different.count/=2;assert(!canRestagePristine(true,0,false,p,different));
        different=next;different.massRatio=.5f;assert(!canRestagePristine(true,0,false,p,different));
        different=next;different.core=.2f;assert(!canRestagePristine(true,0,false,p,different));
        auto start=std::chrono::steady_clock::now();
        auto fresh=profileScene(next,eos,earth,theia);
        auto slow=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        start=std::chrono::steady_clock::now();
        restagePristine(old.particles,next,approachStaging(next,earth.radius,theia.radius));
        auto fast=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        assert(old.particles.size()==fresh.particles.size());
        assert(std::memcmp(old.particles.data(),fresh.particles.data(),fresh.particles.size()*sizeof(Particle))==0);
        auto a=predictApproach(old.particles,earth.radius,theia.radius),b=predictApproach(fresh.particles,earth.radius,theia.radius);
        assert(a.hits==b.hits&&a.time==b.time&&a.speed==b.speed&&a.parameter==b.parameter&&a.segments.size()==b.segments.size());
        std::cout<<"RESTAGE "<<count<<" particles: fresh "<<slow<<" ms, cached "<<fast<<" ms; exact particles and forecast"<<std::endl;
    }
    std::cout<<"PASS analytic approach agrees with actual staged masses, speeds, angles and radii\n";
}
