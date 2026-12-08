#pragma once

#include "model/case.hpp"

#include <iosfwd>

namespace terrain {

void plan(const fs::path& source, std::ostream& output);
void deliver(const fs::path& source, const fs::path& destination, std::ostream& output);
void verify(const fs::path& source, const fs::path& destination, std::ostream& output);
void compare(const fs::path& old_source, const fs::path& old_snapshot,
             const fs::path& new_source, const fs::path& new_snapshot, std::ostream& output);

} // namespace terrain
