#pragma once

#include "delivery/quality.hpp"

#include <iosfwd>

namespace terrain {

struct RecordedMap {
    const Configuration& configuration;
    const Topology& topology;
    const Evidence& evidence;
    const std::vector<double>& field;
    const Assessment& assessment;
};

struct Difference {
    Index shared{};
    double bias{no_estimate};
    double rms{no_estimate};
    double maximum{no_estimate};
    Index maximum_cell{missing};
};

struct Comparison {
    using Transitions = std::array<std::array<Index, 3>, 3>;
    Transitions counts{};
    Difference difference;
    Index split_regions{};
    Index merged_regions{};
    bool old_release{};
    bool new_release{};
};

Comparison compare_maps(const RecordedMap& before, const RecordedMap& after);
void describe(const Comparison& comparison, const Shape& shape, std::ostream& out);

} // namespace terrain
