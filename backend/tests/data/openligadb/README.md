# Recorded OpenLigaDB responses

Real responses from https://api.openligadb.de, saved once and used by the tests
(contract tests): the code is tested against the exact shape the real API returns,
without calling it.

| File | Recorded with |
|---|---|
| `bl1-2024-matchday1.json` | `curl -sS https://api.openligadb.de/getmatchdata/bl1/2024/1` |
| `bl1-2024-teams.json` | `curl -sS https://api.openligadb.de/getavailableteams/bl1/2024` |

Season 2024/25 is finished, so the data no longer changes.

Rules:
- Never edit these files by hand. Broken variants for negative tests are built in
  the test code from these files (so the original stays a faithful recording).
- To re-record (e.g. if the API changes shape), run the commands above, commit the
  new files, and note the date in the commit message.
