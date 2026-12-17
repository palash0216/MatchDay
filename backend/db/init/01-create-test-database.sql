-- Runs ONLY when the Postgres volume is created for the first time
-- (mounted into /docker-entrypoint-initdb.d by compose.yaml).
-- The integration tests use this database and delete its data before every test,
-- so it must stay separate from the dev database.
CREATE DATABASE matchday_test;
