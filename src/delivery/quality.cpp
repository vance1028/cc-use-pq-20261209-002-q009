#include "delivery/quality.hpp"

#include <algorithm>
#include <cmath>

namespace terrain {
namespace {

struct Errors {
    long double squares{};
    double largest{};

    void record(double error) {
        squares += static_cast<long double>(error) * error;
        largest = std::max(largest, std::abs(error));
    }
};

const char* verdict(const RegionalQuality& region, const RegionSupport& support, const Gate& gate) {
    if (!support.anchored) {
        return "unanchored";
    }
    if (region.measured < gate.min_checks) {
        return "insufficient";
    }
    if (region.measured && (region.rmse > gate.max_rmse || region.maximum > gate.max_error)) {
        return "check_error";
    }
    return "accepted";
}

} // namespace

Coverage coverage_at(Index cell, const Topology& topology, const Evidence& evidence) {
    const auto region = topology.owner[cell];
    if (region == missing) {
        return Coverage::outside;
    }
    return evidence.support[region].anchored ? Coverage::estimated : Coverage::unresolved;
}

Assessment evaluate(const Survey& survey, const Topology& topology, const Evidence& evidence,
                    const std::vector<double>& grid) {
    if (grid.size() != topology.owner.size()) {
        throw DeliveryError("assessment grid has the wrong size");
    }
    Assessment result;
    result.regions.resize(topology.regions.size());
    std::vector<Errors> errors(result.regions.size());
    for (Index cell = 0; cell < grid.size(); ++cell) {
        switch (coverage_at(cell, topology, evidence)) {
        case Coverage::outside:
            ++result.masked;
            break;
        case Coverage::unresolved:
            ++result.unresolved;
            break;
        case Coverage::estimated:
            if (!std::isfinite(grid[cell])) {
                throw DeliveryError("cannot evaluate a missing estimate");
            }
            ++result.estimated;
            break;
        }
    }
    for (Index index : evidence.checks) {
        const auto& observation = survey.observations[index];
        const auto owner = topology.owner[observation.cell];
        auto& stats = result.regions[owner];
        CheckResult check{index};
        if (evidence.support[owner].anchored) {
            check.predicted = grid[observation.cell];
            check.error = check.predicted - observation.value;
            errors[owner].record(check.error);
            ++stats.measured;
        } else {
            ++stats.missing_checks;
        }
        result.checks.push_back(check);
    }
    result.releasable = true;
    for (Index region = 0; region < result.regions.size(); ++region) {
        auto& stats = result.regions[region];
        if (stats.measured) {
            stats.rmse = std::sqrt(errors[region].squares / stats.measured);
            stats.maximum = errors[region].largest;
        }
        stats.status = verdict(stats, evidence.support[region], survey.config.gate);
        if (stats.status != "accepted") {
            result.releasable = false;
        }
    }
    return result;
}

} // namespace terrain
