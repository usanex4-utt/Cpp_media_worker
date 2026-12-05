#pragma once

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

class Logger {
public:
    template <typename... Args>
    static void info(const char* fmt, Args... args) {
        log("INFO", fmt, args...);
    }

    template <typename... Args>
    static void warn(const char* fmt, Args... args) {
        log("WARN", fmt, args...);
    }

    template <typename... Args>
    static void error(const char* fmt, Args... args) {
        log("ERROR", fmt, args...);
    }

private:
    template <typename... Args>
    static void log(const char* level, const char* fmt, Args... args) {
        static std::mutex m;
        std::lock_guard<std::mutex> lk(m);

        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);

        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));

        std::printf("[%s] [%s] ", buf, level);

        // ✅ Fix: args hone pe formatted output, warna safe %s
        if constexpr (sizeof...(Args) > 0) {
            std::printf(fmt, args...);
        } else {
            std::printf("%s", fmt);
        }

        std::printf("\n");
        std::fflush(stdout);
    }
};