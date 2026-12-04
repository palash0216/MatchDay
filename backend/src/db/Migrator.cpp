#include "db/Migrator.hpp"

#include <libpq-fe.h>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace matchday::db {

namespace {

// libpq is a C library: it hands out raw pointers that must be freed manually.
// unique_ptr with a custom deleter makes that automatic (RAII).
struct ConnectionDeleter {
    void operator()(PGconn* conn) const noexcept {
        PQfinish(conn);
    }
};
struct ResultDeleter {
    void operator()(PGresult* result) const noexcept {
        PQclear(result);
    }
};
using ConnectionPtr = std::unique_ptr<PGconn, ConnectionDeleter>;
using ResultPtr = std::unique_ptr<PGresult, ResultDeleter>;

// Arbitrary but fixed number: only one migration runner may hold this lock at a time.
constexpr long long kMigrationLockId = 731001;

ConnectionPtr connect(const std::string& connInfo) {
    ConnectionPtr conn(PQconnectdb(connInfo.c_str()));
    if (PQstatus(conn.get()) != CONNECTION_OK) {
        throw std::runtime_error(std::string("Connection failed: ") + PQerrorMessage(conn.get()));
    }
    return conn;
}

void checkResult(PGconn* conn, const PGresult* result) {
    const auto status = PQresultStatus(result);
    if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
        throw std::runtime_error(PQerrorMessage(conn));
    }
}

// Executes SQL without parameters. May contain several statements (a whole file).
void execute(PGconn* conn, const std::string& sql) {
    const ResultPtr result(PQexec(conn, sql.c_str()));
    checkResult(conn, result.get());
}

// Executes one statement with parameters ($1, $2, ...). Values are sent separately
// from the SQL text, so they can never be interpreted as SQL (no SQL injection).
ResultPtr query(PGconn* conn, const std::string& sql, const std::vector<std::string>& params) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& param : params) {
        values.push_back(param.c_str());
    }
    ResultPtr result(PQexecParams(conn, sql.c_str(), static_cast<int>(values.size()), nullptr,
                                  values.data(), nullptr, nullptr, 0));
    checkResult(conn, result.get());
    return result;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot read " + path.string());
    }
    std::ostringstream content;
    content << in.rdbuf();
    return content.str();
}

}  // namespace

std::optional<Migration> parseMigrationFileName(const std::filesystem::path& path) {
    static const std::regex pattern(R"(V(\d+)__([A-Za-z0-9_]+)\.sql)");

    const std::string fileName = path.filename().string();
    std::smatch match;
    if (!std::regex_match(fileName, match, pattern)) {
        return std::nullopt;
    }

    std::string description = match[2].str();
    std::ranges::replace(description, '_', ' ');
    return Migration{std::stoi(match[1].str()), description, path};
}

std::vector<Migration> discoverMigrations(const std::filesystem::path& dir) {
    if (!std::filesystem::is_directory(dir)) {
        throw std::runtime_error("Migration directory not found: " + dir.string());
    }

    std::vector<Migration> migrations;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (auto migration = parseMigrationFileName(entry.path())) {
            migrations.push_back(*migration);
        }
    }

    std::ranges::sort(migrations, {}, &Migration::version);

    const auto duplicate = std::ranges::adjacent_find(migrations, {}, &Migration::version);
    if (duplicate != migrations.end()) {
        throw std::runtime_error("Duplicate migration version: V" +
                                 std::to_string(duplicate->version));
    }
    return migrations;
}

MigrationReport runMigrations(const std::string& connInfo, const std::filesystem::path& dir) {
    const auto migrations = discoverMigrations(dir);
    const auto conn = connect(connInfo);
    PGconn* db = conn.get();
    execute(db, "SET client_min_messages TO WARNING");  // hide "already exists, skipping" notices

    // Protects against two runners migrating at the same time (e.g. two server instances).
    // Released automatically when the connection closes.
    query(db, "SELECT pg_advisory_lock($1)", {std::to_string(kMigrationLockId)});

    execute(db, R"(
        CREATE TABLE IF NOT EXISTS schema_migrations (
            version      INTEGER     PRIMARY KEY,
            description  TEXT        NOT NULL,
            checksum     TEXT        NOT NULL,
            applied_at   TIMESTAMPTZ NOT NULL DEFAULT now()
        ))");

    std::unordered_map<int, std::string> appliedChecksums;
    const auto applied = query(db, "SELECT version, checksum FROM schema_migrations", {});
    for (int row = 0; row < PQntuples(applied.get()); ++row) {
        appliedChecksums.emplace(std::stoi(PQgetvalue(applied.get(), row, 0)),
                                 PQgetvalue(applied.get(), row, 1));
    }

    MigrationReport report;
    for (const auto& migration : migrations) {
        const std::string sql = readFile(migration.path);
        const auto md5 = query(db, "SELECT md5($1)", {sql});
        const std::string checksum = PQgetvalue(md5.get(), 0, 0);

        if (const auto it = appliedChecksums.find(migration.version);
            it != appliedChecksums.end()) {
            if (it->second != checksum) {
                throw std::runtime_error("Migration V" + std::to_string(migration.version) +
                                         " was modified after it was applied. "
                                         "Never edit applied migrations - add a new one.");
            }
            ++report.skipped;
            continue;
        }

        std::cout << "Applying V" << migration.version << " (" << migration.description << ") ... "
                  << std::flush;
        try {
            execute(db, "BEGIN");
            execute(db, sql);
            query(db,
                  "INSERT INTO schema_migrations (version, description, checksum) "
                  "VALUES ($1, $2, $3)",
                  {std::to_string(migration.version), migration.description, checksum});
            execute(db, "COMMIT");
        } catch (const std::exception&) {
            execute(db, "ROLLBACK");  // nothing from this migration is kept
            std::cout << "FAILED\n";
            throw;
        }
        std::cout << "done\n";
        ++report.applied;
    }
    return report;
}

}  // namespace matchday::db