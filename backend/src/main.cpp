#include <drogon/drogon.h>

#include <cstddef>
#include <span>

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const char* configPath = (args.size() > 1) ? args[1] : "config/config.json";

    drogon::app().loadConfigFile(configPath);

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();

    return 0;
}