#pragma once

#include "model/evidence.hpp"

namespace terrain {

struct Stencil {
    std::array<Index, 4> neighbor{missing, missing, missing, missing};
    std::array<double, 4> coupling{};
    double anchoring{};
    double diagonal{};
    double rhs{};
};

struct System {
    std::vector<Index> grid_to_row;
    std::vector<Index> row_to_grid;
    std::vector<Stencil> rows;
    std::vector<std::pair<Index, Index>> blocks;
};

System assemble(const Survey& survey, const Topology& topology, const Evidence& evidence,
                const std::vector<double>& forcing = {});
double apply(const Stencil& row, Index index, const std::vector<double>& values);
double residual_norm(const System& system, const std::vector<double>& values, Index begin, Index end);
double rhs_norm(const System& system, Index begin, Index end);
double residual_limit(const Controls& controls, double rhs);
std::vector<double> expand(const System& system, const std::vector<double>& values);
std::vector<double> compress(const System& system, const std::vector<double>& grid);

} // namespace terrain
