#include "app/Application.hpp"

#include <drogon/drogon.h>
#include <drogon/orm/Exception.h>

#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <utility>

#include "api/AuthController.hpp"
#include "api/AuthFilters.hpp"
#include "api/Authenticator.hpp"
#include "api/ClubController.hpp"
#include "api/HealthController.hpp"
#include "api/MeController.hpp"
#include "api/Problem.hpp"
#include "api/SeasonController.hpp"
#include "api/SimulationController.hpp"
#include "repository/ClubRepository.hpp"
#include "repository/SeasonRepository.hpp"
#include "repository/SimulationRepository.hpp"
#include "repository/UserRepository.hpp"
#include "security/TokenService.hpp"
#include "service/AuthService.hpp"
#include "service/SeasonService.hpp"
#include "service/ServiceErrors.hpp"
#include "service/SimulationService.hpp"

namespace matchday::app {

drogon::orm::DbClientPtr Application::connect(const std::string& databaseUrl) {
    // One connection pool for the whole application
    constexpr std::size_t kConnections = 4;
    auto db = drogon::orm::DbClient::newPgClient(databaseUrl, kConnections);
    // Without a limit, queries wait forever while the database is down.
    // With it, they fail after 5 s (TimeoutError), so callers get a fast, clear answer.
    constexpr double kQueryTimeoutSeconds = 5.0;
    db->setTimeout(kQueryTimeoutSeconds);
    return db;
}

Application::Application(const drogon::orm::DbClientPtr& db, const SecurityConfig& security)
    : simulationThread_("simulation") {
    // First, so a bad secret stops everything before any thread starts
    const auto tokens = std::make_shared<const security::TokenService>(security.jwtSecret);

    // A dedicated thread for CPU-heavy work (simulations), so the I/O threads stay free.
    // Simulations queue up here one after another; each one uses all cores internally.
    simulationThread_.run();

    // Wiring (dependency injection): build the objects and connect them, bottom-up
    const auto clubs = std::make_shared<repository::ClubRepository>(db);
    const auto seasonRepository = std::make_shared<repository::SeasonRepository>(db);
    const auto seasons = std::make_shared<service::SeasonService>(seasonRepository);
    const auto simulationRepository = std::make_shared<repository::SimulationRepository>(db);
    const auto simulations = std::make_shared<service::SimulationService>(
        seasonRepository, simulationRepository, simulationThread_.getLoop());

    const auto hasher = std::make_shared<const security::PasswordHasher>(security.hashCost);
    const auto users = std::make_shared<repository::UserRepository>(db);
    const auto auth = std::make_shared<service::AuthService>(users, hasher, tokens);

    // Filters (middleware): must be registered before the routes that name them run
    const auto authenticator = std::make_shared<const api::Authenticator>(tokens, users);
    drogon::app().registerFilter(std::make_shared<api::AuthenticatedFilter>(authenticator));
    drogon::app().registerFilter(std::make_shared<api::AdminFilter>(authenticator));

    drogon::app().registerController(std::make_shared<api::HealthController>(db));
    drogon::app().registerController(std::make_shared<api::MeController>());
    drogon::app().registerController(std::make_shared<api::AuthController>(auth));
    drogon::app().registerController(std::make_shared<api::ClubController>(clubs));
    drogon::app().registerController(std::make_shared<api::SeasonController>(seasons));
    drogon::app().registerController(std::make_shared<api::SimulationController>(simulations));

    // Errors Drogon produces itself, before any controller runs (unknown URL, wrong
    // HTTP method): Problem JSON too, instead of an HTML page. Found by the API tests.
    drogon::app().setCustomErrorHandler([](drogon::HttpStatusCode status) {
        if (status == drogon::k404NotFound) {
            return api::makeProblem({.status = status,
                                     .type = "not-found",
                                     .title = "Not found",
                                     .detail = "No endpoint matches this URL."});
        }
        if (status == drogon::k405MethodNotAllowed) {
            return api::makeProblem({.status = status,
                                     .type = "method-not-allowed",
                                     .title = "Method not allowed",
                                     .detail = "This endpoint does not support this HTTP method."});
        }
        return api::makeProblem({.status = status,
                                 .type = "http-error",
                                 .title = "Request failed",
                                 .detail = "The request could not be processed."});
    });

    // Last line of defence: any exception that escapes a handler becomes a Problem response
    // (RFC 9457) instead of Drogon's default HTML error page. Internal details are only logged.
    drogon::app().setExceptionHandler(
        [](const std::exception& e, const drogon::HttpRequestPtr& req,
           std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            using namespace matchday::service;
            // Errors the services report on purpose: their messages are safe to show
            if (dynamic_cast<const NotFoundError*>(&e) != nullptr) {
                callback(api::makeProblem({.status = drogon::k404NotFound,
                                           .type = "not-found",
                                           .title = "Not found",
                                           .detail = e.what()}));
                return;
            }
            if (dynamic_cast<const ConflictError*>(&e) != nullptr) {
                callback(api::makeProblem({.status = drogon::k409Conflict,
                                           .type = "conflict",
                                           .title = "Conflict",
                                           .detail = e.what()}));
                return;
            }
            if (dynamic_cast<const UnprocessableError*>(&e) != nullptr) {
                callback(api::makeProblem({.status = drogon::k422UnprocessableEntity,
                                           .type = "unprocessable",
                                           .title = "Request cannot be processed",
                                           .detail = e.what()}));
                return;
            }

            // Everything else is unexpected: log the details, show a generic message
            LOG_ERROR << "Unhandled exception in " << req->path() << ": " << e.what();
            if (dynamic_cast<const drogon::orm::DrogonDbException*>(&e) != nullptr) {
                callback(api::makeProblem({.status = drogon::k503ServiceUnavailable,
                                           .type = "database-unavailable",
                                           .title = "Database unavailable",
                                           .detail = "Please try again in a moment."}));
                return;
            }
            callback(api::makeProblem({.status = drogon::k500InternalServerError,
                                       .type = "internal-error",
                                       .title = "Internal server error",
                                       .detail = "An unexpected error occurred."}));
        });
}

}  // namespace matchday::app
