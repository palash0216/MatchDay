// matchday-admin: administration on the server's command line.
//
//   matchday-admin create-user --email anna@example.org --name "Anna Admin" --role ADMIN
//
// The password is NEVER a command-line argument (it would end up in the shell
// history and be visible to every user in `ps`). It is read from the terminal
// without echo, or — for scripts — as one line from standard input.
#include <drogon/drogon.h>
#include <termios.h>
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
#include "repository/UserRepository.hpp"
#include "security/PasswordHasher.hpp"
#include "security/Role.hpp"

namespace {

using matchday::security::Role;

int usage() {
    std::cerr << "Usage: matchday-admin create-user --email EMAIL --name NAME "
                 "[--role ROLE]...\n"
                 "Roles: ADMIN, COACH, PLAYER, REFEREE. Password is read from the terminal.\n"
                 "Needs MATCHDAY_DATABASE_URL.\n";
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
        return usage();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
