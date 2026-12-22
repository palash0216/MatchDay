#include "importer/OpenLigaDbParser.hpp"

#include <json/json.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace matchday::importer {

namespace {

constexpr int kMaxGoals = 30;      // more in one match: corrupt data, not football
constexpr int kMaxMatchday = 100;  // Bundesliga: 34
constexpr int kMaxMinute = 130;    // database CHECK: 1-130

// Strict JSON: no comments, no trailing garbage, no duplicate keys (which value would
// win? different parsers disagree, and attackers use exactly that), max nesting 20.
Json::Value parseArray(std::string_view text, const std::string& what) {
    Json::CharReaderBuilder builder;
    Json::CharReaderBuilder::strictMode(&builder.settings_);
    builder["stackLimit"] = 20;
    const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    Json::Value root;
    std::string errors;
    bool parsed = false;
    try {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): jsoncpp takes [begin,
        // end)
        parsed = reader->parse(text.data(), text.data() + text.size(), &root, &errors);
    } catch (const Json::Exception&) {
        // jsoncpp mostly returns false, but THROWS for some inputs (e.g. nesting deeper
        // than stackLimit). Found by RejectsResponsesThatAreUnusableAsAWhole.
        parsed = false;
    }
    if (!parsed) {
        throw InvalidSourceData(what + " is not valid JSON");  // not `errors`: no input echoed
    }
    if (!root.isArray()) {
        throw InvalidSourceData(what + " is not a JSON array");
    }
    return root;
}

// --- Typed, defensive field access: wrong type or out of range = "not there" ----------

const Json::Value& field(const Json::Value& object, const char* key) {
    static const Json::Value null;
    return object.isObject() && object.isMember(key) ? object[key] : null;
}

std::optional<std::string> positiveId(const Json::Value& object, const char* key) {
    const auto& value = field(object, key);
    if (!value.isInt64() || value.asInt64() <= 0) {
        return std::nullopt;
    }
    return std::to_string(value.asInt64());
}

std::optional<int> intBetween(const Json::Value& object, const char* key, int low, int high) {
    const auto& value = field(object, key);
    if (!value.isInt() || value.asInt() < low || value.asInt() > high) {
        return std::nullopt;
    }
    return value.asInt();
}

std::optional<bool> boolean(const Json::Value& object, const char* key) {
    const auto& value = field(object, key);
    return value.isBool() ? std::optional<bool>(value.asBool()) : std::nullopt;
}

std::optional<std::string> text(const Json::Value& object, const char* key) {
    const auto& value = field(object, key);
    return value.isString() ? std::optional<std::string>(value.asString()) : std::nullopt;
}

bool isValidUtf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        std::size_t length = 0;
        std::uint32_t codePoint = 0;
        if (c < 0x80) {
            ++i;
            continue;
        }
        if ((c & 0xE0U) == 0xC0U) {
            length = 2;
            codePoint = c & 0x1FU;
        } else if ((c & 0xF0U) == 0xE0U) {
            length = 3;
            codePoint = c & 0x0FU;
        } else if ((c & 0xF8U) == 0xF0U) {
            length = 4;
            codePoint = c & 0x07U;
        } else {
            return false;  // stray continuation byte or 0xF8+
        }
        if (i + length > s.size()) {
            return false;  // cut off
        }
        for (std::size_t k = 1; k < length; ++k) {
            const auto next = static_cast<unsigned char>(s[i + k]);
            if ((next & 0xC0U) != 0x80U) {
                return false;
            }
            codePoint = (codePoint << 6U) | (next & 0x3FU);
        }
        // Overlong encodings ("/" written with 2 bytes) are a classic filter bypass
        constexpr std::array<std::uint32_t, 5> kMinimum{0, 0, 0x80, 0x800, 0x10000};
        if (codePoint < kMinimum.at(length) || codePoint > 0x10FFFF ||
            (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
            return false;
        }
        i += length;
    }
    return true;
}

// "1. Fußball-Bundesliga 2024/2025" -> "1. Fußball-Bundesliga"
std::string withoutSeasonSuffix(std::string name) {
    constexpr std::size_t kSuffix = 10;  // " 2024/2025"
    if (name.size() > kSuffix) {
        const std::string_view tail(name.data() + name.size() - kSuffix, kSuffix);  // NOLINT
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        if (tail[0] == ' ' && tail[5] == '/' &&
            std::all_of(tail.begin() + 1, tail.begin() + 5, digit) &&
            std::all_of(tail.begin() + 6, tail.end(), digit)) {
            name.resize(name.size() - kSuffix);
        }
    }
    return name;
}

using Score = std::pair<int, int>;

std::string toString(Score score) {
    return std::to_string(score.first) + "-" + std::to_string(score.second);
}

struct Pairing {
    std::string home;
    std::string away;
};

// Goals are all or nothing per match: either the whole list is valid and adds up to the
// final score, or no goals are imported for that match (with one issue saying why).
// Half a goal list would show wrong scorer tables with no hint that data is missing.
class GoalListParser {
public:
    GoalListParser(Pairing teams, std::set<std::string>& seenGoalIds)
        : teams_(std::move(teams)), seenGoalIds_(seenGoalIds) {}

    // On failure: std::nullopt and reason() says why
    std::optional<std::vector<ExternalGoal>> parse(const Json::Value& goals, Score finalScore) {
        if (goals.isNull()) {
            if (finalScore == Score{0, 0}) {
                return std::vector<ExternalGoal>{};
            }
            return fail("goal list missing");
        }
        if (!goals.isArray()) {
            return fail("goal list is not an array");
        }
        // The array order is NOT a promise: OpenLigaDB sorts by minute, and stoppage time
        // like 45+3 is stored as minute 48, AFTER a goal in minute 46 (match 72387: 3-0
        // comes before 2-0). Every real goal raises the total score by exactly one, so
        // sorting by total gives the true order. stable_sort: equal totals keep their
        // order, and an entry without valid scores (key -1) comes first and fails clearly.
        std::vector<const Json::Value*> entries;
        for (const auto& goal : goals) {
            entries.push_back(&goal);
        }
        std::ranges::stable_sort(entries, {}, [](const Json::Value* goal) {
            const auto s1 = intBetween(*goal, "scoreTeam1", 0, kMaxGoals);
            const auto s2 = intBetween(*goal, "scoreTeam2", 0, kMaxGoals);
            return s1 && s2 ? *s1 + *s2 : -1;
        });

        std::vector<ExternalGoal> result;
        Score previous{0, 0};
        for (const auto* goal : entries) {
            auto step = parseOne(*goal, previous);
            if (!step.ok) {
                return std::nullopt;
            }
            if (step.goal) {
                result.push_back(std::move(*step.goal));
            }
        }
        if (previous != finalScore) {
            return fail("goals add up to " + toString(previous) + ", result is " +
                        toString(finalScore));
        }
        return result;
    }

    [[nodiscard]] const std::string& reason() const {
        return reason_;
    }

    // Entries that were left out of an ACCEPTED goal list (e.g. a disallowed goal)
    [[nodiscard]] const std::vector<std::string>& ignored() const {
        return ignored_;
    }

private:
    // One entry of the list: a goal, an entry to ignore (ok, no goal), or invalid
    struct Step {
        bool ok = false;
        std::optional<ExternalGoal> goal;
    };

    std::nullopt_t fail(std::string reason) {
        reason_ = std::move(reason);
        return std::nullopt;
    }

    // Which team's score went up by exactly one? That team got the goal.
    std::optional<std::string> creditedTeam(const std::string& id, Score previous, Score now) {
        if (now == Score{previous.first + 1, previous.second}) {
            return teams_.home;
        }
        if (now == Score{previous.first, previous.second + 1}) {
            return teams_.away;
        }
        return fail("goal " + id + ": score jumps from " + toString(previous) + " to " +
                    toString(now));
    }

    Step parseOne(const Json::Value& goal, Score& previous) {
        const auto id = positiveId(goal, "goalID");
        if (!id) {
            return invalid("goal without a valid goalID");
        }
        if (!seenGoalIds_.insert(*id).second) {
            return invalid("duplicate goalID " + *id);
        }
        const auto s1 = intBetween(goal, "scoreTeam1", 0, kMaxGoals);
        const auto s2 = intBetween(goal, "scoreTeam2", 0, kMaxGoals);
        if (!s1 || !s2) {
            return invalid("goal " + *id + ": score missing or implausible");
        }
        const Score now{*s1, *s2};
        // The score does not change: whatever this entry is, it is not a goal. Seen in
        // match 72262: "Sesko, 0-0, no minute, no team", a disallowed goal that stayed in
        // the list. The final check (list adds up to the result) still guards the rest.
        if (now == previous) {
            ignored_.push_back("goal " + *id + " ignored: it does not change the score (" +
                               toString(now) + "), probably disallowed");
            return {.ok = true, .goal = std::nullopt};
        }
        const auto credited = creditedTeam(*id, previous, now);
        if (!credited) {
            return {};
        }
        previous = now;

        const auto ownGoal = boolean(goal, "isOwnGoal");
        if (!ownGoal) {
            return invalid("goal " + *id + ": isOwnGoal missing");
        }
        // Newer data names the team; it must agree with the score change. For own goals
        // OpenLigaDB is not consistent about which team it names, so either one is accepted.
        if (!field(goal, "scoringTeamId").isNull()) {
            const auto named = positiveId(goal, "scoringTeamId");
            const bool eitherTeam = named && (*named == teams_.home || *named == teams_.away);
            const bool ok = *ownGoal ? eitherTeam : (named && *named == *credited);
            if (!ok) {
                return invalid("goal " + *id + ": scoringTeamId does not match the score change");
            }
        }
        // goalGetterID 0, empty name, minute null: OpenLigaDB never entered the details
        // (matches 72343, 72344). A goal needs a scorer and a minute in our schema, and
        // half a goal list would not add up to the result: the whole list is rejected.
        const auto minute = intBetween(goal, "matchMinute", 1, kMaxMinute);
        const auto player = positiveId(goal, "goalGetterID");
        const auto rawName = text(goal, "goalGetterName").value_or("");
        const auto name = OpenLigaDbParser::cleanName(rawName);
        if (!player && rawName.empty()) {
            return invalid("goal " + *id + (minute ? ": scorer" : ": scorer and minute") +
                           " not entered in OpenLigaDB");
        }
        if (!player || !name) {
            return invalid("goal " + *id + ": scorer missing or invalid");
        }
        if (!minute) {
            return invalid("goal " + *id + ": minute missing or out of range");
        }
        // An own goal is scored by a player of the team that CONCEDES it
        const auto& conceding = *credited == teams_.home ? teams_.away : teams_.home;
        return {.ok = true,
                .goal = ExternalGoal{.externalId = *id,
                                     .playerExternalId = *player,
                                     .playerName = *name,
                                     .playerTeamExternalId = *ownGoal ? conceding : *credited,
                                     .ownGoal = *ownGoal,
                                     .minute = *minute}};
    }

    Step invalid(std::string reason) {
        reason_ = std::move(reason);
        return {};
    }

    Pairing teams_;
    std::set<std::string>&
        seenGoalIds_;  // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
    std::string reason_;
    std::vector<std::string> ignored_;
};

// The final score: the result with resultTypeID 2 ("Endergebnis"). 1 is half time.
std::optional<Score> fullTimeScore(const Json::Value& match) {
    const auto& results = field(match, "matchResults");
    if (!results.isArray()) {
        return std::nullopt;
    }
    for (const auto& result : results) {
        if (intBetween(result, "resultTypeID", 2, 2)) {
            const auto home = intBetween(result, "pointsTeam1", 0, kMaxGoals);
            const auto away = intBetween(result, "pointsTeam2", 0, kMaxGoals);
            if (home && away) {
                return Score{*home, *away};
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// Teams with an unusable id or name are skipped; returns the ids of the usable ones
std::set<std::string> parseTeams(const Json::Value& teams, ExternalSeason& season) {
    std::set<std::string> seen;
    std::set<std::string> usable;
    for (const auto& team : teams) {
        const auto id = positiveId(team, "teamId");
        if (!id) {
            season.issues.push_back({"", "team without a valid teamId"});
            continue;
        }
        if (!seen.insert(*id).second) {
            season.issues.push_back({*id, "duplicate teamId"});
            continue;
        }
        auto name = OpenLigaDbParser::cleanName(text(team, "teamName").value_or(""));
        if (!name) {
            // Its id stays out of `usable`, so matches with this team are skipped too
            season.issues.push_back({*id, "team name missing or invalid"});
            continue;
        }
        usable.insert(*id);
        season.teams.push_back({*id, std::move(*name)});
    }
    return usable;
}

// One response = one OpenLigaDB league (= our season). Different leagueIds mean the
// response is mixed up; letting the first match decide would let ONE bad record turn
// all the good ones into "wrong league".
void requireSingleLeague(const Json::Value& matches, const std::string& where) {
    std::set<std::string> leagueIds;
    for (const auto& match : matches) {
        if (const auto leagueId = positiveId(match, "leagueId")) {
            leagueIds.insert(*leagueId);
        }
    }
    if (leagueIds.size() > 1) {
        throw InvalidSourceData("match list mixes several OpenLigaDB leagues for " + where);
    }
}

// Checks one match after the other; good ones go into season.matches, bad ones into
// season.issues. Remembers ids and pairings across matches to find duplicates.
class MatchListParser {
public:
    MatchListParser(ExternalSeason& season, std::set<std::string> teamIds)
        : season_(season), teamIds_(std::move(teamIds)) {}

    void add(const Json::Value& match) {
        const auto id = positiveId(match, "matchID");
        if (!id) {
            season_.issues.push_back({"", "match without a valid matchID"});
            return;
        }
        if (!matchIds_.insert(*id).second) {
            season_.issues.push_back({*id, "duplicate matchID"});
            return;
        }
        reason_.clear();
        auto parsed = parseOne(match, *id);
        if (!parsed) {
            season_.issues.push_back({*id, reason_});
            return;
        }
        pairings_.insert({parsed->homeTeamExternalId, parsed->awayTeamExternalId});
        season_.matches.push_back(std::move(*parsed));
    }

private:
    std::nullopt_t fail(std::string reason) {
        reason_ = std::move(reason);
        return std::nullopt;
    }
    bool reject(std::string reason) {
        reason_ = std::move(reason);
        return false;
    }

    std::optional<ExternalMatch> parseOne(const Json::Value& match, const std::string& id) {
        if (!belongsToSeason(match)) {
            return std::nullopt;
        }
        ExternalMatch parsed;
        parsed.externalId = id;
        const auto matchday = intBetween(field(match, "group"), "groupOrderID", 1, kMaxMatchday);
        if (!matchday) {
            return fail("matchday missing or out of range");
        }
        parsed.matchday = *matchday;
        if (!readKickoff(match, parsed) || !readTeams(match, parsed)) {
            return std::nullopt;
        }
        const auto finished = boolean(match, "matchIsFinished");
        if (!finished) {
            return fail("matchIsFinished missing");
        }
        parsed.finished = *finished;
        // Not finished: results and goals of a running match are ignored on purpose;
        // the next import picks up the final state.
        if (parsed.finished && !readResult(match, parsed)) {
            return std::nullopt;
        }
        return parsed;
    }

    bool belongsToSeason(const Json::Value& match) {
        const int year = season_.seasonYear;
        if (text(match, "leagueShortcut") != season_.leagueExternalId ||
            intBetween(match, "leagueSeason", year, year) != year) {
            return reject("belongs to another league or season");
        }
        const auto leagueId = positiveId(match, "leagueId");
        if (!leagueId) {
            return reject("leagueId missing");
        }
        if (season_.seasonExternalId.empty()) {  // all matches share it (requireSingleLeague)
            season_.seasonExternalId = *leagueId;
            season_.leagueName = OpenLigaDbParser::cleanName(
                                     withoutSeasonSuffix(text(match, "leagueName").value_or("")))
                                     .value_or(season_.leagueExternalId);
        }
        return true;
    }

    // matchDateTimeUTC, NOT matchDateTime: that one is local time without an offset
    bool readKickoff(const Json::Value& match, ExternalMatch& parsed) {
        const auto kickoff =
            OpenLigaDbParser::parseUtcTimestamp(text(match, "matchDateTimeUTC").value_or(""));
        if (!kickoff) {
            return reject("kickoff missing or not a UTC timestamp");
        }
        const std::chrono::year_month_day date{std::chrono::floor<std::chrono::days>(*kickoff)};
        const int year = static_cast<int>(date.year());
        if (year < season_.seasonYear - 1 || year > season_.seasonYear + 2) {
            return reject("kickoff far outside the season");
        }
        parsed.kickoff = *kickoff;
        return true;
    }

    bool readTeams(const Json::Value& match, ExternalMatch& parsed) {
        const auto home = positiveId(field(match, "team1"), "teamId");
        const auto away = positiveId(field(match, "team2"), "teamId");
        if (!home || !away) {
            return reject("team id missing");
        }
        if (*home == *away) {
            return reject("home and away team are the same");
        }
        if (!teamIds_.contains(*home) || !teamIds_.contains(*away)) {
            return reject("team not in the season's team list");
        }
        if (pairings_.contains({*home, *away})) {  // database: each pairing once per season
            return reject("this home/away pairing is already in the season");
        }
        parsed.homeTeamExternalId = *home;
        parsed.awayTeamExternalId = *away;
        return true;
    }

    bool readResult(const Json::Value& match, ExternalMatch& parsed) {
        const auto score = fullTimeScore(match);
        if (!score) {
            return reject("finished without a valid full-time result");
        }
        parsed.homeGoals = score->first;
        parsed.awayGoals = score->second;
        GoalListParser goals({parsed.homeTeamExternalId, parsed.awayTeamExternalId}, goalIds_);
        if (auto list = goals.parse(field(match, "goals"), *score)) {
            parsed.goals = std::move(*list);
            for (const auto& note : goals.ignored()) {
                season_.issues.push_back({parsed.externalId, note});
            }
        } else {
            // The match and its result are still imported, only without scorers
            parsed.goalsComplete = false;
            season_.issues.push_back({parsed.externalId, "goals not imported: " + goals.reason()});
        }
        return true;
    }

    ExternalSeason& season_;  // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
    std::set<std::string> teamIds_;
    std::set<std::string> matchIds_;
    std::set<std::string> goalIds_;
    std::set<std::pair<std::string, std::string>> pairings_;
    std::string reason_;
};

}  // namespace

bool OpenLigaDbParser::isValidLeagueShortcut(std::string_view shortcut) {
    return !shortcut.empty() && shortcut.size() <= 20 && std::ranges::all_of(shortcut, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    });
}

bool OpenLigaDbParser::isValidSeasonYear(int year) {
    return year >= 1963 && year <= 2100;
}

std::optional<std::chrono::sys_seconds> OpenLigaDbParser::parseUtcTimestamp(std::string_view text) {
    // YYYY-MM-DDTHH:MM:SSZ, exactly 20 characters
    if (text.size() != 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' ||
        text[13] != ':' || text[16] != ':' || text[19] != 'Z') {
        return std::nullopt;
    }
    const auto number = [&](std::size_t from, std::size_t length) -> std::optional<int> {
        int value = 0;
        for (std::size_t i = from; i < from + length; ++i) {
            if (text[i] < '0' || text[i] > '9') {
                return std::nullopt;
            }
            value = (value * 10) + (text[i] - '0');
        }
        return value;
    };
    const auto year = number(0, 4);
    const auto month = number(5, 2);
    const auto day = number(8, 2);
    const auto hour = number(11, 2);
    const auto minute = number(14, 2);
    const auto second = number(17, 2);
    if (!year || !month || !day || !hour || !minute || !second || *hour > 23 || *minute > 59 ||
        *second > 59) {
        return std::nullopt;
    }
    const std::chrono::year_month_day date{std::chrono::year{*year},
                                           std::chrono::month{static_cast<unsigned>(*month)},
                                           std::chrono::day{static_cast<unsigned>(*day)}};
    if (!date.ok()) {
        return std::nullopt;  // 2024-02-30, month 13, ...
    }
    return std::chrono::sys_days{date} + std::chrono::hours{*hour} + std::chrono::minutes{*minute} +
           std::chrono::seconds{*second};
}

std::optional<std::string> OpenLigaDbParser::cleanName(std::string_view raw) {
    const auto isSpace = [](char c) { return c == ' ' || c == '\t'; };
    while (!raw.empty() && isSpace(raw.front())) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && isSpace(raw.back())) {
        raw.remove_suffix(1);
    }
    if (raw.empty() || raw.size() > kMaxNameBytes || !isValidUtf8(raw)) {
        return std::nullopt;
    }
    // Control characters (newlines, NUL, escape sequences) have no place in a name and
    // can break logs, CSV exports or terminals
    if (std::ranges::any_of(raw, [](char c) {
            const auto u = static_cast<unsigned char>(c);
            return u < 0x20 || u == 0x7F;
        })) {
        return std::nullopt;
    }
    return std::string(raw);
}

ExternalSeason OpenLigaDbParser::parse(const OpenLigaDbResponses& responses,
                                       const std::string& leagueShortcut, int seasonYear) {
    if (!isValidLeagueShortcut(leagueShortcut) || !isValidSeasonYear(seasonYear)) {
        throw InvalidSourceData("invalid league or season");
    }
    const auto where = leagueShortcut + " " + std::to_string(seasonYear);
    const auto teams = parseArray(responses.teamsJson, "team list");
    const auto matches = parseArray(responses.matchesJson, "match list");
    if (teams.size() > kMaxTeams || matches.size() > kMaxMatches) {
        throw InvalidSourceData("implausibly many teams or matches for " + where);
    }
    if (matches.empty()) {
        throw InvalidSourceData("OpenLigaDB has no matches for " + where);
    }
    requireSingleLeague(matches, where);

    ExternalSeason season;
    season.source = "openligadb";
    season.leagueExternalId = leagueShortcut;
    season.seasonYear = seasonYear;

    auto teamIds = parseTeams(teams, season);
    if (season.teams.empty()) {
        throw InvalidSourceData("OpenLigaDB has no usable teams for " + where);
    }
    MatchListParser matchList(season, std::move(teamIds));
    for (const auto& match : matches) {
        matchList.add(match);
    }
    return season;
}

}  // namespace matchday::importer
