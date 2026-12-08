#include "support.hpp"

#include "reconstruction/cg.hpp"

#include <algorithm>
#include <iomanip>

namespace {

using namespace test;

System make_system(const Survey& survey, const std::vector<double>& forcing = {}) {
    validate(survey);
    const auto topology = partition(survey);
    const auto evidence = allocate_evidence(survey, topology);
    return assemble(survey, topology, evidence, forcing);
}

std::vector<double> solve(const Survey& survey, const std::vector<double>& forcing = {}) {
    const auto system = make_system(survey, forcing);
    auto result = reconstruct(system, survey.config.solve);
    audit(system, survey.config.solve, result.grid);
    return std::move(result.grid);
}

void isolated_weighted_mean() {
    auto survey = rectangular(1, 1);
    survey.observations = {{"a", 0, Role::fit, -3, 2}, {"b", 0, Role::fit, 9, 6}};
    const auto result = solve(survey);
    close(result[0], 6, 1e-12, "single isolated fit is precision-weighted");
    survey.sides.push_back({0, Face::west, BoundaryKind::fixed, 1});
    survey.sides.push_back({0, Face::north, BoundaryKind::flux, 2});
    close(solve(survey)[0], 5.2, 1e-12, "both exterior faces contribute with different units");
}

void mixed_boundary_linear_profile() {
    const auto width = 13u;
    const auto height = 6u;
    const double hx = 0.25;
    const double hy = 1.75;
    auto survey = rectangular(width, height, hx, hy);
    const auto& shape = survey.config.shape;
    const double slope = -0.75;
    const double initial = 5;
    for (auto& material : survey.cells) {
        material.east_west = 3;
        material.north_south = 0.3;
    }
    for (Index y = 0; y < height; ++y) {
        survey.sides.push_back({shape.at(0, y), Face::west, BoundaryKind::fixed, initial});
        survey.sides.push_back({shape.at(width - 1, y), Face::east, BoundaryKind::flux, 3 * slope});
    }
    const auto grid = solve(survey);
    for (Index cell = 0; cell < grid.size(); ++cell) {
        const auto [x, y] = shape.xy(cell);
        close(grid[cell], initial + (x + 0.5) * hx * slope, 3e-9,
              "mixed-boundary solution at " + std::to_string(x) + "," + std::to_string(y));
    }
}

void two_material_constant_flux() {
    auto survey = rectangular(20, 1, 0.2, 1.2);
    const auto& shape = survey.config.shape;
    const double left = 0.5;
    const double right = 9;
    const double interface_x = 2;
    const double flux = 3;
    const double fixed = -1;
    for (Index x = 0; x < shape.width; ++x) {
        survey.cells[x].east_west = (x + 0.5) * shape.hx < interface_x ? left : right;
    }
    survey.sides.push_back({0, Face::west, BoundaryKind::fixed, fixed});
    survey.sides.push_back({shape.width - 1, Face::east, BoundaryKind::flux, flux});
    const auto values = solve(survey);
    for (Index cell = 0; cell < values.size(); ++cell) {
        const double x = (cell + 0.5) * shape.hx;
        const double travel = std::min(interface_x, x) / left + std::max(0.0, x - interface_x) / right;
        close(values[cell], fixed + flux * travel, 2e-8, "geologic interface must conserve flux");
    }
}

void disconnected_evidence() {
    auto survey = rectangular(5, 2);
    const auto& shape = survey.config.shape;
    survey.cells[shape.at(2, 0)].active = false;
    survey.cells[shape.at(2, 1)].active = false;
    survey.sides.push_back({shape.at(4, 0), Face::east, BoundaryKind::flux, 7});
    survey.observations = {{"fit", shape.at(0, 0), Role::fit, 4, 1},
                           {"holdout", shape.at(3, 0), Role::check, -11, 0}};
    const auto topology = partition(survey);
    close(topology.regions[1].exterior_flux, 7, 0, "flux retained for review");
    const auto unsupported = solve(survey);
    require(std::isnan(unsupported[shape.at(2, 0)]), "masked is blank");
    require(std::isnan(unsupported[shape.at(3, 0)]), "holdout and flux cannot fix an absolute level");
    close(unsupported[shape.at(1, 1)], 4, 1e-9, "known component does not depend on neighboring check");
    survey.sides.clear();
    survey.observations.push_back({"right", shape.at(4, 0), Role::fit, -11, 1});
    const auto supported = solve(survey);
    close(supported[shape.at(3, 0)], -11, 1e-9, "adding a fit solves separate island");
    close(supported[shape.at(1, 1)], unsupported[shape.at(1, 1)], 1e-12, "new island cannot leak across wall");
}

double manufactured_error(Index n) {
    const double pi = std::acos(-1.0);
    auto survey = rectangular(n, n / 2, 1.0 / n, 2.0 / (n / 2));
    const auto& shape = survey.config.shape;
    std::vector<double> exact(shape.area());
    std::vector<double> forcing(shape.area());
    const double kx = 3;
    const double ky = 5;
    for (Index cell = 0; cell < shape.area(); ++cell) {
        const auto [x, y] = shape.xy(cell);
        const double px = (x + 0.5) * shape.hx;
        const double py = (y + 0.5) * shape.hy;
        exact[cell] = std::sin(pi * px) * std::sin(pi * py / 2);
        forcing[cell] = pi * pi * (kx + ky / 4) * exact[cell];
        survey.cells[cell] = {true, kx, ky};
        for (auto face : faces) {
            if (shape.adjacent(cell, face) == missing) {
                survey.sides.push_back({cell, face, BoundaryKind::fixed, 0});
            }
        }
    }
    const auto values = solve(survey, forcing);
    double squares = 0;
    for (Index cell = 0; cell < forcing.size(); ++cell) {
        const double error = values[cell] - exact[cell];
        squares += error * error;
    }
    return std::sqrt(squares / values.size());
}

void convergence() {
    const auto coarse = manufactured_error(16);
    const auto middle = manufactured_error(32);
    const auto fine = manufactured_error(64);
    std::cout << std::setprecision(8) << "manufactured RMS " << coarse << ' ' << middle << ' ' << fine << '\n';
    require(fine < 2e-4, "fine grid accuracy");
    require(coarse / middle > 3.8 && middle / fine > 3.8, "second order convergence");
    require(coarse / middle < 4.2 && middle / fine < 4.2, "second order independent reference");
}

void block_limit_and_audit() {
    auto survey = rectangular(6, 1);
    survey.cells[2].active = false;
    survey.observations = {{"large", 0, Role::fit, 1e6, 1}, {"small", 5, Role::fit, 1e-4, 1}};
    auto system = make_system(survey);
    const auto result = reconstruct(system, survey.config.solve);
    auto bad = result.grid;
    bad[4] += 1e-7;
    rejects<SolveError>([&] { audit(system, survey.config.solve, bad); }, "region 1");
    bad = result.grid;
    bad[2] = 0;
    rejects<SolveError>([&] { audit(system, survey.config.solve, bad); }, "outside");
    bad = result.grid;
    bad[5] = no_estimate;
    rejects<SolveError>([&] { audit(system, survey.config.solve, bad); }, "finite result");
    survey.config.solve.iterations = 1;
    rejects<SolveError>([&] { reconstruct(system, survey.config.solve); }, "iteration limit");
    require(audit(system, {20000, 1e-11, 1e-11}, result.grid).size() == 2, "failed attempt doesn't mutate system");
    survey.observations.clear();
    const auto empty = solve(survey);
    require(std::all_of(empty.begin(), empty.end(), [](double value) { return std::isnan(value); }),
            "entirely unanchored map remains blank");
}

void operational() {
    auto survey = rectangular(384, 256, 6, 9);
    const auto& shape = survey.config.shape;
    for (Index cell = 0; cell < shape.area(); ++cell) {
        const auto [x, y] = shape.xy(cell);
        if (x == 191) {
            survey.cells[cell].active = false;
        } else if (x % 8 == 2 && y % 8 == 0) {
            survey.observations.push_back({"fit-" + std::to_string(cell), cell, Role::fit,
                                           x < 191 ? -5.0 : 8.0, 0.5});
        }
    }
    const auto grid = solve(survey);
    for (Index cell = 0; cell < grid.size(); ++cell) {
        const auto [x, y] = shape.xy(cell);
        if (x == 191) {
            require(std::isnan(grid[cell]), "operational mask");
        } else {
            close(grid[cell], x < 191 ? -5.0 : 8.0, 1e-6,
                  "far-field interpolation across observation gaps on row " + std::to_string(y));
        }
    }
    std::cout << "operational cells " << grid.size() << " fit observations " << survey.observations.size() << '\n';
}

} // namespace

int main(int argc, char** argv) {
    return run([&] {
        if (argc == 2 && std::string_view(argv[1]) == "operational") {
            operational();
        } else {
            isolated_weighted_mean();
            mixed_boundary_linear_profile();
            two_material_constant_flux();
            disconnected_evidence();
            convergence();
            block_limit_and_audit();
        }
    });
}
