-- =============================================================================
-- V002: Details the simulation API (Phase 5, Step 5) needs on top of V001 (D10)
-- =============================================================================
-- Never edit V001: it has already run on every database (its checksum is stored).
-- Schema changes always go into a NEW migration.

-- The seed is always stored, so every run can be reproduced exactly.
-- Only 0 .. 2^63-1: BIGINT is signed.
ALTER TABLE simulation_run
    ALTER COLUMN seed SET NOT NULL,
    ADD CONSTRAINT simulation_run_seed_non_negative CHECK (seed >= 0);

-- Average final position: the "most likely table" is sorted by it
ALTER TABLE simulation_result
    ADD COLUMN average_position DOUBLE PRECISION NOT NULL CHECK (average_position >= 1);
