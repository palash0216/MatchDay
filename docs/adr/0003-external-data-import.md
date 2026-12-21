# ADR 0003: Importing fixtures and results from OpenLigaDB

- **Status:** accepted
- **Date:** 2026-12-21
- **Phase:** 8 (External data)

## Context

Entering every fixture and result by hand is slow and error-prone. For leagues that
are published elsewhere, Matchday should import them. The data comes from a system
we do not control, so it must be treated as **untrusted input**: it can be late,
incomplete, wrong, malformed, or the service can be down.

## Decision 1: OpenLigaDB as the first source

[OpenLigaDB](https://www.openligadb.de) — a free, community-maintained JSON API for
(mainly German) football. No account, no API key.

| Option | For | Against |
|---|---|---|
| **OpenLigaDB (chosen)** | free, no key, German leagues, simple URLs (`/getmatchdata/bl1/2024/1`) | maintained by volunteers: data can lag; thin documentation; no SLA |
| football-data.org | clean data, documented | token required; free tier 10 requests/min, 12 competitions, delayed scores |
| API-Football and similar | wide coverage | daily request caps on free tiers; paid for current seasons |
| Scraping league websites | any league | fragile, often against terms of use — ruled out |

## Decision 2: pull, on demand, through an adapter

- Matchday **pulls** data when an administrator starts an import (API or CLI).
  No webhooks (OpenLigaDB has none), no permanent polling. Scheduled imports can be
  added later as a cron job (Phase 12).
- The import code talks to a source-neutral interface (`MatchDataSource`). The
  OpenLigaDB **adapter** translates its JSON into our domain types. A second source
  would be a second adapter; the import logic stays the same.
- Requests go to a **fixed base URL** from configuration. Users choose only a league
  shortcut (`^[a-z0-9]{1,20}$`) and a season year — never a URL (SSRF, OWASP A10).

## Decision 3: external ids + idempotent upsert

- Imported rows store `external_source` + `external_id` (migration V003), unique per
  source and table. Re-running an import finds the existing rows and updates them
  instead of creating duplicates (**idempotent**).
- Rows without external id (entered by hand) are never changed by an import.
- One import = one database transaction: it fully succeeds or changes nothing.
- Each attempt is recorded in `import_run` (who, when, counts, error); skipped
  records with their reason in `import_issue`.
- At most one running import per source + league + season, enforced by a partial
  unique index in the database (holds across several server instances).
- *Added in #77:* the write phase of all imports is serialized by a transaction-level
  advisory lock. `ON CONFLICT` only covers the external-id index; concurrent imports
  sharing a league or teams collided on `league.name` / `team (club_id, name)`.

### Alternatives considered

| Option | Why not |
|---|---|
| Separate mapping table `external_ref(source, kind, external_id, local_id)` | every query needs an extra join; no foreign-key guarantees for `local_id` |
| Match imported rows by name | names change ("Bayern" vs "FC Bayern München"); not unique |
| Delete and re-insert on every import | loses local ids, breaks references (events, availability, simulations) |

## Decision 4: what is imported (and what not)

Imported: league, season, teams (with a club of the same name), fixtures, results
(full time), goals (scorer name, minute, own goal / penalty).
Not imported: team logos (external URLs), stadiums, viewer numbers, half-time
results, cards (not provided), player details beyond the name.

## Consequences

- Imported data may be wrong or late; it can be corrected by re-importing, not by
  hand (a hand edit of an imported row would be overwritten by the next import).
- Players from OpenLigaDB come as one display string (e.g. "L. Sane"): stored as
  `last_name`, `first_name` empty.
- Kickoff times: OpenLigaDB's `matchDateTime` is local time without an offset —
  the importer uses the UTC field instead.
- Tests never call the real service: they use recorded responses and a local stub
  server. One optional live smoke test checks that the real API still has the
  expected shape.
