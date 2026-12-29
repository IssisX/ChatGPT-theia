#pragma once
#include "eos.h"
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
PlanetProfile hydrostaticPlanet(const EosTable& eos,double mass,double coreFraction,uint32_t resolution=512);
}
