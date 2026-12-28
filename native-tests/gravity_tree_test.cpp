#include "gravity_tree.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <cstring>
#include <cmath>
using namespace impact;
static V4 exact(const std::vector<Particle>& p,uint32_t i,double soft){
    double x=0,y=0,z=0;
    for(uint32_t j=0;j<p.size();j++)if(j!=i){
        double dx=double(p[j].pos.x)-p[i].pos.x,dy=double(p[j].pos.y)-p[i].pos.y,dz=double(p[j].pos.z)-p[i].pos.z;
        double r2=dx*dx+dy*dy+dz*dz+soft*soft,g=p[j].pos.w/(r2*std::sqrt(r2));
        x+=g*dx;y+=g*dy;z+=g*dz;
    } return {float(x),float(y),float(z),0};
}
static double norm(V4 p){return std::sqrt(dot(p,p));}
int main(){
    constexpr double soft=.02,theta=.4;
    Params s;s.count=2048;s.seed=882;auto p=makeScene(s);GravityTree t(p);
    for(uint32_t i=0;i<p.size();i+=29){
        auto a=t.acceleration(i,0,soft),b=exact(p,i,soft);
        assert(norm(a-b)<1e-5);
    }
    // A coincident cluster takes the depth-limited exact leaf path; no
    // omitted mass, NaN, division by zero, or unbounded traversal.
    auto collapsed=p;
    for(auto& a:collapsed){a.pos.x=a.pos.y=a.pos.z=0;}
    GravityTree tc(collapsed);assert(norm(tc.acceleration(17,theta,soft))==0);
    using clock=std::chrono::steady_clock;
    s.count=250000;auto big=makeScene(s);
    auto start=clock::now();GravityTree tree(big),again(big);
    auto build=clock::now();
    double sum=0,max=0;size_t samples=0;
    for(uint32_t i=13;i<big.size();i+=1951){
        auto a=tree.acceleration(i,theta,soft),b=exact(big,i,soft),c=again.acceleration(i,theta,soft);
        assert(std::memcmp(&a,&c,sizeof(a))==0);
        double e=norm(a-b)/std::max(norm(b),.01);assert(std::isfinite(e));
        sum+=e*e;max=std::max(max,e);samples++;
    }
    double rms=std::sqrt(sum/samples);
    std::cout<<std::fixed<<std::setprecision(4)<<"250000 particles: "<<tree.nodes()<<" nodes, "<<samples<<" exact checks; relative RMS "<<100*rms<<"%, max "<<100*max<<"%; two CPU tree builds "<<std::chrono::duration<double>(build-start).count()<<"s\n";
    assert(rms<.015 && max<.065);
    std::cout<<"PASS: exact leaf/tree equivalence, coincident cluster, deterministic traversal and sampled 250k error budget\n";
}
