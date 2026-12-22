#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <ostream>
#include <random>
#include <string>

#include "OpenLigaDbTestData.hpp"
#include "importer/OpenLigaDbParser.hpp"

namespace matchday::importer {
namespace {

using namespace std::chrono_literals;
using testdata::matchesJson;
using testdata::teamsJson;

ExternalSeason parseRecorded(const std::string& teams = teamsJson(),
                             const std::string& matches = matchesJson()) {
    return OpenLigaDbParser::parse({.teamsJson = teams, .matchesJson = matches}, "bl1", 2024);
}

// Returns a copy: GCC 13 warns "possibly dangling reference" whenever a function
// returning a reference gets a temporary argument (here the id string). The first
// version of these tests really did dangle: matchById(parseRecorded(), ...).
ExternalMatch matchById(const ExternalSeason& season, const std::string& id) {
    for (const auto& match : season.matches) {
        if (match.externalId == id) {
            return match;
        }
    }
    throw std::runtime_error("no match " + id);
}

// ===== Contract tests: the REAL recorded responses =====================================

TEST(OpenLigaDbParser, ParsesTheRecordedMatchday) {
    const auto season = parseRecorded();
    EXPECT_EQ(season.source, "openligadb");
    EXPECT_EQ(season.leagueExternalId, "bl1");
    EXPECT_EQ(season.leagueName, "1. Fußball-Bundesliga");  // season suffix removed, umlaut intact
    EXPECT_EQ(season.seasonExternalId, "4741");
    EXPECT_EQ(season.seasonYear, 2024);
    EXPECT_EQ(season.teams.size(), 18U);
    EXPECT_EQ(season.matches.size(), 9U);
    for (const auto& match : season.matches) {
        EXPECT_TRUE(match.goalsComplete) << match.externalId;
    }
    for (const auto& issue : season.issues) {
        ADD_FAILURE() << "unexpected issue: " << issue.externalId << " " << issue.reason;
    }
}

TEST(OpenLigaDbParser, OpeningMatchInDetail) {
    const auto season = parseRecorded();
    const auto match = matchById(season, "72214");  // Gladbach 2-3 Leverkusen
    EXPECT_EQ(match.matchday, 1);
    EXPECT_EQ(match.homeTeamExternalId, "87");
    EXPECT_EQ(match.awayTeamExternalId, "6");
    EXPECT_TRUE(match.finished);
    EXPECT_EQ(match.homeGoals, 2);
    EXPECT_EQ(match.awayGoals, 3);
    ASSERT_EQ(match.goals.size(), 5U);
    EXPECT_EQ(match.goals[0].playerName, "Granit Xhaka");
    EXPECT_EQ(match.goals[0].playerTeamExternalId, "6");
    EXPECT_EQ(match.goals[0].minute, 12);
    EXPECT_EQ(match.goals[2].playerTeamExternalId, "87");  // Elvedi, 1-2
    EXPECT_EQ(match.goals[4].playerName, "F. Wirtz");
    EXPECT_EQ(match.goals[4].minute, 90);  // 90+11 penalty: stoppage time stays at 90
}

// matchDateTime is "2024-08-23T20:30:00" (Berlin, no offset). Taking it would put every
// kickoff 1-2 hours off, depending on daylight saving time.
TEST(OpenLigaDbParser, KickoffIsTakenFromTheUtcField) {
    const auto season = parseRecorded();
    const auto match = matchById(season, "72214");
    EXPECT_EQ(match.kickoff, std::chrono::sys_days{2024y / 8 / 23} + 18h + 30min);
}

TEST(OpenLigaDbParser, EveryGoalListAddsUpToTheResult) {
    for (const auto& match : parseRecorded().matches) {
        int home = 0;
        int away = 0;
        for (const auto& goal : match.goals) {
            // An own goal counts for the OTHER team than the scorer's
            const bool forHome =
                (goal.playerTeamExternalId == match.homeTeamExternalId) != goal.ownGoal;
            (forHome ? home : away) += 1;
        }
        EXPECT_EQ(home, match.homeGoals) << match.externalId;
        EXPECT_EQ(away, match.awayGoals) << match.externalId;
    }
}

// ===== Real problem cases from the full 2024/25 season ================================
//
// The first real import (#78) rejected the goal lists of 15 of 306 matches. One
// recorded match per cause, each parsed on its own (wrapped in a list).

ExternalSeason parseRecordedMatch(const std::string& file) {
    const auto teams = teamsJson();
    const auto matches = "[" + testdata::readFile(file) + "]";
    return OpenLigaDbParser::parse({.teamsJson = teams, .matchesJson = matches}, "bl1", 2024);
}

// Goals arrive sorted by minute, but 45+3 is stored as minute 48: Kane's 2-0 comes
// AFTER his 3-0 in the array. Sorting by score restores the true order.
TEST(OpenLigaDbParser, GoalsOutOfOrderAreSortedByScore) {
    const auto season = parseRecordedMatch("match-72387.json");  // Bayern 4-3 Kiel
    ASSERT_EQ(season.matches.size(), 1U);
    const auto& match = season.matches[0];
    EXPECT_TRUE(match.goalsComplete);
    EXPECT_TRUE(season.issues.empty());
    ASSERT_EQ(match.goals.size(), 7U);
    const std::vector<std::string> expectedOrder{"123349", "123353", "123354", "123356",
                                                 "123358", "123372", "123373"};
    for (std::size_t i = 0; i < expectedOrder.size(); ++i) {
        EXPECT_EQ(match.goals[i].externalId, expectedOrder[i]) << "position " << i;
    }
    EXPECT_EQ(match.goals[1].minute, 48);  // stored as OpenLigaDB has it
}

// "Sesko, 0-0, no minute, no team": a disallowed goal still in the list
TEST(OpenLigaDbParser, AnEntryThatDoesNotChangeTheScoreIsIgnored) {
    const auto season = parseRecordedMatch("match-72262.json");  // Heidenheim 0-1 Leipzig
    const auto& match = season.matches.at(0);
    EXPECT_TRUE(match.goalsComplete);
    ASSERT_EQ(match.goals.size(), 1U);
    EXPECT_EQ(match.goals[0].playerName, "L. Openda");
    EXPECT_EQ(match.goals[0].minute, 59);
    ASSERT_EQ(season.issues.size(), 1U);  // ignored, but not silently
    EXPECT_EQ(season.issues[0].externalId, "72262");
    EXPECT_NE(season.issues[0].reason.find("goal 119447 ignored"), std::string::npos)
        << season.issues[0].reason;
}

// goalGetterID 0, empty name, minute null: never entered. Rejected, with a reason that
// says so; the result is still imported.
TEST(OpenLigaDbParser, GoalsWithoutScorerAreRejectedWithAClearReason) {
    const auto noDetails = parseRecordedMatch("match-72343.json");  // Frankfurt 1-3 Mainz
    const auto& match = noDetails.matches.at(0);
    EXPECT_EQ(match.homeGoals, 1);
    EXPECT_EQ(match.awayGoals, 3);
    EXPECT_FALSE(match.goalsComplete);
    ASSERT_EQ(noDetails.issues.size(), 1U);
    EXPECT_NE(noDetails.issues[0].reason.find("scorer and minute not entered in OpenLigaDB"),
              std::string::npos)
        << noDetails.issues[0].reason;

    // One goal known (Sander, 23'), two not: still all or nothing
    const auto partly = parseRecordedMatch("match-72344.json");  // Hoffenheim 1-2 Gladbach
    EXPECT_FALSE(partly.matches.at(0).goalsComplete);
    EXPECT_TRUE(partly.matches.at(0).goals.empty());
    ASSERT_EQ(partly.issues.size(), 1U);
    // Sorted first: Sander's 0-1 passes, then 1-1 without a scorer fails
    EXPECT_NE(partly.issues[0].reason.find("goal 122556: scorer and minute not entered"),
              std::string::npos)
        << partly.issues[0].reason;
}

// ===== One broken field at a time: the match is skipped, with a reason ================

struct BrokenMatch {
    std::string name;
    std::function<void(Json::Value&)> breakIt;  // receives the first match (72214)
    std::string expectedReason;
};

// So a failing case prints "OtherLeague", not 96 bytes of hex
void PrintTo(const BrokenMatch& broken, std::ostream* out) {
    *out << broken.name;
}

class SkippedMatchTest : public ::testing::TestWithParam<BrokenMatch> {};

TEST_P(SkippedMatchTest, IsSkippedWithReason) {
    auto matches = testdata::parse(matchesJson());
    GetParam().breakIt(matches[0]);
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    EXPECT_EQ(season.matches.size(), 8U);  // the other 8 are untouched
    ASSERT_EQ(season.issues.size(), 1U);
    EXPECT_NE(season.issues[0].reason.find(GetParam().expectedReason), std::string::npos)
        << season.issues[0].reason;
}

INSTANTIATE_TEST_SUITE_P(
    OpenLigaDbParser, SkippedMatchTest,
    ::testing::Values(
        BrokenMatch{"IdMissing", [](auto& m) { m.removeMember("matchID"); },
                    "without a valid matchID"},
        BrokenMatch{"IdAsText", [](auto& m) { m["matchID"] = "72214"; }, "without a valid matchID"},
        BrokenMatch{"IdNegative", [](auto& m) { m["matchID"] = -1; }, "without a valid matchID"},
        BrokenMatch{"IdFraction", [](auto& m) { m["matchID"] = 1.5; }, "without a valid matchID"},
        BrokenMatch{"DuplicateId", [](auto& m) { m["matchID"] = 72215; }, "duplicate matchID"},
        BrokenMatch{"OtherLeague", [](auto& m) { m["leagueShortcut"] = "bl2"; },
                    "another league or season"},
        BrokenMatch{"OtherSeason", [](auto& m) { m["leagueSeason"] = 2023; },
                    "another league or season"},
        BrokenMatch{"LeagueIdMissing", [](auto& m) { m.removeMember("leagueId"); },
                    "leagueId missing"},
        BrokenMatch{"MatchdayZero", [](auto& m) { m["group"]["groupOrderID"] = 0; }, "matchday"},
        BrokenMatch{"MatchdayHuge", [](auto& m) { m["group"]["groupOrderID"] = 1000; }, "matchday"},
        BrokenMatch{"NoGroup", [](auto& m) { m["group"] = Json::nullValue; }, "matchday"},
        BrokenMatch{"OnlyLocalKickoff", [](auto& m) { m.removeMember("matchDateTimeUTC"); },
                    "kickoff"},
        BrokenMatch{"KickoffWithOffset",
                    [](auto& m) { m["matchDateTimeUTC"] = "2024-08-23T20:30:00+02:00"; },
                    "kickoff"},
        BrokenMatch{"KickoffImpossibleDate",
                    [](auto& m) { m["matchDateTimeUTC"] = "2024-02-30T18:30:00Z"; }, "kickoff"},
        BrokenMatch{"KickoffIn1990",
                    [](auto& m) { m["matchDateTimeUTC"] = "1990-08-23T18:30:00Z"; },
                    "outside the season"},
        BrokenMatch{"SameTeams", [](auto& m) { m["team2"]["teamId"] = 87; }, "same"},
        BrokenMatch{"TeamMissing", [](auto& m) { m.removeMember("team1"); }, "team id missing"},
        BrokenMatch{"UnknownTeam", [](auto& m) { m["team1"]["teamId"] = 999999; },
                    "not in the season's team list"},
        BrokenMatch{"PairingTwice",
                    [](auto& m) {
                        m["team1"]["teamId"] = 1635;  // Leipzig vs Bochum, like match 72215
                        m["team2"]["teamId"] = 129;
                        m["goals"] = Json::Value(Json::arrayValue);  // keep it otherwise valid
                        m["matchResults"][1]["pointsTeam1"] = 0;
                        m["matchResults"][1]["pointsTeam2"] = 0;
                    },
                    "pairing"},
        BrokenMatch{"FinishedMissing", [](auto& m) { m["matchIsFinished"] = "yes"; },
                    "matchIsFinished"},
        BrokenMatch{"NoFullTime", [](auto& m) { m["matchResults"].resize(1); }, "full-time result"},
        BrokenMatch{"AbsurdScore", [](auto& m) { m["matchResults"][1]["pointsTeam1"] = 31; },
                    "full-time result"},
        BrokenMatch{"NegativeScore", [](auto& m) { m["matchResults"][1]["pointsTeam2"] = -3; },
                    "full-time result"},
        BrokenMatch{"NotAnObject", [](auto& m) { m = Json::Value("surprise"); },
                    "without a valid matchID"}),
    [](const auto& testInfo) { return testInfo.param.name; });

// ===== Broken goals: match and result stay, its goals are dropped as a whole ==========

struct BrokenGoals {
    std::string name;
    std::function<void(Json::Value&)> breakIt;  // receives the goals of match 72214
    std::string expectedReason;
};

void PrintTo(const BrokenGoals& broken, std::ostream* out) {
    *out << broken.name;
}

class DroppedGoalsTest : public ::testing::TestWithParam<BrokenGoals> {};

TEST_P(DroppedGoalsTest, MatchKeptGoalsDropped) {
    auto matches = testdata::parse(matchesJson());
    GetParam().breakIt(matches[0]["goals"]);
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    ASSERT_EQ(season.matches.size(), 9U);
    const auto match = matchById(season, "72214");
    EXPECT_EQ(match.homeGoals, 2);  // the result is still imported
    EXPECT_TRUE(match.goals.empty());
    EXPECT_FALSE(match.goalsComplete);
    ASSERT_EQ(season.issues.size(), 1U);
    EXPECT_EQ(season.issues[0].externalId, "72214");
    EXPECT_NE(season.issues[0].reason.find("goals not imported"), std::string::npos);
    EXPECT_NE(season.issues[0].reason.find(GetParam().expectedReason), std::string::npos)
        << season.issues[0].reason;
}

INSTANTIATE_TEST_SUITE_P(
    OpenLigaDbParser, DroppedGoalsTest,
    ::testing::Values(
        BrokenGoals{"LastGoalMissing", [](auto& g) { g.resize(4); },
                    "goals add up to 2-2, result is 2-3"},
        BrokenGoals{"ScoreJumps", [](auto& g) { g[1]["scoreTeam2"] = 3; },
                    "score jumps from 0-1 to 0-3"},
        BrokenGoals{"ScorerNotEntered",
                    [](auto& g) {
                        g[0]["goalGetterID"] = 0;
                        g[0]["goalGetterName"] = "";
                    },
                    "goal 116409: scorer not entered in OpenLigaDB"},
        BrokenGoals{"WrongTeamNamed", [](auto& g) { g[0]["scoringTeamId"] = 87; }, "scoringTeamId"},
        BrokenGoals{"MinuteZero", [](auto& g) { g[0]["matchMinute"] = 0; }, "minute"},
        BrokenGoals{"MinuteTooLate", [](auto& g) { g[0]["matchMinute"] = 131; }, "minute"},
        BrokenGoals{"MinuteMissing", [](auto& g) { g[0]["matchMinute"] = Json::nullValue; },
                    "minute"},
        BrokenGoals{"NoScorerId", [](auto& g) { g[0].removeMember("goalGetterID"); }, "scorer"},
        BrokenGoals{"ScorerNameWithNewline",
                    [](auto& g) { g[0]["goalGetterName"] = "Xhaka\nINFO fake log line"; },
                    "scorer"},
        BrokenGoals{"DuplicateGoalId", [](auto& g) { g[1]["goalID"] = 116409; },
                    "duplicate goalID"},
        BrokenGoals{"GoalsNotAList", [](auto& g) { g = Json::Value(Json::objectValue); },
                    "not an array"},
        BrokenGoals{"GoalsNull", [](auto& g) { g = Json::nullValue; }, "goal list missing"}),
    [](const auto& testInfo) { return testInfo.param.name; });

TEST(OpenLigaDbParser, OwnGoalBelongsToTheConcedingTeamsPlayer) {
    auto matches = testdata::parse(matchesJson());
    auto& goal = matches[1]["goals"][0];  // Leipzig 1-0 Bochum, 59'
    goal["isOwnGoal"] = true;
    goal["goalGetterName"] = "Some Bochum Defender";
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    const auto own = matchById(season, "72215").goals.at(0);
    EXPECT_TRUE(own.ownGoal);
    EXPECT_EQ(own.playerTeamExternalId, "129");  // Bochum player, goal counts for Leipzig
    EXPECT_TRUE(season.issues.empty());
}

TEST(OpenLigaDbParser, OlderDataWithoutScoringTeamIdUsesTheScoreChange) {
    auto matches = testdata::parse(matchesJson());
    for (auto& goal : matches[0]["goals"]) {
        goal.removeMember("scoringTeamId");
    }
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    const auto match = matchById(season, "72214");
    ASSERT_EQ(match.goals.size(), 5U);
    EXPECT_EQ(match.goals[0].playerTeamExternalId, "6");
    EXPECT_EQ(match.goals[3].playerTeamExternalId, "87");
}

TEST(OpenLigaDbParser, GoallessDrawMayHaveNoGoalList) {
    auto matches = testdata::parse(matchesJson());
    matches[0]["matchResults"][1]["pointsTeam1"] = 0;
    matches[0]["matchResults"][1]["pointsTeam2"] = 0;
    matches[0]["goals"] = Json::nullValue;  // 0-0: nothing to list
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    const auto match = matchById(season, "72214");
    EXPECT_TRUE(match.goalsComplete);
    EXPECT_TRUE(match.goals.empty());
    EXPECT_TRUE(season.issues.empty());
}

TEST(OpenLigaDbParser, UnfinishedMatchHasNoScoreAndNoGoals) {
    auto matches = testdata::parse(matchesJson());
    matches[0]["matchIsFinished"] = false;  // e.g. running right now: half-time score inside
    const auto season = parseRecorded(teamsJson(), testdata::write(matches));
    const auto match = matchById(season, "72214");
    EXPECT_FALSE(match.finished);
    EXPECT_FALSE(match.homeGoals);
    EXPECT_FALSE(match.awayGoals);
    EXPECT_TRUE(match.goals.empty());
}

// ===== Teams ===========================================================================

TEST(OpenLigaDbParser, BadTeamIsSkippedAndSoAreItsMatches) {
    auto teams = testdata::parse(teamsJson());
    for (auto& team : teams) {
        if (team["teamId"].asInt() == 87) {
            team["teamName"] = "Gladbach\x1b[31m";  // terminal escape sequence
        }
    }
    const auto season = parseRecorded(testdata::write(teams));
    EXPECT_EQ(season.teams.size(), 17U);
    EXPECT_EQ(season.matches.size(), 8U);  // Gladbach - Leverkusen is gone too
    ASSERT_EQ(season.issues.size(), 2U);
    EXPECT_EQ(season.issues[0].externalId, "87");
    EXPECT_EQ(season.issues[1].externalId, "72214");
}

TEST(OpenLigaDbParser, TeamWithoutIdIsSkipped) {
    auto teams = testdata::parse(teamsJson());
    teams[0].removeMember("teamId");  // Heidenheim: its matches lose a team too
    const auto season = parseRecorded(testdata::write(teams));
    EXPECT_EQ(season.teams.size(), 17U);
    EXPECT_EQ(season.issues.at(0).reason, "team without a valid teamId");
    EXPECT_EQ(season.issues.at(0).externalId, "");
}

TEST(OpenLigaDbParser, DuplicateTeamKeepsTheFirst) {
    auto teams = testdata::parse(teamsJson());
    auto copy = teams[0];
    copy["teamName"] = "Impostor";
    teams.append(copy);
    const auto season = parseRecorded(testdata::write(teams));
    EXPECT_EQ(season.teams.size(), 18U);
    EXPECT_EQ(season.teams[0].name, "1. FC Heidenheim 1846");
    ASSERT_EQ(season.issues.size(), 1U);
    EXPECT_EQ(season.issues[0].reason, "duplicate teamId");
}

// ===== The whole response is unusable ==================================================

ExternalSeason parseWith(const std::string& league, int season) {
    const auto teams = teamsJson();
    const auto matches = matchesJson();
    return OpenLigaDbParser::parse({.teamsJson = teams, .matchesJson = matches}, league, season);
}

TEST(OpenLigaDbParser, RejectsResponsesThatAreUnusableAsAWhole) {
    const auto rejects = [](const std::string& teams, const std::string& matches) {
        EXPECT_THROW((void)parseRecorded(teams, matches), InvalidSourceData)
            << teams.substr(0, 40) << " | " << matches.substr(0, 40);
    };
    rejects("not json", matchesJson());
    rejects(teamsJson(), "<html>Wartung</html>");
    rejects(teamsJson(), R"({"matches":[]})");  // object, not array
    rejects(teamsJson(), matchesJson() + "x");  // trailing garbage
    rejects(teamsJson(), "[]");                 // no matches (e.g. unknown league)
    rejects("[]", matchesJson());               // no teams
    rejects(R"([{"teamId":87,"teamId":6,"teamName":"X"}])", matchesJson());  // duplicate key
    rejects(teamsJson(), std::string(30, '[') + std::string(30, ']'));       // nesting depth
    std::string tooMany = "[";
    for (int i = 0; i < 2'000; ++i) {
        tooMany += "{},";  // careful: std::string("{},", 2000) would NOT repeat it, but read
    }  // 2000 bytes from a 4-byte literal (undefined behaviour)
    tooMany += "{}]";
    rejects(teamsJson(), tooMany);  // 2001 matches
    auto mixed = testdata::parse(matchesJson());
    mixed[0]["leagueId"] = 4740;
    rejects(teamsJson(), testdata::write(mixed));  // two OpenLigaDB leagues in one response
    EXPECT_THROW((void)parseWith("BL1", 2024), InvalidSourceData);
    EXPECT_THROW((void)parseWith("bl1", 1900), InvalidSourceData);
}

// ===== Small building blocks ===========================================================

TEST(OpenLigaDbParser, ParsesStrictUtcTimestamps) {
    EXPECT_EQ(OpenLigaDbParser::parseUtcTimestamp("2024-08-23T18:30:00Z"),
              std::chrono::sys_days{2024y / 8 / 23} + 18h + 30min);
    EXPECT_EQ(OpenLigaDbParser::parseUtcTimestamp("2024-02-29T00:00:00Z"),
              std::chrono::sys_days{2024y / 2 / 29});
    for (const char* bad :
         {"", "2024-08-23T18:30:00", "2024-08-23T18:30:00+02:00", "2024-08-23 18:30:00Z",
          "2023-02-29T00:00:00Z", "2024-13-01T00:00:00Z", "2024-08-23T24:00:00Z",
          "2024-08-23T18:60:00Z", "2024-08-23T18:30:60Z", "2024-8-23T18:30:00Z",
          "2024-08-23T18:30:00.123Z", "+024-08-23T18:30:00Z"}) {
        EXPECT_FALSE(OpenLigaDbParser::parseUtcTimestamp(bad)) << bad;
    }
}

TEST(OpenLigaDbParser, CleansNames) {
    EXPECT_EQ(OpenLigaDbParser::cleanName("  FC Bayern München "), "FC Bayern München");
    EXPECT_EQ(OpenLigaDbParser::cleanName("Ødegaard 😀"), "Ødegaard 😀");
    EXPECT_EQ(OpenLigaDbParser::cleanName(std::string(100, 'a')), std::string(100, 'a'));
    for (const std::string& bad :
         {std::string(""), std::string("   "), std::string(101, 'a'), std::string("Line\nbreak"),
          std::string("Nul\0byte", 8), std::string("Del\x7f"),
          std::string("\xC3\x28"),          // broken 2-byte sequence
          std::string("\xC0\xAF"),          // overlong "/"
          std::string("\xED\xA0\x80"),      // UTF-16 surrogate
          std::string("\xF4\x90\x80\x80"),  // above U+10FFFF
          std::string("M\xC3")}) {          // cut off
        EXPECT_FALSE(OpenLigaDbParser::cleanName(bad)) << bad;
    }
}

TEST(OpenLigaDbParser, ValidatesLeagueAndSeason) {
    for (const char* ok : {"bl1", "bl2", "dfb2024", "a"}) {
        EXPECT_TRUE(OpenLigaDbParser::isValidLeagueShortcut(ok)) << ok;
    }
    for (const char* bad : {"", "BL1", "bl-1", "bl1/../x", "bl 1", "abcdefghijklmnopqrstu"}) {
        EXPECT_FALSE(OpenLigaDbParser::isValidLeagueShortcut(bad)) << bad;
    }
    EXPECT_TRUE(OpenLigaDbParser::isValidSeasonYear(1963));
    EXPECT_TRUE(OpenLigaDbParser::isValidSeasonYear(2100));
    EXPECT_FALSE(OpenLigaDbParser::isValidSeasonYear(1962));
    EXPECT_FALSE(OpenLigaDbParser::isValidSeasonYear(2101));
}

// ===== Robustness: thousands of damaged responses ======================================
//
// A simple fuzz test: cut the real response at random places and flip random bytes.
// The parser may reject the input or skip records, but it must never crash, hang or
// throw anything except InvalidSourceData, and whatever it accepts must still obey the
// rules the database relies on.
TEST(OpenLigaDbParser, SurvivesThousandsOfDamagedResponses) {
    const auto original = matchesJson();
    std::mt19937 random(20241221);  // fixed seed: a failure can be reproduced
    std::uniform_int_distribution<std::size_t> position(0, original.size() - 1);
    std::uniform_int_distribution<int> byte(0, 255);
    int accepted = 0;
    int rejected = 0;
    for (int i = 0; i < 3'000; ++i) {
        auto damaged = original;
        if (i % 3 == 0) {
            damaged.resize(position(random));  // cut off
        } else {
            for (int flips = 0; flips < 1 + (i % 4); ++flips) {
                damaged[position(random)] = static_cast<char>(byte(random));
            }
        }
        try {
            const auto season = parseRecorded(teamsJson(), damaged);
            ++accepted;
            for (const auto& match : season.matches) {
                ASSERT_NE(match.homeTeamExternalId, match.awayTeamExternalId) << "iteration " << i;
                ASSERT_EQ(match.finished, match.homeGoals.has_value()) << "iteration " << i;
                ASSERT_GE(match.matchday, 1) << "iteration " << i;
                for (const auto& goal : match.goals) {
                    ASSERT_TRUE(goal.minute >= 1 && goal.minute <= 130) << "iteration " << i;
                    ASSERT_TRUE(OpenLigaDbParser::cleanName(goal.playerName)) << "iteration " << i;
                }
            }
        } catch (const InvalidSourceData&) {
            ++rejected;  // fine: rejected as a whole
        }
    }
    // Most single-byte flips hit a string or a number and leave valid JSON, so a good
    // share must have been accepted, otherwise this test checks nothing
    EXPECT_GT(accepted, 500);
    EXPECT_GT(rejected, 500);  // ... and the same for the rejecting side
}

}  // namespace
}  // namespace matchday::importer
