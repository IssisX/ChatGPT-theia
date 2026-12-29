#include "eos.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>
using namespace impact;
static bool near(float a,float b,float floor=1e-8f){return std::abs(a-b)<=4e-5f*std::max({std::abs(a),std::abs(b),floor});}
int main(int argc,char**argv){
    assert(argc==2);
    std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);auto bytes=f.tellg();assert(bytes>0&&bytes%4==0);
    std::vector<uint32_t> data(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(data.data()),bytes);assert(f);
    EosTable eos(data);
    std::mt19937 rng(14731);
    uint32_t total=0,roundTrips=0;
    for(Material mat:{Material::Rock,Material::Iron}){
        uint32_t off=4+6*uint32_t(mat),nr=data[off],nt=data[off+1],r=data[off+2],t=data[off+3],v=data[off+4];
        auto val=[&](size_t i){return std::bit_cast<float>(data[i]);};
        // The pressure inverse depends on monotonicity at each pinned temperature.
        for(uint32_t j=0;j<nt;j++)for(uint32_t i=1;i<nr;i++){
            float prev=val(v+3*(j*nr+i-1)+1),now=val(v+3*(j*nr+i)+1);
            assert(std::isfinite(prev)&&std::isfinite(now)&&now>=prev);
        }
        // Actual random source nodes including low-density and extreme temperature ranges.
        for(int k=0;k<20000;k++){
            uint32_t i=rng()%nr,j=rng()%nt;auto n=v+3*(j*nr+i);
            auto q=eos.rhoTemperature(mat,val(r+i),val(t+j));
            assert(q.inRange&&near(q.u,val(n))&&near(q.pressure,val(n+1))&&near(q.sound,val(n+2))&&near(q.temperature,val(t+j)));total++;
        }
        // An inter-cell state must recover the same pressure, sound and temperature
        // from the energy lookup where the tabulated energy is resolvable.
        for(int k=0;k<20000;k++){
            uint32_t i=rng()%(nr-1),j=rng()%(nt-1);
            float rho=std::lerp(val(r+i),val(r+i+1),.37f),T=std::lerp(val(t+j),val(t+j+1),.61f);
            auto q=eos.rhoTemperature(mat,rho,T);
            auto low=eos.rhoTemperature(mat,rho,val(t+j)),high=eos.rhoTemperature(mat,rho,val(t+j+1));
            auto back=eos.rhoEnergy(mat,rho,q.u);
            assert(q.inRange&&back.inRange&&std::isfinite(back.temperature)&&std::isfinite(back.pressure)&&std::isfinite(back.sound));
            if(high.u-low.u>std::max(q.u*0.001f,1e-12f)){
                assert(near(back.u,q.u));
                assert(std::abs(back.temperature-T)<=2e-4f*std::max(T,1.f));
                roundTrips++;
            }
        }
        assert(!eos.rhoEnergy(mat,-1,1).inRange&&!eos.rhoEnergy(mat,std::numeric_limits<float>::infinity(),1).inRange);
        assert(!eos.rhoTemperature(mat,val(r),val(t+nt-1)*2).inRange);
        assert(!eos.rhoTemperature(mat,val(r+nr-1)*2,500).inRange);
        auto plateau=eos.rhoEnergy(mat,val(r),eos.rhoTemperature(mat,val(r),val(t)).u);
        assert(std::isfinite(plateau.temperature)&&std::isfinite(plateau.sound));
    }
    auto changed=data;changed[5]=0xffffffffu;bool rejected=false;
    try{EosTable bad(changed);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    std::cout<<"PASS "<<total<<" exact source nodes, 40000 interpolated inverse states ("<<roundTrips<<" well-conditioned), bounds, plateau and malformed header.\n";
}
