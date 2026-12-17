#include <drogon/drogon.h>

#include <cstddef>
#include <cstdlib>
#include <span>

#include "app/Application.hpp"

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

    const matchday::app::Application application(matchday::app::Application::connect(databaseUrl));

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();

    return EXIT_SUCCESS;
}
