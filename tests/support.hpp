#pragma once

#include "model/case.hpp"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>

namespace test {

using namespace terrain;

inline void require(bool condition, const std::string& reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

inline void close(double actual, double expected, double limit, const std::string& reason) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > limit) {
        throw std::runtime_error(reason + ": wanted " + std::to_string(expected) +
                                 " got " + std::to_string(actual));
    }
}

template<class Exception, class Action>
void rejects(Action action, std::string_view fragment) {
    try {
        action();
    } catch (const Exception& error) {
        require(std::string_view(error.what()).find(fragment) != std::string_view::npos,
                "unexpected diagnostic: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("expected error containing " + std::string(fragment));
}

class Directory {
public:
    Directory() {
        const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        auto parent = fs::temp_directory_path();
        for (Index suffix = 0; suffix < 50; ++suffix) {
            root = parent / ("terrain-test-" + std::to_string(tick) + "-" + std::to_string(suffix));
            if (fs::create_directory(root)) {
                return;
            }
        }
        throw std::runtime_error("cannot create test directory");
    }

    ~Directory() {
        std::error_code unused;
        fs::remove_all(root, unused);
    }

    Directory(const Directory&) = delete;
    Directory& operator=(const Directory&) = delete;

    fs::path root;
};

inline void put(const fs::path& file, std::string_view text) {
    std::ofstream stream(file, std::ios::binary);
    stream << text;
    stream.close();
    require(stream.good(), "cannot write " + file.string());
}

inline std::string get(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    require(stream.good(), "cannot read " + file.string());
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

inline void replace(std::string& text, std::string_view from, std::string_view to) {
    auto position = text.find(from);
    require(position != text.npos, "replacement text missing");
    text.replace(position, from.size(), to);
}

inline Survey rectangular(Index width, Index height, double hx = 1, double hy = 1) {
    Configuration config{"test", {width, height, hx, hy}, {20000, 1e-11, 1e-11}, {1, 0.25, 0.5}};
    Survey survey;
    survey.config = config;
    survey.cells.resize(config.shape.area());
    return survey;
}

inline std::string config(Index width, Index height) {
    std::ostringstream stream;
    stream << "key,value\nformat,1\nname,basin\nwidth," << width << "\nheight," << height
           << "\nhx,2\nhy,1\niterations,500\nrelative,1e-10\nabsolute,1e-10\n"
              "min_checks,1\nmax_rmse,0.25\nmax_error,0.5\n";
    return stream.str();
}

inline void demo(const fs::path& dir) {
    fs::create_directories(dir);
    put(dir / "survey.csv", config(5, 2));
    put(dir / "terrain.csv",
        "x,y,surface,kx,ky\n"
        "0,0,active,1,2\n1,0,active,1,2\n2,0,masked,,\n3,0,active,2,1\n4,0,active,2,1\n"
        "0,1,active,1,2\n1,1,active,1,2\n2,1,masked,,\n3,1,active,2,1\n4,1,active,2,1\n");
    put(dir / "boundaries.csv", "x,y,face,kind,value\n0,0,west,fixed,2\n");
    put(dir / "observations.csv",
        "id,x,y,role,value,weight\n"
        "left-check,1,1,check,2,\n"
        "left-fit,0,1,fit,2,1\n"
        "right-check,4,1,check,7,\n");
}

template<class Action>
int run(Action action) {
    try {
        action();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

} // namespace test
