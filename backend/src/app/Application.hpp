#pragma once

#include <drogon/orm/DbClient.h>
#include <trantor/net/EventLoopThread.h>

#include <memory>
#include <string>

#include "importer/SourceData.hpp"
#include "security/PasswordHasher.hpp"
#include "service/AuthService.hpp"

namespace matchday::app {

// Security settings that differ between production and tests
struct SecurityConfig {
    std::string jwtSecret;  // MATCHDAY_JWT_SECRET, at least 32 bytes
    security::HashCost hashCost = security::HashCost::Interactive;
    service::LoginLimits loginLimits{};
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

private:
    trantor::EventLoopThread simulationThread_;
    trantor::EventLoopThread hashingThread_;
    trantor::EventLoopThread importThread_;  // imports: network + database, blocking
    std::shared_ptr<service::AuthService> auth_;
};

}  // namespace matchday::app
