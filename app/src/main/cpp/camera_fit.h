#pragma once
#include <algorithm>
#include <cmath>
namespace impact {
struct ApproachFrame { float targetX=0, distance=7.8f; };
// Enclose the two actual staged body spheres and all permitted particle
// billboards. The sphere projection bound holds for any orbit angle and
// either aspect: the renderer uses at most 1.85 scale on either axis.
inline ApproachFrame frameApproach(double earthRadius,double theiaRadius,double separation,double ratio,float h){
    const double a=-separation*ratio/(1.+ratio), b=separation/(1.+ratio);
    const double left=std::min(a-earthRadius,b-theiaRadius),right=std::max(a+earthRadius,b+theiaRadius);
    const double center=(left+right)*.5;
    const double radius=(right-left)*.5 + 2.2*double(h);
    constexpr double margin=.84;
    return {float(center),float(std::clamp(radius*std::sqrt(1.+std::pow(1.85/margin,2)),1.8,35.))};
}
}
