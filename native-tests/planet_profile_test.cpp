#include "planet_profile.h"
#include <fstream>
#include <cassert>
#include <iostream>
#include <iomanip>
using namespace impact;
int main(int argc,char**argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);auto bytes=f.tellg();std::vector<uint32_t> data(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(data.data()),bytes);assert(f);
    EosTable eos(data);
    for(auto [mass,core]:{std::pair{1.,.31},std::pair{.12,.31},std::pair{.01,0.},std::pair{1.,.85}}){
        auto p=hydrostaticPlanet(eos,mass,core,256),q=hydrostaticPlanet(eos,mass,core,512);
        double mcore=0,prev=0,maxResidual=0;
        for(auto& s:q.shells){
            assert(s.innerMass==prev&&s.outerMass>s.innerMass&&s.outerRadius>s.innerRadius&&s.outerPressure<s.innerPressure&&s.eos.inRange);
            prev=s.outerMass;
            if(s.material==Material::Iron)mcore+=s.outerMass-s.innerMass;
            double midpoint=(s.innerPressure+s.outerPressure)*.5;
            maxResidual=std::max(maxResidual,std::abs(s.eos.pressure-midpoint));
        }
        assert(std::abs(prev-mass)<1e-12&&std::abs(mcore-mass*core)<1e-12);
        assert(std::abs(p.radius-q.radius)/q.radius<.005);
        assert(std::abs(p.centralPressure-q.centralPressure)/q.centralPressure<.04);
        assert(maxResidual<1e-5); // pressure solved from actual EOS in every shell.
        assert(q.radius>0&&q.centralPressure>0);
        std::cout<<std::setprecision(5)<<"mass "<<mass<<" core "<<core<<" R/R_E "<<q.radius<<" central GPa "<<q.centralPressure*pressureUnit/1e9<<" resolution delta R "<<std::abs(p.radius-q.radius)/q.radius<<" pressure residual GPa "<<maxResidual*pressureUnit/1e9<<"\n";
        if(mass==1.&&core==.31)assert(q.radius>.85&&q.radius<1.15&&q.centralPressure*pressureUnit/1e9>200&&q.centralPressure*pressureUnit/1e9<600);
    }
    for(double mass:{.01,.03,.1,.5,1.})for(double core:{0.,.05,.31,.6,.85}){
        auto profile=hydrostaticPlanet(eos,mass,core,256);
        assert(profile.radius>0&&profile.shells.size()==256);
    }
    std::cout<<"PASS 25 mass/core combinations; hydrostatic initial profiles; not a discrete SPH stability proof.\n";
}
