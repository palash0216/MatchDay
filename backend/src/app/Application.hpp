#pragma once

#include <drogon/orm/DbClient.h>
#include <trantor/net/EventLoopThread.h>

#include <memory>
#include <string>

#include "security/PasswordHasher.hpp"

namespace matchday::app {

// Security settings that differ between production and tests
struct SecurityConfig {
    std::string jwtSecret;  // MATCHDAY_JWT_SECRET, at least 32 bytes
    security::HashCost hashCost = security::HashCost::Interactive;
};

// Everything main() used to wire by hand, in one place: repositories, services,
// controllers and the error handler. The server and the API tests use the SAME code,
// so the tests check exactly what runs in production.
class Application {
public:
    // Registers all controllers and the exception handler with drogon::app().
    // Keep the object alive while drogon::app().run() is running (it owns the
    // simulation thread). Call at most once per process: Drogon's app is a singleton.
    // Throws std::invalid_argument if the JWT secret is missing or too short.
    Application(const drogon::orm::DbClientPtr& db, const SecurityConfig& security);

    // The production connection pool: 4 connections, 5 s query timeout
    [[nodiscard]] static drogon::orm::DbClientPtr connect(const std::string& databaseUrl);

private:
    trantor::EventLoopThread simulationThread_;
};

}  // namespace matchday::app
