#pragma once

#include "model/case.hpp"

#include <fstream>
#include <initializer_list>
#include <string_view>

namespace terrain::intake {

class Fingerprint {
public:
    void add(std::string_view bytes);
    std::string hex() const;

private:
    std::uint64_t state_{14695981039346656037ULL};
};

class Table {
public:
    Table(const fs::path& path, std::initializer_list<std::string_view> header,
          Fingerprint* fingerprint = nullptr);
    bool next();
    std::string_view get(Index column) const;
    std::string where() const;
    [[noreturn]] void fail(const std::string& message) const;

private:
    bool read_line();
    void split();

    std::ifstream stream_;
    std::string file_;
    std::string line_;
    std::vector<std::string_view> columns_;
    Index count_{};
    Index line_number_{};
    Fingerprint* fingerprint_{};
};

Index integer(std::string_view value, Index limit, const std::string& where);
double real(std::string_view value, double low, double high, const std::string& where);
std::string label(std::string_view value, const std::string& where);

} // namespace terrain::intake
