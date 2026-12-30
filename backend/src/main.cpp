#include <drogon/drogon.h>

#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "app/Application.hpp"
#include "app/SchemaCheck.hpp"
#include "security/ClientIp.hpp"

namespace {

// Unset: 8 s. Otherwise 1..300 whole seconds; anything else is a configuration error.
std::optional<std::chrono::milliseconds> shutdownTimeout(const char* text) {
    constexpr int kDefaultSeconds = 8;
    constexpr int kMaxSeconds = 300;
    if (text == nullptr) {
        return std::chrono::seconds(kDefaultSeconds);
    }
    const std::string_view value(text);
    int seconds = 0;
    const auto [rest, error] = std::from_chars(value.data(), value.data() + value.size(), seconds);
    if (value.empty() || error != std::errc{} || rest != value.data() + value.size() ||
        seconds < 1 || seconds > kMaxSeconds) {
        return std::nullopt;
    }
    return std::chrono::seconds(seconds);
}

// A coroutine FUNCTION, not a capturing coroutine lambda: parameters are copied into
// the coroutine frame, lambda captures are not (they would dangle after the lambda dies)
drogon::Task<> logSchemaStatus(drogon::orm::DbClientPtr db) {
    const auto schema = co_await matchday::app::checkSchema(std::move(db));
    if (schema.ready()) {
        LOG_INFO << "Database schema V" << schema.current << " (needs V" << schema.required << ")";
    } else {
        LOG_ERROR << "Not ready: " << schema.problem();
    }
}

}  // namespace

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

    // Reverse proxies whose X-Forwarded-For we believe, e.g. "172.18.0.0/16". Unset: none.
    const char* trustedProxiesText = std::getenv("MATCHDAY_TRUSTED_PROXIES");

    std::optional<matchday::app::Application> application;
    drogon::orm::DbClientPtr db;
    try {
        auto trustedProxies = matchday::security::TrustedProxies::parse(
            trustedProxiesText != nullptr ? trustedProxiesText : "");
        db = matchday::app::Application::connect(databaseUrl);
        application.emplace(
            db, matchday::app::SecurityConfig{.jwtSecret = jwtSecret,
                                              .trustedProxies = std::move(trustedProxies)});
    } catch (const std::invalid_argument& error) {
        // e.g. secret too short, typo in MATCHDAY_TRUSTED_PROXIES — refuse to start
        LOG_FATAL << error.what();
        return EXIT_FAILURE;
    }

    // How long a graceful shutdown may wait for running work. Docker kills 10 s after
    // SIGTERM (default 8 s leaves room); Kubernetes after 30 s (set ~25).
    const auto shutdownDeadline = shutdownTimeout(std::getenv("MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS"));
    if (!shutdownDeadline) {
        LOG_FATAL << "MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS must be a whole number from 1 to 300";
        return EXIT_FAILURE;
    }
    // Drogon calls this inside the signal handler, so it only hands the work over to
    // the main loop — exactly what Drogon's default handler (quit) does.
    const auto shutdown = [&application, deadline = *shutdownDeadline] {
        drogon::app().getLoop()->queueInLoop(
            [&application, deadline] { application->shutdownGracefully(deadline); });
    };
    drogon::app().setTermSignalHandler(shutdown).setIntSignalHandler(shutdown);

    // A database behind the code is the classic "forgot to migrate". The server still
    // starts (liveness OK) but stays NOT ready, and says why — instead of failing later
    // with 'relation "import_run" does not exist'.
    drogon::app().registerBeginningAdvice(
        [db] { drogon::async_run([db] { return logSchemaStatus(db); }); });

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();
    LOG_INFO << "Matchday backend stopped";

    return EXIT_SUCCESS;
}
