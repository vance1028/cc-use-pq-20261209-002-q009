#pragma once

#include "reconstruction/operator.hpp"

namespace terrain {

struct Result {
    std::vector<double> grid;
    Index iterations{};
};

Result reconstruct(const System& system, const Controls& controls);
std::vector<double> audit(const System& system, const Controls& controls,
                          const std::vector<double>& grid);

} // namespace terrain
