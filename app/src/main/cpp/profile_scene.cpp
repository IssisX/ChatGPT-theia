#include "planet_profile.h"
#include <numbers>
#include <tuple>
namespace impact {
namespace {
uint32_t mix(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
struct Point {int x,y,z;int r2;uint32_t key;};
std::vector<Point> lattice(uint32_t n,uint32_t seed){
    // Face-centred cubic sites, shifted half a cell so no zero direction
    // exists. Trim the outermost sites deterministically, then rank by radius.
    int reach=int(std::ceil(std::cbrt(3.*n/(2.*std::numbers::pi))))+2;
    std::vector<Point> a;
    for(int x=-reach;x<reach;x++)for(int y=-reach;y<reach;y++)for(int z=-reach;z<reach;z++){
        if((x+y+z)%2!=0)continue;
        int xx=2*x+1,yy=2*y+1,zz=2*z+1,r2=xx*xx+yy*yy+zz*zz;
        if(r2<=4*reach*reach)a.push_back({xx,yy,zz,r2,mix(seed^uint32_t(a.size()))});
    }
    if(a.size()<n)throw std::runtime_error("Particle lattice capacity");
    std::sort(a.begin(),a.end(),[](const Point& a,const Point& b){
        return std::tie(a.r2,a.key,a.x,a.y,a.z)<std::tie(b.r2,b.key,b.x,b.y,b.z);
    });a.resize(n);return a;
}
}
ApproachStaging approachStaging(Params p,double earthRadius,double theiaRadius){
    p.massRatio=std::clamp(p.massRatio,.01f,1.f);p.angle=std::clamp(p.angle,0.f,89.f);p.speed=std::clamp(p.speed,.1f,3.f);
    double mass=1.+p.massRatio,contact=earthRadius+theiaRadius;
    double speed=p.speed*std::sqrt(2*mass/contact),ang=p.angle*std::numbers::pi/180.;
    double L=contact*speed*std::sin(ang);
    auto rad2=[&](double r){return speed*speed-2*mass*(1/contact-1/r)-(L/r)*(L/r);};
    double separation=contact+1.25;
    if(rad2(separation)<=0.){
        // A low-speed oblique impact may only be physically reachable
        // from nearby. Shorten the approach, not the requested contact speed.
        double lo=contact,hi=separation;
        for(int k=0;k<48;k++){double mid=(lo+hi)*.5;if(rad2(mid)>0.)lo=mid;else hi=mid;}
        separation=contact+.95*(lo-contact);
    }
    double vR=-std::sqrt(std::max(0.,rad2(separation))),vT=L/separation;
    return {separation,speed,vR,vT};
}
void restagePristine(std::span<Particle> particles,Params p,const ApproachStaging& approach) noexcept{
    const double ratio=std::clamp(p.massRatio,.01f,1.f),mass=1.+ratio;
    const double centers[2]={-approach.separation*ratio/mass,approach.separation/mass};
    const double factor[2]={-ratio/mass,1./mass};
    for(auto& x:particles){
        const size_t body=x.home.w>.5f?1:0;
        x.pos.x=x.home.x+float(centers[body]);x.pos.y=x.home.y;x.pos.z=x.home.z;
        x.vel.x=float(factor[body]*approach.radialSpeed-p.spin*x.home.y);
        x.vel.y=float(factor[body]*approach.tangentialSpeed+p.spin*x.home.x);x.vel.z=0;
    }
}
ImpactScene profileScene(Params p,const EosTable& eos,const PlanetProfile& earth,const PlanetProfile& theia){
    p.count=std::clamp(p.count,256u,250000u);p.core=std::clamp(p.core,0.f,.85f);
    p.massRatio=std::clamp(p.massRatio,.01f,1.f);p.angle=std::clamp(p.angle,0.f,89.f);p.speed=std::clamp(p.speed,.1f,3.f);
    if(earth.mass!=1.||std::abs(theia.mass-p.massRatio)>1e-6)throw std::invalid_argument("Profile masses do not match setup");
    for(const auto* body:{&earth,&theia}){
        if(body->shells.empty()||std::abs(body->shells.back().outerMass-body->mass)>1e-10)throw std::invalid_argument("Incomplete starting profile");
        double core=0;for(auto& sh:body->shells)if(sh.material==Material::Iron)core+=sh.outerMass-sh.innerMass;
        if(std::abs(core/body->mass-p.core)>1e-6)throw std::invalid_argument("Profile core fraction does not match setup");
    }
    const double mass=1.+p.massRatio;
    const auto approach=approachStaging(p,earth.radius,theia.radius);
    ImpactScene result{{},earth.radius,theia.radius,approach.separation,approach.contactSpeed,std::hypot(approach.radialSpeed,approach.tangentialSpeed)};
    result.particles.reserve(p.count);
    uint32_t n1=std::clamp(uint32_t(std::lround(p.count/mass)),2u,p.count-2);
    for(uint32_t body=0;body<2;body++){
        const PlanetProfile& profile=body?theia:earth;
        uint32_t n=body?p.count-n1:n1;
        // Each body and material carries exactly its prescribed mass
        // (up to particle float rounding), including low-count previews.
        uint32_t ncore=p.core>0?std::clamp(uint32_t(std::lround(n*p.core)),1u,n-1):0;
        auto sites=lattice(n,p.seed^(body*0x9e3779b9u));
        double orientation=2.*std::numbers::pi*double(mix(p.seed^body)>>8)/16777216.;
        double co=std::cos(orientation),si=std::sin(orientation);
        size_t start=result.particles.size(),shell=0;
        double cx=0,cy=0,cz=0,bodyMass=0;
        for(uint32_t i=0;i<n;i++){
            bool iron=i<ncore;double particleMass=iron?profile.mass*p.core/ncore:profile.mass*(1.-p.core)/(n-ncore);
            double enclosed=iron?(i+.5)*particleMass:profile.mass*p.core+(i-ncore+.5)*particleMass;
            while(shell+1<profile.shells.size()&&profile.shells[shell].outerMass<enclosed)++shell;
            const auto& sh=profile.shells[shell];
            if(sh.material!=(iron?Material::Iron:Material::Rock))throw std::runtime_error("Particle material and profile disagree");
            double f=(enclosed-sh.innerMass)/(sh.outerMass-sh.innerMass);
            double r0=sh.innerRadius,r1=sh.outerRadius,r=std::cbrt(std::lerp(r0*r0*r0,r1*r1*r1,f));
            auto site=sites[i];double scale=r/std::sqrt(double(site.r2)),xx=scale*site.x,yy=scale*site.y;
            V4 local{float(co*xx-si*yy),float(si*xx+co*yy),float(scale*site.z),float(body)};
            auto state=eos.rhoTemperature(sh.material,float(sh.density),sh.eos.temperature);
            if(!state.inRange)throw std::runtime_error("Initial particle outside ANEOS table");
            Particle x;x.pos={local.x,local.y,local.z,float(particleMass)};
            x.vel={0,0,0,state.u};x.therm={float(sh.density),state.pressure,state.temperature,float(iron)};
            x.home=local;result.particles.push_back(x);
            cx+=local.x*particleMass;cy+=local.y*particleMass;cz+=local.z*particleMass;bodyMass+=particleMass;
        }
        for(size_t i=start;i<result.particles.size();i++){
            auto& x=result.particles[i];
            x.home.x-=float(cx/bodyMass);x.home.y-=float(cy/bodyMass);x.home.z-=float(cz/bodyMass);
        }
    }
    restagePristine(result.particles,p,approach);
    return result;
}
}
