# Testing

How Matchday is tested, what each kind of test covers, and how to run and extend it.

## Test pyramid

```
                 ┌───────────────────────┐
                 │  API tests (22)        │  real server in the test process,
                 │  tests/integration/    │  HTTP requests, Problem JSON
                 │  ApiTest.cpp           │
              ┌──┴───────────────────────┴──┐
              │  Integration tests (42)       │  real PostgreSQL (matchday_test):
              │  tests/integration/           │  migrator, repositories, SQL,
              │                               │  transactions, locking
           ┌──┴───────────────────────────────┴──┐
           │  Unit tests (111)                     │  pure C++ domain logic:
           │  tests/domain/, tests/db/             │  league table, fixtures, Elo,
           │                                       │  goal model, random, simulator
           └───────────────────────────────────────┘
```

Many fast unit tests at the bottom, fewer slower tests at the top. Each level
tests what the level below cannot:

| Level | Runs in | Needs | Catches |
|---|---|---|---|
| Unit | ~1 s | nothing | logic errors, edge cases, algorithm properties |
| Integration | ~3 s | PostgreSQL | wrong SQL, type mismatches, transactions, locking, time zones |
| API | ~3 s | PostgreSQL | routing, status codes, JSON shape, error format, wiring |

### Frontend

The frontend has its own three levels — component tests (Vitest, jsdom, fake API),
end-to-end tests (Playwright, real browser, real backend) and axe accessibility
checks. See [frontend.md](frontend.md#tests) and
[frontend/e2e/README.md](../frontend/e2e/README.md). The e2e tests found three bugs
that every unit test missed (#89 logout, #90 stale history and bars in the wrong
column).

## Running the tests

```bash
cd backend
set -a; source ../.env; set +a          # MATCHDAY_TEST_DATABASE_URL
docker compose up -d                    # from the repo root, for integration/API tests

ctest --preset unit                     # unit tests only, no Docker needed
ctest --preset integration              # integration + API tests
ctest --preset debug                    # everything

# One test binary directly (more output, gtest options)
./build/debug/tests/matchday_integration_tests --gtest_filter='ApiTest.*'
./build/debug/tests/matchday_integration_tests --gtest_shuffle --gtest_repeat=20
```

Without `MATCHDAY_TEST_DATABASE_URL`, integration tests are reported as
**skipped** (with the reason), never as passed.

On WSL with little memory, build with `-j 2` (each Drogon file needs ~1 GB).

## The test database

- Database `matchday_test` in the same Postgres container, created by
  `backend/db/init/01-create-test-database.sql` on a new volume.
  For an existing volume: `docker compose exec db psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -c "CREATE DATABASE matchday_test;"`
- **Safety:** the tests refuse any database whose name does not end in `_test`,
  because they delete all data.
- Migrations are applied once per test run.
- Before **every** test, all tables are truncated (table list read from
  PostgreSQL, so new tables are included automatically).
- Test sessions always run with `TimeZone=UTC` (like the official Postgres
  image), so time-zone bugs cannot hide behind a server configured for Europe/Berlin.

## Writing a new test

**Unit test** (pure logic): add a `TEST()` to the matching file in `tests/domain/`.

**Repository test:**

```cpp
#include "DatabaseTest.hpp"
#include "repository/SeasonRepository.hpp"

class MyRepositoryTest : public DatabaseTest {};   // empty tables, skip without DB

TEST_F(MyRepositoryTest, DoesSomething) {
    const auto season = data().season({.teams = 4});          // builders
    const repository::SeasonRepository seasons(db());
    const auto teams = run(seasons.findTeams(season.seasonId));   // run() = sync_wait
    EXPECT_EQ(teams.size(), 4U);
}
```

**API test:** add a `TEST_F(ApiTest, ...)` in `tests/integration/ApiTest.cpp`;
use `api().get(...)`, `api().postJson(...)`, `api().post(...)` (raw body) and
`expectProblem(response, status)` for errors.

New `.cpp` files must be added to `tests/CMakeLists.txt`.

Rules we follow:

- One behaviour per test; the name says which (`DuplicateClubNameIs409`).
- Arrange / Act / Assert, separated by blank lines.
- Tests create their own data — never rely on seed data or on other tests.
- Regression tests name the bug they protect against in a comment.
- No sleeps to "wait for" results — except to force a race on purpose.

## HTTP tests without the internet

`tests/importer/StubHttpServer` is a tiny HTTP server on `127.0.0.1` with a random
port, written with plain sockets. Tests script its answers (status, headers, body,
delay) and read back the requests it received. The client's sleep function is
injected, so a test with three retries runs in milliseconds and checks the exact
waits. All of this runs in the normal unit tests.

`matchday_live_tests` talks to the real OpenLigaDB and is **not** part of `ctest`.
It checks HTTPS, a matchday, the whole 2024/25 season through client and parser
(306 matches, prints every skipped record) and an unknown league:

```bash
./build/debug/tests/matchday_live_tests
```

## Parser tests with recorded data

`tests/data/openligadb/` holds real OpenLigaDB responses. Contract tests check them
field by field. Parameterized tests (`SkippedMatchTest`, `DroppedGoalsTest`) load the
recording, break exactly one thing and check that exactly that record is skipped with
the right reason. `SurvivesThousandsOfDamagedResponses` cuts and flips bytes of the
real response 3000 times (fixed seed, reproducible): the parser must reject cleanly
or return data that still obeys the database rules, never crash.

## Mutation checks

A test that cannot fail is worthless. For every safety mechanism we removed the
fix once and confirmed that a test fails:

| Removed | Failing test |
|---|---|
| `pg_advisory_lock` in the migrator | `ConcurrentRunnersApplyEachMigrationExactlyOnce` |
| `BEGIN` around a migration | `MigrationAndItsRecordAreCommittedTogether` |
| numeric sort of migrations | `AppliesInNumericOrderNotAlphabetical` |
| checksum comparison | `EditedAppliedMigrationIsRejectedAndNothingElseRuns` |
| `FOR UPDATE` on fixture generation | `ParallelInsertsCreateTheScheduleExactlyOnce` |
| time-zone-aware kickoff arithmetic | `KickoffStaysAtLocalTimeAcrossDaylightSavingChange` |
| `::int` casts on LIMIT/OFFSET | `MatchesArePaginatedWithTotal` |
| awaiting COMMIT (fixtures / simulations) | `…AreVisibleImmediatelyAfterInsertReturns` |
| framework error handler (404/405) | `UnknownUrlIsProblemJson`, `WrongMethodIsProblemJson` |
| partial unique index on running imports | `OnlyOneRunningImportPerLeagueAndSeason` |
| new connection after a failed HTTP attempt | `TimesOutASlowServerAndRetries` |
| strict JSON mode (duplicate keys, trailing data) | `RejectsResponsesThatAreUnusableAsAWhole` |
| catching jsoncpp's exceptions | `RejectsResponsesThatAreUnusableAsAWhole` (jsoncpp throws on deep nesting instead of returning false) |
| overlong UTF-8 check | `CleansNames` |
| goals must add up to the result | `DroppedGoalsTest/LastGoalMissing` |
| `scoringTeamId` cross-check | `DroppedGoalsTest/WrongTeamNamed` |
| kickoff year range | `SkippedMatchTest/KickoffIn1990` |
| pairing once per season | `SkippedMatchTest/PairingTwice` |
| single leagueId per response | `RejectsResponsesThatAreUnusableAsAWhole` |
| invalid team excludes its matches | `BadTeamIsSkippedAndSoAreItsMatches` |
| explicit `rollback()` on our own exceptions | `OwnErrorMidwayRollsBackEverything` |
| `WHERE … IS DISTINCT FROM` in the upserts | `ReimportChangesNothing`, `CorrectionsAreUpdatedInPlace` |
| rollback of a dry run | `DryRunCountsEverythingAndWritesNothing` |
| goals sync only for accepted goal lists | `RejectedGoalListLeavesStoredGoalsAlone` |
| stale RUNNING recovery | `AnImportLeftRunningByACrashDoesNotBlockForever` |
| UTF-8-safe truncation | `LongErrorsAreCutWithoutBreakingUtf8` (only after adding an "x": with 2-byte characters only, byte 2000 was a boundary by luck) |
| import advisory lock | `TwoSeasonsSharingTeamsCanBeImportedAtTheSameTime` (5 rounds; the race showed ~1 in 10) |
| `AdminFilter` on `POST /imports` | `AccessMatrixTest/POST_api_v1_imports` |
| import queue limit (3) | `AtMostThreeImportsRunOrWaitAtTheSameTime` |
| `startedBy` recorded from the token | `AdminStartsAnImportAndPollsUntilItIsDone` |
| goals sorted by score before checking | `GoalsOutOfOrderAreSortedByScore` (recorded match 72387) |
| entries that do not change the score are ignored | `AnEntryThatDoesNotChangeTheScoreIsIgnored` (recorded match 72262) |
| ignored entries are reported, not silent | `AnEntryThatDoesNotChangeTheScoreIsIgnored` |
| `//` rule in the HTTP path check | `RejectsUnsafePathsWithoutSendingAnything` (only after adding `//localhost/admin`: `//evil.example` was already rejected for its `.`) |

Equivalent mutant (no test can fail, and that is fine): removing
`external_source = $2` from the goal DELETE. Hand-made events have `external_id`
NULL, and `NOT (NULL = ANY(…))` is NULL, so they are not deleted either way. The
condition stays, because relying on NULL logic by accident is fragile.

Two findings from this: the rollback test alone did not catch a missing `BEGIN`
(PostgreSQL already runs a multi-statement string as one implicit transaction),
and the DST test passed on a server in Europe/Berlin even with the bug present
(hence the forced UTC sessions).

## Coverage

```bash
cd backend
./scripts/coverage.sh          # needs gcovr: pipx install gcovr
# open build/coverage/report/index.html
```

The script configures the `coverage` preset (`--coverage -O0
-fprofile-update=atomic`), runs all tests and writes an HTML report.
`-fprofile-update=atomic` is required: the simulator and Drogon are
multithreaded, and plain counters race (gcovr reports negative hit counts).

Coverage on 2026-12-22 (386 tests, `main.cpp` and the CLIs excluded):

| Layer | Lines |
|---|---|
| domain | 98.0 % |
| db (migrator) | 99.1 % |
| service | 100 % |
| repository | 95.8 % |
| importer (Phase 8) | 96.9 % |
| security | 92.1 % |
| api | 95.8 % |
| app (wiring, error handler) | 93.8 % |
| **total** | **96.7 %** lines, 89.5 % branches |

(Before Phase 8: 95.3 % lines, 86.5 % branches.)

### Known gaps

- **503 / 500 responses** (`Application.cpp`): need a database outage or an
  unexpected exception during a request. Planned with the CI setup (stop the
  database container during a test).
- **Exceptions thrown inside simulator worker threads**: input is validated
  before the threads start, so this path cannot be reached from the API.
- **`Application::connect`**: tests use the test database's own client.
- **TLS errors in `SafeHttpClient`** (handshake, invalid certificate): need a TLS
  server with a bad certificate; planned with the container setup.
- **`makeOpenLigaDbSource` / the real sleep**: only used by production code and the
  live tests, which are not part of `ctest`.
- **Recording a run outcome fails** (`Importer::complete`): needs the database to
  disappear between the import and its bookkeeping.

Coverage shows which lines ran — not whether the results were checked. The
mutation checks above are the stronger signal.
