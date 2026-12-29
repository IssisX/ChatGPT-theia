#pragma once
#include "physics.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace impact {
// Deterministic CPU oracle for the eventual GPU octree. It is not in the
// Android hot loop. Nodes use contiguous particle ranges; self-containing
// nodes must always open, even if the angular test would accept them.
class GravityTree {
public:
    // The referenced snapshot must stay unchanged and outlive this tree.
    explicit GravityTree(const std::vector<Particle>& particles);
    GravityTree(std::vector<Particle>&&) = delete;
    V4 acceleration(uint32_t particle, double theta, double soft) const;
    double potential(uint32_t particle,double theta,double soft) const;
    std::size_t nodes() const { return tree_.size(); }
    std::size_t count() const { return order_.size(); }
private:
    struct Node {
        std::array<double,3> center{}, com{};
        double half=0, mass=0;
        uint32_t begin=0,end=0;
        std::array<uint32_t,8> child{};
        bool leaf=true;
    };
    const std::vector<Particle>& p_;
    std::vector<uint32_t> order_,slot_,scratch_;
    std::vector<Node> tree_;
    uint32_t build(uint32_t begin,uint32_t end,std::array<double,3> center,double half,unsigned depth);
};
}
