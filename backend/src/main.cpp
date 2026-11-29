#include <format>
#include <iostream>
#include <drogon/drogon.h>
int main(int argc, char* argv[]) {
   const char* configPath = (argc > 1) ? argv[1] : "config/config.json";

    drogon::app().loadConfigFile(configPath);

    LOG_INFO << "Matchday backend " << MATCHDAY_VERSION << " starting";
    drogon::app().run();
    return 0;
}