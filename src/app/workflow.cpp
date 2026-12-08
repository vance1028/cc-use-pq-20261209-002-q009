#include "app/workflow.hpp"

#include "delivery/comparison.hpp"
#include "delivery/snapshot.hpp"
#include "intake/load.hpp"
#include "reconstruction/cg.hpp"

#include <ostream>

namespace terrain {
namespace {

struct PreparedSurvey {
    Survey survey;
    Topology topology;
    Evidence evidence;

    explicit PreparedSurvey(const fs::path& source)
        : survey(intake::load(source)), topology(partition(survey)),
          evidence(allocate_evidence(survey, topology)) {}
};

struct AuditedMap {
    PreparedSurvey prepared;
    std::vector<double> grid;
    Assessment assessment;

    AuditedMap(const fs::path& source, const fs::path& snapshot)
        : prepared(source),
          grid(read_snapshot_grid(snapshot, prepared.survey, prepared.topology, prepared.evidence)) {
        const auto system = assemble(prepared.survey, prepared.topology, prepared.evidence);
        const auto residuals = audit(system, prepared.survey.config.solve, grid);
        assessment = evaluate(prepared.survey, prepared.topology, prepared.evidence, grid);
        verify_snapshot(snapshot, {prepared.survey, prepared.topology, prepared.evidence, grid,
                                   residuals, assessment});
    }

    RecordedMap data() const {
        return {prepared.survey.config, prepared.topology, prepared.evidence, grid, assessment};
    }
};

void describe_outcome(std::ostream& out, const char* verb, const PreparedSurvey& prepared,
                      const Assessment& assessment) {
    out << verb << ' ' << prepared.survey.config.name
        << " status=" << (assessment.releasable ? "accepted" : "review")
        << " estimated=" << assessment.estimated
        << " unresolved=" << assessment.unresolved
        << " masked=" << assessment.masked << '\n';
}

} // namespace

void plan(const fs::path& source, std::ostream& output) {
    const PreparedSurvey prepared(source);
    output << "survey " << prepared.survey.config.name << " input=" << prepared.survey.fingerprint << '\n';
    for (Index region = 0; region < prepared.topology.regions.size(); ++region) {
        const auto& geometry = prepared.topology.regions[region];
        const auto& support = prepared.evidence.support[region];
        const auto [x, y] = prepared.survey.config.shape.xy(geometry.first);
        output << "region=" << region << " origin=" << x << ',' << y
               << " cells=" << geometry.end - geometry.begin
               << " fixed=" << geometry.fixed_faces << " fit=" << support.fit_count
               << " check=" << support.check_count << " exterior_flux=" << geometry.exterior_flux
               << " coverage=" << (support.anchored ? "solvable" : "unresolved") << '\n';
    }
}

void deliver(const fs::path& source, const fs::path& destination, std::ostream& output) {
    const PreparedSurvey prepared(source);
    const auto system = assemble(prepared.survey, prepared.topology, prepared.evidence);
    const auto solution = reconstruct(system, prepared.survey.config.solve);
    const auto residuals = audit(system, prepared.survey.config.solve, solution.grid);
    const auto assessment = evaluate(prepared.survey, prepared.topology, prepared.evidence, solution.grid);
    publish_snapshot(destination, {prepared.survey, prepared.topology, prepared.evidence,
                                   solution.grid, residuals, assessment});
    describe_outcome(output, "stored", prepared, assessment);
    output << "iterations=" << solution.iterations << '\n';
}

void verify(const fs::path& source, const fs::path& destination, std::ostream& output) {
    const AuditedMap map(source, destination);
    describe_outcome(output, "verified", map.prepared, map.assessment);
}

void compare(const fs::path& old_source, const fs::path& old_snapshot,
             const fs::path& new_source, const fs::path& new_snapshot, std::ostream& output) {
    const AuditedMap previous(old_source, old_snapshot);
    const AuditedMap current(new_source, new_snapshot);
    describe(compare_maps(previous.data(), current.data()), previous.prepared.survey.config.shape, output);
}

} // namespace terrain
