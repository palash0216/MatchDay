#pragma once

#include <drogon/orm/DbClient.h>
#include <trantor/net/EventLoopThread.h>

#include <string>

namespace matchday::app {

// Everything main() used to wire by hand, in one place: repositories, services,
// controllers and the error handler. The server and the API tests use the SAME code,
// so the tests check exactly what runs in production.
class Application {
public:
    // Registers all controllers and the exception handler with drogon::app().
    // Keep the object alive while drogon::app().run() is running (it owns the
    // simulation thread). Call at most once per process: Drogon's app is a singleton.
    explicit Application(const drogon::orm::DbClientPtr& db);

    // The production connection pool: 4 connections, 5 s query timeout
    [[nodiscard]] static drogon::orm::DbClientPtr connect(const std::string& databaseUrl);

private:
    trantor::EventLoopThread simulationThread_;
};

}  // namespace matchday::app
