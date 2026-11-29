#include <format>
#include <iostream>

int main() {
    constexpr auto version = "0.1.0";
    std::cout << std::format("Matchday backend {} — build OK\n", version);
    return 0;
}