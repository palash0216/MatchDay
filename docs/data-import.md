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

## Validation rules (#76)

Everything from OpenLigaDB is **untrusted input**. `importer::OpenLigaDbParser` checks
it before anything reaches the database. Three levels:

**The whole response is rejected** (`InvalidSourceData`, import fails, nothing written):
- not valid JSON in strict mode: no comments, no trailing data, **no duplicate keys**
  (parsers disagree on which value wins), nesting deeper than 20
- not a JSON array; more than 64 teams or 2000 matches
- no matches at all (e.g. unknown league) or no usable team
- matches from **different OpenLigaDB leagueIds** in one response (mixed-up response;
  letting the first match decide would let one bad record discard all good ones)
- league shortcut not `^[a-z0-9]{1,20}$` or season not 1963–2100 (checked before a URL
  is built)

**A team is skipped** (`import_issue`): no positive integer `teamId`, duplicate `teamId`
(first one wins), invalid name. Matches with a skipped team are skipped too.

**A match is skipped** (`import_issue`): no positive integer `matchID`, duplicate id,
other league or season, `leagueId` missing, matchday not 1–100, `matchDateTimeUTC`
missing or not exactly `YYYY-MM-DDTHH:MM:SSZ` (or an impossible date), kickoff year
outside season −1 … +2, a team id missing, home = away, team not in the team list,
home/away pairing already in the season, `matchIsFinished` not a boolean, finished
without a full-time result (`resultTypeID` 2) with scores 0–30.

**Goals are all or nothing per match.** The match and its result are imported, but its
goals only if the whole list is valid. The list is first **sorted by total score**
(OpenLigaDB sorts by minute, and stoppage time like 45+3 is stored as minute 48, after
a goal in minute 46). Then each goal needs an id (unique across the season), scores
0–30 that go up by exactly one for one team, `isOwnGoal`, minute 1–130, scorer id and
a valid name, and `scoringTeamId` (if present) agreeing with the score change. The final
score of the list must equal the result. Otherwise: one issue
`goals not imported: <reason>`. A half-imported goal list would show wrong scorer
tables with nothing pointing at missing data.

An entry that **does not change the score** is not a goal (a disallowed goal left in
the list). It is ignored, the rest of the list is still accepted, and an issue
`goal N ignored: …` records it.

**Names** (teams, players): trimmed, 1–100 bytes, valid UTF-8 (no overlong encodings,
no surrogates, nothing above U+10FFFF) and no control characters (newlines could fake
log lines, escape sequences could mess with terminals).

**Unfinished matches** are imported as SCHEDULED without score or goals, even if
OpenLigaDB already has a live score; the next import takes the final state.

Numbers must be JSON integers: `"72214"` (text) or `1.5` are not ids.

## Writing to the database (#77)

`importer::Importer` runs an import; `importer::ImportRepository` holds all its SQL.

1. **`begin()`** inserts an `import_run` row (RUNNING). `ON CONFLICT DO NOTHING` on the
   partial index "one RUNNING per source + league + season": no row back = already
   running (`ImportAlreadyRunning`). A RUNNING row older than 30 minutes is first marked
   FAILED ("interrupted"), so a crashed server cannot block imports forever.
2. **Fetch** from the source, *outside* any transaction: database locks are never held
   while waiting for the network.
3. **Write** everything in ONE transaction:
   - `pg_advisory_xact_lock`: imports write one at a time (see below)
   - league → season → clubs/teams (+ `season_team`) → players → matches → goals,
     each an upsert by `(external_source, external_id)`:
     `INSERT … ON CONFLICT … DO UPDATE … WHERE (old) IS DISTINCT FROM (new) RETURNING id, (xmax = 0) AS inserted`
     → counted as created / updated / unchanged
   - goals of a match the source no longer lists are deleted (only imported ones, only
     if the source's goal list for that match was accepted)
   - **dry run**: everything is executed and counted, then rolled back
4. **`finishRun()`**: SUCCEEDED/FAILED, counts, error (max 2000 bytes, cut at a UTF-8
   character boundary), issues (max 1000 rows + one "… and N more").

`complete()` never throws: every failure (network, invalid data, conflict, database)
ends as FAILED with the error text, and nothing of the season is written.

| Rule | Why |
|---|---|
| Hand-made rows (`external_source IS NULL`) are never changed or deleted | the ADR promise |
| A club with the team's name is reused (also a hand-made one), otherwise created | clubs have no external id |
| A hand-made team with the same club and name → that team and its matches are skipped (issue) | `UNIQUE(club_id, name)` would collide; we do not take over hand-made rows |
| A league/season with the same name that is not this import's → import FAILED | same, but without them nothing makes sense |
| `relegation_spots` is set on insert only | a local setting, not from the source |
| Season dates = first/last kickoff day (UTC), status from the matches | OpenLigaDB has no season dates |
| Players: OpenLigaDB name → `last_name`, `first_name` empty | one name string per player |
| An import never deletes teams, players, matches or seasons | only goals the source withdrew |

**Explicit rollback.** A Drogon transaction commits when its last owner goes away,
also when our own code threw. A failed SQL statement rolls back by itself, but our
exceptions do not: `apply()` calls `rollback()` for them. Without it, a half-written
import would be committed (`OwnErrorMidwayRollsBackEverything` fails).

**Why imports write one at a time.** `ON CONFLICT` only covers the index it names. Two
imports creating the same league at the same moment collided on the *other* unique index
(`league.name`) and one failed: `TwoSeasonsSharingTeamsCanBeImportedAtTheSameTime`
failed about 1 run in 10. A transaction-level advisory lock serializes the write phase
(seconds); fetching still runs in parallel.

## Starting an import (#78)

**API** (ADMIN only):

```http
POST /api/v1/imports
{"league": "bl1", "season": 2024, "dryRun": false}

202 Accepted
Location: /api/v1/imports/17
{"id": 17, "status": "RUNNING", "league": "bl1", "season": 2024, "dryRun": false,
 "startedBy": 1, "startedAt": "2026-12-22T09:00:00Z", "finishedAt": null,
 "counts": {"created": 0, "updated": 0, "unchanged": 0, "skipped": 0}, "error": null}
```

Then poll `GET /api/v1/imports/17` until `status` is `SUCCEEDED` or `FAILED`; it adds
the first 100 `issues`. `GET /api/v1/imports` lists the 20 most recent runs.

| Answer | When |
|---|---|
| 202 | accepted; the work runs on the server's import thread |
| 400 | body not `{"league": <shortcut>, "season": <1963-2100>, "dryRun": <bool, optional>}` |
| 409 `import-already-running` | the same league + season is running |
| 429 `import-queue-full` + `Retry-After: 60` | 3 imports already running or waiting |

Why 202 and polling: an import takes seconds (network + ~1000 upserts for a full
season). Holding the HTTP request open that long ties up a connection, runs into
proxy timeouts and gives the client no way to look again after a disconnect.

Why one import thread: the import is blocking code (network, `sync_wait` on the
database), so it must never run on Drogon's I/O threads. One thread also means queued
imports simply run one after another. The limit of 3 keeps that queue short (a queued
run older than 30 minutes would count as stale).

**Command line** (no server needed, same code, `started_by_user_id` NULL):

```bash
matchday-admin import --league bl1 --season 2024 --dry-run
matchday-admin import --league bl1 --season 2024
```

Prints the counts per kind and up to 20 skipped records; exit code 1 on failure.

**Tests** never call OpenLigaDB: the test server gets a `TestImportSource` (recorded
data) through `app::ImportConfig`. It can be held at a gate, so tests can check what
happens *while* an import runs (409, queue limit).

## What the real 2024/25 season taught us (#79)

The first real import (#78): 1565 records, re-import 0 changed; but the goal lists of
**15 of 306 matches** were rejected. One match per cause was recorded
(`tests/data/openligadb/match-*.json`) and became a contract test:

| Match | OpenLigaDB sends | Decision |
|---|---|---|
| 72387 Bayern 4-3 Kiel | goals ordered by minute; Kane's 45+3 stored as minute 48, after his 46' goal → 3-0 before 2-0 | **our bug**: the array order is no promise → sort by total score |
| 72262 Heidenheim 0-1 Leipzig | extra entry "Sesko, 0-0, no minute, no team" (disallowed goal) | **our bug**: an entry that does not change the score is ignored (with an issue) |
| 72343 Frankfurt 1-3 Mainz, 72344 Hoffenheim 1-2 Gladbach | `goalGetterID: 0`, empty name, minute `null`: never entered | **correctly rejected**: `match_event.player_id` and `minute` are NOT NULL, and part of a list would not add up. Clearer reason: "scorer and minute not entered in OpenLigaDB" |

Thanks to idempotency, the next import adds exactly the goals that are now accepted
(`ALaterImportAddsGoalsThatWereRejectedBefore`), and goals OpenLigaDB fills in later
arrive the same way.

**Live smoke test** (not part of `ctest`, needs the internet):

```bash
./build/debug/tests/matchday_live_tests           # HTTPS, teams, a matchday, the whole season
./build/debug/matchday-admin import --league bl1 --season 2024 --dry-run
```

**Known gap for deployment:** the server and the CLI do not check the schema version.
The dev database was still on V002 when the CLI first ran (`relation "import_run" does
not exist`). Planned with the container/Kubernetes phases: migrations as their own
step before the server starts, and a startup check that refuses an outdated schema.

## Recorded test data

Real responses live in `backend/tests/data/openligadb/`. They are recorded once and
never change, so tests are repeatable and need no internet. See the README there.
