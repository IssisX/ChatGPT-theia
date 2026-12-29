#pragma once
#include "eos.h"
#include "physics.h"
#include <vector>

namespace impact {
struct PlanetShell {
    double innerMass, outerMass, innerRadius, outerRadius;
    double innerPressure, outerPressure, density;
    EosState eos;
    Material material;
};
struct PlanetProfile {
    double mass=0, radius=0, centralPressure=0, surfacePressure=0;
    std::vector<PlanetShell> shells;
};
struct ApproachStaging { double separation, contactSpeed, radialSpeed, tangentialSpeed; };
ApproachStaging approachStaging(Params p,double earthRadius,double theiaRadius);
void restagePristine(std::span<Particle> particles,Params p,const ApproachStaging& approach) noexcept;
inline bool canRestagePristine(bool pristine,float time,bool replaying,const Params& old,const Params& next) noexcept{
    return pristine&&time==0.f&&!replaying&&old.count==next.count&&old.seed==next.seed&&
           old.massRatio==next.massRatio&&old.core==next.core;
}
struct ImpactScene { std::vector<Particle> particles; double earthRadius, theiaRadius, separation, contactSpeed, initialRelativeSpeed; };
ImpactScene profileScene(Params p,const EosTable& eos,const PlanetProfile& earth,const PlanetProfile& theia);
PlanetProfile hydrostaticPlanet(const EosTable& eos,double mass,double coreFraction,uint32_t resolution=512);
}
