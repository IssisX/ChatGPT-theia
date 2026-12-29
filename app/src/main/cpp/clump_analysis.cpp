#include "clump_analysis.h"
#include "eos.h"
#include "gravity_tree.h"
#include <unordered_map>
#include <numeric>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <algorithm>
#include <sstream>
#include <iomanip>

namespace impact {
namespace {
DVec point(const V4& x){return {x.x,x.y,x.z};}
DVec sub(DVec a,DVec b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
DVec mul(DVec a,double x){return {a[0]*x,a[1]*x,a[2]*x};}
double norm2(DVec x){return x[0]*x[0]+x[1]*x[1]+x[2]*x[2];}
double norm(DVec x){return std::sqrt(norm2(x));}
DVec crossD(DVec a,DVec b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
struct Cell {int64_t x,y,z;bool operator==(const Cell&)const=default;};
struct CellHash {
    size_t operator()(const Cell& c)const noexcept {
        auto mix=[](uint64_t x){x^=x>>30;x*=0xbf58476d1ce4e5b9ull;x^=x>>27;x*=0x94d049bb133111ebull;return x^(x>>31);};
        return size_t(mix(uint64_t(c.x))^mix(uint64_t(c.y)+0x9e3779b97f4a7c15ull)^mix(uint64_t(c.z)+0x3c6ef372fe94f82aull));
    }
};
struct Sets {
    std::vector<uint32_t> parent;
    explicit Sets(size_t n):parent(n){std::iota(parent.begin(),parent.end(),0u);}
    uint32_t find(uint32_t x){while(x!=parent[x]){parent[x]=parent[parent[x]];x=parent[x];}return x;}
    void join(uint32_t a,uint32_t b){a=find(a);b=find(b);if(a!=b)parent[std::max(a,b)]=std::min(a,b);}
};
Clump moments(std::span<const Particle> p,const std::vector<uint32_t>& indices){
    Clump c;c.count=uint32_t(indices.size());
    for(auto i:indices){const auto& a=p[i];double m=a.pos.w;c.mass+=m;c.volume+=m/a.therm.x;c.iron+=a.therm.w==1?m:0;c.fromEarth+=a.home.w==0?m:0;c.fromTheia+=a.home.w==1?m:0;
        auto x=point(a.pos),v=point(a.vel);for(unsigned k=0;k<3;k++){c.center[k]+=m*x[k];c.velocity[k]+=m*v[k];}}
    if(c.mass>0){c.center=mul(c.center,1/c.mass);c.velocity=mul(c.velocity,1/c.mass);c.radius=std::cbrt(3*c.volume/(4*std::numbers::pi));}return c;
}
std::vector<std::vector<uint32_t>> connected(std::span<const Particle> p,const std::vector<uint32_t>& all,double link){
    const double cellSize=link/std::sqrt(3.),link2=link*link;
    if(!(link>0&&std::isfinite(link)))throw std::invalid_argument("invalid clump linking length");
    std::unordered_map<Cell,std::vector<uint32_t>,CellHash> cells;cells.reserve(all.size());Sets sets(all.size());
    for(uint32_t i=0;i<all.size();i++){auto x=point(p[all[i]].pos);auto coordinate=[&](double v){double k=std::floor(v/cellSize);if(std::abs(k)>9e15)throw std::invalid_argument("clump grid overflow");return int64_t(k);};
        Cell c{coordinate(x[0]),coordinate(x[1]),coordinate(x[2])};auto& members=cells[c];if(!members.empty())sets.join(members.front(),i);members.push_back(i);}
    // Every point in one cell is within the link (cell diagonal = link).
    // Only test two cells when they may connect and aren't already joined.
    for(auto& [c,members]:cells)for(int dz=-2;dz<=2;dz++)for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++){
        if(dz<0||(dz==0&&dy<0)||(dz==0&&dy==0&&dx<=0))continue;
        auto found=cells.find({c.x+dx,c.y+dy,c.z+dz});if(found==cells.end())continue;
        auto& other=found->second;if(sets.find(members.front())==sets.find(other.front()))continue;
        bool linked=false;for(auto a:members){for(auto b:other)if(norm2(sub(point(p[all[a]].pos),point(p[all[b]].pos)))<=link2){linked=true;break;}if(linked)break;}
        if(linked)sets.join(members.front(),other.front());
    }
    std::vector<std::vector<uint32_t>> groups(all.size());for(uint32_t i=0;i<all.size();i++)groups[sets.find(i)].push_back(all[i]);
    std::erase_if(groups,[](const auto& g){return g.size()<10;});return groups;
}

}
OrbitElements relativeOrbit(const Clump& a,const Clump& b){
    OrbitElements o;DVec r=sub(b.center,a.center),v=sub(b.velocity,a.velocity);o.distance=norm(r);double mu=a.mass+b.mass;
    if(!(o.distance>0&&mu>0))return o;
    o.energy=.5*norm2(v)-mu/o.distance;auto h=crossD(r,v);
    // Eccentricity vector avoids a negative radicand near a circular orbit.
    o.eccentricity=norm(sub(mul(crossD(v,h),1/mu),mul(r,1/o.distance)));
    if(a.radius>0&&a.volume>0&&b.volume>0&&b.mass>0)o.roche=2.44*a.radius*std::cbrt((a.mass/a.volume)/(b.mass/b.volume));
    o.bound=o.energy<0&&o.eccentricity<1;
    if(o.bound){o.semiMajor=-mu/(2*o.energy);o.periapsis=o.semiMajor*(1-o.eccentricity);o.period=2*std::numbers::pi*std::sqrt(o.semiMajor*o.semiMajor*o.semiMajor/mu);o.outer=std::isfinite(o.roche)&&o.periapsis>std::max(o.roche,a.radius+b.radius);}
    return o;
}
ClumpReport analyzeClumps(std::span<const Particle> p,float time,float softening){
    if(p.empty()||p.size()>250000||!std::isfinite(time)||time<0||!(softening>0)||!std::isfinite(softening))throw std::invalid_argument("invalid clump input");
    ClumpReport report;report.time=time;report.membership.resize(p.size());double maxMass=0;
    for(const auto& a:p){
        if(!(a.pos.w>0&&a.therm.x>0&&std::isfinite(a.therm.x)&&std::isfinite(a.pos.w))||!std::isfinite(norm2(point(a.pos)))||!std::isfinite(norm2(point(a.vel))))throw std::invalid_argument("invalid clump particle");
        maxMass=std::max(maxMass,double(a.pos.w));report.totalMass+=a.pos.w;
    }
    // Resolution-scaled grouping length, 1.55 reference-spacing units.
    // This is a disclosed analysis parameter, not a physical force cutoff.
    report.linkLength=1.55*std::cbrt(maxMass/(3300./densityUnit));report.minMass=10*maxMass;
    std::vector<uint32_t> all(p.size());std::iota(all.begin(),all.end(),0u);
    auto groups=connected(p,all,report.linkLength);
    struct Resolved {Clump info;std::vector<uint32_t> members;};std::vector<Resolved> resolved;
    struct Work {std::vector<uint32_t> indices;int pass=0;};std::vector<Work> todo;
    for(auto& g:groups)todo.push_back({std::move(g),0});
    while(!todo.empty()){
        auto work=std::move(todo.back());todo.pop_back();auto& indices=work.indices;
        if(indices.size()<10||work.pass>=8)continue;
        Clump c=moments(p,indices);if(c.mass+1e-12<report.minMass)continue;
        double extent=0;for(auto i:indices)extent=std::max(extent,norm(sub(point(p[i].pos),c.center)));
        std::vector<uint32_t> kept;kept.reserve(indices.size());std::vector<Particle> dense;std::unique_ptr<GravityTree> tree;
        for(uint32_t k=0;k<indices.size();k++){
            auto i=indices[k];double kin=.5*norm2(sub(point(p[i].vel),c.velocity));double far=norm(sub(point(p[i].pos),c.center))+extent;
            // Weakest possible softened attraction from the finite extent.
            // Calm members need no second tree traversal or copy at all.
            double weak=-(c.mass-p[i].pos.w)/std::hypot(far,double(softening));
            if(kin+weak<0){kept.push_back(i);continue;}
            if(!tree){dense.reserve(indices.size());for(auto j:indices)dense.push_back(p[j]);tree=std::make_unique<GravityTree>(dense);}
            double phi=tree->potential(k,.35,softening);
            // Treat marginal estimates as unresolved rather than certifying
            // a loosely bound high-speed fragment on a tree approximation.
            if(kin+phi<-.01*std::abs(phi))kept.push_back(i);
        }
        if(kept.size()==indices.size())resolved.push_back({c,std::move(indices)});
        else if(kept.size()>=10){
            // Removing an escaping bridge can split a FOF component. Re-link
            // the survivors before recomputing their individual potentials.
            for(auto& component:connected(p,kept,report.linkLength))todo.push_back({std::move(component),work.pass+1});
        }
    }
    std::sort(resolved.begin(),resolved.end(),[](const auto& a,const auto& b){return a.info.mass!=b.info.mass?a.info.mass>b.info.mass:a.members.front()<b.members.front();});
    double boundMass=0;for(uint32_t k=0;k<resolved.size();k++){auto& item=resolved[k];item.info.id=k+1;boundMass+=item.info.mass;for(auto i:item.members)report.membership[i]=k+1;report.clumps.push_back(item.info);}
    report.unresolvedMass=std::max(0.,report.totalMass-boundMass);
    if(!report.clumps.empty()){
        const auto& primary=report.clumps.front();bool mixed=time>0&&primary.fromEarth>=report.minMass&&primary.fromTheia>=report.minMass;
        for(size_t k=1;k<report.clumps.size();k++){
            auto& c=report.clumps[k];c.orbit=relativeOrbit(primary,c);c.moonCandidate=mixed&&c.orbit.outer&&c.mass<=.1*primary.mass;
        }
    }
    return report;
}
std::string describeClumps(const ClumpReport& r){
    std::ostringstream text;text<<std::fixed<<std::setprecision(1);
    constexpr double secondsPerUnit=805.4686584392082;
    text<<r.clumps.size()<<" resolved clumps · "<<r.time*secondsPerUnit/60.<<" min analyzed\n";
    for(size_t k=0;k<std::min<size_t>(r.clumps.size(),6);k++){
        const Clump& c=r.clumps[k];text<<k+1<<". ";
        if(k==0)text<<(c.fromEarth>=c.fromTheia?"Earth remnant":"Largest remnant");
        else if(r.time==0&&c.fromTheia>c.fromEarth)text<<"Theia · approaching";
        else if(c.moonCandidate)text<<"Moon-seed candidate";
        else if(c.orbit.outer)text<<"Outer bound clump";
        else if(c.orbit.bound)text<<"Inner bound clump";
        else text<<"Unbound relative to largest remnant";
        text<<" · "<<std::setprecision(4)<<c.mass<<" Earth masses\n";
        if(k&&c.orbit.bound)text<<"    a "<<std::setprecision(2)<<c.orbit.semiMajor<<" Earth radii · e "<<std::setprecision(3)<<c.orbit.eccentricity<<" · period "<<std::setprecision(2)<<c.orbit.period*secondsPerUnit/3600.<<" h\n";
    }
    if(r.clumps.size()>6)text<<"+ "<<r.clumps.size()-6<<" more resolved clumps\n";
    text<<std::setprecision(1)<<100*r.unresolvedMass/std::max(r.totalMass,1e-20)<<"% unresolved or mechanically unbound. Estimated instantaneous orbits; not predicted moons.";
    return text.str();
}

std::vector<ClumpMarker> projectClumpMarkers(const ClumpReport& report,std::span<const Particle> first,std::span<const Particle> endpoint,
                                            float blend,float shown,const ClumpCamera& pc){
    if(!std::isfinite(shown)||shown<report.time||shown-report.time>.25f||report.membership.size()!=first.size()||
       (!endpoint.empty()&&endpoint.size()!=first.size())||!(pc.aspect>0&&pc.zoom>0&&pc.radius>0)||!std::isfinite(blend))return {};
    blend=endpoint.empty()?0.f:std::clamp(blend,0.f,1.f);
    constexpr size_t limit=6;std::array<DVec,limit> center{};std::array<double,limit> mass{};std::array<bool,limit> visible{};
    const double cy=std::cos(pc.yaw),sy=std::sin(pc.yaw),ct=std::cos(pc.pitch),st=std::sin(pc.pitch);
    for(size_t i=0;i<first.size();i++){
        uint32_t id=report.membership[i];if(!id||id>limit)continue;size_t j=id-1;double m=first[i].pos.w;mass[j]+=m;
        const auto a=first[i].pos,b=endpoint.empty()?a:endpoint[i].pos;
        const double x=std::lerp(a.x,b.x,blend),y=std::lerp(a.y,b.y,blend),z=std::lerp(a.z,b.z,blend);
        center[j][0]+=m*x;center[j][1]+=m*y;center[j][2]+=m*z;
        if(!pc.cut)visible[j]=true;
        else if(!visible[j]){
            const float r0=pc.radius;float radius=r0;
            if(pc.surface){double rho=endpoint.empty()?first[i].therm.x:std::lerp(first[i].therm.x,endpoint[i].therm.x,blend);radius=std::clamp(float(1.65*std::cbrt(std::max(m/(4.1887902*std::max(rho,1e-9)),1e-15))),.18f*r0,2.2f*r0);}
            const double depth=pc.zoom-((x-pc.targetX)*sy*ct-y*st+z*cy*ct);visible[j]=depth+radius>=pc.zoom+pc.targetX*sy*ct;
        }
    }
    double projection=1.85*std::min(double(pc.aspect),1.);std::vector<ClumpMarker> out;
    for(size_t j=0;j<std::min(report.clumps.size(),limit);j++){
        if(mass[j]<=0||!visible[j])continue;double x=center[j][0]/mass[j],y=center[j][1]/mass[j],z=center[j][2]/mass[j];
        x-=pc.targetX;double depth=pc.zoom-(x*sy*ct-y*st+z*cy*ct);if(depth<.15)continue;
        double u=.5+.5*projection*(x*cy-z*sy)/(depth*pc.aspect),v=.5+.5*projection*(x*sy*st+y*ct+z*cy*st)/depth;
        if(u<.03||u>.97||v<.09||v>.94)continue;
        const auto& c=report.clumps[j];uint32_t kind=j==0?(c.fromEarth>=c.fromTheia?0u:4u):report.time==0&&c.fromTheia>c.fromEarth?1u:c.moonCandidate?2u:3u;
        out.push_back({float(u),float(v),c.id,kind});
    }
    return out;
}

}
