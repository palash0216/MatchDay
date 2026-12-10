#pragma once

#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

namespace matchday::api {

// "42" -> 42. Anything else ("abc", "4x2", "", "-1", "0") -> std::nullopt
inline std::optional<std::int64_t> parsePositiveId(const std::string& text) {
    std::int64_t value = 0;
    const auto* end = std::to_address(text.cend());
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end || value <= 0) {
        return std::nullopt;
    }
    return value;
}

}  // namespace matchday::api
