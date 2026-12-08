#pragma once

#include "model/case.hpp"

namespace terrain {

struct Region {
    Index begin{};
    Index end{};
    Index first{};
    Index fixed_faces{};
    double exterior_flux{};
};

struct Topology {
    std::vector<Index> owner;
    std::vector<Index> order;
    std::vector<Region> regions;
};

Topology partition(const Survey& survey);

} // namespace terrain
