# Data import

Importing fixtures and results from external sources. Design and alternatives:
[ADR 0003](adr/0003-external-data-import.md). Started in Phase 8 step 1 (#74);
usage and failure handling are completed in step 6 (#79).

## Source: OpenLigaDB

Base URL `https://api.openligadb.de` (fixed in configuration, never from user input).

| Endpoint | Used for |
|---|---|
| `GET /getmatchdata/{league}/{season}` | all matches of a season |
| `GET /getmatchdata/{league}/{season}/{matchday}` | one matchday |
| `GET /getavailableteams/{league}/{season}` | teams of a season |

`{league}` is a shortcut such as `bl1` (1. Bundesliga), `bl2`, `bl3`;
`{season}` is the year the season starts (2024 = 2024/25).

## Field mapping

### League and season

| OpenLigaDB | Matchday | Notes |
|---|---|---|
| `leagueShortcut` (`bl1`) | `league.external_id` | source = `openligadb` |
| `leagueName` (`1. Fußball-Bundesliga 2024/2025`) | `league.name` | season suffix removed |
| `leagueId` (`4741`) | `season.external_id` | OpenLigaDB has one league id per season |
| `leagueSeason` (`2024`) | `season.name` = `2024/25` | start/end date from the first/last match |

### Teams

| OpenLigaDB | Matchday | Notes |
|---|---|---|
| `teamId` | `team.external_id` | |
| `teamName` (`FC Bayern München`) | `club.name` and `team.name` | club found by name or created |
| `shortName`, `teamIconUrl`, `teamGroupName` | — | not imported |

### Matches

| OpenLigaDB | Matchday | Notes |
|---|---|---|
| `matchID` | `match.external_id` | |
| `group.groupOrderID` | `match.matchday` | must be ≥ 1 |
| `team1.teamId` / `team2.teamId` | `home_team_id` / `away_team_id` | must differ |
| `matchDateTimeUTC` | `kickoff_at` | **not** `matchDateTime` (local time, no offset) |
| `matchIsFinished` | `status` FINISHED / SCHEDULED | |
| `matchResults[]` with `resultTypeID = 2` | `home_goals` / `away_goals` | 2 = full time ("Endergebnis"), 1 = half time |
| `location`, `numberOfViewers`, `lastUpdateDateTime` | — | not imported |

### Goals

| OpenLigaDB | Matchday | Notes |
|---|---|---|
| `goalID` | `match_event.external_id` | |
| `goalGetterID` / `goalGetterName` | `player.external_id` / `player.last_name` | name is one string, `first_name` empty |
| `matchMinute` | `match_event.minute` | must be 1–130; missing → goal skipped |
| `isOwnGoal` | type `OWN_GOAL` / `GOAL` | |
| `scoringTeamId` | → `team_id` | Must be one of the two teams. **Cross-checked** with `scoreTeam1`/`scoreTeam2`: exactly one score must go up by one compared to the previous goal, and it must be that team's (own goals: the team credited with the goal). Mismatch → goal skipped with an `import_issue`. Older OpenLigaDB data has no `scoringTeamId`; then the score change alone decides. |
| `matchMinute` + `isOvertime` + `comment` | → `minute` | Stoppage time comes as minute 90 (or 45) with `isOvertime: true` and `comment: "+11"`. We store the base minute (90); the added minutes are not stored. |

## HTTP client (#75)

`importer::SafeHttpClient` is the only code that talks to OpenLigaDB.

| Concern | Rule |
|---|---|
| Where | Base URL fixed in code (`kOpenLigaDbBaseUrl`). Requests choose league and season, never the host. Path allow-list: `/`, letters, digits, `-`, `_`; max 200 chars. No `.`, `%`, `?`, `#`, `@`, `:`, spaces, no `//`. |
| Redirects | Not followed. A 3xx is an error (a redirect could point anywhere, e.g. a cloud metadata address). |
| Timeout | 10 s per attempt. After any failed attempt the connection is replaced (otherwise Drogon queues the retry behind the timed-out request). |
| Retries | 3 attempts in total, only for timeouts, network errors and 429/500/502/503/504. Backoff 500 ms → 1 s → … max 8 s, each wait random in [cap/2, cap] (jitter). |
| Retry-After | Obeyed (seconds form). Longer than 60 s → give up instead of blocking the import. HTTP-date form → normal backoff. |
| Response | Must be 200, `Content-Type` containing `json`, at most 4 MiB (a season is ~1.5 MiB). |
| Identity | `User-Agent: Matchday/0.6 (+https://github.com/palash0216/MatchDay)`, `Accept: application/json`, no cookies. |
| Threads | Blocking, with its own event loop thread. Never call it from a Drogon I/O thread; the import runs in the background (#78). |

**Known limit:** Drogon's client reads the whole body before we can check its size.
The 4 MiB check protects everything after the client; the timeout bounds how much a
hostile server could send. Acceptable because the host is fixed.

## Validation rules (step 3, #76)

A match is **skipped** (recorded in `import_issue`) if: ids missing or not positive,
home team = away team, matchday < 1, kickoff missing or outside the season ± 1 year,
negative or absurd goals (> 30), finished without a full-time result, a team not in
the season. The **whole response is rejected** if it is not a JSON array or larger
than the configured limit.

## Recorded test data

Real responses live in `backend/tests/data/openligadb/`. They are recorded once and
never change, so tests are repeatable and need no internet. See the README there.
