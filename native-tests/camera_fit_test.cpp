#include "camera_fit.h"
#include "planet_profile.h"
#include <iostream>
#include <fstream>
#include <cassert>
#include <cstring>
using namespace impact;
int main(int argc,char**argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);auto bytes=f.tellg();std::vector<uint32_t> table(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(table.data()),bytes);assert(f);EosTable eos{table};
    Params p;double widest=0;unsigned cases=0;
    auto earth=hydrostaticPlanet(eos,1.,p.core);
    for(float ratio:{.03f,.12f,1.f}){
        p.massRatio=ratio;auto theia=hydrostaticPlanet(eos,ratio,p.core);
        for(uint32_t n:{2048u,250000u}){
            p.count=n;auto staged=profileScene(p,eos,earth,theia);float h=std::cbrt(4.19f/n)*1.3f;
            for(float speed:{.75f,2.f})for(float angle:{0.f,85.f}){
                p.speed=speed;p.angle=angle;auto approach=approachStaging(p,earth.radius,theia.radius);
                restagePristine(staged.particles,p,approach);
                auto fit=frameApproach(earth.radius,theia.radius,approach.separation,p.massRatio,h);
                for(float yaw:{0.f,.7f,1.57f,3.14f})for(float pitch:{-.9f,.17f,1.45f}){
                    double sy=sin(yaw),cy=cos(yaw),st=sin(pitch),ct=cos(pitch);
                    for(const Particle& q:staged.particles){
                        double x=q.pos.x-fit.targetX,y=q.pos.y,z=q.pos.z;
                        double depth=fit.distance-(x*sy*ct-y*st+z*cy*ct);
                        assert(depth>.15);
                        double radius=std::max(double(h),std::clamp(1.65*std::cbrt(std::max(double(q.pos.w)/(4.1887902*std::max(double(q.therm.x),1e-9)),1e-15)),.18*double(h),2.2*double(h)));
                        double ndc=1.85*(std::max(std::abs(x*cy-z*sy),std::abs(x*sy*st+y*ct+z*cy*st))+radius)/depth;
                        widest=std::max(widest,ndc);
                        assert(ndc<.88);
                    }
                    ++cases;
                }
            }
        }
    }
    std::cout<<"PASS "<<cases<<" actual scene/orientation combinations; worst projected particle extent "<<widest<<" of screen half-width/height; cover and inner aspect bounded by shader scale.\n";
}
