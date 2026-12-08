#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace terrain {

namespace fs = std::filesystem;

using Index = std::size_t;
inline constexpr Index missing = std::numeric_limits<Index>::max();
inline constexpr Index max_cells = 500000;
inline constexpr Index max_observations = 1000000;
inline constexpr double no_estimate = std::numeric_limits<double>::quiet_NaN();

class InputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class SolveError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class DeliveryError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class Face : std::uint8_t { west, east, south, north };
enum class BoundaryKind : std::uint8_t { flux, fixed };
enum class Role : std::uint8_t { fit, check };
enum class Coverage : std::uint8_t { outside, unresolved, estimated };

inline constexpr std::array<Face, 4> faces{
    Face::west, Face::east, Face::south, Face::north
};

constexpr Index face_index(Face face) {
    return static_cast<Index>(face);
}

struct Shape {
    Index width{};
    Index height{};
    double hx{};
    double hy{};

    Index area() const;
    Index at(Index x, Index y) const;
    Index adjacent(Index cell, Face face) const;
    double step(Face face) const;
    std::pair<Index, Index> xy(Index cell) const;
};

struct Gate {
    Index min_checks{};
    double max_rmse{};
    double max_error{};
};

struct Controls {
    Index iterations{};
    double relative{};
    double absolute{};
};

struct Configuration {
    std::string name;
    Shape shape;
    Controls solve;
    Gate gate;
};

struct Cell {
    bool active{true};
    double east_west{1};
    double north_south{1};

    double diffusion(Face face) const;
};

struct Side {
    Index cell{};
    Face face{};
    BoundaryKind kind{};
    double value{};
};

struct Observation {
    std::string id;
    Index cell{};
    Role role{};
    double value{};
    double weight{};
};

struct Survey {
    Configuration config;
    std::vector<Cell> cells;
    std::vector<Side> sides;
    std::vector<Observation> observations;
    std::string fingerprint;
};

const char* name_of(Face face);
const char* name_of(Coverage coverage);
const char* name_of(Role role);
void validate(const Survey& survey);

} // namespace terrain
