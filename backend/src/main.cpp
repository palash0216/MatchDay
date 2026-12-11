#include <drogon/drogon.h>
#include <drogon/orm/DbClient.h>
#include <drogon/orm/Exception.h>
#include <trantor/net/EventLoopThread.h>

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <span>

#include "api/ClubController.hpp"
#include "api/HealthController.hpp"
#include "api/Problem.hpp"
#include "api/SeasonController.hpp"
#include "api/SimulationController.hpp"
#include "repository/ClubRepository.hpp"
#include "repository/SeasonRepository.hpp"
#include "repository/SimulationRepository.hpp"
#include "service/SeasonService.hpp"
#include "service/ServiceErrors.hpp"
#include "service/SimulationService.hpp"

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const char* configPath = (args.size() > 1) ? args[1] : "config/config.json";

    drogon::app().loadConfigFile(configPath);

    // Secrets come from the environment, never from config.json (which is in Git)
    const char* databaseUrl = std::getenv("MATCHDAY_DATABASE_URL");
    if (databaseUrl == nullptr) {
        LOG_FATAL << "MATCHDAY_DATABASE_URL is not set";
        return EXIT_FAILURE;
    }

    // One connection pool for the whole application
    constexpr std::size_t kConnections = 4;
    const auto db = drogon::orm::DbClient::newPgClient(databaseUrl, kConnections);
    // Without a limit, queries wait forever while the database is down.
    // With it, they fail after 5 s (TimeoutError), so callers get a fast, clear answer.
    constexpr double kQueryTimeoutSeconds = 5.0;
    db->setTimeout(kQueryTimeoutSeconds);

    // Wiring (dependency injection): build the objects and connect them, bottom-up
    const auto clubs = std::make_shared<matchday::repository::ClubRepository>(db);
    const auto seasonRepository = std::make_shared<matchday::repository::SeasonRepository>(db);
    const auto seasons = std::make_shared<matchday::service::SeasonService>(seasonRepository);

    // A dedicated thread for CPU-heavy work (simulations), so the I/O threads stay free.
    // Simulations queue up here one after another; each one uses all cores internally.
    trantor::EventLoopThread simulationThread("simulation");
    simulationThread.run();
    const auto simulationRepository =
        std::make_shared<matchday::repository::SimulationRepository>(db);
    const auto simulations = std::make_shared<matchday::service::SimulationService>(
        seasonRepository, simulationRepository, simulationThread.getLoop());

    drogon::app().registerController(std::make_shared<matchday::api::HealthController>(db));
    drogon::app().registerController(std::make_shared<matchday::api::ClubController>(clubs));
    drogon::app().registerController(std::make_shared<matchday::api::SeasonController>(seasons));
    drogon::app().registerController(
        std::make_shared<matchday::api::SimulationController>(simulations));

    // Last line of defence: any exception that escapes a handler becomes a Problem response
    // (RFC 9457) instead of Drogon's default HTML error page. Internal details are only logged.
    drogon::app().setExceptionHandler(
        [](const std::exception& e, const drogon::HttpRequestPtr& req,
           std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            using namespace matchday::service;
            // Errors the services report on purpose: their messages are safe to show
            if (dynamic_cast<const NotFoundError*>(&e) != nullptr) {
                callback(matchday::api::makeProblem({.status = drogon::k404NotFound,
                                                     .type = "not-found",
                                                     .title = "Not found",
                                                     .detail = e.what()}));
                return;
            }
            if (dynamic_cast<const ConflictError*>(&e) != nullptr) {
                callback(matchday::api::makeProblem({.status = drogon::k409Conflict,
                                                     .type = "conflict",
                                                     .title = "Conflict",
                                                     .detail = e.what()}));
                return;
            }
            if (dynamic_cast<const UnprocessableError*>(&e) != nullptr) {
                callback(matchday::api::makeProblem({.status = drogon::k422UnprocessableEntity,
                                                     .type = "unprocessable",
                                                     .title = "Request cannot be processed",
                                                     .detail = e.what()}));
                return;
            }

            // Everything else is unexpected: log the details, show a generic message
            LOG_ERROR << "Unhandled exception in " << req->path() << ": " << e.what();
            if (dynamic_cast<const drogon::orm::DrogonDbException*>(&e) != nullptr) {
                callback(matchday::api::makeProblem({.status = drogon::k503ServiceUnavailable,
                                                     .type = "database-unavailable",
                                                     .title = "Database unavailable",
                                                     .detail = "Please try again in a moment."}));
                return;
            }
            callback(matchday::api::makeProblem({.status = drogon::k500InternalServerError,
                                                 .type = "internal-error",
                                                 .title = "Internal server error",
                                                 .detail = "An unexpected error occurred."}));
        });

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();

    return EXIT_SUCCESS;
}
