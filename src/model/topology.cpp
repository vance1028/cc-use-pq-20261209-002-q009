#include "model/topology.hpp"

#include <cmath>
#include <set>
#include <unordered_set>

namespace terrain {
namespace {

bool in_range(double value, double low, double high) {
    return std::isfinite(value) && value >= low && value <= high;
}

void validate_configuration(const Configuration& config) {
    if (config.name.empty()) {
        throw InputError("missing survey name");
    }
    if (!in_range(config.shape.hx, 1e-3, 1e5) || !in_range(config.shape.hy, 1e-3, 1e5)) {
        throw InputError("grid spacing out of range");
    }
    if (!config.solve.iterations || config.solve.iterations > 100000 ||
        !in_range(config.solve.relative, 1e-14, 0.01) ||
        !in_range(config.solve.absolute, 1e-14, 0.01)) {
        throw InputError("invalid solver controls");
    }
    if (config.gate.min_checks > max_observations ||
        !in_range(config.gate.max_rmse, 0, 1e8) || !in_range(config.gate.max_error, 0, 1e8)) {
        throw InputError("invalid release gate");
    }
}

void validate_cells(const Survey& survey) {
    if (survey.cells.size() != survey.config.shape.area()) {
        throw InputError("terrain cell count differs from grid size");
    }
    bool occupied = false;
    for (const auto& cell : survey.cells) {
        if (cell.active) {
            occupied = true;
            if (!in_range(cell.east_west, 1e-6, 1e6) || !in_range(cell.north_south, 1e-6, 1e6)) {
                throw InputError("conductivity must be positive and within the supported range");
            }
        }
    }
    if (!occupied) {
        throw InputError("terrain must contain at least one active cell");
    }
}

void validate_sides(const Survey& survey) {
    const auto& shape = survey.config.shape;
    std::set<std::pair<Index, Face>> assigned;
    for (const auto& side : survey.sides) {
        if (face_index(side.face) >= faces.size() || side.cell >= survey.cells.size() ||
            !survey.cells[side.cell].active || shape.adjacent(side.cell, side.face) != missing ||
            !in_range(side.value, -1e6, 1e6)) {
            throw InputError("invalid exterior boundary assignment");
        }
        if (side.kind != BoundaryKind::fixed && side.kind != BoundaryKind::flux) {
            throw InputError("invalid boundary kind");
        }
        if (!assigned.emplace(side.cell, side.face).second) {
            throw InputError("same face assigned twice");
        }
    }
}

void validate_observations(const Survey& survey) {
    std::unordered_set<std::string> used;
    std::vector<std::optional<Role>> roles(survey.cells.size());
    if (survey.observations.size() > max_observations) {
        throw InputError("observation limit exceeded");
    }
    for (const auto& observation : survey.observations) {
        if (observation.cell >= survey.cells.size() || !survey.cells[observation.cell].active ||
            !in_range(observation.value, -1e6, 1e6) || observation.id.empty()) {
            throw InputError("invalid observation " + observation.id);
        }
        if (!used.emplace(observation.id).second) {
            throw InputError("duplicate observation " + observation.id);
        }
        const auto fit = observation.role == Role::fit && in_range(observation.weight, 1e-6, 1e6);
        const auto check = observation.role == Role::check && observation.weight == 0;
        if (!fit && !check) {
            throw InputError("invalid observation role or weight for " + observation.id);
        }
        auto& current = roles[observation.cell];
        if (current && *current != observation.role) {
            throw InputError("fit and check observations share a grid cell at " + observation.id);
        }
        current = observation.role;
    }
}

} // namespace

Index Shape::area() const {
    if (!width || !height || height > max_cells || width > max_cells / height) {
        throw InputError("grid dimensions exceed cell limit");
    }
    return width * height;
}

Index Shape::at(Index x, Index y) const {
    if (x >= width || y >= height) {
        throw InputError("coordinates lie outside grid");
    }
    return y * width + x;
}

std::pair<Index, Index> Shape::xy(Index cell) const {
    return {cell % width, cell / width};
}

Index Shape::adjacent(Index cell, Face face) const {
    const auto [x, y] = xy(cell);
    switch (face) {
    case Face::west:
        return x ? cell - 1 : missing;
    case Face::east:
        return x + 1 < width ? cell + 1 : missing;
    case Face::south:
        return y ? cell - width : missing;
    case Face::north:
        return y + 1 < height ? cell + width : missing;
    }
    return missing;
}

double Shape::step(Face face) const {
    return face == Face::west || face == Face::east ? hx : hy;
}

double Cell::diffusion(Face face) const {
    return face == Face::west || face == Face::east ? east_west : north_south;
}

const char* name_of(Face face) {
    switch (face) {
    case Face::west: return "west";
    case Face::east: return "east";
    case Face::south: return "south";
    case Face::north: return "north";
    }
    throw InputError("unknown face");
}

const char* name_of(Coverage coverage) {
    switch (coverage) {
    case Coverage::outside: return "outside";
    case Coverage::unresolved: return "unresolved";
    case Coverage::estimated: return "estimated";
    }
    throw DeliveryError("unknown coverage");
}

const char* name_of(Role role) {
    return role == Role::fit ? "fit" : "check";
}

void validate(const Survey& survey) {
    validate_configuration(survey.config);
    validate_cells(survey);
    validate_sides(survey);
    validate_observations(survey);
}

Topology partition(const Survey& survey) {
    const auto& shape = survey.config.shape;
    Topology topology;
    topology.owner.assign(survey.cells.size(), missing);
    topology.order.reserve(survey.cells.size());
    for (Index cell = 0; cell < survey.cells.size(); ++cell) {
        if (!survey.cells[cell].active || topology.owner[cell] != missing) {
            continue;
        }
        const auto region = topology.regions.size();
        const auto first_position = topology.order.size();
        topology.owner[cell] = region;
        topology.order.push_back(cell);
        for (Index position = first_position; position < topology.order.size(); ++position) {
            for (auto face : faces) {
                const auto next = shape.adjacent(topology.order[position], face);
                if (next != missing && survey.cells[next].active && topology.owner[next] == missing) {
                    topology.owner[next] = region;
                    topology.order.push_back(next);
                }
            }
        }
        topology.regions.push_back({first_position, topology.order.size(), cell, 0, 0});
    }
    for (const auto& side : survey.sides) {
        auto& region = topology.regions[topology.owner[side.cell]];
        if (side.kind == BoundaryKind::fixed) {
            ++region.fixed_faces;
        } else {
            const auto face_length = shape.hx * shape.hy / shape.step(side.face);
            region.exterior_flux += side.value * face_length;
        }
    }
    return topology;
}

} // namespace terrain
