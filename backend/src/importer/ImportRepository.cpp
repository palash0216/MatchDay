#include "importer/ImportRepository.hpp"

#include <drogon/orm/Exception.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "repository/TransactionCommit.hpp"

namespace matchday::importer {

namespace {

using TransactionPtr = std::shared_ptr<drogon::orm::Transaction>;

enum class Change : std::uint8_t { Created, Updated, Unchanged };

struct Upserted {
    std::int64_t id = 0;
    Change change = Change::Unchanged;
};

void count(EntityCounts& counts, Change change) {
    switch (change) {
        case Change::Created:
            ++counts.created;
            break;
        case Change::Updated:
            ++counts.updated;
            break;
        case Change::Unchanged:
            ++counts.unchanged;
            break;
    }
}

// Every upsert below has the same shape:
//
//   INSERT ... VALUES (...)
//   ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL
//   DO UPDATE SET <columns> = EXCLUDED.<columns>
//   WHERE (<current columns>) IS DISTINCT FROM (<new columns>)
//   RETURNING id, (xmax = 0) AS inserted
//
// - ON CONFLICT ... WHERE: uses the PARTIAL unique index from V003
// - DO UPDATE ... WHERE: only writes if something really changed (no useless row
//   versions, and "unchanged" can be counted)
// - xmax = 0: PostgreSQL's way to tell a fresh insert from an update
// - no row returned: the WHERE was false = nothing changed -> look up the id
//
// `key.table` is always a literal from this file, never input.

// Which row an upsert is about (a struct, so table, source and id cannot be swapped)
struct RowKey {
    std::string table;
    std::string source;
    std::string externalId;
};

template <typename... Args>
drogon::Task<Upserted> upsert(TransactionPtr tx, RowKey key, std::string sql, Args... args) {
    // Named type, not auto: inside a template the type would be "dependent" and every
    // .as<T>() would need the ugly .template as<T>()
    const drogon::orm::Result result = co_await tx->execSqlCoro(sql, args...);
    if (!result.empty()) {
        co_return Upserted{
            .id = result[0]["id"].as<std::int64_t>(),
            .change = result[0]["inserted"].as<bool>() ? Change::Created : Change::Updated};
    }
    const drogon::orm::Result existing = co_await tx->execSqlCoro(
        "SELECT id FROM " + key.table + " WHERE external_source = $1 AND external_id = $2",
        key.source, key.externalId);
    co_return Upserted{.id = existing.at(0)["id"].as<std::int64_t>(), .change = Change::Unchanged};
}

std::string twoDigits(unsigned value) {
    return (value < 10 ? "0" : "") + std::to_string(value);
}

std::string isoDate(std::chrono::sys_days day) {
    const std::chrono::year_month_day date{day};
    return std::to_string(static_cast<int>(date.year())) + "-" +
           twoDigits(static_cast<unsigned>(date.month())) + "-" +
           twoDigits(static_cast<unsigned>(date.day()));
}

// 2024 -> "2024/25", 1999 -> "1999/00"
std::string seasonName(int year) {
    return std::to_string(year) + "/" + twoDigits(static_cast<unsigned>((year + 1) % 100));
}

// Cut to at most `maxBytes` without splitting a UTF-8 character (PostgreSQL would
// reject the broken byte sequence, and the whole bookkeeping write would fail)
std::string truncateUtf8(std::string text, std::size_t maxBytes) {
    if (text.size() <= maxBytes) {
        return text;
    }
    auto end = maxBytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        --end;  // inside a multi-byte character: step back to its first byte
    }
    text.resize(end);
    return text;
}

// Imports WRITE one at a time (fetching from the network still happens in parallel).
// Why: ON CONFLICT only handles the unique index it names (external_source, external_id).
// Two imports creating the same league at the same moment still collide on the OTHER
// unique index, league.name, and one fails ("duplicate key ... league_name_key"); the
// same for team (club_id, name). Found by TwoSeasonsSharingTeamsCanBeImportedAtTheSameTime
// failing about 1 run in 10. A transaction-level advisory lock is released by COMMIT or
// ROLLBACK automatically. Different key than the migrator's lock.
constexpr std::int64_t kImportLockId = 7'461'903'001;

// The imported season, step by step, inside one transaction
class SeasonWriter {
public:
    SeasonWriter(TransactionPtr tx, ExternalSeason season)
        : tx_(std::move(tx)), season_(std::move(season)) {}

    drogon::Task<ApplyResult> write() {
        co_await tx_->execSqlCoro("SELECT pg_advisory_xact_lock($1)", kImportLockId);
        const auto leagueId = co_await writeLeague();
        result_.seasonId = co_await writeSeason(leagueId);
        co_await writeTeams();
        co_await writePlayers();
        co_await writeMatches();
        co_return std::move(result_);
    }

private:
    drogon::Task<std::int64_t> writeLeague() {
        // A league with this name that is NOT this imported league (e.g. typed in by
        // hand) would violate UNIQUE(name). Hand-made data is never changed: fail.
        const auto clash = co_await tx_->execSqlCoro(
            "SELECT 1 FROM league WHERE name = $1 "
            "AND (external_source IS DISTINCT FROM $2 OR external_id IS DISTINCT FROM $3)",
            season_.leagueName, season_.source, season_.leagueExternalId);
        if (!clash.empty()) {
            throw ImportConflict("another league named '" + season_.leagueName +
                                 "' already exists");
        }
        const auto league = co_await upsert(
            tx_,
            {.table = "league", .source = season_.source, .externalId = season_.leagueExternalId},
            "INSERT INTO league (name, external_source, external_id) VALUES ($1, $2, $3) "
            "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
            "DO UPDATE SET name = EXCLUDED.name WHERE league.name IS DISTINCT FROM EXCLUDED.name "
            "RETURNING id, (xmax = 0) AS inserted",
            season_.leagueName, season_.source, season_.leagueExternalId);
        count(result_.counts.league, league.change);
        co_return league.id;
    }

    drogon::Task<std::int64_t> writeSeason(std::int64_t leagueId) {
        // Dates and status follow from the matches. relegation_spots is a local setting:
        // set on insert (default), never overwritten.
        auto first = std::chrono::floor<std::chrono::days>(season_.matches.front().kickoff);
        auto last = first;
        bool anyFinished = false;
        bool allFinished = true;
        for (const auto& match : season_.matches) {
            const auto day = std::chrono::floor<std::chrono::days>(match.kickoff);
            first = std::min(first, day);
            last = std::max(last, day);
            anyFinished = anyFinished || match.finished;
            allFinished = allFinished && match.finished;
        }
        if (last <= first) {
            last = first + std::chrono::days{1};  // CHECK (end_date > start_date)
        }
        std::string status = "PLANNED";
        if (allFinished) {
            status = "FINISHED";
        } else if (anyFinished) {
            status = "RUNNING";
        }
        const auto name = seasonName(season_.seasonYear);

        const auto clash = co_await tx_->execSqlCoro(
            "SELECT 1 FROM season WHERE league_id = $1 AND name = $2 "
            "AND (external_source IS DISTINCT FROM $3 OR external_id IS DISTINCT FROM $4)",
            leagueId, name, season_.source, season_.seasonExternalId);
        if (!clash.empty()) {
            throw ImportConflict("another season '" + name + "' already exists in this league");
        }
        const auto season = co_await upsert(
            tx_,
            {.table = "season", .source = season_.source, .externalId = season_.seasonExternalId},
            "INSERT INTO season (league_id, name, start_date, end_date, status, external_source, "
            "external_id) "
            "VALUES ($1, $2, $3::date, $4::date, $5, $6, $7) "
            "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
            "DO UPDATE SET league_id = EXCLUDED.league_id, name = EXCLUDED.name, "
            "  start_date = EXCLUDED.start_date, end_date = EXCLUDED.end_date, status = "
            "EXCLUDED.status "
            "WHERE (season.league_id, season.name, season.start_date, season.end_date, "
            "season.status) "
            "  IS DISTINCT FROM "
            "  (EXCLUDED.league_id, EXCLUDED.name, EXCLUDED.start_date, EXCLUDED.end_date, "
            "EXCLUDED.status) "
            "RETURNING id, (xmax = 0) AS inserted",
            leagueId, name, isoDate(first), isoDate(last), status, season_.source,
            season_.seasonExternalId);
        count(result_.counts.season, season.change);
        co_return season.id;
    }

    drogon::Task<void> writeTeams() {
        // Sorted by external id: the same data is always written in the same order
        // (reproducible ids, and a consistent lock order should the global lock ever go)
        auto teams = season_.teams;
        std::ranges::sort(teams, {}, &ExternalTeam::externalId);
        for (const auto& team : teams) {
            // Club of the same name: reused if it exists (also a hand-made one), else created
            co_await tx_->execSqlCoro(
                "INSERT INTO club (name) VALUES ($1) ON CONFLICT (name) DO NOTHING", team.name);
            const auto club =
                co_await tx_->execSqlCoro("SELECT id FROM club WHERE name = $1", team.name);
            const auto clubId = club.at(0)["id"].as<std::int64_t>();

            // A HAND-MADE team with this club and name would violate UNIQUE (club_id, name).
            // We never take over hand-made rows: skip this team (and its matches).
            const auto handMade = co_await tx_->execSqlCoro(
                "SELECT 1 FROM team WHERE club_id = $1 AND name = $2 AND external_source IS NULL",
                clubId, team.name);
            if (!handMade.empty()) {
                result_.issues.push_back(
                    {team.externalId, "a hand-made team '" + team.name + "' already exists"});
                continue;
            }
            const auto stored = co_await upsert(
                tx_, {.table = "team", .source = season_.source, .externalId = team.externalId},
                "INSERT INTO team (club_id, name, external_source, external_id) VALUES ($1, $2, "
                "$3, $4) "
                "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
                "DO UPDATE SET name = EXCLUDED.name WHERE team.name IS DISTINCT FROM EXCLUDED.name "
                "RETURNING id, (xmax = 0) AS inserted",
                clubId, team.name, season_.source, team.externalId);
            count(result_.counts.teams, stored.change);
            teamIds_[team.externalId] = stored.id;
            co_await tx_->execSqlCoro(
                "INSERT INTO season_team (season_id, team_id) VALUES ($1, $2) ON CONFLICT DO "
                "NOTHING",
                result_.seasonId, stored.id);
        }
    }

    drogon::Task<void> writePlayers() {
        // OpenLigaDB has one name string per player ("F. Wirtz") -> last_name.
        // std::map: unique and sorted; the last spelling wins.
        std::map<std::string, std::string> players;
        for (const auto& match : season_.matches) {
            for (const auto& goal : match.goals) {
                players[goal.playerExternalId] = goal.playerName;
            }
        }
        for (const auto& [externalId, name] : players) {
            const auto stored = co_await upsert(
                tx_, {.table = "player", .source = season_.source, .externalId = externalId},
                "INSERT INTO player (first_name, last_name, external_source, external_id) "
                "VALUES ('', $1, $2, $3) "
                "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
                "DO UPDATE SET last_name = EXCLUDED.last_name "
                "WHERE player.last_name IS DISTINCT FROM EXCLUDED.last_name "
                "RETURNING id, (xmax = 0) AS inserted",
                name, season_.source, externalId);
            count(result_.counts.players, stored.change);
            playerIds_[externalId] = stored.id;
        }
    }

    drogon::Task<void> writeMatches() {
        auto matches = season_.matches;
        std::ranges::sort(matches, {}, &ExternalMatch::externalId);
        for (const auto& match : matches) {
            const auto home = teamIds_.find(match.homeTeamExternalId);
            const auto away = teamIds_.find(match.awayTeamExternalId);
            if (home == teamIds_.end() || away == teamIds_.end()) {
                result_.issues.push_back(
                    {match.externalId, "a team of this match could not be imported"});
                continue;
            }
            // NULLIF(-1): "no score" without needing NULL parameters (not portable in Drogon)
            const int homeGoals = match.homeGoals.value_or(-1);
            const int awayGoals = match.awayGoals.value_or(-1);
            const auto kickoff =
                static_cast<std::int64_t>(match.kickoff.time_since_epoch().count());
            const auto stored = co_await upsert(
                tx_, {.table = "match", .source = season_.source, .externalId = match.externalId},
                "INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at, "
                "status, "
                "                   home_goals, away_goals, external_source, external_id) "
                "VALUES ($1, $2::int, $3, $4, to_timestamp($5::bigint), $6, "
                "        NULLIF($7::int, -1), NULLIF($8::int, -1), $9, $10) "
                "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
                "DO UPDATE SET season_id = EXCLUDED.season_id, matchday = EXCLUDED.matchday, "
                "  home_team_id = EXCLUDED.home_team_id, away_team_id = EXCLUDED.away_team_id, "
                "  kickoff_at = EXCLUDED.kickoff_at, status = EXCLUDED.status, "
                "  home_goals = EXCLUDED.home_goals, away_goals = EXCLUDED.away_goals "
                "WHERE (match.season_id, match.matchday, match.home_team_id, match.away_team_id, "
                "       match.kickoff_at, match.status, match.home_goals, match.away_goals) "
                "  IS DISTINCT FROM "
                "      (EXCLUDED.season_id, EXCLUDED.matchday, EXCLUDED.home_team_id, "
                "EXCLUDED.away_team_id, "
                "       EXCLUDED.kickoff_at, EXCLUDED.status, EXCLUDED.home_goals, "
                "EXCLUDED.away_goals) "
                "RETURNING id, (xmax = 0) AS inserted",
                result_.seasonId, match.matchday, home->second, away->second, kickoff,
                std::string(match.finished ? "FINISHED" : "SCHEDULED"), homeGoals, awayGoals,
                season_.source, match.externalId);
            count(result_.counts.matches, stored.change);
            if (match.goalsComplete) {
                co_await writeGoals(stored.id, match);
            }
        }
    }

    // By value: a coroutine may outlive the caller's variables (Phase 7 lesson)
    drogon::Task<void> writeGoals(std::int64_t matchId, ExternalMatch match) {
        std::string keep = "{";  // PostgreSQL array literal of the ids the source still lists
        for (const auto& goal : match.goals) {
            const auto team = teamIds_.find(goal.playerTeamExternalId);
            const auto player = playerIds_.find(goal.playerExternalId);
            if (team == teamIds_.end() || player == playerIds_.end()) {
                // The parser guarantees this cannot happen. If it does, the data is not
                // what we think it is: stop, and let the transaction roll back.
                throw ImportConflict("goal " + goal.externalId +
                                     " refers to an unknown team or player");
            }
            const auto stored = co_await upsert(
                tx_,
                {.table = "match_event", .source = season_.source, .externalId = goal.externalId},
                "INSERT INTO match_event (match_id, player_id, team_id, type, minute, "
                "external_source, external_id) "
                "VALUES ($1, $2, $3, $4, $5::int, $6, $7) "
                "ON CONFLICT (external_source, external_id) WHERE external_source IS NOT NULL "
                "DO UPDATE SET match_id = EXCLUDED.match_id, player_id = EXCLUDED.player_id, "
                "  team_id = EXCLUDED.team_id, type = EXCLUDED.type, minute = EXCLUDED.minute "
                "WHERE (match_event.match_id, match_event.player_id, match_event.team_id, "
                "match_event.type, "
                "       match_event.minute) IS DISTINCT FROM "
                "      (EXCLUDED.match_id, EXCLUDED.player_id, EXCLUDED.team_id, EXCLUDED.type, "
                "EXCLUDED.minute) "
                "RETURNING id, (xmax = 0) AS inserted",
                matchId, player->second, team->second,
                std::string(goal.ownGoal ? "OWN_GOAL" : "GOAL"), goal.minute, season_.source,
                goal.externalId);
            count(result_.counts.goals, stored.change);
            keep += (keep.size() > 1 ? "," : "") + goal.externalId;  // ids are digits only (parser)
        }
        keep += "}";
        // Imported goals of this match that the source no longer lists (disallowed,
        // corrected). Hand-made events (external_source NULL) are never deleted.
        const auto removed = co_await tx_->execSqlCoro(
            "DELETE FROM match_event WHERE match_id = $1 AND external_source = $2 "
            "AND NOT (external_id = ANY ($3::text[]))",
            matchId, season_.source, keep);
        result_.counts.goalsRemoved += static_cast<int>(removed.affectedRows());
    }

    TransactionPtr tx_;
    ExternalSeason season_;
    ApplyResult result_;
    std::map<std::string, std::int64_t> teamIds_;    // external id -> our id
    std::map<std::string, std::int64_t> playerIds_;  // external id -> our id
};

constexpr const char* kRunColumns =
    "SELECT id, source, league_shortcut, season_year, dry_run, status, started_by_user_id, "
    "  to_char(started_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS started_at, "
    "  to_char(finished_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS finished_at, "
    "  created_count, updated_count, unchanged_count, skipped_count, error "
    "FROM import_run ";

ImportRunRecord toRecord(const drogon::orm::Row& row) {
    ImportRunRecord run;
    run.id = row["id"].as<std::int64_t>();
    run.source = row["source"].as<std::string>();
    run.leagueShortcut = row["league_shortcut"].as<std::string>();
    run.seasonYear = row["season_year"].as<int>();
    run.dryRun = row["dry_run"].as<bool>();
    run.status = row["status"].as<std::string>();
    if (!row["started_by_user_id"].isNull()) {
        run.startedByUserId = row["started_by_user_id"].as<std::int64_t>();
    }
    run.startedAt = row["started_at"].as<std::string>();
    if (!row["finished_at"].isNull()) {
        run.finishedAt = row["finished_at"].as<std::string>();
    }
    run.created = row["created_count"].as<int>();
    run.updated = row["updated_count"].as<int>();
    run.unchanged = row["unchanged_count"].as<int>();
    run.skipped = row["skipped_count"].as<int>();
    if (!row["error"].isNull()) {
        run.error = row["error"].as<std::string>();
    }
    return run;
}

}  // namespace

drogon::Task<std::optional<ImportRunRecord>> ImportRepository::findRun(std::int64_t runId) const {
    const auto rows = co_await db_->execSqlCoro(std::string(kRunColumns) + "WHERE id = $1", runId);
    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return toRecord(rows[0]);
}

drogon::Task<std::vector<ImportRunRecord>> ImportRepository::recentRuns(int limit) const {
    const auto rows = co_await db_->execSqlCoro(
        std::string(kRunColumns) + "ORDER BY started_at DESC, id DESC LIMIT $1::int", limit);
    std::vector<ImportRunRecord> runs;
    runs.reserve(rows.size());
    for (const auto& row : rows) {
        runs.push_back(toRecord(row));
    }
    co_return runs;
}

drogon::Task<std::vector<ImportIssue>> ImportRepository::issuesOf(std::int64_t runId,
                                                                  int limit) const {
    const auto rows = co_await db_->execSqlCoro(
        "SELECT COALESCE(external_id, '') AS external_id, reason FROM import_issue "
        "WHERE run_id = $1 ORDER BY id LIMIT $2::int",
        runId, limit);
    std::vector<ImportIssue> issues;
    issues.reserve(rows.size());
    for (const auto& row : rows) {
        issues.push_back({row["external_id"].as<std::string>(), row["reason"].as<std::string>()});
    }
    co_return issues;
}

drogon::Task<long long> ImportRepository::runningCount(std::chrono::minutes staleAfter) const {
    const auto rows = co_await db_->execSqlCoro(
        "SELECT count(*) AS n FROM import_run WHERE status = 'RUNNING' "
        "AND started_at >= now() - make_interval(mins => $1::int)",
        static_cast<int>(staleAfter.count()));
    co_return rows[0]["n"].as<long long>();
}

int ImportCounts::created() const {
    return league.created + season.created + teams.created + players.created + matches.created +
           goals.created;
}

int ImportCounts::updated() const {
    return league.updated + season.updated + teams.updated + players.updated + matches.updated +
           goals.updated + goalsRemoved;
}

int ImportCounts::unchanged() const {
    return league.unchanged + season.unchanged + teams.unchanged + players.unchanged +
           matches.unchanged + goals.unchanged;
}

ImportRepository::ImportRepository(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

drogon::Task<std::optional<std::int64_t>> ImportRepository::startRun(
    RunKey key, bool dryRun, std::optional<std::int64_t> startedByUserId,
    std::chrono::minutes staleAfter) const {
    co_await db_->execSqlCoro(
        "UPDATE import_run SET status = 'FAILED', finished_at = now(), "
        "  error = 'interrupted: the server stopped while this import was running' "
        "WHERE status = 'RUNNING' AND source = $1 AND league_shortcut = $2 AND season_year = "
        "$3::int "
        "  AND started_at < now() - make_interval(mins => $4::int)",
        key.source, key.leagueShortcut, key.seasonYear, static_cast<int>(staleAfter.count()));

    // ON CONFLICT ... DO NOTHING on the partial index "one RUNNING per key": no row back
    // = another import is running. No error handling needed, and atomic: two requests
    // at the same moment cannot both get a row.
    // NULLIF(-1): no user (CLI) without needing a NULL parameter.
    const auto inserted = co_await db_->execSqlCoro(
        "INSERT INTO import_run (source, league_shortcut, season_year, dry_run, "
        "started_by_user_id) "
        "VALUES ($1, $2, $3::int, $4, NULLIF($5::bigint, -1)) "
        "ON CONFLICT (source, league_shortcut, season_year) WHERE status = 'RUNNING' DO NOTHING "
        "RETURNING id",
        key.source, key.leagueShortcut, key.seasonYear, dryRun, startedByUserId.value_or(-1));
    if (inserted.empty()) {
        co_return std::nullopt;
    }
    co_return inserted[0]["id"].as<std::int64_t>();
}

drogon::Task<ApplyResult> ImportRepository::apply(ExternalSeason season, bool dryRun) const {
    if (season.matches.empty()) {
        throw ImportConflict("nothing to import");
    }
    auto tx = co_await db_->newTransactionCoro();
    std::optional<ApplyResult> result;
    try {
        result = co_await SeasonWriter(tx, std::move(season)).write();
    } catch (const drogon::orm::DrogonDbException&) {
        throw;  // a failed SQL statement: Drogon has ALREADY rolled the transaction back
    } catch (...) {
        // IMPORTANT: a Drogon transaction COMMITS when its last owner goes away, also when
        // OUR code threw. Without this line a half-written import would be committed
        // (proven by OwnErrorMidwayRollsBackEverything failing without it).
        tx->rollback();
        throw;
    }
    if (dryRun) {
        tx->rollback();  // everything was executed and counted; now undo it
    } else {
        co_await repository::commit(std::move(tx));
    }
    co_return std::move(*result);
}

drogon::Task<void> ImportRepository::finishRun(std::int64_t runId, RunOutcome outcome) const {
    auto tx = co_await db_->newTransactionCoro();
    const auto& counts = outcome.counts;
    co_await tx->execSqlCoro(
        "UPDATE import_run SET status = $2, finished_at = now(), created_count = $3::int, "
        "  updated_count = $4::int, unchanged_count = $5::int, skipped_count = $6::int, "
        "  error = NULLIF($7, '') "
        "WHERE id = $1 AND status = 'RUNNING'",
        runId, std::string(outcome.status == RunStatus::Succeeded ? "SUCCEEDED" : "FAILED"),
        counts.created(), counts.updated(), counts.unchanged(),
        static_cast<int>(outcome.issues.size()), truncateUtf8(outcome.error, 2'000));

    const auto stored = std::min(outcome.issues.size(), kMaxStoredIssues);
    for (std::size_t i = 0; i < stored; ++i) {
        const auto& issue = outcome.issues[i];
        co_await tx->execSqlCoro(
            "INSERT INTO import_issue (run_id, external_id, reason) VALUES ($1, NULLIF($2, ''), "
            "$3)",
            runId, truncateUtf8(issue.externalId, 100), truncateUtf8(issue.reason, 500));
    }
    if (outcome.issues.size() > stored) {
        co_await tx->execSqlCoro("INSERT INTO import_issue (run_id, reason) VALUES ($1, $2)", runId,
                                 "... and " + std::to_string(outcome.issues.size() - stored) +
                                     " more issues (not stored)");
    }
    co_await repository::commit(std::move(tx));
}

}  // namespace matchday::importer
