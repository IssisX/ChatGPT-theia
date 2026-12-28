#include "physics.h"
#include <numbers>
namespace impact {
static uint32_t mix(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
static float randf(uint32_t x){return float(mix(x)>>8)/16777216.f;}
std::vector<Particle> makeScene(Params p) {
    p.count=std::clamp(p.count,2u,262144u); p.massRatio=std::clamp(p.massRatio,.01f,1.f);
    p.angle=std::clamp(p.angle,0.f,89.f); p.speed=std::clamp(p.speed,.1f,3.f); p.core=std::clamp(p.core,0.f,.85f);
    float m=1+p.massRatio, radius=std::cbrt(p.massRatio), sep=2.5f+radius;
    float contact=1+radius, speed=p.speed*std::sqrt(2*m/contact);
    float startSpeed=std::sqrt(std::max(speed*speed-2*m*(1/contact-1/sep),.02f));
    float tangential=contact*speed*std::sin(p.angle*float(std::numbers::pi)/180)/sep;
    float radial=-std::sqrt(std::max(startSpeed*startSpeed-tangential*tangential,.001f));
    V4 relative={radial,tangential,0,0};
    uint32_t n1=std::clamp(uint32_t(std::lround(p.count/m)),1u,p.count-1);
    std::vector<Particle> out; out.reserve(p.count);
    for(uint32_t body=0;body<2;body++){
        uint32_t n=body?p.count-n1:n1;
        float rmax=body?radius:1.f, signedX=body?sep/m:-sep*p.massRatio/m;
        V4 motion=relative*(body?1/m:-p.massRatio/m);
        for(uint32_t i=0;i<n;i++){
            uint32_t id=uint32_t(out.size()), hash= mix(p.seed^id^0x9e3779b9);
            float r=rmax*std::cbrt((i+.5f)/n), z=2*randf(hash)-1;
            float a=2*float(std::numbers::pi)*randf(hash^0x51633e2d), q=std::sqrt(std::max(0.f,1-z*z));
            V4 local={r*q*std::cos(a),r*q*std::sin(a),r*z,float(body)};
            float iron=float(i)<float(n)*p.core?1.f:0.f;
            Particle x;
            x.pos={local.x+signedX,local.y,local.z,m/p.count};
            x.vel={motion.x-p.spin*local.y,motion.y+p.spin*local.x,motion.z, .012f+iron*.011333333f};
            x.therm={iron?.45f:.19f,0,iron?3500.f:1800.f,iron};
            x.home=local;out.push_back(x);
        }
    }
    // Center the actual equal-mass particle realization and remove roundoff/seed net momentum.
    double cx=0,cy=0,cz=0,vx=0,vy=0,vz=0;
    for(auto& x:out){cx+=x.pos.x;cy+=x.pos.y;cz+=x.pos.z;vx+=x.vel.x;vy+=x.vel.y;vz+=x.vel.z;}
    for(auto& x:out){x.pos.x-=cx/out.size();x.pos.y-=cy/out.size();x.pos.z-=cz/out.size();x.vel.x-=vx/out.size();x.vel.y-=vy/out.size();x.vel.z-=vz/out.size();}
    return out;
}
std::vector<V4> gravity(const std::vector<Particle>& x,float soft){
    std::vector<V4> f(x.size());
    for(size_t i=0;i<x.size();i++)for(size_t j=i+1;j<x.size();j++){
        V4 d=x[j].pos-x[i].pos; double q=dot(d,d)+double(soft)*soft;
        float g=float(1/(q*std::sqrt(q)));
        f[i]=f[i]+d*(g*x[j].pos.w); f[j]=f[j]-d*(g*x[i].pos.w);
    }
    return f;
}
void leapfrog(std::vector<Particle>& x,float dt,float soft) {
    auto a=gravity(x,soft);
    for(size_t i=0;i<x.size();i++){auto& p=x[i];p.vel.x+=a[i].x*dt*.5f;p.vel.y+=a[i].y*dt*.5f;p.vel.z+=a[i].z*dt*.5f;p.pos.x+=p.vel.x*dt;p.pos.y+=p.vel.y*dt;p.pos.z+=p.vel.z*dt;}
    a=gravity(x,soft);
    for(size_t i=0;i<x.size();i++){x[i].vel.x+=a[i].x*dt*.5f;x[i].vel.y+=a[i].y*dt*.5f;x[i].vel.z+=a[i].z*dt*.5f;}
}
Diag diagnostics(const std::vector<Particle>& x,float soft){
    Diag d; double lx=0,ly=0,lz=0;
    for(size_t i=0;i<x.size();i++){auto& p=x[i];d.energy+=.5*p.pos.w*dot(p.vel,p.vel); V4 l=cross(p.pos,p.vel);lx+=l.x*p.pos.w;ly+=l.y*p.pos.w;lz+=l.z*p.pos.w;
        for(size_t j=i+1;j<x.size();j++){V4 r=x[j].pos-p.pos;d.energy-=double(p.pos.w)*x[j].pos.w/std::sqrt(dot(r,r)+double(soft)*soft);}}
    d.angular=std::hypot(lx,ly,lz);return d;
}
}
