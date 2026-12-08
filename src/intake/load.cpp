#include "intake/load.hpp"

#include "intake/csv.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace terrain::intake {
namespace {

Configuration load_config(const fs::path& directory, Fingerprint& hash) {
    Table table(directory / "survey.csv", {"key", "value"}, &hash);
    std::map<std::string, std::string> fields;
    while (table.next()) {
        auto key = label(table.get(0), table.where());
        if (!fields.emplace(key, std::string(table.get(1))).second) {
            table.fail("repeated setting " + key);
        }
        if (fields.size() > 12) {
            table.fail("unexpected settings");
        }
    }
    auto take = [&](const std::string& key) {
        auto position = fields.find(key);
        if (position == fields.end()) {
            throw InputError("survey.csv: missing " + key);
        }
        auto value = std::move(position->second);
        fields.erase(position);
        return value;
    };
    auto get_index = [&](const std::string& key, Index max) {
        return integer(take(key), max, "survey.csv " + key);
    };
    auto get_real = [&](const std::string& key, double min, double max) {
        return real(take(key), min, max, "survey.csv " + key);
    };
    if (take("format") != "1") {
        throw InputError("survey.csv: unsupported format version");
    }
    Configuration config;
    config.name = label(take("name"), "survey.csv name");
    config.shape.width = get_index("width", max_cells);
    config.shape.height = get_index("height", max_cells);
    config.shape.hx = get_real("hx", 1e-3, 1e5);
    config.shape.hy = get_real("hy", 1e-3, 1e5);
    config.solve.iterations = get_index("iterations", 100000);
    config.solve.relative = get_real("relative", 1e-14, 0.01);
    config.solve.absolute = get_real("absolute", 1e-14, 0.01);
    config.gate.min_checks = get_index("min_checks", max_observations);
    config.gate.max_rmse = get_real("max_rmse", 0, 1e8);
    config.gate.max_error = get_real("max_error", 0, 1e8);
    if (!fields.empty()) {
        throw InputError("survey.csv: unrecognized setting " + fields.begin()->first);
    }
    config.shape.area();
    return config;
}

Index locate(const Table& table, const Shape& shape, Index x_column) {
    const auto x = integer(table.get(x_column), shape.width - 1, table.where());
    const auto y = integer(table.get(x_column + 1), shape.height - 1, table.where());
    return shape.at(x, y);
}

std::vector<Cell> load_cells(const fs::path& directory, const Shape& shape, Fingerprint& hash) {
    Table table(directory / "terrain.csv", {"x", "y", "surface", "kx", "ky"}, &hash);
    std::vector<Cell> cells(shape.area());
    std::vector<bool> seen(cells.size(), false);
    while (table.next()) {
        const auto cell = locate(table, shape, 0);
        if (seen[cell]) {
            table.fail("repeated terrain cell");
        }
        seen[cell] = true;
        const auto surface = table.get(2);
        if (surface == "masked") {
            if (!table.get(3).empty() || !table.get(4).empty()) {
                table.fail("masked cell must have empty conductivity");
            }
            cells[cell] = {false, 0, 0};
        } else if (surface == "active") {
            cells[cell] = {true, real(table.get(3), 1e-6, 1e6, table.where()),
                           real(table.get(4), 1e-6, 1e6, table.where())};
        } else {
            table.fail("expected active or masked surface");
        }
    }
    if (std::find(seen.begin(), seen.end(), false) != seen.end()) {
        throw InputError("terrain.csv: every grid cell must be declared");
    }
    return cells;
}

Face parse_face(const Table& table) {
    for (Face face : faces) {
        if (table.get(2) == name_of(face)) {
            return face;
        }
    }
    table.fail("unrecognized boundary face");
}

std::vector<Side> load_sides(const fs::path& directory, const Shape& shape,
                             const std::vector<Cell>& cells, Fingerprint& hash) {
    Table table(directory / "boundaries.csv", {"x", "y", "face", "kind", "value"}, &hash);
    std::vector<Side> sides;
    std::set<std::pair<Index, Face>> seen;
    while (table.next()) {
        const auto cell = locate(table, shape, 0);
        const auto face = parse_face(table);
        if (!cells[cell].active || shape.adjacent(cell, face) != missing) {
            table.fail("boundary assignment must use an active exterior face");
        }
        if (!seen.emplace(cell, face).second) {
            table.fail("repeated boundary face");
        }
        BoundaryKind kind;
        if (table.get(3) == "fixed") {
            kind = BoundaryKind::fixed;
        } else if (table.get(3) == "flux") {
            kind = BoundaryKind::flux;
        } else {
            table.fail("expected fixed or flux boundary");
        }
        sides.push_back({cell, face, kind, real(table.get(4), -1e6, 1e6, table.where())});
    }
    return sides;
}

std::vector<Observation> load_observations(const fs::path& directory, const Shape& shape,
                                           const std::vector<Cell>& cells, Fingerprint& hash) {
    Table table(directory / "observations.csv", {"id", "x", "y", "role", "value", "weight"}, &hash);
    std::vector<Observation> observations;
    std::set<std::string> identifiers;
    while (table.next()) {
        if (observations.size() == max_observations) {
            table.fail("observation limit exceeded");
        }
        auto id = label(table.get(0), table.where());
        if (!identifiers.emplace(id).second) {
            table.fail("repeated observation identifier");
        }
        const auto cell = locate(table, shape, 1);
        if (!cells[cell].active) {
            table.fail("observation uses a masked cell");
        }
        const double value = real(table.get(4), -1e6, 1e6, table.where());
        if (table.get(3) == "fit") {
            observations.push_back({std::move(id), cell, Role::fit, value,
                                    real(table.get(5), 1e-6, 1e6, table.where())});
        } else if (table.get(3) == "check" && table.get(5).empty()) {
            observations.push_back({std::move(id), cell, Role::check, value, 0});
        } else {
            table.fail("expected a fit observation or an unweighted check");
        }
    }
    std::sort(observations.begin(), observations.end(), [](const auto& left, const auto& right) {
        return left.id < right.id;
    });
    return observations;
}

} // namespace

Survey load(const fs::path& directory) {
    Fingerprint hash;
    auto config = load_config(directory, hash);
    auto cells = load_cells(directory, config.shape, hash);
    auto sides = load_sides(directory, config.shape, cells, hash);
    auto observations = load_observations(directory, config.shape, cells, hash);
    Survey survey{std::move(config), std::move(cells), std::move(sides), std::move(observations),
                  hash.hex()};
    validate(survey);
    return survey;
}

} // namespace terrain::intake
