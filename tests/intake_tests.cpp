#include "support.hpp"

#include "intake/load.hpp"
#include "model/evidence.hpp"

#include <algorithm>
#include <limits>

namespace {

using namespace test;

constexpr auto terrain_file = "terrain.csv";
constexpr auto sides_file = "boundaries.csv";
constexpr auto fit_file = "observations.csv";
constexpr auto config_file = "survey.csv";

template<class Change>
void malformed(const char* file, Change change, std::string_view expected) {
    Directory temp;
    demo(temp.root);
    auto contents = get(temp.root / file);
    change(contents);
    put(temp.root / file, contents);
    rejects<InputError>([&] { intake::load(temp.root); }, expected);
}

void geometric_contract() {
    auto survey = rectangular(4, 3, 2, 3);
    const auto& shape = survey.config.shape;
    require(shape.area() == 12 && shape.xy(7) == std::pair<Index, Index>{3, 1}, "row major addressing");
    require(shape.adjacent(3, Face::east) == missing, "east must not wrap into next row");
    require(shape.adjacent(4, Face::west) == missing, "west must not wrap into prior row");
    require(shape.adjacent(7, Face::south) == 3, "south step points to previous row");
    require(shape.adjacent(7, Face::north) == 11, "north step points to next row");
    close(shape.step(Face::west), 2, 0, "width normal spacing");
    close(shape.step(Face::south), 3, 0, "height normal spacing");
    rejects<InputError>([&] { shape.at(4, 0); }, "coordinates");
    rejects<InputError>([] { Shape{0, 11, 1, 1}.area(); }, "dimensions");
    rejects<InputError>([] { Shape{std::numeric_limits<Index>::max(), 2, 1, 1}.area(); }, "dimensions");
}

void parses_roles_and_geometry() {
    Directory temp;
    demo(temp.root);
    const auto survey = intake::load(temp.root);
    const auto topology = partition(survey);
    const auto evidence = allocate_evidence(survey, topology);
    const auto& shape = survey.config.shape;
    require(survey.config.name == "basin" && shape.width == 5, "name and dimensions");
    require(survey.sides.size() == 1 && survey.sides[0].face == Face::west, "fixed boundary parsed");
    require(topology.owner[shape.at(2, 1)] == missing, "masked cell has no owner");
    require(topology.regions.size() == 2, "separate basins");
    require(topology.regions[0].first == 0 && topology.regions[1].first == 3, "stable region seeds");
    require(topology.regions[0].end - topology.regions[0].begin == 4, "left component size");
    require(topology.regions[0].fixed_faces == 1 && topology.regions[1].fixed_faces == 0,
            "boundary ownership");
    require(evidence.support[0].anchored && !evidence.support[1].anchored, "fit and check are separate");
    require(evidence.support[0].fit_count == 1 && evidence.support[1].fit_count == 0, "fit totals");
    require(evidence.support[0].check_count == 1 && evidence.support[1].check_count == 1, "check totals");
    require(evidence.fit[shape.at(4, 1)].weight == 0, "independent check has no screening weight");
    require(evidence.checks.size() == 2, "both checks available for gate");
}

void table_shapes() {
    malformed(config_file, [](auto& text) { replace(text, "width,5", "width,0"); }, "dimensions");
    malformed(config_file, [](auto& text) { replace(text, "height,2", "width,2"); }, "repeated setting");
    malformed(config_file, [](auto& text) { replace(text, "hx,2", "hx,nan"); }, "finite decimal");
    malformed(config_file, [](auto& text) { replace(text, "format,1", "format,2"); }, "format version");
    malformed(config_file, [](auto& text) { replace(text, "height,2\n", ""); }, "missing height");
    malformed(config_file, [](auto& text) { text += "extra,1\n"; }, "settings");
    malformed(config_file, [](auto& text) { replace(text, "key,value", "value,key"); }, "header");
    malformed(config_file, [](auto& text) { replace(text, "width,5", "width,5,7"); }, "column count");
    malformed(config_file, [](auto& text) { text += std::string(513, 'x'); }, "512 bytes");
    malformed(config_file, [](auto& text) { text.push_back('\0'); }, "NUL byte");
    malformed(config_file, [](auto& text) { replace(text, "width,5", "width, 5"); }, "integer in range");
    malformed(config_file, [](auto& text) { replace(text, "iterations,500", "iterations,0"); }, "controls");
    malformed(config_file, [](auto& text) { replace(text, "max_rmse,0.25", "max_rmse,2e200"); }, "finite decimal");
}

void terrain_and_boundary_rejections() {
    malformed(terrain_file, [](auto& text) { replace(text, "0,0,active,1,2\n", ""); }, "every grid cell");
    malformed(terrain_file, [](auto& text) { replace(text, "1,0,active,1,2", "0,0,active,1,2"); }, "repeated terrain");
    malformed(terrain_file, [](auto& text) { replace(text, "2,0,masked,,", "2,0,masked,1,2"); }, "empty conductivity");
    malformed(terrain_file, [](auto& text) { replace(text, "0,0,active,1,2", "0,0,active,0,2"); }, "finite decimal");
    malformed(sides_file, [](auto& text) { replace(text, "0,0,west", "0,0,east"); }, "active exterior face");
    malformed(sides_file, [](auto& text) { replace(text, "0,0,west", "2,0,south"); }, "active exterior face");
    malformed(sides_file, [](auto& text) { text += "0,0,west,flux,0\n"; }, "repeated boundary");
    malformed(sides_file, [](auto& text) { replace(text, "west", "right"); }, "unrecognized");
    malformed(sides_file, [](auto& text) { replace(text, "fixed", "open"); }, "fixed or flux");
}

void observation_rejections() {
    malformed(fit_file, [](auto& text) { replace(text, "right-check", "left-check"); }, "repeated observation");
    malformed(fit_file, [](auto& text) { replace(text, "left-fit,0,1", "left-fit,1,1"); }, "share a grid cell");
    malformed(fit_file, [](auto& text) { replace(text, "right-check,4,1", "right-check,2,1"); }, "masked cell");
    malformed(fit_file, [](auto& text) { replace(text, "right-check,4,1", "right-check,5,1"); }, "integer in range");
    malformed(fit_file, [](auto& text) { replace(text, "check,7,", "check,7,1"); }, "unweighted check");
    malformed(fit_file, [](auto& text) { replace(text, "fit,2,1", "fit,2,0"); }, "finite decimal");
    malformed(fit_file, [](auto& text) { replace(text, "left-fit", "left fit"); }, "identifier character");
    malformed(fit_file, [](auto& text) { replace(text, "fit,2,1", "fit,2garbage,1"); }, "finite decimal");
}

void repeat_samples_and_input_identity() {
    Directory temp;
    demo(temp.root);
    const auto old = intake::load(temp.root);
    auto table = get(temp.root / fit_file);
    table += "another-left,0,1,fit,4,2";
    put(temp.root / fit_file, table);
    const auto updated = intake::load(temp.root);
    require(updated.fingerprint != old.fingerprint, "second observation changes input identity");
    require(updated.observations.front().id == "another-left", "sorting makes check order reproducible");
    const auto topology = partition(updated);
    const auto evidence = allocate_evidence(updated, topology);
    const auto& cell = evidence.fit[updated.config.shape.at(0, 1)];
    require(cell.count == 2, "distinct observations at same fit cell");
    close(cell.weight, 3, 0, "weight addition");
    close(cell.weighted_value, 10, 0, "weighted values");
    const auto format = get(temp.root / config_file);
    std::string crlf;
    for (char ch : format) {
        if (ch == '\n') {
            crlf += '\r';
        }
        crlf += ch;
    }
    put(temp.root / config_file, crlf);
    const auto converted = intake::load(temp.root);
    require(converted.config.shape.width == updated.config.shape.width, "CRLF is readable");
    require(converted.fingerprint != updated.fingerprint, "exact source bytes identify the snapshot");
}

} // namespace

int main() {
    return run([] {
        geometric_contract();
        parses_roles_and_geometry();
        table_shapes();
        terrain_and_boundary_rejections();
        observation_rejections();
        repeat_samples_and_input_identity();
    });
}
