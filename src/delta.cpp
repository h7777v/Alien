#include <chrono>

extern "C" float get_dt(){
    static auto previous = std::chrono::steady_clock::now();

    auto current = std::chrono::steady_clock::now();

    float dt = std::chrono::duration<float>(current - previous).count();

    previous = current;

    return dt;
}