#include "gravity_tree.h"
#include <limits>
#include <numeric>
#include <stdexcept>

namespace impact {
namespace {
constexpr uint32_t missing=UINT32_MAX;
constexpr uint32_t leafCapacity=16;
constexpr unsigned maxDepth=24;
std::array<double,3> point(const Particle& p){return {p.pos.x,p.pos.y,p.pos.z};}
unsigned octant(const Particle& p,const std::array<double,3>& c){
    return unsigned(p.pos.x>=c[0])|(unsigned(p.pos.y>=c[1])<<1)|(unsigned(p.pos.z>=c[2])<<2);
}
}
GravityTree::GravityTree(const std::vector<Particle>& particles):p_(particles){
    if(p_.empty()||p_.size()>262144)throw std::invalid_argument("particle count outside reference limits");
    std::array<double,3> lo=point(p_[0]),hi=lo;
    for(const auto& p:p_){
        auto a=point(p);
        if(!std::isfinite(p.pos.w)||p.pos.w<=0)throw std::invalid_argument("invalid mass");
        for(int k=0;k<3;k++){if(!std::isfinite(a[k]))throw std::invalid_argument("invalid position");lo[k]=std::min(lo[k],a[k]);hi[k]=std::max(hi[k],a[k]);}
    }
    std::array<double,3> c{};double half=1e-8;
    for(int k=0;k<3;k++){c[k]=(lo[k]+hi[k])*.5;half=std::max(half,(hi[k]-lo[k])*.5);}
    // Include extrema exactly, even in the presence of rounding.
    half=std::nextafter(half,std::numeric_limits<double>::infinity());
    order_.resize(p_.size());scratch_.resize(p_.size());slot_.resize(p_.size());
    std::iota(order_.begin(),order_.end(),0u);tree_.reserve(p_.size()/4);
    build(0,uint32_t(p_.size()),c,half,0);
    for(uint32_t i=0;i<order_.size();i++)slot_[order_[i]]=i;
}
uint32_t GravityTree::build(uint32_t begin,uint32_t end,std::array<double,3> center,double half,unsigned depth){
    uint32_t me=uint32_t(tree_.size());tree_.push_back({});
    Node node;node.begin=begin;node.end=end;node.center=center;node.half=half;node.child.fill(missing);
    // Stable original order inside every leaf, so equal-position particles
    // and equal Morton keys have a deterministic accumulation order.
    for(uint32_t s=begin;s<end;s++){const auto& a=p_[order_[s]];double m=a.pos.w;node.mass+=m;auto q=point(a);for(int k=0;k<3;k++)node.com[k]+=m*q[k];}
    for(int k=0;k<3;k++)node.com[k]/=node.mass;
    if(end-begin>leafCapacity&&depth<maxDepth){
        std::array<uint32_t,8> sizes{},offset{},cursor{};
        for(uint32_t s=begin;s<end;s++)++sizes[octant(p_[order_[s]],center)];
        uint32_t at=begin;for(int n=0;n<8;n++){offset[n]=cursor[n]=at;at+=sizes[n];}
        for(uint32_t s=begin;s<end;s++){unsigned n=octant(p_[order_[s]],center);scratch_[cursor[n]++]=order_[s];}
        std::copy(scratch_.begin()+begin,scratch_.begin()+end,order_.begin()+begin);
        node.leaf=false;
        for(unsigned n=0;n<8;n++)if(sizes[n]){
            auto next=center;for(int k=0;k<3;k++)next[k]+=((n>>k)&1?1:-1)*half*.5;
            node.child[n]=build(offset[n],offset[n]+sizes[n],next,half*.5,depth+1);
        }
    }
    tree_[me]=node;return me;
}
V4 GravityTree::acceleration(uint32_t target,double theta,double soft) const{
    if(target>=p_.size()||!std::isfinite(theta)||theta<0||theta>1||!std::isfinite(soft)||soft<=0)throw std::invalid_argument("invalid traversal parameters");
    auto x=point(p_[target]);std::array<double,3> f{};
    const auto add=[&](const std::array<double,3>& q,double mass){
        std::array<double,3> d{};double r2=soft*soft;
        for(int k=0;k<3;k++){d[k]=q[k]-x[k];r2+=d[k]*d[k];}
        double scale=mass/(r2*std::sqrt(r2));for(int k=0;k<3;k++)f[k]+=d[k]*scale;
    };
    // A depth-24 octree needs at most 1+7*24 pending entries.
    std::array<uint32_t,1+7*maxDepth> stack{};size_t used=1;stack[0]=0;
    while(used){
        const auto& n=tree_[stack[--used]];
        if(n.leaf){
            for(uint32_t s=n.begin;s<n.end;s++){auto j=order_[s];if(j!=target)add(point(p_[j]),p_[j].pos.w);}
            continue;
        }
        bool owns=slot_[target]>=n.begin&&slot_[target]<n.end;
        double d2=0,offset2=0;for(int k=0;k<3;k++){double d=n.com[k]-x[k],off=n.com[k]-n.center[k];d2+=d*d;offset2+=off*off;}
        // Conservative opening criterion includes displacement between the
        // center of mass and center of the cell.
        if(!owns&&theta>0&&std::sqrt(d2)>2*n.half/theta+std::sqrt(offset2)){add(n.com,n.mass);continue;}
        for(int j=7;j>=0;j--)if(n.child[j]!=missing){if(used==stack.size())throw std::logic_error("tree traversal overflow");stack[used++]=n.child[j];}
    }
    return {float(f[0]),float(f[1]),float(f[2]),0};
}
// Same conservative opening geometry as acceleration() and the native GPU
// gravity tree, with self contribution explicitly excluded.
double GravityTree::potential(uint32_t target,double theta,double soft) const{
    if(target>=p_.size()||!std::isfinite(theta)||theta<0||theta>1||!std::isfinite(soft)||soft<=0)throw std::invalid_argument("invalid potential traversal parameters");
    auto x=point(p_[target]);double potential=0;
    auto add=[&](const std::array<double,3>& q,double m){double r2=soft*soft;for(int k=0;k<3;k++){double d=q[k]-x[k];r2+=d*d;}potential-=m/std::sqrt(r2);};
    std::array<uint32_t,1+7*maxDepth> stack{};size_t used=1;stack[0]=0;
    while(used){
        const auto& n=tree_[stack[--used]];
        if(n.leaf){for(uint32_t s=n.begin;s<n.end;s++){uint32_t j=order_[s];if(j!=target)add(point(p_[j]),p_[j].pos.w);}continue;}
        bool owns=slot_[target]>=n.begin&&slot_[target]<n.end;
        double d2=0,offset2=0;for(int k=0;k<3;k++){double d=n.com[k]-x[k],off=n.com[k]-n.center[k];d2+=d*d;offset2+=off*off;}
        if(!owns&&theta>0&&std::sqrt(d2)>2*n.half/theta+std::sqrt(offset2)){add(n.com,n.mass);continue;}
        for(int j=7;j>=0;j--)if(n.child[j]!=missing){if(used==stack.size())throw std::logic_error("tree traversal overflow");stack[used++]=n.child[j];}
    }
    return potential;
}

}
