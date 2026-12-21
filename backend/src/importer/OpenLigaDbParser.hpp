#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "importer/SourceData.hpp"

namespace matchday::importer {

// The two raw responses one season needs (a struct, so they cannot be swapped by mistake)
struct OpenLigaDbResponses {
    std::string_view teamsJson;    // GET /getavailableteams/{league}/{season}
    std::string_view matchesJson;  // GET /getmatchdata/{league}/{season}
};

// Turns OpenLigaDB's JSON into ExternalSeason. Pure: no network, no database, so it is
// tested with the recorded responses and hundreds of broken variants of them.
//
// Everything in the JSON is UNTRUSTED input: wrong types, missing fields, absurd numbers,
// control characters, invalid UTF-8, duplicate ids. A bad record is skipped with a reason;
// only a response that is unusable as a whole throws InvalidSourceData.
// The rules are listed in docs/data-import.md.

class OpenLigaDbParser {
public:
    static constexpr std::size_t kMaxTeams = 64;
    static constexpr std::size_t kMaxMatches = 2'000;  // a season has 306 (Bundesliga)
    static constexpr std::size_t kMaxNameBytes = 100;

    [[nodiscard]] static ExternalSeason parse(const OpenLigaDbResponses& responses,
                                              const std::string& leagueShortcut, int seasonYear);

    // Same rules as the import_run CHECK constraints: lowercase letters/digits, 1-20
    // chars; a year from 1963 (first Bundesliga season) to 2100.
    [[nodiscard]] static bool isValidLeagueShortcut(std::string_view shortcut);
    [[nodiscard]] static bool isValidSeasonYear(int year);

    // "2024-08-23T18:30:00Z" -> time point. Exactly this format, UTC only; anything
    // else (missing Z, offsets, impossible dates like 2024-02-30) -> std::nullopt.
    [[nodiscard]] static std::optional<std::chrono::sys_seconds> parseUtcTimestamp(
        std::string_view text);

    // Trimmed, 1-100 bytes, valid UTF-8, no control characters -> the name; else nullopt.
    [[nodiscard]] static std::optional<std::string> cleanName(std::string_view raw);
};

}  // namespace matchday::importer
