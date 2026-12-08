#include "support.hpp"

#include "app/workflow.hpp"
#include "delivery/quality.hpp"
#include "intake/load.hpp"
#include "reconstruction/cg.hpp"

namespace {

using namespace test;

struct Scenario {
    Directory directory;
    fs::path source{directory.root / "survey"};
    fs::path snapshot{directory.root / "result"};
    std::ostringstream log;

    Scenario() {
        demo(source);
    }

    void add_right_fit() {
        auto data = get(source / "observations.csv");
        data += "right-fit,3,0,fit,7,1\n";
        put(source / "observations.csv", data);
    }
};

void unresolved_to_accepted() {
    Scenario example;
    const auto& original = example.snapshot;
    const auto& source = example.source;
    plan(source, example.log);
    require(example.log.str().find("coverage=unresolved") != std::string::npos, "plan exposes missing anchor");
    deliver(source, original, example.log);
    verify(source, original, example.log);
    const auto manifest = get(original / "manifest.csv");
    require(manifest.find("status,review\n") != std::string::npos, "cannot release with an unsupported island");
    require(manifest.find("estimated,4\nunresolved,4\nmasked,2\n") != std::string::npos, "coverage totals");
    const auto grid = get(original / "field.csv");
    require(grid.find("2,1,,outside,\n") != std::string::npos, "masked appears outside without value");
    require(grid.find("4,1,1,unresolved,\n") != std::string::npos, "unresolved has no numerical value");
    require(get(original / "checks.csv").find("right-check,4,1,1,7,,\n") != std::string::npos,
            "withheld value reported without prediction");
    const auto revised = example.directory.root / "revised";
    const auto old_inputs = example.directory.root / "prior-input";
    fs::copy(source, old_inputs, fs::copy_options::recursive);
    example.add_right_fit();
    deliver(source, revised, example.log);
    verify(source, revised, example.log);
    verify(old_inputs, original, example.log);
    rejects<DeliveryError>([&] { verify(source, original, example.log); }, "does not belong");
    require(get(original / "manifest.csv") == manifest, "old delivery remains untouched");
    require(get(revised / "manifest.csv").find("status,accepted\n") != std::string::npos,
            "new evidence resolves right and enables release");
    require(get(revised / "checks.csv").find("right-check,4,1,1,7,") != std::string::npos,
            "right check is present in updated package");
    require(example.log.str().find("verified basin status=accepted estimated=8 unresolved=0 masked=2") !=
            std::string::npos, "verify reports delivered status");
}

void gate_is_per_region() {
    Scenario example;
    example.add_right_fit();
    auto observations = get(example.source / "observations.csv");
    replace(observations, "right-check,4,1,check,7,", "right-check,4,1,check,8,");
    observations += "extra-left-check,1,0,check,2,\n";
    put(example.source / "observations.csv", observations);
    deliver(example.source, example.snapshot, example.log);
    const auto regions = get(example.snapshot / "regions.csv");
    require(regions.find(",accepted\n") != std::string::npos, "left island passes");
    require(regions.find(",check_error\n") != std::string::npos, "right island's error is not hidden by left checks");
    auto settings = get(example.source / "survey.csv");
    replace(settings, "min_checks,1", "min_checks,2");
    put(example.source / "survey.csv", settings);
    const auto revised = example.directory.root / "with-minimum";
    deliver(example.source, revised, example.log);
    require(get(revised / "regions.csv").find(",insufficient\n") != std::string::npos,
            "regional holdout minimum applies before error threshold");
}

void quality_numbers_and_sign() {
    auto survey = rectangular(3, 1);
    survey.observations = {{"fit", 0, Role::fit, 2, 1},
                           {"check-a", 1, Role::check, 1.9, 0},
                           {"check-b", 2, Role::check, 2.4, 0}};
    validate(survey);
    const auto topology = partition(survey);
    const auto evidence = allocate_evidence(survey, topology);
    const auto system = assemble(survey, topology, evidence);
    const auto solution = reconstruct(system, survey.config.solve);
    const auto result = evaluate(survey, topology, evidence, solution.grid);
    require(!result.releasable && result.regions[0].status == "check_error",
            "RMS can fail independently of maximum");
    close(result.checks[0].error, 0.1, 1e-10, "positive signed error");
    close(result.checks[1].error, -0.4, 1e-10, "negative signed error");
    close(result.regions[0].rmse, std::sqrt(0.085), 1e-10, "both errors contribute to RMSE");
    close(result.regions[0].maximum, 0.4, 1e-10, "largest absolute error");
    survey.config.gate.max_rmse = 0.4;
    survey.config.gate.max_error = 0.35;
    const auto reevaluated = evaluate(survey, topology, evidence, solution.grid);
    require(!reevaluated.releasable, "maximum can fail independently of RMS");
}

void comparison_only_pairs_estimates() {
    Scenario example;
    deliver(example.source, example.snapshot, example.log);
    const auto revised_source = example.directory.root / "new-input";
    fs::copy(example.source, revised_source, fs::copy_options::recursive);
    const auto revised = example.directory.root / "new-snapshot";
    auto fit = get(revised_source / "observations.csv");
    replace(fit, "left-fit,0,1,fit,2,1", "left-fit,0,1,fit,4,1");
    put(revised_source / "observations.csv", fit + "right-fit,3,0,fit,7,1\n");
    deliver(revised_source, revised, example.log);
    std::ostringstream comparison;
    compare(example.source, example.snapshot, revised_source, revised, comparison);
    auto report = comparison.str();
    require(report.find("unresolved -> estimated 4") != std::string::npos, "new coverage is attributed");
    require(report.find("estimated -> estimated 4") != std::string::npos, "old supported estimates are paired");
    require(report.find("paired_estimates=4") != std::string::npos, "newly supported cells do not count as deltas");

    auto geometry = get(revised_source / "terrain.csv");
    replace(geometry, "2,0,masked,,", "2,0,active,1,1");
    put(revised_source / "terrain.csv", geometry);
    const auto joined = example.directory.root / "joined";
    deliver(revised_source, joined, example.log);
    std::ostringstream reports;
    compare(example.source, example.snapshot, revised_source, joined, reports);
    compare(revised_source, joined, example.source, example.snapshot, reports);
    require(reports.str().find("split_regions=0 merged_regions=1") != std::string::npos, "new bridge merges two regions");
    require(reports.str().find("split_regions=1 merged_regions=0") != std::string::npos, "closing bridge splits one region");
    auto config_text = get(revised_source / "survey.csv");
    replace(config_text, "hx,2", "hx,3");
    put(revised_source / "survey.csv", config_text);
    const auto shifted = example.directory.root / "shifted";
    deliver(revised_source, shifted, example.log);
    rejects<DeliveryError>([&] { compare(example.source, example.snapshot, revised_source, shifted, reports); },
                           "grid registration");
}

void detects_damage_even_with_valid_directory() {
    Scenario example;
    example.add_right_fit();
    deliver(example.source, example.snapshot, example.log);
    const auto checks = example.snapshot / "checks.csv";
    const auto clean_checks = get(checks);
    put(checks, clean_checks + "incomplete");
    rejects<DeliveryError>([&] { verify(example.source, example.snapshot, example.log); }, "checks.csv");
    put(checks, clean_checks);
    const auto manifest = example.snapshot / "manifest.csv";
    const auto clean_manifest = get(manifest);
    auto adjusted = clean_manifest;
    replace(adjusted, "status,accepted", "status,review");
    put(manifest, adjusted);
    rejects<DeliveryError>([&] { verify(example.source, example.snapshot, example.log); }, "manifest.csv");
    put(manifest, clean_manifest);
    const auto field = example.snapshot / "field.csv";
    const auto clean_field = get(field);
    auto corrupt = clean_field;
    const auto prefix = std::string("0,0,0,estimated,");
    const auto offset = corrupt.find(prefix) + prefix.size();
    const auto end = corrupt.find('\n', offset);
    corrupt.replace(offset, end - offset, "50");
    put(field, corrupt);
    rejects<SolveError>([&] { verify(example.source, example.snapshot, example.log); }, "residual");
    put(field, clean_field);
    put(example.snapshot / "private.txt", "unexpected artifact");
    rejects<DeliveryError>([&] { verify(example.source, example.snapshot, example.log); }, "unexpected snapshot member");
    fs::remove(example.snapshot / "private.txt");
    verify(example.source, example.snapshot, example.log);
}

void protects_snapshots_on_failure() {
    Scenario example;
    const auto pending = example.directory.root / "result.pending";
    fs::create_directory(pending);
    put(pending / "owner", "previous process");
    rejects<DeliveryError>([&] { deliver(example.source, example.snapshot, example.log); }, "staging already exists");
    require(get(pending / "owner") == "previous process", "attempt may not claim someone else's staging");
    fs::remove(pending / "owner");
    fs::remove(pending);
    auto config_text = get(example.source / "survey.csv");
    auto limited = config_text;
    replace(limited, "iterations,500", "iterations,1");
    put(example.source / "survey.csv", limited);
    rejects<SolveError>([&] { deliver(example.source, example.snapshot, example.log); }, "iteration limit");
    require(!fs::exists(example.snapshot) && !fs::exists(pending), "no stage or result created after solver failure");
    put(example.source / "survey.csv", config_text);
    deliver(example.source, example.snapshot, example.log);
    const auto saved = get(example.snapshot / "field.csv");
    rejects<DeliveryError>([&] { deliver(example.source, example.snapshot, example.log); }, "already exists");
    require(get(example.snapshot / "field.csv") == saved && !fs::exists(pending), "retry does not overwrite evidence");
}

} // namespace

int main() {
    return run([] {
        unresolved_to_accepted();
        gate_is_per_region();
        quality_numbers_and_sign();
        comparison_only_pairs_estimates();
        detects_damage_even_with_valid_directory();
        protects_snapshots_on_failure();
    });
}
