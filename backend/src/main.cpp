#include <drogon/drogon.h>

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <span>
#include <stdexcept>

#include "app/Application.hpp"

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const char* configPath = (args.size() > 1) ? args[1] : "config/config.json";

    drogon::app().loadConfigFile(configPath);

    // Below INFO, Drogon logs raw request data — at TRACE (Drogon 1.9) including login
    // bodies with passwords and Authorization headers with tokens. Allowed for local
    // debugging only, never in a shared environment.
    if (trantor::Logger::logLevel() < trantor::Logger::kInfo) {
        LOG_WARN << "Log level is below INFO: request details, possibly including passwords "
                    "and tokens, may be written to the log. Use only for local debugging.";
    }

    // Secrets come from the environment, never from config.json (which is in Git)
    const char* databaseUrl = std::getenv("MATCHDAY_DATABASE_URL");
    if (databaseUrl == nullptr) {
        LOG_FATAL << "MATCHDAY_DATABASE_URL is not set";
        return EXIT_FAILURE;
    }

    // The signing secret also comes from the environment: whoever has it can
    // create valid tokens for any user
    const char* jwtSecret = std::getenv("MATCHDAY_JWT_SECRET");
    if (jwtSecret == nullptr) {
        LOG_FATAL << "MATCHDAY_JWT_SECRET is not set (generate one: openssl rand -base64 48)";
        return EXIT_FAILURE;
    }

    std::optional<matchday::app::Application> application;
    try {
        application.emplace(matchday::app::Application::connect(databaseUrl),
                            matchday::app::SecurityConfig{.jwtSecret = jwtSecret});
    } catch (const std::invalid_argument& error) {
        LOG_FATAL << error.what();  // e.g. secret too short — refuse to start
        return EXIT_FAILURE;
    }

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();

    return EXIT_SUCCESS;
}
