#include "reconstruction/operator.hpp"

#include <algorithm>
#include <cmath>

namespace terrain {
namespace {

void index_rows(System& system, const Topology& topology, const Evidence& evidence) {
    for (Index region = 0; region < topology.regions.size(); ++region) {
        const auto begin = system.row_to_grid.size();
        if (evidence.support[region].anchored) {
            const auto& source = topology.regions[region];
            for (Index position = source.begin; position < source.end; ++position) {
                const auto cell = topology.order[position];
                system.grid_to_row[cell] = system.row_to_grid.size();
                system.row_to_grid.push_back(cell);
            }
        }
        system.blocks.emplace_back(begin, system.row_to_grid.size());
    }
}

double harmonic(double left, double right) {
    return (2.0 * left * right) / (left + right);
}

void add_boundaries(System& system, const Survey& survey) {
    const auto& shape = survey.config.shape;
    for (const auto& side : survey.sides) {
        const auto index = system.grid_to_row[side.cell];
        if (index == missing) {
            continue;
        }
        auto& row = system.rows[index];
        const auto spacing = shape.step(side.face);
        if (side.kind == BoundaryKind::fixed) {
            const auto weight = 2.0 * survey.cells[side.cell].diffusion(side.face) / (spacing * spacing);
            row.diagonal += weight;
            row.anchoring += weight;
            row.rhs += weight * side.value;
        } else {
            row.rhs += side.value / spacing;
        }
    }
}

} // namespace

System assemble(const Survey& survey, const Topology& topology, const Evidence& evidence,
                const std::vector<double>& forcing) {
    if (!forcing.empty() && forcing.size() != survey.cells.size()) {
        throw SolveError("forcing has the wrong grid size");
    }
    System system;
    system.grid_to_row.assign(survey.cells.size(), missing);
    index_rows(system, topology, evidence);
    system.rows.resize(system.row_to_grid.size());
    const auto& shape = survey.config.shape;
    for (Index index = 0; index < system.rows.size(); ++index) {
        const auto cell = system.row_to_grid[index];
        const auto& material = survey.cells[cell];
        const auto& fit = evidence.fit[cell];
        auto& row = system.rows[index];
        row.anchoring = fit.weight;
        row.diagonal = fit.weight;
        row.rhs = fit.weighted_value;
        if (!forcing.empty()) {
            row.rhs += forcing[cell];
        }
        for (auto face : faces) {
            const auto adjacent = shape.adjacent(cell, face);
            if (adjacent == missing || !survey.cells[adjacent].active) {
                continue;
            }
            const auto coefficient = harmonic(material.diffusion(face), survey.cells[adjacent].diffusion(face));
            const auto distance = shape.step(face);
            const auto weight = coefficient / (distance * distance);
            const auto direction = face_index(face);
            row.diagonal += weight;
            row.neighbor[direction] = system.grid_to_row[adjacent];
            row.coupling[direction] = weight;
        }
    }
    add_boundaries(system, survey);
    for (const auto& row : system.rows) {
        if (!std::isfinite(row.rhs) || !std::isfinite(row.diagonal) || row.diagonal <= 0) {
            throw SolveError("invalid assembled operator");
        }
    }
    return system;
}

double apply(const Stencil& row, Index index, const std::vector<double>& values) {
    const double center = values[index];
    double result = row.anchoring * center;
    for (Index face = 0; face < row.neighbor.size(); ++face) {
        if (row.neighbor[face] != missing) {
            result += row.coupling[face] * (center - values[row.neighbor[face]]);
        }
    }
    return result;
}

double residual_norm(const System& system, const std::vector<double>& values, Index begin, Index end) {
    long double accumulation = 0;
    for (Index row = begin; row < end; ++row) {
        const auto residual = system.rows[row].rhs - apply(system.rows[row], row, values);
        accumulation += static_cast<long double>(residual) * residual;
    }
    return std::sqrt(accumulation);
}

double rhs_norm(const System& system, Index begin, Index end) {
    long double accumulation = 0;
    for (Index row = begin; row < end; ++row) {
        const auto rhs = system.rows[row].rhs;
        accumulation += static_cast<long double>(rhs) * rhs;
    }
    return std::sqrt(accumulation);
}

double residual_limit(const Controls& controls, double rhs) {
    return std::max(controls.absolute, rhs * controls.relative);
}

std::vector<double> expand(const System& system, const std::vector<double>& values) {
    if (values.size() != system.row_to_grid.size()) {
        throw SolveError("solution has the wrong size");
    }
    std::vector<double> grid(system.grid_to_row.size(), no_estimate);
    for (Index row = 0; row < values.size(); ++row) {
        grid[system.row_to_grid[row]] = values[row];
    }
    return grid;
}

std::vector<double> compress(const System& system, const std::vector<double>& grid) {
    if (grid.size() != system.grid_to_row.size()) {
        throw SolveError("result grid has the wrong size");
    }
    std::vector<double> result(system.row_to_grid.size());
    for (Index cell = 0; cell < grid.size(); ++cell) {
        const auto row = system.grid_to_row[cell];
        if (row != missing) {
            if (!std::isfinite(grid[cell])) {
                throw SolveError("estimated cell is missing a finite result");
            }
            result[row] = grid[cell];
        } else if (!std::isnan(grid[cell])) {
            throw SolveError("value assigned outside an anchored region");
        }
    }
    return result;
}

} // namespace terrain
