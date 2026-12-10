-- =============================================================================
-- Development only: play the first 3 matchdays of Kreisliga Weimar 2026/27
-- with made-up results and goal scorers, so standings and top scorers have data.
--
-- Run AFTER dev_seed.sql and after generating the fixtures:
--   POST /api/v1/seasons/{id}/fixtures
-- Re-runnable: resets matchdays 1-3 first, then plays them again (same results).
-- =============================================================================

-- 1. Reset matchdays 1-3 (events first: they reference the matches)
DELETE FROM match_event
WHERE match_id IN (
    SELECT m.id FROM match m
    JOIN season s ON s.id = m.season_id AND s.name = '2026/27'
    WHERE m.matchday <= 3
);

UPDATE match m
SET status = 'SCHEDULED', home_goals = NULL, away_goals = NULL
FROM season s
WHERE s.id = m.season_id AND s.name = '2026/27' AND m.matchday <= 3;

-- 2. Deterministic "random" scores from the match id (same input -> same result)
UPDATE match m
SET status     = 'FINISHED',
    home_goals = (m.id * 7 + 3) % 4,
    away_goals = (m.id * 5 + 1) % 3
FROM season s
WHERE s.id = m.season_id AND s.name = '2026/27' AND m.matchday <= 3;

-- 3. Goal scorers: for teams that have a squad, give each goal to a squad player
--    (players take turns). Teams without players get no events, which is fine.
INSERT INTO match_event (match_id, player_id, team_id, type, minute)
SELECT m.id, sm.player_id, sm.team_id, 'GOAL', 10 + g.n * 17
FROM match m
JOIN season s ON s.id = m.season_id AND s.name = '2026/27'
CROSS JOIN LATERAL generate_series(1, m.home_goals) AS g (n)
CROSS JOIN LATERAL (
    SELECT player_id, team_id FROM squad_membership
    WHERE team_id = m.home_team_id AND season_id = m.season_id
    ORDER BY player_id
    OFFSET (g.n - 1) % 4 LIMIT 1
) AS sm
WHERE m.matchday <= 3;

INSERT INTO match_event (match_id, player_id, team_id, type, minute)
SELECT m.id, sm.player_id, sm.team_id, 'GOAL', 15 + g.n * 19
FROM match m
JOIN season s ON s.id = m.season_id AND s.name = '2026/27'
CROSS JOIN LATERAL generate_series(1, m.away_goals) AS g (n)
CROSS JOIN LATERAL (
    SELECT player_id, team_id FROM squad_membership
    WHERE team_id = m.away_team_id AND season_id = m.season_id
    ORDER BY player_id DESC
    OFFSET (g.n - 1) % 4 LIMIT 1
) AS sm
WHERE m.matchday <= 3;

-- 4. Summary
SELECT matchday, count(*) AS finished_matches, sum(home_goals + away_goals) AS goals
FROM match
WHERE status = 'FINISHED'
GROUP BY matchday ORDER BY matchday;
