#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace matchday::domain {

// Plain C++: no HTTP, no SQL. Every layer can use it.
struct Club {
    std::int64_t id = 0;
    std::string name;
    std::optional<std::string> city;
};

}  // namespace matchday::domain
