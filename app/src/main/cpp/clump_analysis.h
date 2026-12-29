#pragma once
#include "physics.h"
#include <span>
#include <array>
#include <vector>
#include <cstdint>
#include <limits>
#include <string>

namespace impact {
using DVec=std::array<double,3>;
struct OrbitElements {
    double distance=0,energy=0,eccentricity=NAN,semiMajor=NAN,period=NAN,periapsis=NAN,roche=NAN;
    bool bound=false,outer=false;
};
struct Clump {
    uint32_t id=0,count=0;
    double mass=0,volume=0,radius=0,iron=0,fromEarth=0,fromTheia=0;
    DVec center{},velocity{};
    OrbitElements orbit;
    bool moonCandidate=false;
};
struct ClumpReport {
    float time=0;
    double linkLength=0,minMass=0,totalMass=0,unresolvedMass=0;
    std::vector<Clump> clumps; // descending bound mass; id = rank + 1
    std::vector<uint32_t> membership; // 0 unresolved, exact input order
    size_t bytes() const {return sizeof(*this)+clumps.capacity()*sizeof(Clump)+membership.capacity()*sizeof(uint32_t);}
};
OrbitElements relativeOrbit(const Clump& primary,const Clump& other);
// Friends-of-friends at a mass-scaled length, followed by conservative
// self-binding removal. No cross-body gravitational merging or future-moon
// prediction is implied. Call off the live solver/render thread.
ClumpReport analyzeClumps(std::span<const Particle> particles,float time,float softening);
std::string describeClumps(const ClumpReport& report);
struct ClumpMarker {float x=0,y=0;uint32_t id=0,kind=0;};
struct ClumpCamera {float yaw=0,pitch=0,zoom=0,aspect=0,radius=0;bool cut=false,surface=false;float targetX=0;};
// Reproject the current positions of previously classified particle IDs,
// including recorded interpolation. Never extrapolate an old centroid.
std::vector<ClumpMarker> projectClumpMarkers(const ClumpReport&,std::span<const Particle> first,std::span<const Particle> endpoint,
                                            float blend,float shown,const ClumpCamera&);
}
