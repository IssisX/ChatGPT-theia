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
struct ImpactScene { std::vector<Particle> particles; double earthRadius, theiaRadius, separation, contactSpeed, initialRelativeSpeed; };
ImpactScene profileScene(Params p,const EosTable& eos,const PlanetProfile& earth,const PlanetProfile& theia);
PlanetProfile hydrostaticPlanet(const EosTable& eos,double mass,double coreFraction,uint32_t resolution=512);
}
