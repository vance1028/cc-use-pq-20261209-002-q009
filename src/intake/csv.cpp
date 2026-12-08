#include "intake/csv.hpp"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <system_error>

namespace terrain::intake {
namespace {

constexpr Index line_limit = 512;

void check_file(const fs::path& path) {
    if (!fs::is_regular_file(fs::symlink_status(path))) {
        throw InputError(path.filename().string() + ": expected a regular file");
    }
}

bool label_char(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
}

} // namespace

void Fingerprint::add(std::string_view bytes) {
    for (unsigned char byte : bytes) {
        state_ ^= byte;
        state_ *= 1099511628211ULL;
    }
}

std::string Fingerprint::hex() const {
    std::ostringstream formatted;
    formatted.imbue(std::locale::classic());
    formatted << std::hex << std::setfill('0') << std::setw(16) << state_;
    return formatted.str();
}

Table::Table(const fs::path& path, std::initializer_list<std::string_view> header,
             Fingerprint* fingerprint)
    : file_(path.filename().string()), count_(header.size()), fingerprint_(fingerprint) {
    check_file(path);
    stream_.open(path, std::ios::binary);
    if (!stream_) {
        throw InputError(file_ + ": cannot open");
    }
    if (fingerprint_) {
        fingerprint_->add(file_);
        fingerprint_->add(std::string_view("\0", 1));
    }
    if (!read_line()) {
        fail("missing header");
    }
    split();
    Index column = 0;
    for (auto title : header) {
        if (get(column++) != title) {
            fail("unexpected column header");
        }
    }
}

bool Table::read_line() {
    // A fixed buffer bounds memory even if the producer omitted every newline.
    std::array<char, line_limit + 2> buffer{};
    stream_.getline(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (stream_.bad()) {
        fail("read error");
    }
    if (stream_.eof() && stream_.gcount() == 0) {
        return false;
    }
    ++line_number_;
    if (stream_.fail() && !stream_.eof()) {
        fail("line exceeds 512 bytes");
    }
    const auto newline = !stream_.eof();
    const auto size = static_cast<Index>(stream_.gcount()) - static_cast<Index>(newline);
    if (size > line_limit) {
        fail("line exceeds 512 bytes");
    }
    line_.assign(buffer.data(), size);
    if (fingerprint_) {
        fingerprint_->add(line_);
        if (newline) {
            fingerprint_->add("\n");
        }
    }
    if (!line_.empty() && line_.back() == '\r') {
        line_.pop_back();
    }
    if (line_.find('\0') != std::string::npos) {
        fail("NUL byte in table");
    }
    return true;
}

void Table::split() {
    columns_.clear();
    std::string_view row(line_);
    for (Index offset = 0; ; ) {
        const auto comma = row.find(',', offset);
        columns_.push_back(row.substr(offset, comma == row.npos ? row.npos : comma - offset));
        if (comma == row.npos) {
            break;
        }
        offset = comma + 1;
    }
    if (columns_.size() != count_) {
        fail("wrong column count");
    }
}

bool Table::next() {
    if (!read_line()) {
        return false;
    }
    split();
    return true;
}

std::string_view Table::get(Index column) const {
    return columns_.at(column);
}

std::string Table::where() const {
    return file_ + ":" + std::to_string(line_number_);
}

void Table::fail(const std::string& message) const {
    throw InputError(where() + ": " + message);
}

Index integer(std::string_view value, Index limit, const std::string& where) {
    Index result{};
    if (!value.empty()) {
        const auto end = value.data() + value.size();
        auto parsed = std::from_chars(value.data(), end, result);
        if (parsed.ec == std::errc{} && parsed.ptr == end && result <= limit) {
            return result;
        }
    }
    throw InputError(where + ": expected nonnegative integer in range");
}

double real(std::string_view value, double low, double high, const std::string& where) {
    std::istringstream text{std::string(value)};
    text.imbue(std::locale::classic());
    double result{};
    if (!(text >> std::noskipws >> result) || !text.eof() || !std::isfinite(result) ||
        result < low || result > high) {
        throw InputError(where + ": expected finite decimal in range");
    }
    return result;
}

std::string label(std::string_view value, const std::string& where) {
    if (value.empty() || value.size() > 64) {
        throw InputError(where + ": identifier must contain 1 to 64 characters");
    }
    for (char ch : value) {
        if (!label_char(ch)) {
            throw InputError(where + ": invalid identifier character");
        }
    }
    return std::string(value);
}

} // namespace terrain::intake
