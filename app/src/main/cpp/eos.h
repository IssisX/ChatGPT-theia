#pragma once
#include <cstdint>
#include <cmath>
#include <span>
#include <stdexcept>
#include <algorithm>
#include <bit>
#include <utility>

namespace impact {
inline constexpr double earthRadius=6'371'000., earthMass=5.972e24, siG=6.67430e-11;
inline constexpr double densityUnit=earthMass/(earthRadius*earthRadius*earthRadius);
inline constexpr double energyUnit=siG*earthMass/earthRadius;
inline constexpr double pressureUnit=densityUnit*energyUnit;
enum class Material : uint32_t { Rock=0, Iron=1 };
struct EosState { float u=0, pressure=0, sound=0, temperature=0; bool inRange=false; };

// Read-only view over the exact float32 ANEOS source grid. All quantities
// except temperature are in the simulator's Earth/G=1 code units.
// File offsets are uint32 word indices, not byte indices.
class EosTable {
    std::span<const uint32_t> words;
    struct Grid {uint32_t nr,nt,r,t,v,n;};
    Grid grid(Material m) const {
        const auto i=4+6*static_cast<uint32_t>(m);
        return {words[i],words[i+1],words[i+2],words[i+3],words[i+4],words[i+5]};
    }
    float value(uint32_t i) const {return std::bit_cast<float>(words[i]);}
    static float fraction(float x,float lo,float hi) {return std::clamp((x-lo)/(hi-lo),0.f,1.f);}
    static float mix(float a,float b,float f) {return a*(1.f-f)+b*f;}
    template<class At> static uint32_t lowerCell(uint32_t n,float x,At at) {
        uint32_t lo=0,hi=n-1;
        while(hi-lo>1){uint32_t mid=lo+(hi-lo)/2;if(at(mid)<=x)lo=mid;else hi=mid;}
        return lo;
    }
    float column(Grid g,uint32_t r,uint32_t t,uint32_t k,float x) const {
        auto i=g.v+3*(t*g.nr+r)+k;
        return mix(value(i),value(i+3),x);
    }
    EosState sample(Grid g,uint32_t r,uint32_t t,float x,float y,bool inRange) const {
        return {mix(column(g,r,t,0,x),column(g,r,t+1,0,x),y),
                mix(column(g,r,t,1,x),column(g,r,t+1,1,x),y),
                mix(column(g,r,t,2,x),column(g,r,t+1,2,x),y),
                mix(value(g.t+t),value(g.t+t+1),y),inRange};
    }
    bool validMaterial(Material m) const {return uint32_t(m)<2;}
public:
    explicit EosTable(std::span<const uint32_t> data):words(data) {
        if(words.size()<16||words[0]!=0x314f4541u||words[1]!=1||words[2]!=16||words[3]!=words.size())
            throw std::invalid_argument("Invalid ANEOS header");
        uint64_t next=16;
        for(Material m:{Material::Rock,Material::Iron}){
            Grid g=grid(m);
            if(g.nr<2||g.nt<2||g.r!=next||uint64_t(g.t)!=next+g.nr||
               uint64_t(g.v)!=uint64_t(g.t)+g.nt||uint64_t(g.n)!=3ull*g.nr*g.nt||
               uint64_t(g.v)+g.n>words.size())throw std::invalid_argument("Invalid ANEOS offsets");
            for(auto [off,n]:{std::pair{g.r,g.nr},std::pair{g.t,g.nt}}){
                float last=0;for(uint32_t i=0;i<n;i++){
                    float x=value(off+i);if(!std::isfinite(x)||x<=last)throw std::invalid_argument("Invalid ANEOS axis");last=x;
                }
            }
            next=uint64_t(g.v)+g.n;
        }
        if(next!=words.size())throw std::invalid_argument("Invalid ANEOS payload length");
    }
    EosState rhoTemperature(Material m,float rho,float temp) const {
        if(!validMaterial(m)||!std::isfinite(rho)||!std::isfinite(temp)||rho<=0||temp<=0)return {};
        Grid g=grid(m);auto r=[&](uint32_t i){return value(g.r+i);};auto t=[&](uint32_t i){return value(g.t+i);};
        bool ok=rho>=r(0)&&rho<=r(g.nr-1)&&temp>=t(0)&&temp<=t(g.nt-1);
        uint32_t ri=lowerCell(g.nr,rho,r),ti=lowerCell(g.nt,temp,t);
        return sample(g,ri,ti,fraction(rho,r(ri),r(ri+1)),fraction(temp,t(ti),t(ti+1)),ok);
    }
    EosState rhoEnergy(Material m,float rho,float u) const {
        if(!validMaterial(m)||!std::isfinite(rho)||!std::isfinite(u)||rho<=0||u<0)return {};
        Grid g=grid(m);auto r=[&](uint32_t i){return value(g.r+i);};
        uint32_t ri=lowerCell(g.nr,rho,r);float x=fraction(rho,r(ri),r(ri+1));
        auto energy=[&](uint32_t i){return column(g,ri,i,0,x);};
        bool ok=rho>=r(0)&&rho<=r(g.nr-1)&&u>=energy(0)&&u<=energy(g.nt-1);
        uint32_t ti=lowerCell(g.nt,u,energy);float lo=energy(ti),hi=energy(ti+1);
        // Flat floor/phase rows do not admit a unique inverse temperature.
        // Select the upper end of the plateau, never divide by zero.
        float y=hi>lo?fraction(u,lo,hi):1.f;
        return sample(g,ri,ti,x,y,ok);
    }
};
}
