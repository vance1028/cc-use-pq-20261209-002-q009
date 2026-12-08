#pragma once

#include "delivery/quality.hpp"

namespace terrain {

struct Delivery {
    const Survey& survey;
    const Topology& topology;
    const Evidence& evidence;
    const std::vector<double>& grid;
    const std::vector<double>& residuals;
    const Assessment& assessment;
};

void publish_snapshot(const fs::path& path, const Delivery& delivery);
std::vector<double> read_snapshot_grid(const fs::path& path, const Survey& survey,
                                       const Topology& topology, const Evidence& evidence);
void verify_snapshot(const fs::path& path, const Delivery& delivery);

} // namespace terrain
