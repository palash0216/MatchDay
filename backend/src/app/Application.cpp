#include "app/Application.hpp"

#include <drogon/drogon.h>
#include <drogon/orm/Exception.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <utility>

#include "api/AuthController.hpp"
#include "api/AuthFilters.hpp"
#include "api/Authenticator.hpp"
#include "api/ClubController.hpp"
#include "api/ErrorMapping.hpp"
#include "api/HealthController.hpp"
#include "api/ImportController.hpp"
#include "api/MeController.hpp"
#include "api/Problem.hpp"
#include "api/SeasonController.hpp"
#include "api/SimulationController.hpp"
#include "api/UserController.hpp"
#include "importer/OpenLigaDbSource.hpp"
#include "repository/ClubRepository.hpp"
#include "repository/SeasonRepository.hpp"
#include "repository/SimulationRepository.hpp"
#include "repository/UserRepository.hpp"
#include "security/TokenService.hpp"
#include "service/AuthService.hpp"
#include "service/SeasonService.hpp"
#include "service/ServiceErrors.hpp"
#include "service/SimulationService.hpp"
#include "service/UserService.hpp"

namespace matchday::app {

namespace {
constexpr const char* kInFlightAttribute = "matchday.inFlight";
constexpr double kDrainPollSeconds = 0.05;
constexpr int kQuietPollsBeforeQuit = 2;  // ~100 ms with nothing running: responses are out
}  // namespace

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

Application::Application(const drogon::orm::DbClientPtr& db, const SecurityConfig& security,
                         const ImportConfig& imports)
    : simulationThread_("simulation"), hashingThread_("password-hashing"), importThread_("import") {
    // First, so a bad secret stops everything before any thread starts
    const auto tokens = std::make_shared<const security::TokenService>(security.jwtSecret);

    // A dedicated thread for CPU-heavy work (simulations), so the I/O threads stay free.
    // Simulations queue up here one after another; each one uses all cores internally.
    simulationThread_.run();
    hashingThread_.run();
    importThread_.run();

    // Wiring (dependency injection): build the objects and connect them, bottom-up
    const auto clubs = std::make_shared<repository::ClubRepository>(db);
    const auto seasonRepository = std::make_shared<repository::SeasonRepository>(db);
    const auto seasons = std::make_shared<service::SeasonService>(seasonRepository);
    const auto simulationRepository = std::make_shared<repository::SimulationRepository>(db);
    const auto simulations = std::make_shared<service::SimulationService>(
        seasonRepository, simulationRepository, simulationThread_.getLoop());

    const auto hasher = std::make_shared<const security::PasswordHasher>(security.hashCost);
    const auto users = std::make_shared<repository::UserRepository>(db);
    auth_ = std::make_shared<service::AuthService>(users, hasher, tokens, hashingThread_.getLoop(),
                                                   security.loginLimits);

    // Filters (middleware): must be registered before the routes that name them run
    const auto authenticator = std::make_shared<const api::Authenticator>(tokens, users);
    drogon::app().registerFilter(std::make_shared<api::AuthenticatedFilter>(authenticator));
    drogon::app().registerFilter(std::make_shared<api::AdminFilter>(authenticator));

    drogon::app().registerController(
        std::make_shared<api::HealthController>(db, lifecycle_->draining));
    drogon::app().registerController(std::make_shared<api::MeController>());
    drogon::app().registerController(
        std::make_shared<api::UserController>(std::make_shared<service::UserService>(users)));
    drogon::app().registerController(
        std::make_shared<api::AuthController>(auth_, security.trustedProxies));
    drogon::app().registerController(std::make_shared<api::ClubController>(clubs));
    drogon::app().registerController(std::make_shared<api::SeasonController>(seasons));
    drogon::app().registerController(std::make_shared<api::SimulationController>(simulations));

    auto importSource = imports.source ? imports.source : importer::makeOpenLigaDbSource();
    imports_ = std::make_shared<service::ImportService>(db, std::move(importSource),
                                                        importThread_.getLoop());
    drogon::app().registerController(std::make_shared<api::ImportController>(imports_));

    // --- Requests in flight (graceful shutdown) ----------------------------------
    // +1 when a request is routed, -1 when its response goes out. The attribute pairs
    // the two. Today (Drogon 1.9) every response that reaches pre-sending was routed
    // first; but Drogon can answer some requests before routing (e.g. a failed body
    // decompression, if that feature is ever enabled) and still run pre-sending.
    // Unpaired, such responses would count below zero and break shutdown.
    drogon::app().registerPreRoutingAdvice(
        [lifecycle = lifecycle_](const drogon::HttpRequestPtr& req) {
            ++lifecycle->inFlight;
            req->attributes()->insert(kInFlightAttribute, true);
        });

    // --- Hardening (issue #66) ---------------------------------------------------
    // Bodies above 64 KiB are refused (413) before any handler parses them
    drogon::app().setClientMaxBodySize(kMaxRequestBodyBytes);
    // Don't advertise "Server: drogon/1.9.x": version info helps attackers pick exploits
    drogon::app().enableServerHeader(false);
    // Security headers on EVERY response, including errors and 404s. For a JSON API:
    // no MIME sniffing, never framed, no referrer, no active content at all.
    drogon::app().registerPreSendingAdvice([lifecycle = lifecycle_](
                                               const drogon::HttpRequestPtr& req,
                                               const drogon::HttpResponsePtr& resp) {
        if (req->attributes()->find(kInFlightAttribute)) {
            req->attributes()->erase(kInFlightAttribute);
            --lifecycle->inFlight;
        }
        resp->addHeader("X-Content-Type-Options", "nosniff");
        resp->addHeader("X-Frame-Options", "DENY");
        resp->addHeader("Referrer-Policy", "no-referrer");
        resp->addHeader("Content-Security-Policy", "default-src 'none'; frame-ancestors 'none'");
    });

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
            const auto mapped = api::mapException(e);
            if (mapped.unexpected) {
                LOG_ERROR << "Unhandled exception in " << req->path() << ": " << e.what();
            }
            callback(api::makeProblem(mapped.problem));
        });
}

void Application::resetLoginRateLimits() const {
    auth_->resetRateLimits();
}

void Application::quitOnce(const char* why) {
    if (!lifecycle_->quitting.exchange(true)) {
        LOG_INFO << "Shutdown: " << why;
        drogon::app().quit();
    }
}

void Application::exitNow(const char* why) {
    LOG_WARN << "Shutdown: " << why << ", exiting without waiting";
    std::fflush(stdout);  // the log goes to stdout; _Exit does not flush
    std::_Exit(EXIT_FAILURE);
}

void Application::shutdownGracefully(std::chrono::milliseconds deadline) {
    if (lifecycle_->draining->exchange(true)) {
        exitNow("second stop signal");
    }
    imports_->stop();
    LOG_INFO << "Shutdown: waiting for " << lifecycle_->inFlight.load()
             << " request(s) and running imports (at most " << deadline.count() << " ms)";

    const auto started = std::chrono::steady_clock::now();
    auto quietPolls = std::make_shared<int>(0);
    drogon::app().getLoop()->runEvery(kDrainPollSeconds, [this, started, deadline, quietPolls] {
        const bool idle = lifecycle_->inFlight.load() == 0 && imports_->idle();
        *quietPolls = idle ? *quietPolls + 1 : 0;
        if (*quietPolls >= kQuietPollsBeforeQuit) {
            quitOnce("all requests and imports finished");
        } else if (std::chrono::steady_clock::now() - started >= deadline) {
            LOG_WARN << "Shutdown deadline reached: " << lifecycle_->inFlight.load()
                     << " request(s) still running, imports "
                     << (imports_->idle() ? "idle" : "still running");
            exitNow("deadline reached");
        }
    });
}

}  // namespace matchday::app
