#pragma once

#include <drogon/orm/DbClient.h>
#include <trantor/net/EventLoopThread.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>

#include "importer/SourceData.hpp"
#include "security/ClientIp.hpp"
#include "security/PasswordHasher.hpp"
#include "service/AuthService.hpp"
#include "service/ImportService.hpp"

namespace matchday::app {

// Security settings that differ between production and tests
struct SecurityConfig {
    std::string jwtSecret;  // MATCHDAY_JWT_SECRET, at least 32 bytes
    security::HashCost hashCost = security::HashCost::Interactive;
    service::LoginLimits loginLimits{};
    security::TrustedProxies trustedProxies;  // MATCHDAY_TRUSTED_PROXIES, default: none
};

// Where imports get their data. Empty = the real OpenLigaDB (production); the API
// tests put a fake here, so they never depend on someone else's server.
struct ImportConfig {
    std::shared_ptr<importer::MatchDataSource> source;
};

// Largest request body we accept (JSON only; nothing here needs more)
inline constexpr std::size_t kMaxRequestBodyBytes = std::size_t{64} * 1024;

// Everything main() used to wire by hand, in one place: repositories, services,
// controllers and the error handler. The server and the API tests use the SAME code,
// so the tests check exactly what runs in production.
class Application {
public:
    // Registers all controllers and the exception handler with drogon::app().
    // Keep the object alive while drogon::app().run() is running (it owns the
    // simulation thread). Call at most once per process: Drogon's app is a singleton.
    // Throws std::invalid_argument if the JWT secret is missing or too short.
    Application(const drogon::orm::DbClientPtr& db, const SecurityConfig& security,
                const ImportConfig& imports = {});

    // The production connection pool: 4 connections, 5 s query timeout
    [[nodiscard]] static drogon::orm::DbClientPtr connect(const std::string& databaseUrl);

    // Tests: every test starts with fresh login counters
    void resetLoginRateLimits() const;

    // Requests between routing and their response being sent
    [[nodiscard]] int inFlightRequests() const {
        return lifecycle_->inFlight.load();
    }

    // Graceful shutdown (SIGTERM). Call on Drogon's main loop. From now on readiness
    // answers 503 (a load balancer stops sending traffic), no new imports start, and
    // imports that have not begun writing are cancelled.
    //   all requests and imports finished -> drogon::app().quit(), main() returns 0
    //   `deadline` passed, or a 2nd call  -> logged, process exits AT ONCE with code 1
    // Exiting at once, because a clean quit would wait for busy threads (a forecast
    // can run for many seconds) until Docker loses patience and sends SIGKILL anyway.
    // Open database transactions are rolled back by PostgreSQL when the connection ends.
    void shutdownGracefully(std::chrono::milliseconds deadline);

private:
    struct Lifecycle {
        std::atomic<int> inFlight{0};
        std::shared_ptr<std::atomic<bool>> draining = std::make_shared<std::atomic<bool>>(false);
        std::atomic<bool> quitting{false};
    };

    void quitOnce(const char* why);
    [[noreturn]] static void exitNow(const char* why);

    trantor::EventLoopThread simulationThread_;
    trantor::EventLoopThread hashingThread_;
    trantor::EventLoopThread importThread_;  // imports: network + database, blocking
    std::shared_ptr<service::AuthService> auth_;
    std::shared_ptr<service::ImportService> imports_;
    // shared: Drogon's advices (lambdas) hold it too
    std::shared_ptr<Lifecycle> lifecycle_ = std::make_shared<Lifecycle>();
};

}  // namespace matchday::app
