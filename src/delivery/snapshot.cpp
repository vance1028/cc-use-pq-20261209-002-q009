#include "delivery/snapshot.hpp"

#include "intake/csv.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string_view>

namespace terrain {
namespace {

constexpr const char* grid_file = "field.csv";
constexpr const char* regions_file = "regions.csv";
constexpr const char* checks_file = "checks.csv";
constexpr const char* manifest_file = "manifest.csv";
constexpr std::array<const char*, 4> snapshot_files{grid_file, regions_file, checks_file, manifest_file};

struct FileStamp {
    std::string field;
    std::string regions;
    std::string checks;
};

std::string decimal(double value) {
    if (std::isnan(value)) {
        return {};
    }
    if (!std::isfinite(value)) {
        throw DeliveryError("refusing to serialize a nonfinite result");
    }
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
    return output.str();
}

std::string coverage_row(const Delivery& delivery, Index cell) {
    const auto [x, y] = delivery.survey.config.shape.xy(cell);
    const auto owner = delivery.topology.owner[cell];
    const auto coverage = coverage_at(cell, delivery.topology, delivery.evidence);
    const auto region = owner == missing ? "" : std::to_string(owner);
    return std::to_string(x) + "," + std::to_string(y) + "," + region + "," +
           name_of(coverage) + "," + decimal(delivery.grid[cell]) + "\n";
}

std::string region_row(const Delivery& delivery, Index region) {
    const auto& geometry = delivery.topology.regions[region];
    const auto& evidence = delivery.evidence.support[region];
    const auto& quality = delivery.assessment.regions[region];
    const auto [x, y] = delivery.survey.config.shape.xy(geometry.first);
    std::ostringstream line;
    line.imbue(std::locale::classic());
    line << region << ',' << x << ',' << y << ',' << geometry.end - geometry.begin << ','
         << evidence.fit_count << ',' << geometry.fixed_faces << ',' << decimal(geometry.exterior_flux) << ','
         << quality.measured << ',' << quality.missing_checks << ',' << decimal(quality.rmse) << ','
         << decimal(quality.maximum) << ',' << decimal(delivery.residuals[region]) << ',' << quality.status << '\n';
    return line.str();
}

std::string check_row(const Delivery& delivery, const CheckResult& check) {
    const auto& observation = delivery.survey.observations[check.observation];
    const auto [x, y] = delivery.survey.config.shape.xy(observation.cell);
    std::ostringstream line;
    line.imbue(std::locale::classic());
    line << observation.id << ',' << x << ',' << y << ',' << delivery.topology.owner[observation.cell] << ','
         << decimal(observation.value) << ',' << decimal(check.predicted) << ',' << decimal(check.error) << '\n';
    return line.str();
}

const auto emit_grid = [](const Delivery& delivery, const auto& output) {
    output("x,y,region,coverage,estimate\n");
    for (Index cell = 0; cell < delivery.grid.size(); ++cell) {
        output(coverage_row(delivery, cell));
    }
};

const auto emit_regions = [](const Delivery& delivery, const auto& output) {
    output("region,first_x,first_y,cells,fit,fixed_faces,exterior_flux,checks,missing_checks,rmse,max_error,residual,status\n");
    for (Index region = 0; region < delivery.topology.regions.size(); ++region) {
        output(region_row(delivery, region));
    }
};

const auto emit_checks = [](const Delivery& delivery, const auto& output) {
    output("id,x,y,region,observed,predicted,error\n");
    for (const auto& check : delivery.assessment.checks) {
        output(check_row(delivery, check));
    }
};

std::string manifest(const Delivery& delivery, const FileStamp& hashes) {
    const auto& assessment = delivery.assessment;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "key,value\nformat,1\nname," << delivery.survey.config.name
        << "\ninput," << delivery.survey.fingerprint
        << "\nwidth," << delivery.survey.config.shape.width
        << "\nheight," << delivery.survey.config.shape.height
        << "\nstatus," << (assessment.releasable ? "accepted" : "review")
        << "\nestimated," << assessment.estimated
        << "\nunresolved," << assessment.unresolved
        << "\nmasked," << assessment.masked
        << "\nfield_digest," << hashes.field
        << "\nregions_digest," << hashes.regions
        << "\nchecks_digest," << hashes.checks << '\n';
    return out.str();
}

template<class Emit>
std::string write_file(const fs::path& path, Emit emit) {
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        throw DeliveryError("cannot create " + path.filename().string());
    }
    intake::Fingerprint hash;
    emit([&](std::string_view bytes) {
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        hash.add(bytes);
        if (!stream) {
            throw DeliveryError("cannot write " + path.filename().string());
        }
    });
    stream.close();
    if (!stream) {
        throw DeliveryError("cannot complete " + path.filename().string());
    }
    return hash.hex();
}

template<class Emit>
std::string compare_file(const fs::path& file, Emit emit) {
    std::ifstream saved(file, std::ios::binary);
    if (!saved) {
        throw DeliveryError("cannot read " + file.filename().string());
    }
    intake::Fingerprint hash;
    emit([&](std::string_view bytes) {
        std::string actual(bytes.size(), '\0');
        if (!saved.read(actual.data(), static_cast<std::streamsize>(actual.size())) || actual != bytes) {
            throw DeliveryError("snapshot content mismatch in " + file.filename().string());
        }
        hash.add(bytes);
    });
    if (saved.peek() != std::char_traits<char>::eof() || saved.bad()) {
        throw DeliveryError("unexpected data in " + file.filename().string());
    }
    return hash.hex();
}

template<class TableEmitter>
auto for_delivery(const Delivery& delivery, TableEmitter emitter) {
    return [&delivery, emitter](const auto& output) { emitter(delivery, output); };
}

void check_directory(const fs::path& path) {
    if (!fs::is_directory(fs::symlink_status(path))) {
        throw DeliveryError("expected a snapshot directory");
    }
    for (const auto* name : snapshot_files) {
        if (!fs::is_regular_file(fs::symlink_status(path / name))) {
            throw DeliveryError(std::string("snapshot is missing a regular ") + name);
        }
    }
    for (const auto& entry : fs::directory_iterator(path)) {
        bool recognized = false;
        for (const auto* name : snapshot_files) {
            recognized |= entry.path().filename() == name;
        }
        if (!recognized) {
            throw DeliveryError("unexpected snapshot member " + entry.path().filename().string());
        }
    }
}

class PendingSnapshot {
public:
    explicit PendingSnapshot(fs::path output) : output_(std::move(output)), stage_(output_) {
        if (output_.filename().empty() || output_.filename() == "." || output_.filename() == "..") {
            throw DeliveryError("choose a new snapshot directory name");
        }
        stage_ += ".pending";
        if (fs::exists(fs::symlink_status(output_))) {
            throw DeliveryError("snapshot already exists");
        }
        if (!fs::create_directory(stage_)) {
            throw DeliveryError("snapshot staging already exists");
        }
    }

    PendingSnapshot(const PendingSnapshot&) = delete;
    PendingSnapshot& operator=(const PendingSnapshot&) = delete;

    ~PendingSnapshot() {
        if (!committed_) {
            std::error_code ignored;
            fs::remove_all(stage_, ignored);
        }
    }

    const fs::path& path() const {
        return stage_;
    }

    void commit() {
        if (fs::exists(fs::symlink_status(output_))) {
            throw DeliveryError("snapshot appeared during staging");
        }
        fs::rename(stage_, output_);
        committed_ = true;
    }

private:
    fs::path output_;
    fs::path stage_;
    bool committed_{};
};

} // namespace

void publish_snapshot(const fs::path& path, const Delivery& delivery) {
    PendingSnapshot pending(path);
    const auto& stage = pending.path();
    const FileStamp hashes{
        write_file(stage / grid_file, for_delivery(delivery, emit_grid)),
        write_file(stage / regions_file, for_delivery(delivery, emit_regions)),
        write_file(stage / checks_file, for_delivery(delivery, emit_checks))
    };
    write_file(stage / manifest_file, [&](const auto& output) { output(manifest(delivery, hashes)); });
    pending.commit();
}

std::vector<double> read_snapshot_grid(const fs::path& path, const Survey& survey,
                                       const Topology& topology, const Evidence& evidence) {
    check_directory(path);
    intake::Table meta(path / manifest_file, {"key", "value"});
    if (!meta.next() || meta.get(0) != "format" || meta.get(1) != "1" ||
        !meta.next() || meta.get(0) != "name" || meta.get(1) != survey.config.name ||
        !meta.next() || meta.get(0) != "input" || meta.get(1) != survey.fingerprint) {
        throw DeliveryError("snapshot does not belong to these survey inputs");
    }
    const auto& shape = survey.config.shape;
    intake::Table table(path / grid_file, {"x", "y", "region", "coverage", "estimate"});
    std::vector<double> grid(shape.area(), no_estimate);
    for (Index cell = 0; cell < grid.size(); ++cell) {
        if (!table.next()) {
            table.fail("missing grid cells");
        }
        const auto [x, y] = shape.xy(cell);
        const auto owner = topology.owner[cell];
        const auto region = owner == missing ? "" : std::to_string(owner);
        const auto coverage = coverage_at(cell, topology, evidence);
        if (table.get(0) != std::to_string(x) || table.get(1) != std::to_string(y) ||
            table.get(2) != region || table.get(3) != name_of(coverage)) {
            table.fail("grid coordinates, region or coverage disagree with the survey");
        }
        if (coverage == Coverage::estimated) {
            const auto max = std::numeric_limits<double>::max();
            grid[cell] = intake::real(table.get(4), -max, max, table.where());
        } else if (!table.get(4).empty()) {
            table.fail("unestimated cell carries a displacement");
        }
    }
    if (table.next()) {
        table.fail("unexpected extra grid cell");
    }
    return grid;
}

void verify_snapshot(const fs::path& path, const Delivery& delivery) {
    const FileStamp hashes{
        compare_file(path / grid_file, for_delivery(delivery, emit_grid)),
        compare_file(path / regions_file, for_delivery(delivery, emit_regions)),
        compare_file(path / checks_file, for_delivery(delivery, emit_checks))
    };
    compare_file(path / manifest_file, [&](const auto& output) { output(manifest(delivery, hashes)); });
}

} // namespace terrain
