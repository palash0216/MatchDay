// matchday-admin: administration on the server's command line.
//
//   matchday-admin create-user --email anna@example.org --name "Anna Admin" --role ADMIN
//   matchday-admin import --league bl1 --season 2024 [--dry-run]
//   matchday-admin healthcheck [URL]
//
// The password is NEVER a command-line argument (it would end up in the shell
// history and be visible to every user in `ps`). It is read from the terminal
// without echo, or — for scripts — as one line from standard input.
#include <drogon/HttpClient.h>
#include <drogon/drogon.h>
#include <termios.h>
#include <trantor/net/EventLoopThread.h>
#include <unistd.h>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "app/Application.hpp"
#include "importer/Importer.hpp"
#include "importer/OpenLigaDbParser.hpp"
#include "importer/OpenLigaDbSource.hpp"
#include "repository/UserRepository.hpp"
#include "security/PasswordHasher.hpp"
#include "security/Role.hpp"

namespace {

using matchday::security::Role;

int usage() {
    std::cerr << "Usage:\n"
                 "  matchday-admin create-user --email EMAIL --name NAME [--role ROLE]...\n"
                 "      Roles: ADMIN, COACH, PLAYER, REFEREE. Password is read from the terminal.\n"
                 "  matchday-admin import --league SHORTCUT --season YEAR [--dry-run]\n"
                 "      From OpenLigaDB, e.g. --league bl1 --season 2024 (= 2024/25).\n"
                 "  matchday-admin healthcheck [URL]\n"
                 "      Exit 0 if URL answers 200 within 2 s, else 1. Default:\n"
                 "      http://127.0.0.1:8080/api/v1/health/ready (Docker HEALTHCHECK).\n"
                 "create-user and import need MATCHDAY_DATABASE_URL.\n";
    return EXIT_FAILURE;
}

// Reads one line; on a terminal with echo switched off (like `sudo` does)
std::string readSecretLine(const std::string& prompt) {
    const bool interactive = ::isatty(STDIN_FILENO) != 0;
    termios original{};
    if (interactive) {
        std::cerr << prompt << std::flush;
        ::tcgetattr(STDIN_FILENO, &original);
        termios silent = original;
        silent.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        ::tcsetattr(STDIN_FILENO, TCSANOW, &silent);
    }
    std::string line;
    std::getline(std::cin, line);
    if (interactive) {
        ::tcsetattr(STDIN_FILENO, TCSANOW, &original);
        std::cerr << '\n';
    }
    return line;
}

// Very small sanity check; real verification would send a confirmation mail
bool looksLikeEmail(const std::string& email) {
    const auto at = email.find('@');
    return at != std::string::npos && at > 0 && at == email.rfind('@') &&
           email.find('.', at) != std::string::npos && email.back() != '.' &&
           email.find(' ') == std::string::npos && email.size() <= 254;
}

int createUser(std::span<char*> args) {
    std::map<std::string, std::string> options;
    std::vector<Role> roles;
    for (std::size_t i = 0; i + 1 < args.size(); i += 2) {
        const std::string key = args[i];
        const std::string value = args[i + 1];
        if (key == "--role") {
            const auto role = matchday::security::parseRole(value);
            if (!role) {
                std::cerr << "Unknown role '" << value << "'.\n";
                return usage();
            }
            roles.push_back(*role);
        } else if (key == "--email" || key == "--name") {
            options[key] = value;
        } else {
            std::cerr << "Unknown option '" << key << "'.\n";
            return usage();
        }
    }
    if (args.size() % 2 != 0 || !options.contains("--email") || !options.contains("--name") ||
        options["--name"].empty()) {
        return usage();
    }
    if (!looksLikeEmail(options["--email"])) {
        std::cerr << "'" << options["--email"] << "' is not a valid email address.\n";
        return EXIT_FAILURE;
    }

    const char* databaseUrl = std::getenv("MATCHDAY_DATABASE_URL");
    if (databaseUrl == nullptr) {
        std::cerr << "MATCHDAY_DATABASE_URL is not set.\n";
        return EXIT_FAILURE;
    }

    const auto password = readSecretLine("Password: ");
    if (const auto problem = matchday::security::checkPasswordPolicy(password)) {
        std::cerr << *problem << '\n';
        return EXIT_FAILURE;
    }
    if (::isatty(STDIN_FILENO) != 0 && readSecretLine("Repeat password: ") != password) {
        std::cerr << "Passwords do not match.\n";
        return EXIT_FAILURE;
    }

    const matchday::security::PasswordHasher hasher;
    const matchday::repository::UserRepository users(
        matchday::app::Application::connect(databaseUrl));
    const auto userId = drogon::sync_wait(users.create({.email = options["--email"],
                                                        .displayName = options["--name"],
                                                        .passwordHash = hasher.hash(password),
                                                        .roles = roles}));
    if (!userId) {
        std::cerr << "A user with email " << options["--email"] << " already exists.\n";
        return EXIT_FAILURE;
    }

    std::cout << "Created user " << *userId << " (" << options["--email"] << ")";
    for (const auto role : roles) {
        std::cout << ' ' << matchday::security::toString(role);
    }
    std::cout << '\n';
    return EXIT_SUCCESS;
}

void printCounts(const char* what, const matchday::importer::EntityCounts& counts) {
    std::cout << "  " << what << ": " << counts.created << " created, " << counts.updated
              << " updated, " << counts.unchanged << " unchanged\n";
}

struct ImportArgs {
    std::string league;
    int season = 0;
    bool dryRun = false;
};

std::optional<int> parseYear(const std::string& text) {
    try {
        std::size_t used = 0;
        const int year = std::stoi(text, &used);
        if (used == text.size() && matchday::importer::OpenLigaDbParser::isValidSeasonYear(year)) {
            return year;
        }
    } catch (const std::exception&) {
        return std::nullopt;  // not a number at all, or out of int range
    }
    return std::nullopt;
}

// --league bl1 --season 2024 [--dry-run], in any order
std::optional<ImportArgs> parseImportArgs(std::span<char*> args) {
    ImportArgs parsed;
    std::optional<int> season;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string key = args[i];
        const bool hasValue = i + 1 < args.size();
        if (key == "--dry-run") {
            parsed.dryRun = true;
        } else if (key == "--league" && hasValue) {
            parsed.league = args[++i];
        } else if (key == "--season" && hasValue) {
            season = parseYear(args[++i]);
        } else {
            std::cerr << "Unknown or incomplete option '" << key << "'.\n";
            return std::nullopt;
        }
    }
    if (!matchday::importer::OpenLigaDbParser::isValidLeagueShortcut(parsed.league) || !season) {
        std::cerr
            << "Need --league (lowercase letters/digits, e.g. bl1) and --season (1963-2100).\n";
        return std::nullopt;
    }
    parsed.season = *season;
    return parsed;
}

void printReport(const matchday::importer::ImportReport& report, bool dryRun) {
    std::cout << "Import run " << report.runId << " succeeded"
              << (dryRun ? " (dry run: nothing was saved)" : "") << '\n';
    printCounts("league ", report.counts.league);
    printCounts("season ", report.counts.season);
    printCounts("teams  ", report.counts.teams);
    printCounts("players", report.counts.players);
    printCounts("matches", report.counts.matches);
    printCounts("goals  ", report.counts.goals);
    if (report.counts.goalsRemoved > 0) {
        std::cout << "  goals removed (no longer in OpenLigaDB): " << report.counts.goalsRemoved
                  << '\n';
    }
    if (!dryRun) {
        std::cout << "  season id: " << report.seasonId << '\n';
    }
    std::cout << report.skipped << " skipped" << (report.skipped > 0 ? ":" : "") << '\n';
    constexpr std::size_t kShown = 20;
    for (std::size_t i = 0; i < report.issues.size() && i < kShown; ++i) {
        const auto& issue = report.issues[i];
        std::cout << "  - " << (issue.externalId.empty() ? "?" : issue.externalId) << ": "
                  << issue.reason << '\n';
    }
    if (report.issues.size() > kShown) {
        std::cout << "  ... " << report.issues.size() - kShown << " more (GET /api/v1/imports/"
                  << report.runId << ")\n";
    }
}

// Runs in the foreground: same Importer as the API, but blocking, and the run
// record has no user (started_by_user_id NULL = command line)
int importSeason(std::span<char*> args) {
    const auto parsed = parseImportArgs(args);
    if (!parsed) {
        return usage();
    }
    const char* databaseUrl = std::getenv("MATCHDAY_DATABASE_URL");
    if (databaseUrl == nullptr) {
        std::cerr << "MATCHDAY_DATABASE_URL is not set.\n";
        return EXIT_FAILURE;
    }
    const auto source = matchday::importer::makeOpenLigaDbSource();
    matchday::importer::Importer importer(matchday::app::Application::connect(databaseUrl),
                                          *source);
    std::cout << "Importing " << parsed->league << " " << parsed->season << " from OpenLigaDB"
              << (parsed->dryRun ? " (dry run)" : "") << " ...\n";
    matchday::importer::ImportReport report;
    try {
        report = importer.run({.leagueShortcut = parsed->league,
                               .seasonYear = parsed->season,
                               .dryRun = parsed->dryRun,
                               .startedByUserId = std::nullopt});  // command line: no user
    } catch (const matchday::importer::ImportAlreadyRunning& e) {
        std::cerr << e.what() << ".\n";
        return EXIT_FAILURE;
    }
    if (report.status != matchday::importer::RunStatus::Succeeded) {
        std::cerr << "Import run " << report.runId << " FAILED: " << report.error << '\n';
        return EXIT_FAILURE;
    }
    printReport(report, parsed->dryRun);
    return EXIT_SUCCESS;
}

// For the container's HEALTHCHECK: the runtime image has no curl (smaller, less to
// patch). Needs no database and no secret, only the server's own HTTP port.
// Silent when healthy; on failure one line on stderr, which `docker inspect` shows.
int healthcheck(std::span<char*> args) {
    constexpr const char* kDefaultUrl = "http://127.0.0.1:8080/api/v1/health/ready";
    constexpr double kTimeoutSeconds = 2.0;
    if (args.size() > 1) {
        return usage();
    }
    const std::string url = args.empty() ? kDefaultUrl : args[0];
    const std::string scheme = "http://";  // only the container itself, never TLS
    if (!url.starts_with(scheme)) {
        std::cerr << "healthcheck: URL must start with http://\n";
        return EXIT_FAILURE;
    }
    const auto pathStart = url.find('/', scheme.size());
    const auto base = url.substr(0, pathStart);
    const auto path = pathStart == std::string::npos ? "/" : url.substr(pathStart);

    trantor::EventLoopThread loop("healthcheck");  // declared first: outlives the client
    loop.run();
    const auto client = drogon::HttpClient::newHttpClient(base, loop.getLoop());
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setPath(path);
    const auto [result, response] = client->sendRequest(request, kTimeoutSeconds);
    if (result != drogon::ReqResult::Ok || !response) {
        std::cerr << "healthcheck: no answer from " << url << " (" << drogon::to_string(result)
                  << ")\n";
        return EXIT_FAILURE;
    }
    if (response->statusCode() != drogon::k200OK) {
        constexpr std::size_t kMaxBody = 200;
        std::cerr << "healthcheck: " << url << " answered "
                  << static_cast<int>(response->statusCode()) << ": "
                  << std::string(response->body()).substr(0, kMaxBody) << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    if (args.size() < 2) {
        return usage();
    }
    try {
        if (std::string(args[1]) == "create-user") {
            return createUser(args.subspan(2));
        }
        if (std::string(args[1]) == "import") {
            return importSeason(args.subspan(2));
        }
        if (std::string(args[1]) == "healthcheck") {
            return healthcheck(args.subspan(2));
        }
        return usage();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
