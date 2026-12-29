#pragma once
#include <array>
#include <vector>
#include <cstdint>
#include <cmath>
#include <algorithm>
namespace impact {
struct alignas(16) V4 { float x=0,y=0,z=0,w=0; };
struct alignas(16) Particle {
    V4 pos; // xyz in Earth radii; mass
    V4 vel; // xyz in code units; thermal energy per mass
    V4 therm; // density, pressure, temperature K, material (0 rock, 1 iron)
    V4 home; // initial local coords and originating body
    float coolingResidual=0; // unapplied, sub-ULP specific radiative loss
    float lastShockTime=-1,shockHeat=0; // time and specific energy of last resolved viscous-heating impulse
    uint32_t clumpId=0; // unclassified; future clump analysis never aliases float bits
};
static_assert(sizeof(Particle)==80);
struct Params { uint32_t count=4096; float angle=45,speed=1.1f,massRatio=.12f,core=.31f; uint32_t seed=1; float spin=0; };
struct Diag { double energy=0,angular=0; };
inline V4 operator+(V4 a,V4 b){return {a.x+b.x,a.y+b.y,a.z+b.z,0};}
inline V4 operator-(V4 a,V4 b){return {a.x-b.x,a.y-b.y,a.z-b.z,0};}
inline V4 operator*(V4 a,float s){return {a.x*s,a.y*s,a.z*s,0};}
inline double dot(V4 a,V4 b){return double(a.x)*b.x+double(a.y)*b.y+double(a.z)*b.z;}
inline V4 cross(V4 a,V4 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x,0};}
std::vector<Particle> makeScene(Params p);
std::vector<V4> gravity(const std::vector<Particle>& x,float soft);
void leapfrog(std::vector<Particle>& x,float dt,float soft);
Diag diagnostics(const std::vector<Particle>& x,float soft);
}
