#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace matchday::security {

// The roles of the system (same list as the CHECK constraint on user_role.role)
enum class Role : unsigned char { Admin, Coach, Player, Referee };

inline constexpr std::array kAllRoles = {Role::Admin, Role::Coach, Role::Player, Role::Referee};

[[nodiscard]] constexpr std::string_view toString(Role role) {
    switch (role) {
        case Role::Admin:
            return "ADMIN";
        case Role::Coach:
            return "COACH";
        case Role::Player:
            return "PLAYER";
        case Role::Referee:
            return "REFEREE";
    }
    return "UNKNOWN";  // unreachable; keeps -Wreturn-type quiet
}

// "ADMIN" -> Role::Admin; exact, upper case only
[[nodiscard]] constexpr std::optional<Role> parseRole(std::string_view text) {
    for (const auto role : kAllRoles) {
        if (toString(role) == text) {
            return role;
        }
    }
    return std::nullopt;
}

}  // namespace matchday::security
