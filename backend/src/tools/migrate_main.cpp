#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <span>

#include "db/Migrator.hpp"

// Usage: matchday-migrate [migrations-dir]
// Connection comes from the environment variable MATCHDAY_DATABASE_URL,
// e.g. postgresql://user:password@127.0.0.1:5432/matchday
int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const char* dir = (args.size() > 1) ? args[1] : "db/migrations";

    const char* databaseUrl = std::getenv("MATCHDAY_DATABASE_URL");
    if (databaseUrl == nullptr) {
        std::cerr << "MATCHDAY_DATABASE_URL is not set.\n";
        return EXIT_FAILURE;
    }

    try {
        const auto report = matchday::db::runMigrations(databaseUrl, dir);
        std::cout << "Migrations finished: " << report.applied << " applied, " << report.skipped
                  << " already up to date.\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << "Migration failed: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}