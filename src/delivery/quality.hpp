#pragma once

#include "model/evidence.hpp"

namespace terrain {

struct CheckResult {
    Index observation{};
    double predicted{no_estimate};
    double error{no_estimate};
};

struct RegionalQuality {
    Index measured{};
    Index missing_checks{};
    double rmse{no_estimate};
    double maximum{no_estimate};
    std::string status;
};

struct Assessment {
    std::vector<CheckResult> checks;
    std::vector<RegionalQuality> regions;
    Index masked{};
    Index unresolved{};
    Index estimated{};
    bool releasable{};
};

Coverage coverage_at(Index cell, const Topology& topology, const Evidence& evidence);
Assessment evaluate(const Survey& survey, const Topology& topology, const Evidence& evidence,
                    const std::vector<double>& grid);

} // namespace terrain
