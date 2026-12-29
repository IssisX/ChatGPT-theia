#include "orbit_preview.h"
#include <numbers>
#include <stdexcept>

namespace impact {
namespace {
struct D {
    double x=0,y=0,z=0;
    D operator+(D b)const{return {x+b.x,y+b.y,z+b.z};}
    D operator-(D b)const{return {x-b.x,y-b.y,z-b.z};}
    D operator*(double a)const{return {x*a,y*a,z*a};}
    double dot(D b)const{return x*b.x+y*b.y+z*b.z;}
    double length()const{return std::sqrt(dot(*this));}
    bool finite()const{return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}
    V4 point(float style)const{return {float(x),float(y),float(z),style};}
};
D from(V4 v){return {v.x,v.y,v.z};}
struct Body {double mass=0;D pos{},vel{};};
struct Step {double t=0;D r{},v{};};
Step advance(Step s,double dt,double mass){
    auto acceleration=[&](D r){auto d=r.length();return r*(-mass/(d*d*d));};
    auto half=s.v+acceleration(s.r)*(.5*dt);
    auto r=s.r+half*dt;
    return {s.t+dt,r,half+acceleration(r)*(.5*dt)};
}
}
ApproachForecast predictApproach(std::span<const Particle> particles,double earthRadius,double theiaRadius){
    ApproachForecast out;
    if(!(earthRadius>0&&theiaRadius>0&&std::isfinite(earthRadius+theiaRadius)))return out;
    Body body[2];
    for(const auto& p:particles){
        if(!(p.pos.w>0)||!std::isfinite(p.pos.w))return out;
        auto& b=body[p.home.w>.5f?1:0];b.mass+=p.pos.w;
        b.pos=b.pos+from(p.pos)*p.pos.w;b.vel=b.vel+from(p.vel)*p.pos.w;
    }
    if(!(body[0].mass>0&&body[1].mass>0))return out;
    for(auto& b:body){b.pos=b.pos*(1./b.mass);b.vel=b.vel*(1./b.mass);}
    const double total=body[0].mass+body[1].mass, contact=earthRadius+theiaRadius;
    const D center=(body[0].pos*body[0].mass+body[1].pos*body[1].mass)*(1./total);
    const D drift=(body[0].vel*body[0].mass+body[1].vel*body[1].mass)*(1./total);
    Step s{0,body[1].pos-body[0].pos,body[1].vel-body[0].vel};
    if(!s.r.finite()||!s.v.finite()||s.r.length()<contact*.999999)return out;
    std::vector<Step> track{s};track.reserve(2048);
    // Contact is located by bisecting a bounded Verlet step, not taking a
    // large step through either body. These short steps keep the two-body
    // forecast much more accurate than the particle placement resolution.
    constexpr double limit=60.;
    if(s.r.length()<=contact)out.hits=true;
    while(!out.hits&&s.t<limit&&track.size()<60001){
        double dt=std::min({.004,.0015*s.r.length()/std::max(s.v.length(),1e-8),limit-s.t});
        if(!(dt>1e-10))break;
        Step next=advance(s,dt,total);
        if(next.r.length()<=contact){
            double lo=0,hi=dt;
            for(int k=0;k<36;k++){double m=(lo+hi)*.5;if(advance(s,m,total).r.length()>contact)lo=m;else hi=m;}
            s=advance(s,hi,total);track.push_back(s);out.hits=true;break;
        }
        // Don't draw endless miss trajectories. A turning-away encounter that
        // did not intersect the contact radius has no predicted first hit.
        if(s.r.dot(s.v)<0&&next.r.dot(next.v)>=0&&next.r.length()>contact){track.push_back(next);s=next;break;}
        track.push_back(next);s=next;
    }
    if(out.hits){
        out.time=s.t;out.speed=s.v.length();
        if(out.speed>0){out.angleDeg=std::acos(std::clamp(-s.r.dot(s.v)/(s.r.length()*out.speed),-1.,1.))*180./std::numbers::pi;
            out.parameter=s.r.length()*std::sin(out.angleDeg*std::numbers::pi/180.);}
    }
    auto position=[&](const Step& q,int who){return center+drift*q.t+q.r*(who?body[0].mass/total:-body[1].mass/total);};
    auto line=[&](D a,D b,float style){if((b-a).length()>1e-8&&a.finite()&&b.finite())out.segments.push_back({a.point(style),b.point(0)});};
    // Time based resampling of the exact integrated path, bounded in length.
    // Deliberately render these as labelled guides, not simulated particles.
    const size_t stride=std::max<size_t>(1,(track.size()+95)/96);
    for(int who=0;who<2;who++){
        for(size_t i=0;i+1<track.size();){
            size_t j=std::min(i+stride,track.size()-1);auto a=position(track[i],who),b=position(track[j],who);
            if((i/stride)%2==0||j+1==track.size())line(a,b,who?0.f:1.f);
            i=j;
        }
    }
    // Offset perpendicular to the relative velocity at contact. Its length
    // is R_contact sin(angle), not an arbitrary impact arrow.
    if(out.hits&&out.parameter>1e-5&&out.speed>0){
        const D earth=position(s,0),dir=s.v*(1./out.speed),offset=s.r-dir*s.r.dot(dir);
        const D tip=earth+offset;
        line(earth,tip,2);
        const double wing=std::min(.15,out.parameter*.23),along=wing*.55;
        const D inward=offset*(-wing/out.parameter);
        line(tip,tip+inward+dir*along,2);line(tip,tip+inward-dir*along,2);
    }
    return out;
}
}
