#include <format>
#include <iostream>
#include <drogon/drogon.h>
int main() {
    constexpr auto version = "0.1.0";
    std::cout << std::format("Matchday backend {} — build OK\n", version);
    std::cout << std::format("Drogon linked, sample UUID: {}\n", drogon::utils::getUuid());
    return 0;
}