#pragma once
#include "physics.h"
#include <span>

namespace impact {
struct PreviewSegment { V4 a,b; }; // a.w: 0 approach, 1 target motion, 2 impact offset.
static_assert(sizeof(PreviewSegment)==32);
struct ApproachForecast {
    std::vector<PreviewSegment> segments;
    double time=0, speed=0, angleDeg=0, parameter=0;
    bool hits=false;
};
// Point-mass two-body forecast from the actual mass-weighted staging state.
// It ends at the two continuum radii's first contact. It is a forecast,
// not a substitute for the SPH collision.
ApproachForecast predictApproach(std::span<const Particle> particles,double earthRadius,double theiaRadius);
}
