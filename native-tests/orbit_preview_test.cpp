#include "orbit_preview.h"
#include "planet_profile.h"
#include <iostream>
#include <fstream>
#include <cassert>
using namespace impact;
int main(int argc,char** argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary|std::ios::ate);assert(f);
    auto bytes=f.tellg();std::vector<uint32_t> words(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(words.data()),bytes);assert(f);EosTable eos(words);
    Params p;p.count=4096;
    for(float ratio:{.02f,.12f,.5f}){
        p.massRatio=ratio;auto earth=hydrostaticPlanet(eos,1.,p.core),theia=hydrostaticPlanet(eos,ratio,p.core);
        for(float angle:{0.f,45.f,85.f})for(float speed:{.8f,1.1f,2.f}){
            p.angle=angle;p.speed=speed;auto scene=profileScene(p,eos,earth,theia);
            auto forecast=predictApproach(scene.particles,scene.earthRadius,scene.theiaRadius);
            std::cout<<ratio<<" "<<angle<<" "<<speed<<": "<<forecast.hits<<" "<<forecast.angleDeg<<" "<<forecast.speed/scene.contactSpeed<<" "<<forecast.time<<" "<<forecast.segments.size()<<std::endl;
            // At near-grazing contact the radial speed is tiny; allow
            // finite staging precision, but never a plausible-looking false hit.
            assert(forecast.hits&&forecast.time>=0&&forecast.time<60);
            assert(std::abs(forecast.speed/scene.contactSpeed-1)<.0003);
            assert(std::abs(forecast.angleDeg-angle)<.12);
            assert(std::abs(forecast.parameter-(scene.earthRadius+scene.theiaRadius)*std::sin(angle*3.141592653589793/180.))<.003);
            assert(forecast.segments.size()<200);
        }
    }
    std::cout<<"PASS analytic approach agrees with actual staged masses, speeds, angles and radii\n";
}
