#include "delivery/comparison.hpp"

#include <cmath>
#include <iomanip>
#include <locale>
#include <ostream>
#include <sstream>

namespace terrain {
namespace {

constexpr std::array<Coverage, 3> classes{Coverage::outside, Coverage::unresolved, Coverage::estimated};

Index coverage_index(Coverage coverage) {
    return static_cast<Index>(coverage);
}

void link(std::vector<Index>& first, std::vector<bool>& multiple, Index source, Index target) {
    if (first[source] == missing) {
        first[source] = target;
    } else if (first[source] != target) {
        multiple[source] = true;
    }
}

struct Correspondence {
    std::vector<Index> forwards;
    std::vector<Index> backwards;
    std::vector<bool> splits;
    std::vector<bool> merges;

    Correspondence(Index old_count, Index new_count)
        : forwards(old_count, missing), backwards(new_count, missing),
          splits(old_count, false), merges(new_count, false) {}

    void observe(Index old_region, Index new_region) {
        if (old_region != missing && new_region != missing) {
            link(forwards, splits, old_region, new_region);
            link(backwards, merges, new_region, old_region);
        }
    }
};

struct Differences {
    long double sum{};
    long double squares{};
    Difference summary;

    void observe(Index index, double before, double after) {
        const double delta = after - before;
        if (!std::isfinite(delta)) {
            throw DeliveryError("map difference is out of range");
        }
        sum += delta;
        squares += static_cast<long double>(delta) * delta;
        ++summary.shared;
        if (summary.maximum_cell == missing || std::abs(delta) > summary.maximum) {
            summary.maximum = std::abs(delta);
            summary.maximum_cell = index;
        }
    }

    Difference finish() {
        if (summary.shared) {
            summary.bias = sum / summary.shared;
            summary.rms = std::sqrt(squares / summary.shared);
        }
        return summary;
    }
};

Index count(const std::vector<bool>& flags) {
    Index total = 0;
    for (bool flag : flags) {
        total += flag;
    }
    return total;
}

} // namespace

Comparison compare_maps(const RecordedMap& before, const RecordedMap& after) {
    const auto& old_shape = before.configuration.shape;
    const auto& new_shape = after.configuration.shape;
    if (before.configuration.name != after.configuration.name || old_shape.width != new_shape.width ||
        old_shape.height != new_shape.height || old_shape.hx != new_shape.hx || old_shape.hy != new_shape.hy) {
        throw DeliveryError("comparison requires the same survey name and grid registration");
    }
    const auto size = old_shape.area();
    if (before.field.size() != size || after.field.size() != size) {
        throw DeliveryError("comparison field size differs from grid");
    }
    Comparison result;
    result.old_release = before.assessment.releasable;
    result.new_release = after.assessment.releasable;
    Correspondence regions(before.topology.regions.size(), after.topology.regions.size());
    Differences estimates;
    for (Index index = 0; index < size; ++index) {
        const auto previous = coverage_at(index, before.topology, before.evidence);
        const auto current = coverage_at(index, after.topology, after.evidence);
        ++result.counts[coverage_index(previous)][coverage_index(current)];
        regions.observe(before.topology.owner[index], after.topology.owner[index]);
        if (previous == Coverage::estimated && current == Coverage::estimated) {
            estimates.observe(index, before.field[index], after.field[index]);
        }
    }
    result.split_regions = count(regions.splits);
    result.merged_regions = count(regions.merges);
    result.difference = estimates.finish();
    return result;
}

void describe(const Comparison& comparison, const Shape& shape, std::ostream& out) {
    std::ostringstream lines;
    lines.imbue(std::locale::classic());
    lines << std::setprecision(12)
          << "release " << (comparison.old_release ? "accepted" : "review") << " -> "
          << (comparison.new_release ? "accepted" : "review") << '\n';
    for (auto previous : classes) {
        for (auto current : classes) {
            lines << name_of(previous) << " -> " << name_of(current) << ' '
                  << comparison.counts[coverage_index(previous)][coverage_index(current)] << '\n';
        }
    }
    lines << "split_regions=" << comparison.split_regions << " merged_regions=" << comparison.merged_regions << '\n';
    const auto& difference = comparison.difference;
    lines << "paired_estimates=" << difference.shared;
    if (difference.shared) {
        const auto [x, y] = shape.xy(difference.maximum_cell);
        lines << " bias=" << difference.bias << " rms=" << difference.rms
              << " max_abs=" << difference.maximum << " at=" << x << ',' << y;
    }
    out << lines.str() << '\n';
}

} // namespace terrain
