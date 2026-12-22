# Recorded OpenLigaDB responses

Real responses from https://api.openligadb.de, saved once and used by the tests
(contract tests): the code is tested against the exact shape the real API returns,
without calling it.

| File | Recorded with |
|---|---|
| `bl1-2024-matchday1.json` | `curl -sS https://api.openligadb.de/getmatchdata/bl1/2024/1` |
| `bl1-2024-teams.json` | `curl -sS https://api.openligadb.de/getavailableteams/bl1/2024` |
| `match-72262.json` | `curl -sS https://api.openligadb.de/getmatchdata/72262` (disallowed goal left in the list) |
| `match-72343.json` | `curl -sS https://api.openligadb.de/getmatchdata/72343` (no scorers, no minutes) |
| `match-72344.json` | `curl -sS https://api.openligadb.de/getmatchdata/72344` (one scorer known, two not; out of order) |
| `match-72387.json` | `curl -sS https://api.openligadb.de/getmatchdata/72387` (goals out of order: 45+3 stored as 48) |

The four `match-*` files were recorded on 2026-12-22 after the first real import
rejected 15 goal lists; see docs/data-import.md.

Season 2024/25 is finished, so results no longer change (missing scorers may still be
filled in by OpenLigaDB; the recordings keep the state we tested against).

Rules:
- Never edit these files by hand. Broken variants for negative tests are built in
  the test code from these files (so the original stays a faithful recording).
- To re-record (e.g. if the API changes shape), run the commands above, commit the
  new files, and note the date in the commit message.
