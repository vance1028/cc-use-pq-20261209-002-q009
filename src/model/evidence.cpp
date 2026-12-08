#include "model/evidence.hpp"

namespace terrain {

Evidence allocate_evidence(const Survey& survey, const Topology& topology) {
    Evidence evidence;
    evidence.fit.resize(survey.cells.size());
    evidence.support.resize(topology.regions.size());
    for (Index position = 0; position < survey.observations.size(); ++position) {
        const auto& observation = survey.observations[position];
        auto& region = evidence.support[topology.owner[observation.cell]];
        if (observation.role == Role::check) {
            evidence.checks.push_back(position);
            ++region.check_count;
        } else {
            auto& cell = evidence.fit[observation.cell];
            cell.weight += observation.weight;
            cell.weighted_value += observation.value * observation.weight;
            ++cell.count;
            ++region.fit_count;
        }
    }
    for (Index region = 0; region < topology.regions.size(); ++region) {
        auto& support = evidence.support[region];
        support.anchored = support.fit_count != 0 || topology.regions[region].fixed_faces != 0;
    }
    return evidence;
}

} // namespace terrain
