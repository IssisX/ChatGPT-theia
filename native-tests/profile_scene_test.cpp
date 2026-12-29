#include "planet_profile.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <cstring>
using namespace impact;
int main(int argc,char**argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);auto bytes=f.tellg();std::vector<uint32_t> data(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(data.data()),bytes);assert(f);EosTable eos(data);
    Params p;p.count=250000;p.massRatio=.12f;p.core=.31f;p.seed=17;
    auto earth=hydrostaticPlanet(eos,1,p.core),theia=hydrostaticPlanet(eos,p.massRatio,p.core);
    for(float speed:{.1f,1.1f,3.f})for(float angle:{0.f,45.f,89.f}){
        p.count=speed==1.1f&&angle==45.f?250000:4096;p.speed=speed;p.angle=angle;
        auto a=profileScene(p,eos,earth,theia),b=profileScene(p,eos,earth,theia);
        assert(a.particles.size()==p.count&&std::memcmp(a.particles.data(),b.particles.data(),p.count*sizeof(Particle))==0);
        double mass[2]{},core[2]{},px=0,py=0,pz=0,L=0;
        for(auto& x:a.particles){
            uint32_t body=uint32_t(x.home.w);mass[body]+=x.pos.w;if(x.therm.w==1)core[body]+=x.pos.w;
            px+=x.vel.x*x.pos.w;py+=x.vel.y*x.pos.w;pz+=x.vel.z*x.pos.w;
            L+=x.pos.w*(x.pos.x*x.vel.y-x.pos.y*x.vel.x);
            assert(x.vel.w>=0&&x.therm.x>0&&x.therm.y>=0&&x.therm.z>0);
        }
        assert(std::abs(mass[0]-1)<1e-6&&std::abs(mass[1]-p.massRatio)<1e-6);
        assert(std::abs(core[0]-p.core)<1e-6&&std::abs(core[1]-p.core*p.massRatio)<1e-6);
        assert(std::hypot(px,py,pz)<1e-6);
        double contact=a.earthRadius+a.theiaRadius,m=1.+p.massRatio;
        assert(a.separation>=contact);
        double predicted=std::sqrt(a.initialRelativeSpeed*a.initialRelativeSpeed+2*m*(1/contact-1/a.separation));
        assert(std::abs(predicted-a.contactSpeed)<1e-7);
        double desired=p.massRatio/m*contact*a.contactSpeed*std::sin(double(p.angle)*std::acos(-1.)/180.);
        assert(std::abs(L-desired)<1e-5);
        std::cout<<"PASS "<<p.count<<" particles, speed "<<speed<<", angle "<<angle<<", separation "<<a.separation<<'\n';
    }
    std::cout<<"PASS deterministic differentiated particle placement and contact invariants; discrete relaxation still untested\n";
}
