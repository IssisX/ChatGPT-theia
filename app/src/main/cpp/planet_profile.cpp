#include "planet_profile.h"
#include <numbers>
#include <limits>
namespace impact {
namespace {
constexpr double pi=std::numbers::pi;
constexpr double surface=1e5/pressureUnit; // 1 bar, chosen initial boundary.
double radius(double volume){return std::cbrt(3*volume/(4*pi));}
double temperature(Material mat,double m,double mass,double core){
    if(mat==Material::Iron)return 3500.+1500.*(1.-m/(mass*core));
    return 300.+3200.*(1.-(m-mass*core)/(mass*(1.-core)));
}
// Invert P(rho,T) on the condensed branch relevant to the starting planets.
// At the cold surface the dilute vapor branch is not a planetary interior.
// Our chosen bracket includes compressed condensed iron and forsterite.
double condensedDensity(const EosTable& eos,Material mat,double pressure,double temp){
    double lo=(mat==Material::Iron?3000.:1500.)/densityUnit,hi=30000./densityUnit;
    auto p=[&](double rho){
        auto s=eos.rhoTemperature(mat,float(rho),float(temp));
        if(!s.inRange||!std::isfinite(s.pressure))throw std::runtime_error("Initial planet left ANEOS grid");
        return double(s.pressure);
    };
    // Trial profiles can extend past their hypothetical surface during the root search.
    // Use the bracket floor for those trials; the accepted profile checks every pressure.
    if(p(lo)>pressure)return lo;
    if(p(hi)<pressure)throw std::runtime_error("Initial planet pressure outside condensed bracket");
    for(int k=0;k<24;k++){double mid=(lo+hi)*.5;if(p(mid)<pressure)lo=mid;else hi=mid;}
    return (lo+hi)*.5;
}
struct Attempt {double residual;PlanetProfile profile;};
Attempt integrate(const EosTable& eos,double mass,double core,uint32_t n,double central,bool keep){
    PlanetProfile result;result.mass=mass;result.centralPressure=central;
    if(keep)result.shells.reserve(n);
    const uint32_t ncore=core>0.?std::clamp(uint32_t(std::lround(n*core)),1u,n-1):0;
    double mi=0.,volume=0.,pressure=central;
    for(uint32_t i=0;i<n;i++){
        Material mat=i<ncore?Material::Iron:Material::Rock;
        double mo=i<ncore?mass*core*double(i+1)/ncore:mass*(core+(1-core)*double(i+1-ncore)/(n-ncore));
        double dm=mo-mi,mm=(mi+mo)*.5,temp=temperature(mat,mm,mass,core);
        // Fixed-point midpoint update. The central shell uses the analytic
        // uniform-density pressure difference instead of a singular derivative.
        double pm=std::max(pressure,surface),rho=0.,vo=volume,drop=0.;
        for(int k=0;k<7;k++){
            rho=condensedDensity(eos,mat,pm,temp);
            vo=volume+dm/rho;
            double rm=radius((volume+vo)*.5);
            drop=i==0?(2*pi/3)*rho*rho*radius(vo)*radius(vo):dm*mm/(4*pi*rm*rm*rm*rm);
            double target=std::max(pressure-drop*.5,surface);
            if(std::abs(target-pm)<=std::max(1e-10,pm*1e-8))break;
            pm=target;
        }
        if(keep){
            auto s=eos.rhoTemperature(mat,float(rho),float(temp));
            if(std::abs(s.pressure-(pressure-drop*.5))>1e-5)throw std::runtime_error("Accepted hydrostatic shell outside EOS pressure target");
            result.shells.push_back({mi,mo,radius(volume),radius(vo),pressure,pressure-drop,rho,s,mat});
        }
        pressure-=drop;volume=vo;mi=mo;
    }
    result.radius=radius(volume);result.surfacePressure=pressure;
    return {pressure-surface,std::move(result)};
}
}
PlanetProfile hydrostaticPlanet(const EosTable& eos,double mass,double core,uint32_t n){
    if(!std::isfinite(mass)||mass<.01||mass>1.||!std::isfinite(core)||core<0||core>.85||n<32||n>4096)
        throw std::invalid_argument("Unsupported initial planet mass/core/resolution");
    double lo=surface,hi=.5;
    while(integrate(eos,mass,core,n,hi,false).residual<0.){
        hi*=2.;if(hi>4.)throw std::runtime_error("Hydrostatic pressure bracket failed");
    }
    for(int k=0;k<29;k++){
        const double mid=(lo+hi)*.5;
        if(integrate(eos,mass,core,n,mid,false).residual<0.)lo=mid;else hi=mid;
    }
    auto result=integrate(eos,mass,core,n,(lo+hi)*.5,true).profile;
    if(std::abs(result.surfacePressure-surface)>1e-7)throw std::runtime_error("Hydrostatic pressure did not converge");
    return result;
}
}
