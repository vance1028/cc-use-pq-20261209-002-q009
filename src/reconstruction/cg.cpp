#include "reconstruction/cg.hpp"

#include <cmath>

namespace terrain {
namespace {

struct Work {
    std::vector<double> values;
    std::vector<double> residual;
    std::vector<double> direction;
    std::vector<double> applied;

    explicit Work(Index size) : values(size), residual(size), direction(size), applied(size) {}
};

double update_residual(const System& system, Work& work, Index begin, Index end) {
    long double squares = 0;
    for (Index i = begin; i < end; ++i) {
        work.residual[i] = system.rows[i].rhs - apply(system.rows[i], i, work.values);
        squares += static_cast<long double>(work.residual[i]) * work.residual[i];
    }
    return std::sqrt(squares);
}

long double preconditioned_metric(const System& system, const Work& work, Index begin, Index end) {
    long double metric = 0;
    for (Index i = begin; i < end; ++i) {
        metric += static_cast<long double>(work.residual[i] / system.rows[i].diagonal) * work.residual[i];
    }
    return metric;
}

void set_direction(const System& system, Work& work, Index begin, Index end, double beta) {
    for (Index i = begin; i < end; ++i) {
        work.direction[i] = work.residual[i] / system.rows[i].diagonal + beta * work.direction[i];
    }
}

long double advance_direction(const System& system, Work& work, Index begin, Index end) {
    long double curvature = 0;
    for (Index i = begin; i < end; ++i) {
        work.applied[i] = apply(system.rows[i], i, work.direction);
        curvature += static_cast<long double>(work.direction[i]) * work.applied[i];
    }
    return curvature;
}

double take_step(Work& work, Index begin, Index end, double alpha) {
    long double squares = 0;
    for (Index i = begin; i < end; ++i) {
        work.values[i] += alpha * work.direction[i];
        work.residual[i] -= alpha * work.applied[i];
        squares += static_cast<long double>(work.residual[i]) * work.residual[i];
    }
    return std::sqrt(squares);
}

Index solve_block(const System& system, const Controls& controls, Work& work, Index region) {
    const auto [begin, end] = system.blocks[region];
    if (begin == end) {
        return 0;
    }
    const double initial = update_residual(system, work, begin, end);
    const double target = residual_limit(controls, initial);
    if (initial <= target) {
        return 0;
    }
    auto metric = preconditioned_metric(system, work, begin, end);
    set_direction(system, work, begin, end, 0);
    for (Index iteration = 1; iteration <= controls.iterations; ++iteration) {
        const auto curvature = advance_direction(system, work, begin, end);
        if (!(curvature > 0) || !(metric > 0) || !std::isfinite(curvature) || !std::isfinite(metric)) {
            throw SolveError("loss of positive curvature in region " + std::to_string(region));
        }
        const double norm = take_step(work, begin, end, static_cast<double>(metric / curvature));
        if (!std::isfinite(norm)) {
            throw SolveError("nonfinite iterate in region " + std::to_string(region));
        }
        const bool restart = norm <= target || iteration % 128 == 0;
        if (restart && update_residual(system, work, begin, end) <= target) {
            return iteration;
        }
        const auto next = preconditioned_metric(system, work, begin, end);
        set_direction(system, work, begin, end, restart ? 0 : static_cast<double>(next / metric));
        metric = next;
    }
    throw SolveError("iteration limit reached in region " + std::to_string(region));
}

} // namespace

Result reconstruct(const System& system, const Controls& controls) {
    Work work(system.rows.size());
    Index iterations = 0;
    for (Index region = 0; region < system.blocks.size(); ++region) {
        iterations += solve_block(system, controls, work, region);
    }
    return {expand(system, work.values), iterations};
}

std::vector<double> audit(const System& system, const Controls& controls,
                          const std::vector<double>& grid) {
    const auto compact = compress(system, grid);
    std::vector<double> residuals;
    residuals.reserve(system.blocks.size());
    for (Index region = 0; region < system.blocks.size(); ++region) {
        const auto [begin, end] = system.blocks[region];
        if (begin == end) {
            residuals.push_back(no_estimate);
            continue;
        }
        const double residual = residual_norm(system, compact, begin, end);
        const double limit = residual_limit(controls, rhs_norm(system, begin, end));
        if (!std::isfinite(residual) || residual > limit) {
            throw SolveError("residual exceeds tolerance in region " + std::to_string(region));
        }
        residuals.push_back(residual);
    }
    return residuals;
}

} // namespace terrain
