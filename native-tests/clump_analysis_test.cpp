#include "clump_analysis.h"
#include "eos.h"
#include "planet_profile.h"
#include "gravity_tree.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numbers>
#include <numeric>
using namespace impact;
int main(int argc,char**argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary|std::ios::ate);assert(file);std::vector<uint32_t> words(size_t(file.tellg())/4);file.seekg(0);file.read(reinterpret_cast<char*>(words.data()),words.size()*4);assert(file);EosTable eos(words);
    // Exact potential comparison, including self exclusion.
    Params oracle;oracle.count=256;auto p=makeScene(oracle);GravityTree tree(p);
    for(uint32_t i=0;i<p.size();i+=13){double exact=0;for(uint32_t j=0;j<p.size();j++)if(j!=i){auto d=p[i].pos-p[j].pos;exact-=p[j].pos.w/std::sqrt(dot(d,d)+.0001);}
        assert(std::abs(tree.potential(i,0,.01)-exact)<1e-8);assert(std::abs(tree.potential(i,.35,.01)-exact)<.01*std::abs(exact));}
    // Two compact synthetic mechanically bound spheres with a circular
    // orbit, including an escaping bridge. Match mass and osculating orbit.
    p.clear();auto sphere=[&](int n,float spacing,float mass,float center,float vy,bool mixed){
        const int first=int(p.size());for(int z=0;z<n;z++)for(int y=0;y<n;y++)for(int x=0;x<n;x++){
            Particle a;a.pos={center+(x-.5f*(n-1))*spacing,(y-.5f*(n-1))*spacing,(z-.5f*(n-1))*spacing,mass/(n*n*n)};
            a.therm={float(3300./densityUnit),.001f,1000,0};a.vel.y=vy;a.home.w=mixed&&((int(p.size())-first)%10==0)?1.f:(center>2?1.f:0.f);p.push_back(a);}};
    sphere(8,.10f,1.f,0,0,true);sphere(3,.055f,.04f,5,float(std::sqrt(1.04/5)),false);
    auto r=analyzeClumps(p,1.f,.02f);assert(r.clumps.size()==2&&r.clumps[1].moonCandidate&&r.clumps[1].orbit.outer);
    assert(std::abs(r.clumps[0].mass-1)<1e-7&&std::abs(r.clumps[1].mass-.04)<1e-7);
    assert(std::abs(r.clumps[1].orbit.semiMajor-5)<1e-5&&r.clumps[1].orbit.eccentricity<1e-6);
    assert(std::abs(r.clumps[1].orbit.period-2*std::numbers::pi*std::sqrt(125./1.04))<1e-5);
    assert(!analyzeClumps(p,0.f,.02f).clumps[1].moonCandidate);
    ClumpCamera camera{0,0,12,1,.1f,false,false};auto marks=projectClumpMarkers(r,p,{},0,1.f,camera);assert(marks.size()==2&&std::abs(marks[0].x-.5f)<1e-6&&marks[1].x>marks[0].x&&marks[1].kind==2);
    camera.targetX=.6f;auto centered=projectClumpMarkers(r,p,{},0,1.f,camera);assert(centered.size()==2&&std::abs(centered[0].x-(.5f-.5f*1.85f*.6f/12.f))<1e-6);camera.targetX=0;
    auto moved=p;for(auto& a:moved)a.pos.x+=1.f;
    auto movedMarks=projectClumpMarkers(r,p,moved,.5f,1.1f,camera);
    assert(movedMarks.size()==2&&std::abs(movedMarks[0].x-(.5f+.5f*1.85f*.5f/12.f))<1e-6);
    assert(projectClumpMarkers(r,p,{},0,1.3f,camera).empty());assert(projectClumpMarkers(r,p,{},0,.9f,camera).empty());
    auto hidden=p;for(auto& a:hidden)a.pos.z+=5.f;camera.cut=true;assert(projectClumpMarkers(r,hidden,{},0,1.f,camera).empty());
    std::cout<<"PASS labels follow current and interpolated particle centers, avoid cut-away and stale samples\n";
    for(float x=.5f;x<4.95f;x+=.25f){Particle bridge;bridge.pos={x,0,0,.0001f};bridge.therm={.1f,0,1000,0};bridge.vel.x=100;p.push_back(bridge);}
    auto separated=analyzeClumps(p,1.f,.02f);assert(separated.clumps.size()==2&&separated.unresolvedMass>0.001);
    for(size_t k=539;k<p.size();k++)assert(separated.membership[k]==0);
    auto repeat=analyzeClumps(p,1.f,.02f);assert(repeat.membership==separated.membership&&repeat.clumps[0].mass==separated.clumps[0].mass);
    std::cout<<"PASS mechanically bound clumps, escaping bridge split, circular orbit, Roche and post-contact candidate gate\n";
    // Actual staged planets at both ends of the supported resolution range.
    for(uint32_t n:{4096u,250000u}){
        Params params;params.count=n;auto scene=profileScene(params,eos,hydrostaticPlanet(eos,1.,params.core),hydrostaticPlanet(eos,params.massRatio,params.core)).particles;
        auto start=std::chrono::steady_clock::now();auto result=analyzeClumps(scene,0,.2f*std::cbrt(4.19f/n)*1.3f);double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::cout<<n<<" particles: "<<result.clumps.size()<<" resolved, unresolved "<<result.unresolvedMass<<", time "<<sec<<" s";for(auto c:result.clumps)std::cout<<" / "<<c.mass;std::cout<<std::endl;
        assert(result.clumps.size()==2&&std::abs(result.clumps[0].mass-1)<.01&&std::abs(result.clumps[1].mass-params.massRatio)<.01&&result.unresolvedMass<.01);
        assert(!result.clumps[1].moonCandidate);assert(result.membership.size()==n);
    }
    std::cout<<"PASS clump detection on actual 250k staged material scene\n";
}
