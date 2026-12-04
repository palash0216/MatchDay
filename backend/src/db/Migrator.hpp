#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace matchday::db {

// One migration file, e.g. "V001__initial_schema.sql"
struct Migration {
    int version = 0;
    std::string description;
    std::filesystem::path path;
};

struct MigrationReport {
    int applied = 0;  // newly applied in this run
    int skipped = 0;  // already applied earlier (checksum verified)
};

// "V001__initial_schema.sql" -> {1, "initial schema", path}
// Returns std::nullopt if the file name doesn't follow the pattern.
std::optional<Migration> parseMigrationFileName(const std::filesystem::path& path);

// All migration files in `dir`, sorted by version. Throws on duplicate versions.
std::vector<Migration> discoverMigrations(const std::filesystem::path& dir);

// Applies all pending migrations, each in its own transaction.
// Throws if an already-applied migration file was changed (checksum mismatch).
MigrationReport runMigrations(const std::string& connInfo, const std::filesystem::path& dir);

}  // namespace matchday::db