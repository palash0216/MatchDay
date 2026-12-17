#!/usr/bin/env bash
# Builds with coverage instrumentation, runs ALL tests, writes an HTML report.
#
# Usage (from backend/):   ./scripts/coverage.sh
# Needs: gcovr (pipx install gcovr), and for the integration part the test
#        database (docker compose up -d; MATCHDAY_TEST_DATABASE_URL from ../.env).
# Without the database, only the unit tests count -> much lower numbers.
set -euo pipefail

cd "$(dirname "$0")/.."            # always run from backend/, wherever it was called
BUILD=build/coverage
REPORT=$BUILD/report

if [[ -f ../.env ]]; then
    set -a; source ../.env; set +a
fi

cmake --preset coverage
cmake --build --preset coverage -j 2

# Old counters would add up across runs -> start from zero
find "$BUILD" -name '*.gcda' -delete

ctest --preset coverage

mkdir -p "$REPORT"
# --root: paths relative to backend/; --filter: only our code (not tests, not
# vcpkg libraries); --exclude-throw-branches: don't count the hidden branches
# the compiler adds for every possible exception
gcovr --root . --filter 'src/' --exclude 'src/main.cpp' --exclude 'src/tools/' \
      --exclude-throw-branches --exclude-unreachable-branches \
      --html-details "$REPORT/index.html" \
      --txt "$REPORT/summary.txt" --txt-summary \
      "$BUILD"

echo
echo "Report: $(pwd)/$REPORT/index.html"
