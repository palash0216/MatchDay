-- =============================================================================
-- Development seed data: a small fictional Kreisliga for local testing.
-- NOT a migration: never run this against production.
--
-- Idempotent: running it twice changes nothing (ON CONFLICT / NOT EXISTS),
-- and rows are linked by NAME, never by hard-coded ids.
-- =============================================================================

-- ---------------------------------------------------------------- League + season
INSERT INTO league (name, region)
VALUES ('Kreisliga Weimar', 'Thüringen')
ON CONFLICT (name) DO NOTHING;

INSERT INTO season (league_id, name, start_date, end_date, relegation_spots, status)
SELECT id, '2026/27', DATE '2026-08-01', DATE '2027-06-30', 2, 'RUNNING'
FROM league
WHERE name = 'Kreisliga Weimar'
ON CONFLICT (league_id, name) DO NOTHING;

-- ---------------------------------------------------------------- Clubs + teams
INSERT INTO club (name, city) VALUES
    ('Weimarer SV',     'Weimar'),
    ('FC Erfurt Nord',  'Erfurt'),
    ('SV Jena-Ost',     'Jena'),
    ('TSV Apolda',      'Apolda'),
    ('FC Blankenhain',  'Blankenhain'),
    ('SV Bad Berka',    'Bad Berka'),
    ('VfB Kranichfeld', 'Kranichfeld'),
    ('SG Mellingen',    'Mellingen')
ON CONFLICT (name) DO NOTHING;

-- One team per club, named like the club (the first team)
INSERT INTO team (club_id, name)
SELECT id, name FROM club
ON CONFLICT (club_id, name) DO NOTHING;

-- All eight teams play in the 2026/27 season
INSERT INTO season_team (season_id, team_id)
SELECT s.id, t.id
FROM season s
JOIN league l ON l.id = s.league_id AND l.name = 'Kreisliga Weimar'
CROSS JOIN team t
WHERE s.name = '2026/27'
ON CONFLICT DO NOTHING;

-- ---------------------------------------------------------------- Users + roles
-- Passwords are placeholders until authentication arrives in Phase 7.
INSERT INTO app_user (email, password_hash, display_name) VALUES
    ('admin@matchday.local',   'not-a-real-hash', 'League Admin'),
    ('coach@matchday.local',   'not-a-real-hash', 'Coach Weimar'),
    ('referee@matchday.local', 'not-a-real-hash', 'Referee Schmidt'),
    ('player@matchday.local',  'not-a-real-hash', 'Player Weimar')
ON CONFLICT ((lower(email))) DO NOTHING;

INSERT INTO user_role (user_id, role)
SELECT u.id, r.role
FROM app_user u
JOIN (VALUES
    ('admin@matchday.local',   'ADMIN'),
    ('coach@matchday.local',   'COACH'),
    ('referee@matchday.local', 'REFEREE'),
    ('player@matchday.local',  'PLAYER')
) AS r (email, role) ON lower(u.email) = r.email
ON CONFLICT DO NOTHING;

-- The coach coaches Weimarer SV this season
INSERT INTO team_coach (user_id, team_id, season_id)
SELECT u.id, t.id, s.id
FROM app_user u, team t, season s
WHERE lower(u.email) = 'coach@matchday.local'
  AND t.name = 'Weimarer SV'
  AND s.name = '2026/27'
ON CONFLICT DO NOTHING;

-- ---------------------------------------------------------------- Players + squads
-- player has no natural unique key, so we guard with NOT EXISTS instead of ON CONFLICT
INSERT INTO player (first_name, last_name)
SELECT p.first_name, p.last_name
FROM (VALUES
    ('Lukas', 'Becker'), ('Jonas', 'Wagner'), ('Felix', 'Schulz'),
    ('Tim', 'Hoffmann'), ('Paul', 'Koch'), ('Max', 'Richter'),
    ('Leon', 'Klein'), ('Noah', 'Wolf')
) AS p (first_name, last_name)
WHERE NOT EXISTS (
    SELECT 1 FROM player x
    WHERE x.first_name = p.first_name AND x.last_name = p.last_name
);

-- Lukas Becker is the player with a login account
UPDATE player
SET user_id = (SELECT id FROM app_user WHERE lower(email) = 'player@matchday.local')
WHERE first_name = 'Lukas' AND last_name = 'Becker' AND user_id IS NULL;

-- Four players for Weimarer SV, four for FC Erfurt Nord
INSERT INTO squad_membership (player_id, team_id, season_id, shirt_number)
SELECT p.id, t.id, s.id, m.shirt
FROM (VALUES
    ('Lukas', 'Becker',   'Weimarer SV',    10),
    ('Jonas', 'Wagner',   'Weimarer SV',     9),
    ('Felix', 'Schulz',   'Weimarer SV',     1),
    ('Tim',   'Hoffmann', 'Weimarer SV',     4),
    ('Paul',  'Koch',     'FC Erfurt Nord', 10),
    ('Max',   'Richter',  'FC Erfurt Nord',  7),
    ('Leon',  'Klein',    'FC Erfurt Nord',  1),
    ('Noah',  'Wolf',     'FC Erfurt Nord',  5)
) AS m (first_name, last_name, team_name, shirt)
JOIN player p ON p.first_name = m.first_name AND p.last_name = m.last_name
JOIN team   t ON t.name = m.team_name
JOIN season s ON s.name = '2026/27'
ON CONFLICT DO NOTHING;

-- ---------------------------------------------------------------- Summary
SELECT 'leagues' AS what, count(*) FROM league
UNION ALL SELECT 'seasons',            count(*) FROM season
UNION ALL SELECT 'clubs',              count(*) FROM club
UNION ALL SELECT 'teams in season',    count(*) FROM season_team
UNION ALL SELECT 'users',              count(*) FROM app_user
UNION ALL SELECT 'players',            count(*) FROM player
UNION ALL SELECT 'squad memberships',  count(*) FROM squad_membership;
