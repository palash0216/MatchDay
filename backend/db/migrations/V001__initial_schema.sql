-- =============================================================================
-- V001: Initial Matchday schema
-- Source: docs/domain-model.md (entities, constraints K1-K11, decisions D1-D10)
-- =============================================================================

-- ---------------------------------------------------------------- Users & roles

CREATE TABLE app_user (                          -- D1: "user" is reserved in PostgreSQL
    id             BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    email          TEXT        NOT NULL,
    password_hash  TEXT        NOT NULL,
    display_name   TEXT        NOT NULL,
    created_at     TIMESTAMPTZ NOT NULL DEFAULT now()
);

-- Emails are unique regardless of upper/lower case
CREATE UNIQUE INDEX uq_app_user_email ON app_user (lower(email));

CREATE TABLE user_role (                         -- D1: one user, many roles
    user_id  BIGINT NOT NULL REFERENCES app_user (id) ON DELETE CASCADE,
    role     TEXT   NOT NULL CHECK (role IN ('ADMIN', 'COACH', 'PLAYER', 'REFEREE')),
    PRIMARY KEY (user_id, role)
);

-- ---------------------------------------------------------------- Organisation

CREATE TABLE club (
    id    BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name  TEXT NOT NULL UNIQUE,
    city  TEXT
);

CREATE TABLE team (                              -- D9: a club has several teams
    id       BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    club_id  BIGINT NOT NULL REFERENCES club (id),
    name     TEXT   NOT NULL,
    UNIQUE (club_id, name)
);

CREATE TABLE league (
    id      BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name    TEXT NOT NULL UNIQUE,
    region  TEXT
);

CREATE TABLE season (
    id                BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    league_id         BIGINT  NOT NULL REFERENCES league (id),
    name              TEXT    NOT NULL,              -- e.g. '2026/27'
    start_date        DATE    NOT NULL,
    end_date          DATE    NOT NULL,
    relegation_spots  INTEGER NOT NULL DEFAULT 2 CHECK (relegation_spots >= 0),
    status            TEXT    NOT NULL DEFAULT 'PLANNED'
                              CHECK (status IN ('PLANNED', 'RUNNING', 'FINISHED')),
    UNIQUE (league_id, name),
    CHECK (end_date > start_date)
);

CREATE TABLE season_team (                       -- join: which teams play in which season
    season_id  BIGINT NOT NULL REFERENCES season (id) ON DELETE CASCADE,
    team_id    BIGINT NOT NULL REFERENCES team (id),
    PRIMARY KEY (season_id, team_id)
);

-- ---------------------------------------------------------------- Players & squads

CREATE TABLE player (                            -- D2: separate from app_user
    id          BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    user_id     BIGINT UNIQUE REFERENCES app_user (id) ON DELETE SET NULL,  -- NFR4 (GDPR)
    first_name  TEXT NOT NULL,
    last_name   TEXT NOT NULL
);

CREATE TABLE squad_membership (                  -- D3: membership per season
    id            BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    player_id     BIGINT  NOT NULL REFERENCES player (id),
    team_id       BIGINT  NOT NULL,
    season_id     BIGINT  NOT NULL,
    shirt_number  INTEGER CHECK (shirt_number BETWEEN 1 AND 99),
    -- team must actually take part in that season
    FOREIGN KEY (season_id, team_id) REFERENCES season_team (season_id, team_id),
    CONSTRAINT k5_one_team_per_season   UNIQUE (player_id, season_id),
    CONSTRAINT k11_unique_shirt_number  UNIQUE (team_id, season_id, shirt_number)
);

CREATE TABLE team_coach (
    user_id    BIGINT NOT NULL REFERENCES app_user (id) ON DELETE CASCADE,
    team_id    BIGINT NOT NULL,
    season_id  BIGINT NOT NULL,
    PRIMARY KEY (user_id, team_id, season_id),
    FOREIGN KEY (season_id, team_id) REFERENCES season_team (season_id, team_id)
);

-- ---------------------------------------------------------------- Matches

CREATE TABLE match (                             -- D4 + D5: fixture = match = result
    id               BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    season_id        BIGINT      NOT NULL,
    matchday         INTEGER     NOT NULL CHECK (matchday >= 1),
    home_team_id     BIGINT      NOT NULL,
    away_team_id     BIGINT      NOT NULL,
    referee_user_id  BIGINT      REFERENCES app_user (id) ON DELETE SET NULL,
    kickoff_at       TIMESTAMPTZ NOT NULL,
    venue            TEXT,
    status           TEXT        NOT NULL DEFAULT 'SCHEDULED'
                                 CHECK (status IN ('SCHEDULED', 'FINISHED', 'ABANDONED')),
    home_goals       INTEGER     CHECK (home_goals >= 0),
    away_goals       INTEGER     CHECK (away_goals >= 0),

    -- K2: both teams must be in the season (enforced by the database)
    FOREIGN KEY (season_id, home_team_id) REFERENCES season_team (season_id, team_id),
    FOREIGN KEY (season_id, away_team_id) REFERENCES season_team (season_id, team_id),

    CONSTRAINT k1_different_teams   CHECK (home_team_id <> away_team_id),
    CONSTRAINT k4_pairing_once      UNIQUE (season_id, home_team_id, away_team_id),
    CONSTRAINT k10_goals_iff_finished CHECK (
        (status = 'FINISHED'  AND home_goals IS NOT NULL AND away_goals IS NOT NULL)
     OR (status <> 'FINISHED' AND home_goals IS NULL     AND away_goals IS NULL)
    )
);

CREATE TABLE match_event (                       -- D6: goals and cards in one table
    id         BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    match_id   BIGINT  NOT NULL REFERENCES match (id) ON DELETE CASCADE,
    player_id  BIGINT  NOT NULL REFERENCES player (id),
    team_id    BIGINT  NOT NULL REFERENCES team (id),
    type       TEXT    NOT NULL CHECK (type IN ('GOAL', 'OWN_GOAL', 'YELLOW', 'RED')),
    minute     INTEGER NOT NULL CHECK (minute BETWEEN 1 AND 130)
);

CREATE TABLE availability (                      -- join: one answer per player per match
    match_id    BIGINT      NOT NULL REFERENCES match (id) ON DELETE CASCADE,
    player_id   BIGINT      NOT NULL REFERENCES player (id),
    status      TEXT        NOT NULL CHECK (status IN ('AVAILABLE', 'UNAVAILABLE')),
    reason      TEXT        CHECK (length(reason) <= 200),
    updated_at  TIMESTAMPTZ NOT NULL DEFAULT now(),
    PRIMARY KEY (match_id, player_id)
);

-- ---------------------------------------------------------------- Simulations (D10)

CREATE TABLE simulation_run (
    id           BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    season_id    BIGINT      NOT NULL REFERENCES season (id) ON DELETE CASCADE,
    iterations   INTEGER     NOT NULL CHECK (iterations > 0),
    seed         BIGINT,
    created_at   TIMESTAMPTZ NOT NULL DEFAULT now(),
    duration_ms  INTEGER     NOT NULL CHECK (duration_ms >= 0)
);

CREATE TABLE simulation_result (
    run_id                  BIGINT           NOT NULL REFERENCES simulation_run (id) ON DELETE CASCADE,
    team_id                 BIGINT           NOT NULL REFERENCES team (id),
    p_title                 DOUBLE PRECISION NOT NULL CHECK (p_title BETWEEN 0 AND 1),
    p_relegation            DOUBLE PRECISION NOT NULL CHECK (p_relegation BETWEEN 0 AND 1),
    expected_points         DOUBLE PRECISION NOT NULL,
    position_probabilities  JSONB            NOT NULL,
    PRIMARY KEY (run_id, team_id)
);

-- ---------------------------------------------------------------- Indexes
-- PostgreSQL indexes primary keys and UNIQUE constraints automatically,
-- but NOT foreign key columns. These support the queries from openapi.yaml.

CREATE INDEX ix_team_club              ON team (club_id);
CREATE INDEX ix_season_league          ON season (league_id);
CREATE INDEX ix_squad_team_season      ON squad_membership (team_id, season_id);
CREATE INDEX ix_match_season_matchday  ON match (season_id, matchday);          -- G2
CREATE INDEX ix_match_home_team        ON match (home_team_id);                 -- P2
CREATE INDEX ix_match_away_team        ON match (away_team_id);                 -- P2
CREATE INDEX ix_match_referee          ON match (referee_user_id);              -- R2
CREATE INDEX ix_event_match            ON match_event (match_id);
CREATE INDEX ix_event_player_type      ON match_event (player_id, type);        -- G3 top scorers
CREATE INDEX ix_availability_player    ON availability (player_id);
CREATE INDEX ix_simrun_season_created  ON simulation_run (season_id, created_at DESC);  -- G4 latest