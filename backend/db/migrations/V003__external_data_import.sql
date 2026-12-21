-- =============================================================================
-- V003: External data import (Phase 8, issue #74) — see docs/adr/0003
-- =============================================================================
-- Rows that came from an outside source remember WHERE they came from and their
-- id THERE. Rows entered by hand keep NULL in both columns and are never touched
-- by an import.

-- One pair of columns per imported table, with the same three rules each time:
--   1. source and id are set together or not at all
--   2. only sources we actually support
--   3. an external id is unique per source within a table (partial index: the
--      many hand-made rows with NULL do not collide)
ALTER TABLE league
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT league_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT league_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT league_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_league_external ON league (external_source, external_id)
    WHERE external_source IS NOT NULL;

ALTER TABLE season
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT season_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT season_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT season_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_season_external ON season (external_source, external_id)
    WHERE external_source IS NOT NULL;

ALTER TABLE team
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT team_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT team_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT team_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_team_external ON team (external_source, external_id)
    WHERE external_source IS NOT NULL;

ALTER TABLE player
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT player_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT player_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT player_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_player_external ON player (external_source, external_id)
    WHERE external_source IS NOT NULL;

ALTER TABLE match
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT match_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT match_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT match_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_match_external ON match (external_source, external_id)
    WHERE external_source IS NOT NULL;

ALTER TABLE match_event
    ADD COLUMN external_source TEXT,
    ADD COLUMN external_id     TEXT,
    ADD CONSTRAINT match_event_external_pair
        CHECK ((external_source IS NULL) = (external_id IS NULL)),
    ADD CONSTRAINT match_event_external_source_known
        CHECK (external_source IN ('openligadb')),
    ADD CONSTRAINT match_event_external_id_length CHECK (length(external_id) <= 100);
CREATE UNIQUE INDEX ux_match_event_external ON match_event (external_source, external_id)
    WHERE external_source IS NOT NULL;

-- -----------------------------------------------------------------------------
-- One row per import attempt: who, what, when, how it went
-- -----------------------------------------------------------------------------
CREATE TABLE import_run (
    id                  BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    source              TEXT        NOT NULL CHECK (source IN ('openligadb')),
    league_shortcut     TEXT        NOT NULL CHECK (league_shortcut ~ '^[a-z0-9]{1,20}$'),
    season_year         INTEGER     NOT NULL CHECK (season_year BETWEEN 1963 AND 2100),
    dry_run             BOOLEAN     NOT NULL DEFAULT false,
    status              TEXT        NOT NULL DEFAULT 'RUNNING'
                                    CHECK (status IN ('RUNNING', 'SUCCEEDED', 'FAILED')),
    started_by_user_id  BIGINT      REFERENCES app_user (id) ON DELETE SET NULL,
    started_at          TIMESTAMPTZ NOT NULL DEFAULT now(),
    finished_at         TIMESTAMPTZ,
    created_count       INTEGER     NOT NULL DEFAULT 0 CHECK (created_count >= 0),
    updated_count       INTEGER     NOT NULL DEFAULT 0 CHECK (updated_count >= 0),
    unchanged_count     INTEGER     NOT NULL DEFAULT 0 CHECK (unchanged_count >= 0),
    skipped_count       INTEGER     NOT NULL DEFAULT 0 CHECK (skipped_count >= 0),
    error               TEXT        CHECK (length(error) <= 2000),
    -- running <=> not finished yet
    CONSTRAINT import_run_finished_when_done
        CHECK ((status = 'RUNNING') = (finished_at IS NULL)),
    CONSTRAINT import_run_finished_after_start
        CHECK (finished_at IS NULL OR finished_at >= started_at)
);

-- At most ONE running import per source + league + season. Enforced here, in the
-- database, so it also holds with several server instances (the API maps the
-- violation to 409 Conflict).
CREATE UNIQUE INDEX ux_import_run_one_running
    ON import_run (source, league_shortcut, season_year) WHERE status = 'RUNNING';

CREATE INDEX ix_import_run_started ON import_run (started_at DESC);

-- Records an import skipped, with the reason (e.g. "home team equals away team")
CREATE TABLE import_issue (
    id           BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    run_id       BIGINT NOT NULL REFERENCES import_run (id) ON DELETE CASCADE,
    external_id  TEXT   CHECK (length(external_id) <= 100),
    reason       TEXT   NOT NULL CHECK (length(reason) BETWEEN 1 AND 500)
);
CREATE INDEX ix_import_issue_run ON import_issue (run_id);
