-- Valid base data
INSERT INTO league (name) VALUES ('Kreisliga Weimar');
INSERT INTO season (league_id, name, start_date, end_date) VALUES (1, '2026/27', '2026-08-01', '2027-06-30');
INSERT INTO club (name, city) VALUES ('Weimarer SV', 'Weimar'), ('FC Erfurt Nord', 'Erfurt');
INSERT INTO team (club_id, name) VALUES (1, 'Weimarer SV II'), (2, 'FC Erfurt Nord');
INSERT INTO season_team VALUES (1, 1), (1, 2);
INSERT INTO player (first_name, last_name) VALUES ('Palash', 'Test');
INSERT INTO squad_membership (player_id, team_id, season_id, shirt_number) VALUES (1, 1, 1, 10);
INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at)
VALUES (1, 1, 1, 2, '2026-08-15 15:00+02');

-- Each of these must FAIL
\echo '--- K1: team plays itself'
INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at) VALUES (1, 2, 1, 1, now());
\echo '--- K4: same pairing twice'
INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at) VALUES (1, 3, 1, 2, now());
\echo '--- K10: finished without goals'
UPDATE match SET status = 'FINISHED' WHERE id = 1;
\echo '--- K10: goals but still scheduled'
UPDATE match SET home_goals = 2, away_goals = 1 WHERE id = 1;
\echo '--- K5: same player in a second team this season'
INSERT INTO squad_membership (player_id, team_id, season_id) VALUES (1, 2, 1);
\echo '--- K2: team not in season'
INSERT INTO team (club_id, name) VALUES (2, 'FC Erfurt Nord II');
INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at) VALUES (1, 4, 1, 3, now());

-- This must SUCCEED
\echo '--- valid result'
UPDATE match SET status = 'FINISHED', home_goals = 2, away_goals = 1 WHERE id = 1;
SELECT id, status, home_goals, away_goals FROM match;