#include "../app/src/main/cpp/physics.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace impact;
int main() {
    Params p; p.count=512; p.seed=17; p.angle=45; p.speed=1.1; p.massRatio=.12;
    auto a=makeScene(p), b=makeScene(p);
    assert(a.size()==512 && b.size()==a.size());
    double m=0,px=0,py=0,pz=0;
    for(size_t i=0;i<a.size();i++) {
        assert(a[i].pos.x==b[i].pos.x && a[i].pos.y==b[i].pos.y && a[i].pos.z==b[i].pos.z);
        m+=a[i].pos.w; px+=a[i].pos.w*a[i].vel.x; py+=a[i].pos.w*a[i].vel.y; pz+=a[i].pos.w*a[i].vel.z;
        assert(a[i].pos.w>0 && std::isfinite(a[i].pos.x));
    }
    assert(std::abs(m-(1+p.massRatio))<1e-5);
    assert(std::hypot(px,py,pz)<1e-6);
    auto c=makeScene(Params{20,0,1.0,.1,.31,1,0});
    assert(c.size()==20);
    std::vector<Particle> binary(2);
    binary[0].pos={-.5f,0,0,1}; binary[1].pos={.5f,0,0,1};
    binary[0].vel={0,-.5f,0,0}; binary[1].vel={0,.5f,0,0};
    auto f=gravity(binary,0.02f);
    assert(f[0].x>0 && f[1].x<0 && std::abs(f[0].x+f[1].x)<1e-6);
    auto before=diagnostics(binary,.02f);
    for(int i=0;i<2000;i++) leapfrog(binary,.001f,.02f);
    auto after=diagnostics(binary,.02f);
    assert(std::abs(after.energy-before.energy)/std::abs(before.energy)<.001);
    assert(std::abs(after.angular-before.angular)<.0001);
    std::cout<<"PASS: deterministic seed, mass, zero COM momentum, gravity symmetry, 2000-step energy/angular momentum\n";
}
