#pragma once

#include "model/topology.hpp"

namespace terrain {

struct FitCell {
    double weight{};
    double weighted_value{};
    Index count{};
};

struct RegionSupport {
    Index fit_count{};
    Index check_count{};
    bool anchored{};
};

struct Evidence {
    std::vector<FitCell> fit;
    std::vector<RegionSupport> support;
    std::vector<Index> checks;
};

Evidence allocate_evidence(const Survey& survey, const Topology& topology);

} // namespace terrain
